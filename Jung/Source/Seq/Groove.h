// Patterns and Grooves: the data the sequencer plays. No JUCE dependency.
//
// A Groove is a set of 12 patterns: 1-4 verse, 5-8 chorus, 9-12 break, written for one or more
// meters (0.25.0). Each plugin instance plays exactly one Groove at a time. Grooves are written as JSON (see GrooveParser.h).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace jung
{
inline constexpr int numPatterns = 12;

struct Step
{
    double pos = 0.0;        // quarter notes from the start of the pattern
    int voice = 0;           // 0..7
    float velocity = 1.0f;   // 0..1
    int slice = -1;          // >= 0: per-step slice for sample voices
    int layer = 0;           // 0 = always; 1, 2 = density layers switched on by aftertouch (M7)
    bool accent = false;     // written as 'X': part of the groove's backbone (variations keep it, M6)
};

// What aftertouch does to a pattern (user request after the first Logic test: depending on the
// pattern's style). Level 0 always plays the pattern as written (plus its variation).
//   busy   : levels 1 / 2 add the "+" / "++" lanes (more kicks, ghosts, hats, fills)
//   rolls  : hits on the roll voices repeat as 32nds (level 1) or 64ths (level 2): rolls, stutters
//   double : the whole pattern at double speed (level 1); level 2 also adds the "+"/"++" lanes
// All styles also add the "+" (level 1) and "++" (level 2) lanes they have.
enum class PressureStyle { busy = 0, rolls = 1, doubleTime = 2 };

// The strongest pressure level (0.8.0, its own threshold) makes the pattern polyrhythmic,
// whatever its style: the backbone (accented hits) stays on the straight grid, hats and ride
// become a pulse of triplets or quintuplets per beat, and every other hit (ghosts, off-beat kicks
// and snares, break chops) moves to the nearest tuplet. The pattern chooses which tuplet.
enum class PolyKind { triplets = 0, quintuplets = 1 };

enum class PatternRole { verse, chorus, breakdown };

// Bass scales (0.29.0). A bass line is written in scale degrees, so the same line follows whatever
// scale the bass keys choose (BassKeys.h); with no third pressed, the pattern's own scale is used.
// Never reorder: songs store the index.
enum class Scale { minor = 0, major, dorian, phrygian, mixolydian, lydian, harmonicMinor, locrian };

inline const std::array<int, 7>& scaleSteps (Scale s)
{
    static const std::array<std::array<int, 7>, 8> steps { {
        { 0, 2, 3, 5, 7, 8, 10 },    // natural minor (Aeolian)
        { 0, 2, 4, 5, 7, 9, 11 },    // major (Ionian)
        { 0, 2, 3, 5, 7, 9, 10 },    // Dorian
        { 0, 1, 3, 5, 7, 8, 10 },    // Phrygian
        { 0, 2, 4, 5, 7, 9, 10 },    // Mixolydian
        { 0, 2, 4, 6, 7, 9, 11 },    // Lydian
        { 0, 2, 3, 5, 7, 8, 11 },    // harmonic minor
        { 0, 1, 3, 5, 6, 8, 10 } } };  // Locrian
    return steps[(size_t) std::clamp ((int) s, 0, 7)];
}

// Bit k = the scale holds the note k semitones above the root.
inline uint32_t scaleMask (Scale s)
{
    uint32_t m = 0;
    for (int k : scaleSteps (s))
        m |= 1u << k;
    return m;
}

inline const char* scaleName (Scale s)
{
    static const char* names[] { "minor", "major", "dorian", "phrygian", "mixolydian", "lydian", "harmonic", "locrian" };
    return names[std::clamp ((int) s, 0, 7)];
}

// A bass note in a pattern (0.29.0): written as a scale degree, so it follows the bass keys.
struct BassStep
{
    double pos = 0.0;          // quarter notes from the start of the pattern
    double length = 0.25;      // quarter notes
    int degree = 0;            // 0..6 = the scale's 1st..7th
    int octave = 0;            // octaves above (or below) the pattern's register
    int accidental = 0;        // -1 flat, +1 sharp (chromatic passing notes)
    float velocity = 0.8f;
    int layer = 0;             // 0 = always; 1, 2 = brought in by the mod wheel
    bool glide = false;        // slides (legato) from the previous note
    int lockVoice = -1;        // 0 kick / 1 snare written on the same step: under polyrhythm the
    float lockVelocity = 0.0f; // note moves exactly as that hit does, so bass and drums stay together
    int kind = -1;             // 0.89.0, lane "Bk": a zone kind the note asks for (zonekind::fall..chord), -1 none
    int chordInterval = 0;     // 0.91.0: a chord's interval in semitones (Bk m M 4 5), 0 = any chord
};

// The MIDI note a bass step plays: the root's note name in the pattern's register (the lowest
// note of that name at or above `low`), then the step's degree, octave and accidental.
// The floor (0.41.0): no note goes below `low`, the register's lowest root: a note under it is
// played an octave up, as a bass player does with a note below the low string. So `low` is the
// instrument's lowest note: E1 (28) = a 4-string bass, D1 (26) = drop-D (Pushy, Halftime).
inline int bassNoteFor (const BassStep& b, int rootPitchClass, Scale scale, int low)
{
    const int root = low + ((rootPitchClass - low % 12) % 12 + 12) % 12;
    int note = root + 12 * b.octave + scaleSteps (scale)[(size_t) std::clamp (b.degree, 0, 6)] + b.accidental;
    while (note < low)
        note += 12;
    return note;
}

inline PatternRole roleOf (int patternIndex)   // 0-based
{
    // 0.18.0: 4 verses (C..D#), 4 choruses (E..G), 4 breaks (G#..B).
    return patternIndex < 4 ? PatternRole::verse : patternIndex < 8 ? PatternRole::chorus : PatternRole::breakdown;
}

struct Pattern
{
    std::string name;
    PressureStyle pressure = PressureStyle::busy;
    PolyKind poly = PolyKind::triplets;
    // Set by the parser from the pattern's number (0.11.0). Polyrhythm keeps the written hats and
    // ride of verses and choruses; a pattern built by hand (tests) counts as a break.
    PatternRole role = PatternRole::breakdown;
    uint8_t rollVoices = 0b10110010;   // bit v = voice v+1 rolls; default snare (2), ghost (5), tom (6), voice 8
    int numerator = 4, denominator = 4;
    int bars = 1;
    std::vector<Step> steps;   // sorted by pos; built off the audio thread

    // The bass line (0.29.0), sorted by pos. Its register: the root sits at `bassLow` or up to 11
    // semitones above it (default E1, 41 Hz); `bassScale` is used when the keys give no third.
    std::vector<BassStep> bass;
    Scale bassScale = Scale::minor;
    int bassLow = 28;

    double beatLength() const { return 4.0 / denominator; }
    double barLength() const { return numerator * beatLength(); }
    // The note the groove counts in: the beat, but a quarter in x/8 and x/16 meters (1.5.0). A 16th is always pulse / 4.
    double pulse() const { return denominator >= 8 ? 1.0 : beatLength(); }
};

// The bar's beats, for everything that thinks in beats (polyrhythm, fills, bass pressure). In x/4 one per beat. In x/8
// (1.5.0) quarters, and with an odd eighth left over the last but one is a quarter and a half: 7/8 = 2 + 3 + 2 eighths,
// 5/8 = 3 + 2. So the bar always ends with a whole quarter, where fills and pickups live.
struct BeatGrid
{
    static constexpr int maxBeats = 16;
    int count = 1;
    bool even = true;                          // every beat the same length
    std::array<double, maxBeats + 1> start {}; // start[count] = the bar's end

    explicit BeatGrid (const Pattern& p)
    {
        const double bar = p.barLength(), pulse = p.pulse();
        count = std::clamp ((int) (p.denominator >= 8 ? std::floor (bar / pulse + 1.0e-9) : std::lround (bar / pulse)), 1, maxBeats);
        const double extra = p.denominator >= 8 ? bar - count * pulse : 0.0;
        even = extra < 1.0e-9;
        const int wide = std::max (0, count - 2);   // the beat that takes the odd eighth
        for (int i = 0; i <= count; ++i)
            start[(size_t) i] = i * pulse + (! even && i > wide ? extra : 0.0);
    }

    double length (int beat) const { return start[(size_t) beat + 1] - start[(size_t) beat]; }
    int beatAt (double q) const
    {
        int b = 0;
        while (b + 1 < count && q >= start[(size_t) b + 1] - 1.0e-9)
            ++b;
        return b;
    }
    bool onBeat (double q) const
    {
        for (int i = 0; i <= count; ++i)
            if (std::abs (q - start[(size_t) i]) < 1.0e-6)
                return true;
        return false;
    }
    // How many tuplets beat `b` gets for the pattern's kind d (3 or 5): d over a quarter; over a quarter and a half
    // (3 eighths) 4 instead of 3, so they really cross it.
    int tupletsIn (int b, int d) const { return d == 3 && ! even && length (b) > start[(size_t) count] - start[(size_t) count - 1] + 1.0e-9 ? 4 : d; }
    // The big tuplets (polyrhythm level 2) over beats [first, last): the first of d and the others that does not divide it.
    int bigTupletsIn (int first, int last, int d) const
    {
        if (even)
        {
            const int len = last - first;
            for (int c : { d, len <= 3 ? 2 : 8 - d, 8 - d })
                if (len % c != 0)
                    return c;
            return d;
        }
        const int eighths = (int) std::lround ((start[(size_t) last] - start[(size_t) first]) * 2.0);
        for (int c : { d, 8 - d, 2 })
            if (eighths % c != 0)
                return c;
        return d;
    }
};

// A Groove's patterns for one more meter (0.25.0): the 12 patterns again, written for it.
struct MeterSet
{
    int numerator = 4, denominator = 4;
    std::array<Pattern, numPatterns> patterns;
};

struct Groove
{
    std::string id;        // stable, e.g. "twostep"
    std::string name;      // shown in the UI
    double bpm = 174.0;    // suggested tempo (informational)
    std::array<Pattern, numPatterns> patterns;   // the main set: the file's "meter" (4/4 in the factory)
    // 0.25.0: the same 12 patterns written for other meters (factory: 3/4, 5/4, 7/4). The host's
    // meter picks the set; a meter with no set plays the main one, fitted to the bar (decision 5).
    std::vector<MeterSet> otherMeters;
    std::string json;      // the source text, saved inside songs so they always sound as saved

    // The set for the host's meter: -1 = the main set, else an index into otherMeters.
    int meterSetFor (int numerator, int denominator) const
    {
        if (patterns[0].numerator == numerator && patterns[0].denominator == denominator)
            return -1;
        for (size_t i = 0; i < otherMeters.size(); ++i)
            if (otherMeters[i].numerator == numerator && otherMeters[i].denominator == denominator)
                return (int) i;
        return -1;
    }

    const std::array<Pattern, numPatterns>& patternSet (int set) const
    {
        return set >= 0 && set < (int) otherMeters.size() ? otherMeters[(size_t) set].patterns : patterns;
    }

    // Which set and pattern number `p` is (false if it isn't one of this Groove's patterns).
    bool locate (const Pattern* p, int& set, int& index) const
    {
        for (int s = -1; s < (int) otherMeters.size(); ++s)
        {
            const auto& list = patternSet (s);
            const auto i = p - list.data();
            if (p != nullptr && i >= 0 && i < numPatterns)
            {
                set = s;
                index = (int) i;
                return true;
            }
        }
        return false;
    }
};
} // namespace jung
