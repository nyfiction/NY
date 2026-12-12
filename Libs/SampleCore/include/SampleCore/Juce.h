// SampleCore's file functions with JUCE types, as they were before 2.0.0 - for apps built on JUCE (Jung, ToneDoctor).
// Linking SampleCore::SampleCore brings these (and defines SAMPLECORE_WITH_JUCE, so SampleCore.h includes this file);
// SampleCore::Core is the same library without them and without JUCE.
//
// loadAudio, writeWav, writeText and toJson use JUCE's own readers and writers, exactly as before; the zone file
// functions are the plain ones (Zones.h), whose files are the same bytes (the tests compare them with JUCE's).

#pragma once

#include "Audio.h"
#include "Files.h"
#include "Zones.h"
#include <juce_core/juce_core.h>

namespace samplecore
{
bool loadAudio (const juce::File&, Audio&, juce::String& error);
bool writeWav (const juce::File&, const Channels& ch, double rate, int bits, bool isFloat, juce::String& error);
bool writeText (const juce::File&, const juce::String& text, juce::String& error);
juce::String toJson (const juce::var&);
bool writeZoneFile (const ZoneSet& zs, const juce::File& wav, HeldChoice, int sourceBits, bool isFloat, juce::String& error);
bool readZoneFile (const juce::File& json, ZoneFile&, juce::String& error);
} // namespace samplecore
