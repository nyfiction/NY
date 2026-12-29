// 1.8.0 (the owner): the VELOCITY knob, -100..+100 per voice, 0 = every hit as the pattern (or the player) made it. It moves
// how hard each hit is, in proportion: down scales it, up lifts it towards full strength (soft hits move most, and stay
// softer than loud ones). A sample with recordings at several strengths ("strengths" in library.json) then plays the
// recording that fits. Pure functions: the same hit gives the same result at any block size.

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace jung::velocity
{
// 1.9.0 (the owner): MASTER VELOCITY moves every voice at once: added to each voice's own VELOCITY. Its "moved by" lets a
// wheel add to it while it plays (the knob stays): the mod wheel 0..+100, the pitch wheel -100..+100. 1.10.0: aftertouch
// can add 0..+100 too (`pressure` 0..1, 0 = its Velocity option is off): the drums and the bass together, whichever key is pressed.
enum class MovedBy { none, modWheel, pitchWheel };
inline float master (float knob, int movedBy, float modWheel, float pitchWheel, float pressure = 0.0f)   // the wheels: 0..1, -1..1
{
    const float add = movedBy == (int) MovedBy::modWheel ? (modWheel <= 0.01f ? 0.0f : 100.0f * modWheel)   // (a wheel resting a hair above 0)
                    : movedBy == (int) MovedBy::pitchWheel ? 100.0f * pitchWheel : 0.0f;
    return std::clamp (knob + add + (pressure <= 0.01f ? 0.0f : 100.0f * std::min (pressure, 1.0f)), -100.0f, 100.0f);
}
// The level aftertouch's triplets play at (0, 1, 2) out of the pressure's zone. With Velocity or Intensity on as well they
// wait for the second zone (the owner, 1.10.0): the first is left to the others.
inline int tripletLevel (int zone, bool triplets, bool withOthers) { return ! triplets || (withOthers && zone < 2) ? 0 : zone; }
// How much of Velocity / Intensity a pressure (0..1) gives, 0..1. With Triplets on they are complete where the triplets begin,
// at LEVEL 2 (the owner, 1.10.4), and stay so above it; without Triplets the whole range of the key is theirs.
inline float pressureAmount (float pressure, bool triplets, float level2)
{
    return pressure <= 0.01f ? 0.0f : std::min (triplets ? pressure / std::max (level2, 0.05f) : pressure, 1.0f);
}
inline float together (float voicePush, float masterPush) { return std::clamp (voicePush + masterPush, -100.0f, 100.0f); }

inline float pushed (float v, float push)
{
    if (push == 0.0f)
        return v;
    const float a = std::clamp (push / 100.0f, -1.0f, 1.0f);
    v = std::clamp (v, 0.0f, 1.0f);
    return a < 0.0f ? v * (1.0f + 0.7f * a) : std::pow (v, 1.0f - 0.7f * a);   // -100: a full hit = a ghost (0.3)
}

// The recorded strength nearest to v (the softer of two equally near).
inline float nearestStrength (const std::vector<float>& strengths, float v)
{
    float best = strengths.front();
    for (float s : strengths)
        if (std::abs (s - v) < std::abs (best - v) || (std::abs (s - v) == std::abs (best - v) && s < best))
            best = s;
    return best;
}

// Which recording a hit plays. `slice` = the one the pattern asks for (-1 = none), written for a hit of strength `before`;
// `after` = the strength it is played at. A pattern's own choice stays unless VELOCITY moved the hit to another strength.
// `turn` picks among the takes of one strength.
inline int strokeFor (const std::vector<float>& strengths, float before, float after, int slice, int turn)
{
    const int n = (int) strengths.size();
    if (n == 0)
        return slice;
    const float want = nearestStrength (strengths, after);
    if (slice >= 0)
    {
        if (want == nearestStrength (strengths, before))
            return slice;
        turn = 0;   // the same take number of the new strength
        for (int i = 0; i < slice % n; ++i)
            turn += strengths[(size_t) i] == strengths[(size_t) (slice % n)] ? 1 : 0;
    }
    int takes = 0;
    for (float s : strengths)
        takes += s == want ? 1 : 0;
    turn = ((turn % takes) + takes) % takes;
    for (int i = 0; i < n; ++i)
        if (strengths[(size_t) i] == want && turn-- == 0)
            return i;
    return slice;
}
// What VELOCITY makes of a bass note's level (1 = nothing). A bass's compressor evens out how hard its notes are played, so
// the knob acts after it, with the drums' range (their usual curve, 0.7): a full note is 9 dB softer at -100.
inline float bassGain (float v, float push)
{
    if (push == 0.0f)
        return 1.0f;
    auto curve = [] (float x) { return 1.0f - 0.7f * (1.0f - x * x); };
    v = std::clamp (v, 0.0f, 1.0f);
    return curve (pushed (v, push)) / curve (v);
}
} // namespace jung::velocity
