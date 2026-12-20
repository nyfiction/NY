// DeepFuzz's sound: EffectsCore's Bass Fuzz (EffectsCore/BassFuzz.h, since 0.8.0). Change it there, never here.
#pragma once

#include <EffectsCore/BassFuzz.h>
#include <EffectsCore/EffectsCore.h>

namespace fuz
{
using fx::bassfuzz::Settings;
using fx::bassfuzz::settingNames;
using fx::bassfuzz::ToneShape;
using fx::bassfuzz::toneShape;
using fx::bassfuzz::Layer;
using enum fx::bassfuzz::Layer;
using fx::bassfuzz::LayerTap;
using fx::bassfuzz::NoteFollower;
using fx::bassfuzz::PluckFinder;
using fx::bassfuzz::Engine;
}
