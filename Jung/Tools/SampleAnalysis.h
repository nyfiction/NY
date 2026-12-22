// Sample analysis for JungTool ("analyze"): loudness, tone and length of one-shots, and tempo of
// loops, so a large collection can be sorted by ear-like numbers. Not shipped in the plugin.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>
#include "../Source/Engine/DSP.h"

namespace jung::analysis
{
struct Features
{
    double rate = 0, seconds = 0;
    int channels = 0;
    float peakDb = -120, rmsDb = -120;
    float sub = 0, low = 0, mid = 0, high = 0;   // energy share: <100 Hz, 100-1k, 1k-6k, >6k
    float attackMs = 0, decayMs = 0;             // peak time; time from peak to -30 dB
    int onsets = 0;                              // for loops
    float bpm = 0;                               // tempo estimate (70..190), 0 = not a loop
    float tailDb = -120;                         // level of the last 50 ms (cut tails / loops)
};

// level in dB, at least -120 (silence)
inline float decibels (float gain) { return gain > 0.0f ? std::max (-120.0f, (float) std::log10 (gain) * 20.0f) : -120.0f; }

inline Features analyse (const std::vector<std::vector<float>>& buf, double rate)
{
    Features f;
    f.rate = rate;
    f.channels = (int) buf.size();
    const int n = buf.empty() ? 0 : (int) buf[0].size();
    f.seconds = n / rate;
    if (n < 16)
        return f;

    std::vector<float> mono ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float s = 0;
        for (size_t c = 0; c < buf.size(); ++c)
            s += buf[c][(size_t) i];
        mono[(size_t) i] = s / (float) buf.size();
    }

    double e = 0, eSub = 0, eLow = 0, eMid = 0, eHigh = 0;
    float pk = 0;
    int pkAt = 0;
    dsp::Svf a, b, c;
    a.setCoeffs (100.0f, 0.0f, (float) rate);
    b.setCoeffs (1000.0f, 0.0f, (float) rate);
    c.setCoeffs (6000.0f, 0.0f, (float) rate);
    for (int i = 0; i < n; ++i)
    {
        const float x = mono[(size_t) i];
        const float l1 = a.process (x).low, l2 = b.process (x).low, l3 = c.process (x).low;
        eSub += l1 * l1;
        eLow += (l2 - l1) * (l2 - l1);
        eMid += (l3 - l2) * (l3 - l2);
        eHigh += (x - l3) * (x - l3);
        e += x * x;
        if (std::abs (x) > pk) { pk = std::abs (x); pkAt = i; }
    }
    const double bands = std::max (1e-12, eSub + eLow + eMid + eHigh);
    f.sub = (float) (eSub / bands); f.low = (float) (eLow / bands);
    f.mid = (float) (eMid / bands); f.high = (float) (eHigh / bands);
    f.peakDb = decibels (pk);
    f.rmsDb = decibels ((float) std::sqrt (e / n));
    f.attackMs = (float) (1000.0 * pkAt / rate);

    // 5 ms RMS frames: decay, tail, onsets, tempo.
    const int hop = std::max (1, (int) (0.005 * rate));
    std::vector<float> env;
    for (int i = 0; i + hop <= n; i += hop)
    {
        double s = 0;
        for (int k = 0; k < hop; ++k)
            s += mono[(size_t) (i + k)] * mono[(size_t) (i + k)];
        env.push_back ((float) std::sqrt (s / hop));
    }
    const float floor = pk * 0.0316f;   // -30 dB
    int last = 0;
    for (int i = 0; i < (int) env.size(); ++i)
        if (env[(size_t) i] > floor) last = i;
    f.decayMs = (float) std::max (0.0, 5.0 * last - f.attackMs);
    float tail = 0;
    for (int i = std::max (0, (int) env.size() - 10); i < (int) env.size(); ++i)
        tail = std::max (tail, env[(size_t) i]);
    f.tailDb = decibels (tail);

    // Onset strength: positive log-energy change.
    std::vector<float> flux (env.size(), 0.0f);
    for (size_t i = 1; i < env.size(); ++i)
    {
        const float d = std::log10 (env[i] + 1e-5f) - std::log10 (env[i - 1] + 1e-5f);
        flux[i] = std::max (0.0f, d);
    }
    for (size_t i = 2; i + 2 < flux.size(); ++i)
        if (flux[i] > 0.25f && flux[i] >= flux[i - 1] && flux[i] >= flux[i + 1] && env[i + 1] > pk * 0.1f)
            ++f.onsets;

    if (f.seconds > 1.2 && f.onsets >= 4)
    {
        // Autocorrelation of the onset curve over beat lengths for 70..190 bpm, preferring
        // tempos that also fit a whole number of beats in the file (loops are cut to bars).
        float best = 0;
        for (double bpm = 70; bpm <= 190; bpm += 0.25)
        {
            const double lagF = 60.0 / bpm / 0.005 * hop / (rate * 0.005);
            const int lag = (int) std::lround (lagF);
            double s = 0;
            for (size_t i = 0; i + (size_t) lag < flux.size(); ++i)
                s += flux[i] * flux[i + (size_t) lag];
            const double beats = f.seconds * bpm / 60.0;
            const double fit = 1.0 - 0.5 * std::min (1.0, std::abs (beats - std::round (beats)) * 4.0);
            if (s * fit > best) { best = (float) (s * fit); f.bpm = (float) bpm; }
        }
    }
    return f;
}
} // namespace jung::analysis
