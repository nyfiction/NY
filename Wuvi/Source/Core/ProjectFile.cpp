#include "ProjectFile.h"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace wuvi::projectfile
{
namespace
{
constexpr int fileVersion = 1;

json::Value layerJson (const Layer& l)
{
    return json::Object { { "x", l.x }, { "y", l.y }, { "w", l.w }, { "h", l.h }, { "rotation", l.rotation },
                          { "visible", l.visible }, { "zoom", l.zoom },
                          { "crop", json::Object { { "top", l.crop.top }, { "bottom", l.crop.bottom },
                                                   { "left", l.crop.left }, { "right", l.crop.right } } } };
}

Layer layerFrom (const json::Value& j)
{
    Layer l;
    l.x = j["x"].num(); l.y = j["y"].num(); l.w = j["w"].num(); l.h = j["h"].num();
    l.rotation = ((j["rotation"].integer() % 360 + 360) % 360) / 90 * 90;
    l.visible = j["visible"].flag (true);
    l.zoom = std::clamp (j["zoom"].num (1.0), 1.0, 2.0);
    const auto& c = j["crop"];
    l.crop = { std::max (0, c["top"].integer()), std::max (0, c["bottom"].integer()),
               std::max (0, c["left"].integer()), std::max (0, c["right"].integer()) };
    return l;
}
} // namespace

json::Value toJson (const Project& p)
{
    json::Array shots;
    for (const auto& s : p.shots)
    {
        json::Array video, audio;
        for (const auto& v : s.video)
            video.push_back (json::Object { { "id", v.id }, { "name", v.name }, { "kind", toString (v.kind) },
                                            { "device", v.device }, { "deviceName", v.deviceName },
                                            { "nativeW", v.nativeW }, { "nativeH", v.nativeH },
                                            { "showCursor", v.showCursor }, { "delayMs", v.delayMs },
                                            { "richText", v.richText }, { "font", v.font },
                                            { "textBackground", v.textBackground },
                                            { "layer", layerJson (v.layer) } });
        for (const auto& a : s.audio)
            audio.push_back (json::Object { { "id", a.id }, { "name", a.name }, { "kind", toString (a.kind) },
                                            { "device", a.device }, { "deviceName", a.deviceName },
                                            { "firstChannel", a.firstChannel }, { "channels", a.channels },
                                            { "gainDb", a.gainDb }, { "mute", a.mute }, { "solo", a.solo },
                                            { "alignMs", a.alignMs } });
        shots.push_back (json::Object { { "id", s.id }, { "name", s.name }, { "width", s.width }, { "height", s.height },
                                        { "active", s.active },
                                        { "video", std::move (video) }, { "audio", std::move (audio) } });
    }
    const auto& g = p.settings;
    const auto& l = g.cameraLook;
    return json::Object {
        { "wuvi", fileVersion },
        { "nextId", p.nextId },
        { "settings", json::Object { { "container", toString (g.container) }, { "codec", toString (g.codec) },
                                     { "audio", toString (g.audio) }, { "fps", g.fps }, { "folder", g.folder },
                                     { "videoMbps", g.videoMbps }, { "sampleRate", g.sampleRate },
                                     { "monitorOn", g.monitorOn }, { "monitorDb", g.monitorDb },
                                     { "monitorDevice", g.monitorDevice }, { "alignAudio", g.alignAudio },
                                     { "mixdown", g.mixdown }, { "sourcesWidth", g.sourcesWidth }, { "lookWidth", g.lookWidth },
                                     { "cameraLook", json::Object { { "lookOn", l.lookOn }, { "matchOn", l.matchOn }, { "look", l.look },
                                                                    { "lookBrightness", l.lookBrightness }, { "lookContrast", l.lookContrast },
                                                                    { "lookHue", l.lookHue }, { "lookSaturation", l.lookSaturation },
                                                                    { "beat", l.beat } } } } },
        { "shots", std::move (shots) } };
}

namespace
{
CameraLook lookFrom (const json::Value& j)
{
    CameraLook l;
    l.lookOn = j["lookOn"].flag (false);
    l.matchOn = j["matchOn"].flag (false);
    l.lookBrightness = std::clamp (j["lookBrightness"].num (0.0), -1.0, 1.0);
    l.lookContrast = std::clamp (j["lookContrast"].num (0.0), -1.0, 1.0);
    l.lookHue = std::clamp (j["lookHue"].num (0.0), -1.0, 1.0);
    l.lookSaturation = std::clamp (j["lookSaturation"].num (0.0), -1.0, 1.0);
    l.beat = j["beat"].str ("off");
    if (l.beat != "disco" && l.beat != "jazz") l.beat = "off";
    l.look = j["look"].str ("natural");
    if (l.look == "match") { l.look = "natural"; l.matchOn = true; }   // (Match was a preset for a day: 2026-12-14)
    return l;
}
} // namespace

Project fromJson (const json::Value& j)
{
    Project p;
    const auto& g = j["settings"];
    p.settings.container = containerFrom (g["container"].str()).value_or (Container::mov);
    p.settings.codec = videoCodecFrom (g["codec"].str()).value_or (VideoCodec::h264);
    p.settings.audio = audioCodecFrom (g["audio"].str()).value_or (AudioCodec::pcm24);
    p.settings.fps = std::clamp (g["fps"].integer (30), 1, 240);
    p.settings.folder = g["folder"].str();
    p.settings.videoMbps = std::clamp (g["videoMbps"].integer (0), 0, 1000);
    p.settings.sampleRate = g["sampleRate"].integer (48000) == 44100 ? 44100 : 48000;
    p.settings.monitorOn = g["monitorOn"].flag (false);
    p.settings.monitorDb = std::clamp (g["monitorDb"].num (0.0), -60.0, 12.0);
    p.settings.monitorDevice = g["monitorDevice"].str();
    p.settings.alignAudio = g["alignAudio"].flag (true);
    p.settings.mixdown = g["mixdown"].flag (false);
    p.settings.sourcesWidth = std::clamp (g["sourcesWidth"].num (330.0), 200.0, 2000.0);
    p.settings.lookWidth = std::clamp (g["lookWidth"].num (400.0), 200.0, 2000.0);
    bool hasLook = g["cameraLook"].isObject();
    if (hasLook) p.settings.cameraLook = lookFrom (g["cameraLook"]);
    int highest = 0;
    auto note = [&] (const std::string& id) { if (id.size() > 1) highest = std::max (highest, std::atoi (id.c_str() + 1)); };
    for (const auto& sj : j["shots"].items())
    {
        Shot s;
        s.id = sj["id"].str();
        s.name = sj["name"].str ("Shot");
        s.width = std::clamp (sj["width"].integer (1920), 16, 8192);
        s.height = std::clamp (sj["height"].integer (1080), 16, 8192);
        s.active = sj["active"].flag (true);
        // (a file from before the Look was global: the first shot with any of it on gives everyone's)
        if (! hasLook && (sj["lookOn"].flag (false) || sj["matchOn"].flag (false) || sj["beat"].str ("off") != "off"))
        {
            p.settings.cameraLook = lookFrom (sj);
            hasLook = true;
        }
        for (const auto& vj : sj["video"].items())
        {
            VideoSource v;
            v.id = vj["id"].str();
            v.name = vj["name"].str ("Video");
            v.kind = videoKindFrom (vj["kind"].str()).value_or (VideoKind::display);
            v.device = vj["device"].str();
            v.deviceName = vj["deviceName"].str();
            v.nativeW = std::max (0, vj["nativeW"].integer());
            v.nativeH = std::max (0, vj["nativeH"].integer());
            v.showCursor = vj["showCursor"].flag (true);
            v.delayMs = std::clamp (vj["delayMs"].num(), -1000.0, 2000.0);
            v.richText = vj["richText"].str();
            v.font = vj["font"].str();
            v.textBackground = vj["textBackground"].str();
            v.layer = layerFrom (vj["layer"]);
            note (v.id);
            s.video.push_back (std::move (v));
        }
        for (const auto& aj : sj["audio"].items())
        {
            AudioSource a;
            a.id = aj["id"].str();
            a.name = aj["name"].str ("Audio");
            a.kind = audioKindFrom (aj["kind"].str()).value_or (AudioKind::input);
            a.device = aj["device"].str();
            a.deviceName = aj["deviceName"].str();
            a.firstChannel = std::max (0, aj["firstChannel"].integer());
            a.channels = aj["channels"].integer (1) == 2 ? 2 : 1;
            a.gainDb = std::clamp (aj["gainDb"].num(), -96.0, 12.0);
            a.mute = aj["mute"].flag();
            a.solo = aj["solo"].flag();
            a.alignMs = aj["alignMs"].num();
            note (a.id);
            s.audio.push_back (std::move (a));
        }
        note (s.id);
        p.shots.push_back (std::move (s));
    }
    p.nextId = std::max (j["nextId"].integer (1), highest + 1);
    // ids that were missing get new ones
    for (auto& s : p.shots)
    {
        if (s.id.empty()) s.id = p.newId ('s');
        for (auto& v : s.video) if (v.id.empty()) v.id = p.newId ('v');
        for (auto& a : s.audio) if (a.id.empty()) a.id = p.newId ('a');
    }
    if (p.shots.empty()) p.addShot();
    return p;
}

bool save (const Project& p, const std::filesystem::path& file, std::string& error)
{
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    const auto temp = file.string() + ".saving";
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        if (! out) { error = "Can't write " + file.string(); return false; }
        out << json::write (toJson (p));
        if (! out) { error = "Can't write " + file.string(); return false; }
    }
    std::filesystem::rename (temp, file, ec);
    if (ec) { error = ec.message(); return false; }
    return true;
}

bool load (const std::filesystem::path& file, Project& p, std::string& error)
{
    std::ifstream in (file, std::ios::binary);
    if (! in) { error = "Can't open " + file.string(); return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    json::Value j;
    if (! json::read (ss.str(), j, error)) return false;
    if (! j.isObject() || j["wuvi"].isNull()) { error = "Not a Wuvi project"; return false; }
    p = fromJson (j);
    return true;
}

Project starter()
{
    Project p;
    p.addShot ("Shot 1", 1920, 1080);
    return p;
}
} // namespace wuvi::projectfile
