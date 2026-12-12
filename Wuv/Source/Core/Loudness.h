#pragma once
// Levels: peak, RMS and loudness (EBU R128 / ITU-R BS.1770-4 integrated LUFS), for Normalize, the statistics and
// the meters.
#include "EditOps.h"

namespace wuv
{
// The K-weighting filter (BS.1770: a high shelf then a high-pass) for one channel at any sample rate
class KWeighting
{
public:
    void prepare (double sampleRate);
    void reset() { z1a = z2a = z1b = z2b = 0.0; }
    float process (float x);
private:
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;   // shelf
    double c0 = 1, c1 = -2, c2 = 1, d1 = 0, d2 = 0;  // high-pass
    double z1a = 0, z2a = 0, z1b = 0, z2b = 0;
};

// Integrated loudness of [start, start + length) of the channels in channelMask (-1 = all), in LUFS; -inf if silent.
// Channels are weighted 1.0 (mono / stereo; surround's weights are not applied).
double integratedLufs (const Buffer&, double sampleRate, std::int64_t start, std::int64_t length,
                       int channelMask = -1);

struct Levels
{
    float peak = 0.0f;   // linear, the largest |sample| of the channels counted
    float rms = 0.0f;    // linear
};
Levels measure (const Buffer&, std::int64_t start, std::int64_t length, int channelMask = -1);

inline float toDb (float linear) { return linear > 0.0f ? 20.0f * std::log10 (linear) : -std::numeric_limits<float>::infinity(); }
inline float fromDb (float db) { return std::pow (10.0f, db / 20.0f); }

// Audiobook check against ACX (Audible) rules: RMS between -23 and -18 dB, peaks at or under -3 dBFS, noise floor
// (the quietest half second) at or under -60 dB. Digital silence there is flagged: ACX wants room tone, not silence.
struct AcxReport
{
    float rmsDb = -200, peakDb = -200, noiseFloorDb = -200;
    bool rmsOk = false, peakOk = false, noiseOk = false, digitalSilence = false;
    bool passes() const { return rmsOk && peakOk && noiseOk; }
};
AcxReport acxCheck (const Buffer&, double sampleRate);
} // namespace wuv
