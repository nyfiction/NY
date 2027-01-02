#include "Bundle.h"
#include "Samples/SampleLibrary.h"
#include "Samples/ZoneEdit.h"
#include "Text.h"
#include "Zip.h"
#include <SampleCore/Files.h>
#include <algorithm>

namespace jung::bundle
{
namespace json = samplecore::json;

namespace
{
    // A user sample ID's path ("Bass/My Bass") is a legal relative path with no tricks (the State.cpp rules).
    bool safePath (const std::string& p)
    {
        return ! p.empty() && p.front() != '/' && p.front() != '~' && ! text::contains (p, "..") && p.find ('\\') == std::string::npos
               && p.find (':') == std::string::npos && p.size() < 400;
    }
}

bool setLibraryEntry (const std::filesystem::path& root, const std::string& rel, const json::Value& fields, std::string& error)
{
    std::error_code ec;
    std::filesystem::create_directories (root, ec);
    auto entry = json::Value::object();
    entry.set ("file", rel);
    for (const auto& [key, value] : fields.members())
        if (key != "file" && key != "id")
            entry.set (key, value);
    return jung::setLibraryEntry (root, entry, error);
}

std::vector<std::string> sampleIdsOf (const json::Value& voices)
{
    std::vector<std::string> ids;
    auto take = [&ids] (const json::Value& v)
    {
        if (const auto& id = v.get ("sample").text(); ! id.empty() && std::find (ids.begin(), ids.end(), id) == ids.end())
            ids.push_back (id);
    };
    for (const auto& v : voices.items())
    {
        take (v);
        for (const auto& sound : v.get ("sounds").items())   // 1.12.0
            take (sound);
    }
    return ids;
}

json::Value remapVoices (const json::Value& voices, const std::map<std::string, std::string>& remap)
{
    auto out = json::Value::list();
    for (const auto& v : voices.items())
    {
        auto copy = v;
        if (copy.isObject())
        {
            if (const auto it = remap.find (copy.get ("sample").text()); it != remap.end())
                copy.set ("sample", it->second);
            if (copy.get ("sounds").isList())   // 1.12.0
                copy.set ("sounds", remapVoices (copy.get ("sounds"), remap));
        }
        out.add (copy);
    }
    return out;
}

bool write (const std::filesystem::path& dest, json::Value manifest, const std::vector<SampleToShip>& samples, std::string& error)
{
    auto list = json::Value::list();
    std::vector<zip::Entry> entries;
    for (const auto& s : samples)
    {
        zip::Entry e;
        if (! std::filesystem::is_regular_file (s.file) || ! platform::readBytes (s.file, e.data))
        {
            error = "the sample file is missing: " + jung::platform::utf8 (s.file);
            return false;
        }
        const auto path = "samples/" + text::afterFirst (s.id, ':') + ".wav";
        e.name = path;   // WAV: stored (compressing audio gains little)
        entries.push_back (std::move (e));
        auto entry = s.libraryEntry.isObject() ? s.libraryEntry : json::Value::object();
        entry.set ("id", s.id);
        entry.set ("file", path);
        list.add (entry);
    }
    manifest.set ("samples", list);
    // the manifest as the other JSON files are written (\r\n line endings)
    const auto text = text::replaced (text::replaced (json::toText (manifest, 15), "\r\n", "\n"), "\n", "\r\n");
    zip::Entry m;
    m.name = "manifest.json";
    m.data.assign (text.begin(), text.end());
    m.compress = true;
    entries.push_back (std::move (m));
    if (! zip::write (dest, entries))
    {
        error = "can't write " + jung::platform::utf8 (dest);
        return false;
    }
    return true;
}

bool readAndInstall (const std::filesystem::path& src, const std::filesystem::path& userRoot, const std::function<bool (const std::string&)>& factoryExists,
                     Contents& out, std::string& error)
{
    zip::Reader zip;
    std::optional<std::vector<std::uint8_t>> manifestBytes;
    if (zip.open (src))
        manifestBytes = zip.read ("manifest.json");
    std::optional<json::Value> manifest;
    if (manifestBytes)
        manifest = json::parse (std::string (manifestBytes->begin(), manifestBytes->end()));
    out.manifest = manifest.value_or (json::Value());
    if (out.manifest.get ("format").text() != "jung-bundle")
    {
        error = jung::platform::utf8 (src.filename()) + " is not a Jung kit or preset file";
        return false;
    }
    out.kind = out.manifest.get ("kind").text();
    out.name = out.manifest.get ("name").text();
    if (out.kind != "kit" && out.kind != "preset" && out.kind != "bass")   // (bass: from JungBass, 1.11.0)
    {
        error = "unknown kind of bundle: " + out.kind;
        return false;
    }

    for (const auto& s : out.manifest.get ("samples").items())
    {
        const auto& id = s.get ("id").text();
        const auto path = text::afterFirst (id, ':');
        if (! text::startsWith (id, SampleLibrary::userPrefix) || ! safePath (path) || path.find ('/') == std::string::npos)
            continue;   // never trust the file: only user samples, inside the user folder
        const auto audio = zip.read (s.get ("file").text());
        if (! audio)
            continue;
        const auto cat = text::beforeLast (path, '/');
        auto name = text::afterLast (path, '/');
        auto file = userRoot / jung::platform::u8path (cat) / jung::platform::u8path (name + ".wav");
        if (std::filesystem::is_regular_file (file))
        {
            std::vector<std::uint8_t> existing;
            platform::readBytes (file, existing);
            if (existing == *audio)
            {
                out.reused.push_back (id);
                continue;   // the same sample is here already
            }
            name = uniqueUserSampleName (userRoot, cat, name);   // another sample of that name: this one is renamed
            file = userRoot / jung::platform::u8path (cat) / jung::platform::u8path (name + ".wav");
        }
        std::error_code ec;
        std::filesystem::create_directories (file.parent_path(), ec);
        if (! platform::writeBytes (file, audio->data(), audio->size()))
        {
            error = "can't write " + jung::platform::utf8 (file);
            return false;
        }
        if (! setLibraryEntry (userRoot, cat + "/" + name + ".wav", s, error))
            return false;
        const auto newId = std::string (SampleLibrary::userPrefix) + cat + "/" + name;
        if (newId != id)
            out.remap[id] = newId;
        out.installed.push_back (newId);
    }
    for (const auto& f : out.manifest.get ("factorySamples").items())
        if (! factoryExists (f.text()))
            out.missingFactory.push_back (f.text());
    return true;
}
} // namespace jung::bundle
