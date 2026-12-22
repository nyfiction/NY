// The inputs of the frozen comparisons (1.1.0, the tests leave JUCE).
//
// Until 1.1.0 some tests compared Jung's plain code with JUCE's results directly (PlainCoreTests, EngineSplitTests,
// OfflineDspTests in the old Tests/JungTests.cpp). Before JUCE went, its results for exactly these inputs were written
// into the files beside this header (the old test file's "Freeze" suite, run once with $JUNG_FREEZE_DIR set); the plain
// suites (Tests/Suites/Plain.cpp) now compare with those files. Both sides make their inputs here, so they are the same
// inputs, draw for draw: a fixed-seed random sequence of our own (never a library's, whose sequence may change).
//
// Large results are kept as a 64-bit FNV-1a hash of all of them (hashes.txt) plus the first few in full (for a readable
// failure). Changing anything here changes the inputs: the frozen files would no longer match, and JUCE can't make them
// again. Don't.

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace freeze
{
// SplitMix64: a fixed sequence for a seed.
struct Sequence
{
    explicit Sequence (uint64_t seed) : state (seed) {}
    uint64_t next()
    {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double unit() { return (double) (next() >> 11) * (1.0 / 9007199254740992.0); }       // 0 <= x < 1
    float unitFloat() { return (float) (next() >> 40) * (1.0f / 16777216.0f); }          // 0 <= x < 1
    int below (int n) { return n <= 0 ? 0 : (int) (next() % (uint64_t) n); }
    bool flip() { return (next() & 1) != 0; }
private:
    uint64_t state;
};

// FNV-1a, 64 bits
struct Hash
{
    uint64_t h = 14695981039346656037ull;
    void bytes (const void* data, size_t n)
    {
        const auto* p = static_cast<const unsigned char*> (data);
        for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    }
    void text (std::string_view s) { bytes (s.data(), s.size()); const char end = 0; bytes (&end, 1); }
    void f32 (float v) { bytes (&v, sizeof v); }
    void f64 (double v) { bytes (&v, sizeof v); }
    void i64 (int64_t v) { bytes (&v, sizeof v); }
    std::string hex() const
    {
        static const char* digits = "0123456789abcdef";
        std::string s (16, '0');
        for (int i = 0; i < 16; ++i) s[(size_t) i] = digits[(h >> (60 - 4 * i)) & 15];
        return s;
    }
};

inline std::string bitsHex (float v)
{
    uint32_t u;
    std::memcpy (&u, &v, 4);
    static const char* digits = "0123456789abcdef";
    std::string s (8, '0');
    for (int i = 0; i < 8; ++i) s[(size_t) i] = digits[(u >> (28 - 4 * i)) & 15];
    return s;
}

//------------------------------------------------------------------------------
// PlainCore: natural order. The names of the random part (the factory names and the fixed extras are added by the
// freezing suite and kept in natural_order.txt itself).
inline std::vector<std::string> randomNames()
{
    Sequence rng (7);
    const std::string alphabet = "aAbB 019_-./:()+zZ";
    std::vector<std::string> names;
    for (int i = 0; i < 3000; ++i)
    {
        std::string r;
        for (int k = rng.below (9); --k >= 0;) r += alphabet[(size_t) rng.below ((int) alphabet.size())];
        names.push_back (r);
    }
    return names;
}

// PlainCore: JSON numbers (20000, as before)
inline std::vector<double> jsonNumbers()
{
    Sequence rng (3);
    std::vector<double> v;
    for (int i = 0; i < 20000; ++i)
        v.push_back ((rng.unit() - 0.5) * std::pow (10.0, rng.below (16) - 8));
    return v;
}
inline constexpr int jsonNumbersShown = 500;   // written out in full in json_numbers.txt

// PlainCore: the kits whose JSON text is kept (all of them would be 270 KB): a sampled, a synth, a break and a funk kit
inline const std::vector<std::string>& frozenKits() { static const std::vector<std::string> v { "classic", "pushy", "techstep", "metermaid" }; return v; }
inline constexpr int xmlTrees = 40;

// PlainCore: the zip check's audio and manifest
inline std::vector<uint8_t> zipAudio()
{
    std::vector<uint8_t> a;
    for (int i = 0; i < 50000; ++i) a.push_back ((uint8_t) (char) (i * 7));
    return a;
}
inline const char* zipManifest() { return "{\r\n  \"format\": \"jung-bundle\"\r\n}"; }

// A zip archive with every entry's modification time and date zeroed (local and central headers), to compare archives
// made at different times. Unchanged if it isn't a zip with an end-of-directory record.
inline std::vector<uint8_t> zipWithoutTimes (std::vector<uint8_t> z)
{
    auto u16 = [&] (size_t at) { return (uint32_t) z[at] | ((uint32_t) z[at + 1] << 8); };
    auto u32 = [&] (size_t at) { return u16 (at) | (u16 (at + 2) << 16); };
    if (z.size() < 22) return z;
    size_t end = z.size() - 22;
    while (end > 0 && u32 (end) != 0x06054b50u) --end;
    if (u32 (end) != 0x06054b50u) return z;
    const uint32_t count = u16 (end + 10);
    size_t at = u32 (end + 16);
    for (uint32_t i = 0; i < count && at + 46 <= z.size() && u32 (at) == 0x02014b50u; ++i)
    {
        for (int b = 12; b < 16; ++b) z[at + (size_t) b] = 0;
        const size_t local = u32 (at + 42);
        if (local + 30 <= z.size() && u32 (local) == 0x04034b50u)
            for (int b = 10; b < 14; ++b) z[local + (size_t) b] = 0;
        at += 46 + u16 (at + 28) + u16 (at + 30) + u16 (at + 32);
    }
    return z;
}

inline const std::vector<const char*>& legalNameInputs()
{
    static const std::vector<const char*> v { "My Bass", " Bass: take 2 ", "a/b\\c", "What?*", "  ", "Kick #1, soft", "x.wav" };
    return v;
}
inline const std::vector<const char*>& wordNames()
{
    static const std::vector<const char*> v { "Drum Kick Funky", "Drum Break Jungle 6 Kick", "Drum Hihat Open Pedal Funky", "Kicker", "808 Sub", "Drum Ride-Bell" };
    return v;
}
inline const std::vector<const char*>& words()
{
    static const std::vector<const char*> v { "Kick", "Hihat", "808", "Ride", "Bell" };
    return v;
}

//------------------------------------------------------------------------------
// EngineSplit: the parameter arithmetic. One sequence over every parameter in table order: for k in 0..399, n = k / 100
// for k < 101, else a draw in [-0.1, 1.1); then x = start + span x a draw in [-0.1, 1.1). The text for every 4th k.
struct ConversionInputs { std::vector<float> n, x01; };   // x01: the draw for x (x = start + span * x01)
inline constexpr int conversionsPerParameter = 400;
inline ConversionInputs conversionInputs (Sequence& rng)
{
    ConversionInputs in;
    for (int k = 0; k < conversionsPerParameter; ++k)
    {
        in.n.push_back (k < 101 ? (float) k / 100.0f : rng.unitFloat() * 1.2f - 0.1f);
        in.x01.push_back (rng.unitFloat() * 1.2f - 0.1f);
    }
    return in;
}
inline constexpr uint64_t conversionSeed = 11, storeSeed = 12;
// The plain store: 50 normalised values per parameter, in [-0.05, 1.05)
inline constexpr int storeValuesPerParameter = 50;
inline float storeValue (Sequence& rng) { return rng.unitFloat() * 1.1f - 0.05f; }

// EngineSplit: numbers as the song writes them
inline const std::vector<double>& fixedXmlNumbers()
{
    static const std::vector<double> v { 0.0, -0.0, 1.0, -1.0, 0.5, 72.0, -60.0, 20000.0, 1.0e6, 1.5e6, -2.5e-7, 1.0e-5, 9.99e-6,
                                         123456.789, 999999.5, 0.1, 0.30000001192092896, 1.0e-300, 1.0e300 };
    return v;
}
inline std::vector<double> xmlNumbers()   // 200000, as before
{
    Sequence rng (13);
    std::vector<double> v;
    for (int k = 0; k < 200000; ++k)
    {
        const int kind = k % 4;
        v.push_back (kind == 0 ? (double) (float) (rng.unit() * 2.0 - 1.0) * std::pow (10.0, rng.below (14) - 7)
                   : kind == 1 ? (rng.unit() * 2.0 - 1.0) * std::pow (10.0, rng.below (20) - 10)
                   : kind == 2 ? (double) (float) (rng.unit() * 40000.0 - 20000.0)
                               : (double) rng.below (2000000) - 1000000.0);
    }
    return v;
}
inline constexpr int xmlNumbersShown = 1000;

// EngineSplit: packed bytes, 3000 blocks (up to 8 bytes for the first 100, then up to 4000)
inline std::vector<std::vector<uint8_t>> packedBlocks()
{
    Sequence rng (14);
    std::vector<std::vector<uint8_t>> blocks;
    for (int k = 0; k < 3000; ++k)
    {
        std::vector<uint8_t> b ((size_t) rng.below (k < 100 ? 8 : 4000));
        for (auto& x : b) x = (uint8_t) rng.below (256);
        blocks.push_back (std::move (b));
    }
    return blocks;
}
inline constexpr int packedShown = 100;   // the small blocks; the rest by hash

// EngineSplit: the songs (presets by name; the setup is in the suites)
// 1.7.0: the frozen songs list every preset of the time in their key tables, so they are kept with the local presets
// (Content/Private/Fixtures: song_save_*.bin, song_load_*.bin / .txt and these lists); the downloads' builds check none.
#if JUNG_LOCAL_PRESETS
#include "../../Content/Private/Fixtures/FrozenSongs.inc"
#else
inline const std::vector<std::string>& savedSongPresets() { static const std::vector<std::string> v; return v; }
inline const std::vector<std::string>& loadedSongPresets() { static const std::vector<std::string> v; return v; }
#endif

//------------------------------------------------------------------------------
// OfflineDsp
inline std::vector<float> noise (Sequence& rng, int n)
{
    std::vector<float> v ((size_t) n);
    for (auto& x : v)
    {
        const float a = rng.unitFloat() * 2.0f - 1.0f;
        x = a * (rng.flip() ? 1.0f : 1.0e-3f);
    }
    return v;
}

struct BiquadCase { int which = 0; double rate = 44100.0, hz = 1000.0, q = 0.7; float gainDb = 0.0f; std::vector<float> input; };
inline std::vector<BiquadCase> biquadCases()   // which: 0 low pass, 1 high pass, 2 peak, 3 high shelf; 3000 samples in 1000 + 2000
{
    Sequence rng (21);
    std::vector<BiquadCase> cases;
    for (int k = 0; k < 200; ++k)
    {
        BiquadCase c;
        c.rate = k % 3 == 0 ? 44100.0 : (k % 3 == 1 ? 48000.0 : 22050.0 + k);
        c.hz = 20.0 + rng.unit() * (c.rate * 0.45 - 20.0);
        c.q = 0.3 + rng.unit() * 3.0;
        c.gainDb = (float) (rng.unit() * 36.0 - 18.0);
        c.which = k % 4;
        c.input = noise (rng, 3000);
        cases.push_back (std::move (c));
    }
    return cases;
}
inline std::vector<float> defaultQInput() { Sequence rng (22); return noise (rng, 2000); }   // low pass 100 Hz and high pass 5 kHz at 44.1 kHz

struct ReverbCase { float roomSize, damping, wet, dry, width; std::vector<float> left, right; };
inline std::vector<ReverbCase> reverbCases()   // 12 x 30000 samples at 44.1 kHz
{
    Sequence rng (23);
    std::vector<ReverbCase> cases;
    for (int k = 0; k < 12; ++k)
    {
        ReverbCase c;
        c.roomSize = rng.unitFloat();
        c.damping = rng.unitFloat();
        c.wet = rng.unitFloat() * 0.5f;
        c.dry = 1.0f - c.wet * 0.5f;
        c.width = rng.unitFloat();
        c.left = noise (rng, 30000);
        c.right = noise (rng, 30000);
        cases.push_back (std::move (c));
    }
    return cases;
}

inline const std::vector<const char*>& hashTexts()
{
    static const std::vector<const char*> v { "", "Drum Break Jungle", "Drum Break Two-Step 3", "Pushy_Break_A_180", "caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x8e\xb5" };
    return v;
}
inline constexpr int lcgDraws = 10000;   // per text: kind i % 3 = 0 a 32-bit int, 1 a double, 2 a float
inline std::vector<float> decibelInputs()
{
    Sequence rng (24);
    std::vector<float> v;
    for (int i = 0; i < 20000; ++i) v.push_back (rng.unitFloat() * 240.0f - 160.0f);
    return v;
}

// Sound: 50 cases of two stereo sounds and the operations in the suites (see Plain.cpp)
struct SoundCase { int n = 0; std::vector<float> a[2], src[2]; float g = 1.0f; int at = 0, count = 0; };
inline std::vector<SoundCase> soundCases()
{
    Sequence rng (25);
    std::vector<SoundCase> cases;
    for (int k = 0; k < 50; ++k)
    {
        SoundCase c;
        c.n = 500 + rng.below (5000);
        for (int ch = 0; ch < 2; ++ch) c.a[ch] = noise (rng, c.n);
        for (int ch = 0; ch < 2; ++ch) c.src[ch] = noise (rng, c.n);
        c.g = rng.unitFloat() * 2.0f;
        c.at = rng.below (c.n / 2);
        c.count = c.n / 2 - 1;
        cases.push_back (std::move (c));
    }
    return cases;
}
} // namespace freeze
