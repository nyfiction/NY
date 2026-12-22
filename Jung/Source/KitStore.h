// User kits: the 8 voice setups saved from the window, reusable in any song with any Groove.
//
//   ~/Library/Application Support/NY/Jung/User Kits/<id>.json   ($JUNG_USER_KIT_DIR in tests)
//   { "format": "jung-kit", "version": 1, "id": "user-kit-<name>", "name": "...",
//     "voices": [ { "sample": "factory:Pushy/Drum Kick Funky", "params": { "mode": 1, "level": -6.5, ... } }, ... ] }
//
// "params" holds every voice parameter by suffix (see Parameters.h), in real units. Samples are
// library IDs, never paths. Loading is forgiving: unknown suffixes are ignored, missing ones get
// their defaults, and an invalid sample ID is dropped.
//
// 1.0.1: plain C++ (std::string, std::filesystem, SampleCore's JSON values); the files are written exactly as before.

#pragma once

#include <SampleCore/Json.h>
#include <filesystem>
#include <string>
#include <vector>

namespace jung
{
std::filesystem::path userKitFolder();

struct UserKit
{
    std::string id, name;
    samplecore::json::Value voices;   // list of 8 { sample, params }, + the bass as a 9th (0.29.0; params without "bass_")
    std::filesystem::path file;
    std::string bassKit;   // 0.93.0: the bass kit it points to ("" = its own 9th entry, as saved)
};

// Valid user kits, sorted by name.
std::vector<UserKit> listUserKits();

// Saves `voices` under a new id derived from `name` ("user-kit-<name>", made unique). Returns
// the id, or an empty string and an error.
std::string saveUserKit (const std::string& name, const samplecore::json::Value& voices, std::string& error, const std::string& bassKit = {});

// Moves the kit's file to the Trash (deleted outright in tests).
bool deleteUserKit (const std::string& id);

inline bool isUserKitId (const std::string& id) { return id.rfind ("user-kit-", 0) == 0; }

// 0.93.0: user bass kits (BassKits.h), one bass setup each, reusable with any drum kit.
//   ~/Library/Application Support/NY/Jung/User Bass Kits/<id>.json   ($JUNG_USER_BASS_KIT_DIR in tests)
//   { "format": "jung-bass-kit", "version": 1, "id": "user-bass-<name>", "name": "...", "bass": { "sample": ..., "params": { "level": -15, ... } } }
// "bass" is the same as a user kit's 9th entry (params by suffix without "bass_", the playing choices left out).
std::filesystem::path userBassKitFolder();
struct UserBassKit
{
    std::string id, name;
    samplecore::json::Value bass;   // { sample, params }
    std::filesystem::path file;
};
std::vector<UserBassKit> listUserBassKits();
std::string saveUserBassKit (const std::string& name, const samplecore::json::Value& bass, std::string& error);
bool deleteUserBassKit (const std::string& id);
inline bool isUserBassKitId (const std::string& id) { return id.rfind ("user-bass-", 0) == 0; }

// The id a name becomes: "<prefix><name in lower case, letters digits and '-'>", "<prefix><fallback>" if nothing is left
std::string idFromName (const std::string& prefix, const std::string& cleanName, const std::string& fallback);
} // namespace jung
