// Note names: MIDI note numbers <-> "C#2" style names.
//
// Sharps only (the owner's decision, 2026-11-29). Octaves in "scientific" numbering, C4 = MIDI 60, so the low E string
// of a bass (41.2 Hz) is E1 = MIDI 28: the same as Jung's importer and Sample Cutter's Cut Notes, so names match exactly.
// (Logic labels MIDI 60 "C3"; we don't use that here.)

#pragma once

#include <string>

namespace samplecore
{
struct NoteName
{
    std::string pitchClass;   // "C", "C#", ... "B" (sharps only)
    int octave = 0;           // C4 = MIDI 60
    std::string text() const { return pitchClass + std::to_string (octave); }
};

NoteName noteName (int midi);
// "E1", "C#2", "A#-1" -> MIDI note; -1 if it isn't a note name. Flats ("Bb1") are read too.
int midiOf (const std::string& name);
} // namespace samplecore
