// Pattern variations (M6): controlled, drum&bass/jungle-style randomization of each bar a pattern
// plays, generated once and then STORED (saved with the song), so playback and offline bounce
// are always identical.
//
// What a variation does to one bar of a pattern (all scaled by Amount 0..1):
//   - velocity humanizing   (accents barely move, other hits up to +-20%)
//   - small omissions       (never an accent 'X': the backbone always stays)
//   - ghost-note additions  (ghost snare, voice 5, on off-beat 16ths next to nothing loud)
//   - kick pushes           (an extra two-step kick on the "a" of 1 or 3, verse/chorus only)
//   - open-hat swaps        (an off-beat closed hat becomes an open hat)
//   - fills                 (FILLS, not Amount, 1.10.0: the last beat of every 4th bar, two beats
//                            of every 8th: snare rolls, tom runs or kick/snare chops)
// Voice roles follow the factory kit: 1 kick, 2 snare, 3 closed hat, 4 open hat, 5 ghost snare,
// 6 tom, 7 ride, 8 sub.
//
// Storage keys (user decision 10):
//   Pattern + Bar : (pattern, absolute bar number)        every bar of the song is its own
//   Pattern only  : (pattern, bar number mod cycle 4/8/16) the pattern repeats a cycle of bars
// A variation is created only when its bar plays and none exists yet. "Clear" (per pattern or
// all) discards a pattern's variations; new ones are generated with a new seed. Amount 0 plays
// the patterns as written but for the fills (stored variations are kept, and come back when Amount
// is raised); FILLS 0 too: exactly as written.
//
// Threads: the audio thread is the only writer (generation happens while playing, so a bounce
// of never-played bars generates exactly what playback would have). Other threads read entries
// for saving through a per-entry sequence lock. A restored song builds a new store off the
// audio thread and swaps it in.
//
// No JUCE dependency, no allocation on the audio thread.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>
#include "Groove.h"

namespace jung
{
struct VarHit
{
    float pos = 0.0f;        // quarter notes from the start of the pattern bar
    float velocity = 1.0f;
    int8_t voice = 0;
    int8_t layer = 0;
    int8_t slice = -1;
    bool accent = false;
};

struct VarBar
{
    static constexpr int maxHits = 144;   // (64 until 1.10.0: busy 7/4 bars lost their last hits)
    int count = 0;
    std::array<VarHit, maxHits> hits {};

    bool add (const VarHit& h)
    {
        if (count >= maxHits)
            return false;
        hits[(size_t) count++] = h;
        return true;
    }
};

namespace variation
{
    inline constexpr int kick = 0, snare = 1, closedHat = 2, openHat = 3, ghost = 4, tom = 5, ride = 6, sub = 7;

    // Deterministic random numbers (xorshift64*).
    struct Rng
    {
        uint64_t s;
        explicit Rng (uint64_t seed) : s (seed ? seed : 0x9E3779B97F4A7C15ull) {}
        uint64_t next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return s * 2685821657736338717ull; }
        float uniform() { return (float) ((next() >> 40) * (1.0 / 16777216.0)); }   // [0, 1)
        float bipolar() { return uniform() * 2.0f - 1.0f; }
        bool chance (float p) { return uniform() < p; }
    };

    inline uint64_t mix (uint64_t a, uint64_t b)
    {
        uint64_t x = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }

