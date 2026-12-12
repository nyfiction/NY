#include <SampleCore/Audio.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>

namespace samplecore
{
std::vector<float> Audio::mono() const
{
    std::vector<float> m ((size_t) frames(), 0.0f);
    const float scale = 1.0f / (float) std::max (1, numChannels());
    for (const auto& c : channels)
        for (size_t i = 0; i < m.size(); ++i)
            m[i] += c[i] * scale;
    return m;
}

namespace
{
    std::atomic<FlacReader> flacReader { nullptr };

    // ------------------------------------------------------------------------------------------- the bytes
    struct Bytes
    {
        const unsigned char* p = nullptr;
        size_t size = 0;

        bool has (size_t at, size_t n) const { return at <= size && n <= size - at; }
        bool tag (size_t at, const char* four) const { return has (at, 4) && std::memcmp (p + at, four, 4) == 0; }
        std::uint32_t le32 (size_t at) const { return (std::uint32_t) p[at] | (std::uint32_t) p[at + 1] << 8 | (std::uint32_t) p[at + 2] << 16 | (std::uint32_t) p[at + 3] << 24; }
        std::uint16_t le16 (size_t at) const { return (std::uint16_t) (p[at] | p[at + 1] << 8); }
        std::uint64_t le64 (size_t at) const { return (std::uint64_t) le32 (at) | (std::uint64_t) le32 (at + 4) << 32; }
        std::uint32_t be32 (size_t at) const { return (std::uint32_t) p[at] << 24 | (std::uint32_t) p[at + 1] << 16 | (std::uint32_t) p[at + 2] << 8 | (std::uint32_t) p[at + 3]; }
        std::uint16_t be16 (size_t at) const { return (std::uint16_t) (p[at] << 8 | p[at + 1]); }
    };

    // An IEEE 754 80-bit extended number (AIFF's sample rate), big-endian
    double extended80 (const Bytes& b, size_t at)
    {
        const int sign = (b.p[at] & 0x80) ? -1 : 1;
        const int exponent = ((b.p[at] & 0x7F) << 8) | b.p[at + 1];
        std::uint64_t mantissa = 0;
        for (int i = 0; i < 8; ++i)
            mantissa = (mantissa << 8) | b.p[at + 2 + i];
        if (exponent == 0 && mantissa == 0)
            return 0.0;
        return sign * std::ldexp ((double) mantissa, exponent - 16383 - 63);
    }

    // How the samples are stored
    struct Layout
    {
        int channels = 0, bits = 0, bytesPerSample = 0;
        bool isFloat = false, bigEndian = false, unsigned8 = false;
        double rate = 0.0;
        size_t dataAt = 0, dataBytes = 0;
    };

    // Every frame into `out` (planar floats). Whole numbers: sign-extended, left-justified to 32 bits, / 2^31.
    bool decode (const Bytes& b, const Layout& l, Audio& out)
    {
        const size_t frameBytes = (size_t) l.channels * (size_t) l.bytesPerSample;
        if (frameBytes == 0)
            return false;
        const size_t available = std::min (l.dataBytes, b.size > l.dataAt ? b.size - l.dataAt : 0);
        const size_t frames = available / frameBytes;
        if (frames == 0 || frames > (size_t) std::numeric_limits<int>::max())
            return false;
        out.channels.assign ((size_t) l.channels, std::vector<float> (frames));
        const int shift = 32 - 8 * l.bytesPerSample;
        for (size_t f = 0; f < frames; ++f)
            for (int c = 0; c < l.channels; ++c)
            {
                const unsigned char* s = b.p + l.dataAt + f * frameBytes + (size_t) c * (size_t) l.bytesPerSample;
                float v = 0.0f;
                if (l.isFloat)
                {
                    if (l.bytesPerSample == 4)
                    {
                        std::uint32_t u = l.bigEndian ? (std::uint32_t) s[0] << 24 | (std::uint32_t) s[1] << 16 | (std::uint32_t) s[2] << 8 | s[3]
                                                      : (std::uint32_t) s[0] | (std::uint32_t) s[1] << 8 | (std::uint32_t) s[2] << 16 | (std::uint32_t) s[3] << 24;
                        std::memcpy (&v, &u, 4);
                    }
                    else
                    {
                        std::uint64_t u = 0;
                        for (int i = 0; i < 8; ++i)
                            u |= (std::uint64_t) s[l.bigEndian ? 7 - i : i] << (8 * i);
                        double d = 0.0;
                        std::memcpy (&d, &u, 8);
                        v = (float) d;
                    }
                }
                else
                {
                    std::uint32_t u = 0;
                    for (int i = 0; i < l.bytesPerSample; ++i)
                        u |= (std::uint32_t) s[l.bigEndian ? l.bytesPerSample - 1 - i : i] << (8 * i);
                    if (l.unsigned8)
                        u ^= 0x80u;   // 8-bit WAV is unsigned: 128 is silence
                    v = sampleFromWhole ((int) (u << shift));
                }
                out.channels[(size_t) c][f] = v;
            }
        out.rate = l.rate;
        out.bits = l.bits;
        out.isFloat = l.isFloat;
        return true;
    }

