#include "Streaming.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace wuvi::streaming
{
std::string toString (Service s) { return s == Service::youtube ? "youtube" : s == Service::twitch ? "twitch" : "other"; }
Service serviceFrom (const std::string& s) { return s == "twitch" ? Service::twitch : s == "other" ? Service::other : Service::youtube; }
std::string serviceName (Service s) { return s == Service::youtube ? "YouTube" : s == Service::twitch ? "Twitch" : "Another RTMP server"; }

// The platforms' own encrypted (RTMPS) ingest addresses; the stream key goes after them
std::string defaultServer (Service s)
{
    switch (s)
    {
        case Service::youtube: return "rtmps://a.rtmps.youtube.com:443/live2";
        case Service::twitch: return "rtmps://live.twitch.tv:443/app";
        case Service::other: return {};
    }
    return {};
}

std::string keyPage (Service s)
{
    switch (s)
    {
        case Service::youtube: return "https://studio.youtube.com/channel/UC/livestreaming/stream"; // "UC": YouTube puts the signed-in channel
        case Service::twitch: return "https://dashboard.twitch.tv/settings/stream";
        case Service::other: return {};
    }
    return {};
}

std::vector<Preset> builtInPresets()
{
    return { { "youtube", "YouTube", Service::youtube, {}, 0 }, { "twitch", "Twitch", Service::twitch, {}, 0 } };
}

std::vector<Preset> load (const std::filesystem::path& file)
{
    std::ifstream in (file, std::ios::binary);
    if (! in) return builtInPresets();
    std::stringstream ss;
    ss << in.rdbuf();
    json::Value j;
    std::string error;
    if (! json::read (ss.str(), j, error)) return builtInPresets();
    std::vector<Preset> out;
    for (const auto& pj : j["presets"].items())
    {
        Preset p;
        p.id = pj["id"].str();
        p.name = pj["name"].str ("Stream");
        p.service = serviceFrom (pj["service"].str());
        p.server = pj["server"].str();
        p.videoKbps = std::clamp (pj["videoKbps"].integer (0), 0, 60000);
        if (! p.id.empty()) out.push_back (std::move (p));
    }
    return out.empty() ? builtInPresets() : out;
}

bool save (const std::vector<Preset>& presets, const std::filesystem::path& file, std::string& error)
{
    json::Array list;
    for (const auto& p : presets)
        list.push_back (json::Object { { "id", p.id }, { "name", p.name }, { "service", toString (p.service) },
                                       { "server", p.server }, { "videoKbps", p.videoKbps } });
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    std::ofstream out (file, std::ios::binary | std::ios::trunc);
    if (! out) { error = "Can't write " + file.string(); return false; }
    out << json::write (json::Object { { "wuviStreams", 1 }, { "presets", std::move (list) } });
    return (bool) out;
}

std::string Quality::describe() const
{
    char b[96];
    std::snprintf (b, sizeof b, "%d \xC3\x97 %d, %d fps, %.1f Mbps", width, height, fps, videoKbps / 1000.0);
    std::string s = b;
    if (s.find (".0 Mbps") != std::string::npos) s.replace (s.find (".0 Mbps"), 7, " Mbps");
    return s;
}

// The platforms' recommendations (H.264): YouTube up to 4K; Twitch up to 1080p, 6 Mbps; another server like YouTube
// but up to 1080p (the safe size for an unknown server)
Quality autoQuality (Service s, int shotW, int shotH, int fps, int videoKbps)
{
    Quality q;
    q.fps = std::clamp (fps, 1, 60);
    const int maxLong = s == Service::youtube ? 3840 : 1920, maxShort = s == Service::youtube ? 2160 : 1080;
    const bool portrait = shotH > shotW;
    const int longSide = std::max (shotW, shotH), shortSide = std::min (shotW, shotH);
    const double k = std::min ({ 1.0, (double) maxLong / std::max (1, longSide), (double) maxShort / std::max (1, shortSide) });
    int lw = (int) std::lround (longSide * k) & ~1, sw = (int) std::lround (shortSide * k) & ~1;
    q.width = std::max (2, portrait ? sw : lw);
    q.height = std::max (2, portrait ? lw : sw);
    const int lines = std::min (q.width, q.height);
    const bool high = q.fps > 30;
    int kbps;
    if (lines <= 480) kbps = high ? 2500 : 1500;
    else if (lines <= 720) kbps = high ? 6000 : 4000;
    else if (lines <= 1080) kbps = high ? 9000 : 6000;
    else if (lines <= 1440) kbps = high ? 18000 : 13000;
    else kbps = high ? 30000 : 20000;
    if (s == Service::twitch) kbps = std::min (kbps, lines <= 720 ? (high ? 4500 : 3000) : (high ? 6000 : 4500));
    q.videoKbps = videoKbps > 0 ? videoKbps : kbps;
    q.audioKbps = 160;
    return q;
}

bool parseUrl (const std::string& in, Url& u)
{
    std::string s = in;
    while (! s.empty() && (s.back() == '/' || s.back() == ' ')) s.pop_back();
    while (! s.empty() && s.front() == ' ') s.erase (s.begin());
    std::string rest;
    if (s.rfind ("rtmps://", 0) == 0) { u.tls = true; u.port = 443; rest = s.substr (8); }
    else if (s.rfind ("rtmp://", 0) == 0) { u.tls = false; u.port = 1935; rest = s.substr (7); }
    else return false;
    const auto slash = rest.find ('/');
    std::string hostPort = slash == std::string::npos ? rest : rest.substr (0, slash);
    u.app = slash == std::string::npos ? std::string() : rest.substr (slash + 1);
    if (const auto colon = hostPort.rfind (':'); colon != std::string::npos)
    {
        try { u.port = std::stoi (hostPort.substr (colon + 1)); } catch (...) { return false; }
        hostPort = hostPort.substr (0, colon);
    }
    u.host = hostPort;
    u.tcUrl = s;
    return ! u.host.empty() && ! u.app.empty() && u.port > 0 && u.port < 65536;
}
} // namespace wuvi::streaming
