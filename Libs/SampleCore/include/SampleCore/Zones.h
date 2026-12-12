// The zone set: an analysed recording's takes as one multi-zone sample (Jung's "Multi" file), in memory and on disk.
//
// Each take (an included, readable note):
//   - from 2 ms before its -30 dB attack (1 ms fade-in) to its end, or 1 ms before an end click;
//   - a SLIDE, RISE or FALL is kept WHOLE, the pitch move included (slides since 1.0.0, rises and falls since 1.1.0:
//     Jung's Groove plays such a note by its take, so it must be heard moving); its root stays the starting note.
//     A long plain / vibrato note leaving its pitch as it is released is trimmed there (12 ms fade); else a 5 ms
//     fade-out;
//   - tuned to its root: read 2^((root - measured pitch) / 12) times faster (4-point Hermite);
//   - a 20 Hz 2nd-order Butterworth high-pass (from rest, per take);
//   - levelled: RMS 0.1 over its first 300 ms (so every take starts equally loud);
// then the whole set is scaled to -1 dBFS.
//
// On disk: "<name>.wav" (24-bit, or the source's depth if more; float stays float) + "<name>.json", one entry of
// Jung's library.json, zone scheme 2:
//   file           the WAV's file name
//   slices         each zone's first frame
//   roots          each zone's MIDI root (a chord: its lower note; a slide: its starting note)
//   articulations  only when both occur: 1 = the held choice's takes, 0 = every other take (Jung clamps to 0..1)
//   zoneScheme     2
//   kinds          each zone's kind: "long", "short", "vibrato", "fall", "rise", "slide", "harmonic", "chord"
//   chordNotes     each zone's [lower, upper] MIDI for a chord, [] otherwise
//   heldChoice     "vibrato" (a note's vibrato takes held where it has one, else its long ones) or "plain"
//   chords         1.8.0, only when a zone is a chord take (Chop's Chords instrument): per zone {} or { "name": "C/E",
//                  "root": "C", "quality": "maj", "rootNote", "bass", "top" (MIDI), "position" (the notes' mean MIDI
//                  pitch: how high or low it sounds), "inversion" (0 root in the bass, 1 third, 2 fifth, 3 seventh; -1
//                  another note), "notes" (MIDI), "cents" (as recorded, before tuning), "confidence" (0..1) }

#pragma once

#include "Analyser.h"
#include "Files.h"

namespace samplecore
{
enum class HeldChoice
{
    vibratoElseLongPlain,   // held = a note's long vibrato takes; a note without one: its long plain takes
    longPlainOnly           // held = a note's long plain takes; a note without one: its long vibrato takes
};
const char* heldChoiceName (HeldChoice);   // "vibrato" / "plain" (the JSON's heldChoice)

// The zone tags the held choice gives (index = note index): -1 not in the zone file (excluded / unclear), 1 the held
// choice's takes, 0 every other take (shorts, falls, slides..., and the long takes the choice passed over).
std::vector<int> zoneTags (const Analysis&, HeldChoice);

// True if the take goes into the zone set whole, its pitch move included: slides, rises, falls.
bool keptWhole (const Note&);

struct ZoneSet
{
    double rate = 0.0;
    Channels channels;
    std::vector<int> slices, roots, tags, noteIndex;   // per zone: start frame, root, tag, the analysis note it came
                                                       // from (-1 when read from a file)
    std::vector<int> kinds;                            // per zone: its kind (an index in allKinds; -1 unknown)
    std::vector<std::vector<int>> chordNotes;          // per zone: a chord's notes, else empty
    std::vector<ChordInfo> chordInfo;                  // 1.8.0: per zone: a chord take's chord (Chords.h), else not valid
    std::vector<int> generated;                        // 2.5.0: per zone: its note's generatedShift (0 = recorded)
    bool tagged = false;                               // both tags present: "articulations" is written
    int frames() const { return channels.empty() ? 0 : (int) channels[0].size(); }
    int zones() const { return (int) slices.size(); }
    int zoneEnd (int z) const { return z + 1 < zones() ? slices[(size_t) z + 1] : frames(); }
};

// The zone file's zones: every included take, by (root, kind, onset), tags from zoneTags.
// 1.7.0: a note marked `processed` (a take read back from a zone file) is copied from attack - 2 ms to its end as it
// is: no retuning, high-pass, fades or levelling (they were done when it was made); the whole is still put at -1 dBFS.
ZoneSet renderZones (const Audio&, const Analysis&, HeldChoice);
// Every included take, the same processing, by (kind, root, onset), tag = its kind's index in allKinds (for playing
// one kind at a time).
ZoneSet renderTakes (const Audio&, const Analysis&);

// Writes `zs` as `wav` + the same name with ".json" (each via a temp file). `sourceBits` / `isFloat`: the recording's
// format (the WAV is 24-bit or more). False and `error` on failure.
bool writeZoneFile (const ZoneSet& zs, const std::filesystem::path& wav, HeldChoice, int sourceBits, bool isFloat,
                    std::string& error);

// Reads a zone file back from its JSON (the WAV named in "file", next to it). A file without "articulations" has
// every tag 0; one without "kinds" (zone scheme 1) has every kind -1.
struct ZoneFile
{
    ZoneSet zones;
    int scheme = 1;
    HeldChoice held = HeldChoice::vibratoElseLongPlain;
    std::filesystem::path wav;
    int bits = 24;
    bool isFloat = false;
};
bool readZoneFile (const std::filesystem::path& json, ZoneFile&, std::string& error);

namespace dsp
{
    // 2nd-order Butterworth high-pass (RBJ), in place, from rest.
    void highPass (std::vector<float>& x, double rate, double hz);
    // Reads x at a rate `ratio` times faster (4-point Hermite, as Jung's speedUp): ratio > 1 raises the pitch.
    std::vector<float> resample (const std::vector<float>& x, double ratio);
    // Linear fades over the first / last samples of every channel.
    void fade (Channels&, int fadeInSamples, int fadeOutSamples);
}
} // namespace samplecore
