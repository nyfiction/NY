#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>
// Effect presets: factory presets (built in, aimed at voice recording - podcasts, audiobooks - and at mastering songs
// and vocals) and the user's own, saved in an XML file. Values are stored by parameter NAME, so a preset survives
// parameters being added or reordered; parameters a preset doesn't mention go to their defaults.
#include "Effects.h"

namespace wuv
{
struct Preset
{
    std::string name, group;                          // group: "Voice", "Vocals", "Mastering", "Restoration", "Yours"
    std::vector<std::pair<std::string, float>> values;   // parameter name -> value
    std::string state;                                   // an Audio Unit's own settings ("" for built-in effects)
};

// A saved effect chain: its steps in order, each an effect, optionally starting from one of its presets, then these
// values (by parameter name) on top
struct ChainStepSpec
{
    std::string effect, preset;
    std::vector<std::pair<std::string, float>> values;
    bool on = true;
    std::string state;   // an Audio Unit's own settings
};
struct ChainPreset
{
    std::string name, group;   // group: "Voice", "Vocals", "Mastering", "Restoration", "Yours"
    std::vector<ChainStepSpec> steps;
};

// The factory presets for an effect (may be none)
const std::vector<Preset>& factoryPresets (const std::string& effectName);
// a factory preset's or ready chain's old name -> its name today (0.24.0); other names unchanged
std::string currentPresetName (const std::string& name);
// Every effect name that has factory presets (for the tests)
std::vector<std::string> effectsWithFactoryPresets();

// Puts a preset's values into the effect (others to default); returns the names it didn't recognise
std::vector<std::string> applyPreset (Effect&, const Preset&);
// The effect's current settings as a preset
Preset presetFromEffect (const Effect&, const std::string& name);

// The user's presets, kept in one XML file (all effects)
class UserPresets
{
public:
    explicit UserPresets (std::filesystem::path file);
    std::vector<Preset> forEffect (const std::string& effectName) const;
    void save (const std::string& effectName, const Preset&);     // replaces one of the same name
    void remove (const std::string& effectName, const std::string& presetName);
    std::vector<ChainPreset> chains() const { return chainList; }
    void saveChain (const ChainPreset&);   // replaces one of the same name
    void removeChain (const std::string& name);
    const std::filesystem::path& file() const { return location; }

private:
    std::filesystem::path location;
    std::map<std::string, std::vector<Preset>> presets;
    std::vector<ChainPreset> chainList;
    void write() const;
    void removeChainNoWrite (const std::string& name);
};
} // namespace wuv
