#include "UserPresets.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace ox
{
namespace fs = std::filesystem;
namespace
{
constexpr const char* header = "Ox preset 1";
constexpr const char* extension = ".oxpreset";

std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}
} // namespace

UserPresets::UserPresets (fs::path folder) : dir (std::move (folder))
{
    if (const char* home = std::getenv ("HOME")) trash = fs::path (home) / ".Trash";
}

fs::path UserPresets::defaultFolder()
{
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "/tmp") / "Library/Audio/Presets/NY/Ox";
}

std::string UserPresets::cleanName (const std::string& name)
{
    std::string s;
    for (char c : name)
    {
        if (c == '/' || c == ':' || c == '\\') c = '-';
        if ((unsigned char) c < 32) continue;
        s += c;
    }
    const auto first = s.find_first_not_of (" .");   // (no hidden files: a name can't start with a dot)
    if (first == std::string::npos) return {};
    s = s.substr (first, s.find_last_not_of (' ') - first + 1);
    if (s.size() > 60) s.resize (60);
    return s;
}

fs::path UserPresets::fileFor (const std::string& name) const { return dir / (cleanName (name) + extension); }

bool UserPresets::exists (const std::string& name) const
{
    std::error_code ec;
    return ! cleanName (name).empty() && fs::exists (fileFor (name), ec);
}

std::vector<UserPreset> UserPresets::list() const
{
    std::vector<UserPreset> out;
    std::error_code ec;
    if (! fs::is_directory (dir, ec)) return out;
    for (const auto& entry : fs::directory_iterator (dir, ec))
        if (entry.is_regular_file (ec) && entry.path().extension() == extension)
            out.push_back ({ entry.path().stem().string(), entry.path() });
    std::sort (out.begin(), out.end(), [] (const UserPreset& a, const UserPreset& b) { return lower (a.name) < lower (b.name); });
    return out;
}

bool UserPresets::save (const std::string& name, const std::vector<std::pair<std::string, float>>& values) const
{
    if (cleanName (name).empty()) return false;
    std::error_code ec;
    fs::create_directories (dir, ec);
    // written next to it, then moved over it: a crash never leaves half a preset
    const auto target = fileFor (name), temp = fs::path (target).concat (".tmp");
    {
        std::ofstream f (temp);
        if (! f) return false;
        f << header << "\n";
        for (const auto& [path, value] : values) f << path << "=" << value << "\n";
        if (! f) return false;
    }
    fs::rename (temp, target, ec);
    return ! ec;
}

std::vector<std::pair<std::string, float>> UserPresets::load (const fs::path& file)
{
    std::vector<std::pair<std::string, float>> out;
    std::ifstream f (file);
    std::string line;
    if (! std::getline (f, line) || line.rfind ("Ox preset", 0) != 0) return out;
    while (std::getline (f, line))
    {
        const auto eq = line.find ('=');
        if (eq == std::string::npos) continue;
        char* end = nullptr;
        const std::string number = line.substr (eq + 1);
        const float v = std::strtof (number.c_str(), &end);
        if (end != number.c_str()) out.push_back ({ line.substr (0, eq), v });
    }
    return out;
}

bool UserPresets::remove (const std::string& name) const
{
    std::error_code ec;
    const auto file = fileFor (name);
    if (! fs::exists (file, ec)) return false;
    // to the Trash (the user can take it back), a number added if the Trash has one of that name
    {
        if (! trash.empty() && fs::is_directory (trash, ec))
        {
            fs::path to = trash / file.filename();
            for (int i = 2; fs::exists (to, ec) && i < 100; ++i)
                to = trash / (file.stem().string() + " " + std::to_string (i) + extension);
            fs::rename (file, to, ec);
            if (! ec) return true;
        }
    }
    return fs::remove (file, ec);
}
} // namespace ox
