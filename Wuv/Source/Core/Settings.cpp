#include "Settings.h"
#include "Xml.h"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>

namespace wuv
{
namespace fs = std::filesystem;

Settings::Settings (fs::path f) : file (std::move (f))
{
    std::ifstream in (file, std::ios::binary);
    if (! in) return;
    const std::string text ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
    if (const auto root = xml::parse (text))
        for (const auto* v : root->all ("VALUE"))
            values[v->get ("name")] = v->get ("val");
}

fs::path Settings::defaultFile()
{
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "") / "Library/Application Support/NY/Wuv/Wuv.settings";
}

std::string Settings::getValue (const std::string& key, const std::string& fallback) const
{
    const auto it = values.find (key);
    return it != values.end() ? it->second : fallback;
}

double Settings::getDoubleValue (const std::string& key, double fallback) const
{
    const auto it = values.find (key);
    if (it == values.end()) return fallback;
    std::istringstream in (it->second);
    in.imbue (std::locale::classic());
    double v = fallback;
    return (in >> v) ? v : fallback;
}

int Settings::getIntValue (const std::string& key, int fallback) const
{
    const auto it = values.find (key);
    if (it == values.end()) return fallback;
    return (int) getDoubleValue (key, fallback);
}

bool Settings::getBoolValue (const std::string& key, bool fallback) const
{
    const auto it = values.find (key);
    if (it == values.end()) return fallback;
    const auto& v = it->second;
    return v == "1" || v == "true" || v == "yes" || getIntValue (key) != 0;
}

void Settings::setValue (const std::string& key, const std::string& value)
{
    auto it = values.find (key);
    if (it != values.end() && it->second == value) return;
    values[key] = value;
    save();
}

void Settings::setValue (const std::string& key, int value) { setValue (key, std::to_string (value)); }

void Settings::setValue (const std::string& key, double value)
{
    std::ostringstream out;
    out.imbue (std::locale::classic());
    out << std::setprecision (15) << value;
    auto t = out.str();
    if (t.find_first_of (".eEn") == std::string::npos) t += ".0";   // (a number written as a decimal, as before)
    setValue (key, t);
}

void Settings::removeValue (const std::string& key)
{
    if (values.erase (key) > 0) save();
}

bool Settings::save() const
{
    xml::Element root;
    root.tag = "PROPERTIES";
    for (const auto& [k, v] : values)
    {
        auto& e = root.add ("VALUE");
        e.set ("name", k);
        e.set ("val", v);
    }
    std::error_code ec;
    fs::create_directories (file.parent_path(), ec);
    auto temp = file;
    temp += ".saving";
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        out << xml::write (root);
        if (! out) { fs::remove (temp, ec); return false; }
    }
    fs::rename (temp, file, ec);
    return ! ec;
}
} // namespace wuv
