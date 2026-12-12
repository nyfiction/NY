#include "Effects.h"
#include <EffectsCore/AppEffects.h>

namespace sc
{
namespace
{
    // EffectsCore's names for Chop's effects, by Which (reverb, drive, chorus, delay)
    constexpr const char* names[Effects::count] { "Plate Reverb", "Guitar Drive", "Guitar Chorus", "Guitar Delay" };
    constexpr Effects::Which chain[Effects::count] { Effects::drive, Effects::chorus, Effects::delay, Effects::reverb };
}

Effects::Effects()
{
    for (int e = 0; e < count; ++e)
    {
        units[(size_t) e] = fx::createAppEffect (names[e]);
        units[(size_t) e]->set (0, 0.0f);   // (EffectsCore's own default is 50 %: Chop's knobs start at 0)
    }
}

Effects::~Effects() = default;

void Effects::prepare (double rate, int maxBlock)
{
    for (auto& u : units)
        u->prepare (rate > 0.0 ? rate : 48000.0, 2, std::max (1, maxBlock));
}

void Effects::reset()
{
    for (auto& u : units)
        u->reset();
}

void Effects::process (float* const* channels, int numChannels, int numFrames)
{
    if (numChannels <= 0 || numFrames <= 0)
        return;
    fx::Buffer block (channels, std::min (2, numChannels), 0, numFrames);
    for (const auto e : chain)
    {
        auto& u = *units[(size_t) e];
        u.set (0, target[(size_t) e] * 100.0f);   // EffectsCore's Amount is in % (at 0 the effect leaves the sound alone)
        if (e == drive)
            u.set (1, toneTarget * 100.0f);
        u.process (block);
    }
}
} // namespace sc
