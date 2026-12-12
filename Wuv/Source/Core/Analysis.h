#pragma once
// Analysis (M6): the loudness report (EBU R128: integrated, loudness range, momentary / short-term maximum; true
// peak; loudness over time; clipping) and the average spectrum of a stretch of audio.
#include "Loudness.h"
#include "EditOps.h"

namespace wuv
{
struct LoudnessReport
{
    double integrated = -INFINITY;     // LUFS (gated, BS.1770-4)
    double range = 0;                  // LRA in LU (EBU Tech 3342)
    double momentaryMax = -INFINITY;   // LUFS, 400 ms windows
    double shortTermMax = -INFINITY;   // LUFS, 3 s windows
    float samplePeakDb = -INFINITY;    // dBFS
    float truePeakDb = -INFINITY;      // dBTP (4x oversampled)
    float rmsDb = -INFINITY;
    std::int64_t clippedSamples = 0;          // samples at full scale (|x| >= 0.9999), all channels
    std::vector<float> shortTermCurve; // short-term loudness every curveStep seconds (-inf where silent)
    double curveStep = 0.5;
    double seconds = 0;
};
LoudnessReport loudnessReport (const Buffer&, double sampleRate, std::int64_t start, std::int64_t length, int channelMask = -1);

// The highest peak between the samples too (what a D/A converter or an MP3 encoder will see), in dBTP; only the
// loud parts are oversampled, so it is quick on long files
float truePeakDb (const Buffer&, std::int64_t start, std::int64_t length, int channelMask = -1);

// A loudness target to check against
struct LoudnessTarget
{
    std::string name;
    double lufs;             // integrated target (for ACX: the RMS target)
    double tolerance;        // +- LU
    float maxTruePeak;       // dBTP
    bool rmsBased = false;   // ACX
};
const std::vector<LoudnessTarget>& loudnessTargets();

// The average spectrum (Welch: Hann windows, half overlapping) of the masked channels, in dB per FFT bin; a full
// scale sine reads about 0 dB. At most `maxFrames` windows, spread over the range.
std::vector<float> averageSpectrum (const Buffer&, double sampleRate, std::int64_t start, std::int64_t length, int channelMask,
                                   int fftOrder, int maxFrames = 3000);
// "A4 +3 cents" for a frequency
std::string noteName (double hz);
} // namespace wuv
