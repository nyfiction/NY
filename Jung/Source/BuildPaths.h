// Where Jung's own tools (JungTests, JungTool) write their output (2026-12-07, the owner's rule): nothing temporary goes
// into Google Drive. The build folder (CMake's binary dir, ~/Library/Caches/NY Builds/Jung via Tools/paths.sh) holds the
// tests' screenshots and WAVs and the tools' files; a relative output path is taken inside it, never in the current
// folder; and any output path inside Google Drive is refused with an error. Not part of the plug-in. (1.0.1: plain C++.)

#pragma once

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include "Text.h"

namespace jung::buildpaths
{
inline bool inCloudDrive (const std::filesystem::path& f)
{
    const auto p = jung::platform::utf8 (f);
    return p.find ("/Library/CloudStorage/") != std::string::npos || p.find ("/Google Drive/") != std::string::npos;
}

// Stops the program with a clear error if `f` is inside Google Drive.
inline void refuseCloud (const std::filesystem::path& f, const std::string& what)
{
    if (! inCloudDrive (f))
        return;
    std::cerr << "error: " << what << " would be written inside Google Drive:\n       " << jung::platform::utf8 (f)
              << "\n       Temporary output belongs in ~/Library/Caches/NY Builds/Jung (the build folder).\n";
    std::exit (1);
}

// The build folder this program was built in.
inline std::filesystem::path buildFolder() { return jung::platform::u8path (JUNG_BUILD_FOLDER); }

// An output path from the command line: absolute as given, relative inside <build>/tool-output; refused inside Drive.
inline std::filesystem::path outputPath (const std::string& arg, const std::string& what)
{
    const auto f = jung::platform::u8path (arg).is_absolute() ? jung::platform::u8path (arg) : buildFolder() / "tool-output" / jung::platform::u8path (arg);
    refuseCloud (f, what);
    return f;
}
} // namespace jung::buildpaths
