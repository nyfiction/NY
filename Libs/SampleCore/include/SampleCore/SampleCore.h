// SampleCore: turning a recording of an instrument into zones (see README.md). Include this, or the parts you need.

#pragma once

#include "NoteName.h"
#include "Audio.h"
#include "Pitch.h"
#include "Chords.h"
#include "Analyser.h"
#include "Json.h"
#include "Files.h"
#include "Zones.h"
#ifdef SAMPLECORE_WITH_JUCE
 #include "Juce.h"   // (SampleCore::SampleCore: the JUCE versions of the file functions too)
#endif

namespace samplecore
{
inline constexpr const char* version = "2.0.1";   // keep equal to project() in CMakeLists.txt and README.md
}
