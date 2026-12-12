// The tone controls of a bass voice, exactly as Jung plays them (moved here from Jung's BassVoice.h and DSP.h in
// ToneCore 1.0.0, so Jung, ToneDoctor and the suggestion all use the same code):
//
//   LOW    a low shelf (slope 1) or a bell (Q 1.0), 40-500 Hz, +-12 dB
//   LoMID  a peaking bell (Q 0.9), 150 Hz - 3 kHz, +-12 dB
//   HiMID  the same, after LoMID
//   the low-pass: a 4-pole "ladder" (24 dB / octave), cutoff and resonance
//
// Each EQ band is an RBJ biquad ("Audio EQ Cookbook") in transposed direct form II, coefficients in double, the
// filter in float. A band at exactly 0 dB is skipped (bit-identical to no band). No JUCE, no allocation: safe on an
// audio thread. Never change a formula here without checking Jung's golden renders (see README, "Rules").

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>

// Exact float comparisons below are intended (a knob "moved" or "at exactly 0 dB"), as in Jung.
#if defined (__clang__)
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Wfloat-equal"
#endif

namespace tonecore
{
inline constexpr float pi = 3.14159265358979f;

// A 4-pole (24 dB/octave) "ladder" low-pass, zero-delay feedback, after the classic transistor ladder (and Mug Synth's
// LadderFilter): soft saturation inside the feedback loop, resonance up to just below self-oscillation, and partial
// bass compensation so resonance doesn't thin the sound. Coefficients are set at control rate. (Jung's dsp::Ladder.)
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

    // The small-signal response (the tanh left out) at `hz`, in dB: for predicting what a cutoff does.
    static double magnitudeDb (double cutoffHz, double resonance, double hz, double sampleRate)
    {
        const double fc = std::clamp (cutoffHz, 20.0, 0.45 * sampleRate);
        const double g = std::tan (3.14159265358979323846 * fc / sampleRate);
        const double k = 3.8 * std::clamp (resonance, 0.0, 1.0);
        const std::complex<double> zi = std::polar (1.0, -2.0 * 3.14159265358979323846 * std::min (hz, 0.499 * sampleRate) / sampleRate);
        const std::complex<double> one (1.0, 0.0);
        const auto stage = g * (one + zi) / ((1.0 + g) * one - (1.0 - g) * zi);   // a bilinear one-pole low-pass (each stage)
        const auto s4 = stage * stage * stage * stage;
        const auto h = (1.0 + 0.3 * k) * s4 / (one + k * s4);
        return 20.0 * std::log10 (std::max (1.0e-12, std::abs (h)));
    }
};

// The settings of the three EQ bands (Jung's bass_lowGain ... bass_hiMidFreq).
struct EqSettings
{
    float lowGainDb = 0.0f;
    float lowFreqHz = 120.0f;
    bool lowBell = false;        // false = shelf
    float loMidGainDb = 0.0f;
    float loMidFreqHz = 800.0f;
    float hiMidGainDb = 0.0f;
    float hiMidFreqHz = 1500.0f;
};

inline constexpr double lowBellQ = 1.0;   // the LOW band's bell
inline constexpr double midQ = 0.9;       // LoMID and HiMID: about 1.5 octaves wide

// One biquad: y = b0 x + z1; z1 = b1 x - a1 y + z2; z2 = b2 x - a2 y.
struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;

    void reset() { z1 = z2 = 0.0f; }

    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    // RBJ peaking EQ (LoMID, HiMID).
    void setPeaking (double gainDb, double hz, double q, double sampleRate)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979323846 * std::clamp (hz, 20.0, 0.45 * sampleRate) / sampleRate;
        const double alpha = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        b0 = (float) ((1.0 + alpha * A) / a0);
        b1 = (float) (-2.0 * std::cos (w) / a0);
        b2 = (float) ((1.0 - alpha * A) / a0);
        a1 = b1;
        a2 = (float) ((1.0 - alpha / A) / a0);
    }

    // RBJ low shelf (slope 1) or peaking EQ with Q 1.0 (the LOW band).
    void setLow (double gainDb, double hz, bool bell, double sampleRate)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979323846 * std::clamp (hz, 20.0, 0.45 * sampleRate) / sampleRate;
        const double cw = std::cos (w), sw = std::sin (w);
        double c0, c1, c2, d0, d1, d2;
        if (bell)
        {
            const double alpha = sw / (2.0 * lowBellQ);
            c0 = 1.0 + alpha * A; c1 = -2.0 * cw; c2 = 1.0 - alpha * A;
            d0 = 1.0 + alpha / A; d1 = -2.0 * cw; d2 = 1.0 - alpha / A;
        }
        else
        {
            const double alpha = sw / 2.0 * std::sqrt (2.0);   // shelf slope S = 1
            const double sA = 2.0 * std::sqrt (A) * alpha;
            c0 = A * ((A + 1.0) - (A - 1.0) * cw + sA);
            c1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
            c2 = A * ((A + 1.0) - (A - 1.0) * cw - sA);
            d0 = (A + 1.0) + (A - 1.0) * cw + sA;
            d1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
            d2 = (A + 1.0) + (A - 1.0) * cw - sA;
        }
        b0 = (float) (c0 / d0); b1 = (float) (c1 / d0); b2 = (float) (c2 / d0);
        a1 = (float) (d1 / d0); a2 = (float) (d2 / d0);
    }

    // This biquad's response at `hz`, in dB.
    double magnitudeDb (double hz, double sampleRate) const
    {
        const std::complex<double> z1i = std::polar (1.0, -2.0 * 3.14159265358979323846 * std::min (hz, 0.499 * sampleRate) / sampleRate);
        const auto num = (double) b0 + (double) b1 * z1i + (double) b2 * z1i * z1i;
        const auto den = 1.0 + (double) a1 * z1i + (double) a2 * z1i * z1i;
        return 20.0 * std::log10 (std::max (1.0e-12, std::abs (num / den)));
    }
};

