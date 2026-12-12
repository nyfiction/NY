// Mug Synth's filters as building blocks (EffectsCore 1.2.0, 2026-12-09: the owner wants them here so that Wuv and,
// later, Mug Synth itself use the same code). Header-only and per sample, for a synth voice whose cutoff and resonance
// move on every sample; Wuv's effects (Ladder Filter's Saturated and Vintage styles, the 12 dB Synth Low-pass) are
// built on them.
//
//   Ladder24        24 dB/oct ladder low-pass (Zavalishin's zero-delay-feedback form), tanh on the input, part of the
//                   bass the resonance takes made up                                        (Mug's "24 dB")
//   VintageLadder24 every stage saturating (mystran's non-linear zero-delay solve, Pade tanh), run at 2x between
//                   half-band filters, with fixed per-chain imperfections: stage tolerances (+-3 %), a slow cutoff
//                   wander (+-1.5 %) and a faint noise floor (-110 dB)                      (Mug's "24 dB Vintage")
//   SynthLowPass12  12 dB/oct state-variable low-pass, tanh on the input, emphasis 0..1 -> damping 2 .. 0.15
//                                                                                           (Mug's "12 dB")
//   HighPass12      12 dB/oct state-variable high-pass, Q 0.707 (its coefficient computed once per block)
//   Crossover24     24 dB/oct Linkwitz-Riley split (two Butterworth state-variable sections each side; low + high
//                   sums flat)
//   HalfBand, Upsampler2x, Downsampler2x   the 2x oversampling (63-tap Kaiser-windowed half-band; 31 samples late)
//   Xorshift32, SlowDrift                  the seeded random sources the imperfections use
//
// They reproduce Mug Synth 0.34's results bit for bit (tests/EffectsCoreTests.cpp holds reference outputs): a change
// here changes Mug's presets, so formulas, constants and the order of operations stay as they are unless the owner
// decides otherwise. Seeds: the same seed gives the same imperfections.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace fx::filters
{
inline constexpr float piF = 3.14159265358979323846f;

// ------------------------------------------------------------------------------------------------ random sources
struct Xorshift32
{
    uint32_t state = 0x12345678u;
    explicit Xorshift32 (uint32_t seed = 1) : state (seed != 0 ? seed : 1) {}
    uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
    float bipolar() { return (float) (next() & 0xFFFFFF) / (float) 0x7FFFFF - 1.0f; }    // -1..1
    float unipolar() { return (float) (next() & 0xFFFFFF) / (float) 0xFFFFFF; }         // 0..1
};

// A slow random wander in -1..1: a new target every 0.2-0.6 s, glided to over about 0.5 s
struct SlowDrift
{
    Xorshift32 random;
    float value = 0, target = 0;
    int countdown = 0;
    explicit SlowDrift (uint32_t seed = 7) : random (seed) {}
    float process (double sampleRate)
    {
        if (--countdown <= 0)
        {
            countdown = (int) (sampleRate * (0.2 + 0.4 * random.unipolar()));
            target = random.bipolar();
        }
        value += (target - value) * (float) (2.0 / sampleRate);
        return value;
    }
};

// ------------------------------------------------------------------------------------------------ the filters
inline float corner (float cutoffHz, double sampleRate) { return std::clamp (cutoffHz, 10.0f, (float) sampleRate * 0.45f); }

struct Ladder24
{
    float s[4] {};
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; }
    // k: feedback 0 .. ~4 (Mug: 4 x emphasis); the input already includes any drive
    float process (float x, float cutoffHz, float k, double sampleRate)
    {
        const float g = std::tan (piF * corner (cutoffHz, sampleRate) / (float) sampleRate);
        const float G = g / (1.0f + g), inv = 1.0f / (1.0f + g);
        // the loop solved for this sample (zero delay): the state's contribution, then the input after the feedback
        const float S = G * G * G * s[0] * inv + G * G * s[1] * inv + G * s[2] * inv + s[3] * inv;
        const float G4 = G * G * G * G;
        float y = std::tanh ((x - k * S) / (1.0f + k * G4));
        for (auto& state : s)
        {
            const float v = (y - state) * G, lp = v + state;
            state = lp + v;
            y = lp;
        }
        return y * (1.0f + 0.35f * k);
    }
};