    // RIFF / RF64 WAVE: fmt (PCM, IEEE float, or the extensible header naming either) and data
    bool wavLayout (const Bytes& b, Layout& l)
    {
        bool gotFormat = false, gotData = false;
        std::uint64_t bigDataSize = 0;
        const bool rf64 = b.tag (0, "RF64");
        size_t at = 12;
        while (b.has (at, 8))
        {
            const size_t size = b.le32 (at + 4);
            const size_t body = at + 8;
            if (b.tag (at, "ds64") && b.has (body, 24))
                bigDataSize = b.le64 (body + 8);
            else if (b.tag (at, "fmt ") && b.has (body, 16))
            {
                int format = b.le16 (body);
                l.channels = b.le16 (body + 2);
                l.rate = (double) b.le32 (body + 4);
                l.bits = b.le16 (body + 14);
                if (format == 0xFFFE && size >= 40 && b.has (body, 26))
                    format = b.le16 (body + 24);   // the extensible header's sub-format
                if (format != 1 && format != 3)
                    return false;
                l.isFloat = format == 3;
                l.bytesPerSample = (l.bits + 7) / 8;
                l.unsigned8 = ! l.isFloat && l.bytesPerSample == 1;
                if (l.isFloat && l.bits != 32 && l.bits != 64)
                    return false;
                if (! l.isFloat && (l.bits < 8 || l.bits > 32))
                    return false;
                gotFormat = true;
            }
            else if (b.tag (at, "data"))
            {
                l.dataAt = body;
                l.dataBytes = rf64 && size == 0xFFFFFFFFu ? (size_t) bigDataSize : size;
                gotData = true;
                if (gotFormat)
                    break;
            }
            if (size > b.size)   // (a data chunk whose size runs past the file: read what is there)
                break;
            at = body + size + (size & 1);
        }
        return gotFormat && gotData && l.channels > 0;
    }

    // FORM AIFF / AIFC: COMM and SSND (big-endian; AIFC's "sowt" little-endian, "fl32" / "fl64" floats)
    bool aiffLayout (const Bytes& b, Layout& l)
    {
        const bool aifc = b.tag (8, "AIFC");
        bool gotFormat = false, gotData = false;
        size_t at = 12;
        while (b.has (at, 8))
        {
            const size_t size = b.be32 (at + 4);
            const size_t body = at + 8;
            if (b.tag (at, "COMM") && b.has (body, 18))
            {
                l.channels = b.be16 (body);
                l.bits = b.be16 (body + 6);
                l.rate = extended80 (b, body + 8);
                l.bigEndian = true;
                l.bytesPerSample = (l.bits + 7) / 8;
                if (aifc && b.has (body, 22))
                {
                    if (b.tag (body + 18, "sowt"))
                        l.bigEndian = false;
                    else if (b.tag (body + 18, "fl32") || b.tag (body + 18, "FL32"))
                        l.isFloat = true, l.bits = 32, l.bytesPerSample = 4;
                    else if (b.tag (body + 18, "fl64") || b.tag (body + 18, "FL64"))
                        l.isFloat = true, l.bits = 64, l.bytesPerSample = 8;
                    else if (! b.tag (body + 18, "NONE") && ! b.tag (body + 18, "twos") && ! b.tag (body + 18, "in24") && ! b.tag (body + 18, "in32"))
                        return false;   // compressed
                }
                if (! l.isFloat && (l.bits < 8 || l.bits > 32))
                    return false;
                gotFormat = true;
            }
            else if (b.tag (at, "SSND") && b.has (body, 8))
            {
                l.dataAt = body + 8 + b.be32 (body);
                l.dataBytes = size >= 8 ? size - 8 - b.be32 (body) : 0;
                gotData = true;
            }
            at = body + size + (size & 1);
        }
        return gotFormat && gotData && l.channels > 0;
    }
}

void setFlacReader (FlacReader reader)
{
    flacReader = reader;
}

bool loadAudio (const std::filesystem::path& file, Audio& out, std::string& error)
{
    const auto name = file.filename().string();
    std::ifstream in (file, std::ios::binary);
    std::vector<unsigned char> bytes;
    if (in)
    {
        in.seekg (0, std::ios::end);
        const auto size = (std::streamoff) in.tellg();
        in.seekg (0, std::ios::beg);
        if (size > 0)
        {
            bytes.resize ((size_t) size);
            in.read ((char*) bytes.data(), size);
            if (! in)
                bytes.clear();
        }
    }
    const Bytes b { bytes.data(), bytes.size() };
    Layout l;
    bool known = false;
    if ((b.tag (0, "RIFF") || b.tag (0, "RF64")) && b.tag (8, "WAVE"))
        known = wavLayout (b, l);
    else if (b.tag (0, "FORM") && (b.tag (8, "AIFF") || b.tag (8, "AIFC")))
        known = aiffLayout (b, l);
    else if (b.tag (0, "fLaC") && flacReader.load() != nullptr)
    {
        bytes.clear();
        if (! flacReader.load() (file, out, error))
        {
            if (error.empty())
                error = "error reading " + name;
            return false;
        }
        return true;
    }
    if (! known)
    {
        error = "can't read " + name + " (not a WAV, AIFF or FLAC file?)";
        return false;
    }
    if (! decode (b, l, out))
    {
        error = name + " is empty or too long";
        return false;
    }
    return true;
}
} // namespace samplecore
