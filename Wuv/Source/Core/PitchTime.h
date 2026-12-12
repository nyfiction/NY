#pragma once
// Pitch and Time (M4): pitch shift and time stretch with Signalsmith Stretch (DEV/Libs/signalsmith, MIT), and the
// tape-style speed change (pitch and length change together) with Wuv's own resampler.
#include "EditOps.h"
#include <EffectsCore/PitchTime.h>

namespace wuv
{
// The whole buffer in one go, all channels together (so stereo stays in phase): the result is outLength samples long
// and `semitones` higher (negative = lower). preserveFormants keeps a voice's character (less "chipmunk") when the
// pitch moves. Very short inputs are padded with silence internally, then cut back.
using fx::stretchAudio;   // (0.40.0: the library's own: Buffer is fx::Buffer)

// Like a tape or record played faster or slower: factor 2 = twice as fast, an octave up, half as long
Buffer changeSpeed (const Buffer& input, double rate, double factor);

// Semitones for a speed factor (2 -> +12) and the other way round
double speedToSemitones (double factor);
double semitonesToSpeed (double semitones);
} // namespace wuv
