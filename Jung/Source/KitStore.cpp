#include "KitStore.h"
#include "BassKits.h"
#include "Text.h"
#include "Engine/VoiceSettings.h"
#include <SampleCore/Files.h>

namespace jung
{
namespace json = samplecore::json;

namespace
{
    std::optional<json::Value> readJson (const std::filesystem::path& file)
    {
        std::string text;
        if (! platform::readText (file, text))
            return std::nullopt;
        return json::parse (text);
    }

    bool inTests (const char* envName) { return ! platform::env (envName).empty(); }

    std::string saveDocument (const std::filesystem::path& folder, const std::string& id, const json::Value& doc, std::string& error)
    {
        const auto file = folder / jung::platform::u8path (id + ".json");
        std::string writeError;
        if (! samplecore::writeText (file, json::toText (doc, 15), writeError))
        {
            error = "can't write " + jung::platform::utf8 (file);
            return {};
        }
        return id;
    }
}

std::string idFromName (const std::string& prefix, const std::string& cleanName, const std::string& fallback)
{
    auto base = text::trim (text::keepOnly (text::lower (cleanName), "abcdefghijklmnopqrstuvwxyz0123456789 -"));
    std::replace (base.begin(), base.end(), ' ', '-');
    if (base.empty())
        base = fallback;
    return prefix + base;
}

std::filesystem::path userKitFolder()
{
    return platform::folderFromEnv ("JUNG_USER_KIT_DIR", platform::userDataFolder() / "User Kits");
}

std::vector<UserKit> listUserKits()
{
    std::vector<UserKit> out;
    for (const auto& file : platform::filesIn (userKitFolder(), { "*.json" }))
    {
        const auto root = readJson (file);
        if (! root)
            continue;
        const auto id = root->get ("id").isText() ? root->get ("id").text() : std::string();
        const auto& voices = root->get ("voices");
        if (! root->get ("format").isText() || root->get ("format").text() != "jung-kit" || ! isUserKitId (id) || ! voices.isList()
            || (voices.size() != (size_t) numVoices && voices.size() != (size_t) numVoices + 1))   // + the bass since 0.29.0
            continue;   // not a kit: not listed
        out.push_back ({ id, root->get ("name").isText() ? root->get ("name").text() : id, voices, file,
                         root->get ("bassKit").isText() ? currentBassKitId (root->get ("bassKit").text()) : std::string() });   // 1.2.0: removed ids mapped
    }
    std::sort (out.begin(), out.end(), [] (const UserKit& a, const UserKit& b) { return text::naturalLess (a.name, b.name); });
    return out;
}

std::string saveUserKit (const std::string& name, const json::Value& voices, std::string& error, const std::string& bassKit)
{
    const auto folder = userKitFolder();
    std::error_code ec;
    std::filesystem::create_directories (folder, ec);
    if (! std::filesystem::is_directory (folder))
    {
        error = "can't create " + jung::platform::utf8 (folder);
        return {};
    }
    const auto cleanName = text::trim (name).empty() ? std::string ("My Kit") : text::trim (name);
    const auto base = idFromName ("user-kit-", cleanName, "kit");
    auto id = base;
    for (int n = 2; std::filesystem::exists (folder / jung::platform::u8path (id + ".json")); ++n)
        id = base + "-" + std::to_string (n);

    auto doc = json::Value::object();
    doc.set ("format", "jung-kit");
    doc.set ("version", 1);
    doc.set ("id", id);
    doc.set ("name", cleanName);
    doc.set ("voices", voices);
    if (! bassKit.empty())
        doc.set ("bassKit", bassKit);   // 0.93.0
    return saveDocument (folder, id, doc, error);
}

bool deleteUserKit (const std::string& id)
{
    if (! isUserKitId (id))
        return false;   // factory kits can't be deleted
    for (const auto& k : listUserKits())
        if (k.id == id)
        {
            std::error_code ec;
            return inTests ("JUNG_USER_KIT_DIR") ? std::filesystem::remove (k.file, ec)   // tests: don't fill the user's Trash
                                                 : platform::moveToTrash (k.file);         // recoverable
        }
    return false;
}

//==============================================================================
// 0.93.0: user bass kits
std::filesystem::path userBassKitFolder()
{
    return platform::folderFromEnv ("JUNG_USER_BASS_KIT_DIR", platform::userDataFolder() / "User Bass Kits");
}

std::vector<UserBassKit> listUserBassKits()
{
    std::vector<UserBassKit> out;
    for (const auto& file : platform::filesIn (userBassKitFolder(), { "*.json" }))
    {
        const auto root = readJson (file);
        if (! root)
            continue;
        const auto id = root->get ("id").isText() ? root->get ("id").text() : std::string();
        const auto& bass = root->get ("bass");
        if (! root->get ("format").isText() || root->get ("format").text() != "jung-bass-kit" || ! isUserBassKitId (id) || ! bass.isObject())
            continue;
        out.push_back ({ id, root->get ("name").isText() ? root->get ("name").text() : id, bass, file });
    }
    std::sort (out.begin(), out.end(), [] (const UserBassKit& a, const UserBassKit& b) { return text::naturalLess (a.name, b.name); });
    return out;
}

std::string saveUserBassKit (const std::string& name, const json::Value& bass, std::string& error)
{
    const auto folder = userBassKitFolder();
    std::error_code ec;
    std::filesystem::create_directories (folder, ec);
    if (! std::filesystem::is_directory (folder))
    {
        error = "can't create " + jung::platform::utf8 (folder);
        return {};
    }
    const auto cleanName = text::trim (name).empty() ? std::string ("My Bass") : text::trim (name);
    const auto base = idFromName ("user-bass-", cleanName, "bass");
    auto id = base;
    for (int n = 2; std::filesystem::exists (folder / jung::platform::u8path (id + ".json")); ++n)
        id = base + "-" + std::to_string (n);
    auto doc = json::Value::object();
    doc.set ("format", "jung-bass-kit");
    doc.set ("version", 1);
    doc.set ("id", id);
    doc.set ("name", cleanName);
    doc.set ("bass", bass);
    return saveDocument (folder, id, doc, error);
}

bool deleteUserBassKit (const std::string& id)
{
    if (! isUserBassKitId (id))
        return false;
    for (const auto& k : listUserBassKits())
        if (k.id == id)
        {
            std::error_code ec;
            return inTests ("JUNG_USER_BASS_KIT_DIR") ? std::filesystem::remove (k.file, ec) : platform::moveToTrash (k.file);
        }
    return false;
}
} // namespace jung
