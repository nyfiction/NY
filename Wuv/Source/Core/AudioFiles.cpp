// WAV and AIFF reading and writing (0.42.0): see AudioFiles.h. Chunk layouts follow Microsoft's RIFF / WAVE
// specification (with the EBU's RF64 for files over 4 GB) and Apple's AIFF 1.3 / AIFF-C specifications.
#include "AudioFiles.h"
#include "Platform.h"
#if defined (_WIN32)   // (64-bit file positions: the POSIX names elsewhere)
 #define fseeko _fseeki64
 #define ftello _ftelli64
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

namespace wuv::audiofile
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

// ---------------------------------------------------------------------------------------------- bytes in and out
std::uint16_t le16 (const std::uint8_t* p) { return (std::uint16_t) (p[0] | (p[1] << 8)); }
std::uint32_t le32 (const std::uint8_t* p) { return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16) | ((std::uint32_t) p[3] << 24); }
std::uint64_t le64 (const std::uint8_t* p) { return (std::uint64_t) le32 (p) | ((std::uint64_t) le32 (p + 4) << 32); }
std::uint16_t be16 (const std::uint8_t* p) { return (std::uint16_t) ((p[0] << 8) | p[1]); }
std::uint32_t be32 (const std::uint8_t* p) { return ((std::uint32_t) p[0] << 24) | ((std::uint32_t) p[1] << 16) | ((std::uint32_t) p[2] << 8) | (std::uint32_t) p[3]; }
std::string tag4 (const std::uint8_t* p) { return std::string ((const char*) p, 4); }

void putLE (Bytes& b, std::uint64_t v, int n) { for (int i = 0; i < n; ++i) b.push_back ((std::uint8_t) (v >> (8 * i))); }
void putBE (Bytes& b, std::uint64_t v, int n) { for (int i = n - 1; i >= 0; --i) b.push_back ((std::uint8_t) (v >> (8 * i))); }
void putTag (Bytes& b, const char* t) { b.insert (b.end(), t, t + 4); }

struct InFile
{
    std::FILE* f = nullptr;
    std::int64_t size = 0;
    explicit InFile (const fs::path& p) : f (platform::openFile (p, "rb"))
    {
        if (f != nullptr && fseeko (f, 0, SEEK_END) == 0) { size = (std::int64_t) ftello (f); fseeko (f, 0, SEEK_SET); }
    }
    ~InFile() { if (f != nullptr) std::fclose (f); }
    InFile (const InFile&) = delete;
    InFile& operator= (const InFile&) = delete;
    bool at (std::int64_t pos) { return fseeko (f, (off_t) pos, SEEK_SET) == 0; }
    bool read (void* d, std::size_t n) { return std::fread (d, 1, n, f) == n; }
};

// Buffered output that remembers a failure (a full disk shows up at any write, or at close)
struct OutFile
{
    std::FILE* f = nullptr;
    Bytes pending;
    bool failed = false;
    explicit OutFile (const fs::path& p) : f (platform::openFile (p, "wb")) { failed = f == nullptr; }
    ~OutFile() { close(); }
    OutFile (const OutFile&) = delete;
    OutFile& operator= (const OutFile&) = delete;
    void flush()
    {
        if (! failed && ! pending.empty() && std::fwrite (pending.data(), 1, pending.size(), f) != pending.size()) failed = true;
        pending.clear();
    }
    void put (const Bytes& b)
    {
        pending.insert (pending.end(), b.begin(), b.end());
        if (pending.size() >= (1u << 20)) flush();
    }
    bool close()
    {
        if (f == nullptr) return ! failed;
        flush();
        if (std::fclose (f) != 0) failed = true;
        f = nullptr;
        return ! failed;
    }
};

// ---------------------------------------------------------------------------------------------- samples
enum class Coding { unsignedInt, signedInt, float32, float64 };

