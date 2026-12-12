// Chords (1.8.0, Chop's Chords instrument): what chord a take is, and what chord a set of keys is.
//
// A chord take (a strummed guitar chord, a piano chord...) is described by:
//   - its ROOT (a pitch class, C = 0) and QUALITY ("maj", "min", "7", "maj7", "min7", "sus2", "sus4", "dim", "aug",
//     "5", "6", "m6", "add9", "dim7", "m7b5", "minMaj7" (1.10.0): chordQualities());
//   - the notes heard (MIDI, lowest first), the BASS (the lowest) and the TOP note;
//   - its POSITION: how high or low it sounds (the mean MIDI pitch of its notes);
//   - its INVERSION: which chord tone is in the bass (0 the root, 1 the third (or the sus note), 2 the fifth, 3 the
//     seventh / sixth / added note; -1 a note outside the chord);
//   - rootNote: the root as a MIDI note, at or below the bass (what a keyboard transposes from).
//
// How a take is read (detectChordInfo): the spectrum of up to 1.4 s after the strum has settled (the envelope's peak
// in the first 0.6 s), its peaks; the notes = the pitches whose own fundamental is a peak and whose harmonics explain
// the most of what is left (picked one by one, each taking its harmonics away); a chroma (the energy of each pitch
// class) from them; every root x quality scored by how much of the chroma its tones hold, less the tones it lacks,
// with a little preference for the root in the bass (C6 and Am7 are the same four notes; the bass tells them apart).
//
// How keys are read (identifyChord): the same scoring on the held keys; one key = its major chord (the owner).

#pragma once

#include <string>
#include <vector>

namespace samplecore
{
struct ChordQuality
{
    const char* name;            // "maj", "min", ...
    const char* suffix;          // in a chord's name: "" (C), "m" (Cm), "7", "maj7", "m7", ...
    std::vector<int> intervals;  // semitones from the root, root first, in chord-tone order (root, third, fifth, seventh...)
};
const std::vector<ChordQuality>& chordQualities();
int chordQualityIndex (const std::string& name);   // -1 if unknown
// How different two qualities are: the tones (from the root) one has and the other hasn't (maj / maj7 = 1, maj / min = 2).
int chordQualityDistance (int qualityA, int qualityB);

struct ChordInfo
{
    int root = -1;               // pitch class 0..11 (C = 0); -1 = not described (not a chord take)
    int quality = -1;            // index in chordQualities()
    int rootNote = -1;           // MIDI: the root at or below the bass
    int bass = -1, top = -1;     // MIDI: the lowest / highest note heard
    double position = 0.0;       // the mean MIDI pitch of the notes heard (how high or low it sounds)
    int inversion = 0;           // the chord tone in the bass: 0 root, 1 third / sus, 2 fifth, 3 seventh...; -1 none
    std::vector<int> notes;      // the notes heard (MIDI, lowest first)
    float cents = 0.0f;          // how far the take is off equal temperament (+ sharp; the notes' median)
    float confidence = 0.0f;     // how well the chosen chord fits (0..1)
    // 1.9.0 (Chop's type detection): how the sound is built, from the spectrum detectChordInfo read (power shares of
    // its peaks): oneSeries = the most ONE harmonic series explains (a single note: nearly all), allNotes = what the
    // notes heard explain together (a chord: most; a drum's noise: little), foreignNotes = the notes
    // that are not where the lowest note's own partials fall (a single note: 0; a triad: 2). Not in the zone file.
    float oneSeries = 0.0f, allNotes = 0.0f;
    int foreignNotes = 0;
    bool valid() const { return root >= 0 && quality >= 0; }
    const char* qualityName() const;
};

// "C", "Am", "Gmaj7", "Esus4", "C/E" (an inversion: the bass after a slash), "?" when not valid.
std::string chordName (const ChordInfo&);
// The pitch-class name (sharps): "C", "C#", ... "B".
std::string pitchClassName (int pc);

// What chord the (mono) take x[from, to) is, at `rate`. False if no chord could be read (too short, no notes).
bool detectChordInfo (const std::vector<float>& mono, int from, int to, double rate, ChordInfo&);

// What chord the keys are (MIDI notes, any order). One key: its major chord. False for none.
bool identifyChord (const std::vector<int>& keys, ChordInfo&);
// The same without allocating (an audio thread: Chop's chord keyboard): only root, quality, rootNote (the root at or
// below the lowest key) and bass. `keys` need not be sorted; repeats are fine.
bool identifyChord (const int* keys, int count, int& root, int& quality, int& rootNote, int& bass);
} // namespace samplecore
