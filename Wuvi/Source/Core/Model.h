#pragma once
// Wuvi's project: shots, each with its video sources (each a layer in the shot's picture), and the project's audio
// sources with their mixer channels and the Master (since 0.3.0 the sound is the whole project's, the same in every
// shot; the owner, 2026-12-15).
// Plain data, no platform: the engine and the window read and change it.
//
// A project is one or more shots. Each shot has its own size (pixels) and is active or not; when recording, every
// active shot writes its own file. A video source is a display, one app, one window, a camera (or a test pattern,
// for the tests); its layer says where it sits in the shot (x, y, width, height in the shot's pixels, rotated in
// quarter turns, cropped). An audio source is an input of an audio interface, the Mac's own sound (system audio),
// one app's sound, or a test tone. List order is drawing order: the first video source is at the bottom.
#include <optional>
#include <string>
#include <vector>

namespace wuvi
{
enum class VideoKind { display, app, window, camera, testPattern, text };
enum class AudioKind { input, system, app, testTone };
enum class Container { mov, mp4 };
enum class VideoCodec { h264, hevc, prores422 };
enum class AudioCodec { pcm24, aac };

// Pixels taken off each edge of the source's own picture (before rotation)
struct Crop
{
    int top = 0, bottom = 0, left = 0, right = 0;
    bool any() const { return top > 0 || bottom > 0 || left > 0 || right > 0; }
    bool operator== (const Crop&) const = default;
};

// Where a video source sits in its shot: the box (shot pixels, top-left origin) that the cropped, rotated picture
// fills. Its width / height always have the picture's aspect ratio (Geometry keeps it so).
struct Layer
{
    double x = 0, y = 0, w = 0, h = 0;
    int rotation = 0;           // clockwise: 0, 90, 180 or 270
    Crop crop;
    bool visible = true;
    // Zoom into the (cropped) picture's middle, 1 to 2 (the layer dialog's Zoom, 100-200 %): the box stays the same,
    // its picture comes from the middle 1/zoom of the crop (the owner, 2026-12-15)
    double zoom = 1;
    // Muted by a layout that shows one picture only ("Screen only", "Camera only": the owner, 2026-12-29), not by the
    // user: the next layout shows it again. Means nothing while it's visible.
    bool mutedByLayout = false;
    // The user's own mute (an M, a number key, the layer dialog's Hide)
    void setMuted (bool m) { visible = ! m; mutedByLayout = false; }
    bool operator== (const Layer&) const = default;
};

struct VideoSource
{
    std::string id;             // unique in the project ("v12")
    std::string name;           // as the user sees it ("Camera 1")
    VideoKind kind = VideoKind::display;
    std::string device;         // what to capture: a display's id, a camera's unique id, a window's id, an app's bundle id
    std::string deviceName;     // its name, as shown ("Studio Display", "FaceTime HD Camera")
    int nativeW = 0, nativeH = 0;   // the source's own picture (pixels); 0 = not known yet
    bool showCursor = true;     // displays, apps, windows
    // Sync: the picture's extra delay beyond what its capture times say (ms). A camera: how much later its picture
    // is than its OWN microphone (Measure: claps); at Record the picture also follows that microphone's alignment
    // with the other inputs (the owner's logic, 2026-12-13). Positive: the picture is moved earlier.
    double delayMs = 0.0;
    // A text element (the owner, 2026-12-13: + Text): its rich text (RTF: bold, italic and size per character; the
    // sizes are in shot pixels at the layer's natural size) and the one font family the whole element uses.
    // nativeW / nativeH: the text's own size at that scale (the layer scales it, keeping its shape).
    std::string richText;
    std::string font;
    // its background (the owner, 2026-12-13): "" = none (transparent), else "#RRGGBB" / "#RRGGBBAA": a rounded
    // rectangle filling the text's whole box, behind the letters
    std::string textBackground;
    // Sharpening after the picture is made smaller (the owner, 2026-12-17: scaling down softens it): 0..1, or -1 =
    // Auto (by kind: see sharpnessOf). Never on texts, never on a picture shown at its own size or larger.
    double sharpness = -1;
    // A camera's mode (the owner, 2026-12-17: chosen in its Edit dialog): its picture size; 0 x 0 = Auto (16:9 first,
    // then the most pixels up to 4K that keep up with the frame rate)
    int modeW = 0, modeH = 0;
    // A window: what it looked like when last seen (its app's bundle id, title, size in points), to find it again when
    // it's closed and opened, or its app or Wuvi restarts (Core/Windows; the owner, 2026-12-21). Empty: not seen yet
    std::string windowApp, windowTitle;
    int windowW = 0, windowH = 0;
    Layer layer;
};

// A picture's sharpness as set (its Auto default when it's Auto): cameras 0.3 (soft detail, noise kept down),
// screens / apps / windows 0.5 (letters and lines); texts 0
double sharpnessOf (const VideoSource&);
// Looks, Match, Disco and Jazz are for cameras only (the owner, 2026-12-21), never a display, app, window or text (test
// patterns stand in for cameras; a sample picture standing in for a screen is a screen)
bool takesLook (const VideoSource&);
double autoSharpness (VideoKind);
// How strongly to sharpen it when it's drawn at `scale` of its own pixels (0..1 times its sharpness): none at 97 % and
// up (its own size, or larger), growing to full by 67 % (a third smaller)
double sharpenStrength (const VideoSource&, double scale);

// Colours as "#RRGGBB" or "#RRGGBBAA" (0..1 each): nothing if it isn't one
struct Rgba { double r = 1, g = 1, b = 1, a = 1; };
std::optional<Rgba> parseColour (const std::string&);
std::string toHex (const Rgba&);   // "#RRGGBB" (opaque) or "#RRGGBBAA"

// The text a new text element starts with: "Title", white, bold, centred, 120 px (RTF), in this font family
std::string defaultTitleRtf();
inline const char* defaultTitleFont() { return "Helvetica Neue"; }

// A mixer channel's processing (the big mixer; the owner, 2026-12-15), in the order the sound goes through it:
// the plug-ins, the EQ, the compressor, the limiter, then the pan (the Mix track, the source's own
// track and monitoring; a mono source in the centre is on both sides alike). The fader and mute stay on the source
// (gainDb, mute).
// One plug-in in a channel: an Audio Unit effect (instruments are never listed)
struct PluginSlot
{
    std::string id;             // unique in the project ("p9")
    std::string identifier;     // "AudioUnit:Effects/aufx,dely,appl"
    std::string name;           // as shown (its maker and name)
    std::string state;          // its own settings (base64 of the Audio Unit's ClassInfo), as last saved
    bool on = true;             // off: bypassed
    bool operator== (const PluginSlot&) const = default;
};

struct EqBand
{
    double db = 0, hz = 1000, q = 1;
    bool operator== (const EqBand&) const = default;
};

struct ChannelStrip
{
    // EQ: high-pass, low shelf, three bells, high shelf, low-pass
    bool eqOn = false;
    bool hpfOn = false, lpfOn = false;
    double hpfHz = 80, lpfHz = 16000;     // 16-2000 / 500-20000 Hz; 12 dB an octave
    EqBand low { 0, 100, 0.71 };          // shelf, 20-800 Hz
    EqBand bands[3] { { 0, 250, 1 }, { 0, 1000, 1 }, { 0, 4000, 1 } };   // 40-4000, 40-4000, 400-18000 Hz; Q 0.3-8
    EqBand high { 0, 8000, 0.71 };        // shelf, 1-20 kHz
    // compressor (soft knee, peak) and limiter (no delay)
    bool compOn = false;
    double threshold = -18, ratio = 3, attackMs = 10, releaseMs = 150, makeupDb = 0;
    bool limitOn = false;
    double ceilingDb = -1;                // -12..0
    double pan = 0;                       // -1 (left) .. 1 (right); a stereo channel: its balance
    std::vector<PluginSlot> plugins;
    bool operator== (const ChannelStrip&) const = default;
    bool flat() const { return ! eqOn && ! compOn && ! limitOn && plugins.empty(); }
};

// The Master (the owner, 2026-12-15): shapes the Mix track ("Tracks: Mix") and what monitoring plays, never the
// separate tracks
struct MasterBus
{
    ChannelStrip strip;
    double gainDb = 0.0;
    bool mute = false;
    bool mono = false;          // both sides summed (a mono check)
    bool operator== (const MasterBus&) const = default;
};

struct AudioSource
{
    std::string id;             // unique in the project ("a7")
    std::string name;           // "Mic"
    AudioKind kind = AudioKind::input;
    std::string device;         // an input: the audio device's name; app: the app's bundle id
    std::string deviceName;     // as shown
    int firstChannel = 0;       // an input: the first channel (0-based)
    int channels = 1;           // 1 (mono) or 2 (a stereo pair: firstChannel and the next)
    double gainDb = 0.0;        // the fader: the level written to its track
    bool mute = false;          // silent in its track
    bool solo = false;          // monitoring: only the soloed sources are heard
    double alignMs = 0.0;       // the delay last measured and taken out (0: none), for the source dialog
    ChannelStrip strip;         // its mixer channel's processing
};

struct Shot
{
    std::string id;             // "s3"
    std::string name;
    int width = 1920, height = 1080;
    bool active = true;
    std::vector<VideoSource> video;   // bottom first
    int arrangement = -1;             // the Auto Arrange layout last applied (not saved; -1: none)
    bool fill = false;                // the layouts' Fill (pictures cropped: the whole shot covered), else Fit
    int swaps = 0;                    // swaps made in the layout chosen now (not saved): cameras and screens take turns

