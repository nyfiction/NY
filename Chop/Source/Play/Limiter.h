// The output limiter (0.18.0): keeps many keys at once from clipping (the owner: "make sure there's no audio clipping on
// the output"). Used while the General instrument plays polyphonically (after its -6 dB headroom, see Engine), and
// (0.34.0) as the user's LIMITER.
//
// 2.9.0 (the owner, through the Wuv session: apps with a regular limiter use Brickwall; "a slight change in sound is
// OK"): EffectsCore's Brickwall (1.6.0), a true-peak limiter (peaks between the samples too, 8x), channels linked, a
// smooth bell-shaped gain already complete when the peak arrives, auto release, Transparent style. Look-ahead 1 ms for
// playing: the sound is 1 ms + 32 samples later (79 frames at 48 kHz; the Look-ahead Limiter before it: 71). Under the
// ceiling it changes nothing (bit for bit, only later). Its ceiling goes from -12 to 0 dBTP, so the user's LIMITER
// runs at 0 dBTP before the Volume (the same as limiting at the Volume's level after it: a limiter scales).

#pragma once

#include <EffectsCore/Effect.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace sc
{
class Limiter
{
public:
    static constexpr float ceilingDb = -1.0f;
    static inline const float ceiling = std::pow (10.0f, ceilingDb * 0.05f);   // -1 dBTP, linear
    static constexpr int maxChannels = 2;
    static constexpr float lookAheadMs = 1.0f;

    Limiter() : unit (fx::createBuiltIn ("Brickwall"))
    {
        unit->set (4, lookAheadMs);   // Look-ahead
        unit->set (3, 1.0f);          // Auto release
        unit->set (5, 0.0f);          // Transparent
        setCeilingDb (ceilingDb);
    }

    void prepare (double r)
    {
        rate = r;
        unit->prepare (rate, maxChannels, 4096);
    }
    void reset() { unit->reset(); unit->takeLowestGain(); }
    // frames the sound comes out later: the look-ahead window (even) - 1, plus the 32-sample interpolation reach
    int latency() const { return std::max (4, 2 * (int) std::lround (lookAheadMs * 0.001 * rate / 2.0)) - 1 + 32; }
    // the level no sample (nor the waveform between samples) may leave above: -12 .. 0 dBTP (default -1)
    void setCeilingDb (float db) { unit->set (1, std::clamp (db, -12.0f, 0.0f)); }
    float currentCeiling() const { return std::pow (10.0f, unit->get (1) * 0.05f); }
    // the deepest gain reduction since the last call (1 = none), for a display
    float takeLowestGain() { return unit->takeLowestGain(); }

    void process (float* const* channels, int numChannels, int numFrames)
    {
        if (numChannels <= 0 || numFrames <= 0)
            return;
        fx::Buffer block (channels, std::min (numChannels, maxChannels), 0, numFrames);
        unit->process (block);
    }

private:
    std::unique_ptr<fx::Effect> unit;
    double rate = 48000.0;
};
} // namespace sc
