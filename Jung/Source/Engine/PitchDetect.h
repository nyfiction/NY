// Fundamental-frequency estimates, off the audio thread only (the factory library, the sample editor, JungTool, tests).
// 0.94.0: the YIN code is SampleCore's (DEV/Libs/SampleCore 1.2.0, shared with the owner's Sample Cutter: an FFT version
// of the same difference function, the same readings and the same median as Jung's direct YIN had). These are Jung's
// names for it, with Jung's defaults. noteNear stays Jung's.

#pragma once

#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace jung::pitch
{
using samplecore::pitch::Estimate;
using samplecore::pitch::hzToMidi;
using samplecore::pitch::midiToHz;

// Pitch of x[start .. start + length) at `rate`, searched between minHz and maxHz.
inline Estimate yin (const float* x, int start, int length, double rate, double minHz = 25.0, double maxHz = 1000.0)
{
    return samplecore::pitch::yin (x + start, length, rate, minHz, maxHz);
}
// The median pitch (fractional MIDI note) of the clear 100 ms windows of x[from, to); 0 if fewer than 3.
inline double medianNote (const float* x, int from, int to, double rate, double minHz = 25.0, double maxHz = 1000.0)
{
    return samplecore::pitch::medianNote (x, from, to, rate, minHz, maxHz);
}
// medianNote from 80 ms in, else 60 ms readings from 30 ms in (a short note). 0 = no clear pitch.
inline double medianNoteOrShort (const float* x, int from, int to, double rate, double minHz = 25.0, double maxHz = 400.0)
{
    return samplecore::pitch::medianNoteOrShort (x, from, to, rate, minHz, maxHz);
}
// 0.83.0: the pitch of a take expected to be `expected` (a MIDI note): both readings above (from 80 ms, and the short one),
// each folded by up to 2 octaves (a low string's strong 2nd harmonic reads an octave up); the one nearest the expected
// note if within half a semitone of it, else 0. A take is tuned by its first `to - from` samples (the builder: 0.6 s).
inline double noteNear (const float* x, int from, int to, double rate, double expected, double minHz = 25.0, double maxHz = 400.0)
{
    double best = 0.0, bestDist = 0.5;
    const double readings[] { medianNote (x, from + (int) (0.08 * rate), to, rate, minHz, maxHz),
                              medianNoteOrShort (x, from, to, rate, minHz, maxHz) };
    for (double n : readings)
    {
        if (n <= 0.0)
            continue;
        const double octaves = std::round ((n - expected) / 12.0);
        if (std::abs (octaves) > 2.0)
            continue;
        const double folded = n - 12.0 * octaves;
        if (std::abs (folded - expected) < bestDist)
        {
            bestDist = std::abs (folded - expected);
            best = folded;
        }
    }
    return best;
}
} // namespace jung::pitch
