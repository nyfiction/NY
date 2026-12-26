#include "SampleLibrary.h"
#include "../Engine/ZoneKinds.h"
#include "../Text.h"
#include <map>

namespace jung
{
namespace json = samplecore::json;

void writeZoneFields (json::Value& entry, int zoneScheme, const std::vector<int>& kinds,
                      const std::vector<std::array<int, 2>>& chordNotes, int heldChoice)
{
    if (zoneScheme > 0)
        entry.set ("zoneScheme", zoneScheme);
    if (! kinds.empty())
    {
        auto a = json::Value::list();
        for (int k : kinds)
            a.add (std::string (zonekind::nameOf (k)));
        entry.set ("kinds", a);
    }
    if (! chordNotes.empty())
    {
        auto a = json::Value::list();
        for (const auto& c : chordNotes)
        {
            auto pair = json::Value::list();
            if (c[0] >= 0)
            {
                pair.add (c[0]);
                pair.add (c[1]);
            }
            a.add (pair);
        }
        entry.set ("chordNotes", a);
    }
    if (heldChoice >= 0)
        entry.set ("heldChoice", heldChoice == zonekind::heldPlain ? "plain" : "vibrato");
}

std::filesystem::path SampleLibrary::defaultRoot()
{
    if (const auto env = platform::folderFromEnv ("JUNG_SAMPLE_DIR", {}); ! env.empty())
        return env;
    const auto system = platform::sharedDataFolder() / "Samples";
    std::error_code ec;
    if (std::filesystem::is_directory (system, ec))
        return system;
    return platform::userDataFolder() / "Samples";
}

std::filesystem::path SampleLibrary::defaultUserRoot()
{
    return platform::folderFromEnv ("JUNG_USER_SAMPLE_DIR", platform::userDataFolder() / "User Samples");
}

SampleLibrary::SampleLibrary (std::filesystem::path rootDir, std::filesystem::path userDir) : root (std::move (rootDir)), userRoot (std::move (userDir))
{
    samples = scan (root, factoryPrefix);
    numFactory = samples.size();
    auto user = scan (userRoot, userPrefix);
    samples.insert (samples.end(), user.begin(), user.end());
}

int SampleLibrary::rescanUser()
{
    auto next = std::vector<SampleInfo> (samples.begin(), samples.begin() + (std::ptrdiff_t) numFactory);
    auto user = scan (userRoot, userPrefix);
    next.insert (next.end(), user.begin(), user.end());
    {
        const std::lock_guard sl (lock);
        samples.swap (next);
    }
    return ++revision;
}

std::vector<SampleInfo> SampleLibrary::scan (const std::filesystem::path& root, const std::string& prefix)
{
    std::vector<SampleInfo> samples;
    std::error_code ec;
    if (! std::filesystem::is_directory (root, ec))
        return samples;
    // 1. Every audio file under the root.
    std::map<std::string, size_t> byRelative;
    for (const auto& file : platform::filesIn (root, { "*.wav", "*.aif", "*.aiff", "*.flac" }, true))
    {
        if (jung::platform::utf8 (file.filename()).starts_with ("."))
            continue;
        const auto rel = jung::platform::utf8Generic (file.lexically_relative (root));
        SampleInfo info;
        info.file = file;
        info.name = jung::platform::utf8 (file.stem());
        info.id = prefix + text::beforeLast (rel, '.');
        info.category = rel.find ('/') != std::string::npos ? text::beforeFirst (rel, '/') : std::string();
        byRelative[rel] = samples.size();
        samples.push_back (std::move (info));
    }

    // 2. Extra info from library.json, matched by file path. 0.107.0: also from every "library-*.json" beside it: a sample
    // pack (the Jungle OG pack: library-jungle-og.json) installs its files and its own index, never touching library.json
    // (which the factory installer and install_local.sh rewrite).
    std::vector<std::filesystem::path> indexes { root / "library.json" };
    for (const auto& pack : platform::filesIn (root, { "library-*.json" }))
        indexes.push_back (pack);
    for (const auto& indexFile : indexes)
    {
        std::string body;
        if (! platform::readText (indexFile, body))
            continue;
        const auto parsed = json::parse (body);
        if (! parsed)
            continue;
        for (const auto& item : parsed->get ("samples").items())
        {
            const auto& fileField = item.get ("file");
            if (! fileField.isText())
                continue;
            const auto found = byRelative.find (jung::platform::utf8Generic ((root / jung::platform::u8path (fileField.text())).lexically_normal().lexically_relative (root)));
            if (found == byRelative.end())
                continue;
            auto& s = samples[found->second];
            s.bpm = item.get ("bpm").number();
            s.bars = item.get ("bars").asInt();
            for (const auto& m : item.get ("slices").items())
                s.markers.push_back (m.asInt());
            std::sort (s.markers.begin(), s.markers.end());
            for (const auto& r : item.get ("roots").items())
                s.roots.push_back (std::clamp (r.asInt(), 0, 127));
            for (const auto& a : item.get ("articulations").items())   // 0.63.0
                s.articulations.push_back (std::clamp (a.asInt(), 0, 1));
            for (const auto& a : item.get ("strengths").items())   // 1.8.0
                s.strengths.push_back (std::clamp ((float) a.number(), 0.0f, 1.0f));
            if (s.strengths.size() != s.markers.size())
                s.strengths.clear();
            s.articulationReach = std::clamp ((float) item.get ("articulationReach").number(), 0.0f, 24.0f);   // 0.72.0
            // 0.89.0: zone scheme 2
            s.zoneScheme = std::clamp (item.get ("zoneScheme").asInt(), 0, 99);
            for (const auto& k : item.get ("kinds").items())
                s.kinds.push_back (zonekind::fromName (k.isText() ? k.text() : std::string()));
            for (const auto& c : item.get ("chordNotes").items())
            {
                std::array<int, 2> pair { -1, -1 };
                if (c.isList() && c.size() == 2)
                    pair = { std::clamp (c.at (0).asInt(), 0, 127), std::clamp (c.at (1).asInt(), 0, 127) };
                s.chordNotes.push_back (pair);
            }
            const auto& held = item.get ("heldChoice");
            const auto heldText = held.isText() ? held.text() : std::string();
            s.heldChoice = heldText == "vibrato" ? zonekind::heldVibrato : heldText == "plain" ? zonekind::heldPlain : -1;
        }
    }

    std::sort (samples.begin(), samples.end(), [] (const SampleInfo& a, const SampleInfo& b) { return text::naturalLess (a.id, b.id); });
    return samples;
}

std::optional<SampleInfo> SampleLibrary::find (const std::string& id) const
{
    const std::lock_guard sl (lock);
    for (const auto& s : samples)
        if (s.id == id)
            return s;
    return std::nullopt;
}
} // namespace jung
