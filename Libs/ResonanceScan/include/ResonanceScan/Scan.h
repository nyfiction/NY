#pragma once
// ResonanceScan (1.9.0, 2026-12-17; made for Eeq): finds the narrow resonances in a sound that an engineer would find by
// EQ sweeping (boost a narrow band, sweep, listen for what jumps out), and proposes a narrow cut for each: ringing,
// whistling, boxiness, muddy or boomy resonances. Pure analysis: no threads, no files, no allocation after start().
//
// Fed with the sound as it plays (any block sizes; channels averaged), it keeps running summaries of fine spectra
// (16384-point FFT at 44.1 / 48 kHz: ~3 Hz apart; double that size at 88.2 / 96 kHz), a new one every 1/8 of that:
//   - the long-term average spectrum, and its smooth outline (a running median over a third of an octave each side):
//     how far a narrow peak stands out of its surroundings ("stand out", dB) and how wide it is (its Q, from the width
//     at half its height in dB, as a bell's Q is defined);
//   - persistence: in how many of the moments that had sound around it the peak stood out on its own. A resonance stays
//     at its frequency while the notes change; a melody's harmonics move, so they average away and seldom persist;
//   - ringing: after each hit (the sound jumping up), how much more of each frequency is left ~260 ms later than of its
//     neighbours: a drum's ring, a room mode, a guitar body's boom keep sounding when the rest has died away;
//   - notes: a peak that is one of a harmonic series (two more harmonics of the same fundamental stand out too) is
//     likely a held note, not a resonance (marked, ranked lower and made Dynamic: cutting it would cut the music).
// Each finding gets a kind by where it is and how it behaves, a suggested cut (most of the way down to the outline,
// never more than Settings::maxCutDb) and whether a Static or a Dynamic band suits it (always there, or coming and
// going). At most Settings::maxFindings of them, the strongest, in order of frequency.
//
// Plain C++20; its FFT is Signalsmith Linear's (MIT). MIT, as the rest of the NY repository.
#include <memory>
#include <string>
#include <vector>

namespace rs
{
enum class Kind { boom, mud, boxy, honk, harsh, whistle, ring };
const char* kindName (Kind);   // "Boom", "Mud", "Boxy", "Honk", "Harsh", "Whistle", "Ring"

// What is being analysed: the frequency range looked at and how strongly it cuts
enum class Source { general, voice, acousticGuitar, snareTom, kick, bass, mix };
const char* sourceName (Source);

struct Finding
{
    float hz = 0, q = 8;
    float widthHz = 0;           // the peak's width at half its height in dB (0: not measured: a ring without a peak)
    float standOutDb = 0;        // how far the peak stands out of the smooth outline (long-term average)
    float persistence = 0;       // 0..1: of the moments with sound around it, how many it stood out in
    float ringDb = 0;            // how much more of it is left ~260 ms after a hit than of its neighbours (dB; 0: none)
    bool likelyNote = false;     // part of a harmonic series: a note, not a resonance (never proposed)
    bool lineOnly = false;       // as narrow as a steady tone but in no series found (proposed only as a clear whistle)
    Kind kind = Kind::mud;
    float cutDb = 0;             // the suggested cut (<= 0)
    bool dynamic = false;        // suggested band mode
    float thresholdDb = 6;       // for a dynamic band: how far it must stand out before the band cuts
    float score = 0;             // how strongly it is proposed (the ranking)
};

struct Settings
{
    Source source = Source::general;
    float lowHz = 50, highHz = 16000;   // the range looked at (start() sets them from the source unless keepRange)
    bool keepRange = false;
    int maxFindings = 8;
    float minStandOutDb = 3.0f;         // a peak lower than this is not proposed (unless it rings)
    float minPersistence = 0.5f;        // a peak must stand out this share of the time (unless it rings)
    float minRingDb = 4.5f;             // ringing this much more than its neighbours is proposed even without a peak
    float maxCutDb = 12.0f;             // the deepest cut proposed
    float sensitivity = 1.0f;           // 0.5 (only the obvious) .. 2 (more and deeper)
    float ringHighHz = 4000.0f;         // rings above this are not looked for (up there what outlasts a hit is cymbal bleed)
    float ringWeight = 1.0f;            // how much ringing counts against standing out (drums: more)
};

// What the sound was recognised as (Settings::source general only: otherwise the source is what was set)
struct Recognition
{
    Source source = Source::general;   // kick or snareTom for a drum / percussion part (a drum bus, overheads too), else general
    int onsets = 0, cleanHits = 0;     // every hit; those that mostly died away within ~260 ms (a drum's)
    double hitsPerSecond = 0;          // clean hits per second of sound
    double cleanShare = 0;             // clean hits / hits
    double lowShare = 0;               // of the hits' energy (loud hits count most): under 120 Hz
    int falls = 0;                     // hits whose fall was measured (~100 ms after their loudest)
    double fallsPerSecond = 0;
    double meanFallDb = 0;             // how far the whole sound fell by then (mean; a drum's: 10-20 dB)
    double fastFallShare = 0;          // of those, how many fell 10 dB or more
    double meanRiseDb = 0;             // how far the sound rose into them (over the quietest of the ~60 ms before)
    double bigRiseShare = 0;           // of those, how many rose 20 dB or more
    double struckScore = 0;            // 1.5 x the fall + a quarter of the rise: 14.8 or more is a drum
    double pitchedShare = 0;           // (1.9.0) of those hits, how many have a voice's row of harmonics: 0.27 or more is no drum
};

// The average spectrum and its outline, for a display (log-spaced points)
struct Spectrum
{
    std::vector<float> hz, levelDb, outlineDb, ringDb;
};

class Scanner
{
public:
    Scanner();
    ~Scanner();
    // allocates; forgets what was heard
    void start (double sampleRate, const Settings&);
    // the sound, as it plays: channels[c][0..frames) (channels averaged); never allocates
    void add (const float* const* channels, int numChannels, int frames);
    void add (const float* mono, int frames) { add (&mono, 1, frames); }
    double secondsHeard() const;     // with sound (silence is not counted)
    int hits() const;                // hits found (for the ringing)
    // the proposal from everything heard so far (allocates; may be asked any time)
    std::vector<Finding> findings() const;
    std::vector<Finding> candidates() const;   // every peak and ring considered (notes too), before ranking (to see why: EeqLab learn --explain)
    Spectrum spectrum (int points = 240) const;
    // Under Source::general: what the sound is, from what was heard so far; findings() then proposes for that source
    // (a kick's or a snare / tom's range, ringing weight and body protection, its bands Dynamic)
    Recognition recognised() const;
    // (1.3.0) how slowly a dynamic EQ should let go of these findings (ms; 1.4.0: a drum's bands are Static, this is for
    // a band the user turns Dynamic): on a drum with ringing bands, long enough to
    // hold the cut from one hit to the next (1.5 x the time between hits, 300-800 ms): each hit fills the band's
    // surroundings for a moment and a quick release lets the cut go just as the ring is loudest (the owner's snare:
    // 934 Hz cut 3.6 dB there with 150 ms, 7-8 dB with 500-800 ms); otherwise releaseDefaultMs
    static constexpr double releaseDefaultMs = 150.0;
    double releaseMs (const std::vector<Finding>& proposal) const;
    const Settings& settings() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// The range and depth each source starts from
Settings settingsFor (Source);
} // namespace rs
