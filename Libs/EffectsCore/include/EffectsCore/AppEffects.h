// Effects from the owner's other apps: Chop, Mug Synth and Jung (EffectsCore 1.1.0). See src/AppEffects.cpp.
#pragma once

#include "EffectsCore/Effect.h"

namespace fx
{
const std::vector<EffectInfo>& appEffects();
std::unique_ptr<Effect> createAppEffect (const std::string& name);   // nullptr: not one of them
} // namespace fx
