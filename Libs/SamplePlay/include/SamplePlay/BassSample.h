// What the bass instrument plays, and the time it plays at: Jung's shapes (copied from Jung 0.100.0's
// Engine/SampleData.h and ModMatrix.h), so Jung's own data maps onto them one to one.
//
//   BassSample  one pitched sample: its channels (1-2, not owned), its zones (markers = start frames, roots, the held
//               tags "articulations", kinds, chord notes, reach). Jung's library computes `articulations` from the
//               kinds when it has them (zonekind::heldTags); so does FromSampleCore's bassSampleOf.
//   Timeline    the song position (frames, quarter notes) and tempo at a block's first frame: the control rate, the
//               LFO and the modelled vibrato run on it, so playback and an offline bounce are identical.
// No JUCE, no allocation on the audio thread.

#pragma once

#include "ZoneKinds.h"
#include "Zones.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sampleplay
{
struct BassSample
{
    const float* channels[2] { nullptr, nullptr };   // 1 (mono) or 2 (stereo) filled
    int numChannels = 0;
    int numFrames = 0;
    double sampleRate = 44100.0;
    std::vector<int> markers;          // zone start frames (sorted), may be empty
    std::vector<int> roots;            // each zone's root (MIDI), or one for a whole sample
    std::vector<int> articulations;    // optional: each zone's held tag (0 / 1)
    float articulationReach = 0.0f;    // optional: how far a note may go for its kind (0 = the default, 2 semitones)
    std::vector<int> kinds;            // optional (zone scheme 2): zonekind per zone
    std::vector<std::array<int, 2>> chordNotes;   // optional: a chord zone's [lower, upper] MIDI, else { -1, -1 }
    std::atomic<int>* playingHits = nullptr;      // optional: counted up / down by every note that plays it (Jung frees
                                                  // samples only when nothing plays them); nullptr = not counted
    std::vector<LoopPoints> loops;     // 1.12.0, optional: each zone's loop points (findLoop, frames from the zone's
                                       // start); used only with BassPlaySettings::loop. Empty = no loops (Jung today)

    bool hasKinds() const { return ! kinds.empty() && kinds.size() >= markers.size() && ! markers.empty(); }
    const float* channel (int c) const { return channels[std::min (c, numChannels - 1)]; }

    // The frame range [start, end) of one slice: sliceCount -1 = the markers (the whole sample if none), 0 = the whole
    // sample, N = N equal parts; the index wraps.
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

struct Timeline
{
    int64_t sample = 0;      // song position in samples
    double ppq = 0.0;        // song position in quarter notes
    double bpm = 120.0;
    double sampleRate = 48000.0;
};

enum class LfoShape { sine = 0, triangle, saw, square, sampleHold };

namespace mod
{
    inline constexpr int controlInterval = 32;   // samples between control-rate updates

    // splitmix64: a well-mixed hash. Returns a value in [-1, 1).
    inline float hashToBipolar (uint64_t x)
    {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        x ^= x >> 31;
        return (float) ((double) (x >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }

    // phase in cycles (any real number) -> -1..1
    inline float lfoValue (LfoShape shape, double phase, int voice)
    {
        const double cycle = std::floor (phase);
        const float p = (float) (phase - cycle);   // 0..1
        switch (shape)
        {
            case LfoShape::sine:       return std::sin (6.28318530718f * p);
            case LfoShape::triangle:   return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
            case LfoShape::saw:        return 1.0f - 2.0f * p;   // falling
            case LfoShape::square:     return p < 0.5f ? 1.0f : -1.0f;
            case LfoShape::sampleHold: return hashToBipolar ((uint64_t) (int64_t) cycle * 977ull + (uint64_t) voice * 0x2545Full + 7ull);
        }
        return 0.0f;
    }
}

namespace dsp
{
    // Per-sample multiplier that takes a value to 1/1000 (-60 dB) after `ms` milliseconds.
    inline float decayCoeff60 (float ms, float sampleRate) { return std::exp (std::log (0.001f) / std::max (1.0f, ms * 0.001f * sampleRate)); }
    // Per-sample multiplier of a one-pole smoother / decay with time constant `ms`.
    inline float decayCoeffTau (float ms, float sampleRate) { return std::exp (-1.0f / std::max (1.0f, ms * 0.001f * sampleRate)); }
}
} // namespace sampleplay
