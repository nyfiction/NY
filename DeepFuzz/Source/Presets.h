// DeepFuzz's factory presets: in the panel's browser and the host's preset menu. A preset is a whole Settings. The first two are
// the sounds DeepFuzz was made for, fitted to measurements; the others start from them. Output is set so a part comes out about
// as loud as it went in (FuzLab level, on the rebuilt line and three recordings).
//
// Until the first release names may change; from then on a preset's name is what users see and remember.
#pragma once

#include "FuzEngine.h"

namespace fuz
{
enum class PresetCategory { none = -1, classic, synth, heavy, light, filter };
const std::vector<std::string>& presetCategoryNames();   // "CLASSIC" ...

struct Preset
{
    std::string name;          // "Classic - Grit": the category, then the character
    PresetCategory category;
    std::string description;   // one line for the browser
    Settings settings;
};
const std::vector<Preset>& factoryPresets();   // the first is what a new DeepFuzz starts with
} // namespace fuz