    // How many beats of fill a bar gets (1.10.0). `count` = the bar's number counted from the key press, `draw` = the
    // bar's own random number (0..1): FILLS is the chance in every 4th bar, half as much again in every 8th, whose fill
    // is two beats long. Every pattern alike. Not in a bar the pattern itself ends its 4 bars with, unless the host's
    // bar is shorter than the pattern's (hostBar, quarter notes): that cut its ending off.
    inline int fillBeats (const Pattern& p, int patternBar, int64_t count, double hostBar, float fills, float draw)
    {
        if (fills <= 0.0f || ((count % 4) + 4) % 4 != 3)
            return 0;
        const double barLen = p.barLength();
        const int steps = (int) std::lround (std::min (barLen, hostBar) / (p.pulse() / 4.0));
        if (steps < 6)
            return 0;
        const bool big = ((count % 8) + 8) % 8 == 7;
        if (draw >= fills * (big ? 1.5f : 1.0f))
            return 0;
        if (p.bars >= 4 && hostBar > barLen - 1.0e-6)
        {
            auto sameAs = [&] (int other)   // the two bars' written hits are the same
            {
                const double shift = (other - patternBar) * barLen;
                auto inBar = [&] (const Step& s, int b) { return s.layer == 0 && s.pos >= b * barLen - 1.0e-9 && s.pos < (b + 1) * barLen - 1.0e-9; };
                size_t i = 0, j = 0;
                for (;; ++i, ++j)
                {
                    while (i < p.steps.size() && ! inBar (p.steps[i], patternBar)) ++i;
                    while (j < p.steps.size() && ! inBar (p.steps[j], other)) ++j;
                    if (i == p.steps.size() || j == p.steps.size())
                        return i == p.steps.size() && j == p.steps.size();
                    const auto& a = p.steps[i];
                    const auto& b = p.steps[j];
                    if (a.voice != b.voice || a.velocity != b.velocity || a.slice != b.slice || std::abs (a.pos + shift - b.pos) > 1.0e-6)
                        return false;
                }
            };
            bool own = true;
            for (int other = 0; other < p.bars && own; ++other)
                own = other == patternBar || ! sameAs (other);
            if (own)
                return 0;
        }
        return big && steps >= 12 && hostBar < barLen + 1.0e-6 ? 2 : 1;   // (a longer host bar repeats the last beat)
    }

