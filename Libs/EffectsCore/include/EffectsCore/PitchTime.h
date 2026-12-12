// Pitch and time with Signalsmith Stretch (DEV/Libs/signalsmith, MIT): the whole buffer in one go, all channels
// together (so stereo stays in phase).
#pragma once

#include "EffectsCore/Buffer.h"
#include <cstdint>

namespace fx
{
// The result is outLength samples long and `semitones` higher (negative = lower). preserveFormants keeps a voice's
// character (less "chipmunk") when the pitch moves. Very short inputs are padded with silence internally, then cut.
Buffer stretchAudio (const Buffer& input, double rate, std::int64_t outLength, double semitones, bool preserveFormants);
} // namespace fx
