// Bundles (0.77.0): a kit or a whole preset as ONE file, to take to another Mac.
//
// A bundle "<name>.jung" is a zip:
//   manifest.json   { "format": "jung-bundle", "version": 1, "kind": "kit" | "preset" | "bass", "name": "...", "savedBy": "0.77.0",
//                     "kit": <the jung-kit voices array, KitStore.h>,
//                     "state": <preset only: the whole saved state, base64 of the song's binary state>,
//                     "samples": [ { "id": "user:Bass/My Bass", "file": "samples/Bass/My Bass.wav",
//                                    "slices": [...], "roots": [...], "articulations": [...], "articulationReach": 0, "bpm": 0 } ],
//                     "factorySamples": [ "factory:..." ] }
//   samples/...     the audio of every USER sample the kit or preset uses
// Factory samples travel by ID only: every Jung installs them (a missing one is named in the import report).
//
// Import writes the bundled samples into Jung's user folder (the only place Jung plays user samples from): a sample
// already there with the same bytes is reused; a different one with the same name gets a new name, and the kit / state
// are changed to it. Then a kit is saved as a user kit and applied; a preset is loaded like a song (this instance's
// OUTPUTS, preset switching and key table are kept), its kit saved as a user kit and an edited Groove as a user Groove.

#pragma once

#include <SampleCore/Json.h>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace jung::bundle
{
inline constexpr const char* extension = ".jung";

struct SampleToShip
{
    std::string id;                          // "user:Bass/My Bass"
    std::filesystem::path file;              // its WAV in the user folder
    samplecore::json::Value libraryEntry;    // its library.json fields (slices, roots, ...), without "file"
};

// `manifest` gets its "samples" list here (one entry per shipped sample).
bool write (const std::filesystem::path& dest, samplecore::json::Value manifest, const std::vector<SampleToShip>& samples, std::string& error);

struct Contents
{
    samplecore::json::Value manifest;
    std::string kind, name;
    std::map<std::string, std::string> remap;   // bundled sample ID -> the ID it has on this Mac (when renamed)
    std::vector<std::string> installed, reused, missingFactory;
};

bool readAndInstall (const std::filesystem::path& src, const std::filesystem::path& userRoot, const std::function<bool (const std::string&)>& factoryExists,
                     Contents& out, std::string& error);

std::vector<std::string> sampleIdsOf (const samplecore::json::Value& voices);
samplecore::json::Value remapVoices (const samplecore::json::Value& voices, const std::map<std::string, std::string>& remap);

// <root>/library.json gets an entry for `rel` with every field of `fields` (but "file" and "id")
bool setLibraryEntry (const std::filesystem::path& root, const std::string& rel, const samplecore::json::Value& fields, std::string& error);
} // namespace jung::bundle
