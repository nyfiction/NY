// echoscan <file.wav> [--from s] [--to s] [--bpm n] [--band lo hi]: the delay effects in a stereo mix (EchoScan).
// Reads 16 / 24 / 32-bit integer and 32-bit float WAV files.
#include "EchoScan/EchoScan.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

static bool readWav (const char* path, std::vector<float>& L, std::vector<float>& R, double& rate)
{
    std::ifstream f (path, std::ios::binary);
    if (! f) return false;
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    if (d.size() < 12 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0) return false;
    auto u16 = [&] (size_t p) { return (uint32_t) (uint8_t) d[p] | ((uint32_t) (uint8_t) d[p + 1] << 8); };
    auto u32 = [&] (size_t p) { return u16 (p) | (u16 (p + 2) << 16); };
    int format = 0, channels = 0, bits = 0;
    size_t p = 12;
    while (p + 8 <= d.size())
    {
        const size_t size = u32 (p + 4), body = p + 8;
        if (std::memcmp (d.data() + p, "fmt ", 4) == 0)
        {
            format = (int) u16 (body); channels = (int) u16 (body + 2); rate = u32 (body + 4); bits = (int) u16 (body + 14);
            if (format == 0xFFFE && size >= 26) format = (int) u16 (body + 24);   // extensible: the sub-format
        }
        else if (std::memcmp (d.data() + p, "data", 4) == 0 && channels > 0)
        {
            const size_t bytes = (size_t) bits / 8, frames = std::min (size, d.size() - body) / (bytes * (size_t) channels);
            L.resize (frames); R.resize (frames);
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < std::min (channels, 2); ++c)
                {
                    const size_t q = body + (i * (size_t) channels + (size_t) c) * bytes;
                    float v = 0.0f;
                    if (format == 3 && bits == 32) std::memcpy (&v, d.data() + q, 4);
                    else if (bits == 16) v = (float) (int16_t) u16 (q) / 32768.0f;
                    else if (bits == 24) v = (float) ((int32_t) (u32 (q) << 8) >> 8) / 8388608.0f;
                    else if (bits == 32) v = (float) ((double) (int32_t) u32 (q) / 2147483648.0);
                    (c == 0 ? L : R)[i] = v;
                }
            if (channels == 1) R = L;
            return true;
        }
        p = body + size + (size & 1);
    }
    return false;
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "echoscan <file.wav> [--from s] [--to s] [--bpm n] [--band lo hi]\n");
        return 2;
    }
    ny::echoscan::Settings set;
    for (int i = 2; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::atof (argv[++i]) : 0.0; };
        if (a == "--from") set.from = next();
        else if (a == "--to") set.to = next();
        else if (a == "--bpm") set.bpm = next();
        else if (a == "--band") { set.lowHz = next(); set.highHz = next(); }
        else { std::fprintf (stderr, "unknown option %s\n", a.c_str()); return 2; }
    }
    std::vector<float> L, R;
    double rate = 0.0;
    if (! readWav (argv[1], L, R, rate)) { std::fprintf (stderr, "can't read %s\n", argv[1]); return 1; }
    const auto r = ny::echoscan::scan (L.data(), R.data(), L.size(), rate, set);
    std::fputs (ny::echoscan::report (r, set).c_str(), stdout);
    return 0;
}