// Interleaved file samples -> the buffer's channels, from frame `at`. bytesPer = the container size (1..4 for ints).
void decode (const std::uint8_t* src, int frames, int channels, int bytesPer, Coding coding, bool bigEndian, Buffer& out, int at)
{
    constexpr double fullScale = 1.0 / 2147483648.0;   // a left-justified 32-bit value -> -1..1
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c, src += bytesPer)
        {
            float x = 0.0f;
            if (coding == Coding::float32 || coding == Coding::float64)
            {
                std::uint8_t b[8];
                for (int k = 0; k < bytesPer; ++k) b[k] = bigEndian ? src[bytesPer - 1 - k] : src[k];   // -> little-endian
                if (coding == Coding::float32) { std::uint32_t u = le32 (b); float v; std::memcpy (&v, &u, 4); x = v; }
                else { std::uint64_t u = le64 (b); double v; std::memcpy (&v, &u, 8); x = (float) v; }
            }
            else
            {
                std::uint32_t u = 0;   // the sample's bytes placed at the top of 32 bits (left-justified)
                for (int k = 0; k < bytesPer; ++k)
                    u |= (std::uint32_t) (bigEndian ? src[k] : src[bytesPer - 1 - k]) << (24 - 8 * k);
                if (coding == Coding::unsignedInt) u ^= 0x80000000u;   // offset binary -> two's complement
                x = (float) ((double) (std::int32_t) u * fullScale);
            }
            out.setSampleAt (c, at + i, x);
        }
}

void encode (const Buffer& chunk, int n, int bits, bool asFloat, bool bigEndian, Bytes& out)
{
    const int channels = chunk.numChannels(), bytesPer = bits / 8;
    out.clear();
    out.reserve ((std::size_t) n * (std::size_t) channels * (std::size_t) bytesPer);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < channels; ++c)
        {
            const float x = chunk.sampleAt (c, i);
            std::uint32_t u;
            if (asFloat) std::memcpy (&u, &x, 4);
            else u = (std::uint32_t) toFixed (x, bits);
            if (bigEndian) putBE (out, u, bytesPer); else putLE (out, u, bytesPer);
        }
}

// Runs `write` on each chunk of up to chunkFrames frames (a prepared copy); false stops
template <typename Fn>
bool forEachChunk (const Buffer& audio, const ChunkPrep& prep, Fn&& write)
{
    const int channels = audio.numChannels();
    Buffer scratch (channels, std::min (chunkFrames, std::max (1, audio.numFrames())));
    for (int pos = 0; pos < audio.numFrames(); pos += chunkFrames)
    {
        const int n = std::min (chunkFrames, audio.numFrames() - pos);
        for (int c = 0; c < channels; ++c)
            scratch.copyIn (c, 0, audio, c, pos, n);
        Buffer view (scratch.channelPointers(), channels, n);
        if (prep) prep (view);
        if (! write (view, n)) return false;
    }
    return true;
}

// Reads the sample data [from, from + frames x frameBytes) into a new buffer
std::string readSamples (InFile& in, std::int64_t from, std::int64_t frames, int channels, int bytesPer, Coding coding,
                         bool bigEndian, Buffer& out)
{
    if (frames > std::numeric_limits<int>::max())
        return "The file is too long (over " + std::to_string (std::numeric_limits<int>::max()) + " samples).";
    out.resize (channels, (int) frames);
    const int frameBytes = channels * bytesPer;
    const int block = 16384;
    Bytes raw ((std::size_t) block * (std::size_t) frameBytes);
    if (! in.at (from)) return "Reading the audio failed.";
    for (std::int64_t done = 0; done < frames; done += block)
    {
        const int n = (int) std::min<std::int64_t> (block, frames - done);
        if (! in.read (raw.data(), (std::size_t) n * (std::size_t) frameBytes))
            return "Reading the audio failed (the file ends early).";
        decode (raw.data(), n, channels, bytesPer, coding, bigEndian, out, (int) done);
    }
    return {};
}

std::string checkShape (int channels, double rate)
{
    if (channels < 1 || channels > 32) return "Unsupported number of channels: " + std::to_string (channels);
    if (! (rate >= 1000.0 && rate <= 1.0e6)) return "Unsupported sample rate: " + std::to_string ((long long) rate) + " Hz";
    return {};
}

