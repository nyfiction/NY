#pragma once
// Where a recording goes: one folder per take ("Wuvi 2026-12-13 16.05.12") in the recordings folder, one file per
// shot in it, named after the shot ("Screen + cam.mov").
#include "Model.h"
#include <chrono>
#include <filesystem>

namespace wuvi::naming
{
std::filesystem::path defaultFolder();   // ~/Movies/Wuvi
std::string safeName (const std::string&);   // no / : or control characters, not empty, no leading dot
std::string takeFolderName (std::chrono::system_clock::time_point);
// The take's folder (not yet created): a new name if one already exists
std::filesystem::path takeFolder (const std::filesystem::path& base, std::chrono::system_clock::time_point);
// One file per shot, names unique in the take (two shots called the same get "Name 2")
std::vector<std::filesystem::path> shotFiles (const std::filesystem::path& take, const std::vector<const Shot*>&, Container);
} // namespace wuvi::naming
