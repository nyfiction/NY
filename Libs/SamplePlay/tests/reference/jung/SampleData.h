// A decoded sample in memory, shared between the loader (which creates it), the sample
// manager (which owns and eventually frees it) and the audio thread (which only reads it).
//
// The audio thread never allocates or frees SampleData. It counts the hits that are playing a
// sample (playingHits), so the manager knows when an old sample can be freed safely.

#pragma once

#include <algorithm>
#include <atomic>
#include <string>
#include <vector>
#include <array>

namespace jung
{
struct SampleData
{
    std::string id;                    // stable library ID, e.g. "factory:Breaks/DevBreak_170"
    std::vector<float> channels[2];    // 1 (mono) or 2 (stereo) channels are filled
    int numChannels = 0;
    int numFrames = 0;
    double sampleRate = 44100.0;
    std::vector<int> markers;          // slice start frames from the library (sorted), may be empty
    std::vector<int> roots;            // 0.29.0, pitched (bass) samples: each zone's root note (MIDI),
                                       // one per marker; or one for a whole sample
    std::vector<int> articulations;    // 0.63.0, optional: each zone's articulation (0 plain, 1 vibrato)
    float articulationReach = 0.0f;    // 0.72.0, optional: how many extra semitones a note may go for its kind (0 = default)
    // 0.89.0, zone scheme 2 (Engine/ZoneKinds.h), optional. With kinds, `articulations` = zonekind::heldTags (computed).
    int zoneScheme = 0;
    std::vector<int> kinds;
    std::vector<std::array<int, 2>> chordNotes;
    int heldChoice = -1;
    bool hasKinds() const { return ! kinds.empty() && kinds.size() >= markers.size() && ! markers.empty(); }

    mutable std::atomic<int> playingHits { 0 };   // changed by the audio thread only (through const pointers)

    const float* channel (int c) const { return channels[std::min (c, numChannels - 1)].data(); }

    // The frame range [start, end) of one slice.
    //   sliceCount 0  = the whole sample
    //   sliceCount -1 = the library's markers (whole sample if there are none)
    //   sliceCount N  = N equal parts
    // The slice index wraps around, so a sequencer step can ask for any slice number.
    void region (int sliceCount, int slice, int& start, int& end) const
    {
        start = 0;
        end = numFrames;
        if (numFrames <= 0)
            return;

        if (sliceCount < 0)
        {
            const int n = (int) markers.size();
            if (n == 0)
                return;
            const int s = ((slice % n) + n) % n;
            start = std::clamp (markers[(size_t) s], 0, numFrames);
            end = s + 1 < n ? std::clamp (markers[(size_t) s + 1], start, numFrames) : numFrames;
        }
        else if (sliceCount > 1)
        {
            const int s = ((slice % sliceCount) + sliceCount) % sliceCount;
            start = (int) ((long long) numFrames * s / sliceCount);
            end = (int) ((long long) numFrames * (s + 1) / sliceCount);
        }
    }
};
} // namespace jung
