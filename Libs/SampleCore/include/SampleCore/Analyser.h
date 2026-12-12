// Finding and measuring the notes of a recording (the owner's spec for Sample Cutter, steps 1 and 2; see README.md, "How it works").
//
// 1. Notes: 5 ms RMS frames of the mono mix. An onset = a frame at least 2x the loudest of the frames 15-25 ms before
//    it and above -36 dB of the file's peak (and 80 ms after the last onset), backed up to the start of its rise.
//    A note ends where it falls 40 dB under its own peak, or at the next onset. (Jung's Importer::find.)
// 2. Per note:
//    - a pitch track: YIN every 10 ms (80 ms windows on a 12 kHz copy), only while the note is above 10 % of its peak;
//      octave errors folded (a low string's 2nd harmonic often reads an octave up: within the note, and across
//      neighbouring notes of the same pitch);
//    - where the pitch leaves the note (a fall as the finger lifts, or a slide to a new held pitch);
//    - a vibrato's depth and rate;
//    - the tuning: YIN at full rate over the first 0.6 s (before any fall), Jung's medianNoteOrShort: 100 ms windows
//      from 80 ms in, or 60 ms windows from 30 ms in for a short note. No reading = the pitch can't be read:
//      "unclear", excluded by default;
//    - a label: unclear > harmonic > slide > vibrato > fall > plain; long = 0.6 s or more.

#pragma once

#include "Audio.h"
#include "Chords.h"
#include <functional>
#include <string>
#include <vector>

namespace samplecore
{
// The label (what the pitch does); with long / short it gives the note's KIND (the owner, 2026-11-29): plain notes are
// "long" or "short", the others are their own kinds ("vibrato", "fall", "rise", "slide", "harmonic", "chord").
enum class Label { plain, vibrato, slide, rise, fall, harmonic, chord, unclear };
inline constexpr Label allLabels[] { Label::plain, Label::vibrato, Label::slide, Label::rise, Label::fall,
                                     Label::harmonic, Label::chord, Label::unclear };
const char* labelName (Label);
bool labelFromName (const std::string&, Label&);

struct TrackPoint
{
    double time = 0.0;     // seconds from the file's start (the window's centre)
    double note = 0.0;     // fractional MIDI, octave-folded
    float clarity = 0.0f;
};

struct Note
{
    int onset = 0, attack = 0, end = 0;   // source frames: the start of the rise, the first sample >= -30 dB of its
                                          // own peak, the end (40 dB down or the next onset)
    double seconds = 0.0;                 // end - onset
    bool isLong = false;                  // >= 0.6 s
    float peakDb = -120.0f;               // the note's sample peak, dBFS
    float levelDb = -120.0f;              // RMS of its first 300 ms from the attack, dBFS

    std::vector<TrackPoint> track;        // the clear (>= 0.8) points
    double trackNote = 0.0;               // the track's median over the first 0.6 s (fractional MIDI), 0 = none
    double tunedNote = 0.0;               // the tuning reading (fractional MIDI), 0 = can't be read
    double measuredNote = 0.0;            // 1.6.0: tunedNote as measured (applyLabels may retune a vibrato from it)
    int root = -1;                        // the nearest MIDI note (-1 = unclear)
    float cents = 0.0f;                   // how far the take is off its root: + = sharp
    int guessRoot = -1;                   // an unclear note's best guess (-1 = none), for the log

    Label label = Label::unclear;
    double vibratoDepth = 0.0;            // cents (half the peak-to-peak swing)
    double vibratoRate = 0.0;             // Hz
    double departure = -1.0;              // seconds from the onset where the pitch leaves the note (-1 = it doesn't)
    bool departureAtRelease = false;      // a long note leaving after 0.6 s (its release): still "plain", trimmed
    int slideTo = -1;                     // a slide's target note (a new pitch held 150 ms+)
    double departureCents = 0.0;          // where the pitch went after leaving (median, signed): + rise, - fall
    // 2.1.0: the departure as analyse measured it (applyLabels may cancel it for an option, and restores it first)
    bool departureMeasured = false;
    double measuredDeparture = -1.0, measuredDepartureCents = 0.0;
    int measuredSlideTo = -1;
    bool measuredAtRelease = false;
    std::vector<int> chordNotes;          // a chord's notes (MIDI, lowest first); root = the lowest
    std::vector<float> chordCents;        // each chord note's own cents off (0.9.2); `cents` is their mean
    int vibratoSwings = 0;                // the swings in the longest vibrato-like run (4+ = 2 cycles)
    double purity = 0.0;                  // the fundamental's share of the energy (0..1), for information
    double attackLowDb = 0.0;             // the attack's strongest sub-pitch partial in dB under f0: a harmonic <= -27
    int endClick = -1;                    // source frame where a click near the end starts (a mute, the next
                                          // pluck's finger noise): the writers end the note just before it

