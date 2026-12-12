// SamplePlay: how notes of recorded samples are played (see README.md). Instruments only play notes; any processing
// (filters, drive, EQ, compression, ducking, level, pan) is the caller's, on their output.

#pragma once

#include "Zones.h"
#include "Loops.h"
#include "Pick.h"
#include "GeneralInstrument.h"
#include "BassSample.h"
#include "BassInstrument.h"
#include "Modulation.h"
#include "DrumInstrument.h"
#include "RegionPlayer.h"

namespace sampleplay
{
inline constexpr const char* version = "1.17.0";   // keep equal to project() in CMakeLists.txt and README.md
}
