#pragma once
// The effects (M4) live in DEV/Libs/EffectsCore since 0.37.0 (the owner: a library of their own, for other apps'
// effects to join; no JUCE: namespace fx). This is Wuv's side of it: the names Wuv's code uses, Wuv's own effects
// in the registry (chains, Normalize, Room Tone Analysis, Audio Units: Effects.cpp).
#include <EffectsCore/EffectsCore.h>
#include "EditOps.h"
#include <string>

namespace wuv
{
using fx::ParamSpec;
using fx::Effect;
using fx::EffectInfo;
using fx::NoiseProfile;
using fx::setNoiseProfile;
using fx::noiseProfileOf;
using fx::builtInEffects;

// ---------------------------------------------------------------------------------------- the bridge
// 0.40.0: Wuv's Buffer IS the library's (fx::Buffer), so the buffers need no bridge any more. These remain so callers
// read as before: a view (no copy) and an owning copy.
inline fx::Buffer fxView (Buffer& b) { return fx::Buffer (b.channelPointers(), b.numChannels(), b.numFrames()); }
inline fx::Buffer fxView (const Buffer& b)   // (for reading only)
{
    return fx::Buffer (const_cast<float* const*> (b.constChannelPointers()), b.numChannels(), b.numFrames());
}
inline Buffer fxCopy (const Buffer& b) { return Buffer (b); }   // (a copy always owns)
inline void processBlock (Effect& e, Buffer& b) { e.process (b); }

// ---------------------------------------------------------------------------------------- Wuv's registry
std::unique_ptr<Effect> createEffect (const std::string& name);   // built-in, else Wuv's own
using fx::cloneEffect;   // (a fresh copy with the same settings)
using fx::renderEffect;   // a fresh copy of the effect over `input` (with its tail if asked); 0.40.0: the library's own
} // namespace wuv
