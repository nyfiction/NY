#pragma once
// Live streaming (the owner, 2026-12-18): one shot at a time, sent over RTMP to a platform. A preset is what the user
// keeps: its platform (YouTube, Twitch, or another RTMP server) and, for "other", the server's address. Everything
// else Wuvi works out: the server of a known platform, the picture's size (the shot's, made smaller to what the
// platform takes), the frame rate (the project's), the bitrates (the platform's own recommendations for that size and
// rate), a key frame every 2 s, AAC sound at 48 kHz stereo (the project's Mix, after the Master).
//
// The stream key is NOT in the preset (presets are a plain file): it's kept in the Mac's Keychain, by preset id.
#include "Json.h"
#include <filesystem>
#include <string>
#include <vector>

namespace wuvi::streaming
{
enum class Service { youtube, twitch, other };
std::string toString (Service);
Service serviceFrom (const std::string&);
std::string serviceName (Service);          // "YouTube", "Twitch", "Another RTMP server"
std::string defaultServer (Service);       // the RTMPS ingest address (other: "")
std::string keyPage (Service);             // where the platform shows its stream key (other: "")

struct Preset
{
    std::string id;             // "youtube", "twitch", or "p<number>" for the user's own
    std::string name;           // as shown in the dialog's menu
    Service service = Service::youtube;
    std::string server;         // other: its rtmp:// or rtmps:// address (a known platform: empty = its own)
    int videoKbps = 0;          // 0 = Auto (the platform's recommendation)
    std::string channel;        // for the chat: the channel's name, or a YouTube stream's link ("": asked when needed)
    bool operator== (const Preset&) const = default;
    std::string serverOrDefault() const { return server.empty() ? defaultServer (service) : server; }
};

// The two made for the owner: YouTube and Twitch (keys entered once, kept in the Keychain)
std::vector<Preset> builtInPresets();
std::vector<Preset> load (const std::filesystem::path&);   // the built-in ones when there's no file
bool save (const std::vector<Preset>&, const std::filesystem::path&, std::string& error);

// What the stream will be, worked out from the shot and the project
struct Quality
{
    int width = 0, height = 0;  // even; at most what the platform takes (its shape kept)
    int fps = 30;
    int videoKbps = 0, audioKbps = 160;
    std::string describe() const;   // "1920 × 1080, 30 fps, 6 Mbps"
};
Quality autoQuality (Service, int shotW, int shotH, int fps, int videoKbps = 0);

// rtmp[s]://host[:port]/app...: its parts (false if it isn't one)
struct Url
{
    bool tls = false;
    std::string host;
    int port = 1935;
    std::string app;            // the path after the host, without the leading /
    std::string tcUrl;          // the address as given, without a trailing /
};
bool parseUrl (const std::string&, Url&);

// The chat (the owner, 2026-12-18): where it is, from what the user typed: a YouTube channel (@name, its address), a
// YouTube stream (any of its links), a Twitch channel (its name or address)
struct ChatPlace
{
    enum class Kind { none, youtubeChannel, youtubeVideo, twitchChannel } kind = Kind::none;
    std::string id;             // "@name" or "channel/UC...", the video's id, the channel's name
    bool operator== (const ChatPlace&) const = default;
};
ChatPlace chatPlace (Service, const std::string& typed);
std::string chatAddress (const ChatPlace&, bool inBrowser = false);   // the chat's page (dark in Wuvi)
std::string channelLivePage (const ChatPlace&);                       // a YouTube channel's page of its live stream
std::string liveVideoId (const std::string& html);                    // that page's stream, if it's live now ("": none)
} // namespace wuvi::streaming