    // Builds the variation of one bar. `patternBar` = which bar of the pattern (0..bars-1); `fill` = how many beats
    // of fill it ends with (fillBeats); `hostBar` = the host's bar: a fill ends there when it is the shorter one.
    // Pure: same inputs, same output.
    inline void generate (const Pattern& p, int patternIndex, int patternBar, float amount, uint64_t seed, VarBar& out,
                          int fill = 0, double hostBar = 1.0e9)
    {
        out.count = 0;
        const double barLen = p.barLength();
        const double start = patternBar * barLen;
        const float grid = (float) (p.pulse() / 4.0);   // a 16th
        const bool eighths = p.denominator >= 8;        // 1.5.0: 7/8, 5/8 (see BeatGrid)
        const int gridSteps = std::max (1, (int) std::lround (barLen / grid));
        const auto role = roleOf (patternIndex);
        Rng rng (seed);
        const float a = std::clamp (amount, 0.0f, 1.0f);

        auto gridOf = [&] (float pos) { return (int) std::lround (pos / grid); };
        auto has = [&] (int voice, int g)
        {
            for (int i = 0; i < out.count; ++i)
                if (out.hits[(size_t) i].voice == voice && gridOf (out.hits[(size_t) i].pos) == g)
                    return true;
            return false;
        };
        auto loudAt = [&] (int g)   // a kick or snare that is not a ghost
        {
            for (int i = 0; i < out.count; ++i)
            {
                const auto& h = out.hits[(size_t) i];
                if ((h.voice == kick || h.voice == snare) && h.velocity > 0.5f && gridOf (h.pos) == g)
                    return true;
            }
            return false;
        };

        // 1. The written bar, humanized; some non-accents left out.
        for (const auto& s : p.steps)
        {
            const double q = s.pos - start;
            if (q < -1.0e-9 || q >= barLen - 1.0e-9)
                continue;
            VarHit h { (float) std::max (0.0, q), s.velocity, (int8_t) s.voice, (int8_t) s.layer, (int8_t) s.slice, s.accent };
            const float jitter = rng.bipolar();   // drawn for every hit, so later choices don't shift
            const float drop = rng.uniform();
            if (h.accent)
                h.velocity = std::clamp (h.velocity * (1.0f + 0.04f * a * jitter), 0.05f, 1.0f);
            else
            {
                h.velocity = std::clamp (h.velocity * (1.0f + 0.2f * a * jitter), 0.05f, 1.0f);
                const bool fragile = h.voice == closedHat || h.voice == ghost || h.voice == ride || h.voice == openHat;
                if (drop < a * (fragile ? 0.12f : 0.05f))
                    continue;
            }
            out.add (h);
        }

        // 2. Ghost notes on off-beat 16ths, never next to a loud kick/snare.
        for (int g = 1; g < gridSteps; g += 2)
        {
            const bool want = rng.chance (a * (role == PatternRole::breakdown ? 0.3f : 0.2f));
            if (want && ! has (ghost, g) && ! loudAt (g) && ! loudAt (g + 1) && ! loudAt (g - 1))
                out.add ({ (float) g * grid, 0.25f + 0.15f * rng.uniform(), (int8_t) ghost, 0, -1, false });
        }

        // 3. Two-step kick pushes (the "a" of beats 1 and 3), not in breaks.
        if (role != PatternRole::breakdown)
            for (int g : { 3, eighths ? gridSteps - 5 : 11 })   // x/8: before the beat the bar ends with
                if (g < gridSteps && rng.chance (a * 0.1f) && ! has (kick, g) && ! loudAt (g))
                    out.add ({ (float) g * grid, 0.7f + 0.2f * rng.uniform(), (int8_t) kick, 0, -1, false });

        // 4. An off-beat closed hat opens up.
        if (rng.chance (a * 0.15f))
        {
            const BeatGrid beats (p);
            const float r = rng.uniform();
            const int g = eighths ? 2 + gridOf ((float) beats.start[(size_t) std::min (beats.count - 1, (int) (r * (float) beats.count))])
                                  : 2 + 4 * (int) (r * (float) std::max (1, gridSteps / 4));
            for (int i = 0; i < out.count; ++i)
            {
                auto& h = out.hits[(size_t) i];
                if (h.voice == closedHat && ! h.accent && gridOf (h.pos) == g)
                {
                    h.voice = openHat;
                    h.slice = -1;   // 1.7.6: the closed hat's recording is not one of the open hat's
                    break;
                }
            }
        }

        // 5. The fill, at the end of the bar that is heard.
        const int fillEnd = std::min (gridSteps, (int) std::lround (std::min (barLen, hostBar) / grid));
        if (fill > 0 && fillEnd >= 4)
        {
            const int from = std::max (0, fillEnd - fill * 4);
            // Clear kicks, snares, ghosts, toms and subs in the fill (hats and ride stay).
            int w = 0;
            for (int i = 0; i < out.count; ++i)
            {
                const auto& h = out.hits[(size_t) i];
                const bool drum = h.voice == kick || h.voice == snare || h.voice == ghost || h.voice == tom || h.voice == sub;
                if (! (drum && gridOf (h.pos) >= from))
                    out.hits[(size_t) w++] = h;
            }
            out.count = w;

            const int type = (int) (rng.uniform() * 3.0f);
            for (int g = from; g < fillEnd; ++g)
            {
                const float ramp = (float) (g - from + 1) / (float) (fillEnd - from);   // 0..1 across the fill
                const bool last = g == fillEnd - 1;
                switch (type)
                {
                    case 0:   // snare roll, building up
                        out.add ({ (float) g * grid, 0.45f + 0.55f * ramp, (int8_t) snare, 0, -1, last });
                        break;
                    case 1:   // tom run, snare on the last 16th
                        out.add ({ (float) g * grid, last ? 1.0f : 0.6f + 0.3f * ramp, (int8_t) (last ? snare : tom), 0, -1, last });
                        break;
                    default:  // kick/snare chop
                        if ((g - from) % 2 == 0 || last)
                            out.add ({ (float) g * grid, last ? 1.0f : 0.7f + 0.2f * rng.uniform(),
                                       (int8_t) ((g - from) % 4 == 0 ? kick : snare), 0, -1, last });
                        break;
                }
            }
        }

        // Keep time order. Insertion sort: stable, in place (std::stable_sort may allocate).
        for (int i = 1; i < out.count; ++i)
        {
            const VarHit h = out.hits[(size_t) i];
            int j = i - 1;
            for (; j >= 0 && out.hits[(size_t) j].pos > h.pos; --j)
                out.hits[(size_t) j + 1] = out.hits[(size_t) j];
            out.hits[(size_t) j + 1] = h;
        }
    }
} // namespace variation
} // namespace jung