struct SynthLowPass12
{
    float s1 = 0, s2 = 0;
    void reset() { s1 = s2 = 0; }
    // emphasis 0..1
    float process (float x, float cutoffHz, float emphasis, double sampleRate)
    {
        const float g = std::tan (piF * corner (cutoffHz, sampleRate) / (float) sampleRate);
        const float k = 2.0f - 1.85f * emphasis;
        x = std::tanh (x);
        const float hp = (x - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
        const float bp = g * hp + s1;
        s1 = g * hp + bp;
        const float lp = g * bp + s2;
        s2 = g * bp + lp;
        return lp;
    }
};

struct HighPass12
{
    float s1 = 0, s2 = 0;
    void reset() { s1 = s2 = 0; }
    static float coefficient (float cutoffHz, double sampleRate) { return std::tan (piF * corner (cutoffHz, sampleRate) / (float) sampleRate); }
    float process (float x, float g)
    {
        constexpr float k = 1.41421356f;   // 1 / Q
        const float hp = (x - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
        const float bp = g * hp + s1;
        s1 = g * hp + bp;
        const float lp = g * bp + s2;
        s2 = g * bp + lp;
        return hp;
    }
};

struct Crossover24
{
    struct Section   // a Butterworth state-variable section, low- and high-pass at once
    {
        float s1 = 0, s2 = 0;
        void process (float x, float g, float& lp, float& hp)
        {
            constexpr float k = 1.41421356f;
            hp = (x - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            lp = g * bp + s2;
            s2 = g * bp + lp;
        }
    };
    Section first, lowStage, highStage;
    void reset() { first = lowStage = highStage = Section(); }
    // g = HighPass12::coefficient (split frequency, rate)
    void process (float x, float g, float& low, float& high)
    {
        float lp, hp, unused;
        first.process (x, g, lp, hp);
        lowStage.process (lp, g, low, unused);
        highStage.process (hp, g, unused, high);
    }
};

// ------------------------------------------------------------------------------------------------ 2x oversampling
struct HalfBand
{
    static constexpr int taps = 63, half = 16;   // 16 non-zero side taps each side (odd offsets 1..31 from the centre)
    static const float* coefficients()            // the side taps, k = 0..15 <-> offset +-(2k + 1)
    {
        static const auto table = []
        {
            std::array<float, half> c {};
            const double beta = 8.0, mid = (taps - 1) / 2.0;
            auto bessel0 = [] (double x) { double sum = 1, term = 1; for (int k = 1; k < 40; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; } return sum; };
            for (int k = 0; k < half; ++k)
            {
                const double off = 2 * k + 1;
                const double sinc = std::sin (0.5 * 3.14159265358979 * off) / (3.14159265358979 * off);
                const double r = off / mid;
                c[(size_t) k] = (float) (sinc * bessel0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel0 (beta));
            }
            double sum = 0;   // exactly unity at DC: the centre 0.5 plus both sides = 1
            for (auto v : c) sum += 2.0 * v;
            for (auto& v : c) v = (float) (v * 0.5 / sum);
            return c;
        }();
        return table.data();
    }
};

struct Upsampler2x
{
    float buf[2 * 2 * HalfBand::half] {};   // the last 32 inputs, written twice (no wrap while reading)
    int pos = 0;
    void reset() { std::fill (std::begin (buf), std::end (buf), 0.0f); pos = 0; }
    // one sample in, two out at twice the rate
    void process (float x, float& out0, float& out1)
    {
        constexpr int n = 2 * HalfBand::half;
        pos = (pos == 0 ? n : pos) - 1;
        buf[pos] = buf[pos + n] = x;
        const float* h = HalfBand::coefficients();
        const float* xs = buf + pos;   // newest first
        float acc = 0;
        for (int k = 0; k < HalfBand::half; ++k) acc += h[k] * (xs[n / 2 - 1 - k] + xs[n / 2 + k]);
        out0 = 2.0f * acc;      // the interpolated half-way sample
        out1 = xs[n / 2 - 1];   // the input, delayed to line up
    }
};

struct Downsampler2x
{
    float buf[2 * HalfBand::taps + 2] {};
    int pos = 0;
    void reset() { std::fill (std::begin (buf), std::end (buf), 0.0f); pos = 0; }
    // two samples at twice the rate in, one out
    float process (float a, float b)
    {
        constexpr int n = HalfBand::taps + 1;
        pos = (pos == 0 ? n : pos) - 1; buf[pos] = buf[pos + n] = a;
        pos = (pos == 0 ? n : pos) - 1; buf[pos] = buf[pos + n] = b;
        const float* h = HalfBand::coefficients();
        const float* w = buf + pos;   // newest first
        float acc = 0.5f * w[31];
        for (int k = 0; k < HalfBand::half; ++k)
        {
            const int off = 2 * k + 1;
            acc += h[k] * (w[31 - off] + w[31 + off]);
        }
        return acc;
    }
};

// ------------------------------------------------------------------------------------------------ vintage ladder
struct VintageLadder24
{
    float s[4] {};
    float mismatch[4] { 1, 1, 1, 1 };
    Upsampler2x up;
    Downsampler2x down;
    SlowDrift wander;
    Xorshift32 random;
    float wanderDepth = 0.015f, noiseLevel = 3.0e-6f;   // 0 and 0: the filter alone (for measuring)

