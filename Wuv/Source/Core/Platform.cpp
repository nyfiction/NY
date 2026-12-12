#include "Platform.h"
#include <cstdlib>
#if defined (__APPLE__)
 #include <AudioToolbox/AudioServices.h>
 #include <CoreFoundation/CoreFoundation.h>
 #include <mach-o/dyld.h>
#elif defined (_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
 #include <shlobj.h>
 #include <knownfolders.h>
#endif

namespace wuv::platform
{
namespace fs = std::filesystem;

#if defined (_WIN32)
namespace
{
fs::path knownFolder (const KNOWNFOLDERID& id)
{
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED (SHGetKnownFolderPath (id, 0, nullptr, &p)) && p != nullptr) out = fs::path (p);
    CoTaskMemFree (p);
    return out;
}
} // namespace
#endif

fs::path homeFolder()
{
#if defined (_WIN32)
    if (auto f = knownFolder (FOLDERID_Profile); ! f.empty()) return f;
    const char* h = std::getenv ("USERPROFILE");
#else
    const char* h = std::getenv ("HOME");
#endif
    return h != nullptr ? fs::path (h) : fs::path();
}

fs::path musicFolder()
{
#if defined (_WIN32)
    if (auto f = knownFolder (FOLDERID_Music); ! f.empty()) return f;
#endif
    const auto h = homeFolder();
    return h.empty() ? fs::path() : h / "Music";
}

fs::path userDataFolder()
{
#if defined (_WIN32)
    if (auto f = knownFolder (FOLDERID_RoamingAppData); ! f.empty()) return f / "NY" / "Wuv";
    return homeFolder() / "AppData" / "Roaming" / "NY" / "Wuv";
#else
    return homeFolder() / "Library/Application Support/NY/Wuv";
#endif
}

fs::path executablePath()
{
#if defined (__APPLE__)
    char path[4096];
    uint32_t size = sizeof (path);
    if (_NSGetExecutablePath (path, &size) == 0) return fs::weakly_canonical (path);
    return {};
#elif defined (_WIN32)
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW (nullptr, path, 32768);
    return n > 0 && n < 32768 ? fs::path (std::wstring (path, n)) : fs::path();
#else
    std::error_code ec;
    return fs::read_symlink ("/proc/self/exe", ec);
#endif
}

fs::path resourceFolder()
{
    const auto exe = executablePath();
#if defined (__APPLE__)
    return exe.parent_path().parent_path() / "Resources";   // Wuv.app/Contents/MacOS/Wuv -> Contents/Resources
#else
    return exe.parent_path();
#endif
}

std::FILE* openFile (const fs::path& p, const char* mode)
{
#if defined (_WIN32)
    std::wstring m;
    for (const char* c = mode; *c != 0; ++c) m.push_back ((wchar_t) *c);
    return _wfopen (p.c_str(), m.c_str());
#else
    return std::fopen (p.c_str(), mode);
#endif
}

void playAlertSound()
{
#if defined (__APPLE__)
    AudioServicesPlayAlertSound (kSystemSoundID_UserPreferredAlert);
#elif defined (_WIN32)
    MessageBeep (MB_OK);
#endif
}

bool naturalScrolling()
{
#if defined (__APPLE__)
    Boolean valid = false;
    const Boolean on = CFPreferencesGetAppBooleanValue (CFSTR ("com.apple.swipescrolldirection"), kCFPreferencesAnyApplication, &valid);
    return ! valid || on;   // unset = on
#else
    return false;
#endif
}
} // namespace wuv::platform
