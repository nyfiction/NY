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
        p.channel = pj["channel"].str();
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
                                       { "server", p.server }, { "videoKbps", p.videoKbps }, { "channel", p.channel } });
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

namespace
{
bool idChar (char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; }
std::string idAfter (const std::string& s, const std::string& mark)   // the id right after `mark` ("" if not there)
{
    const auto at = s.find (mark);
    if (at == std::string::npos) return {};
    auto end = at + mark.size();
    while (end < s.size() && idChar (s[end])) ++end;
    return s.substr (at + mark.size(), end - at - mark.size());
}
} // namespace

ChatPlace chatPlace (Service service, const std::string& typed)
{
    using Kind = ChatPlace::Kind;
    std::string t;
    for (char c : typed) if ((unsigned char) c > ' ') t += c;   // (no spaces in a name or a link)
    if (t.empty() || service == Service::other) return {};
    if (service == Service::twitch)
    {
        auto name = t.find ("twitch.tv/") != std::string::npos ? idAfter (t, t.find ("/popout/") != std::string::npos ? "/popout/" : "twitch.tv/") : t;
        if (! name.empty() && name[0] == '@') name.erase (0, 1);
        for (auto& c : name) { if (! idChar (c)) return {}; if (c >= 'A' && c <= 'Z') c = (char) (c + 32); }
        return name.empty() ? ChatPlace {} : ChatPlace { Kind::twitchChannel, name };
    }
    // a stream's link (the viewers' page, the short one, the live control room): its 11-character id
    if (t.find ("youtu") != std::string::npos)
        for (const char* mark : { "?v=", "&v=", "youtu.be/", "/live/", "/video/", "/embed/" })
            if (const auto id = idAfter (t, mark); id.size() == 11) return { Kind::youtubeVideo, id };
    if (const auto id = idAfter (t, "/channel/"); id.size() > 10) return { Kind::youtubeChannel, "channel/" + id };
    if (t.rfind ("UC", 0) == 0 && t.size() == 24) return { Kind::youtubeChannel, "channel/" + t };
    if (const auto at = t.find ('@'); at != std::string::npos) t = t.substr (at + 1);
    else if (t.find ('/') != std::string::npos) return {};
    t = t.substr (0, t.find_first_of ("/?#"));
    if (t.empty() || t.find_first_of ("\"<>\\&%") != std::string::npos) return {};
    return { Kind::youtubeChannel, "@" + t };
}

std::string chatAddress (const ChatPlace& p, bool inBrowser)
{
    if (p.kind == ChatPlace::Kind::youtubeVideo)
        return "https://www.youtube.com/live_chat?is_popout=1" + std::string (inBrowser ? "" : "&dark_theme=1") + "&v=" + p.id;
    if (p.kind == ChatPlace::Kind::twitchChannel)
        return "https://www.twitch.tv/popout/" + p.id + "/chat" + (inBrowser ? "" : "?darkpopout");
    return {};
}

std::string channelLivePage (const ChatPlace& p)
{
    if (p.kind != ChatPlace::Kind::youtubeChannel) return {};
    std::string out = "https://www.youtube.com/";   // (a name may be in any alphabet: percent-encoded)
    for (const char c : p.id)
    {
        if (idChar (c) || c == '@' || c == '/' || c == '.') { out += c; continue; }
        char b[8];
        std::snprintf (b, sizeof b, "%%%02X", (unsigned) (unsigned char) c);
        out += b;
    }
    return out + "/live";
}

std::string liveVideoId (const std::string& html)
{
    // (a channel that isn't live gives its own page, or a scheduled stream's: neither says "isLiveNow":true)
    if (html.find ("\"isLiveNow\":true") == std::string::npos) return {};
    const auto id = idAfter (html, "<link rel=\"canonical\" href=\"https://www.youtube.com/watch?v=");
    return id.size() == 11 ? id : std::string();
}
} // namespace wuvi::streaming
