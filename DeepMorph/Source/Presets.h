// Factory presets: starting points, in the panel's browser and the host's preset menu. A preset is a whole Settings; what one
// doesn't name is as in Settings {} (Init). Output is set so a part comes out about as loud as it went in (measured on sung,
// spoken and bass recordings: DeepMorphLab loudness).
//
// A preset's name is what users see and remember: after the first release never rename one; add new ones at the end of their category.
#pragma once

#include <EffectsCore/CycleShaper.h>
#include <string>
#include <vector>

namespace deepmorph
{
using Settings = fx::cycleshaper::Settings;
enum class PresetCategory { none = -1, bass, vocalBass, lead, octave, filter, blend };   // (the browser's order)
const std::vector<std::string>& presetCategoryNames();   // "BASS" ...

struct Preset
{
    std::string name;          // "Lead - Thin Pulse": the category, then the character
    PresetCategory category;
    std::string description;   // one line for the browser
    Settings settings;
};
const std::vector<Preset>& factoryPresets();   // Init first
} // namespace deepmorph
