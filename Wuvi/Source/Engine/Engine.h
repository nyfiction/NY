#pragma once
// The engine: everything that touches the machine. It follows the project (sync), runs the sources the shots need
// (each capture shared by every shot that uses it), draws each shot's picture at the frame rate, hands the window
// small pictures to show (previews), and records: one file per active shot, with one audio track per audio source
// (the owner's rule: a format holding several tracks gets no mix track).
//
// One interface, one implementation per platform: macOS today (Engine.mm: ScreenCaptureKit, eacp's cameras, Core
// Image, AVAssetWriter, makeasound); Windows later. Call it from the main thread.
#include "Core/Windows.h"
#include "Core/Look.h"
#include "Core/Model.h"
#include <eacp/Graphics/Image/Image.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fx { class Effect; }

namespace wuvi
{
// The Look panel's thumbnails (the owner, 2026-12-14): a small picture of a shot's main camera (the largest shown),
// after Match, and the light correction Natural would add (measured on that camera); the window applies each look
struct LookSource
{
    int width = 0, height = 0;
    std::vector<look::Rgb> pixels;   // row by row, top first
    look::ColourFix light;
};

// The Layout section's small pictures (the owner, 2026-12-29): one source's WHOLE picture, turned as its layer is (no
// crop, no zoom: the window shows the part each layout shows), a camera with the shot's look
struct SourcePicture
{
    eacp::Graphics::Image image;
    int rotation = 0;
};

// Something a source can capture, for the Add Source menus
struct Choice
{
    std::string id;            // what goes into the source's `device`
    std::string name;          // as shown
    std::string detail;        // "2560 × 1440", an app's name for a window ...
    int width = 0, height = 0; // pixels, when known
};

// A camera's picture size, for its Edit dialog
struct CameraMode
{
    int width = 0, height = 0;
    double maxRate = 0;   // the fastest frame rate it offers at that size
};

struct AudioDeviceChoice
{
    std::string name;
    std::vector<std::string> channels;   // its inputs' names ("In 1" ...)
};

enum class Permission { granted, denied, notAsked };
// The panes of System Settings > Privacy & Security that Wuvi needs
enum class PrivacyPane { screen, camera, microphone };

// A camera's picture delay, measured from claps (see measurePictureDelay)
struct PictureDelayResult
{
    bool found = false;
    double ms = 0;              // the picture arrives this much later than its timestamps say: its delayMs
    int claps = 0;              // claps heard and seen
    double spreadMs = 0;        // how much they disagreed (median absolute deviation)
    std::string reference;      // the audio source the claps were heard on
    std::string why;            // not found: why
    std::string details;        // per input: claps heard, how well the picture matched
};

struct RecordResult
{
    std::vector<std::filesystem::path> files;
    std::string error;          // empty: all written
    int droppedFrames = 0;
    // Measured during the take or at its end (the owner's choice C, 2026-12-13): inputs whose delay differs from what
    // the take used by more than half a frame; this take stays as it is, the next ones use the new delay. Empty: fine.
    std::string syncNote;
};

class Engine
{
public:
    static std::unique_ptr<Engine> create();
    virtual ~Engine() = default;

    // ---- what there is to capture ----
    virtual std::vector<Choice> displays() = 0;
    virtual std::vector<Choice> apps() = 0;           // running apps with windows (id = bundle id)
    virtual std::vector<Choice> windows() = 0;        // on-screen windows (id = window id)
    virtual std::vector<Choice> cameras() = 0;        // cameras, capture cards, iPhones (Continuity Camera)
    virtual std::vector<AudioDeviceChoice> audioInputs() = 0;
    // The Mac's default audio input, if it can be opened (empty: none)
    virtual std::string defaultAudioInput() = 0;
    // A camera's capture modes' fastest rates (for the frame-rate menu)
    virtual std::vector<double> cameraRates (const std::string& cameraId) = 0;
    // A camera's picture sizes (largest first), and the one Auto takes at the project's frame rate
    virtual std::vector<CameraMode> cameraModes (const std::string& cameraId) = 0;
    virtual std::pair<int, int> cameraAutoMode (const std::string& cameraId) = 0;