    VideoSource* findVideo (const std::string& id);
    bool portrait() const { return height > width; }
};

// The app's general settings, for every shot
// The Look panel (the owner, 2026-12-15: global, every shot the same; was per shot until then). Camera colour
// (2026-12-13; Core/Look): automatic fixes, cameras matched, a look preset; cameras only
struct CameraLook
{
    bool lookOn = false;
    bool matchOn = false;   // Match (2026-12-14): a shot's cameras brought to its best-looking one (2+ cameras)
    // the knobs (2026-12-14), each -1..1, 0 = none; with Look on, after the preset
    double lookBrightness = 0, lookContrast = 0, lookHue = 0, lookSaturation = 0;
    // Disco / Jazz (2026-12-14): the cameras' brightness, contrast, hue and saturation jump to each shot's sound - at
    // each attack (Disco) or every second one (Jazz), attacks at least 120 ms apart
    std::string beat = "off";   // "off", "disco", "jazz"
    std::string look = "natural";
    // the second column of knobs (the owner, 2026-12-21): the tone curve, each -1..1, 0 = none (look::Adjust)
    double lookHighlights = 0, lookMidtones = 0, lookShadows = 0, lookBlacks = 0;
};

struct GeneralSettings
{
    Container container = Container::mov;
    VideoCodec codec = VideoCodec::h264;
    AudioCodec audio = AudioCodec::pcm24;
    int fps = 30;
    std::string folder;         // where recordings go (empty: ~/Movies/Wuvi)
    int videoMbps = 0;          // 0: chosen from the size and rate
    int sampleRate = 48000;
    // Monitoring: the shown shot's sources, mixed (faders, mutes, solos) to an output device
    bool monitorOn = false;
    double monitorDb = 0.0;
    std::string monitorDevice;  // empty: the Mac's default output
    // Before recording: measure the delay between a shot's audio inputs hearing the same sound, and take it out
    bool alignAudio = true;
    // The files' sound (the owner, 2026-12-13; the top bar's "Tracks: Separate | Mix"): one track per audio source
    // (false), or one stereo track, the sources mixed by the mixer's faders and mutes (true; solo is for listening)
    bool mixdown = false;
    // The bottom bar's panels (the owner, 2026-12-15: the gaps between them are dragged): the Sources and Look
    // panels' widths (points); the mixer takes the rest
    double sourcesWidth = 330, lookWidth = 440;
    CameraLook cameraLook;
};

struct Project
{
    std::vector<Shot> shots;
    std::vector<AudioSource> audio;   // every shot records these, one track each (track order)
    MasterBus master;
    GeneralSettings settings;
    int nextId = 1;

