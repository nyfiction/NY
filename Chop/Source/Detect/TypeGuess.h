// What kind of recording this is (0.38.0, the owner: "When a wav is imported or recorded, right before it's processed,
// Chop will try to determine its type (Bass, Drums, Chords, and if none of these - General)").
//
// From the analysis (and the recording read as chords), in this order:
//   - CHORDS: 40 %+ of the takes are chords (chordShare): a take counts when its chord fits well (90 %), two or more
//     of its notes are not where its lowest note's partials fall (an octave, a twelfth...), its bass is a chord tone,
//     and its two lowest notes aren't a semitone apart (a sung vibrato smears into neighbouring semitones);
//   - DRUMS: half the sounds or more have no pitch Chop can read (drumShare) and they are not one clean harmonic
//     series (oneSeries under 0.9: a synth note YIN can't follow still is one);
//   - BASS (2.17.0, the owner): no chords at all and more than 2 notes under a 4-string bass's low C (C2);
//   - BASS: the pitched notes are low (their median under A2);
//   - else GENERAL.
// Core only (no UI): the window asks it; ChopTool's `type` prints its numbers.

#pragma once

#include "../Core.h"

namespace sc
{
struct TypeGuess
{
    int instrument = 0;          // Processor::Choice: 0 General, 1 Bass, 2 Drums, 3 Chords
    int sounds = 0;              // the sounds weighed (too-quiet ones aside)
    double drumShare = 0.0;      // of the sounds: no readable pitch
    double chordShare = 0.0;     // of the chord takes: several notes that aren't one note's harmonics
    double medianRoot = -1.0;    // of the pitched notes (MIDI)
    int belowLowC = 0;           // 2.17.0: pitched single notes under C2
    int chords = 0;              // 2.17.0: chord takes (as Chords reads them) + double stops in the analysis
    double oneSeries = 0.0, allNotes = 0.0, foreign = 0.0;   // medians over the takes (SampleCore ChordInfo's)
    std::string reason;         // a few words for the window ("most notes are chords")
};

// `original`: analyse()'s result (not a zone file's notes: those were made by Chop and say what they are).
TypeGuess guessType (const Audio&, const Analysis& original);
const char* instrumentName (int instrument);   // "General", "Bass", "Drums", "Chords"
} // namespace sc
