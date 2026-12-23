// (As Ox's UserPresets.)
// The user's own presets: one small text file each, in ~/Library/Audio/Presets/NY/DeepMorph (the Mac's place for Audio
// Unit presets; Windows: %APPDATA%\NY\DeepMorph\Presets), named after the preset: "My Lead Vox.deepmorphpreset".
//
//   DeepMorph preset 1
//   Bass/Sub=67
//   Tone/Mud=-2
//   ...
//
// A preset holds every parameter, as plain values. Loading one sets every
// parameter it does not name back to its default (a preset made by a later DeepMorph, with parameters this one lacks, loads
// what it can). Message thread only.
#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace deepmorph
{
struct UserPreset
{
    std::string name;
    std::filesystem::path file;
};

class UserPresets
{
public:
    explicit UserPresets (std::filesystem::path folder = defaultFolder());
    static std::filesystem::path defaultFolder();   // ~/Library/Audio/Presets/NY/DeepMorph (Windows: %APPDATA%\NY\DeepMorph\Presets)
    static std::string folderText();                // that folder as the panel names it

    std::vector<UserPreset> list() const;           // by name, case ignored
    // A name a file can carry ("/" and ":" become "-", trimmed, at most 60 characters); empty if nothing is left
    static std::string cleanName (const std::string& name);
    bool exists (const std::string& name) const;

    // Saves (or replaces) the preset; false if the folder or file can't be written
    bool save (const std::string& name, const std::vector<std::pair<std::string, float>>& values) const;
    // The values in a preset file; empty if it can't be read or isn't a DeepMorph preset
    static std::vector<std::pair<std::string, float>> load (const std::filesystem::path& file);
    bool remove (const std::string& name) const;     // to the Trash (Windows: the Recycle Bin) where it can, else deleted

    const std::filesystem::path& folder() const { return dir; }
    std::filesystem::path fileFor (const std::string& name) const;   // where the preset of this name is (or would be)
    std::filesystem::path trash;   // where remove() moves a preset: ~/.Trash (tests: a folder of their own)

private:
    std::filesystem::path dir;
};
} // namespace deepmorph
