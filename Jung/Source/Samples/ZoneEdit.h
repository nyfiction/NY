// The sample editor's model (0.76.0, phase 2): a sample's zones as editable regions of its audio, and how an edited
// sample is made and saved.
//
// An edit never changes a file. The sample being edited is decoded once (the "source"); every change makes a new
// SampleData from the source (renderEdit), which the voice plays at once (SampleManager::publishEdited) so you hear
// the edit. Save writes that result as a USER sample: a WAV in Jung's own user folder plus its entry in that
// folder's library.json, exactly the format of the factory library. The edits are written into the audio, as the
// factory library's tools do: each zone's frames are copied, trimmed, gain-adjusted and, if it has a fine tune,
// resampled so its root is exact. So the engine plays a user sample like any other, and Jung never plays a file
// from outside its own folders.
//
// A zone: frames [start, end) of the source. Bass zones also have a root (MIDI), a tune correction in cents (+ raises
// the take) and a tag (0 a take for short notes, 1 for held notes, -1 none). Drum zones are slices (start, end, gain).

#pragma once
#include <array>

#include <filesystem>
#include <string>
#include "../Engine/SampleData.h"
#include <memory>
#include <vector>

namespace jung
{
struct EditZone
{
    int start = 0, end = 0;   // source frames
    int root = -1;            // bass: MIDI root; drums: -1
    float cents = 0.0f;       // a tune correction, -100..100 (+ = the take sounds higher)
    float gainDb = 0.0f;      // -24..+12
    int tag = -1;             // bass: 0 short notes, 1 held notes, -1 none
    int kind = -1;            // 0.89.0, zone scheme 2: zonekind::longNote.. (-1 none); with kinds the tags follow them
    float strength = -1.0f;   // 1.8.0: drums: how hard this slice was hit (-1 = not given)
    std::array<int, 2> chord { -1, -1 };   // 0.89.0: a chord zone's [lower, upper] (MIDI)

    bool operator== (const EditZone&) const = default;
};

struct EditState
{
    std::vector<EditZone> zones;
    float reach = 0.0f;       // bass: articulationReach (0 = the engine's default)
    bool pitched = false;     // a bass sample (roots), else drum slices
    int heldChoice = -1;      // 0.89.0: zonekind::heldVibrato / heldPlain (-1 = not given)
    int zoneScheme = 0;       // 0.89.0

    bool operator== (const EditState&) const = default;
};

// The zones as the engine plays a sample now. Bass: its markers (or the whole file); drums: sliceCount as the voice's
// SLICES (-1 markers, 0 the whole sample, N equal parts).
EditState editStateFrom (const SampleData&, bool pitched, int sliceCount);

// A new sample made from `source` with the edits (frames copied zone by zone, in order). Zones are written one after
// another; a short fade where a zone's edge was cut (not where it joins its neighbour as it did in the source).
std::unique_ptr<SampleData> renderEdit (const SampleData& source, const EditState&, const std::string& id);

// The pitch of a zone (YIN on its first quarter second after the attack): its nearest MIDI note and the correction in
// cents that tunes it exactly. False if no clear pitch.
bool detectRoot (const SampleData&, int start, int end, int& root, float& correctionCents);

// Writes `data` as a user sample <userRoot>/<category>/<name>.wav (24-bit) and its library.json entry. id = the new
// "user:<category>/<name>". Overwrites a user sample of that name.
bool writeUserSample (const SampleData&, const std::filesystem::path& userRoot, const std::string& category, const std::string& name,
                      double bpm, std::string& id, std::string& error);

// A name that is a legal file name and not taken yet in <userRoot>/<category> (adds " 2", " 3"...).
std::string uniqueUserSampleName (const std::filesystem::path& userRoot, const std::string& category, const std::string& wanted);
} // namespace jung
