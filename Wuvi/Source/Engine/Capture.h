#pragma once
// The engine's captures (macOS): each running picture source keeps its latest frame (a CVPixelBuffer) for the
// compositor to take; each running sound source writes into an AudioRing. Shared by every shot that uses them.
#include "Core/Windows.h"
#include "AudioRing.h"
#include "Engine.h"
#include <CoreVideo/CoreVideo.h>
#include <memory>
#include <algorithm>
#include <array>
#include <mutex>
#include <string>
#include <utility>

namespace wuvi
{
// A retained CVPixelBuffer (released when the last copy goes)
class Frame
{
public:
    Frame() = default;
    static Frame retain (CVPixelBufferRef p) { if (p != nullptr) CVPixelBufferRetain (p); return Frame (p); }
    static Frame adopt (CVPixelBufferRef p) { return Frame (p); }   // takes over a reference the caller owns
    Frame (const Frame& o) : time (o.time), pb (o.pb) { if (pb != nullptr) CVPixelBufferRetain (pb); }
    Frame (Frame&& o) noexcept : time (o.time), pb (std::exchange (o.pb, nullptr)) {}
    Frame& operator= (Frame o) noexcept { std::swap (pb, o.pb); std::swap (time, o.time); return *this; }
    ~Frame() { if (pb != nullptr) CVPixelBufferRelease (pb); }
    CVPixelBufferRef get() const { return pb; }
    explicit operator bool() const { return pb != nullptr; }
    int width() const { return pb != nullptr ? (int) CVPixelBufferGetWidth (pb) : 0; }
    int height() const { return pb != nullptr ? (int) CVPixelBufferGetHeight (pb) : 0; }
    double time = 0;   // when it was captured (host seconds, hostNow's clock); 0: not known
private:
    explicit Frame (CVPixelBufferRef p) : pb (p) {}
    CVPixelBufferRef pb = nullptr;
};

// The latest frames of a capture, written on its thread, read on the render thread. Keeps `keep` of them (1..6): a
// camera a few (the render picks the one due); a screen capture only the latest: its pictures are lent from a pool
// of 6 that ScreenCaptureKit reuses, and holding them all stalled the capture (the owner's frozen window, 2026-12-13).
class FrameSlot
{
public:
    explicit FrameSlot (size_t keepFrames = 1) : keep (std::clamp<size_t> (keepFrames, 1, 6)) {}
    void set (Frame f)
    {
        std::lock_guard l (lock);
        recent[next] = std::move (f);
        next = (next + 1) % keep;
    }
    Frame get() const
    {
        std::lock_guard l (lock);
        return recent[(next + keep - 1) % keep];
    }
    // The newest frame captured at or before `host` (the oldest held if none is that old)
    Frame at (double host) const
    {
        std::lock_guard l (lock);
        const Frame* best = nullptr;
        const Frame* oldest = nullptr;
        for (const auto& f : recent)
        {
            if (! f) continue;
            if (oldest == nullptr || f.time < oldest->time) oldest = &f;
            if (f.time <= host && (best == nullptr || f.time > best->time)) best = &f;
        }
        return best != nullptr ? *best : oldest != nullptr ? *oldest : Frame();
    }
private:
    mutable std::mutex lock;
    std::array<Frame, 6> recent;
    size_t keep = 1, next = 0;
};

class VideoCapture
{
public:
    virtual ~VideoCapture() = default;
    virtual Frame latest() = 0;
    // A screen capture: when it last sent a new picture (host seconds; macOS sends one only when the window changes),
    // or when it started; -1: not a screen capture
    virtual double lastNewPicture() const { return -1; }
    // The frame due at a host time (a camera keeps its last few frames; others give the latest)
    virtual Frame at (double host) { (void) host; return latest(); }
    virtual bool keepsHistory() const { return false; }   // (at() picks among its last frames: a camera)
    virtual std::string problem() const = 0;   // empty when running
};

// ---- displays, apps, windows (ScreenCaptureKit) ----
namespace screen
{
std::vector<Choice> displays();
std::vector<Choice> apps();
std::vector<Choice> windows();
std::vector<windows::Info> windowList();   // every app's windows but Wuvi's, on the screen or not (quick: a few ms)
// kind: display / app / window; device: the display id / app bundle id / window id
std::unique_ptr<VideoCapture> makeVideo (VideoKind, const std::string& device, int fps, bool showCursor);
// Wuvi's own window as a source (device "self"): the part of it (content points, from the top-left) shown as a still
void setOwnHole (double x, double y, double w, double h, double contentW, double contentH);
// ...and Wuvi's layer dialog over it (w, h 0: closed), left out: that part taken from the frame before it showed
void setOwnCover (double x, double y, double w, double h, double contentW, double contentH);
// A still of Wuvi's window now, for the next new still of the same hole; `done` on the main thread (within 0.4 s)
void snapOwnWindow (std::function<void()> done);
// The system's sound (bundleId empty) or one app's, into a stereo ring at `sampleRate`
class AudioCapture
{
public:
    virtual ~AudioCapture() = default;
    virtual std::shared_ptr<AudioRing> ring() = 0;
    virtual std::string problem() const = 0;
};
std::unique_ptr<AudioCapture> makeAudio (const std::string& bundleId, int sampleRate);
Permission permission();
void requestPermission();
void openPrivacySettings (PrivacyPane);
} // namespace screen

// ---- cameras (eacp) ----
namespace cameras
{
std::vector<Choice> list();
std::vector<double> rates (const std::string& id);
// `width` x `height`: the mode chosen (0 x 0: Auto, see autoMode)
std::unique_ptr<VideoCapture> make (const std::string& id, int fps, int width = 0, int height = 0);
// Its picture sizes (each once, its fastest rate; largest first, up to 4K), and the one Auto takes at `fps`
std::vector<CameraMode> modes (const std::string& id);
std::pair<int, int> autoMode (const std::string& id, int fps);
Permission permission();
Permission microphonePermission();
void requestAccess (std::function<void()> done);
} // namespace cameras

// ---- generated sources: a test pattern, a test tone (the tests, snapshots) ----
namespace testsources
{
// device: "WxH" (default 1280x720); "grey:<ms>": one orange, its frames <ms> late (Disco's timing test); or
// "flash:<ms>": a dark picture that turns white for the first 100 ms of every
// host-clock second, its frames delivered <ms> late but stamped with when they were "captured" (the sync tests)
std::unique_ptr<VideoCapture> makePattern (const std::string& device);
// A sine (device: its frequency in Hz, default 440) at -12 dBFS, mono, written in real time; or (device
// "noise:<ms>") bursts of noise that are the same for every such source, delayed by <ms>: two "microphones" hearing
// one sound with different delays (the alignment tests); or "click": noise during the first 100 ms of every
// host-clock second (with a "flash" pattern: a picture and a sound that happen together)
class Tone
{
public:
    Tone (const std::string& device, int sampleRate);
    ~Tone();
    std::shared_ptr<AudioRing> ring() { return out; }
private:
    std::shared_ptr<AudioRing> out;
    struct Runner;
    std::unique_ptr<Runner> runner;
};
} // namespace testsources
// ---- text elements (TextSources.mm) ----
namespace text
{
// The text's natural size (shot pixels at the sizes it was written in)
std::pair<int, int> measure (const std::string& rtf, const std::string& family);
// No letters (only spaces / new lines): drawn as nothing, sized as its hint
bool isEmpty (const std::string& rtf);
// Its picture at w x h (transparent around the letters)
// (background: "" none, else "#RRGGBB[AA]": a rounded rectangle filling the whole picture, behind the letters)
std::unique_ptr<VideoCapture> make (const std::string& rtf, const std::string& family, const std::string& background, int w, int h);
} // namespace text
} // namespace wuvi
