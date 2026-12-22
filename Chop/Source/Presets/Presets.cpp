#include "Presets.h"
#include "../AppFolders.h"
#include "../Export/Writer.h"
#include "../Platform/Trash.h"
#include "../Text.h"
#include <fstream>
#include <iterator>
#include <system_error>

namespace sc::presets
{
namespace fs = std::filesystem;

namespace
{
    const std::string presetFile = "preset.json";
    std::string cleanName (const std::string& n)
    {
        if (text::trim (n).empty())
            return {};
        auto s = safeFileName (text::trim (n));
        return s.substr (std::min (s.size(), s.find_first_not_of ('.')));
    }
    bool there (const fs::path& p) { std::error_code ec; return fs::exists (p, ec); }
    bool isFile (const fs::path& p) { std::error_code ec; return fs::is_regular_file (p, ec); }
    bool isPreset (const fs::path& d) { return ! text::startsWith (text::name (d), ".") && isFile (d / presetFile); }
    std::vector<fs::path> roots() { auto r = folders::factoryFolders(); r.insert (r.begin(), folder()); return r; }
    bool samePath (const fs::path& a, const fs::path& b) { return text::lower (a.lexically_normal().string()) == text::lower (b.lexically_normal().string()); }

    json::Value readJson (const fs::path& f)
    {
        std::ifstream in (f, std::ios::binary);
        auto v = json::parse (std::string (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>()));
        return v ? *v : json::Value();
    }
    // "\r\n" lines; a zone JSON keeps its 4 decimals, preset.json's parameters are stored to the last digit
    bool writeJson (const fs::path& f, const json::Value& v, int decimals)
    {
        std::string error;
        return writeText (f, json::toText (v, decimals), error);
    }

    std::string categoryIn (const json::Value& v)
    {
        if (const auto& c = v.get ("category").text(); ! c.empty())
            return c;
        // 0.35.0 presets had no category: their instrument says it
        const auto& params = v.get ("parameters");
        return categoryFor (params.has ("instrument") ? (int) params.get ("instrument").number() : 0);
    }
}

const std::vector<std::string>& categories()
{
    static const std::vector<std::string> c { "General", "Bass", "Drums", "Chords" };
    return c;
}

std::string categoryFor (int instrument) { return categories()[(size_t) std::clamp (instrument, 0, 3)]; }

fs::path folder() { return folders::presetsFolder(); }

fs::path folderFor (const std::string& name) { return folder() / cleanName (name); }

std::vector<Entry> list (const std::vector<fs::path>& factory)
{
    std::vector<Entry> out;
    auto scan = [&] (const fs::path& root, bool isFactory)
    {
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator (root, ec))
            if (const auto& d = entry.path(); entry.is_directory (ec) && isPreset (d))
                out.push_back ({ text::name (d), categoryIn (readJson (d / presetFile)), d, isFactory });
    };
    for (const auto& f : factory.empty() ? folders::factoryFolders() : factory)
        scan (f, true);
    scan (folder(), false);
    // a name once: yours win over a factory one of the same name
    std::vector<Entry> unique;
    for (auto it = out.rbegin(); it != out.rend(); ++it)
        if (std::none_of (unique.begin(), unique.end(), [&] (const Entry& e) { return e.name == it->name; }))
            unique.push_back (*it);
    auto rank = [] (const std::string& c)
    {
        const auto& cs = categories();
        const auto at = std::find (cs.begin(), cs.end(), c);
        return at == cs.end() ? 1000 : (int) (at - cs.begin());
    };
    std::sort (unique.begin(), unique.end(), [&] (const Entry& a, const Entry& b)
    {
        if (rank (a.category) != rank (b.category))
            return rank (a.category) < rank (b.category);
        if (a.category != b.category)
            return a.category < b.category;
        if (a.factory != b.factory)
            return a.factory;
        return text::naturalLess (a.name, b.name);
    });
    return unique;
}

std::vector<std::string> names()
{
    std::vector<std::string> out;
    for (const auto& e : list())
        out.push_back (e.name);
    return out;
}

bool exists (const std::string& name)
{
    if (text::trim (name).empty())
        return false;
    for (const auto& r : roots())
        if (isPreset (r / cleanName (name)))
            return true;
    return false;
}

