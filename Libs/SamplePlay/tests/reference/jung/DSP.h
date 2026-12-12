// Small DSP building blocks shared by the drum engine. No JUCE dependency, no allocation.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace jung::dsp
{
inline constexpr float pi = 3.14159265358979f;
inline constexpr float twoPi = 2.0f * pi;

inline float dbToGain (float db) { return db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f); }

// Per-sample multiplier that takes a value to 1/1000 (-60 dB) after `ms` milliseconds.
inline float decayCoeff60 (float ms, float sampleRate)
{
    return std::exp (std::log (0.001f) / std::max (1.0f, ms * 0.001f * sampleRate));
}

// Per-sample multiplier with time constant `ms` (falls to 37% after `ms`).
inline float decayCoeffTau (float ms, float sampleRate)
{
    return std::exp (-1.0f / std::max (1.0f, ms * 0.001f * sampleRate));
}

// xorshift32: fast, deterministic white noise in [-1, 1). Reseeding gives the same sequence.
struct Rng
{
    uint32_t state = 0x1234567u;
    void seed (uint32_t s) { state = s != 0 ? s : 0x1234567u; }
    float next()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float) state * (2.0f / 4294967296.0f) - 1.0f;
    }
};

// Zero-delay-feedback state-variable filter (Simper / Cytomic). Stable at any cutoff, with
// simultaneous low-, band- and high-pass outputs. Coefficients are set per block.
struct Svf
{
    float g = 0.0f, k = 2.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;

    // resonance 0..1 -> damping k from 2 (no peak) down to 0.06 (strong peak, still stable)
    void setCoeffs (float cutoffHz, float resonance, float sampleRate)
    {
        const float fc = std::clamp (cutoffHz, 10.0f, 0.45f * sampleRate);
        g = std::tan (pi * fc / sampleRate);
        k = 2.0f - 1.94f * std::clamp (resonance, 0.0f, 1.0f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() { ic1 = ic2 = 0.0f; }

    struct Out { float low, band, high; };

    Out process (float v0)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return { v2, v1, v0 - k * v1 - v2 };
    }
};

// A 4-pole (24 dB/octave) "ladder" low-pass, zero-delay feedback, after the classic transistor
// ladder (and Mug Synth's LadderFilter): soft saturation inside the feedback loop, resonance up to
// just below self-oscillation, and partial bass compensation so resonance doesn't thin the
// sound. Coefficients are set at control rate.
struct Ladder
{
    float s[4] {};
    float G = 0.5f, k = 0.0f;

    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; }

    void setCoeffs (float cutoffHz, float resonance, float sampleRate)
    {
        const float fc = std::clamp (cutoffHz, 20.0f, 0.45f * sampleRate);
        const float g = std::tan (pi * fc / sampleRate);
        G = g / (1.0f + g);
        k = 3.8f * std::clamp (resonance, 0.0f, 1.0f);
    }

    float process (float x)
    {
        const float inv = 1.0f - G;   // = 1 / (1 + g)
        const float S = (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]) * inv;
        const float G4 = G * G * G * G;
        float u = (x - k * S) / (1.0f + k * G4);
        u = std::tanh (u * 0.7f) / 0.7f;   // gentle: a full-scale sample is only slightly compressed
        float y = u;
        for (auto& state : s)
        {
            const float v = (y - state) * G;
            const float lp = v + state;
            state = lp + v;
            y = lp;
        }
        return y * (1.0f + 0.3f * k);
    }
};

// Soft saturation with a smooth blend from clean (0) to heavy (1). Unity gain for small
// signals at drive 0; peaks stay near 1 at full drive.
inline float drive (float x, float amount)
{
    if (amount <= 0.0f)
        return x;
    const float g = 1.0f + amount * 9.0f;
    return (1.0f - amount) * x + amount * std::tanh (g * x) / std::tanh (g);
}
} // namespace jung::dsp
