// Ox's factory presets: starting points per source, in the host's preset menu (Logic: the plug-in window's preset
// menu, "Factory"). Each sets the parameters it names; every other parameter goes back to its default first (the
// panel's own settings, Panel/*, stay as they are).
//
// Levels: thresholds assume a track recorded around -18 LUFS (peaks near -10 dBFS), mix-bus and mastering presets a
// mix around -14 to -18 LUFS. Each preset was checked on a matching recording with OxLab (Tools/OxLab.cpp: gain
// reduction, loudness, true peak, the EQ's effect per octave); docs/Quick tuning and presets.md has the numbers.
//
// A preset's name is what users see and remember: never rename one; add new ones at the end of their category.
#pragma once

#include <string_view>
#include <vector>

namespace ox
{
struct PresetValue
{
    std::string_view path;   // a parameter's id ("Compressor/Threshold")
    float value;             // plain value (On / Off 1 / 0; a choice: its index)
};

// The browser's tabs (a preset is in one; Quick presets also show under "Quick")
enum class PresetCategory { vocal, guitar, bass, drums, keys, mix };

struct Preset
{
    std::string_view name;          // "Vocal - Clean Lead": the category, then the character
    PresetCategory category;
    std::string_view description;   // one line for the browser ("presence, air, 4 dB of levelling")
    std::vector<PresetValue> values;
    bool usesQuick() const;         // a Quick preset (Quick/On)
};

const std::vector<Preset>& factoryPresets();

// OxLite's factory presets (0.9.0, the owner's choice: Quick presets per mode). Each sets a hidden "character"
// (filters, EQ, drive: OxLite keeps all of Ox's processing but shows only Quick) and Quick's mode and faders.
// Categories: vocal = VOICE, guitar = GUITARS, bass = BASS, drums = DRUMS (OxLite's browser tabs).
const std::vector<Preset>& litePresets();
} // namespace ox
