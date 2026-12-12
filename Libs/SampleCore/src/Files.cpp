#include <SampleCore/Files.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <system_error>

namespace samplecore
{
namespace
{
    void put16 (std::string& h, unsigned v) { h += (char) (v & 0xFF); h += (char) ((v >> 8) & 0xFF); }
    void put32 (std::string& h, std::uint32_t v) { for (int i = 0; i < 4; ++i) h += (char) ((v >> (8 * i)) & 0xFF); }

    // A speaker mask for a WAV of more than two channels (the usual layout for that many)
    std::uint32_t speakerMask (int channels)
    {
        switch (channels)
        {
            case 3: return 0x7;      // left, right, centre
            case 4: return 0x33;     // quad: front and back pairs
            case 5: return 0x37;     // 5.0
            case 6: return 0x3F;     // 5.1
            case 7: return 0xF7;     // 7.0: front, centre, back, front-of-centre pair
            case 8: return 0xFF;     // 7.1: the same with the low-frequency channel
            default: return 0;
        }
    }

    // A float as a whole number of `bits`: clipped to +-1, scaled by 2^31 - 1, rounded to nearest, the top bits kept
    std::int32_t whole32 (float v)
    {
        if (! (v < 1.0f))   // (and NaN)
            return v != v ? 0 : std::numeric_limits<std::int32_t>::max();
        if (v <= -1.0f)
            return std::numeric_limits<std::int32_t>::min();
        return (std::int32_t) std::lrint ((double) v * 2147483647.0);
    }

    bool moveOver (const std::filesystem::path& temp, const std::filesystem::path& target)
    {
        std::error_code ec;
        std::filesystem::rename (temp, target, ec);
        if (ec)
            std::filesystem::remove (temp, ec);
        return ! ec;
    }
}

bool writeWav (const std::filesystem::path& file, const Channels& ch, double rate, int bits, bool isFloat, std::string& error)
{
    const int channels = (int) ch.size();
    const int depth = isFloat ? 32 : bits;
    if (channels <= 0 || (isFloat ? false : (depth != 8 && depth != 16 && depth != 24 && depth != 32)))
    {
        error = "can't make a " + std::to_string (bits) + "-bit WAV writer for " + file.filename().string();
        return false;
    }
    const size_t frames = ch[0].size();
    const int bytes = depth / 8, blockAlign = channels * bytes;
    const std::uint64_t dataBytes = (std::uint64_t) frames * (std::uint64_t) blockAlign;
    if (dataBytes > 0xFFFFFF00ull)
    {
        error = "too long for a WAV: " + file.filename().string();
        return false;
    }
    const bool extensible = channels > 2;
    const std::uint32_t sampleRate = (std::uint32_t) rate;

    std::string header;
    header += "RIFF";
    const std::uint32_t junk = extensible ? 28 : 52, format = extensible ? 40 : 16, pad = (std::uint32_t) (dataBytes & 1);
    put32 (header, 4 + (8 + junk) + (8 + format) + 8 + (std::uint32_t) dataBytes + pad);
    header += "WAVE";
    header += "JUNK";   // room for the header a file over 4 GB would need (RF64)
    put32 (header, junk);
    header.append (junk, '\0');
    header += "fmt ";
    put32 (header, format);
    put16 (header, extensible ? 0xFFFE : (isFloat ? 3 : 1));
    put16 (header, (unsigned) channels);
    put32 (header, sampleRate);
    put32 (header, sampleRate * (std::uint32_t) blockAlign);
    put16 (header, (unsigned) blockAlign);
    put16 (header, (unsigned) depth);
    if (extensible)
    {
        put16 (header, 22);
        put16 (header, (unsigned) depth);
        put32 (header, speakerMask (channels));
        static const unsigned char tail[14] { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
        put16 (header, isFloat ? 3 : 1);
        header.append ((const char*) tail, sizeof (tail));
    }
    header += "data";
    put32 (header, (std::uint32_t) dataBytes);

    const auto temp = file.parent_path() / ("." + file.stem().string() + ".tmp.wav");
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        if (! out)
        {
            error = "can't write " + file.string();
            return false;
        }
        out.write (header.data(), (std::streamsize) header.size());
        std::vector<unsigned char> block;
        const size_t chunk = 4096;
        for (size_t start = 0; start < frames; start += chunk)
        {
            const size_t n = std::min (chunk, frames - start);
            block.resize (n * (size_t) blockAlign);
            unsigned char* d = block.data();
            for (size_t i = start; i < start + n; ++i)
                for (int c = 0; c < channels; ++c)
                {
                    const float v = i < ch[(size_t) c].size() ? ch[(size_t) c][i] : 0.0f;
                    if (isFloat)
                    {
                        std::uint32_t u = 0;
                        std::memcpy (&u, &v, 4);
                        for (int k = 0; k < 4; ++k) *d++ = (unsigned char) (u >> (8 * k));
                        continue;
                    }
                    const std::uint32_t u = (std::uint32_t) (whole32 (v) >> (32 - depth));
                    if (depth == 8)
                        *d++ = (unsigned char) ((u + 128) & 0xFF);
                    else
                        for (int k = 0; k < bytes; ++k) *d++ = (unsigned char) (u >> (8 * k));
                }
            out.write ((const char*) block.data(), (std::streamsize) block.size());
        }
        if (pad != 0)
            out.put ('\0');
        out.flush();
        if (! out)
        {
            error = "error writing " + file.filename().string();
            out.close();
            std::error_code ec;
            std::filesystem::remove (temp, ec);
            return false;
        }
    }
    if (! moveOver (temp, file))
    {
        error = "can't replace " + file.string();
        return false;
    }
    return true;
}

bool writeText (const std::filesystem::path& file, const std::string& text, std::string& error)
{
    std::string crlf;
    crlf.reserve (text.size() + text.size() / 16);
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '\n' && (i == 0 || text[i - 1] != '\r'))
            crlf += '\r';
        crlf += text[i];
    }
    const auto temp = file.parent_path() / ("." + file.filename().string() + ".tmp");
    bool ok = false;
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        if (out)
        {
            out.write (crlf.data(), (std::streamsize) crlf.size());
            out.flush();
            ok = (bool) out;
        }
    }
    if (! ok || ! moveOver (temp, file))
    {
        std::error_code ec;
        std::filesystem::remove (temp, ec);
        error = "can't write " + file.string();
        return false;
    }
    return true;
}

std::string toJson (const json::Value& v)
{
    return json::toText (v, 4);
}
} // namespace samplecore
