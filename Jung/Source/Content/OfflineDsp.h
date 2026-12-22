// The offline tools the factory library is made with (1.0.2, plain C++; the makeasound plan, step 2): a stereo sound
// in memory, a biquad filter, a room reverb, a seeded random sequence and a text hash. The library's files were made
// with these exact numbers since 0.2.0, so each gives exactly the samples the files hold (tests compare them, value
// for value, with the code that made them first):
//   Sound      channels of float frames; gain and mixing through Apple's Accelerate (vDSP), as the files were made
//   Biquad     the RBJ cookbook shapes (low / high pass, peak, high shelf), coefficients worked out in double and kept as
//              float, run in transposed direct form II
//   RoomReverb Jezar's Freeverb (public domain): 8 parallel combs and 4 allpasses per side, the right side 23 samples
//              longer, a feedback / damping / gain mapping and a fixed input gain of 0.015
//   Lcg        the 48-bit linear congruential sequence (multiplier 0x5DEECE66D, increment 11) that seeds the breaks' timing
//   textHash   h = 31 h + c over the text's code points (32 bits): a break's name seeds its humanising

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace jung::offline
{
// A gain from decibels, as the library's levels were set (float arithmetic, 10^(dB / 20); -100 dB and below: silence).
float gainFromDb (float db);

class Sound
{
public:
    Sound() = default;
    Sound (int channels, int frames) { reset (channels, frames); }

    int channels() const { return (int) data.size(); }
    int frames() const { return length; }
    float* write (int ch) { return data[(size_t) ch].data(); }
    const float* read (int ch) const { return data[(size_t) ch].data(); }
    float at (int ch, int i) const { return data[(size_t) ch][(size_t) i]; }
    void set (int ch, int i, float v) { data[(size_t) ch][(size_t) i] = v; }

    void reset (int channels, int frames);   // that many silent channels and frames
    void resize (int frames);                // keeps what fits, new frames are silent
    void silence();                          // every sample 0
    void silence (int ch, int start, int count);

    // Every sample of every channel times g (nothing changes at exactly 1).
    void gain (float g);
    // Fades channel `ch` from g0 to g1 over `count` frames (a straight line, stepped per frame).
    void fade (int ch, int start, int count, float g0, float g1);
    // dst[at..] += src x g (or = src when g is 1 and dst is new).
    void mix (int ch, int at, const Sound& src, int srcCh, int srcStart, int count, float g = 1.0f);
    // dst[at..] = src.
    void copy (int ch, int at, const Sound& src, int srcCh, int srcStart, int count);
    float peak (int ch, int start, int count) const;   // the largest magnitude
    float rms (int ch, int start, int count) const;

    std::vector<std::vector<float>> data;
private:
    int length = 0;
};

struct BiquadShape
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;   // normalised by a0

    static BiquadShape lowPass (double rate, double hz, double q = 0.70710678118654752440);
    static BiquadShape highPass (double rate, double hz, double q = 0.70710678118654752440);
    static BiquadShape peak (double rate, double hz, double q, float gain);
    static BiquadShape highShelf (double rate, double hz, double q, float gain);
};

class Biquad
{
public:
    explicit Biquad (const BiquadShape& s = {}) : shape (s) {}
    void process (float* samples, int count);   // in place
    void clear() { z1 = z2 = 0.0f; }
private:
    BiquadShape shape;
    float z1 = 0.0f, z2 = 0.0f;
};

class RoomReverb
{
public:
    struct Settings { float roomSize = 0.5f, damping = 0.5f, wet = 0.33f, dry = 0.4f, width = 1.0f; };
    RoomReverb (const Settings&, double rate);
    void process (float* left, float* right, int count);

private:
    struct Line
    {
        std::vector<float> buffer;
        int index = 0;
        float last = 0.0f;
    };
    float comb (Line&, float input);
    static float allpass (Line&, float input);

    Line combs[2][8], allpasses[2][4];
    float damp, feedback, dryGain, wet1, wet2;
    static constexpr float inputGain = 0.015f;
};

class Lcg
{
public:
    explicit Lcg (int64_t seed) : state (seed) {}
    int next();                 // 32 random bits
    double nextUnit();          // 0 <= x < 1
    float nextUnitFloat();      // 0 <= x < 1
private:
    int64_t state;
};

int textHash (std::string_view utf8);
} // namespace jung::offline
