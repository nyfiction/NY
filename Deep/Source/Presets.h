// Deep's factory presets: starting points, in the panel's browser and the host's preset menu. A preset is a whole
// Settings; what it doesn't name is as in Init (the sound the owner approved). Tuned on the owner's six sung basses,
// the Guitar ones on five bass guitar recordings at -20 LUFS (DeepLab --preset): Output is set so a part comes out about as loud as it went in, on their average.
//
// A preset's name is what users see and remember: never rename one; add new ones at the end of their category.
#pragma once

#include "Chain.h"
#include <string>
#include <vector>

namespace deep
{
enum class PresetCategory { none = -1, natural, deep, clear, octave, fix, guitar };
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
