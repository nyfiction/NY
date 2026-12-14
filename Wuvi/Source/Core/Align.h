#pragma once
// Measuring the delay between two recordings of the same sound (the owner, 2026-12-13): a webcam's microphone and an
// audio interface hear the same voice, but each device adds its own delay. Before recording, Wuvi takes the last few
// seconds of both and finds the shift that lines them up best (cross-correlation): coarse on a low-passed, decimated
// copy, then to the sample at the full rate. The later track is then written that much earlier.
#include <vector>

namespace wuvi::align
{
struct Result
{
    int lag = 0;                 // samples: b is `lag` samples later than a (negative: earlier)
    double confidence = 0.0;     // the peak's normalised correlation (0..1); below ~0.3 the measure means little
    bool found = false;          // a clear peak, and enough sound in both
};

// a and b: the same moment's audio from two sources, at one sample rate (b may be resampled first), equal length.
// maxLag: the largest delay looked for, in samples.
Result measure (const std::vector<float>& a, const std::vector<float>& b, int maxLag);

// The same by loudness (the owner's synth, 2026-12-13: a tonal sound repeats its wave every few ms, so the waves
// match equally well at many shifts and `measure` finds nothing clear; their loudness, rising and falling with the
// notes, still matches at one shift). 1 ms steps; to within a few ms.
Result measureByLoudness (const std::vector<float>& a, const std::vector<float>& b, double rate, int maxLag);

// RMS level (for "is there enough sound to measure?")
double rms (const std::vector<float>&);

// Linear resampling to another rate (for two sources at different rates)
std::vector<float> resample (const std::vector<float>&, double fromRate, double toRate);

// A camera's picture delay against its own microphone (the owner, 2026-12-13). Measured from claps in front of it,
// one clap at a time: each clap's sound onset, and in the picture the moment the hands' motion stops (the strongest
// fall of the motion after a rise, near the sound; placed between frames where it falls through half its height).
// The delay is the median over the claps; their spread (median absolute deviation) says how sure it is.
//   frameTimes: each frame's capture time as stamped (seconds); motion: how much it changed from the frame before
//   audio: mono samples, the first captured at audioStart (same clock), at `rate`
struct PictureDelay
{
    bool found = false;          // at least 3 claps seen and heard, spread within 60 ms
    double seconds = 0;          // the picture is this much later than the sound
    double spread = 0;           // seconds
    int onsets = 0;              // claps heard
    int used = 0;                // claps also seen (a stop of motion near them)
    double score = 0;            // 0..1: how consistent (1 - spread / 0.1)
};
PictureDelay measurePictureDelay (const std::vector<double>& frameTimes, const std::vector<double>& motion,
                                  const std::vector<float>& audio, double audioStart, double rate,
                                  double minDelay = -0.15, double maxDelay = 0.4);
} // namespace wuvi::align
