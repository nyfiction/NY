#pragma once
#include "EffectsCore/CycleShaper.h"
#include <algorithm>
#include <cmath>

// What SHAPE and BLEND make of two cycles, for the little pictures on the EVERY 2ND CYCLE keys: the engine's own sum, without
// any sound (WIDTH and HOW MUCH are left out: the owner asked for these two). SoundTests compares it with the engine.
namespace deepmorph
{
struct ResultShape
{
    int shape = fx::cycleshaper::saw;
    float removed = 0, stretched = 1;
    bool keep = false;                 // every cycle drawn alike

    ResultShape (int shapeToUse, float blend) : shape (shapeToUse)
    {
        const float part = std::clamp (blend / 100, 0.0f, 1.0f);
        removed = part <= 0 ? 1.0f : part >= 1 ? 0.0f : std::sqrt (2.0f) * std::cos (0.25f * tau * part);
        stretched = part <= 0 ? 0.0f : part >= 1 ? 1.0f : std::sin (0.25f * tau * part);
        // (one upside down where their low notes would cancel, as the engine does)
        float r[2] {}, s[2] {};
        for (int i = 0; i < 128; ++i)
        {
            const float u = ((float) i + 0.5f) / 64, turn = 0.5f * tau * u, a = u < 1 ? cycle (shape, u) : 0.0f, b = cycle (shape, 0.5f * u);
            r[0] += a * std::cos (turn); r[1] += a * std::sin (turn);
            s[0] += b * std::cos (turn); s[1] += b * std::sin (turn);
        }
        if (r[0] * s[0] + r[1] * s[1] < -0.25f * std::hypot (r[0], r[1]) * std::hypot (s[0], s[1])) removed = -removed;
    }
    float at (float u) const { if (keep) return cycle (shape, u < 1 ? u : u - 1); return (u < 1 ? removed * cycle (shape, u) : 0.0f) + stretched * cycle (shape, 0.5f * u); }   // u 0..2: the two cycles

    static float cycle (int shape, float p)   // one cycle, p 0..1, up is up; VOICE: an example, as on its key
    {
        using namespace fx::cycleshaper;
        switch (shape)
        {
            case voice:    return 0.75f * std::sin (2 * tau * p) * (1 - 0.35f * p) + 0.35f * std::sin (tau * p + 0.4f) - 0.12f;
            case sine:     return std::sin (tau * p);
            case triangle: return p < 0.25f ? 4 * p : p < 0.75f ? 2 - 4 * p : 4 * p - 4;
            case pulse:    return p < 0.5f ? 1.0f : -1.0f;
            default:       return 1 - 2 * p;
        }
    }
    static constexpr float tau = 6.2831853f;
};
}