    explicit VintageLadder24 (uint32_t seed = 9) : wander (seed * 7u + 3u), random (seed * 13u + 1u)
    {
        HalfBand::coefficients();   // the table made now, not on the audio thread
        Xorshift32 r (seed * 101u + 17u);
        for (auto& m : mismatch) m = 1.0f + 0.03f * r.bipolar();
    }
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; up.reset(); down.reset(); }

    // tanh(x) / x by a Pade approximation (exact at 0, meets 1 / |x| at |x| = 3)
    static float tanhOverX (float x)
    {
        const float x2 = x * x;
        return x2 < 9.0f ? (27.0f + x2) / (27.0f + 9.0f * x2) : 1.0f / std::sqrt (x2);
    }

    // k: feedback 0 .. ~4, as Ladder24
    float process (float x, float cutoffHz, float k, double sampleRate)
    {
        const float wobble = 1.0f + wanderDepth * wander.process (sampleRate);
        const float fc = std::clamp (cutoffHz * wobble, 10.0f, (float) sampleRate * 0.45f);
        const float g = std::tan (piF * fc / (float) (2.0 * sampleRate));
        float a, b;
        up.process (x + noiseLevel * random.bipolar(), a, b);
        const float ya = step (a, g, k);
        const float yb = step (b, g, k);
        return down.process (ya, yb) * (1.0f + 0.35f * k);
    }

private:
    float step (float x, float g, float k)
    {
        // each stage's saturation gain from where the state is now; then one linear solve: y4 = A + B u
        const float tIn = tanhOverX (x - k * s[3]);
        float t[4];
        for (int i = 0; i < 4; ++i) t[i] = tanhOverX (s[i]);
        float A = 0, B = 1, tPrev = tIn, aI[4], bI[4];
        for (int i = 0; i < 4; ++i)
        {
            const float gi = g * mismatch[i];
            const float d = 1.0f / (1.0f + gi * t[i]);
            aI[i] = s[i] * d;
            bI[i] = gi * tPrev * d;
            A = aI[i] + bI[i] * A;
            B = bI[i] * B;
            tPrev = t[i];
        }
        const float u = (x - k * A) / (1.0f + k * B);
        float y = u;
        for (int i = 0; i < 4; ++i)
        {
            y = aI[i] + bI[i] * y;
            s[i] = 2.0f * y - s[i];
        }
        return y;
    }
};
} // namespace fx::filters