std::string uniqueName (const std::string& base)
{
    const auto b = ! cleanName (base).empty() ? cleanName (base) : std::string ("Preset");
    auto taken = [] (const std::string& n) { return presets::exists (n) || there (folderFor (n)); };
    if (! taken (b))
        return b;
    for (int k = 2;; ++k)
        if (const auto n = b + " " + std::to_string (k); ! taken (n))
            return n;
}

bool save (const Contents& c, std::string& error, bool toTrash, const fs::path& rootIn)
{
    const auto root = ! rootIn.empty() ? rootIn : folder();
    const auto name = cleanName (c.name);
    if (name.empty())
    {
        error = "the preset needs a name";
        return false;
    }
    if (! isFile (c.zoneWav) || ! isFile (c.zoneJson))
    {
        error = "a preset needs the zone file (Multi.wav + .json): write it too";
        return false;
    }
    std::error_code ec;
    fs::create_directories (root, ec);
    if (! fs::is_directory (root, ec))
    {
        error = "can't make " + root.string();
        return false;
    }
    const auto temp = root / ("." + name + ".writing");
    fs::remove_all (temp, ec);
    if (! fs::create_directories (temp, ec))
    {
        error = "can't write in " + root.string();
        return false;
    }
    auto fail = [&] (const std::string& e) { std::error_code ignored; fs::remove_all (temp, ignored); error = e; return false; };

    // the zone file, renamed for the preset (its JSON's "file" follows). Nothing else of the recording.
    const std::string zoneName = name + " Multi.wav";
    fs::copy_file (c.zoneWav, temp / zoneName, fs::copy_options::overwrite_existing, ec);
    if (ec)
        return fail ("can't copy the zone file into the preset");
    {
        auto zone = readJson (c.zoneJson);
        if (zone.isObject())
            zone.set ("file", zoneName);
        if (! writeJson (temp / (name + " Multi.json"), zone, 4))
            return fail ("can't write the zone file's JSON into the preset");
    }
    // preset.json
    auto p = json::Value::object();
    p.set ("format", "chop-preset");
    p.set ("version", 1);
    p.set ("name", name);
    p.set ("category", c.category);
    p.set ("createdBy", "Chop " + c.version);
    p.set ("created", text::nowIso8601());
    p.set ("zoneFile", zoneName);
    p.set ("writtenTo", c.writtenTo.string());
    auto params = json::Value::object();
    for (const auto& [id, value] : c.parameters)
        params.set (id, (double) value);
    p.set ("parameters", params);
    if (! writeJson (temp / presetFile, p, 15))
        return fail ("can't write preset.json");

    // take the name: an existing preset of that name goes (to the Trash, so it can be got back)
    const auto target = root / name;
    if (there (target))
    {
        const bool gone = toTrash ? moveToTrash (target) : fs::remove_all (target, ec) > 0;
        if (! gone || there (target))
            return fail ("can't replace the existing preset \"" + name + "\"");
    }
    fs::rename (temp, target, ec);
    if (ec)
        return fail ("can't move the preset into place");
    return true;
}

Loaded loadFolder (const fs::path& dir)
{
    Loaded l;
    const auto v = readJson (dir / presetFile);
    if (v.get ("format").text() != "chop-preset")
        return l;
    l.name = text::name (dir);
    l.category = categoryIn (v);
    l.factory = ! samePath (dir.parent_path(), folder());
    l.zoneWav = dir / v.get ("zoneFile").text();
    l.zoneJson = fs::path (l.zoneWav).replace_extension (".json");
    for (const auto& [id, value] : v.get ("parameters").members())
        l.parameters[id] = (float) value.number();
    l.ok = ! v.get ("zoneFile").text().empty() && isFile (l.zoneWav) && isFile (l.zoneJson);
    return l;
}

Loaded load (const std::string& name)
{
    if (text::trim (name).empty())
        return {};
    for (const auto& r : roots())
        if (const auto d = r / cleanName (name); isPreset (d))
            return loadFolder (d);
    if (name == "Spector")   // 2.21.4: the factory bass was renamed; songs made before name it so
        return load ("Specta");
    return {};
}

std::string nameOf (const fs::path& file)
{
    for (const auto& top : roots())
    {
        auto d = file.parent_path();
        while (! samePath (d.parent_path(), top) && d.parent_path() != d)
            d = d.parent_path();
        if (samePath (d.parent_path(), top) && isPreset (d))
            return text::name (d);
    }
    return {};
}
} // namespace sc::presets
