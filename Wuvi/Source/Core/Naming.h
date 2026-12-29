#pragma once
// Where a recording goes, in the recordings folder: several shots, one folder per take ("Wuvi 2026-12-13 16.05.12")
// with one file per shot in it, named after the shot ("Screen + cam.mov"); one shot alone (the owner, 2026-12-17): no
// folder, the file itself has the date and time ("Screen + cam 2026-12-13 16.05.12.mov").
#include "Model.h"
#include <chrono>
#include <filesystem>

namespace wuvi::naming
{
std::filesystem::path defaultFolder();   // ~/Movies/Wuvi
std::string safeName (const std::string&);   // no / : or control characters, not empty, no leading dot
// Is this microphone the camera's own? The same name, or names that differ only in their last word ("Desk Screen
// Camera" and "Desk Screen Microphone")
bool cameraAndItsMic (const std::string& camera, const std::string& microphone);
std::string takeFolderName (std::chrono::system_clock::time_point);
// The take's folder (not yet created): a new name if one already exists
std::filesystem::path takeFolder (const std::filesystem::path& base, std::chrono::system_clock::time_point);
// One file per shot, names unique in the take (two shots called the same get "Name 2")
std::vector<std::filesystem::path> shotFiles (const std::filesystem::path& take, const std::vector<const Shot*>&, Container);
// A take's files, as above (a new name if one is taken); `place`: the take's folder, or the lone file
struct Take
{
    std::filesystem::path place;
    std::vector<std::filesystem::path> files;
};
// A screenshot of a shot: "<shot> YYYY-MM-DD HH.MM.SS.png" in `base` ("(2)" if taken)
std::filesystem::path stillFile (const std::filesystem::path& base, std::chrono::system_clock::time_point, const Shot&);
Take takeFiles (const std::filesystem::path& base, std::chrono::system_clock::time_point, const std::vector<const Shot*>&, Container);
} // namespace wuvi::naming