// AIFF keeps its rate as an 80-bit extended float: sign + 15-bit exponent, then a 64-bit mantissa with the integer bit
double fromExtended (const std::uint8_t* p)
{
    const int exponent = ((p[0] & 0x7f) << 8) | p[1];
    std::uint64_t mantissa = 0;
    for (int i = 0; i < 8; ++i) mantissa = (mantissa << 8) | p[2 + i];
    if (exponent == 0 && mantissa == 0) return 0.0;
    return std::ldexp ((double) mantissa, exponent - 16383 - 63);
}

void putExtended (Bytes& b, double v)
{
    if (! (v > 0.0)) { b.insert (b.end(), 10, 0); return; }
    int e = 0;
    const double m = std::frexp (v, &e);                       // v = m x 2^e, m in [0.5, 1)
    putBE (b, (std::uint64_t) (e - 1 + 16383), 2);
    putBE (b, (std::uint64_t) std::ldexp (m, 64), 8);          // the mantissa with its top (integer) bit set
}

// Marker names: UTF-8, cut to at most `limit` bytes without splitting a character
std::string cutUtf8 (const std::string& s, std::size_t limit)
{
    if (s.size() <= limit) return s;
    std::size_t n = limit;
    while (n > 0 && ((unsigned char) s[n] & 0xc0) == 0x80) --n;
    return s.substr (0, n);
}

std::string defaultName (bool region, int number) { return (region ? "Region " : "Marker ") + std::to_string (number); }
} // namespace

std::int32_t toFixed (float x, int bits)
{
    if (! (x == x)) x = 0.0f;   // NaN
    const double top = std::ldexp (1.0, bits - 1);   // the step count for -1..1: 2^(bits-1)
    const double v = std::nearbyint ((double) x * top);
    return (std::int32_t) std::clamp (v, -(top - 1.0), top - 1.0);
}

float fromFixed (std::int32_t v, int bits)
{
    return (float) ((double) v * std::ldexp (1.0, 1 - bits));
}