    // ---- permissions (macOS asks the user once each) ----
    virtual Permission screenPermission() = 0;
    // The first time: the system's prompt; after that (macOS asks only once): opens the Settings pane. A new grant
    // applies from Wuvi's next launch.
    virtual void requestScreenPermission() = 0;
    // System Settings, open at that pane (Wuvi listed in it with its switch)
    virtual void openPrivacySettings (PrivacyPane) = 0;
    virtual Permission cameraPermission() = 0;
    virtual Permission microphonePermission() = 0;
    // The system's prompts for what wasn't asked yet; what was refused before: its Settings pane opens
    virtual void requestCameraAndMicrophone (std::function<void()> done) = 0;

    // ---- following the project ----
    // After every change: the engine copies the project, starts the sources the active shots (and `shown`, the
    // shots on screen) need, stops the others.
    virtual void sync (const Project&, const std::set<std::string>& shown) = 0;
    // Before the first sync of ANOTHER project: everything kept by the ids of the one before (its plug-ins, learned
    // delays, Match, previews) is let go of, as both projects have an "s1", an "a2" ... Not while recording or streaming.
    virtual void forgetProject() = 0;
    // The previews' size (the longest side, pixels) for a shot on screen
    virtual void setPreviewSize (const std::string& shotId, int longestSide) = 0;
    // Match being worked out (just turned on, or the cameras changed: about a second; the Look panel shows it)
    virtual bool matching() const = 0;
    // The latest preview of a shot, if newer than `sequence` (which is updated); straight RGBA
    virtual bool takePreview (const std::string& shotId, eacp::Graphics::Image& out, std::uint64_t& sequence) = 0;
    // The latest LookSource of a shot on screen with a camera, if newer than `sequence` (which is updated)
    virtual bool takeLookSource (const std::string& shotId, LookSource& out, std::uint64_t& sequence) = 0;
    // The latest small picture of one picture source, for the Layout section, if newer than `sequence` (which is updated)
    virtual bool takeSourcePicture (const std::string& sourceId, SourcePicture& out, std::uint64_t& sequence) = 0;
    // A video source's picture size as it really arrives (for its layer's aspect), once known
    virtual std::optional<std::pair<int, int>> frameSize (const VideoSource&) = 0;
    // An audio source's peak (0..1, after its channel and its fader) since the last call
    virtual float takePeak (const AudioSource&) = 0;
    // The Master's peak (0..1, after its chain and fader) since the last call: while monitoring, or recording a Mix
    virtual float takeMasterPeak() = 0;
    // A channel's compressor / limiter gain reduction since the last call (dB, <= 0); "master": the Master's
    virtual float takeReductionDb (const std::string& channelId) = 0;
    // What a channel's compressor hears now (dBFS; -120: off or silent); "master": the Master's
    virtual float compressorInputDb (const std::string& channelId) = 0;
    // The project's mix over the last `seconds` (the owner, 2026-12-15: the mixer's waveform): its audio sources after
    // their channels, at their faders, muted ones left out; each of `columns` columns' lowest and highest sample
    // (-1..1, oldest first). False: no sound running
    virtual bool mixWave (double seconds, int columns, std::vector<float>& low, std::vector<float>& high) = 0;
    // ---- the mixer's plug-ins (0.3.0) ----
    // A plug-in slot's loaded Audio Unit (null: not loaded, or it couldn't load: problem (slotId) says why); its
    // settings now (to keep in the project)
    virtual fx::Effect* plugin (const std::string& slotId) = 0;
    virtual std::string pluginState (const std::string& slotId) = 0;
    // A channel's newest `count` samples (its two sides averaged), after its chain; "master": what monitoring plays
    // (after the Master, before the volume), or with monitoring off the mix before the Master. False: no sound.
    virtual bool channelSamples (const std::string& channelId, int count, std::vector<float>& out, double& rate) = 0;
    // A source that can't run (no permission, unplugged ...): why. Empty when fine.
    virtual std::string problem (const std::string& sourceId) = 0;
    // A window or app source: seconds since its last new picture (macOS sends one only when it changes on screen; an
    // app may stop drawing a window that's covered); -1 for other sources or not running
    virtual double secondsWithoutPicture (const std::string& sourceId) = 0;
    // Windows and apps closed and opened again (MainComponent::findWindows): every app's windows now; and a capture
    // (a picture source's, or an app's sound by its bundle id) made anew at the next sync
    virtual std::vector<windows::Info> windowList() = 0;
    virtual void renewCapture (const std::string& sourceId) = 0;
    virtual void renewAppSound (const std::string& bundleId) = 0;