    // A new shot's, source's or plug-in slot's id ("s14", "v15" ...): never changed, never given again in the project
    // (nextId is saved), and the only thing they are referred to by - never a name, never a place in a list (the
    // owner, 2026-12-21). Two projects do share ids: Engine::forgetProject before showing another one.
    std::string newId (char prefix);
    Shot* findShot (const std::string& id);
    const Shot* findShot (const std::string& id) const;
    std::vector<Shot*> activeShots();
    int activeCount() const;
    // a shot named "Shot 3" (the first free number), 1920 x 1080, active
    Shot& addShot (std::string name = {}, int width = 1920, int height = 1080);
    void removeShot (const std::string& id);
    AudioSource* findAudio (const std::string& id);
    const AudioSource* findAudio (const std::string& id) const;
    // a plug-in slot anywhere (a channel's or the Master's)
    PluginSlot* findPlugin (const std::string& id);
    // the next free name with this stem in the shot: "Camera 1", "Camera 2" ...
    static std::string freeName (const Shot&, const std::string& stem);
    // the same among the project's audio sources: "Mic 1", "Mic 2" ...
    std::string freeAudioName (const std::string& stem) const;
};

// ---- names (for menus, the project file) ----
std::string toString (VideoKind);
std::string toString (AudioKind);
std::string toString (Container);
std::string toString (VideoCodec);
std::string toString (AudioCodec);
std::optional<VideoKind> videoKindFrom (const std::string&);
std::optional<AudioKind> audioKindFrom (const std::string&);
std::optional<Container> containerFrom (const std::string&);
std::optional<VideoCodec> videoCodecFrom (const std::string&);
std::optional<AudioCodec> audioCodecFrom (const std::string&);

std::string extensionOf (Container);                 // "mov" / "mp4"
std::string describe (VideoCodec);                   // "H.264", "HEVC", "ProRes 422"
std::string describe (AudioCodec);                   // "PCM 48k · 24-bit", "AAC 256 kbps"
// What a format can hold. MP4 takes no ProRes and no PCM (AAC instead).
bool fits (Container, VideoCodec);
bool fits (Container, AudioCodec);
// The audio codec actually written (PCM in an MP4 becomes AAC)
AudioCodec effectiveAudio (const GeneralSettings&);
VideoCodec effectiveVideo (const GeneralSettings&);
// The owner's rule (2026-12-13): a format that holds several audio tracks gets one track per audio source and no mix;
// a format with one audio track gets the mix only. MOV and MP4 both hold several.
bool holdsSeveralAudioTracks (Container);
} // namespace wuvi