Container sniff (const fs::path& p)
{
    InFile in (p);
    std::uint8_t h[12] = {};
    if (in.f == nullptr || ! in.read (h, 12)) return Container::unknown;
    const auto id = tag4 (h), kind = tag4 (h + 8);
    if ((id == "RIFF" || id == "RF64" || id == "BW64") && kind == "WAVE") return Container::wav;
    if (id == "FORM" && (kind == "AIFF" || kind == "AIFC")) return Container::aiff;
    if (id == "fLaC") return Container::flac;
    if (tag4 (h).substr (0, 3) == "ID3")   // FLAC files may start with an ID3 tag (libFLAC skips it)
    {
        auto ext = p.extension().string();
        std::transform (ext.begin(), ext.end(), ext.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
        if (ext == ".flac") return Container::flac;
    }
    return Container::unknown;
}

// ================================================================================================ WAV
Decoded readWav (const fs::path& path)
{
    Decoded out;
    InFile in (path);
    std::uint8_t h[12];
    if (in.f == nullptr || ! in.read (h, 12)) { out.error = "Can't open the file."; return out; }
    const bool rf64 = tag4 (h) != "RIFF";
    std::int64_t ds64DataSize = -1;
    int format = 0, channels = 0, bits = 0, blockAlign = 0;
    double rate = 0;
    bool haveFormat = false;
    std::int64_t dataStart = -1, dataSize = 0;
    struct Cue { std::uint32_t id, offset; };
    std::vector<Cue> cues;
    std::map<std::uint32_t, std::string> labels;
    std::map<std::uint32_t, std::uint32_t> lengths;

    for (std::int64_t pos = 12; pos + 8 <= in.size;)
    {
        std::uint8_t ch[8];
        if (! in.at (pos) || ! in.read (ch, 8)) break;
        const auto id = tag4 (ch);
        std::int64_t size = le32 (ch + 4);
        const std::int64_t body = pos + 8;
        if (id == "data")
        {
            if (rf64 && size == 0xffffffff && ds64DataSize >= 0) size = ds64DataSize;
            dataStart = body;
            dataSize = std::min<std::int64_t> (size, in.size - body);   // a cut-off file: what's there
        }
        else if (id == "ds64" || id == "fmt " || id == "cue " || id == "LIST")
        {
            Bytes b ((std::size_t) std::clamp<std::int64_t> (size, 0, std::min<std::int64_t> (in.size - body, 1 << 24)));
            if (! in.read (b.data(), b.size())) break;
            if (id == "ds64" && b.size() >= 16) ds64DataSize = (std::int64_t) le64 (b.data() + 8);
            else if (id == "fmt " && b.size() >= 16)
            {
                format = le16 (b.data());
                channels = le16 (b.data() + 2);
                rate = le32 (b.data() + 4);
                blockAlign = le16 (b.data() + 12);
                bits = le16 (b.data() + 14);
                if (format == 0xfffe && b.size() >= 26) format = le16 (b.data() + 24);   // EXTENSIBLE: the sub-format
                haveFormat = true;
            }
            else if (id == "cue " && b.size() >= 4)
            {
                const std::size_t n = std::min<std::size_t> (le32 (b.data()), (b.size() - 4) / 24);
                for (std::size_t i = 0; i < n; ++i)
                {
                    const auto* p = b.data() + 4 + 24 * i;   // id, position, chunk, chunk start, block start, offset
                    cues.push_back ({ le32 (p), le32 (p + 20) });
                }
            }
            else if (id == "LIST" && b.size() >= 4 && tag4 (b.data()) == "adtl")
                for (std::size_t q = 4; q + 8 <= b.size();)
                {
                    const auto sub = tag4 (b.data() + q);
                    const std::size_t len = std::min<std::size_t> (le32 (b.data() + q + 4), b.size() - q - 8);
                    const auto* p = b.data() + q + 8;
                    if (sub == "labl" && len >= 4)
                    {
                        std::string text ((const char*) p + 4, len - 4);
                        text = text.substr (0, text.find ('\0'));
                        labels[le32 (p)] = text;
                    }
                    else if (sub == "ltxt" && len >= 8)
                        lengths[le32 (p)] = le32 (p + 4);
                    q += 8 + len + (len & 1);
                }
        }
        pos = body + size + (size & 1);
    }

    if (! haveFormat || dataStart < 0) { out.error = "This WAV file is damaged (no format or no audio)."; return out; }
    if (auto e = checkShape (channels, rate); ! e.empty()) { out.error = e; return out; }
    Coding coding;
    if (format == 1 && bits >= 1 && bits <= 32) coding = bits <= 8 ? Coding::unsignedInt : Coding::signedInt;
    else if (format == 3 && bits == 32) coding = Coding::float32;
    else if (format == 3 && bits == 64) coding = Coding::float64;
    else { out.error = "This WAV's encoding isn't supported (format " + std::to_string (format) + ", " + std::to_string (bits) + " bits)."; return out; }
    int bytesPer = (bits + 7) / 8;
    if (blockAlign >= channels * bytesPer && blockAlign % channels == 0 && coding == Coding::signedInt)
        bytesPer = std::min (4, blockAlign / channels);   // e.g. 20-bit samples in 3- or 4-byte containers
    if (auto e = readSamples (in, dataStart, dataSize / (channels * bytesPer), channels, bytesPer, coding, false, out.audio); ! e.empty())
    { out.error = e; return out; }
    out.sampleRate = rate;
    out.bitsPerSample = bits;
    out.floatingPoint = format == 3;

    int number = 0;
    for (const auto& c : cues)
    {
        Marker m;
        m.id = (int) out.markers.size() + 1;
        m.position = c.offset;
        m.length = lengths.count (c.id) ? lengths[c.id] : 0;
        m.name = labels.count (c.id) ? labels[c.id] : std::string();
        ++number;
        if (m.name.empty()) m.name = defaultName (m.isRegion(), number);
        out.markers.push_back (m);
    }
    sortMarkers (out.markers);
    return out;
}

std::string writeWav (const Buffer& audio, double sampleRate, const fs::path& path, int bits, bool asFloat, const Markers& markers,
                      const ChunkPrep& prep)
{
    if (asFloat) bits = 32;
    if (bits != 16 && bits != 24 && bits != 32) return "WAV can't store " + std::to_string (bits) + "-bit audio here.";
    const int channels = audio.numChannels();
    const std::uint64_t frames = (std::uint64_t) audio.numFrames();
    const std::uint64_t dataSize = frames * (std::uint64_t) channels * (std::uint64_t) (bits / 8);

    // Markers: a cue point per marker (its position both as "position" and "sample offset"), a label per marker,
    // and for a region a labelled-text entry holding its length (purpose "rgn ")
    auto sorted = markers;
    sortMarkers (sorted);
    Bytes cue, adtl;
    std::uint32_t count = 0;
    for (const auto& m : sorted)
    {
        if (m.position < 0 || m.position > 0xffffffffLL) continue;
        const std::uint32_t id = ++count;
        putLE (cue, id, 4); putLE (cue, (std::uint64_t) m.position, 4); putTag (cue, "data");
        putLE (cue, 0, 4); putLE (cue, 0, 4); putLE (cue, (std::uint64_t) m.position, 4);
        const auto name = cutUtf8 (m.name, 4096);
        putTag (adtl, "labl"); putLE (adtl, 4 + name.size() + 1, 4); putLE (adtl, id, 4);
        adtl.insert (adtl.end(), name.begin(), name.end()); adtl.push_back (0);
        if ((name.size() + 1) & 1) adtl.push_back (0);
        if (m.isRegion())
        {
            putTag (adtl, "ltxt"); putLE (adtl, 20, 4); putLE (adtl, id, 4);
            putLE (adtl, (std::uint64_t) std::min<std::int64_t> (m.length, 0xffffffffLL), 4);
            putTag (adtl, "rgn "); putLE (adtl, 0, 8);   // country, language, dialect, code page
        }
    }
    Bytes tail;   // after the samples
    if (count > 0)
    {
        putTag (tail, "cue "); putLE (tail, 4 + cue.size(), 4); putLE (tail, count, 4); tail.insert (tail.end(), cue.begin(), cue.end());
        putTag (tail, "LIST"); putLE (tail, 4 + adtl.size(), 4); putTag (tail, "adtl"); tail.insert (tail.end(), adtl.begin(), adtl.end());
    }

    const bool extensible = channels > 2;
    const std::uint16_t code = asFloat ? 3 : 1;
    Bytes fmt;
    putLE (fmt, extensible ? 0xfffe : code, 2); putLE (fmt, (std::uint64_t) channels, 2);
    putLE (fmt, (std::uint64_t) std::llround (sampleRate), 4);
    putLE (fmt, (std::uint64_t) std::llround (sampleRate) * (std::uint64_t) channels * (std::uint64_t) (bits / 8), 4);
    putLE (fmt, (std::uint64_t) (channels * bits / 8), 2); putLE (fmt, (std::uint64_t) bits, 2);
    if (extensible)
    {
        putLE (fmt, 22, 2); putLE (fmt, (std::uint64_t) bits, 2); putLE (fmt, 0, 4);   // valid bits, speaker positions (unset)
        const std::uint8_t guidTail[14] = { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 };
        putLE (fmt, code, 2); fmt.insert (fmt.end(), guidTail, guidTail + 14);
    }
    else if (asFloat)
        putLE (fmt, 0, 2);   // no extra format bytes
    Bytes fact;
    if (asFloat) { putTag (fact, "fact"); putLE (fact, 4, 4); putLE (fact, std::min<std::uint64_t> (frames, 0xffffffffu), 4); }

    const std::uint64_t body = 4 + (8 + fmt.size()) + fact.size() + 8 + dataSize + (dataSize & 1) + tail.size();
    const bool big = body + 36 > 0xffffffffu;   // RF64: sizes in a ds64 chunk
    Bytes head;
    putTag (head, big ? "RF64" : "RIFF"); putLE (head, big ? 0xffffffffu : body, 4); putTag (head, "WAVE");
    if (big)
    {
        putTag (head, "ds64"); putLE (head, 28, 4); putLE (head, body + 36, 8); putLE (head, dataSize, 8); putLE (head, frames, 8); putLE (head, 0, 4);
    }
    putTag (head, "fmt "); putLE (head, fmt.size(), 4); head.insert (head.end(), fmt.begin(), fmt.end());
    head.insert (head.end(), fact.begin(), fact.end());
    putTag (head, "data"); putLE (head, big ? 0xffffffffu : dataSize, 4);

    OutFile out (path);
    if (out.failed) return "Can't write to " + path.parent_path().string();
    out.put (head);
    Bytes samples;
    forEachChunk (audio, prep, [&] (const Buffer& chunk, int n)
    {
        encode (chunk, n, bits, asFloat, false, samples);
        out.put (samples);
        return ! out.failed;
    });
    if (dataSize & 1) out.put (Bytes (1, 0));
    out.put (tail);
    return out.close() ? std::string() : "Writing failed (is the disk full?)";
}

// ================================================================================================ AIFF
Decoded readAiff (const fs::path& path)
{
    Decoded out;
    InFile in (path);
    std::uint8_t h[12];
    if (in.f == nullptr || ! in.read (h, 12)) { out.error = "Can't open the file."; return out; }
    const bool aifc = tag4 (h + 8) == "AIFC";
    int channels = 0, bits = 0;
    std::int64_t declaredFrames = 0, dataStart = -1, dataSize = 0;
    double rate = 0;
    std::string compression = "NONE";
    bool haveCommon = false;
    struct Mark { int id; std::uint32_t position; std::string name; };
    std::vector<Mark> marks;

    for (std::int64_t pos = 12; pos + 8 <= in.size;)
    {
        std::uint8_t ch[8];
        if (! in.at (pos) || ! in.read (ch, 8)) break;
        const auto id = tag4 (ch);
        const std::int64_t size = be32 (ch + 4), body = pos + 8;
        if (id == "SSND" && size >= 8)
        {
            std::uint8_t s[8];
            if (! in.read (s, 8)) break;
            dataStart = body + 8 + be32 (s);
            dataSize = std::clamp<std::int64_t> (std::min<std::int64_t> (size, in.size - body) - 8 - (std::int64_t) be32 (s), 0, in.size);
        }
        else if (id == "COMM" || id == "MARK")
        {
            Bytes b ((std::size_t) std::clamp<std::int64_t> (size, 0, std::min<std::int64_t> (in.size - body, 1 << 24)));
            if (! in.read (b.data(), b.size())) break;
            if (id == "COMM" && b.size() >= 18)
            {
                channels = be16 (b.data());
                declaredFrames = be32 (b.data() + 2);
                bits = be16 (b.data() + 6);
                rate = fromExtended (b.data() + 8);
                if (aifc && b.size() >= 22) compression = tag4 (b.data() + 18);
                haveCommon = true;
            }
            else if (id == "MARK" && b.size() >= 2)
            {
                std::size_t q = 2;
                for (int i = 0, n = be16 (b.data()); i < n && q + 7 <= b.size(); ++i)
                {
                    const std::size_t len = std::min<std::size_t> (b[q + 6], b.size() - q - 7);
                    marks.push_back ({ be16 (b.data() + q), be32 (b.data() + q + 2), std::string ((const char*) b.data() + q + 7, len) });
                    q += 7 + len + ((len + 1) & 1);   // the count byte + text, padded to an even length
                }
            }
        }
        pos = body + size + (size & 1);
    }

    if (! haveCommon || dataStart < 0) { out.error = "This AIFF file is damaged (no format or no audio)."; return out; }
    if (auto e = checkShape (channels, rate); ! e.empty()) { out.error = e; return out; }
    Coding coding = Coding::signedInt;
    bool bigEndian = true;
    int bytesPer = (bits + 7) / 8;
    if (compression == "NONE" || compression == "twos") {}
    else if (compression == "sowt") bigEndian = false;
    else if (compression == "fl32" || compression == "FL32") { coding = Coding::float32; bits = 32; bytesPer = 4; }
    else if (compression == "fl64" || compression == "FL64") { coding = Coding::float64; bits = 64; bytesPer = 8; }
    else { out.error = "This AIFF-C's compression (\"" + compression + "\") isn't supported."; return out; }
    if (coding == Coding::signedInt && (bits < 1 || bits > 32)) { out.error = "Unsupported AIFF sample size: " + std::to_string (bits) + " bits"; return out; }
    const std::int64_t frames = std::min<std::int64_t> (declaredFrames, dataSize / (channels * bytesPer));
    if (auto e = readSamples (in, dataStart, frames, channels, bytesPer, coding, bigEndian, out.audio); ! e.empty())
    { out.error = e; return out; }
    out.sampleRate = rate;
    out.bitsPerSample = bits;
    out.floatingPoint = coding == Coding::float32 || coding == Coding::float64;

    for (std::size_t i = 0; i < marks.size(); ++i)
    {
        Marker m;
        m.id = (int) out.markers.size() + 1;
        m.position = marks[i].position;
        m.name = marks[i].name.empty() ? defaultName (false, (int) i + 1) : marks[i].name;
        out.markers.push_back (m);
    }
    sortMarkers (out.markers);
    return out;
}

std::string writeAiff (const Buffer& audio, double sampleRate, const fs::path& path, int bits, const Markers& markers, const ChunkPrep& prep)
{
    if (bits != 16 && bits != 24 && bits != 32) return "AIFF can't store " + std::to_string (bits) + "-bit audio here.";
    const int channels = audio.numChannels();
    const std::uint64_t frames = (std::uint64_t) audio.numFrames();
    const std::uint64_t dataSize = frames * (std::uint64_t) channels * (std::uint64_t) (bits / 8);

    auto sorted = markers;
    sortMarkers (sorted);
    Bytes mark;
    int count = 0;
    for (const auto& m : sorted)
    {
        if (m.position < 0 || m.position > 0xffffffffLL || count == 0xffff) continue;
        const auto name = cutUtf8 (m.name, 255);
        putBE (mark, (std::uint64_t) ++count, 2); putBE (mark, (std::uint64_t) m.position, 4);
        mark.push_back ((std::uint8_t) name.size()); mark.insert (mark.end(), name.begin(), name.end());
        if ((name.size() + 1) & 1) mark.push_back (0);
    }
    Bytes head;
    const std::uint64_t form = 4 + (8 + 18) + (count > 0 ? 8 + 2 + mark.size() : 0) + (8 + 8 + dataSize) + (dataSize & 1);
    if (form > 0xffffffffu || frames > 0xffffffffu) return "Too long for an AIFF file (4 GB at most): save it as WAV.";
    putTag (head, "FORM"); putBE (head, form, 4); putTag (head, "AIFF");
    putTag (head, "COMM"); putBE (head, 18, 4); putBE (head, (std::uint64_t) channels, 2); putBE (head, frames, 4);
    putBE (head, (std::uint64_t) bits, 2); putExtended (head, sampleRate);
    if (count > 0)
    {
        putTag (head, "MARK"); putBE (head, 2 + mark.size(), 4); putBE (head, (std::uint64_t) count, 2);
        head.insert (head.end(), mark.begin(), mark.end());
    }
    putTag (head, "SSND"); putBE (head, 8 + dataSize, 4); putBE (head, 0, 4); putBE (head, 0, 4);   // offset, block size

    OutFile out (path);
    if (out.failed) return "Can't write to " + path.parent_path().string();
    out.put (head);
    Bytes samples;
    forEachChunk (audio, prep, [&] (const Buffer& chunk, int n)
    {
        encode (chunk, n, bits, false, true, samples);
        out.put (samples);
        return ! out.failed;
    });
    if (dataSize & 1) out.put (Bytes (1, 0));
    return out.close() ? std::string() : "Writing failed (is the disk full?)";
}

// The chunk loop for the FLAC writer (in FlacFiles.cpp)
bool forEachChunkForFlac (const Buffer& audio, const ChunkPrep& prep, const std::function<bool (const Buffer&, int)>& write)
{
    return forEachChunk (audio, prep, write);
}
} // namespace wuv::audiofile
