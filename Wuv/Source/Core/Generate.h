#pragma once
// Generators and mixing (M8): tones (sine, square, sawtooth, triangle), noise (white, pink, brown), a sweep (a
// tone gliding from one frequency to another, evenly in pitch), each with 5 ms fades so they start and end without
// a click; and Paste Mix (one buffer mixed into another).
#include "EditOps.h"

namespace wuv
{
enum class Waveform { sine, square, sawtooth, triangle, whiteNoise, pinkNoise, brownNoise, sweep };
std::vector<std::string> waveformNames();   // in the order above

struct GenerateOptions
{
    Waveform type = Waveform::sine;
    double frequency = 440.0, toFrequency = 20000.0;   // toFrequency: the sweep's end
    float levelDb = -12.0f;                            // peak level (noise: RMS level)
    double seconds = 5.0;
    int seed = 1;
};
Buffer generate (const GenerateOptions&, double sampleRate, int channels);

// `clip` mixed into `dest` from `at` (dest grows if the clip runs past its end); each scaled by its own gain
void mixInto (Buffer& dest, std::int64_t at, const Buffer& clip, float clipGainDb, float destGainDb);
} // namespace wuv
