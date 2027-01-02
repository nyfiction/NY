#include "AddOns.h"
#include "Samples/SampleLibrary.h"
#include "Text.h"
#include <SampleCore/Json.h>
#include <algorithm>

namespace jung::addons
{
namespace json = samplecore::json;

bool& allowed()
{
    static bool on = false;
    return on;
}

namespace
{
std::vector<std::pair<std::string, float>> numbersOf (const json::Value& object)
{
    std::vector<std::pair<std::string, float>> out;
    for (const auto& [key, value] : object.members())
        if (value.isNumber())
            out.push_back ({ key, (float) value.number() });
    return out;
}

json::Value objectOf (const std::vector<std::pair<std::string, float>>& numbers)
{
    auto o = json::Value::object();
    for (const auto& [key, value] : numbers)
        o.set (key, (double) value);
    return o;
}

std::string textOf (const json::Value& v, std::string_view key)
{
    const auto& m = v.get (key);
    return m.isText() ? m.text() : std::string();
}
} // namespace

bool parse (const std::string& text, Pack& pack, std::string& error)
{
    const auto root = json::parse (text, &error);
    if (! root || ! root->isObject())
        return false;
    if (textOf (*root, "format") != "jung-addon" || root->get ("version").asInt() != 1)
    {
        error = "not a Jung add-on (format jung-addon, version 1)";
        return false;
    }
    pack = {};
    pack.name = textOf (*root, "name");
    pack.group = textOf (*root, "group");
    if (pack.group.empty())
        pack.group = pack.name;
    for (const auto& g : root->get ("grooves").items())
    {
        if (! g.isObject() || textOf (g, "id").empty())
            continue;
        pack.grooves.push_back ({ textOf (g, "id"), textOf (g, "name"), json::toText (g, 15) });
    }
    for (const auto& k : root->get ("kits").items())
    {
        KitDef kit { textOf (k, "id"), textOf (k, "name"), textOf (k, "bassKit"), textOf (k, "bassFrom"), {}, {} };
        const auto& voices = k.get ("voices");
        if (kit.id.empty() || voices.size() != 8)
            continue;
        for (size_t v = 0; v < 8; ++v)
        {
            const auto& voice = voices.at (v);
            kit.voices[v] = { textOf (voice, "sample"), textOf (voice, "fallback"), numbersOf (voice.get ("settings")) };
        }
        kit.sounds = soundsOfVoices (voices);
        pack.kits.push_back (std::move (kit));
    }
    for (const auto& p : root->get ("presets").items())
    {
        PresetDef preset { textOf (p, "name"), textOf (p, "groove"), textOf (p, "kit"), textOf (p, "bassKit"), textOf (p, "showoff"),
                           numbersOf (p.get ("globals")), numbersOf (p.get ("bassSettings")),
                           numbersOf (p.get ("voiceSettings")) };
        if (! preset.name.empty() && ! preset.groove.empty() && ! preset.kit.empty())
            pack.presets.push_back (std::move (preset));
    }
    return true;
}

std::string toJson (const Pack& pack)
{
    auto root = json::Value::object();
    root.set ("format", "jung-addon");
    root.set ("version", 1);
    root.set ("name", pack.name);
    root.set ("group", pack.group);
    auto grooves = json::Value::list();
    for (const auto& g : pack.grooves)
        if (auto parsed = json::parse (g.json); parsed)
            grooves.add (*parsed);
    root.set ("grooves", grooves);
    auto kits = json::Value::list();
    for (const auto& k : pack.kits)
    {
        auto kit = json::Value::object();
        kit.set ("id", k.id);
        kit.set ("name", k.name);
        kit.set ("bassKit", k.bassKit);
        kit.set ("bassFrom", k.bassFrom);
        auto voices = json::Value::list();
        for (size_t n = 0; n < k.voices.size(); ++n)
        {
            const auto& v = k.voices[n];
            auto voice = json::Value::object();
            voice.set ("sample", v.sample);
            voice.set ("fallback", v.fallback);
            voice.set ("settings", objectOf (v.settings));
            if (const auto sounds = soundsJsonOf (k.sounds, (int) n); sounds.size() > 0)
                voice.set ("sounds", sounds);
            voices.add (voice);
        }
        kit.set ("voices", voices);
        kits.add (kit);
    }
    root.set ("kits", kits);
    auto presets = json::Value::list();
    for (const auto& p : pack.presets)
    {
        auto preset = json::Value::object();
        preset.set ("name", p.name);
        preset.set ("groove", p.groove);
        preset.set ("kit", p.kit);
        preset.set ("bassKit", p.bassKit);
        preset.set ("showoff", p.showoff);
        preset.set ("globals", objectOf (p.globals));
        preset.set ("bassSettings", objectOf (p.bassSettings));
        if (! p.voiceSettings.empty())
            preset.set ("voiceSettings", objectOf (p.voiceSettings));
        presets.add (preset);
    }
    root.set ("presets", presets);
    return json::toText (root, 15);
}

const std::vector<Pack>& installed()
{
    static const std::vector<Pack> packs = []
    {
        std::vector<Pack> out;
        if (! allowed())
            return out;
        const auto folder = platform::folderFromEnv ("JUNG_ADDON_DIR", SampleLibrary::defaultRoot());
        auto files = platform::filesIn (folder, { "addon-*.json" });
        std::sort (files.begin(), files.end());
        for (const auto& f : files)
        {
            std::string body, error;
            Pack pack;
            if (platform::readText (f, body) && parse (body, pack, error))
                out.push_back (std::move (pack));
        }
        return out;
    }();
    return packs;
}

const KitDef* findKit (const std::string& id)
{
    for (const auto& p : installed())
        for (const auto& k : p.kits)
            if (k.id == id)
                return &k;
    return nullptr;
}

std::string showoffOf (const std::string& preset)
{
    for (const auto& p : installed())
        for (const auto& d : p.presets)
            if (d.name == preset)
                return d.showoff;
    return {};
}
} // namespace jung::addons
