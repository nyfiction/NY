// WAV files for DeepFuzz's offline tools (as DeepLab's): reads 16 / 24-bit and 32-bit float, writes 32-bit float.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace wav
{
struct Audio
{
    double rate = 48000;
    std::vector<std::vector<float>> ch;   // 1 or 2
    int frames() const { return ch.empty() ? 0 : (int) ch[0].size(); }
};

inline bool readWav (const std::string& path, Audio& a)
{
    std::ifstream f (path, std::ios::binary);
    if (! f) return false;
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    if (d.size() < 12 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0) return false;
    int fmtTag = 0, channels = 0, bits = 0;
    size_t pos = 12;
    auto u16 = [&] (size_t p) { return (int) (uint8_t) d[p] | ((int) (uint8_t) d[p + 1] << 8); };
    auto u32 = [&] (size_t p) { return (uint32_t) u16 (p) | ((uint32_t) u16 (p + 2) << 16); };
    while (pos + 8 <= d.size())
    {
        const std::string id (d.data() + pos, 4);
        const uint32_t size = u32 (pos + 4);
        const size_t body = pos + 8;
        if (id == "fmt ")
        {
            fmtTag = u16 (body);
            channels = u16 (body + 2);
            a.rate = u32 (body + 4);
            bits = u16 (body + 14);
            if (fmtTag == 0xFFFE && size >= 26) fmtTag = u16 (body + 24);   // extensible: its sub-format
        }
        else if (id == "data" && channels > 0)
        {
            const int bytes = bits / 8;
            const size_t n = std::min<size_t> (size, d.size() - body) / (size_t) (bytes * channels);
            a.ch.assign ((size_t) channels, std::vector<float> (n));
            for (size_t i = 0; i < n; ++i)
                for (int c = 0; c < channels; ++c)
                {
                    const char* s = d.data() + body + (i * (size_t) channels + (size_t) c) * (size_t) bytes;
                    float v = 0;
                    if (fmtTag == 3 && bits == 32) std::memcpy (&v, s, 4);
                    else if (bits == 16) v = (float) (int16_t) ((uint8_t) s[0] | ((uint8_t) s[1] << 8)) / 32768.0f;
                    else if (bits == 24)
                    {
                        int32_t x = (int32_t) ((uint32_t) (uint8_t) s[0] << 8 | (uint32_t) (uint8_t) s[1] << 16 | (uint32_t) (uint8_t) s[2] << 24);
                        v = (float) (x >> 8) / 8388608.0f;
                    }
                    a.ch[(size_t) c][i] = v;
                }
            return true;
        }
        pos = body + size + (size & 1);
    }
    return false;
}

inline bool writeWav (const std::string& path, const Audio& a)
{
    std::ofstream f (path, std::ios::binary);
    if (! f) return false;
    const uint32_t ch = (uint32_t) a.ch.size(), n = (uint32_t) a.frames(), bytes = n * ch * 4;
    auto put32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto put16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); put32 (36 + bytes); f.write ("WAVE", 4);
    f.write ("fmt ", 4); put32 (16); put16 (3); put16 ((uint16_t) ch); put32 ((uint32_t) a.rate);
    put32 ((uint32_t) a.rate * ch * 4); put16 ((uint16_t) (ch * 4)); put16 (32);
    f.write ("data", 4); put32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t c = 0; c < ch; ++c) f.write ((const char*) &a.ch[c][i], 4);
    return true;
}
} // namespace wav
