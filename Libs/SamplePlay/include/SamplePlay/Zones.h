// What an instrument plays: a view of one sample's zones, and that view prepared for playing (loop points, periods).
//
// Plain C++ (no JUCE). The view doesn't own the audio: PreparedZones keeps whoever owns it alive (`owner`), so a
// SampleCore ZoneSet (Sample Cutter) or Jung's own sample storage can be played without copying.

#pragma once

#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace sampleplay
{
struct ZoneSetView
{
    const float* const* channels = nullptr;   // numChannels pointers to numFrames floats each
    int numChannels = 0, numFrames = 0;
    double rate = 48000.0;                    // the sample's own rate
    int count = 0;                            // zones
    const int* starts = nullptr;              // each zone's first frame; zone z ends where z + 1 starts (the last: numFrames)
    const int* roots = nullptr;               // each zone's MIDI root
    const int* tags = nullptr;                // what a picker chooses by (the general instrument: the kind index)
    const int* chordIntervals = nullptr;      // optional: a chord zone's interval in semitones (0 = a single note)
    const int* noteIndex = nullptr;           // optional: reported back (the analysis note a zone came from)

    int zoneStart (int z) const { return starts[z]; }
    int zoneEnd (int z) const { return z + 1 < count ? starts[z + 1] : numFrames; }
    int zoneLength (int z) const { return zoneEnd (z) - zoneStart (z); }
};

// A take's loop (frames from the zone's start): see findLoop in Loops.h.
struct LoopPoints
{
    int start = 0, end = 0, fade = 0;
    float match = 1.0f;           // how alike the end and the stretch before the start are (correlation, -1..1)
    int block = 480;              // the gain curve's step (frames)
    std::vector<float> gain;      // per block from the zone's start (1 before the loop's start)
    int steady = 0;               // 1.9.0: frames: past the attack, where the sound has settled (the envelope starts here)
    std::vector<float> level;     // 1.6.0: the take's level per block (RMS, smoothed over 100 ms; Dynamic's level match)
    bool valid() const { return end - start > 0 && fade > 0 && start >= fade; }
    float gainAt (double pos) const
    {
        const double b = pos / block - 0.5;
        const int i = (int) std::floor (b);
        if (i < 0 || gain.empty())
            return gain.empty() ? 1.0f : gain.front();
        if (i + 1 >= (int) gain.size())
            return gain.back();
        const float t = (float) (b - i);
        return gain[(size_t) i] + t * (gain[(size_t) i + 1] - gain[(size_t) i]);
    }
    // the crossfade's two gains at g (0..1 through the fade), keeping the loudness steady for any match: alike sides
    // fade straight (0.5 + 0.5 in the middle), unrelated ones at equal power (0.71 + 0.71), between by the correlation
    void fadeGains (float g, float& out, float& in) const
    {
        const float th = g * 1.5707963f, a = std::cos (th), b = std::sin (th);
        const float norm = 1.0f / std::sqrt (std::max (0.1f, 1.0f + 2.0f * a * b * std::max (-0.9f, match)));
        out = a * norm;
        in = b * norm;
    }
};

struct PreparedZones
{
    ZoneSetView view;
    std::vector<LoopPoints> loops;     // per zone
    std::vector<double> periods;       // per zone, frames of the sample
    std::shared_ptr<const void> owner; // keeps the audio and the arrays behind `view` alive
};

// Loop points and periods for every zone. Not on the audio thread (it scans the audio: ~50 ms for 180 takes).
struct LoopOptions;   // Loops.h (1.15.0)
std::shared_ptr<const PreparedZones> prepare (const ZoneSetView&, std::shared_ptr<const void> owner);
std::shared_ptr<const PreparedZones> prepare (const ZoneSetView&, std::shared_ptr<const void> owner, const LoopOptions&);
// 1.17.0: the zones' loops are searched on every core (each zone on its own: the same result as one by one).
// `progress` (may be empty) is called on the calling thread with 0..1 as zones finish.
std::shared_ptr<const PreparedZones> prepare (const ZoneSetView&, std::shared_ptr<const void> owner, const LoopOptions&,
                                              const std::function<void (float)>& progress);
} // namespace sampleplay
