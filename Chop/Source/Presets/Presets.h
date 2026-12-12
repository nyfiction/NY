// Presets (0.35.0, the owner: "when a user saves the results ("Write" button), a preset will be created. In logic
// projects, the currently used preset will be saved with each song, like in any other plugin. Preset data, including
// the multi-zone audio and json files, will be (also) saved to the plugin's data folder").
// 0.36.0 (the owner: "Create preset-categories, like in Jung and Mug synth. For now there are four categories: General,
// Bass, Drums, Chords, which are equivalent to instrument-types"; factory presets in the installer):
//
// One folder per preset, shared by every Chop (the app and each AU instance in every song):
//
//   <presets folder>/<name>/
//       <name> Multi.wav / .json       the multi-zone file and its library entry ("file" names the WAV here): what
//                                      Chop made from the recording, and all the preset holds of it (0.36.0, the
//                                      owner: never the original recording; opened by ZoneDocument)
//       preset.json                    format "chop-preset", the name, the category, when, by which version, where it
//                                      was written, and every plug-in parameter
//
// Your presets: ~/Library/Application Support/NY/Chop/Presets (Write makes them). Factory presets (read only, built
// from Content/Factory Presets by `ChopTool factory-presets`): /Library/Application Support/NY/Chop/Factory Presets
// (the installer) and ~/Library/Application Support/NY/Chop/Factory Presets (Tools/install_local.sh). A name is used
// once across all of them (uniqueName), so a song can name its preset.
//
// Writing goes into a hidden temp folder first, then takes the name (a preset of the same name goes to the Trash):
// never half a preset. Plain C++ (1.2.0): the tests use it with a scratch data folder (CHOP_DATA_DIR).

#pragma once

#include <filesystem>
#include <string>
#include <map>
#include <vector>

namespace sc::presets
{
// The categories, in menu order: the instruments (0 General, 1 Bass, 2 Drums, 3 Chords (0.37.0))
const std::vector<std::string>& categories();
std::string categoryFor (int instrument);              // the instrument's category

std::filesystem::path folder();                                    // your presets (folders::presetsFolder)
std::filesystem::path folderFor (const std::string& name);        // where your preset of that name is / would be

struct Entry
{
    std::string name, category;
    std::filesystem::path folder;
    bool factory = false;
};
// Every preset: by category (categories() order, unknown ones last), the factory ones first, then by name (naturally)
std::vector<Entry> list (const std::vector<std::filesystem::path>& factory = {});   // {} = folders::factoryFolders()
std::vector<std::string> names();                              // list()'s names, in that order
bool exists (const std::string& name);                 // yours or a factory one
std::string uniqueName (const std::string& base);     // base, else "base 2", "base 3"... (free in both)

struct Contents
{
    std::string name, category = "General";
    std::filesystem::path zoneWav, zoneJson;                       // the zone file Write made (required)
    std::filesystem::path writtenTo;                               // the Chop N folder the Write went to (noted only)
    std::map<std::string, float> parameters;            // id -> plain value
    std::string version;
};
// Creates or replaces the preset in `root` (your presets by default); false + error on failure (nothing half-written).
bool save (const Contents&, std::string& error, bool toTrash = true, const std::filesystem::path& root = {});

struct Loaded
{
    std::string name, category;
    std::filesystem::path zoneWav, zoneJson;            // what the preset opens (ZoneDocument)
    std::map<std::string, float> parameters;
    bool factory = false, ok = false;
};
Loaded load (const std::string& name);                 // yours first, then a factory one
Loaded loadFolder (const std::filesystem::path& presetFolder);
std::string nameOf (const std::filesystem::path& fileInPreset);   // which preset a file belongs to ("" if none)
} // namespace sc::presets
