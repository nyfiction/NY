#include "ProjectFile.h"
#include <set>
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
                          { "visible", l.visible }, { "mutedByLayout", l.mutedByLayout }, { "zoom", l.zoom },
                          { "crop", json::Object { { "top", l.crop.top }, { "bottom", l.crop.bottom },
                                                   { "left", l.crop.left }, { "right", l.crop.right } } } };
}

Layer layerFrom (const json::Value& j)
{
    Layer l;
    l.x = j["x"].num(); l.y = j["y"].num(); l.w = j["w"].num(); l.h = j["h"].num();
    l.rotation = ((j["rotation"].integer() % 360 + 360) % 360) / 90 * 90;
    l.visible = j["visible"].flag (true);
    l.mutedByLayout = ! l.visible && j["mutedByLayout"].flag (false);
    l.zoom = std::clamp (j["zoom"].num (1.0), 1.0, 2.0);
    const auto& c = j["crop"];
    l.crop = { std::max (0, c["top"].integer()), std::max (0, c["bottom"].integer()),
               std::max (0, c["left"].integer()), std::max (0, c["right"].integer()) };
    return l;
}
json::Value bandJson (const EqBand& b) { return json::Object { { "db", b.db }, { "hz", b.hz }, { "q", b.q } }; }

EqBand bandFrom (const json::Value& j, EqBand def, double loHz, double hiHz, double loQ, double hiQ)
{
    if (! j.isObject()) return def;
    return { std::clamp (j["db"].num (def.db), -18.0, 18.0), std::clamp (j["hz"].num (def.hz), loHz, hiHz),
             std::clamp (j["q"].num (def.q), loQ, hiQ) };
}

json::Value stripJson (const ChannelStrip& c)
{
    json::Array plugins;
    for (const auto& x : c.plugins)
        plugins.push_back (json::Object { { "id", x.id }, { "identifier", x.identifier }, { "name", x.name },
                                          { "state", x.state }, { "on", x.on } });
    return json::Object {
        { "eqOn", c.eqOn }, { "hpfOn", c.hpfOn }, { "hpfHz", c.hpfHz }, { "lpfOn", c.lpfOn }, { "lpfHz", c.lpfHz },
        { "low", bandJson (c.low) }, { "band1", bandJson (c.bands[0]) }, { "band2", bandJson (c.bands[1]) },
        { "band3", bandJson (c.bands[2]) }, { "high", bandJson (c.high) },
        { "compOn", c.compOn }, { "threshold", c.threshold }, { "ratio", c.ratio }, { "attackMs", c.attackMs },
        { "releaseMs", c.releaseMs }, { "makeupDb", c.makeupDb }, { "limitOn", c.limitOn }, { "ceilingDb", c.ceilingDb },
        { "pan", c.pan }, { "plugins", std::move (plugins) } };
}
} // namespace