// LOW, LoMID, HiMID in that order, as Jung's bass voice runs them (after its filter and amp envelope, before its
// compressor). Call update() at control rate (it recomputes a band only when its controls moved), process() per sample.
class BassEq
{
public:
    // Forget the filters' state and the computed coefficients (a new sample rate).
    void prepare()
    {
        low.reset(); lo.reset(); hi.reset();
        lowGainNow = 0.0f;
        loGainNow = 0.0f;
        hiGainNow = 0.0f;
    }

    // Forget only the filters' state (the sound starts from silence).
    void resetState() { low.reset(); lo.reset(); hi.reset(); }

    void update (const EqSettings& s, double sampleRate)
    {
        if (s.loMidGainDb != 0.0f && (s.loMidGainDb != loGainNow || s.loMidFreqHz != loFreqNow))
        {
            loGainNow = s.loMidGainDb;
            loFreqNow = s.loMidFreqHz;
            lo.setPeaking (loGainNow, loFreqNow, midQ, sampleRate);
        }
        if (s.hiMidGainDb != 0.0f && (s.hiMidGainDb != hiGainNow || s.hiMidFreqHz != hiFreqNow))
        {
            hiGainNow = s.hiMidGainDb;
            hiFreqNow = s.hiMidFreqHz;
            hi.setPeaking (hiGainNow, hiFreqNow, midQ, sampleRate);
        }
        if (s.lowGainDb != 0.0f && (s.lowGainDb != lowGainNow || s.lowFreqHz != lowFreqNow || s.lowBell != lowBellNow))
        {
            lowGainNow = s.lowGainDb;
            lowFreqNow = s.lowFreqHz;
            lowBellNow = s.lowBell;
            low.setLow (lowGainNow, lowFreqNow, lowBellNow, sampleRate);
        }
    }

    // Which bands run (a band at exactly 0 dB doesn't): read once per block.
    struct On { bool low, lo, hi; bool any() const { return low || lo || hi; } };
    static On on (const EqSettings& s) { return { s.lowGainDb != 0.0f, s.loMidGainDb != 0.0f, s.hiMidGainDb != 0.0f }; }

    float process (float x, On o)
    {
        if (o.low) x = low.process (x);
        if (o.lo)  x = lo.process (x);
        if (o.hi)  x = hi.process (x);
        return x;
    }

    // The three bands' response at `hz`, in dB (bands at 0 dB count as flat).
    static double magnitudeDb (const EqSettings& s, double hz, double sampleRate)
    {
        double db = 0.0;
        Biquad b;
        if (s.lowGainDb != 0.0f) { b.setLow (s.lowGainDb, s.lowFreqHz, s.lowBell, sampleRate); db += b.magnitudeDb (hz, sampleRate); }
        if (s.loMidGainDb != 0.0f) { b.setPeaking (s.loMidGainDb, s.loMidFreqHz, midQ, sampleRate); db += b.magnitudeDb (hz, sampleRate); }
        if (s.hiMidGainDb != 0.0f) { b.setPeaking (s.hiMidGainDb, s.hiMidFreqHz, midQ, sampleRate); db += b.magnitudeDb (hz, sampleRate); }
        return db;
    }

private:
    Biquad low, lo, hi;
    float lowGainNow = 0.0f, lowFreqNow = 0.0f;
    bool lowBellNow = false;
    float loGainNow = 0.0f, loFreqNow = 0.0f;
    float hiGainNow = 0.0f, hiFreqNow = 0.0f;
};
} // namespace tonecore

#if defined (__clang__)
 #pragma clang diagnostic pop
#endif