    bool excluded = false;
    std::string reason;                   // why it is excluded / unclear
    bool processed = false;               // 1.7.0: a take renderList already made (read back from a zone file: Chop's
                                          // presets): renderList copies it as it is (see renderZones)
    ChordInfo chord;                      // 1.8.0: a chord take's chord (chordAnalysis; Chop's Chords instrument):
                                          // label chord, root = chord.rootNote, chordNotes = chord.notes
    int generatedShift = 0;               // 2.5.0: not recorded but made from another note by shifting it this many
                                          // semitones (Chop's generated samples); 0 = recorded
};

struct Analysis
{
    double rate = 0.0;
    int channels = 0, bits = 0, frames = 0;
    std::vector<Note> notes;
    bool cancelled = false;
    bool chordMode = false;   // 1.8.0: made by chordAnalysis (every note a chord take)
};

// The note's kind: "long" / "short" (plain), "vibrato", "fall", "rise", "slide", "harmonic", "chord", "unclear".
std::string kindOf (const Note&);
// The words a file name / notes.json "type" uses: "long", "short", "vibrato", else "<long|short> <label>"
// ("short fall", "long harmonic", "short chord").
std::string typeOf (const Note&);
// The kinds in display order, and a note's index in it (-1: unclear / not playable).
inline constexpr const char* allKinds[] { "long", "short", "vibrato", "fall", "rise", "slide", "harmonic", "chord" };
int kindIndex (const Note&);
// "E1", a chord "E1+B1", an unclear note's guess "E1?" or "?".
std::string noteText (const Note&);

// Two notes at once (a double stop): the 50-400 ms after the attack, peaks of the spectrum explained by two harmonic
// series much better than by one. True with the two notes (MIDI, lower first) and the lower one's cents.
struct ChordProbe   // what detectChord saw (the tool's "chords" command)
{
    double f1 = 0.0, f2 = 0.0, share1 = 0.0, share2 = 0.0;   // the two best series and their shares of the peak energy
    int peaks = 0;
    std::string peakList;                                   // "41.2:-3 82.4:0 ..." (Hz : dB under the top)
};
bool detectChord (const std::vector<float>& mono, const Note&, double rate, int& lower, int& upper, float& cents,
                  ChordProbe* probe = nullptr, float* upperCents = nullptr);

// The 5 ms RMS envelope of a mono signal (frames of 0.005 s).
std::vector<float> envelope (const std::vector<float>& mono, double rate);

// Step 1 only: the notes' onset / attack / end (nothing measured yet).
std::vector<Note> findNotes (const std::vector<float>& mono, double rate);

// How the labels are decided (1.4.0). harmonicsByAttack: a note from G3 up whose attack has no low thump under it
// (attackLowDb <= -27 dB) is a natural harmonic: right for a plucked bass, wrong for other instruments (a voice, a
// synth, a bowed note have no thump either; the owner: "should not be applied to general"). Default on (Jung's bass).
struct LabelOptions
{
    bool harmonicsByAttack = true;
    // 1.5.0: the least vibrato depth (cents, half the swing) that makes a note "vibrato". 15 c suits a bass player's
    // vibrato; a singer's straight note wobbles 15-30 c by itself (the owner: "under 40 c" is a long note in General).
    double minVibratoCents = 15.0;
    // 1.6.0: a vibrato note's pitch = the centre of what it holds (the median of its track after its first 30 %), not
    // its first 0.6 s. A singer may scoop into a vibrato (the owner's "G3", 0.97 s: ~F#3 for 0.35 s, then swinging around
    // G#3 +50: tuned by its opening, it played 130 c sharp). Off for a bass, whose vibrato bends up from the note.
    bool tuneVibratoByCentre = false;
    // 2.1.0: a note leaves its pitch (slide / rise / fall) only if it goes 70 c+ from the CENTRE of what it holds (the
    // median of its track after its first 20 %) and stays 40 c+ off on that side for 80 % of the rest (40 ms+). A singer's long
    // note scoops in and wobbles slowly by 50-60 c: measured from its first readings (the scoop) it "left" (the owner's
    // sung long notes read slide / fall / fall). Cancelled departures are cleared; with tuneVibratoByCentre the note is
    // tuned by that centre too (its first readings were the scoop). Off for a bass (a fretless slide starts where it
    // was plucked). A slide from a pitch HELD 100 ms+ (within 25 c, 70 c+ from the centre) stays a slide. 2.2.0: else
    // the departure is the one found from the centre (a fall / rise; past 0.6 s of a long note its release), or none.
    bool departByCentre = false;
};

// Steps 1 + 2. `progress` (0..1, may be empty) is called after each note; returning false cancels.
Analysis analyse (const Audio&, const std::function<bool (float)>& progress = {}, const LabelOptions& = {});

// (Re)decides every measured note's label from its measurements (no audio needed: cheap): harmonic (if the options
// allow), slide, vibrato, rise / fall, plain. Chords and unclear notes keep theirs. analyse ends with it; a caller can
// run it again with other options (Sample Cutter, when its instrument changes).
void applyLabels (Analysis&, const LabelOptions& = {});

// A click in the last 150 ms of a note (after its first 80 ms): the first 1 ms frame whose first-difference RMS (a
// click is mostly high frequencies) is 2.5x (8 dB) or more above everything in the 30 ms before it and no more than
// 50 dB under the attack's. A decaying note never beats its own last cycle; a mute or a finger noise does. -1 = none.
int findEndClick (const std::vector<float>& mono, const Note&, double rate);

// 1.8.0 (Chop's Chords instrument): the recording read as CHORD TAKES (strummed or played chords, one after another).
// From `base` (analyse's notes: where sounds start and end): the pieces of one strum (onsets less than 0.5 s apart:
// a strum's strings arrive over 0.1-0.4 s) are joined (a quiet noise just before a strum, 20 dB+ under it, is
// dropped); each take is read by detectChordInfo (Chords.h): label chord, kind "chord", root = the chord's rootNote,
// tuned by the notes' median cents, chordNotes = the notes heard. Left out: no chord readable, shorter than 0.15 s, 18 dB
// under the others. Notes read back from a zone file (`processed`) are kept as they are (their chord read if missing).
Analysis chordAnalysis (const Audio&, const Analysis& base);

// 1.12.0 / 1.13.0: notes joined into one sample until there is SILENCE between them. Chop's owner sang phrases ("ma ma
// ma ma ma", then "Tagadagadam") and Chop cut some into syllables: a "ma" out of its "m" passed the onset rule (the
// level doubling in 15-25 ms, made for plucked strings), and a "t", "g" or "d" closes the voice for a moment. 1.13.0
// (the owner: "assume at least 150 milliseconds of (relative) silence before deciding it's not the same sample"): a
// note joins the sample before it unless, between that sample's last note and the next note's peak, the sound stays
// `silenceDb` (20) dB or more under the loudest sound within 0.5 s for `minSilenceSeconds` (0.15) or longer. Measured on
// "Tagadagadam": inside a phrase no quiet moment lasted over ~30 ms; between phrases 265-315 ms; the "ma" phrases'
// breaths are 21-28 dB under them. A stretch's weak edges (a noise before it 20 dB+ under its loudest, an exhale
// after it 15 dB+) stay out of the sample. Pitch doesn't decide
// (1.12.0's semitone / slide rules are gone). Zone-file notes (`processed`) stay; with keepChordsApart (Chop: General,
// Bass) double stops / chord-labelled notes stay their own samples. The joined sample is measured again as one note.
struct JoinOptions
{
    double minSilenceSeconds = 0.15, silenceDb = 20.0;   // (25 dB let the owner's louder breaths, 21-28 dB under, bridge phrases)
    bool keepChordsApart = true;
    // 1.15.0: the recording's background noise (measureNoise's ceilingDb): a 5 ms within noiseMarginDb (6) of it is quiet
    // too, however quiet the phrase around it. Used only when the noise is over noiseActiveDb (a clean recording: as before).
    double noiseCeilingDb = -200.0, noiseMarginDb = 6.0;
};
Analysis joinPhrases (const Audio&, const Analysis& base, const JoinOptions& = {});

// 1.14.0 (Chop's Drums instrument; the owner: a drum recording through a computer mic, "Chop failed locating the proper
// beginning of the notes, and saved some non-sounds as samples. Suggestion: check background noise on the beginning
// of each analyzed audio"). The background noise: the 5 ms levels of the recording's first 0.4 s (or, when that is
// not quiet - a sound right at the start, 6 dB+ louder than the quietest 0.4 s - the quietest 0.4 s anywhere): its
// median (`levelDb`) and its 90th percentile (`ceilingDb`, the noise's own peaks), in dBFS.
struct NoiseFloor
{
    double levelDb = -120.0, ceilingDb = -120.0;
    double fromSeconds = 0.0, toSeconds = 0.0;
    bool fromStart = true;
};
NoiseFloor measureNoise (const Audio&);

// 1.14.0: hits found against the noise (for drums; analyse's onset rule - the level doubling in 15-25 ms - fires on a
// noisy room's own wandering, 6 dB+ from frame to frame). A hit begins where the 5 ms level rises 10 dB over the
// noise's ceiling (and over -36 dB of the file's peak and -70 dBFS, as findNotes), backed only to where that rise left
// the noise (3 dB over the ceiling, at most 20 ms: no noisy lead-in); it ends when the level has stayed for 30 ms under
// that or 40 dB under its own peak (as findNotes: a clean recording has no noise to fall into), or where a new hit
// doubles the 15-25 ms before it (as findNotes; 25 ms+ into the hit) while it rings; hits under 30 ms are dropped. Each is measured as analyse measures a note (pitch, kind:
// a drum may have none to read). Zone-file notes (`processed`) are returned as they are.
Analysis drumAnalysis (const Audio&, const Analysis& base, NoiseFloor* noise = nullptr);

// 1.15.0 (Chop's General, Chords and Bass; the owner agreed after 1.14.0's drums): the noise as a safety net, without
// changing how notes are found. Only when the noise's ceiling is over noiseActiveDb (-75 dBFS: a quiet room through a
// computer mic is -50..-70; edited sample sets are digital silence or under -80) - else `base` is returned unchanged.
// A note whose loudest 5 ms is under ceiling + 10 dB is excluded ("no louder than the background noise"); a note whose
// start lies in the noise (under ceiling + 3 dB) starts where its sound leaves it, and it ends once it has been back in
// the noise for 30 ms (its "40 dB under its peak" end is never reached in a noisy room: it ran on to the next note);
// a note whose end moved is measured again (a chord or double stop keeps its reading, only its edges move; a moved start
// alone keeps the measurement). A note already left out that is no louder than the noise gets that reason. Zone-file
// notes (`processed`) stay as they are. Run it last (chordAnalysis re-includes notes).
// The ceiling these rules use: measureNoise's, but at most 8 dB over the median (steady room noise spreads 3-7 dB; a
// recording with no real silence has a note's tail in its quietest 0.4 s: a 15 dB spread, its "ceiling" a sound).
// JoinOptions::noiseCeilingDb takes this too.
constexpr double noiseActiveDb = -75.0;
double steadyNoiseCeilingDb (const NoiseFloor&);
Analysis cleanAgainstNoise (const Audio&, const Analysis& base, const NoiseFloor& noise);

// "E1: no usable long take" for every pitch among the included notes (harmonics aside) with no long plain / vibrato take.
std::vector<std::string> warnings (const Analysis&);
} // namespace samplecore