ChannelStrip stripFrom (const json::Value& j)
{
    ChannelStrip c;
    if (! j.isObject()) return c;
    const ChannelStrip d;
    c.eqOn = j["eqOn"].flag (false);
    c.hpfOn = j["hpfOn"].flag (false);
    c.hpfHz = std::clamp (j["hpfHz"].num (d.hpfHz), 16.0, 2000.0);
    c.lpfOn = j["lpfOn"].flag (false);
    c.lpfHz = std::clamp (j["lpfHz"].num (d.lpfHz), 500.0, 20000.0);
    c.low = bandFrom (j["low"], d.low, 20, 800, 0.3, 4);
    c.bands[0] = bandFrom (j["band1"], d.bands[0], 40, 4000, 0.3, 8);
    c.bands[1] = bandFrom (j["band2"], d.bands[1], 40, 4000, 0.3, 8);
    c.bands[2] = bandFrom (j["band3"], d.bands[2], 400, 18000, 0.3, 8);
    c.high = bandFrom (j["high"], d.high, 1000, 20000, 0.3, 4);
    c.compOn = j["compOn"].flag (false);
    c.threshold = std::clamp (j["threshold"].num (d.threshold), -60.0, 0.0);
    c.ratio = std::clamp (j["ratio"].num (d.ratio), 1.0, 20.0);
    c.attackMs = std::clamp (j["attackMs"].num (d.attackMs), 0.05, 100.0);
    c.releaseMs = std::clamp (j["releaseMs"].num (d.releaseMs), 20.0, 2000.0);
    c.makeupDb = std::clamp (j["makeupDb"].num (d.makeupDb), 0.0, 24.0);
    c.limitOn = j["limitOn"].flag (false);
    c.ceilingDb = std::clamp (j["ceilingDb"].num (d.ceilingDb), -12.0, 0.0);
    c.pan = std::clamp (j["pan"].num (0.0), -1.0, 1.0);
    for (const auto& pj : j["plugins"].items())
    {
        PluginSlot x;
        x.id = pj["id"].str();
        x.identifier = pj["identifier"].str();
        x.name = pj["name"].str ("Plug-in");
        x.state = pj["state"].str();
        x.on = pj["on"].flag (true);
        if (! x.identifier.empty()) c.plugins.push_back (std::move (x));
    }
    return c;
}

