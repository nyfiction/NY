#pragma once
// Where files go (0.18.0, the owner):
//  - the save folder: chosen once, on the first Save (settings "saveFolder"); Save puts new files and recordings there
//    and file choosers start there;
//  - takes from the Record window are temporary until saved: they live in Wuv's own folder (next to the settings:
//    ~/Library/Application Support/NY/Wuv/Recordings). Saving moves a take to the save folder; closing it (or
//    quitting) without saving deletes it; anything left there from a crash goes to the Trash at the next start.
#include "Core/Settings.h"
#include <filesystem>
#include <string>

namespace wuv
{
std::filesystem::path temporaryRecordingsFolder (const Settings&);
bool isTemporaryRecording (const std::filesystem::path&, const Settings&);
std::filesystem::path chosenSaveFolder (const Settings&);   // empty until chosen (or gone)
// "<name><ext>" in folder, or "<name> 2<ext>"... - never an existing file
std::filesystem::path uniqueFileIn (const std::filesystem::path& folder, const std::string& name, const std::string& ext);
// Takes left from last time (a crash): to the Trash; returns how many
int trashLeftoverRecordings (const Settings&);
} // namespace wuv
