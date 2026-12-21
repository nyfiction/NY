#include "Model.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace wuvi
{
VideoSource* Shot::findVideo (const std::string& vid)
{
    for (auto& v : video) if (v.id == vid) return &v;
    return nullptr;
}

AudioSource* Project::findAudio (const std::string& aid)
{
    for (auto& a : audio) if (a.id == aid) return &a;
    return nullptr;
}

const AudioSource* Project::findAudio (const std::string& aid) const
{
    for (auto& a : audio) if (a.id == aid) return &a;
    return nullptr;
}

PluginSlot* Project::findPlugin (const std::string& pid)
{
    for (auto& p : master.strip.plugins) if (p.id == pid) return &p;
    for (auto& a : audio)
        for (auto& p : a.strip.plugins) if (p.id == pid) return &p;
    return nullptr;
}

std::string Project::freeAudioName (const std::string& stem) const
{
    for (int n = 1;; ++n)
    {
        const auto name = stem + " " + std::to_string (n);
        if (std::none_of (audio.begin(), audio.end(), [&] (const auto& a) { return a.name == name; })) return name;
    }
}

bool takesLook (const VideoSource& v)
{
    if (v.kind == VideoKind::testPattern) return v.device.rfind ("picture:screen|", 0) != 0;
    return v.kind == VideoKind::camera;
}

double autoSharpness (VideoKind k)
{
    switch (k)
    {
        case VideoKind::camera: case VideoKind::testPattern: return 0.3;
        case VideoKind::display: case VideoKind::app: case VideoKind::window: return 0.5;
        case VideoKind::text: return 0.0;
    }
    return 0.0;
}

double sharpnessOf (const VideoSource& v)
{
    if (v.kind == VideoKind::text) return 0.0;
    return v.sharpness < 0 ? autoSharpness (v.kind) : std::clamp (v.sharpness, 0.0, 1.0);
}

double sharpenStrength (const VideoSource& v, double scale)
{
    if (scale >= 0.97 || scale <= 0) return 0.0;
    const double shrink = 1.0 / scale - 1.0;   // 0.03 at 97 %, 0.5 at 67 %
    return sharpnessOf (v) * std::clamp ((shrink - 0.03) / 0.47, 0.0, 1.0);
}

std::string Project::newId (char prefix)
{
    return std::string (1, prefix) + std::to_string (nextId++);
}

Shot* Project::findShot (const std::string& sid)
{
    for (auto& s : shots) if (s.id == sid) return &s;
    return nullptr;
}

const Shot* Project::findShot (const std::string& sid) const
{
    for (auto& s : shots) if (s.id == sid) return &s;
    return nullptr;
}

std::vector<Shot*> Project::activeShots()
{
    std::vector<Shot*> out;
    for (auto& s : shots) if (s.active) out.push_back (&s);
    return out;
}

int Project::activeCount() const
{
    return (int) std::count_if (shots.begin(), shots.end(), [] (const Shot& s) { return s.active; });
}

Shot& Project::addShot (std::string name, int width, int height)
{
    if (name.empty())
        for (int n = 1;; ++n)
        {
            name = "Shot " + std::to_string (n);
            if (std::none_of (shots.begin(), shots.end(), [&] (const Shot& s) { return s.name == name; })) break;
        }
    Shot s;
    s.id = newId ('s');
    s.name = std::move (name);
    s.width = std::max (16, width);
    s.height = std::max (16, height);
    shots.push_back (std::move (s));
    return shots.back();
}

void Project::removeShot (const std::string& sid)
{
    std::erase_if (shots, [&] (const Shot& s) { return s.id == sid; });
}

std::string Project::freeName (const Shot& shot, const std::string& stem)
{
    for (int n = 1;; ++n)
    {
        const auto name = stem + " " + std::to_string (n);
        const bool taken = std::any_of (shot.video.begin(), shot.video.end(), [&] (const auto& v) { return v.name == name; });
        if (! taken) return name;
    }
}

// ------------------------------------------------------------------------------------------ names
namespace
{
template <typename E, size_t N>
std::optional<E> lookup (const std::string& s, const std::pair<E, const char*> (&table)[N])
{
    for (auto& [e, name] : table) if (s == name) return e;
    return std::nullopt;
}
template <typename E, size_t N>
std::string name (E e, const std::pair<E, const char*> (&table)[N])
{
    for (auto& [v, n] : table) if (v == e) return n;
    return {};
}
const std::pair<VideoKind, const char*> videoKinds[] = { { VideoKind::display, "display" }, { VideoKind::app, "app" },
    { VideoKind::window, "window" }, { VideoKind::camera, "camera" }, { VideoKind::testPattern, "testPattern" }, { VideoKind::text, "text" } };
const std::pair<AudioKind, const char*> audioKinds[] = { { AudioKind::input, "input" }, { AudioKind::system, "system" },
    { AudioKind::app, "app" }, { AudioKind::testTone, "testTone" } };
const std::pair<Container, const char*> containers[] = { { Container::mov, "mov" }, { Container::mp4, "mp4" } };
const std::pair<VideoCodec, const char*> videoCodecs[] = { { VideoCodec::h264, "h264" }, { VideoCodec::hevc, "hevc" },
    { VideoCodec::prores422, "prores422" } };
const std::pair<AudioCodec, const char*> audioCodecs[] = { { AudioCodec::pcm24, "pcm24" }, { AudioCodec::aac, "aac" } };
} // namespace

std::string toString (VideoKind k) { return name (k, videoKinds); }
std::string toString (AudioKind k) { return name (k, audioKinds); }
std::string toString (Container k) { return name (k, containers); }
std::string toString (VideoCodec k) { return name (k, videoCodecs); }
std::string toString (AudioCodec k) { return name (k, audioCodecs); }
std::optional<VideoKind> videoKindFrom (const std::string& s) { return lookup (s, videoKinds); }
std::optional<AudioKind> audioKindFrom (const std::string& s) { return lookup (s, audioKinds); }
std::optional<Container> containerFrom (const std::string& s) { return lookup (s, containers); }
std::optional<VideoCodec> videoCodecFrom (const std::string& s) { return lookup (s, videoCodecs); }
std::optional<AudioCodec> audioCodecFrom (const std::string& s) { return lookup (s, audioCodecs); }

std::string extensionOf (Container c) { return c == Container::mp4 ? "mp4" : "mov"; }

std::string describe (VideoCodec c)
{
    switch (c)
    {
        case VideoCodec::h264: return "H.264";
        case VideoCodec::hevc: return "HEVC";
        case VideoCodec::prores422: return "ProRes 422";
    }
    return {};
}

std::string describe (AudioCodec c)
{
    return c == AudioCodec::pcm24 ? "PCM 48k \xC2\xB7 24-bit" : "AAC 256 kbps";
}

bool fits (Container c, VideoCodec v) { return c == Container::mov || v != VideoCodec::prores422; }
bool fits (Container c, AudioCodec a) { return c == Container::mov || a != AudioCodec::pcm24; }

AudioCodec effectiveAudio (const GeneralSettings& s) { return fits (s.container, s.audio) ? s.audio : AudioCodec::aac; }
VideoCodec effectiveVideo (const GeneralSettings& s) { return fits (s.container, s.codec) ? s.codec : VideoCodec::h264; }

bool holdsSeveralAudioTracks (Container) { return true; }

std::string defaultTitleRtf()
{
    // (RTF sizes are half-points: \fs240 = 120 px at the layer's natural size; white; bold; centred)
    return "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 HelveticaNeue;}}{\\colortbl;\\red255\\green255\\blue255;}"
           "\\pard\\qc\\f0\\fs240\\cf1\\b Title}";
}

std::optional<Rgba> parseColour (const std::string& text)
{
    std::string h = text;
    if (! h.empty() && h[0] == '#') h = h.substr (1);
    if (h.size() != 6 && h.size() != 8) return std::nullopt;
    for (char c : h) if (! std::isxdigit ((unsigned char) c)) return std::nullopt;
    auto byte = [&] (size_t i) { return std::stoi (h.substr (i, 2), nullptr, 16) / 255.0; };
    return Rgba { byte (0), byte (2), byte (4), h.size() == 8 ? byte (6) : 1.0 };
}

std::string toHex (const Rgba& c)
{
    auto b = [] (double v) { return std::clamp ((int) std::lround (v * 255), 0, 255); };
    char s[16];
    if (b (c.a) == 255) std::snprintf (s, sizeof s, "#%02X%02X%02X", b (c.r), b (c.g), b (c.b));
    else std::snprintf (s, sizeof s, "#%02X%02X%02X%02X", b (c.r), b (c.g), b (c.b), b (c.a));
    return s;
}
} // namespace wuvi