json::Value toJson (const Project& p)
{
    json::Array shots;
    for (const auto& s : p.shots)
    {
        json::Array video;
        for (const auto& v : s.video)
            video.push_back (json::Object { { "id", v.id }, { "name", v.name }, { "kind", toString (v.kind) },
                                            { "device", v.device }, { "deviceName", v.deviceName },
                                            { "nativeW", v.nativeW }, { "nativeH", v.nativeH },
                                            { "showCursor", v.showCursor }, { "delayMs", v.delayMs },
                                            { "richText", v.richText }, { "font", v.font },
                                            { "textBackground", v.textBackground }, { "sharpness", v.sharpness },
                                            { "modeW", v.modeW }, { "modeH", v.modeH },
                                            { "windowApp", v.windowApp }, { "windowTitle", v.windowTitle },
                                            { "windowW", v.windowW }, { "windowH", v.windowH },
                                            { "layer", layerJson (v.layer) } });
        shots.push_back (json::Object { { "id", s.id }, { "name", s.name }, { "width", s.width }, { "height", s.height },
                                        { "active", s.active }, { "fill", s.fill },
                                        { "video", std::move (video) } });
    }
    json::Array audio;
    for (const auto& a : p.audio)
        audio.push_back (json::Object { { "id", a.id }, { "name", a.name }, { "kind", toString (a.kind) },
                                        { "device", a.device }, { "deviceName", a.deviceName },
                                        { "firstChannel", a.firstChannel }, { "channels", a.channels },
                                        { "gainDb", a.gainDb }, { "mute", a.mute }, { "solo", a.solo },
                                        { "alignMs", a.alignMs }, { "strip", stripJson (a.strip) } });
    const auto& m = p.master;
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
                                                                    { "lookHighlights", l.lookHighlights }, { "lookMidtones", l.lookMidtones },
                                                                    { "lookShadows", l.lookShadows }, { "lookBlacks", l.lookBlacks },
                                                                    { "beat", l.beat } } } } },
        { "audio", std::move (audio) },
        { "master", json::Object { { "gainDb", m.gainDb }, { "mute", m.mute }, { "mono", m.mono }, { "strip", stripJson (m.strip) } } },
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
    l.lookHighlights = std::clamp (j["lookHighlights"].num (0.0), -1.0, 1.0);
    l.lookMidtones = std::clamp (j["lookMidtones"].num (0.0), -1.0, 1.0);
    l.lookShadows = std::clamp (j["lookShadows"].num (0.0), -1.0, 1.0);
    l.lookBlacks = std::clamp (j["lookBlacks"].num (0.0), -1.0, 1.0);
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
    p.settings.lookWidth = std::clamp (g["lookWidth"].num (440.0), 200.0, 2000.0);
    bool hasLook = g["cameraLook"].isObject();
    if (hasLook) p.settings.cameraLook = lookFrom (g["cameraLook"]);
    int highest = 0;
    auto note = [&] (const std::string& id) { if (id.size() > 1) highest = std::max (highest, std::atoi (id.c_str() + 1)); };
    auto readAudio = [&] (const json::Value& aj)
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
        a.strip = stripFrom (aj["strip"]);
        note (a.id);
        for (const auto& x : a.strip.plugins) note (x.id);
        return a;
    };
    // (the same source: the same thing heard, on the same channels)
    auto same = [] (const AudioSource& a, const AudioSource& b)
    {
        return a.kind == b.kind && a.device == b.device && a.channels == b.channels
            && (a.kind != AudioKind::input || a.firstChannel == b.firstChannel);
    };
    const bool projectAudio = j["audio"].isArray();
    if (projectAudio)
        for (const auto& aj : j["audio"].items()) p.audio.push_back (readAudio (aj));
    if (const auto& mj = j["master"]; mj.isObject())
    {
        p.master.gainDb = std::clamp (mj["gainDb"].num(), -96.0, 12.0);
        p.master.mute = mj["mute"].flag();
        p.master.mono = mj["mono"].flag();
        p.master.strip = stripFrom (mj["strip"]);
        for (const auto& x : p.master.strip.plugins) note (x.id);
    }
    for (const auto& sj : j["shots"].items())
    {
        Shot s;
        s.id = sj["id"].str();
        s.name = sj["name"].str ("Shot");
        s.width = std::clamp (sj["width"].integer (1920), 16, 8192);
        s.height = std::clamp (sj["height"].integer (1080), 16, 8192);
        s.active = sj["active"].flag (true);
        s.fill = sj["fill"].flag (false);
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
            v.sharpness = vj["sharpness"].num (-1.0);
            v.modeW = std::clamp (vj["modeW"].integer (0), 0, 8192);
            v.modeH = std::clamp (vj["modeH"].integer (0), 0, 8192);
            if (v.modeW == 0 || v.modeH == 0) v.modeW = v.modeH = 0;
            v.windowApp = vj["windowApp"].str();
            v.windowTitle = vj["windowTitle"].str();
            v.windowW = std::max (0, vj["windowW"].integer());
            v.windowH = std::max (0, vj["windowH"].integer());
            if (v.sharpness >= 0) v.sharpness = std::min (v.sharpness, 1.0);
            else v.sharpness = -1;
            v.layer = layerFrom (vj["layer"]);
            note (v.id);
            s.video.push_back (std::move (v));
        }
        // a file from before the sound was the project's (0.2.x): each shot's sources join the project's, a source
        // already there (the same input channels, the system's sound, the same app) once, with the first shot's settings
        if (! projectAudio)
            for (const auto& aj : sj["audio"].items())
            {
                auto a = readAudio (aj);
                if (std::none_of (p.audio.begin(), p.audio.end(), [&] (const AudioSource& x) { return same (x, a) || (! a.id.empty() && x.id == a.id); }))
                    p.audio.push_back (std::move (a));
            }
        note (s.id);
        p.shots.push_back (std::move (s));
    }
    p.nextId = std::max (j["nextId"].integer (1), highest + 1);
    // every id is there and unique (a file changed by hand, or a damaged one): a missing one, or one something before
    // it has already, is replaced by a new one ("master" is the Master's channel)
    std::set<std::string> seen { "master" };
    auto own = [&] (std::string& id, char prefix)
    {
        while (id.empty() || ! seen.insert (id).second) id = p.newId (prefix);
    };
    for (auto& s : p.shots)
    {
        own (s.id, 's');
        for (auto& v : s.video) own (v.id, 'v');
    }
    for (auto& a : p.audio)
    {
        own (a.id, 'a');
        for (auto& x : a.strip.plugins) own (x.id, 'p');
    }
    for (auto& x : p.master.strip.plugins) own (x.id, 'p');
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
