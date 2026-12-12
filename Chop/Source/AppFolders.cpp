#include "AppFolders.h"
#include <SampleCore/Files.h>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace sc::folders
{
namespace
{
    std::string environment (const char* name)
    {
        const char* v = std::getenv (name);
        return v != nullptr ? std::string (v) : std::string();
    }
    std::filesystem::path home()
    {
        const auto h = environment ("HOME");
        return h.empty() ? std::filesystem::path ("/tmp") : std::filesystem::path (h);
    }
}

std::filesystem::path dataFolder()
{
    if (const auto env = environment ("CHOP_DATA_DIR"); ! env.empty())
        return env;
    return home() / "Library/Application Support/NY/Chop";
}

std::filesystem::path presetsFolder() { return dataFolder() / "Presets"; }

std::vector<std::filesystem::path> factoryFolders()
{
    if (! environment ("CHOP_DATA_DIR").empty())
        return { dataFolder() / "Factory Presets" };
    return { "/Library/Application Support/NY/Chop/Factory Presets", dataFolder() / "Factory Presets" };
}

std::filesystem::path settingsFile() { return dataFolder() / "Chop Settings.json"; }
} // namespace sc::folders

namespace sc
{
namespace
{
    std::string readFile (const std::filesystem::path& f)
    {
        std::ifstream in (f, std::ios::binary);
        return std::string (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
    }

    // The older settings files (an XML list of <VALUE name="..." val="..."/>): their values, by name
    samplecore::json::Value olderValues (const std::string& xml)
    {
        auto decode = [] (std::string s)
        {
            const std::pair<const char*, const char*> entities[] { { "&quot;", "\"" }, { "&apos;", "'" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&amp;", "&" } };
            for (const auto& [from, to] : entities)
                for (size_t at = 0; (at = s.find (from, at)) != std::string::npos; at += std::string (to).size())
                    s.replace (at, std::string (from).size(), to);
            return s;
        };
        auto attribute = [] (const std::string& tag, const char* name) -> std::string
        {
            const std::string key = std::string (" ") + name + "=\"";
            const auto at = tag.find (key);
            if (at == std::string::npos) return {};
            const auto start = at + key.size(), end = tag.find ('"', start);
            return end == std::string::npos ? std::string() : tag.substr (start, end - start);
        };
        auto values = samplecore::json::Value::object();
        for (size_t at = 0; (at = xml.find ("<VALUE", at)) != std::string::npos;)
        {
            const auto end = xml.find ('>', at);
            if (end == std::string::npos) break;
            const auto tag = xml.substr (at, end - at);
            const auto name = attribute (tag, "name");
            if (! name.empty())
                values.set (decode (name), decode (attribute (tag, "val")));
            at = end;
        }
        return values;
    }
}

Settings::Settings (std::filesystem::path f) : file (f.empty() ? folders::settingsFile() : f)
{
    const bool appsOwn = f.empty();
    std::error_code ec;
    if (std::filesystem::exists (file, ec))
    {
        if (auto v = samplecore::json::parse (readFile (file)); v && v->isObject())
            values = *v;
        return;
    }
    // the first use: the values of the settings file before 1.2.0 (only for the app's own file)
    if (appsOwn)
    {
        const auto data = folders::dataFolder();
        for (const auto& older : { data / "Chop.settings",
                                   data.parent_path().parent_path() / "Sample Cutter/Sample Cutter.settings" })
            if (std::filesystem::exists (older, ec))
            {
                values = olderValues (readFile (older));
                if (values.size() > 0)
                {
                    std::filesystem::create_directories (file.parent_path(), ec);
                    std::string error;
                    samplecore::writeText (file, samplecore::toJson (values) + "\n", error);
                }
                break;
            }
    }
}

std::string Settings::get (const std::string& key, const std::string& otherwise) const
{
    return values.has (key) ? values.get (key).text() : otherwise;
}

bool Settings::has (const std::string& key) const { return values.has (key); }

void Settings::set (const std::string& key, const std::string& value)
{
    // read again first: another part of the app may have written its keys since this one was opened
    std::error_code ec;
    if (std::filesystem::exists (file, ec))
        if (auto v = samplecore::json::parse (readFile (file)); v && v->isObject())
            values = *v;
    values.set (key, value);
    std::filesystem::create_directories (file.parent_path(), ec);
    std::string error;
    samplecore::writeText (file, samplecore::toJson (values) + "\n", error);
}
} // namespace sc