    // Wuvi's own window as a Window source ("self"; the owner, 2026-12-15): the part of the window (content points,
    // from its top-left; the window's content size) that its picture shows as a still, else it would show itself
    virtual void setOwnWindowHole (float x, float y, float w, float h, float contentW, float contentH) = 0;
    // ...and where Wuvi's layer dialog is over the window (w, h 0: closed): that window's recording leaves it out
    virtual void setOwnWindowCover (float x, float y, float w, float h, float contentW, float contentH) = 0;
    // ...and a still of the window taken now, before a dialog covers it (the next "self" still is cut from it);
    // `done` on the main thread once it's taken (at most 0.4 s)
    virtual void snapOwnWindow (std::function<void()> done) = 0;

    // ---- text elements ----
    // A text's natural size (shot pixels at its own font sizes): its layer's shape
    virtual std::pair<int, int> textSize (const std::string& rtf, const std::string& font) = 0;
    virtual bool textIsEmpty (const std::string& rtf) = 0;

    // ---- a camera's picture delay ----
    // Watches the camera (a video source of a shot on screen) for `seconds` while the user claps in front of it, hears
    // the claps on the shot's audio input (another device's than the camera's own microphone, if there is one), and
    // finds how late the picture is. `done` runs on the main thread.
    virtual void measurePictureDelay (const std::string& shotId, const std::string& videoId, double seconds,
                                      std::function<void (PictureDelayResult)> done) = 0;

    // ---- monitoring (the shot shown: its sources mixed by their faders, mutes, solos; settings.monitorOn) ----
    virtual void setMonitorShot (const std::string& shotId) = 0;
    virtual std::vector<std::string> outputDevices() = 0;
    virtual float takeMonitorPeak() = 0;
    virtual std::string monitorProblem() const = 0;

    // ---- live streaming (the owner, 2026-12-18): one shot, over RTMP ----
    struct StreamSettings
    {
        std::string shotId;
        std::string url, key;                 // the server's address and the stream key
        int width = 1920, height = 1080, fps = 30, videoKbps = 6000, audioKbps = 160;
    };
    struct StreamStatus
    {
        enum class State { off, connecting, live, reconnecting, failed } state = State::off;
        std::string message;                  // failed / reconnecting: why
        double seconds = 0;                   // live for
        double kbps = 0;                      // sent, the last few seconds
        int dropped = 0;                      // pictures left out because the upload couldn't keep up
    };
    // Starts connecting (false and `error` at once if it can't even begin); streamStatus follows it
    virtual bool startStreaming (const StreamSettings&, std::string& error) = 0;
    virtual void stopStreaming() = 0;
    virtual StreamStatus streamStatus() = 0;

    // ---- recording ----
    // Every active shot into its own file in the recordings folder `base` (created): one shot, its file there with the
    // date and time in its name; several, a take folder (naming::takeFiles). False and `error` if it can't start.
    virtual bool startRecording (const std::filesystem::path& base, std::string& error) = 0;
    // A screenshot of a shot being drawn (the one shown): its picture at the shot's own size, as the file would have
    // it, written as a PNG to `file` at the next picture; `done` (main thread): true, or false and why
    virtual void takeScreenshot (const std::string& shotId, const std::filesystem::path& file,
                                 std::function<void (bool, std::string)> done) = 0;
    // Where the last recording went: its take folder, or its lone file (empty: none yet)
    virtual std::filesystem::path lastTake() const = 0;
    // Stops; `done` runs on the main thread once every file is complete
    virtual void stopRecording (std::function<void (RecordResult)> done) = 0;
    virtual bool isRecording() const = 0;
    // The delays measured and taken out at the last Record (audio source id -> ms; a source not listed: not
    // measured: alone on its shot, no clear common sound, or not an input)
    virtual std::map<std::string, double> alignment() const = 0;
    // The delays found while not recording (every 2 s, on the inputs' last 3 s, when they hear something in common):
    // audio source id -> ms later than its shot's earliest input. The app keeps them in the project (alignMs).
    virtual std::map<std::string, double> learnedAlignment() const = 0;
    virtual double recordedSeconds() const = 0;
};
} // namespace wuvi
