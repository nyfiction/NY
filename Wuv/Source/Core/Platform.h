#pragma once
// The few things that differ between macOS and Windows outside the sound and file-format code: where the user's
// folders and Wuv's own files are, the program's own path, the alert sound, the scroll direction (1.0.28).
#include <cstdio>
#include <filesystem>

namespace wuv::platform
{
std::filesystem::path homeFolder();         // ~ (macOS) / %USERPROFILE% (Windows)
std::filesystem::path musicFolder();        // ~/Music / the user's Music folder
std::filesystem::path userDataFolder();     // ~/Library/Application Support/NY/Wuv / %APPDATA%\NY\Wuv
std::filesystem::path executablePath();
std::filesystem::path resourceFolder();     // Wuv.app/Contents/Resources / the folder of Wuv.exe
void playAlertSound();
std::FILE* openFile (const std::filesystem::path&, const char* mode);   // fopen with any file name (Windows: wide)
bool naturalScrolling();                    // macOS's "natural" scrolling (wheel figures arrive inverted); Windows: no
} // namespace wuv::platform
