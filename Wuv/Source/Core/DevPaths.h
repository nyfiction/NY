#pragma once
// Where the developer tools (WuvTests, WuvLab, the app's --snapshot mode) write, and the guard that keeps their
// temporary output out of Google Drive (the owner's rule, 2026-12-07). The folder itself is set in ONE place,
// Tools/paths.sh (~/Library/Caches/NY Builds/Wuv): its scripts export WUV_BUILD_DIR, and a tool run by hand finds the
// build folder it was built in (its executable sits in <build>/<Target>_artefacts/...). No path is written here.
#include <filesystem>
#include <string>

namespace wuv
{
std::filesystem::path devOutputFolder();                    // WUV_BUILD_DIR, else the build folder this tool runs from, else temp/Wuv
bool isInGoogleDrive (const std::filesystem::path&);         // a path containing /Library/CloudStorage/ or /Google Drive/
// The guard: false (and a clear message on stderr) when `f` is in Google Drive
bool temporaryOutputAllowed (const std::filesystem::path& f, const std::string& what);
// A tool's output path: an absolute path as given; ~/... from the home folder; a bare or relative name goes to
// devOutputFolder()/<subfolder>
std::filesystem::path devOutputFile (const std::string& path, const std::string& subfolder);
} // namespace wuv
