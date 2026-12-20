// Deep's factory presets: starting points, in the panel's browser and the host's preset menu. A preset is a whole
// Settings; what a sung one doesn't name is as in Settings {} (the sung-bass start the owner approved; Init was it until
// 0.9.2, now Natural - Sung Start). Bass guitar first (the owner, 2026-12-20). Tuned on the owner's six sung basses,
// the Guitar ones on five bass guitar recordings at -20 LUFS (DeepLab --preset): Output is set so a part comes out about as loud as it went in, on their average.
//
// A preset's name is what users see and remember: never rename one; add new ones at the end of their category.
#pragma once

#include "Chain.h"
#include <string>
#include <vector>

namespace deep
{
enum class PresetCategory { none = -1, guitar, natural, deep, clear, octave, fix };   // (the browser's order)
const std::vector<std::string>& presetCategoryNames();   // "NATURAL" ...

struct Preset
{
    std::string name;          // "Deep - Round": the category, then the character
    PresetCategory category;
    std::string description;   // one line for the browser
    Settings settings;
};
const std::vector<Preset>& factoryPresets();   // Init first
} // namespace deep
