#include "Naming.h"
#include <cstdlib>
#include <ctime>
#include <set>

namespace wuvi::naming
{
namespace fs = std::filesystem;

fs::path defaultFolder()
{
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "/tmp") / "Movies" / "Wuvi";
}

bool cameraAndItsMic (const std::string& camera, const std::string& microphone)
{
    if (camera.empty()) return false;
    if (camera == microphone) return true;
    const auto without = [] (const std::string& name, const std::string& end)
    {
        return name.size() > end.size() && name.compare (name.size() - end.size(), end.size(), end) == 0
             ? name.substr (0, name.size() - end.size()) : std::string();
    };
    const auto one = without (camera, " Camera");
    return ! one.empty() && one == without (microphone, " Microphone");
}

std::string safeName (const std::string& in)
{
    std::string s;
    for (unsigned char c : in)
        s += (c < 0x20 || c == '/' || c == ':' || c == '\\') ? '-' : (char) c;
    while (! s.empty() && (s.front() == '.' || s.front() == ' ')) s.erase (s.begin());
    while (! s.empty() && s.back() == ' ') s.pop_back();
    if (s.empty()) s = "Shot";
    if (s.size() > 120) s.resize (120);
    return s;
}

std::string takeFolderName (std::chrono::system_clock::time_point t)
{
    const std::time_t tt = std::chrono::system_clock::to_time_t (t);
    std::tm tm {};
    localtime_r (&tt, &tm);
    char b[64];
    std::strftime (b, sizeof b, "Wuvi %Y-%m-%d %H.%M.%S", &tm);
    return b;
}

fs::path takeFolder (const fs::path& base, std::chrono::system_clock::time_point t)
{
    const auto name = takeFolderName (t);
    std::error_code ec;
    auto p = base / name;
    for (int n = 2; fs::exists (p, ec); ++n) p = base / (name + " (" + std::to_string (n) + ")");
    return p;
}

std::vector<fs::path> shotFiles (const fs::path& take, const std::vector<const Shot*>& shots, Container c)
{
    std::vector<fs::path> out;
    std::set<std::string> used;
    for (const auto* s : shots)
    {
        const auto stem = safeName (s->name);
        auto name = stem;
        for (int n = 2; used.count (name) > 0; ++n) name = stem + " " + std::to_string (n);
        used.insert (name);
        out.push_back (take / (name + "." + extensionOf (c)));
    }
    return out;
}
Take takeFiles (const fs::path& base, std::chrono::system_clock::time_point t, const std::vector<const Shot*>& shots, Container c)
{
    Take take;
    if (shots.size() != 1)
    {
        take.place = takeFolder (base, t);
        take.files = shotFiles (take.place, shots, c);
        return take;
    }
    const auto stamp = takeFolderName (t).substr (5);   // ("Wuvi " off: the date and time)
    const auto stem = safeName (shots.front()->name) + " " + stamp, ext = "." + extensionOf (c);
    std::error_code ec;
    auto p = base / (stem + ext);
    for (int n = 2; fs::exists (p, ec); ++n) p = base / (stem + " (" + std::to_string (n) + ")" + ext);
    take.place = p;
    take.files = { p };
    return take;
}

fs::path stillFile (const fs::path& base, std::chrono::system_clock::time_point t, const Shot& shot)
{
    const auto stem = safeName (shot.name) + " " + takeFolderName (t).substr (5);
    std::error_code ec;
    auto p = base / (stem + ".png");
    for (int n = 2; fs::exists (p, ec); ++n) p = base / (stem + " (" + std::to_string (n) + ").png");
    return p;
}
} // namespace wuvi::naming
