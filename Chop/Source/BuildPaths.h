#pragma once
// Where Chop's test and check tools (ChopTool, ChopTests, the app's snapshot modes) put their output: never in
// Google Drive (the owner's rule: "Nothing temporary goes into Google Drive: build, test, log and staging output live
// in ~/Library/Caches/NY Builds/<Project Name>"). The scripts use the same folder (Tools/paths.sh).
//
//   buildDir()       $CHOP_BUILD_DIR, else ~/Library/Caches/NY Builds/Chop
//   outputFile (a)   an output named on the command line: an absolute path as it is, a relative one inside buildDir()
//                    (never the current folder, which is often the project in Drive)
//   isInCloudDrive   a path inside Google Drive (/Library/CloudStorage/ or /Google Drive/)
//   refuseDrive      prints a clear error and returns true for such a path: the caller then writes nothing
// (1.3.0: plain C++, std::filesystem)
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace sc::buildpaths
{
inline std::filesystem::path buildDir()
{
    if (const char* env = std::getenv ("CHOP_BUILD_DIR"); env != nullptr && *env != 0)
        return std::filesystem::absolute (env);
#if defined (_WIN32)
    return std::filesystem::temp_directory_path() / "NY Builds" / "Chop";
#else
    const char* home = std::getenv ("HOME");
    return std::filesystem::path (home != nullptr ? home : "/") / "Library/Caches/NY Builds/Chop";
#endif
}

inline bool isInCloudDrive (const std::filesystem::path& f)
{
    const auto p = std::filesystem::absolute (f).string() + "/";
    return p.find ("/Library/CloudStorage/") != std::string::npos || p.find ("/Google Drive/") != std::string::npos;
}

inline std::filesystem::path outputFile (std::string a)
{
    if (a.size() >= 2 && a.front() == '"' && a.back() == '"')
        a = a.substr (1, a.size() - 2);
    const std::filesystem::path p (a);
    return p.is_absolute() ? p : buildDir() / p;
}

inline bool refuseDrive (const std::filesystem::path& f, const std::string& what)
{
    if (! isInCloudDrive (f))
        return false;
    std::cerr << "error: " << what << " would be written into Google Drive (" << f.string()
              << "). Temporary output must stay outside it: use ~/Library/Caches/NY Builds/Chop (CHOP_BUILD_DIR), "
                 "or give a relative name to put it there." << std::endl;
    return true;
}
} // namespace sc::buildpaths
