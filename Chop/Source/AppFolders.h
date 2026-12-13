// Chop's own folders and settings file (0.35.0), as the other NY plug-ins keep theirs (Jung, Mug Synth):
//
//   ~/Library/Application Support/NY/Chop/              the data folder (CHOP_DATA_DIR overrides it: the tests)
//       Chop Settings.json                               1.2.0: the app's choices (recording device / channels /
//                                                        folder, the instrument). Its first use takes the values of
//                                                        "Chop.settings" (0.35.0-1.1.0, left where it is), or of the
//                                                        even older "Sample Cutter/Sample Cutter.settings"
//       Presets/<name>/                                  the presets Write makes (see Source/Presets)
//       Factory Presets/<name>/                          0.36.0: the factory presets Tools/install_local.sh puts here
//   /Library/Application Support/NY/Chop/Factory Presets  0.36.0: the factory presets the installer puts here
//
// Plain C++ (1.2.0): the tests and the tool use it too.

#pragma once

#include <SampleCore/Json.h>
#include <filesystem>
#include <string>
#include <vector>

namespace sc::folders
{
// Windows (2.20.0): %APPDATA%\NY\Chop for the data folder, %PROGRAMDATA%\NY\Chop\Factory Presets for the
// installer's factory presets, %USERPROFILE% for home.
std::string environment (const char* name);               // an environment variable as UTF-8 ("" if unset)
std::filesystem::path pathFromText (const std::string& utf8);   // UTF-8 text -> a path (Windows: not the code page)
std::filesystem::path homeFolder();                       // HOME, Windows: USERPROFILE
std::filesystem::path downloadsFolder();                  // <home>/Downloads
std::filesystem::path dataFolder();
std::filesystem::path presetsFolder();                    // <data>/Presets
// 0.36.0: the factory presets (read only): the installer's (all users), then install_local.sh's (this user). With
// CHOP_DATA_DIR set (the tests) only the one inside it.
std::vector<std::filesystem::path> factoryFolders();
std::filesystem::path settingsFile();                     // <data>/Chop Settings.json
} // namespace sc::folders

namespace sc
{
// The app's choices: text values by key, read when made, written at once on every change (the Record panel and the app
// both write the file: each opens its own, so neither keeps an old copy of the other's keys).
class Settings
{
public:
    explicit Settings (std::filesystem::path file = {});   // {} = folders::settingsFile()
    std::string get (const std::string& key, const std::string& otherwise = {}) const;
    bool has (const std::string& key) const;
    void set (const std::string& key, const std::string& value);

private:
    std::filesystem::path file;
    samplecore::json::Value values = samplecore::json::Value::object();
};
} // namespace sc
