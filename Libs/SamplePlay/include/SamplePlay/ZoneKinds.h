// Zone kinds (copied from Jung's Engine/ZoneKinds.h, Jung 0.100.0; the bass instrument's picker needs them).
// 0.89.0: zone scheme 2 (written by the owner's Sample Cutter app): each zone of a pitched sample has a KIND.
//   long     a held plain note            short    a short plain note         vibrato  a note with finger vibrato
//   fall     the pitch falls as the finger lifts (the zone is trimmed just before)          rise  the same, upwards
//   slide    it moves to a new note and holds it (trimmed before it moves)
//   harmonic a natural harmonic            chord    two notes at once (a double stop): chordNotes [lower, upper], root = lower
// Ordinary pattern notes play long / short / vibrato zones only: a held note (a beat or more) the root's held kind, a
// shorter one "short". The other kinds ("special") play only when a Groove note asks for them (lane "Bk").
// "heldChoice": vibrato = a root's vibrato takes are its held ones where it has any, else its long takes; plain = the
// reverse. No JUCE: the engine, the library and the Groove code share it.

#pragma once

#include <array>
#include <string_view>
#include <vector>

namespace sampleplay::zonekind
{
inline constexpr int none = -1, longNote = 0, shortNote = 1, vibrato = 2, fall = 3, rise = 4, slide = 5, harmonic = 6, chord = 7;
inline constexpr int count = 8;
inline constexpr std::array<const char*, count> names { "long", "short", "vibrato", "fall", "rise", "slide", "harmonic", "chord" };

inline constexpr int heldVibrato = 0, heldPlain = 1;   // "heldChoice"

inline int fromName (std::string_view s)
{
    for (int k = 0; k < count; ++k)
        if (s == names[(size_t) k])
            return k;
    return none;
}
inline const char* nameOf (int k) { return k >= 0 && k < count ? names[(size_t) k] : ""; }
inline bool isSpecial (int k) { return k >= fall; }   // never for ordinary notes

// The Groove lane "Bk" (0.89.0): a bass note asks for a special kind: f fall, r rise, l slide, h harmonic, c chord ("." none).
// 0.91.0: a chord of a given interval (semitones between its two notes): m minor 3rd, M major 3rd, 4 fourth, 5 fifth.
inline int fromLaneChar (char c)
{
    switch (c)
    {
        case 'f': return fall;
        case 'r': return rise;
        case 'l': return slide;
        case 'h': return harmonic;
        case 'c': case 'm': case 'M': case '4': case '5': return chord;
        default:  return none;
    }
}
inline int chordIntervalOf (char c) { return c == 'm' ? 3 : c == 'M' ? 4 : c == '4' ? 5 : c == '5' ? 7 : 0; }   // 0 = any
inline char laneCharOf (int k, int interval = 0)
{
    switch (k)
    {
        case fall: return 'f';
        case rise: return 'r';
        case slide: return 'l';
        case harmonic: return 'h';
        case chord: return interval == 3 ? 'm' : interval == 4 ? 'M' : interval == 5 ? '4' : interval == 7 ? '5' : 'c';
        default: return '.';
    }
}

// The kind a root's held notes play: vibrato where the root has a vibrato take (heldVibrato), else long; or the reverse.
inline int heldKindOf (const std::vector<int>& roots, const std::vector<int>& kinds, int heldChoice, int root)
{
    const int first = heldChoice == heldPlain ? longNote : vibrato, second = heldChoice == heldPlain ? vibrato : longNote;
    for (size_t z = 0; z < roots.size() && z < kinds.size(); ++z)
        if (roots[z] == root && kinds[z] == first)
            return first;
    return second;
}

// The held (1) / other (0) tag of every zone, from the kinds and the held choice ("articulations" in library.json).
inline std::vector<int> heldTags (const std::vector<int>& roots, const std::vector<int>& kinds, int heldChoice)
{
    std::vector<int> tags (kinds.size(), 0);
    for (size_t z = 0; z < kinds.size() && z < roots.size(); ++z)
        if (! isSpecial (kinds[z]) && kinds[z] != shortNote && kinds[z] == heldKindOf (roots, kinds, heldChoice, roots[z]))
            tags[z] = 1;
    return tags;
}
} // namespace sampleplay::zonekind
