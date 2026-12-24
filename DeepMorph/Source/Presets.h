// Factory presets: starting points, in the panel's browser and the host's preset menu. A preset is a whole Settings; what one
// doesn't name is as in Settings {} (Init). Output is set so a part comes out about as loud as it went in (measured on sung,
// spoken and bass recordings: DeepMorphLab loudness).
//
// A preset's name is what users see and remember, and what songs keep: rename one only with a line in nameNow; add new ones at the end
// of the list (a place in it is the host's program number).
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
const std::string& nameNow (const std::string& name);   // a factory preset's name in an older song, as it is called today
} // namespace deepmorph
