#pragma once
// Scales and chords for the pitch wheel's SCALE (1.4.15) and ARP (1.6.0) modes.
//
// The scale is deduced from the last chord played: whenever 3 or more different notes (pitch classes) are held
// down at once, `detect` names the chord's root and picks the mode of the major scale that holds every chord
// note, preferring the plainest one (a major chord is Ionian, a minor one Aeolian, a 7th chord Mixolydian, ...).
// Before any chord: C Ionian. Only the set of notes matters to the wheel; the name is for the panel.
// ARP moves through the chord's own notes instead (before any chord: C E G B).
#include <array>
#include <cstdint>
#include <string>

namespace mug::scales
{
// The seven modes of the major scale, as steps above their root.
inline constexpr int numModes = 7;
inline const char* const modeName[numModes] { "Ionian", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Aeolian", "Locrian" };
inline constexpr std::array<std::array<int, 7>, numModes> modeSteps {{
    { 0, 2, 4, 5, 7, 9, 11 },   // Ionian (major)
    { 0, 2, 3, 5, 7, 9, 10 },   // Dorian
    { 0, 1, 3, 5, 7, 8, 10 },   // Phrygian
    { 0, 2, 4, 6, 7, 9, 11 },   // Lydian
    { 0, 2, 4, 5, 7, 9, 10 },   // Mixolydian
    { 0, 2, 3, 5, 7, 8, 10 },   // Aeolian (natural minor)
    { 0, 1, 3, 5, 6, 8, 10 },   // Locrian
}};
// The order modes are tried in: the most common first, so a chord that fits several gets the plainest.
inline constexpr int preference[numModes] { 0, 5, 4, 1, 3, 2, 6 };

inline const char* const noteName[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

struct Scale
{
    int root = 0;      // pitch class 0..11 (C = 0)
    int mode = 0;      // index into modeName
    uint16_t mask() const
    {
        uint16_t m = 0;
        for (int s : modeSteps[(size_t) mode])
            m = (uint16_t) (m | (1u << ((root + s) % 12)));
        return m;
    }
    std::string name() const { return std::string (noteName[root]) + " " + modeName[mode]; }
    bool operator== (const Scale&) const = default;
};

inline constexpr uint16_t defaultChord = 1u << 0 | 1u << 4 | 1u << 7 | 1u << 11;   // C E G B, Ionian's own seventh chord

inline bool has (uint16_t mask, int pc) { return (mask >> (((pc % 12) + 12) % 12)) & 1u; }

// The chord's root: the note with the most chord tones a third / fifth / seventh above it; the bass note gets a
// bonus and wins ties (B D F A is B half-diminished, D F A B is D minor 6; E G C is still C).
inline int chordRoot (uint16_t pcs, int bass)
{
    int best = bass, bestScore = -1;
    for (int r = 0; r < 12; ++r)
    {
        if (! has (pcs, r))
            continue;
        auto above = [&] (int i) { return has (pcs, r + i); };
        int score = 0;
        if (above (4) || above (3)) score += 4;               // a third
        if (above (7)) score += 5;                            // a perfect fifth
        else if (above (6) || above (8)) score += 2;          // a diminished / augmented fifth
        if (above (10) || above (11)) score += 1;             // a seventh
        if (r == bass) score += 2;
        score = score * 2 + (r == bass ? 1 : 0);              // ties: the bass
        if (score > bestScore) { bestScore = score; best = r; }
    }
    return best;
}

// The scale for a chord (pitch-class mask with 3+ notes; bass = the lowest held note's pitch class). Every chord
// note in the scale if a mode allows it; otherwise the mode holding the most of them.
inline Scale detect (uint16_t pcs, int bass)
{
    Scale best { chordRoot (pcs, bass), 0 };
    int bestFit = -1;
    for (int k = 0; k < numModes; ++k)
    {
        const Scale s { best.root, preference[k] };
        int fit = 0;
        for (int pc = 0; pc < 12; ++pc)
            if (has (pcs, pc) && has (s.mask(), pc))
                ++fit;
        if (fit > bestFit) { bestFit = fit; best = s; }
    }
    return best;
}

// A chord's notes for the panel, upwards from its root: "C E G".
inline std::string chordNotes (uint16_t pcs, int root)
{
    std::string s;
    for (int i = 0; i < 12; ++i)
        if (has (pcs, root + i)) s += (s.empty() ? "" : " ") + std::string (noteName[(root + i) % 12]);
    return s;
}

// The pitch wheel's step in SCALE and ARP modes (`mask`: the scale's or the chord's notes): the offset (whole semitones, -range..range) nearest to `raw` semitones
// whose note is in the mask or is the played note itself (so the wheel at rest never moves the note). `current`
// (or a value outside the range for none) is kept unless another step is closer by more than `hysteresis`
// semitones, so a wheel resting near a boundary doesn't flutter.
inline int scaleStep (float raw, int note, int range, uint16_t mask, int current, float hysteresis)
{
    int best = 0;
    float bestDist = 1e9f;
    for (int o = -range; o <= range; ++o)
        if (o == 0 || has (mask, note + o))
        {
            const float d = raw > (float) o ? raw - (float) o : (float) o - raw;
            if (d < bestDist) { bestDist = d; best = o; }
        }
    if (current >= -range && current <= range && current != best && (current == 0 || has (mask, note + current)))
    {
        const float dc = raw > (float) current ? raw - (float) current : (float) current - raw;
        if (dc - bestDist < 2.0f * hysteresis)
            return current;
    }
    return best;
}
} // namespace mug::scales
