// The macOS engine. Threads:
//   main      sync() works out which captures the shots need, starts / stops them, and hands the render thread a
//             fresh copy of the shots; starts and stops recording.
//   render    a timer at the frame rate: each shot's picture (Compositor) into its file while recording, and the
//             previews of the shots on screen (smaller, at most every other tick for the gallery).
//   drain     every 20 ms while recording: the new samples of each audio source into its track.
//   channels  every 5 ms: each audio source through its mixer channel (plug-ins, EQ, compressor, limiter) into its
//             channel's ring (0.3.0), which the files, monitoring and the meters read.
//   captures  each capture's own thread or queue: frames into a FrameSlot, sound into an AudioRing.
#include "AudioSources.h"
#include "AudioUnits.h"
#include "Capture.h"
#include "Channels.h"
#include "Rtmp.h"
#include "StreamEncoder.h"
#include "Core/Streaming.h"
#include "Compositor.h"
#include "Engine.h"
#include "ShotWriter.h"
#include "Core/Geometry.h"
#include "Core/Naming.h"
#include "Core/Align.h"
#include <AudioInputsMS/Recorder.h>
#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#include <array>
#include <chrono>
#include <fstream>
#include <cmath>
#include <limits>
#include <deque>
#include <map>
#include <mutex>

namespace wuvi
{
namespace
{
using Clock = std::chrono::steady_clock;

std::string videoKey (const VideoSource& v, int fps)
{
    switch (v.kind)
    {
        case VideoKind::camera: return "camera|" + v.device + "|" + std::to_string (fps) + "|" + std::to_string (v.modeW) + "x" + std::to_string (v.modeH);
        case VideoKind::testPattern: return "pattern|" + v.device;
        case VideoKind::text:
            // drawn at the size it's shown (sharp at any size): a new picture when the text or the size changes
            return "text|" + std::to_string (std::hash<std::string> {} (v.richText + "|" + v.font + "|" + v.textBackground)) + "|"
                 + std::to_string ((int) std::lround (v.layer.w)) + "x" + std::to_string ((int) std::lround (v.layer.h));
        default: return toString (v.kind) + "|" + v.device + "|" + std::to_string (fps) + (v.showCursor ? "|cursor" : "");
    }
}

// A camera's own microphone among its shot's audio sources (the same device's name; a test pattern's: a test tone),
// or null. The owner's logic (2026-12-13): a camera's picture is synced to ITS OWN sound (Measure: claps), and its
// sound to the other inputs (the alignment at Record); never the picture straight to another device's sound.
const AudioSource* ownMicrophone (const std::vector<AudioSource>& audio, const VideoSource& v)
{
    for (const auto& a : audio)
    {
        if (v.kind == VideoKind::camera && a.kind == AudioKind::input && ! v.deviceName.empty() && a.device == v.deviceName) return &a;
        if (v.kind == VideoKind::testPattern && a.kind == AudioKind::testTone) return &a;
    }
    // (some name their two halves "... Camera" and "... Microphone")
    if (v.kind == VideoKind::camera)
        for (const auto& a : audio)
            if (a.kind == AudioKind::input && naming::cameraAndItsMic (v.deviceName, a.device)) return &a;
    return nullptr;
}

// Where an audio source's samples come from
struct Feed
{
    std::shared_ptr<AudioRing> ring;
    int first = 0, count = 1;   // channels in the ring
};

struct TrackFeed
{
    std::string audioId;
    Feed feed;
    int channels = 1;
    std::atomic<double> gain { 1.0 };   // (changed while recording, read by the drain)
    std::atomic<bool> mute { false };
    std::atomic<float> left { 1.0f }, right { 1.0f };   // the pan (the Mix track and the separate ones)
    std::shared_ptr<AudioRing> out;     // its channel's output (0.3.0): what's written; null: the source as it is
    int latency = 0;                    // its channel's latency when the take began (samples): read that much later
    TrackFeed() = default;
    TrackFeed (const TrackFeed& o) : audioId (o.audioId), feed (o.feed), channels (o.channels), gain (o.gain.load()),
        mute (o.mute.load()), left (o.left.load()), right (o.right.load()), out (o.out), latency (o.latency), alignable (o.alignable), skip (o.skip), ringStart (o.ringStart), written (o.written),
        started (o.started) {}
    bool alignable = false;       // a microphone-like input (its delay against the others is measured)
    std::int64_t skip = 0;        // ring samples left out at the start: the measured delay taken out
    std::int64_t ringStart = 0;   // the ring's position when recording started
    std::int64_t written = 0;     // samples written to the track
    bool started = false;
};

struct RenderShot
{
    Shot shot;
    std::vector<AudioSource> audio;                         // (the project's sound: every shot records it)
    CameraLook look;                                        // (the project's: the Look panel is global)
    std::vector<std::shared_ptr<VideoCapture>> captures;   // per video source (null: none)
    bool preview = false;
    int previewSide = 960;
    int writer = -1;                                        // recording: its writer
    int projectRun = 0;                                     // (which project its ids belong to: forgetProject)
    struct Sound { Feed feed; double gain = 1; std::string id; double alignMs = 0; };
    std::vector<Sound> sounds;                              // its audio sources (Disco / Jazz listen to them)
};

struct Recording
{
    std::vector<std::unique_ptr<ShotWriter>> writers;
    std::vector<std::vector<TrackFeed>> tracks;              // per writer
    std::vector<std::filesystem::path> files;
    std::map<std::string, int> writerOfShot;
    std::vector<double> lastPts;                             // per writer: its last picture's time
    Clock::time_point start;
    double startHost = 0;                                    // the host time the files' time 0 stands for
    std::map<std::string, double> pictureLead;               // a camera: its own microphone's alignment (s)
    std::map<std::string, double> usedMs;                    // an input: the delay taken out of this take (ms)
    bool mix = false;                                        // one stereo track per file: the sources mixed
    double mixRate = 48000;
    std::vector<std::int64_t> mixWritten;                    // per writer: mix samples written
    std::map<std::string, std::string> names;                // an input: its name (for the note at Stop)
    // the Mix track's Master (0.3.0): a chain of its own (the live one is monitoring's), its plug-ins copied from the
    // live ones (their settings followed at every drain), its fader, mute and mono
    std::unique_ptr<ChannelChain> master;
    std::vector<std::pair<std::shared_ptr<fx::Effect>, std::shared_ptr<fx::Effect>>> masterPlugins;   // live, copy
    std::atomic<double> masterGain { 1.0 };
    std::atomic<bool> masterMono { false };
    std::atomic<float> masterPeak { 0.0f };
};

// A live stream (the owner, 2026-12-18): one shot's picture and the project's Mix (after the Master), encoded and sent
struct LiveStream
{
    Engine::StreamSettings settings;
    streaming::Url url;
    double startHost = 0;
    std::shared_ptr<RtmpClient> client;
    std::unique_ptr<StreamVideoEncoder> video;
    std::unique_ptr<StreamAudioEncoder> audio;
    std::mutex configLock;
    FlvBody videoConfig, audioConfig;          // kept: sent again after a reconnection
    std::atomic<bool> running { false };       // encoders on (published at least once)
    std::atomic<bool> needKey { true };
    std::atomic<int> dropped { 0 };
    std::atomic<int> state { (int) Engine::StreamStatus::State::connecting };
    std::string message;                       // (main thread)
    double lastVideo = -1;                     // (render thread)
    CVPixelBufferPoolRef pool = nullptr;
    // its Mix: the project's sources lined up from its start, then its own Master
    std::vector<TrackFeed> tracks;
    std::int64_t mixDone = 0;
    std::unique_ptr<ChannelChain> master;
    std::vector<std::pair<std::shared_ptr<fx::Effect>, std::shared_ptr<fx::Effect>>> masterPlugins;
    std::atomic<double> masterGain { 1.0 };
    std::atomic<bool> masterMono { false };
    std::atomic<float> masterPeak { 0.0f };
    // the sending rate
    std::int64_t lastSent = 0;
    double lastSentAt = 0, kbps = 0;
    ~LiveStream() { if (pool != nullptr) CVPixelBufferPoolRelease (pool); }
};

// The shot drawn at another size (its layers scaled with it): what a stream smaller than the shot shows
Shot scaledShot (const Shot& shot, int width, int height)
{
    Shot s = shot;
    const double kx = (double) width / std::max (1, shot.width), ky = (double) height / std::max (1, shot.height);
    s.width = width;
    s.height = height;
    for (auto& v : s.video)
    {
        v.layer.x *= kx; v.layer.w *= kx;
        v.layer.y *= ky; v.layer.h *= ky;
    }
    return s;
}
} // namespace

class MacEngine final : public Engine
{
public:
    MacEngine()
    {
        renderQueue = dispatch_queue_create ("wuvi.render", DISPATCH_QUEUE_SERIAL);
        drainQueue = dispatch_queue_create ("wuvi.drain", DISPATCH_QUEUE_SERIAL);
        startTimer (30);
        // the mixer's channels: every 5 ms, each source through its chain
        channelQueue = dispatch_queue_create ("wuvi.channels", dispatch_queue_attr_make_with_qos_class (DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
        channelTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, channelQueue);
        dispatch_source_set_timer (channelTimer, dispatch_time (DISPATCH_TIME_NOW, 0), 5 * NSEC_PER_MSEC, NSEC_PER_MSEC);
        dispatch_source_set_event_handler (channelTimer, ^{ runChannels(); });
        dispatch_resume (channelTimer);
        masterLive = std::make_shared<ChannelChain>();
        // the inputs' delays, learned while not recording (main thread; the measuring on its own queue)
        learnTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer (learnTimer, dispatch_time (DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), 2 * NSEC_PER_SEC, NSEC_PER_SEC / 4);
        dispatch_source_set_event_handler (learnTimer, ^{ learnAlignment(); });
        dispatch_resume (learnTimer);
        // inputs waiting for the microphone to be allowed: opened once it is (the owner, 2026-12-15: on another Mac
        // the microphone stayed silent after allowing it in System Settings)
        micTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer (micTimer, dispatch_time (DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, NSEC_PER_SEC / 4);
        dispatch_source_set_event_handler (micTimer, ^{
            if (micWaiting && cameras::microphonePermission() == Permission::granted) resync();
        });
        dispatch_resume (micTimer);
    }

    void resync()
    {
        const auto p = project;
        const auto s = shown;
        sync (p, s);
    }

    ~MacEngine() override
    {
        stopStreaming();
        monitor.stop();
        if (channelTimer != nullptr) { dispatch_source_cancel (channelTimer); channelTimer = nullptr; }
        dispatch_sync (channelQueue, ^{});
        if (timer != nullptr) { dispatch_source_cancel (timer); timer = nullptr; }
        if (drainTimer != nullptr) { dispatch_source_cancel (drainTimer); drainTimer = nullptr; }
        alive->store (false);
        if (learnTimer != nullptr) { dispatch_source_cancel (learnTimer); learnTimer = nullptr; }
        if (micTimer != nullptr) { dispatch_source_cancel (micTimer); micTimer = nullptr; }
        if (learnQueue != nullptr) dispatch_sync (learnQueue, ^{});
        if (measureTimer != nullptr) { dispatch_source_cancel (measureTimer); measureTimer = nullptr; }
        if (measureQueue != nullptr) dispatch_sync (measureQueue, ^{});
        dispatch_sync (renderQueue, ^{});
        dispatch_sync (drainQueue, ^{});
        std::lock_guard l (lock);
        renderShots.clear();
        recording.reset();
    }

    // ---------------------------------------------------------------- lists
    std::vector<Choice> displays() override { return screen::displays(); }
    std::vector<Choice> apps() override { return screen::apps(); }
    std::vector<Choice> windows() override { return screen::windows(); }
    std::vector<wuvi::windows::Info> windowList() override { return screen::windowList(); }
    void renewCapture (const std::string& id) override { if (auto k = sourceKeys.find (id); k != sourceKeys.end()) videos.erase (k->second); }
    void renewAppSound (const std::string& bundleId) override { if (! isRecording()) screenAudio.erase (bundleId); }   // (a take keeps its rings)
    void setOwnWindowHole (float x, float y, float w, float h, float cw, float ch) override { screen::setOwnHole (x, y, w, h, cw, ch); }
    void setOwnWindowCover (float x, float y, float w, float h, float cw, float ch) override { screen::setOwnCover (x, y, w, h, cw, ch); }
    void snapOwnWindow (std::function<void()> done) override { screen::snapOwnWindow (std::move (done)); }
    std::vector<Choice> cameras() override { return cameras::list(); }
    std::vector<AudioDeviceChoice> audioInputs() override { return inputs.list(); }
    std::string defaultAudioInput() override
    {
        const auto name = audioinputs::Recorder::defaultInput();
        for (const auto& d : inputs.list()) if (d.name == name) return name;
        return {};
    }
    std::vector<double> cameraRates (const std::string& id) override { return cameras::rates (id); }
    std::vector<CameraMode> cameraModes (const std::string& id) override { return cameras::modes (id); }
    std::pair<int, int> cameraAutoMode (const std::string& id) override { return cameras::autoMode (id, std::max (1, project.settings.fps)); }

    Permission screenPermission() override { return screen::permission(); }
    void requestScreenPermission() override { screen::requestPermission(); }
    void openPrivacySettings (PrivacyPane p) override { screen::openPrivacySettings (p); }
    Permission cameraPermission() override { return cameras::permission(); }
    Permission microphonePermission() override { return cameras::microphonePermission(); }
    void requestCameraAndMicrophone (std::function<void()> done) override { cameras::requestAccess (std::move (done)); }

    // ---------------------------------------------------------------- following the project
    // (each of these in its own autorelease pool: AVFoundation parks objects there, the file writer among them, and
    // a host whose loop doesn't empty the pool would keep a finished file open: the owner, 2026-12-13)
    void sync (const Project& p, const std::set<std::string>& shownShots) override { @autoreleasepool { syncNow (p, shownShots); } }
    bool startRecording (const std::filesystem::path& folder, std::string& error) override { @autoreleasepool { return startNow (folder, error); } }
    void stopRecording (std::function<void (RecordResult)> done) override { @autoreleasepool { stopNow (std::move (done)); } }

    int projectRun = 0;      // (main thread: one more for each project shown)
    int renderedRun = 0;     // (the render thread's: the project `held` and `beats` belong to)
    void forgetProject() override
    {
        ++projectRun;
        plugins.clear();     // (the chains keep theirs until the next sync gives them the new project's)
        pluginIds.clear();
        for (auto& [id, key] : stagePlugins) key = "(another project's)";
        lastAlignment.clear();
        learned.clear();
        learnedAt.clear();
        learnedHistory.clear();
        problems.clear();
        sourceKeys.clear();
        previewSides.clear();
        {
            std::lock_guard l (lock);
            renderShots.clear();   // (no more pictures of the old one)
        }
        if (renderQueue != nullptr) dispatch_sync (renderQueue, ^{});   // (a picture being made is finished first)
        std::lock_guard l (previewLock);
        previews.clear();
        lookSources.clear();
        sourcePictures.clear();
    }

    void syncNow (const Project& p, const std::set<std::string>& shownShots)
    {
        project = p;
        shown = shownShots;
        const int fps = std::max (1, p.settings.fps);
        const int rate = p.settings.sampleRate;

        // ---- the captures the shots need ----
        std::map<std::string, std::shared_ptr<VideoCapture>> keepVideo;
        std::set<std::string> keepDevices, keepScreenAudio, keepTones;
        std::map<std::string, int> channelsOfDevice;
        std::vector<RenderShot> next;
        for (const auto& shot : p.shots)
        {
            const bool needed = shot.active || shown.count (shot.id) > 0 || (live != nullptr && live->settings.shotId == shot.id);
            if (! needed) continue;
            RenderShot rs;
            rs.shot = shot;
            rs.audio = p.audio;
            rs.look = p.settings.cameraLook;
            rs.projectRun = projectRun;
            rs.preview = shown.count (shot.id) > 0;
            if (auto it = previewSides.find (shot.id); it != previewSides.end()) rs.previewSide = it->second;
            for (const auto& v : shot.video)
            {
                const auto key = videoKey (v, fps);
                std::shared_ptr<VideoCapture> cap;
                if (auto it = keepVideo.find (key); it != keepVideo.end()) cap = it->second;
                else if (auto old = videos.find (key); old != videos.end()) cap = old->second;
                else
                {
                    switch (v.kind)
                    {
                        case VideoKind::camera: cap = cameras::make (v.device, fps, v.modeW, v.modeH); break;
                        case VideoKind::testPattern: cap = testsources::makePattern (v.device); break;
                        case VideoKind::text:
                            cap = text::make (v.richText.empty() ? defaultTitleRtf() : v.richText, v.font, v.textBackground,
                                              (int) std::lround (v.layer.w), (int) std::lround (v.layer.h));
                            break;
                        default: cap = screen::makeVideo (v.kind, v.device, fps, v.showCursor); break;
                    }
                }
                keepVideo[key] = cap;
                rs.captures.push_back (cap);
                problems[v.id] = cap != nullptr ? cap->problem() : "Can't capture this";
                sourceKeys[v.id] = key;
            }
            next.push_back (std::move (rs));
        }
        if (! next.empty())   // (the sound is the project's: running while any shot is)
            for (const auto& a : p.audio)
            {
                if (a.kind == AudioKind::input)
                {
                    keepDevices.insert (a.device);
                    channelsOfDevice[a.device] = std::max (channelsOfDevice[a.device], a.firstChannel + a.channels);
                }
                else if (a.kind == AudioKind::testTone) keepTones.insert (a.device);
                else keepScreenAudio.insert (a.kind == AudioKind::system ? std::string() : a.device);
            }
        // ---- audio: open what's new, close what's gone ----
        inputs.closeAllBut (keepDevices);
        for (auto it = screenAudio.begin(); it != screenAudio.end();)
            it = keepScreenAudio.count (it->first) == 0 ? screenAudio.erase (it) : std::next (it);
        for (auto it = tones.begin(); it != tones.end();)
            it = keepTones.count (it->first) == 0 ? tones.erase (it) : std::next (it);
        std::map<std::string, std::shared_ptr<AudioRing>> deviceRings;
        std::map<std::string, std::string> deviceErrors;
        // the microphone not allowed (yet): nothing opened (an input opened then only ever hears silence); never
        // asked: macOS asks now, and the inputs open once it's allowed (micTimer)
        const auto mic = cameras::microphonePermission();
        micWaiting = ! channelsOfDevice.empty() && mic != Permission::granted;
        if (micWaiting)
        {
            inputs.closeAllBut ({});
            if (mic == Permission::notAsked && ! micAsked)
            {
                micAsked = true;
                auto stillHere = alive;
                [AVCaptureDevice requestAccessForMediaType: AVMediaTypeAudio completionHandler: ^(BOOL) {
                    dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load() && micWaiting) resync(); });
                }];
            }
        }
        for (const auto& [device, channels] : channelsOfDevice)
        {
            std::string error;
            if (micWaiting)
                error = mic == Permission::notAsked ? "Waiting for microphone access: allow it in the window macOS shows"
                                                    : "Wuvi may not use the microphone yet: allow it in System Settings > Privacy & Security > Microphone";
            else deviceRings[device] = inputs.open (device, channels, rate, error);
            deviceErrors[device] = error;
        }
        for (const auto& bundle : keepScreenAudio)
            if (screenAudio.count (bundle) == 0) screenAudio[bundle] = screen::makeAudio (bundle, rate);
        for (const auto& t : keepTones)
            if (tones.count (t) == 0)
                tones[t] = std::make_unique<testsources::Tone> (t, rate);
        feeds.clear();
        for (const auto& a : p.audio)
            {
                Feed f;
                f.first = a.kind == AudioKind::input ? a.firstChannel : 0;
                f.count = a.channels;
                std::string why;
                if (a.kind == AudioKind::input)
                {
                    f.ring = deviceRings[a.device];
                    why = deviceErrors[a.device];
                    // (a pair on a device that has no second channel: its one channel, on both sides)
                    if (f.count == 2 && f.ring != nullptr && f.first + 1 >= f.ring->channels()) f.count = 1;
                }
                else if (a.kind == AudioKind::testTone)
                {
                    if (auto it = tones.find (a.device); it != tones.end()) f.ring = it->second->ring();
                    f.count = 1;
                }
                else if (auto it = screenAudio.find (a.kind == AudioKind::system ? std::string() : a.device); it != screenAudio.end())
                {
                    f.ring = it->second->ring();
                    why = it->second->problem();
                    if (a.channels == 1) f.count = 2;   // (mono from a stereo source: both sides, mixed)
                }
                if (f.ring != nullptr) feeds[a.id] = f;
                problems[a.id] = why;
            }

        // ---- the mixer's channels: each source through its chain (a stage kept while its source stays the same) ----
        {
            std::map<std::string, std::shared_ptr<ChannelStage>> next;
            std::map<std::string, std::shared_ptr<ChannelStage>> old;
            bool fresh = false;
            {
                std::lock_guard l (stageLock);
                old = stages;
            }
            for (const auto& a : p.audio)
            {
                const auto f = feeds.find (a.id);
                if (f == feeds.end() || f->second.ring == nullptr) continue;
                std::shared_ptr<ChannelStage> st;
                if (auto it = old.find (a.id); it != old.end() && it->second->in == f->second.ring && it->second->first == f->second.first
                    && it->second->count == f->second.count && it->second->channels == a.channels)
                    st = it->second;
                else
                {
                    st = std::make_shared<ChannelStage>();
                    st->id = a.id;
                    st->in = f->second.ring;
                    st->first = f->second.first;
                    st->count = f->second.count;
                    st->channels = a.channels;
                    st->out = std::make_shared<AudioRing> (a.channels, f->second.ring->rate());
                    st->chain.prepare (f->second.ring->rate(), a.channels, ChannelStage::block);
                    stagePlugins.erase (a.id);
                    fresh = true;
                }
                st->chain.set (a.strip);
                next[a.id] = st;
            }
            {
                std::lock_guard l (stageLock);
                stages = next;
            }
            // (a plug-in moving to a new stage: the old one finishes first, so it's never in two at once)
            if (fresh) dispatch_sync (channelQueue, ^{});
            for (const auto& a : p.audio)
                if (auto it = next.find (a.id); it != next.end()) setPluginsOf (it->second->chain, stagePlugins[a.id], a.strip);
            masterLive->set (p.master.strip);
            setPluginsOf (*masterLive, stagePlugins["master"], p.master.strip);
            keepOnlyUsedPlugins (p);
        }
        // (each shot's sounds, for Disco / Jazz)
        for (auto& rs : next)
            for (const auto& a : p.audio)
                if (auto it = feeds.find (a.id); it != feeds.end() && ! a.mute)
                    rs.sounds.push_back ({ it->second, std::pow (10.0, a.gainDb / 20.0), a.id, a.alignMs });
        // ---- the render thread's copy ----
        {
            std::lock_guard l (lock);
            if (recording != nullptr)
            {
                for (auto& rs : next)
                    if (auto it = recording->writerOfShot.find (rs.shot.id); it != recording->writerOfShot.end()) rs.writer = it->second;
                // the faders and mutes act on the recording too
                for (const auto& shot : p.shots)
                    if (auto it = recording->writerOfShot.find (shot.id); it != recording->writerOfShot.end())
                        for (auto& t : recording->tracks[(size_t) it->second])
                            for (const auto& a : p.audio)
                                if (a.id == t.audioId)
                                {
                                    t.gain.store (std::pow (10.0, a.gainDb / 20.0));
                                    t.mute.store (a.mute);
                                    const auto [l, r] = panGains (a.strip.pan);
                                    t.left.store (l);
                                    t.right.store (r);
                                }
                if (recording->master != nullptr)
                {
                    recording->master->set (p.master.strip);
                    recording->masterGain.store (p.master.mute ? 0.0 : std::pow (10.0, p.master.gainDb / 20.0));
                    recording->masterMono.store (p.master.mono);
                }
            }
            if (live != nullptr && live->running.load())
            {
                for (auto& t : live->tracks)
                    for (const auto& a : p.audio)
                        if (a.id == t.audioId)
                        {
                            t.gain.store (std::pow (10.0, a.gainDb / 20.0));
                            t.mute.store (a.mute);
                            const auto [pl, pr] = panGains (a.strip.pan);
                            t.left.store (pl);
                            t.right.store (pr);
                        }
                if (live->master != nullptr) live->master->set (p.master.strip);
                live->masterGain.store (p.master.mute ? 0.0 : std::pow (10.0, p.master.gainDb / 20.0));
                live->masterMono.store (p.master.mono);
            }
            renderShots = std::move (next);
        }
        videos = std::move (keepVideo);
        if (fps != timerFps && ! isRecording()) startTimer (fps);
        updateMonitor();
    }

    void setPreviewSize (const std::string& shotId, int side) override
    {
        side = std::clamp (side, 64, 3840);
        previewSides[shotId] = side;
        std::lock_guard l (lock);
        for (auto& rs : renderShots) if (rs.shot.id == shotId) rs.previewSide = side;
    }

    bool takePreview (const std::string& shotId, eacp::Graphics::Image& out, std::uint64_t& sequence) override
    {
        std::lock_guard l (previewLock);
        const auto it = previews.find (shotId);
        if (it == previews.end() || it->second.second == sequence) return false;
        out = it->second.first;
        sequence = it->second.second;
        return true;
    }

    bool takeLookSource (const std::string& shotId, LookSource& out, std::uint64_t& sequence) override
    {
        std::lock_guard l (previewLock);
        const auto it = lookSources.find (shotId);
        if (it == lookSources.end() || it->second.second == sequence) return false;
        out = it->second.first;
        sequence = it->second.second;
        return true;
    }

    bool takeSourcePicture (const std::string& sourceId, SourcePicture& out, std::uint64_t& sequence) override
    {
        std::lock_guard l (previewLock);
        const auto it = sourcePictures.find (sourceId);
        if (it == sourcePictures.end() || it->second.second == sequence) return false;
        out = it->second.first;
        sequence = it->second.second;
        return true;
    }

    std::optional<std::pair<int, int>> frameSize (const VideoSource& v) override
    {
        std::lock_guard l (sizeLock);
        const auto key = sourceKeys.find (v.id);
        if (key == sourceKeys.end()) return std::nullopt;
        const auto it = sizes.find (key->second);
        if (it == sizes.end()) return std::nullopt;
        return it->second;
    }

    float takePeak (const AudioSource& a) override
    {
        if (auto st = stageOf (a.id); st != nullptr)
        {
            float p = 0.0f;
            for (int c = 0; c < st->out->channels(); ++c) p = std::max (p, st->out->takePeak (c));
            return a.mute ? 0.0f : p * (float) std::pow (10.0, a.gainDb / 20.0);
        }
        const auto it = feeds.find (a.id);
        if (it == feeds.end() || it->second.ring == nullptr) return 0.0f;
        const auto& f = it->second;
        float p = 0.0f;
        for (int c = 0; c < f.count; ++c) p = std::max (p, f.ring->takePeak (f.first + c));
        return a.mute ? 0.0f : p * (float) std::pow (10.0, a.gainDb / 20.0);
    }

    bool mixWave (double seconds, int columns, std::vector<float>& low, std::vector<float>& high) override
    {
        columns = std::max (1, columns);
        low.assign ((size_t) columns, 0.f);
        high.assign ((size_t) columns, 0.f);
        // mixed at 8 kHz (enough to draw), each source's nearest sample, from the newest back
        constexpr double rate = 8000;
        const int n = std::max (columns, (int) (seconds * rate));
        waveMix.assign ((size_t) n, 0.f);
        bool any = false;
        for (const auto& a : project.audio)
        {
            if (a.mute) continue;
            const auto it = feeds.find (a.id);
            if (it == feeds.end() || it->second.ring == nullptr) continue;
            auto f = it->second;
            if (auto st = stageOf (a.id); st != nullptr) f = { st->out, 0, st->channels };   // (after its channel)
            const double r = f.ring->rate();
            const std::int64_t end = f.ring->written(), from = std::max (f.ring->oldest(), end - (std::int64_t) std::ceil (seconds * r) - 1);
            const int m = (int) std::max<std::int64_t> (0, end - from);
            if (m <= 0 || r <= 0) continue;
            waveSource.assign ((size_t) m, 0.f);
            waveChannel.resize ((size_t) m);
            const float g = (float) (std::pow (10.0, a.gainDb / 20.0) / std::max (1, f.count));
            for (int c = 0; c < f.count; ++c)
            {
                f.ring->read (f.first + c, from, m, waveChannel.data());
                for (int i = 0; i < m; ++i) waveSource[(size_t) i] += waveChannel[(size_t) i] * g;
            }
            for (int i = 0; i < n; ++i)
            {
                const auto k = (std::int64_t) (m - 1) - (std::int64_t) ((n - 1 - i) / rate * r);
                if (k >= 0) waveMix[(size_t) i] += waveSource[(size_t) k];
            }
            any = true;
        }
        for (int i = 0; i < n; ++i)
        {
            const auto c = (size_t) ((std::int64_t) i * columns / n);
            const float v = std::clamp (waveMix[(size_t) i], -1.f, 1.f);
            low[c] = std::min (low[c], v);
            high[c] = std::max (high[c], v);
        }
        return any;
    }
    std::vector<float> waveMix, waveSource, waveChannel;   // (mixWave's: the main thread's)

    void measurePictureDelay (const std::string& shotId, const std::string& videoId, double seconds,
                              std::function<void (PictureDelayResult)> done) override
    {
        // (the answer comes after this has returned: its own copy of `done`, never a reference to this call's)
        auto fail = [&done, here = alive] (std::string why)
        {
            PictureDelayResult r;
            r.why = std::move (why);
            const std::function<void (PictureDelayResult)> answer = done;
            const auto stillHere = here;
            dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) answer (r); });
        };
        const Shot* shot = project.findShot (shotId);
        const VideoSource* v = nullptr;
        if (shot != nullptr) for (const auto& x : shot->video) if (x.id == videoId) v = &x;
        if (v == nullptr) return fail ("That picture source isn't in the shot");
        const auto key = sourceKeys.find (v->id);
        const auto cap = key != sourceKeys.end() && videos.count (key->second) > 0 ? videos.at (key->second) : nullptr;
        if (cap == nullptr || ! cap->problem().empty()) return fail ("The camera isn't running");
        // The sound to hear the claps on: the camera's OWN microphone (every channel of it): Measure finds how much
        // later the camera's picture is than its own sound. Its sound is lined up with the other inputs at Record,
        // and the picture follows it (see startRecording).
        struct Ref { std::string name; Feed feed; bool own; double lateMs; bool source; };
        std::vector<Ref> refs;
        const auto* mic = ownMicrophone (project.audio, *v);
        if (mic == nullptr)
            return fail ("the shot has no microphone of this camera's own. Add it (+ Audio > " + v->deviceName + "): the picture "
                         "is measured against its own sound, then follows that sound when it's lined up with the other inputs");
        if (const auto f = feeds.find (mic->id); f != feeds.end() && f->second.ring != nullptr && f->second.ring->hasClock())
        {
            const auto ring = f->second.ring;
            for (int c = 0; c < ring->channels(); ++c)
                refs.push_back ({ ring->channels() > 1 ? mic->name + " (in " + std::to_string (c + 1) + ")" : mic->name,
                                  Feed { ring, c, 1 }, true, 0.0, true });
        }
        if (refs.empty()) return fail (mic->name + " isn't running");
        if (measureTimer != nullptr) return fail ("A measurement is already running");

        // every new frame: its time, and how much it changed (a 64 x 36 grid of its brightness)
        struct Watch { std::vector<double> times, motion; std::vector<std::uint8_t> last; double lastTime = -1; double until = 0; };
        auto watch = std::make_shared<Watch>();
        watch->until = hostNow() + seconds;
        if (measureQueue == nullptr) measureQueue = dispatch_queue_create ("wuvi.measure", DISPATCH_QUEUE_SERIAL);
        measureTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, measureQueue);
        dispatch_source_set_timer (measureTimer, dispatch_time (DISPATCH_TIME_NOW, 0), 4 * NSEC_PER_MSEC, NSEC_PER_MSEC);
        dispatch_source_t timer = measureTimer;
        auto stillHere = alive;
        auto finish = [watch, refs, done, stillHere, camName = v->name]
        {
            PictureDelayResult best;
            double bestScore = -1;
            const double t0 = watch->times.empty() ? 0 : watch->times.front() - 0.6;
            const double t1 = watch->times.empty() ? 0 : watch->times.back() + 0.1;
            std::string heard;           // per input: claps, match
            std::string log = "{\n  \"camera\": \"" + camName + "\",\n  \"frames\": [";
            for (size_t k = 0; k < watch->times.size(); ++k)
                log += (k ? "," : "") + std::string ("[") + std::to_string (watch->times[k] - t0) + "," + std::to_string (watch->motion[k]) + "]";
            log += "],\n  \"inputs\": [";
            bool firstRef = true;
            for (int pass = 0; pass < 2; ++pass)   // other devices first; the camera's own mic only if none heard them
            {
                for (const auto& r : refs)
                {
                    if (r.own != (pass == 1) || watch->times.size() < 8) continue;
                    const auto& ring = r.feed.ring;
                    const double rate = ring->rate();
                    const auto from = ring->indexAt (t0);
                    const int count = (int) ((t1 - t0) * rate);
                    std::vector<float> mono ((size_t) count, 0.0f), ch ((size_t) count);
                    for (int c = 0; c < r.feed.count; ++c)
                    {
                        ring->read (r.feed.first + c, from, count, ch.data());
                        for (int i = 0; i < count; ++i) mono[(size_t) i] += ch[(size_t) i] / (float) r.feed.count;
                    }
                    const double audioStart = ring->timeOf (from);
                    const auto m = align::measurePictureDelay (watch->times, watch->motion, mono, audioStart, rate);
                    const auto zeros = std::count (mono.begin(), mono.end(), 0.0f);
                    const bool silent = count > 0 && zeros > count * 9 / 10;   // digital silence (a gate, no signal)
                    if (r.source || m.onsets > 0)
                    {
                        char line[240];
                        std::snprintf (line, sizeof line, "%s%s: %s", heard.empty() ? "" : "; ", r.name.c_str(),
                                       silent && m.onsets == 0 ? "silent" : "");
                        heard += line;
                        if (! (silent && m.onsets == 0))
                        {
                            std::snprintf (line, sizeof line, "%d claps heard, %d also seen, %+.0f ms \xC2\xB1%.0f", m.onsets, m.used,
                                           m.seconds * 1000, m.spread * 1000);
                            heard += line;
                        }
                    }
                    if (! r.source && m.onsets == 0) continue;   // (not logged: a channel that heard nothing)
                    // the data: its level every ms (dB) from audioStart
                    const int hop = std::max (1, (int) std::lround (rate / 1000.0));
                    log += std::string (firstRef ? "" : ",") + "\n    { \"name\": \"" + r.name + "\", \"own\": " + (r.own ? "true" : "false")
                         + ", \"start\": " + std::to_string (audioStart - t0) + ", \"claps\": " + std::to_string (m.onsets)
                         + ", \"seen\": " + std::to_string (m.used) + ", \"spread\": " + std::to_string (m.spread) + ", \"delay\": " + std::to_string (m.seconds) + ", \"levelDb\": [";
                    firstRef = false;
                    for (int i = 0; (i + 1) * hop <= count; ++i)
                    {
                        double e = 0;
                        for (int k = 0; k < hop; ++k) { const double x = mono[(size_t) (i * hop + k)]; e += x * x; }
                        log += (i ? "," : "") + std::to_string ((int) std::lround (10 * std::log10 (e / hop + 1e-12)));
                    }
                    log += "] }";
                    if (m.found && m.score > bestScore)
                    {
                        bestScore = m.score;
                        best.found = true;
                        best.ms = m.seconds * 1000.0;
                        best.claps = m.used;
                        best.spreadMs = m.spread * 1000.0;
                        best.reference = r.name;
                    }
                }
                if (best.found) break;
            }
            log += "\n  ]\n}\n";
            if (! best.found)
                best.why = watch->times.size() < 8 ? "the camera sent no pictures meanwhile"
                         : "not clear enough (" + heard + "). It needs at least 3 claps that the camera's microphone hears and "
                           "the camera sees (hands meeting in view), agreeing within 60 ms. Clap 5 or 6 times, about a "
                           "second apart; a microphone sending silence may have its noise reduction on";
            best.details = heard;
            // the data, for a look afterwards: ~/Library/Logs/Wuvi
            const char* home = std::getenv ("HOME");
            const char* other = std::getenv ("WUVI_LOG_DIR");   // (the tests': their own folder)
            if (home != nullptr || other != nullptr)
            {
                std::error_code ec;
                const auto dir = other != nullptr ? std::filesystem::path (other) : std::filesystem::path (home) / "Library" / "Logs" / "Wuvi";
                std::filesystem::create_directories (dir, ec);
                const auto stamp = naming::takeFolderName (std::chrono::system_clock::now());   // ("Wuvi 2026-12-13 13.07.56")
                std::ofstream f (dir / ("Picture delay " + stamp.substr (std::min<size_t> (5, stamp.size())) + ".json"));
                f << log;
            }
            dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) done (best); });
        };
        dispatch_source_set_event_handler (measureTimer, ^{
            const auto f = cap->latest();
            if (f && f.time > 0 && f.time != watch->lastTime)
            {
                watch->lastTime = f.time;
                std::vector<std::uint8_t> grid (64 * 36);
                CVPixelBufferRef pb = f.get();
                CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
                const bool planar = CVPixelBufferIsPlanar (pb);
                const auto* base = (const std::uint8_t*) (planar ? CVPixelBufferGetBaseAddressOfPlane (pb, 0) : CVPixelBufferGetBaseAddress (pb));
                const size_t row = planar ? CVPixelBufferGetBytesPerRowOfPlane (pb, 0) : CVPixelBufferGetBytesPerRow (pb);
                const int w = (int) (planar ? CVPixelBufferGetWidthOfPlane (pb, 0) : CVPixelBufferGetWidth (pb));
                const int h = (int) (planar ? CVPixelBufferGetHeightOfPlane (pb, 0) : CVPixelBufferGetHeight (pb));
                const int step = planar ? 1 : 4, channel = planar ? 0 : 1;   // (luma, or BGRA's green)
                if (base != nullptr)
                    for (int y = 0; y < 36; ++y)
                        for (int x = 0; x < 64; ++x)
                            grid[(size_t) (y * 64 + x)] = base[(size_t) (y * h / 36) * row + (size_t) (x * w / 64) * step + channel];
                CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
                double change = 0;
                if (! watch->last.empty())
                    for (size_t i = 0; i < grid.size(); ++i) change += std::abs ((int) grid[i] - (int) watch->last[i]);
                watch->last = std::move (grid);
                watch->times.push_back (f.time);
                watch->motion.push_back (change / (64.0 * 36.0));
            }
            if (hostNow() >= watch->until)
            {
                dispatch_source_cancel (timer);
                // (the sound of the last claps arrives a little after: wait for it, then measure)
                dispatch_after (dispatch_time (DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), measureQueue, ^{
                    if (! stillHere->load()) return;
                    finish();
                    dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) measureTimer = nullptr; });
                });
            }
        });
        dispatch_resume (measureTimer);
    }

    double secondsWithoutPicture (const std::string& sourceId) override
    {
        const auto key = sourceKeys.find (sourceId);
        if (key == sourceKeys.end() || (key->second.rfind ("window|", 0) != 0 && key->second.rfind ("app|", 0) != 0)) return -1;
        const auto v = videos.find (key->second);
        if (v == videos.end() || v->second == nullptr || ! v->second->problem().empty()) return -1;
        const double t = v->second->lastNewPicture();
        return t > 0 ? hostNow() - t : -1;
    }

    std::string problem (const std::string& sourceId) override
    {
        const auto it = problems.find (sourceId);
        if (it == problems.end()) return {};
        // a capture's problem can appear after it started (permission, a closed window)
        if (auto key = sourceKeys.find (sourceId); key != sourceKeys.end())
            if (auto v = videos.find (key->second); v != videos.end() && v->second != nullptr) return v->second->problem();
        return it->second;
    }

    // ---------------------------------------------------------------- recording
    bool startNow (const std::filesystem::path& base, std::string& error)
    {
        if (isRecording()) { error = "Already recording"; return false; }
        std::vector<const Shot*> active;
        for (const auto& s : project.shots) if (s.active) active.push_back (&s);
        if (active.empty()) { error = "No shot is active"; return false; }
        const auto take = naming::takeFiles (base, std::chrono::system_clock::now(), active, project.settings.container);
        const auto folder = take.files.front().parent_path();
        std::error_code ec;
        std::filesystem::create_directories (folder, ec);
        if (ec) { error = "Can't create " + folder.string() + ": " + ec.message(); return false; }
        auto rec = std::make_unique<Recording>();
        rec->files = take.files;
        lastPlace = take.place;
        for (size_t i = 0; i < active.size(); ++i)
        {
            const Shot& shot = *active[i];
            std::vector<TrackSpec> specs;
            std::vector<TrackFeed> feedsOfShot;
            for (const auto& a : project.audio)
            {
                TrackFeed t;
                t.audioId = a.id;
                t.alignable = a.kind == AudioKind::input || (a.kind == AudioKind::testTone && (a.device.rfind ("noise", 0) == 0 || a.device.rfind ("synth", 0) == 0));
                if (auto it = feeds.find (a.id); it != feeds.end()) t.feed = it->second;
                t.channels = a.channels;
                t.gain.store (std::pow (10.0, a.gainDb / 20.0));
                t.mute.store (a.mute);
                const auto [pl, pr] = panGains (a.strip.pan);
                t.left.store (pl);
                t.right.store (pr);
                if (auto st = stageOf (a.id); st != nullptr)
                {
                    t.out = st->out;
                    t.latency = st->chain.latency();
                }
                TrackSpec spec;
                spec.channels = 2;   // (always both sides, a mono source too: see drainInto)
                spec.sampleRate = t.feed.ring != nullptr ? t.feed.ring->rate() : project.settings.sampleRate;
                spec.name = a.name;
                specs.push_back (spec);
                feedsOfShot.push_back (t);
            }
            // Mix (the top bar's "Tracks: Mix"): one stereo track at the project's rate instead of one per source
            // (the sources are still read one by one, lined up, then mixed: see drainMix)
            if (project.settings.mixdown)
            {
                TrackSpec m;
                m.channels = 2;
                m.sampleRate = project.settings.sampleRate;
                m.name = "Mix";
                specs = { m };
            }
            auto w = std::make_unique<ShotWriter>();
            // even sizes (the encoders want them)
            const int width = shot.width & ~1, height = shot.height & ~1;
            if (! w->open (rec->files[i], width, height, project.settings.fps, project.settings, specs, error))
            {
                error = shot.name + ": " + error;
                return false;
            }
            rec->writerOfShot[shot.id] = (int) rec->writers.size();
            rec->writers.push_back (std::move (w));
            rec->tracks.push_back (std::move (feedsOfShot));
        }
        // every ring's position at one moment: the recording starts there, and the delays are measured on the
        // seconds just before it (so the devices' block timing is in the measure, and taken out with it)
        // Sync: time 0 in the files is this moment on the host clock. Each ring starts at the sample captured then
        // (its clock; a ring without one: its newest sample), each picture goes where its frame was captured.
        rec->startHost = hostNow();
        rec->lastPts.assign (rec->writers.size(), -1.0);
        rec->mix = project.settings.mixdown;
        rec->mixRate = project.settings.sampleRate;
        rec->mixWritten.assign (rec->writers.size(), 0);
        if (rec->mix)
        {
            // the Master for the file: a chain of its own, with copies of the live plug-ins
            rec->master = std::make_unique<ChannelChain>();
            rec->master->prepare (rec->mixRate, 2, 4096);
            rec->master->set (project.master.strip);
            std::vector<std::shared_ptr<fx::Effect>> copies;
            std::vector<bool> on;
            for (const auto& slot : project.master.strip.plugins)
            {
                const auto it = plugins.find (slot.id);
                if (it == plugins.end()) continue;
                std::string why;
                std::shared_ptr<fx::Effect> copy (createAudioUnitEffect (slot.identifier, why));
                if (copy == nullptr) continue;
                copy->setState (it->second->getState());
                rec->masterPlugins.push_back ({ it->second, copy });
                copies.push_back (copy);
                on.push_back (slot.on);
            }
            rec->master->setPlugins (std::move (copies), std::move (on));
            rec->masterGain.store (project.master.mute ? 0.0 : std::pow (10.0, project.master.gainDb / 20.0));
            rec->masterMono.store (project.master.mono);
        }
        std::map<AudioRing*, std::int64_t> now;
        for (auto& shotTracks : rec->tracks)
            for (auto& t : shotTracks)
                if (const auto* ring = t.feed.ring.get(); ring != nullptr && now.count (t.feed.ring.get()) == 0)
                    now[t.feed.ring.get()] = ring->hasClock() ? std::min (ring->indexAt (rec->startHost), ring->written())
                                                              : ring->written();
        rec->start = Clock::now();
        for (const auto& a : project.audio) lastAlignment.erase (a.id);
        if (project.settings.alignAudio)
            for (size_t i = 0; i < rec->tracks.size(); ++i) align (rec->tracks[i], now);
        // a shot whose inputs couldn't be measured now (nothing heard in common): their last measured delays
        // (alignMs: kept in the project, learned while not recording); a device's delay doesn't change
        if (project.settings.alignAudio)
            for (size_t i = 0; i < rec->tracks.size(); ++i)
            {
                auto& tracks = rec->tracks[i];
                const bool fresh = std::any_of (tracks.begin(), tracks.end(), [&] (const TrackFeed& t) { return lastAlignment.count (t.audioId) > 0; });
                if (fresh) continue;
                for (auto& t : tracks)
                    for (const auto& a : project.audio)
                        if (a.id == t.audioId && t.alignable && t.feed.ring != nullptr && a.alignMs >= 0.5)
                            t.skip = (std::int64_t) std::llround (a.alignMs / 1000.0 * t.feed.ring->rate());
            }
        for (auto& shotTracks : rec->tracks)
            for (auto& t : shotTracks)
                if (t.feed.ring != nullptr) t.ringStart = now[t.feed.ring.get()] + t.skip;
        // A camera's picture follows its own microphone: moved earlier as much as that microphone was lined up (now,
        // or at the last Record that could measure it), on top of its Picture delay (picture against its own sound)
        for (const auto* shot : active)
            for (const auto& v : shot->video)
                if (const auto* mic = ownMicrophone (project.audio, v))
                {
                    const auto it = lastAlignment.find (mic->id);
                    rec->pictureLead[v.id] = (it != lastAlignment.end() ? it->second : mic->alignMs) / 1000.0;
                }
        for (size_t i = 0; i < rec->tracks.size(); ++i)
            for (const auto& t : rec->tracks[i])
                if (t.alignable && t.feed.ring != nullptr)
                {
                    rec->usedMs[t.audioId] = t.skip * 1000.0 / t.feed.ring->rate();
                    for (const auto& a : project.audio) if (a.id == t.audioId) rec->names[t.audioId] = a.name;
                }
        {
            std::lock_guard l (lock);
            for (auto& rs : renderShots)
                if (auto it = rec->writerOfShot.find (rs.shot.id); it != rec->writerOfShot.end()) rs.writer = it->second;
            recording = std::move (rec);
        }
        recordingFlag = true;
        drainTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, drainQueue);
        dispatch_source_set_timer (drainTimer, dispatch_time (DISPATCH_TIME_NOW, 0), 20 * NSEC_PER_MSEC, 2 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler (drainTimer, ^{ @autoreleasepool { drain (false); } });
        dispatch_resume (drainTimer);
        return true;
    }

    void stopNow (std::function<void (RecordResult)> done)
    {
        if (! isRecording()) { done ({}); return; }
        recordingFlag = false;
        dispatch_source_cancel (drainTimer);
        drainTimer = nullptr;
        dispatch_sync (drainQueue, ^{});   // (a drain in progress finishes)
        // no more pictures into the files, then the last sound
        std::shared_ptr<Recording> rec;
        {
            std::lock_guard l (lock);
            for (auto& rs : renderShots) rs.writer = -1;
            rec = std::shared_ptr<Recording> (recording.release());
        }
        dispatch_sync (renderQueue, ^{});   // (a frame in progress finishes)
        const double end = hostNow() - rec->startHost;
        dispatch_sync (drainQueue, ^{ drainInto (*rec, end); });
        auto result = std::make_shared<RecordResult>();
        result->files = rec->files;
        // the delays once more, on the take's last seconds; then what the take used against what was found during it
        if (project.settings.alignAudio)
        {
            std::map<AudioRing*, std::int64_t> nowAt;
            for (const auto& tracks : rec->tracks)
                for (const auto& t : tracks)
                    if (const auto* ring = t.feed.ring.get(); ring != nullptr && nowAt.count (t.feed.ring.get()) == 0)
                        nowAt[t.feed.ring.get()] = ring->written();
            for (const auto& tracks : rec->tracks)
                for (const auto& [id, ms] : measureDelays (tracks, nowAt)) keepLearned (id, ms);
            std::string note;
            for (const auto& [id, used] : rec->usedMs)
            {
                const auto at = learnedAt.find (id);
                if (at == learnedAt.end() || at->second < rec->startHost) continue;   // (nothing found during the take)
                const double diff = learned[id] - used;
                if (std::abs (diff) <= 15.0) continue;
                char b[200];
                std::snprintf (b, sizeof b, "%s%s %+.0f ms", note.empty() ? "" : ", ", rec->names[id].c_str(), diff);
                note += b;
            }
            if (! note.empty())
                result->syncNote = "Found during this take: " + note + " (later than it was lined up; its camera too, "
                                   "if it's a camera's microphone). This take stays as it is; the next ones are lined up.";
        }
        auto errors = std::make_shared<std::vector<std::string>> (rec->writers.size());
        dispatch_group_t group = dispatch_group_create();
        for (size_t i = 0; i < rec->writers.size(); ++i)
        {
            result->droppedFrames += rec->writers[i]->droppedFrames();
            dispatch_group_enter (group);
            rec->writers[i]->finish (end, [group, errors, i] (std::string e)
            {
                (*errors)[i] = std::move (e);
                dispatch_group_leave (group);
            });
        }
        auto callback = std::make_shared<std::function<void (RecordResult)>> (std::move (done));
        dispatch_group_notify (group, dispatch_get_main_queue(), ^{
            for (size_t i = 0; i < errors->size(); ++i)
                if (! (*errors)[i].empty())
                    result->error += (result->error.empty() ? "" : "; ") + result->files[i].filename().string() + ": " + (*errors)[i];
            (void) rec;   // (kept alive until every file is complete)
            (*callback) (*result);
        });
        if (timerFps != project.settings.fps) startTimer (project.settings.fps);
    }

    bool isRecording() const override { return recordingFlag.load(); }

    double recordedSeconds() const override
    {
        std::lock_guard l (lock);
        return recording != nullptr ? std::chrono::duration<double> (Clock::now() - recording->start).count() : 0.0;
    }

    std::map<std::string, double> alignment() const override { return lastAlignment; }
    std::map<std::string, double> learnedAlignment() const override { return learned; }
    std::pair<int, int> textSize (const std::string& rtf, const std::string& font) override { return text::measure (rtf, font); }
    bool textIsEmpty (const std::string& rtf) override { return text::isEmpty (rtf); }

    // ---------------------------------------------------------------- the mixer's channels
    std::shared_ptr<ChannelStage> stageOf (const std::string& id)
    {
        std::lock_guard l (stageLock);
        const auto it = stages.find (id);
        return it != stages.end() ? it->second : nullptr;
    }

    void runChannels()
    {
        std::vector<std::shared_ptr<ChannelStage>> list;
        {
            std::lock_guard l (stageLock);
            for (auto& [id, st] : stages) list.push_back (st);
        }
        for (auto& st : list)
        {
            st->out->setRunning (st->in->running());
            st->run();
        }
    }

    // A chain's plug-ins as its strip lists them (loaded the first time; one that can't load is left out and says
    // why as its slot's problem). `applied`: what it has now (a key), so nothing changes when nothing did.
    void setPluginsOf (ChannelChain& chain, std::string& applied, const ChannelStrip& strip)
    {
        std::string key;
        std::vector<std::shared_ptr<fx::Effect>> list;
        std::vector<bool> on;
        for (const auto& slot : strip.plugins)
        {
            auto it = plugins.find (slot.id);
            if (it == plugins.end() || pluginIds[slot.id] != slot.identifier)
            {
                std::string why;
                std::shared_ptr<fx::Effect> e (createAudioUnitEffect (slot.identifier, why));
                problems[slot.id] = e != nullptr ? std::string() : why;
                pluginIds[slot.id] = slot.identifier;
                if (e == nullptr) { plugins.erase (slot.id); continue; }
                if (! slot.state.empty()) e->setState (slot.state);
                it = plugins.insert_or_assign (slot.id, e).first;
            }
            key += slot.id + (slot.on ? "+" : "-") + "|";
            list.push_back (it->second);
            on.push_back (slot.on);
        }
        if (key == applied) return;
        applied = key;
        chain.setPlugins (std::move (list), std::move (on));
    }

    // Plug-ins no slot has any more are let go of
    void keepOnlyUsedPlugins (const Project& p)
    {
        std::set<std::string> used;
        for (const auto& x : p.master.strip.plugins) used.insert (x.id);
        for (const auto& a : p.audio) for (const auto& x : a.strip.plugins) used.insert (x.id);
        for (auto it = plugins.begin(); it != plugins.end();)
            it = used.count (it->first) == 0 ? plugins.erase (it) : std::next (it);
    }

    float takeReductionDb (const std::string& channelId) override
    {
        if (channelId == "master") return masterLive->takeReductionDb();
        auto st = stageOf (channelId);
        return st != nullptr ? st->chain.takeReductionDb() : 0.0f;
    }

    float compressorInputDb (const std::string& channelId) override
    {
        if (channelId == "master") return masterLive->compressorInputDb();
        auto st = stageOf (channelId);
        return st != nullptr ? st->chain.compressorInputDb() : -120.0f;
    }

    float takeMasterPeak() override
    {
        float p = monitor.takeMasterPeak();
        std::lock_guard l (lock);
        if (recording != nullptr) p = std::max (p, recording->masterPeak.exchange (0.0f));
        return p;
    }

    fx::Effect* plugin (const std::string& slotId) override
    {
        const auto it = plugins.find (slotId);
        return it != plugins.end() ? it->second.get() : nullptr;
    }

    std::string pluginState (const std::string& slotId) override
    {
        auto* e = plugin (slotId);
        return e != nullptr ? e->getState() : std::string();
    }

    bool channelSamples (const std::string& id, int count, std::vector<float>& out, double& rate) override
    {
        count = std::max (1, count);
        out.assign ((size_t) count, 0.0f);
        auto readNewest = [&] (const AudioRing& ring, float gain, double toRate, bool add)
        {
            // nearest samples at `toRate`, ending at the ring's newest
            const double r = ring.rate();
            const int span = (int) std::ceil (count * r / toRate) + 2;
            const auto end = ring.written();
            waveChannel.resize ((size_t) span);
            waveSource.assign ((size_t) span, 0.0f);
            for (int c = 0; c < ring.channels(); ++c)
            {
                ring.read (c, end - span, span, waveChannel.data());
                for (int i = 0; i < span; ++i) waveSource[(size_t) i] += waveChannel[(size_t) i] / (float) ring.channels();
            }
            for (int i = 0; i < count; ++i)
            {
                const auto k = span - 1 - (int) ((count - 1 - i) * r / toRate);
                const float v = k >= 0 ? waveSource[(size_t) k] * gain : 0.0f;
                out[(size_t) i] = add ? out[(size_t) i] + v : v;
            }
        };
        if (id == "master")
        {
            if (auto tap = monitor.masterTap(); tap != nullptr && tap->written() > count)
            {
                rate = tap->rate();
                readNewest (*tap, 1.0f, rate, false);
                return true;
            }
            rate = project.settings.sampleRate;
            bool any = false;
            for (const auto& a : project.audio)
                if (auto st = stageOf (a.id); st != nullptr && ! a.mute && st->in->running())
                {
                    readNewest (*st->out, (float) std::pow (10.0, a.gainDb / 20.0), rate, true);
                    any = true;
                }
            return any;
        }
        auto st = stageOf (id);
        if (st == nullptr || ! st->in->running()) return false;
        rate = st->out->rate();
        readNewest (*st->out, 1.0f, rate, false);
        return true;
    }

    // ---------------------------------------------------------------- live streaming
    bool startStreaming (const StreamSettings& settings, std::string& error) override
    {
        if (live != nullptr) { error = "Already streaming"; return false; }
        auto st = std::make_shared<LiveStream>();
        st->settings = settings;
        if (! streaming::parseUrl (settings.url, st->url)) { error = "The server's address isn't an rtmp:// or rtmps:// address"; return false; }
        if (settings.key.empty()) { error = "There's no stream key"; return false; }
        {
            std::lock_guard l (lock);
            live = st;
        }
        connect (st);
        return true;
    }

    void connect (std::shared_ptr<LiveStream> st)
    {
        auto client = std::make_shared<RtmpClient>();
        {
            std::lock_guard l (st->configLock);
            st->client = client;
        }
        RtmpClient::Metadata meta;
        meta.width = st->settings.width;
        meta.height = st->settings.height;
        meta.fps = st->settings.fps;
        meta.videoKbps = st->settings.videoKbps;
        meta.audioKbps = st->settings.audioKbps;
        meta.sampleRate = project.settings.sampleRate;
        std::weak_ptr<LiveStream> weak = st;
        auto stillHere = alive;
        client->start (st->url, st->settings.key, meta,
            [this, weak, stillHere]
            {
                dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) if (auto s = weak.lock()) published (s); });
            },
            [this, weak, stillHere] (std::string why)
            {
                dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) if (auto s = weak.lock()) streamFailed (s, why); });
            });
    }

    // The server took the stream (the first time, or again after a reconnection): the encoders start (or the kept
    // configurations go again, and a key frame next)
    void published (const std::shared_ptr<LiveStream>& st)
    {
        if (st != live) return;
        st->state = (int) StreamStatus::State::live;
        st->message.clear();
        if (st->running.load())
        {
            std::lock_guard l (st->configLock);
            if (! st->videoConfig.empty()) st->client->sendVideo (0, st->videoConfig);
            if (! st->audioConfig.empty()) st->client->sendAudio (0, st->audioConfig);
            st->needKey = true;
            return;
        }
        const auto& set = st->settings;
        st->startHost = hostNow();
        // its Mix: every source lined up from now (their learned delays), after its channel, then its own Master
        for (const auto& a : project.audio)
        {
            TrackFeed tf;
            tf.audioId = a.id;
            tf.alignable = a.kind == AudioKind::input || (a.kind == AudioKind::testTone && (a.device.rfind ("noise", 0) == 0 || a.device.rfind ("synth", 0) == 0));
            if (auto it = feeds.find (a.id); it != feeds.end()) tf.feed = it->second;
            tf.channels = a.channels;
            tf.gain.store (std::pow (10.0, a.gainDb / 20.0));
            tf.mute.store (a.mute);
            const auto [pl, pr] = panGains (a.strip.pan);
            tf.left.store (pl);
            tf.right.store (pr);
            if (auto stage = stageOf (a.id); stage != nullptr) { tf.out = stage->out; tf.latency = stage->chain.latency(); }
            if (const auto* ring = tf.feed.ring.get())
            {
                const auto now = ring->hasClock() ? std::min (ring->indexAt (st->startHost), ring->written()) : ring->written();
                if (tf.alignable && a.alignMs >= 0.5 && project.settings.alignAudio)
                    tf.skip = (std::int64_t) std::llround (a.alignMs / 1000.0 * ring->rate());
                tf.ringStart = now + tf.skip;
            }
            st->tracks.push_back (tf);
        }
        st->master = std::make_unique<ChannelChain>();
        st->master->prepare (project.settings.sampleRate, 2, 4096);
        st->master->set (project.master.strip);
        {
            std::vector<std::shared_ptr<fx::Effect>> copies;
            std::vector<bool> on;
            for (const auto& slot : project.master.strip.plugins)
            {
                const auto it = plugins.find (slot.id);
                if (it == plugins.end()) continue;
                std::string why;
                std::shared_ptr<fx::Effect> copy (createAudioUnitEffect (slot.identifier, why));
                if (copy == nullptr) continue;
                copy->setState (it->second->getState());
                st->masterPlugins.push_back ({ it->second, copy });
                copies.push_back (copy);
                on.push_back (slot.on);
            }
            st->master->setPlugins (std::move (copies), std::move (on));
        }
        st->masterGain.store (project.master.mute ? 0.0 : std::pow (10.0, project.master.gainDb / 20.0));
        st->masterMono.store (project.master.mono);
        // the encoders: what they make goes to whichever client is sending now
        LiveStream* raw = st.get();
        auto deliver = [raw] (bool video, std::uint32_t ms, FlvBody body, bool config)
        {
            std::lock_guard l (raw->configLock);
            if (config) (video ? raw->videoConfig : raw->audioConfig) = body;
            if (raw->client == nullptr) return;
            if (video) raw->client->sendVideo (ms, std::move (body));
            else raw->client->sendAudio (ms, std::move (body));
        };
        st->video = std::make_unique<StreamVideoEncoder> (set.width, set.height, set.fps, set.videoKbps,
                                                          [deliver] (std::uint32_t ms, FlvBody b, bool c) { deliver (true, ms, std::move (b), c); });
        st->audio = std::make_unique<StreamAudioEncoder> (project.settings.sampleRate, set.audioKbps,
                                                          [deliver] (std::uint32_t ms, FlvBody b, bool c) { deliver (false, ms, std::move (b), c); });
        if (! st->video->ok() || ! st->audio->ok())
        {
            streamFailed (st, "The Mac's encoder couldn't start");
            return;
        }
        NSDictionary* attrs = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                 (id) kCVPixelBufferWidthKey: @(set.width), (id) kCVPixelBufferHeightKey: @(set.height),
                                 (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };
        CVPixelBufferPoolCreate (nullptr, nullptr, (__bridge CFDictionaryRef) attrs, &st->pool);
        st->running = true;
        // its sound: every 20 ms, on the drain queue
        streamTimer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, drainQueue);
        dispatch_source_set_timer (streamTimer, dispatch_time (DISPATCH_TIME_NOW, 0), 20 * NSEC_PER_MSEC, 2 * NSEC_PER_MSEC);
        std::weak_ptr<LiveStream> weak = st;
        const double rate = project.settings.sampleRate;
        dispatch_source_set_event_handler (streamTimer, ^{ @autoreleasepool { if (auto s = weak.lock()) streamSound (*s, rate); } });
        dispatch_resume (streamTimer);
    }

    void streamFailed (const std::shared_ptr<LiveStream>& st, const std::string& why)
    {
        if (st != live) return;
        st->message = why;
        if (! st->running.load())
        {
            // never got on air: say why and stop there (the dialog shows it)
            st->state = (int) StreamStatus::State::failed;
            return;
        }
        // on air before: try again every 3 s (the picture and sound wait), until it works or it's stopped
        st->state = (int) StreamStatus::State::reconnecting;
        std::weak_ptr<LiveStream> weak = st;
        auto stillHere = alive;
        dispatch_after (dispatch_time (DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            if (! stillHere->load()) return;
            if (auto s = weak.lock(); s != nullptr && s == live) connect (s);
        });
    }

    void stopStreaming() override
    {
        std::shared_ptr<LiveStream> st;
        {
            std::lock_guard l (lock);
            st = std::move (live);
            live.reset();
        }
        if (streamTimer != nullptr) { dispatch_source_cancel (streamTimer); streamTimer = nullptr; }
        dispatch_sync (drainQueue, ^{});
        if (st == nullptr) return;
        st->running = false;
        if (st->video != nullptr) st->video->flush();
        std::lock_guard l (st->configLock);
        if (st->client != nullptr) st->client->stop();
    }

    StreamStatus streamStatus() override
    {
        StreamStatus s;
        auto st = live;
        if (st == nullptr) return s;
        s.state = (StreamStatus::State) st->state.load();
        s.message = st->message;
        s.dropped = st->dropped.load();
        if (st->running.load()) s.seconds = hostNow() - st->startHost;
        std::shared_ptr<RtmpClient> client;
        {
            std::lock_guard l (st->configLock);
            client = st->client;
        }
        if (client != nullptr)
        {
            const double now = hostNow();
            const auto sent = client->sent();
            if (st->lastSentAt > 0 && now - st->lastSentAt >= 1.0)
            {
                const double k = (double) (sent - st->lastSent) * 8.0 / 1000.0 / (now - st->lastSentAt);
                st->kbps = st->kbps > 0 ? st->kbps + 0.5 * (k - st->kbps) : k;
                st->lastSent = sent;
                st->lastSentAt = now;
            }
            else if (st->lastSentAt <= 0) { st->lastSent = sent; st->lastSentAt = now; }
        }
        s.kbps = st->kbps;
        return s;
    }

    // (render thread) one picture into the stream: dropped while the upload is more than 2 s behind (then a key frame)
    void streamPicture (LiveStream& st, const RenderShot& rs, const std::vector<Frame>& frames, const ShotLook& look, double seconds)
    {
        if (seconds < 0 || st.pool == nullptr || st.video == nullptr) return;
        std::shared_ptr<RtmpClient> client;
        {
            std::lock_guard l (st.configLock);
            client = st.client;
        }
        const double perSecond = (st.settings.videoKbps + st.settings.audioKbps) * 1000.0 / 8.0;
        if (client == nullptr || ! client->publishing() || client->backlog() > perSecond * 2)
        {
            ++st.dropped;
            st.needKey = true;
            return;
        }
        if (seconds <= st.lastVideo) seconds = st.lastVideo + 0.001;
        CVPixelBufferRef pb = nullptr;
        if (CVPixelBufferPoolCreatePixelBuffer (nullptr, st.pool, &pb) != kCVReturnSuccess || pb == nullptr) return;
        compositor.render (scaledShot (rs.shot, st.settings.width, st.settings.height), frames, pb, &look);
        st.video->encode (pb, seconds, st.needKey.exchange (false));
        st.lastVideo = seconds;
        CVPixelBufferRelease (pb);
    }

    // (drain queue) the stream's sound: its Mix, then its Master, into the AAC encoder
    void streamSound (LiveStream& st, double rate)
    {
        if (! st.running.load() || st.audio == nullptr) return;
        std::vector<float> left, right;
        const int n = mixNext (st.tracks, rate, st.mixDone, hostNow() - st.startHost, left, right);
        if (n <= 0) return;
        applyMaster (st.master.get(), st.masterPlugins, (float) st.masterGain.load(), st.masterMono.load(), st.masterPeak, left, right, n);
        st.audio->push (left.data(), right.data(), n);
        st.mixDone += n;
    }

    // ---------------------------------------------------------------- monitoring
    void setMonitorShot (const std::string& id) override
    {
        if (id == monitorShot) return;
        monitorShot = id;
        updateMonitor();
    }
    std::vector<std::string> outputDevices() override { return Monitor::outputs(); }
    float takeMonitorPeak() override { return monitor.takePeak(); }
    std::string monitorProblem() const override { return monitorError; }

    void updateMonitor()
    {
        const auto& s = project.settings;
        const Shot* shot = nullptr;
        for (const auto& x : project.shots) if (x.id == monitorShot) shot = &x;
        if (! s.monitorOn || shot == nullptr)
        {
            monitor.stop();
            monitorError.clear();
            return;
        }
        monitorError.clear();
        if (! monitor.start (s.monitorDevice, monitorError)) return;
        const bool anySolo = std::any_of (project.audio.begin(), project.audio.end(), [] (const AudioSource& a) { return a.solo; });
        std::vector<Monitor::Input> ins;
        for (const auto& a : project.audio)
        {
            if (a.mute || (anySolo && ! a.solo)) continue;
            const auto it = feeds.find (a.id);
            if (it == feeds.end() || it->second.ring == nullptr) continue;
            Monitor::Input in;
            if (auto st = stageOf (a.id); st != nullptr)
            {
                in.ring = st->out;   // (after its channel)
                in.first = 0;
                in.count = st->channels;
            }
            else
            {
                in.ring = it->second.ring;
                in.first = it->second.first;
                in.count = a.channels == 1 ? 1 : std::min (2, it->second.count);
                if (a.channels == 1 && it->second.count == 2) in.count = 2;   // (a stereo source heard as it is)
            }
            in.gain = (float) std::pow (10.0, a.gainDb / 20.0);
            std::tie (in.left, in.right) = panGains (a.strip.pan);
            ins.push_back (in);
        }
        monitor.setInputs (std::move (ins), (float) std::pow (10.0, s.monitorDb / 20.0));
        const auto& m = project.master;
        monitor.setMaster (masterLive, m.mute ? 0.0f : (float) std::pow (10.0, m.gainDb / 20.0), m.mono);
    }

private:
    // The shot's microphone-like inputs (on different devices / clocks): the last few seconds of each (ending at
    // `now`) against the first. Each found one's delay against the earliest (ms; audio id -> ms; other sources on the
    // same device share it). Nothing unless at least two were found. Any thread.
    static std::map<std::string, double> measureDelays (const std::vector<TrackFeed>& tracks,
                                                        const std::map<AudioRing*, std::int64_t>& now)
    {
        std::map<std::string, double> out;
        struct Take { size_t track; std::vector<float> audio; double rate; };
        std::vector<Take> takes;
        std::set<AudioRing*> seen;
        const double seconds = 3.0;
        for (size_t k = 0; k < tracks.size(); ++k)
        {
            const auto& t = tracks[k];
            const auto& ring = t.feed.ring;
            if (! t.alignable || ring == nullptr || ! ring->running() || seen.count (ring.get()) > 0) continue;
            seen.insert (ring.get());
            const double rate = ring->rate();
            const int n = (int) (seconds * rate);
            const auto it = now.find (ring.get());
            if (it == now.end()) continue;
            const auto end = it->second;
            if (end - n < ring->oldest()) continue;
            Take take { k, std::vector<float> ((size_t) n, 0.0f), rate };
            std::vector<float> ch ((size_t) n);
            for (int c = 0; c < t.feed.count; ++c)
            {
                ring->read (t.feed.first + c, end - n, n, ch.data());
                for (int i = 0; i < n; ++i) take.audio[(size_t) i] += ch[(size_t) i] / (float) t.feed.count;
            }
            takes.push_back (std::move (take));
        }
        if (takes.size() < 2) return out;
        const auto& ref = takes[0];
        std::vector<double> delays (takes.size(), 0.0);   // seconds, against the first
        std::vector<bool> found (takes.size(), false);
        found[0] = true;
        int others = 0;
        for (size_t i = 1; i < takes.size(); ++i)
        {
            const auto b = align::resample (takes[i].audio, takes[i].rate, ref.rate);
            auto r = align::measure (ref.audio, b, (int) (0.5 * ref.rate));
            // (tonal sound, a synth: its waves match at many shifts; its loudness at one)
            if (! r.found) r = align::measureByLoudness (ref.audio, b, ref.rate, (int) (0.5 * ref.rate));
            if (! r.found) continue;
            delays[i] = r.lag / ref.rate;
            found[i] = true;
            ++others;
        }
        if (others == 0) return out;   // (nothing in common: the first alone says nothing)
        double earliest = 0;
        for (size_t i = 0; i < takes.size(); ++i) if (found[i]) earliest = std::min (earliest, delays[i]);
        for (size_t i = 0; i < takes.size(); ++i)
        {
            if (! found[i]) continue;
            const double ms = (delays[i] - earliest) * 1000.0;   // how much later than the earliest
            const auto& t = tracks[takes[i].track];
            for (const auto& o : tracks) if (o.feed.ring == t.feed.ring) out[o.audioId] = ms;
        }
        return out;
    }

    // At Record: the delays measured now taken out (the later, the more left out at its start)
    void align (std::vector<TrackFeed>& tracks, const std::map<AudioRing*, std::int64_t>& now)
    {
        for (auto& t : tracks) t.skip = 0;
        for (const auto& [id, ms] : measureDelays (tracks, now))
        {
            lastAlignment[id] = ms;
            for (auto& t : tracks)
                if (t.audioId == id && t.feed.ring != nullptr) t.skip = (std::int64_t) std::llround (ms / 1000.0 * t.feed.ring->rate());
        }
    }

    // While not recording: every 2 s, each shot's inputs are measured on their last 3 s (on its own queue); what's
    // found is kept (learnedAlignment), so a Record with nothing to hear just before it still knows the delays
    // (a device's delay doesn't change) and a camera's picture can follow its microphone.
    // A delay found: kept as the median of the last 7 finds (one 3 s stretch can be off by ~10 ms)
    void keepLearned (const std::string& id, double ms)
    {
        auto& h = learnedHistory[id];
        h.push_back (ms);
        if (h.size() > 7) h.erase (h.begin());
        auto sorted = h;
        std::sort (sorted.begin(), sorted.end());
        const size_t k = sorted.size() / 2;
        learned[id] = sorted.size() % 2 ? sorted[k] : (sorted[k - 1] + sorted[k]) / 2;
        learnedAt[id] = hostNow();
    }

    void learnAlignment()
    {
        if (learning || ! project.settings.alignAudio) return;   // (while recording too: a take's sound teaches the next)
        std::vector<std::vector<TrackFeed>> shots;
        std::map<AudioRing*, std::int64_t> now;
        const double host = hostNow();
        if (std::any_of (project.shots.begin(), project.shots.end(), [&] (const Shot& x) { return x.active || shown.count (x.id) > 0; }))
        {
            std::vector<TrackFeed> tracks;
            for (const auto& a : project.audio)
            {
                TrackFeed t;
                t.audioId = a.id;
                t.alignable = a.kind == AudioKind::input || (a.kind == AudioKind::testTone && (a.device.rfind ("noise", 0) == 0 || a.device.rfind ("synth", 0) == 0));
                if (auto it = feeds.find (a.id); it != feeds.end()) t.feed = it->second;
                if (t.alignable && t.feed.ring != nullptr && now.count (t.feed.ring.get()) == 0)
                {
                    const auto* ring = t.feed.ring.get();
                    now[t.feed.ring.get()] = ring->hasClock() ? std::min (ring->indexAt (host), ring->written()) : ring->written();
                }
                tracks.push_back (t);
            }
            if (std::count_if (tracks.begin(), tracks.end(), [] (const TrackFeed& t) { return t.alignable && t.feed.ring != nullptr; }) >= 2)
                shots.push_back (std::move (tracks));
        }
        if (shots.empty()) return;
        learning = true;
        if (learnQueue == nullptr) learnQueue = dispatch_queue_create ("wuvi.learn", DISPATCH_QUEUE_SERIAL);
        auto stillHere = alive;
        const int run = projectRun;
        dispatch_async (learnQueue, ^{
            std::map<std::string, double> found;
            for (const auto& tracks : shots)
                for (const auto& [id, ms] : measureDelays (tracks, now)) found[id] = ms;
            dispatch_async (dispatch_get_main_queue(), ^{
                if (! stillHere->load()) return;
                if (run == projectRun) for (const auto& [id, ms] : found) keepLearned (id, ms);
                learning = false;
            });
        });
    }

    void startTimer (int fps)
    {
        timerFps = fps;
        if (timer != nullptr) dispatch_source_cancel (timer);
        timer = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, renderQueue);
        dispatch_source_set_timer (timer, dispatch_time (DISPATCH_TIME_NOW, 0), NSEC_PER_SEC / (uint64_t) fps, NSEC_PER_MSEC);
        dispatch_source_set_event_handler (timer, ^{ @autoreleasepool { tick(); } });
        dispatch_resume (timer);
    }

    // The picture's time (host seconds; -1: no frame with a time): the moment its main source (the first visible camera,
    // else the newest frame) shows, less that source's extra delay: its Picture delay and its own microphone's
    // alignment (this take's; not recording: the last learned). From the tick's time and the source's smoothed age, so
    // the file's frames stay evenly spaced (a frame's own stamp jitters by up to a frame).
    double pictureTime (const RenderShot& rs, const std::vector<Frame>& frames, double host, double period, const Recording* rec)
    {
        int main = -1;
        for (size_t i = 0; i < frames.size(); ++i)
            if (frames[i] && frames[i].time > 0 && rs.shot.video[i].layer.visible && rs.shot.video[i].kind == VideoKind::camera)
            { main = (int) i; break; }
        if (main < 0)
            for (size_t i = 0; i < frames.size(); ++i)
                if (frames[i] && frames[i].time > 0 && (main < 0 || frames[i].time > frames[(size_t) main].time)) main = (int) i;
        if (main < 0) return -1;
        const auto& v = rs.shot.video[(size_t) main];
        const auto age = ages.find (rs.captures[(size_t) main].get());
        const bool camera = rs.captures[(size_t) main]->keepsHistory();
        // (a camera's frame taken is on average a whole frame older than its arrival age: half a frame behind on
        // purpose, half a frame between frames)
        const double shown = age != ages.end() && age->second.mean > -1 ? host - age->second.mean - (camera ? period : 0.0)
                                                                         : frames[(size_t) main].time;
        double lead = 0;
        if (rec != nullptr)
        {
            const auto it = rec->pictureLead.find (v.id);
            if (it != rec->pictureLead.end()) lead = it->second;
        }
        else if (const auto* mic = ownMicrophone (rs.audio, v)) lead = mic->alignMs / 1000.0;
        return shown - v.delayMs / 1000.0 - lead;
    }

    // The render thread, once a frame
    struct StillRequest { std::string shot; std::filesystem::path file; std::function<void (bool, std::string)> done; double asked = 0; };
    void takeScreenshot (const std::string& shotId, const std::filesystem::path& file,
                         std::function<void (bool, std::string)> done) override
    {
        std::lock_guard l (lock);
        stills.push_back ({ shotId, file, std::move (done), hostNow() });
    }

    // (render thread) a screenshot's answer, on the main thread
    void answerStill (StillRequest& r, bool ok, std::string error)
    {
        auto done = std::move (r.done);
        r.done = nullptr;   // (answered: once)
        auto stillHere = alive;
        dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load() && done) done (ok, error); });
    }

    void tick()
    {
        std::vector<RenderShot> shots;
        Recording* rec = nullptr;
        std::shared_ptr<LiveStream> stream;
        std::vector<StillRequest> asked;
        double t = 0;
        const double host = hostNow();
        {
            std::lock_guard l (lock);
            asked.swap (stills);
            shots = renderShots;
            rec = recording.get();
            stream = live;
            if (rec != nullptr) t = host - rec->startHost;
        }
        if (! shots.empty() && shots.front().projectRun != renderedRun)
        {
            held.clear();
            beats.clear();
            renderedRun = shots.front().projectRun;
        }
        ++ticks;
        const bool many = shots.size() > 2;
        std::map<VideoCapture*, Frame> taken;   // a capture used by several shots: its frame taken once
        busyNow = 0;
        const double period = 1.0 / std::max (1, timerFps);
        for (auto& rs : shots)
        {
            std::vector<Frame> frames;
            for (size_t i = 0; i < rs.captures.size(); ++i)
            {
                auto* cap = rs.captures[i].get();
                if (cap == nullptr) { frames.emplace_back(); continue; }
                auto it = taken.find (cap);
                if (it == taken.end())
                {
                    // how old a capture's frames are when they arrive, smoothed (a new frame's age, ignoring a still
                    // screen's old one)
                    auto& age = ages[cap];
                    const auto newest = cap->latest();
                    if (newest && newest.time > 0 && newest.time != age.lastTime)
                    {
                        age.lastTime = newest.time;
                        const double a = host - newest.time;
                        if (a > -0.05 && a < 0.25) age.mean = age.mean < -1 ? a : age.mean + 0.05 * (a - age.mean);
                    }
                    // a camera: the frame due half a frame behind its usual arrival, so each tick takes the next
                    // frame (not one twice, then one skipped, when their arrival jitters around the ticks)
                    Frame f = cap->keepsHistory() && age.mean > -1
                            ? cap->at (host - age.mean - 0.5 * period) : newest;
                    it = taken.emplace (cap, std::move (f)).first;
                    if (it->second)
                    {
                        std::lock_guard l (sizeLock);
                        sizes[videoKey (rs.shot.video[i], timerFps)] = { it->second.width(), it->second.height() };
                    }
                }
                frames.push_back (it->second);
            }
            // when this picture was taken, as the file places it (and Disco / Jazz move with it, not with the newest sound)
            const double pictureHost = pictureTime (rs, frames, host, period, rec);
            const ShotLook look = lookOf (rs, frames, pictureHost > 0 ? pictureHost : host, rec);
            if (rec != nullptr && rs.writer >= 0 && rs.writer < (int) rec->writers.size())
            {
                const double pts = pictureHost > 0 ? pictureHost - rec->startHost : t;
                auto& last = rec->lastPts[(size_t) rs.writer];
                const double due = last >= 0 ? std::max (pts, last + 0.5 / std::max (1, timerFps)) : pts;
                auto& w = *rec->writers[(size_t) rs.writer];
                if (due < 0) {}   // (taken before the recording began)
                else if (CVPixelBufferRef pb = w.newBuffer())
                {
                    Shot even = rs.shot;
                    even.width &= ~1;
                    even.height &= ~1;
                    compositor.render (even, frames, pb, &look);
                    if (w.appendVideo (pb, due)) last = due;
                    CVPixelBufferRelease (pb);
                }
            }
            // screenshots of this shot: its picture as the file has it
            for (auto& r : asked)
                if (r.done && r.shot == rs.shot.id)
                {
                    std::string error;
                    const bool ok = compositor.writePng (rs.shot, frames, r.file.string(), error, &look);
                    answerStill (r, ok, error);
                }
            // the live stream: this shot's picture at the stream's size, at its time from the stream's start
            if (stream != nullptr && stream->running.load() && rs.shot.id == stream->settings.shotId)
                streamPicture (*stream, rs, frames, look, (pictureHost > 0 ? pictureHost : host) - stream->startHost);
            // the Look panel's thumbnails: the main camera every 5 s (and at once for a shot that has none yet); never
            // while recording (the owner, 2026-12-14: much less often, and not while recording)
            bool firstOne = false;
            {
                std::lock_guard l (previewLock);
                firstOne = lookSources.count (rs.shot.id) == 0;
            }
            if (rs.preview && rec == nullptr && (firstOne || ticks % 150 == 7))
                if (auto src = lookSource (rs, frames, look); src.width > 0)
                {
                    std::lock_guard l (previewLock);
                    auto& slot = lookSources[rs.shot.id];
                    slot.first = std::move (src);
                    ++slot.second;
                }
            // the Layout section's small pictures, as the looks': every 5 s and not while recording, but at once for a
            // source that has none yet (or was just turned); one source a tick
            if (rs.preview) sourcePicture (rs, frames, look, rec != nullptr);
            // previews: every frame for one or two shots on screen, every other frame for a gallery
            if (rs.preview && (! many || ticks % 2 == 0))
            {
                eacp::Graphics::Image img;
                compositor.renderPreview (rs.shot, frames, rs.previewSide, img, &look);
                std::lock_guard l (previewLock);
                auto& slot = previews[rs.shot.id];
                slot.first = img;
                ++slot.second;
            }
        }
        std::erase_if (ages, [&] (const auto& e) { return taken.count (e.first) == 0; });   // (captures gone)
        matchBusy = busyNow > 0;
        // screenshots of a shot not drawn: asked again at the next picture, for up to 2 s
        std::vector<StillRequest> later;
        for (auto& r : asked)
            if (r.done)
            {
                if (host - r.asked < 2) later.push_back (std::move (r));
                else answerStill (r, false, "the shot isn't being drawn");
            }
        if (! later.empty())
        {
            std::lock_guard l (lock);
            for (auto& r : later) stills.push_back (std::move (r));
        }
    }

    // The drain thread: new sound into the tracks
    void drain (bool)
    {
        Recording* rec = nullptr;
        {
            std::lock_guard l (lock);
            rec = recording.get();
        }
        // (stopRecording waits for this drain before it takes the recording away)
        if (rec == nullptr || ! recordingFlag) return;
        drainInto (*rec, std::chrono::duration<double> (Clock::now() - rec->start).count());
    }

    // Where a track reads: its channel's output (its latency later), else the source itself
    static const AudioRing* readRing (const TrackFeed& t) { return t.out != nullptr ? t.out.get() : t.feed.ring.get(); }
    static std::int64_t readStart (const TrackFeed& t) { return t.ringStart + (t.out != nullptr ? t.latency : 0); }

    // Mix: every source (from its lined-up start, after its channel, at its fader and pan, unless muted) summed into
    // one stereo track at the project's rate (a source at another rate is resampled, linearly), then the Master (its
    // chain, mono switch, fader); the same mix into every writer (the sound is the project's). As much as every
    // running source can give; with none running, silence to keep time.
    // The Mix's next samples from `tracks` (each from its lined-up start, after its channel, at its fader and pan,
    // unless muted), at rate R, from sample `done`: as much as every running source can give (with none running,
    // silence up to `upTo` seconds, to keep time). Returns how many (0: none yet).
    static int mixNext (std::vector<TrackFeed>& tracks, double R, std::int64_t done, double upTo,
                        std::vector<float>& left, std::vector<float>& right)
    {
        std::int64_t can = std::numeric_limits<std::int64_t>::max();
        bool anyRunning = false;
        for (const auto& t : tracks)
        {
            const auto* ring = readRing (t);
            if (ring == nullptr || t.feed.ring == nullptr || ! t.feed.ring->running()) continue;
            anyRunning = true;
            const double ratio = ring->rate() / R;
            const auto held = ring->written() - readStart (t);   // ring samples since the take began
            can = std::min (can, (std::int64_t) std::floor ((held - 2) / ratio) - done);
        }
        if (! anyRunning) can = (std::int64_t) (upTo * R) - done;
        can = std::min<std::int64_t> (can, (std::int64_t) R * 2);
        if (can <= 0) return 0;
        const int n = (int) can;
        left.assign ((size_t) n, 0.0f);
        right.assign ((size_t) n, 0.0f);
        std::vector<float> a, b;
        for (auto& t : tracks)
        {
            const auto* ring = readRing (t);
            if (ring == nullptr || t.feed.ring == nullptr || ! t.feed.ring->running() || t.mute) continue;
            const double ratio = ring->rate() / R, gain = t.gain.load();
            const double gl = gain * t.left.load(), gr = gain * t.right.load();
            const auto first = (std::int64_t) std::floor (done * ratio);
            const int count = (int) ((std::int64_t) std::floor ((done + n - 1) * ratio) - first + 2);
            a.assign ((size_t) count, 0.0f);
            b.assign ((size_t) count, 0.0f);
            const auto from = readStart (t) + first;
            const bool fromChannel = t.out != nullptr;
            // (a channel's output has the source's own channels; the source itself: its feed's)
            const int have = fromChannel ? ring->channels() : t.feed.count;
            const int base = fromChannel ? 0 : t.feed.first;
            ring->read (base, from, count, a.data());
            const bool two = have >= 2;
            if (two) ring->read (base + 1, from, count, b.data());
            auto at = [&] (const std::vector<float>& x, int j)
            {
                const double p = (done + j) * ratio - (double) first;
                const int i = std::clamp ((int) p, 0, count - 2);
                const double f = p - i;
                return x[(size_t) i] + (x[(size_t) i + 1] - x[(size_t) i]) * f;
            };
            for (int j = 0; j < n; ++j)
            {
                if (t.channels == 2 && two)
                {
                    left[(size_t) j] += (float) (at (a, j) * gl);
                    right[(size_t) j] += (float) (at (b, j) * gr);
                }
                else
                {
                    const double v = two ? 0.5 * (at (a, j) + at (b, j)) : at (a, j);
                    left[(size_t) j] += (float) (v * gl);
                    right[(size_t) j] += (float) (v * gr);
                }
            }
            t.written = (std::int64_t) std::floor ((done + n) * ratio);
        }
        return n;
    }

    // The Master on a stretch of the Mix: its chain (its plug-ins' settings followed from the live ones), mono, fader
    static void applyMaster (ChannelChain* chain, std::vector<std::pair<std::shared_ptr<fx::Effect>, std::shared_ptr<fx::Effect>>>& plugins,
                             float gain, bool mono, std::atomic<float>& peakOut, std::vector<float>& left, std::vector<float>& right, int n)
    {
        if (chain != nullptr)
        {
            for (auto& [live, copy] : plugins) copyPluginParameters (*live, *copy);
            float* both[2] = { left.data(), right.data() };
            std::lock_guard l (chain->lock);
            chain->process (both, 2, n);
        }
        float peak = 0.0f;
        for (int j = 0; j < n; ++j)
        {
            if (mono) left[(size_t) j] = right[(size_t) j] = 0.5f * (left[(size_t) j] + right[(size_t) j]);
            left[(size_t) j] *= gain;
            right[(size_t) j] *= gain;
            peak = std::max (peak, std::max (std::abs (left[(size_t) j]), std::abs (right[(size_t) j])));
        }
        if (peak > peakOut.load()) peakOut.store (peak);
    }

    // Mix: every source summed into one stereo track at the project's rate, then the Master; the same mix into every
    // writer (the sound is the project's)
    void drainMix (Recording& rec, double upTo)
    {
        if (rec.writers.empty()) return;
        std::vector<float> left, right;
        const int n = mixNext (rec.tracks[0], rec.mixRate, rec.mixWritten[0], upTo, left, right);
        if (n <= 0) return;
        applyMaster (rec.master.get(), rec.masterPlugins, (float) rec.masterGain.load(), rec.masterMono.load(), rec.masterPeak, left, right, n);
        const float* ptrs[2] = { left.data(), right.data() };
        for (size_t w = 0; w < rec.writers.size(); ++w)
        {
            rec.writers[w]->appendAudio (0, ptrs, 2, n, rec.mixWritten[w]);
            rec.mixWritten[w] += n;
        }
    }

    // Separate: each source its own stereo track, after its channel, at its fader and pan. A mono source fills both
    // sides alike, never one side only, unless its pan says so (the owner, 2026-12-29). Not a mono track: tried, and an
    // editing app put it on the left side
    void drainInto (Recording& rec, double upTo)
    {
        if (rec.mix) { drainMix (rec, upTo); return; }
        for (size_t w = 0; w < rec.writers.size(); ++w)
            for (size_t k = 0; k < rec.tracks[w].size(); ++k)
            {
                auto& t = rec.tracks[w][k];
                const auto& ring = t.feed.ring;
                const auto* src = readRing (t);
                const double rate = ring != nullptr ? ring->rate() : 48000.0;
                const bool live = ring != nullptr && ring->running() && src != nullptr;
                std::int64_t available;
                if (live) available = src->written() - readStart (t) - t.written;
                else available = (std::int64_t) (upTo * rate) - t.written;   // nothing arriving: silence, to keep time
                available = std::min<std::int64_t> (available, (std::int64_t) rate * 2);
                if (available <= 0) continue;
                const int n = (int) available;
                scratch.resize (2);
                const float* ptrs[2] = { nullptr, nullptr };
                for (int c = 0; c < 2; ++c)
                {
                    auto& buf = scratch[(size_t) c];
                    buf.assign ((size_t) n, 0.0f);
                    if (live && ! t.mute)
                    {
                        const auto from = readStart (t) + t.written;
                        if (t.out != nullptr)
                            src->read (std::min (c, src->channels() - 1), from, n, buf.data());   // (its channel's output)
                        else if (t.channels == 1 && t.feed.count == 2)
                        {
                            // mono from a stereo source: both sides together
                            tmp.resize ((size_t) n);
                            ring->read (t.feed.first, from, n, buf.data());
                            ring->read (t.feed.first + 1, from, n, tmp.data());
                            for (int i = 0; i < n; ++i) buf[(size_t) i] = 0.5f * (buf[(size_t) i] + tmp[(size_t) i]);
                        }
                        else
                            ring->read (t.feed.first + std::min (c, t.feed.count - 1), from, n, buf.data());
                        if (const double gain = t.gain.load() * (c == 0 ? t.left.load() : t.right.load()); gain != 1.0)
                            for (auto& s : buf) s = (float) (s * gain);
                    }
                    ptrs[c] = buf.data();
                }
                rec.writers[w]->appendAudio ((int) k, ptrs, 2, n, t.written);
                t.written += n;
            }
    }

    // the mixer's channels (stages: the channel thread reads them under stageLock); the plug-ins (main thread)
    std::map<std::string, std::shared_ptr<ChannelStage>> stages;
    std::mutex stageLock;
    std::shared_ptr<ChannelChain> masterLive;                       // monitoring's Master
    std::map<std::string, std::shared_ptr<fx::Effect>> plugins;    // slot id -> its plug-in
    std::map<std::string, std::string> pluginIds;                   // slot id -> the identifier loaded (or tried)
    std::map<std::string, std::string> stagePlugins;                // channel id -> the plug-ins its chain has (a key)
    dispatch_queue_t channelQueue = nullptr;
    dispatch_source_t channelTimer = nullptr;

    // main thread
    Project project;
    std::set<std::string> shown;
    InputStreams inputs;
    std::map<std::string, std::shared_ptr<VideoCapture>> videos;
    std::map<std::string, std::unique_ptr<screen::AudioCapture>> screenAudio;
    std::map<std::string, std::unique_ptr<testsources::Tone>> tones;
    std::map<std::string, Feed> feeds;
    std::map<std::string, std::string> problems, sourceKeys;
    std::map<std::string, int> previewSides;
    std::map<std::string, double> lastAlignment;
    std::filesystem::path lastPlace;   // the last take's folder, or its lone file
public:
    std::filesystem::path lastTake() const override { return lastPlace; }
private:
    Monitor monitor;
    std::string monitorShot, monitorError;   // audio source id -> ms taken out at the last Record

    // shared with the render / drain threads
    mutable std::mutex lock;
    std::vector<RenderShot> renderShots;
    std::unique_ptr<Recording> recording;
    std::shared_ptr<LiveStream> live;   // (under `lock` for the render thread)
    std::vector<StillRequest> stills;   // screenshots asked for (under `lock`)
    dispatch_source_t streamTimer = nullptr;
    std::atomic<bool> recordingFlag { false };
    std::mutex previewLock;
    std::map<std::string, std::pair<eacp::Graphics::Image, std::uint64_t>> previews;
    std::map<std::string, std::pair<LookSource, std::uint64_t>> lookSources;   // (previewLock)
    std::map<std::string, std::pair<SourcePicture, std::uint64_t>> sourcePictures;   // by source id (previewLock)
    std::mutex sizeLock;
    std::map<std::string, std::pair<int, int>> sizes;

    // render thread
    Compositor compositor;
    // Match, held (per shot): the cameras it was worked out for, their pictures summed while it's worked out, then
    // the result (each camera's stats after evening out, its fix, the reference)
    struct Held
    {
        std::string key;
        std::map<std::string, std::vector<look::Rgb>> sums;
        std::map<std::string, int> counts;
        int waited = 0;
        bool frozen = false;
        // what was worked out, by camera (its source's id: a picture's place in the shot changes, the owner 2026-12-21:
        // a look had moved onto a screen), and Look's light correction. The latest one is used while another set of
        // cameras is worked out; every set seen is kept (a camera muted and shown again: at once as it was)
        struct Result { std::map<std::string, look::ColourFix> fixes; look::ColourFix light; };
        std::optional<Result> latest;
        std::map<std::string, Result> known;   // (by key)
        // worked out away from the render thread (finding the faces takes 0.2-0.6 s on an M1 Ultra, the first time
        // most): the job's inputs (each camera's averaged pixels and a picture to find its face in), then its result
        struct Job
        {
            std::vector<std::string> ids;
            std::vector<std::vector<look::Rgb>> pixels;
            std::vector<Frame> pictures;
            std::atomic<bool> done { false };
            std::vector<look::Stats> list;
            std::vector<look::ColourFix> fixes;
            int reference = -1;
        };
        std::shared_ptr<Job> job;
    };
    std::map<std::string, Held> held;   // (the render thread's)
    int busyNow = 0;                     // (the render thread's: shots whose Match is being worked out, this tick)
    std::atomic<bool> matchBusy { false };
    bool matching() const override { return matchBusy.load(); }

    // The face in a picture, by its shape (macOS's face finder: the largest one), 0..1 from the top-left
    static look::Face findFace (const Frame& f)
    {
        look::Face face;
        if (! f) return face;
        @autoreleasepool
        {
            VNDetectFaceRectanglesRequest* req = [VNDetectFaceRectanglesRequest new];
            VNImageRequestHandler* h = [[VNImageRequestHandler alloc] initWithCVPixelBuffer: f.get() options: @{}];
            if (! [h performRequests: @[req] error: nil]) return face;
            double best = 0;
            for (VNFaceObservation* o in req.results)
            {
                const CGRect b = o.boundingBox;   // (0..1, from the bottom-left)
                if (b.size.width * b.size.height > best)
                {
                    best = b.size.width * b.size.height;
                    face = { b.origin.x, 1 - b.origin.y - b.size.height, b.size.width, b.size.height };
                }
            }
        }
        return face;
    }
    // What Match found and decided, for a look afterwards (~/Library/Logs/Wuvi/Match <date>.json, only the last 10
    // kept): each camera's face, its evening out, its stats after it, Match's curve and tints, and its averaged 64 x 36
    // grid (so the working out can be repeated away from the cameras)
    static void logMatch (const Held::Job& job, const std::vector<look::Face>& faces, const std::vector<look::Range>& ranges)
    {
        const char* home = std::getenv ("HOME");
        const char* other = std::getenv ("WUVI_LOG_DIR");
        if (home == nullptr && other == nullptr) return;
        std::error_code ec;
        const auto dir = other != nullptr ? std::filesystem::path (other) : std::filesystem::path (home) / "Library" / "Logs" / "Wuvi";
        std::filesystem::create_directories (dir, ec);
        auto rgb = [] (const look::Rgb& c) { char b[64]; std::snprintf (b, sizeof b, "[%.3f,%.3f,%.3f]", c[0], c[1], c[2]); return std::string (b); };
        std::string j = "{\"reference\":" + std::to_string (job.reference) + ",\"cameras\":[";
        for (size_t k = 0; k < job.list.size(); ++k)
        {
            const auto& f = faces[k];
            const auto& r = ranges[k];
            const auto& st = job.list[k];
            const auto& fx = job.fixes[k];
            char b[512];
            std::snprintf (b, sizeof b, "%s{\"face\":[%.3f,%.3f,%.3f,%.3f],\"gamma\":%.3f,\"contrast\":%.3f,\"saturation\":%.3f,\"skinShare\":%.3f,",
                           k > 0 ? "," : "", f.x, f.y, f.w, f.h, r.gamma, r.contrast, r.saturation, st.skinShare);
            j += b;
            j += "\"skin\":" + rgb (st.skin) + ",\"clothes\":" + rgb (st.clothes) + ",\"mean\":" + rgb (st.mean) + ",\"curve\":[";
            for (size_t i = 0; i < fx.curve.size(); ++i) { std::snprintf (b, sizeof b, "%s[%.3f,%.3f]", i ? "," : "", fx.curve[i][0], fx.curve[i][1]); j += b; }
            j += "],\"tints\":[";
            for (size_t i = 0; i < fx.tints.size(); ++i) j += (i ? "," : "") + std::string ("[") + std::to_string (fx.tints[i].first) + "," + rgb (fx.tints[i].second) + "]";
            j += "],\"grid\":[";
            for (size_t i = 0; i < job.pixels[k].size(); ++i) j += (i ? "," : "") + rgb (job.pixels[k][i]);
            j += "]}";
        }
        j += "]}\n";
        const auto stamp = naming::takeFolderName (std::chrono::system_clock::now());
        std::ofstream (dir / ("Match " + stamp.substr (std::min<size_t> (5, stamp.size())) + ".json")) << j;
        // only the last 10
        std::vector<std::filesystem::path> logs;
        for (const auto& e : std::filesystem::directory_iterator (dir, ec))
            if (e.path().filename().string().rfind ("Match ", 0) == 0) logs.push_back (e.path());
        std::sort (logs.begin(), logs.end());
        for (size_t i = 0; i + 10 < logs.size(); ++i) std::filesystem::remove (logs[i], ec);
    }
    // (a background queue) Match worked out: each camera evened out on its own (by its face, when one is found), then
    // the cameras matched
    static void workOutMatch (Held::Job& job)
    {
        std::vector<look::Range> ranges;
        std::vector<look::Face> faces;
        const bool several = job.pixels.size() >= 2;
        for (size_t k = 0; k < job.pixels.size(); ++k)
        {
            auto px = job.pixels[k];
            const auto face = several ? findFace (job.pictures[k]) : look::Face {};
            const auto r = several ? look::evenOut (px, sampleCols, face) : look::Range {};
            for (auto& q : px) q = r.apply (q);
            job.list.push_back (look::measure (px, sampleCols, face));
            ranges.push_back (r);
            faces.push_back (face);
        }
        job.fixes.assign (job.list.size(), {});
        job.reference = job.list.size() == 1 ? 0 : -1;
        if (several)
        {
            job.reference = look::matchReference (job.list);
            job.fixes = look::matchCameras (job.list, job.reference);
        }
        for (size_t k = 0; k < job.fixes.size(); ++k) job.fixes[k].range = ranges[k];
        job.pictures.clear();
        if (several) logMatch (job, faces, ranges);
        job.done = true;
    }

    // A shot's camera colour (Core/Look): worked out once when it's turned on (see Held), from a 64 x 36 grid of each
    // camera's picture. Match (on by itself, or because Look is on): the best-looking camera kept, the others brought to it. Look on:
    // then one light correction for all (measured on that reference camera), then the preset. Cameras only (and test
    // patterns).
    ShotLook lookOf (const RenderShot& rs, const std::vector<Frame>& frames, double pictureHost, const Recording* rec)
    {
        ShotLook out;
        const auto& shot = rs.shot;
        const auto& cl = rs.look;
        // the cameras shown (a muted one takes no part in matching, the owner 2026-12-21); by source, in any order
        std::vector<size_t> cams;
        std::vector<std::string> parts;
        for (size_t i = 0; i < shot.video.size() && i < frames.size(); ++i)
        {
            const auto& v = shot.video[i];
            if (! takesLook (v) || ! v.layer.visible) continue;
            cams.push_back (i);
            parts.push_back (v.id + "|" + v.device + "|" + std::to_string (v.modeW) + "x" + std::to_string (v.modeH) + ";");
        }
        std::sort (parts.begin(), parts.end());
        std::string key;
        for (const auto& part : parts) key += part;
        if (! cl.lookOn && ! cl.matchOn) held.erase (shot.id);
        // (Disco / Jazz run on their own too, the owner 2026-12-15: then the cameras keep their colour, only the moves;
        // the knobs too, the owner 2026-12-21: then on each camera as it is)
        const look::Adjust knobs { cl.lookBrightness, cl.lookContrast, cl.lookHue, cl.lookSaturation,
                                   cl.lookHighlights, cl.lookMidtones, cl.lookShadows, cl.lookBlacks };
        const bool worked = ! cams.empty() && (cl.lookOn || (cl.matchOn && cams.size() >= 2));
        const bool colourOn = worked || (! cams.empty() && ! knobs.none()), beatOn = cl.beat != "off";
        if (! colourOn && ! beatOn) { beats.erase (shot.id); return out; }
        out.on = true;
        out.colour = colourOn;
        out.preset = cl.lookOn ? cl.look : std::string ("natural");
        out.fixes.resize (shot.video.size());
        if (! worked)
        {
            for (auto i : cams) out.fixes[i].emplace();   // (the knobs and / or the moves only)
        }
        else
        {
            // worked out ONCE (the owner, 2026-12-18: "calculate the matching once, then apply until match cameras is
            // off"): over the first half second (4 looks, 4 pictures apart, averaged; the sums and the sums only: a few ms) each camera is evened out on its own
            // (look::evenOut: its darks, brights, middle and colour strength), then Match compares the evened pictures;
            // the result is held until Match / Look is turned off or the cameras change (another camera, device or size)
            auto& h = held[shot.id];
            if (h.key != key)
            {
                Held fresh;
                fresh.key = key;
                fresh.latest = std::move (h.latest);
                fresh.known = std::move (h.known);
                if (const auto it = fresh.known.find (key); it != fresh.known.end()) { fresh.latest = it->second; fresh.frozen = true; }
                h = std::move (fresh);
            }
            if (! h.frozen && h.job == nullptr && ticks % 4 == 0)
            {
                bool all = true;
                for (auto i : cams)
                {
                    const auto& id = shot.video[i].id;
                    if (frames[i])
                        if (auto px = samplePixels (frames[i]); ! px.empty())
                        {
                            auto& sum = h.sums[id];
                            if (sum.size() != px.size()) { sum.assign (px.size(), {}); h.counts[id] = 0; }
                            for (size_t k = 0; k < px.size(); ++k) for (size_t c = 0; c < 3; ++c) sum[k][c] += px[k][c];
                            ++h.counts[id];
                        }
                    if (h.counts[id] < 4) all = false;
                }
                ++h.waited;
                // all seen 4 times; or after about 2 s, those that were seen (a camera with no picture is left as it is)
                if (h.job == nullptr && (all || (h.waited >= 15 && ! h.sums.empty())))
                {
                    auto job = std::make_shared<Held::Job>();
                    for (auto i : cams)
                    {
                        const auto& id = shot.video[i].id;
                        const int n = h.counts[id];
                        if (n <= 0) continue;
                        auto px = h.sums[id];
                        for (auto& q : px) for (auto& c : q) c /= n;
                        job->ids.push_back (id);
                        job->pixels.push_back (std::move (px));
                        job->pictures.push_back (frames[i]);
                    }
                    h.job = job;
                    h.sums.clear();
                    dispatch_async (dispatch_get_global_queue (QOS_CLASS_USER_INITIATED, 0), ^{ workOutMatch (*job); });
                }
            }
            if (! h.frozen && h.job != nullptr && h.job->done.load())
            {
                Held::Result r;
                for (size_t k = 0; k < h.job->ids.size(); ++k) r.fixes[h.job->ids[k]] = h.job->fixes[k];
                if (h.job->reference >= 0) r.light = look::lightFix (h.job->list[(size_t) h.job->reference]);
                h.known[key] = r;
                h.latest = std::move (r);
                h.frozen = true;
                h.job.reset();
            }
            if (! h.frozen) ++busyNow;
            if (h.latest)
            {
                for (auto i : cams)
                {
                    const auto it = h.latest->fixes.find (shot.video[i].id);
                    out.fixes[i] = it != h.latest->fixes.end() ? it->second : look::ColourFix {};   // (a new one: its own colours till then)
                }
                if (cl.lookOn) out.common = h.latest->light;
            }
        }
        out.adjust = knobs;
        if (beatOn) out.beat = beatOf (rs, pictureHost, rec);
        else beats.erase (shot.id);
        return out;
    }
    // Disco / Jazz (the owner, 2026-12-14): the shot's sound (its sources, after their faders; muted ones left out),
    // each source's new samples since the last frame heard by its own look::BeatEars (a kick, or a snare's body and
    // crack together: tuned on the owner's album), an attack in any of them counting; look::BeatFollower then says
    // when to move (at least 120 ms apart). Disco moves at each attack, Jazz at every
    // second; a move: new brightness, contrast, hue and saturation at random (around the knobs): Disco at once, Jazz
    // gliding (120 ms, most of it at the start). (The owner, 2026-12-14: less lag - Disco eased over 60 ms and Jazz
    // over 250 ms, both slow to start.)
    struct Beat
    {
        look::BeatFollower ears;
        struct Ear { const AudioRing* ring = nullptr; int first = 0; std::int64_t next = -1; look::BeatEars ears; };
        std::vector<Ear> sounds;   // (per audio source: where it was read up to, its filters)
        double changedAt = -1;
        std::deque<double> heard;   // attacks heard, by when their sound was captured, not yet reached by the picture
        look::Adjust from, to;
        std::uint32_t seed = 12345;
        double random()   // -1 .. 1 (a small generator of its own: the render thread's, no locks)
        {
            seed = seed * 1664525u + 1013904223u;
            return (double) (seed >> 8) / (double) (1u << 24) * 2 - 1;
        }
    };
    std::map<std::string, Beat> beats;   // (the render thread's)
    std::vector<float> beatScratch, beatChannel;
    // (the owner, 2026-12-15: in a take the moves came ~145 ms before the drums. The picture shown at a tick was taken
    // that much earlier - a camera's arrival, its Picture delay, its microphone's alignment - and the file puts it
    // there, but the moves followed the newest sound. Now each attack is timed by when its sound was captured (less
    // that input's alignment, as the file places it) and the move waits until the picture reaches that moment.)
    look::Adjust beatOf (const RenderShot& rs, double pictureHost, const Recording* rec)
    {
        auto& b = beats[rs.shot.id];
        const double now = hostNow(), period = 1.0 / std::max (1, timerFps);
        if (b.sounds.size() != rs.sounds.size()) b.sounds.resize (rs.sounds.size());
        for (size_t k = 0; k < rs.sounds.size(); ++k)
        {
            const auto& s = rs.sounds[k];
            const auto* ring = s.feed.ring.get();
            if (ring == nullptr) continue;
            auto& ear = b.sounds[k];
            if (ear.ring != ring || ear.first != s.feed.first) ear = { ring, s.feed.first, -1, look::BeatEars (ring->rate()) };
            // its new samples (a first look, or a long gap: the last frame's worth), its channels mixed
            const auto end = ring->written();
            std::int64_t from = ear.next;
            if (from < 0 || end - from > (std::int64_t) (ring->rate() * 0.25)) from = end - (std::int64_t) (ring->rate() * period);
            const int n = (int) std::clamp<std::int64_t> (end - from, 0, 16384);
            ear.next = end;
            if (n <= 0) continue;
            beatScratch.assign ((size_t) n, 0.f);
            beatChannel.resize ((size_t) n);
            const float g = (float) (s.gain / s.feed.count);   // (its fader; its channels mixed)
            for (int c = 0; c < s.feed.count; ++c)
            {
                ring->read (s.feed.first + c, from, n, beatChannel.data());
                for (int i = 0; i < n; ++i) beatScratch[(size_t) i] += beatChannel[(size_t) i] * g;
            }
            const int at = ear.ears.hearAt (beatScratch.data(), n);
            if (at < 0) continue;
            // when that sound was captured, as the file places it (an input lined up later starts later in the file)
            double alignMs = s.alignMs;
            if (rec != nullptr) { const auto u = rec->usedMs.find (s.id); alignMs = u != rec->usedMs.end() ? u->second : 0.0; }
            const double heardAt = ring->hasClock() ? ring->timeOf (from + at) - alignMs / 1000.0 : now;
            b.heard.push_back (heardAt);
        }
        std::sort (b.heard.begin(), b.heard.end());
        // the attacks the picture has reached (one heard more than a second ago goes anyway: the picture's time would be off)
        b.ears.jazz = rs.look.beat == "jazz";
        while (! b.heard.empty() && (b.heard.front() <= pictureHost || b.heard.front() < now - 1.0))
        {
            const double at = b.heard.front();
            b.heard.pop_front();
            if (b.ears.feed (true, at))
            {
                b.from = easedBeat (b, rs.look.beat, pictureHost);
                b.to = { 0.35 * b.random(), 0.45 * b.random(), 0.6 * b.random(), 0.5 * b.random() };
                b.changedAt = at;
            }
        }
        return easedBeat (b, rs.look.beat, pictureHost);
    }
    static look::Adjust easedBeat (const Beat& b, const std::string& mode, double now)
    {
        if (b.changedAt < 0) return {};
        if (mode != "jazz") return b.to;   // Disco: at once
        const double t = std::clamp ((now - b.changedAt) / 0.12, 0.0, 1.0), k = 1 - (1 - t) * (1 - t) * (1 - t);   // (fast at first)
        auto mix = [k] (double a, double c) { return a + (c - a) * k; };
        return { mix (b.from.brightness, b.to.brightness), mix (b.from.contrast, b.to.contrast), mix (b.from.hue, b.to.hue),
                 mix (b.from.saturation, b.to.saturation) };
    }

    // The next source of the shot that is due for a new small picture (SourcePicture)
    void sourcePicture (const RenderShot& rs, const std::vector<Frame>& frames, const ShotLook& look, bool recordingNow)
    {
        for (size_t i = 0; i < rs.shot.video.size() && i < frames.size(); ++i)
        {
            const auto& v = rs.shot.video[i];
            if (v.kind == VideoKind::text || ! frames[i]) continue;
            bool due = ! recordingNow && (ticks + 7 * (std::uint64_t) i) % 150 == 77;
            if (! due)
            {
                std::lock_guard l (previewLock);
                const auto it = sourcePictures.find (v.id);
                due = it == sourcePictures.end() || it->second.first.rotation != v.layer.rotation;
            }
            if (! due) continue;
            // a shot of this picture alone, at its own size
            Shot whole;
            whole.width = frames[i].width();
            whole.height = frames[i].height();
            if (v.layer.rotation == 90 || v.layer.rotation == 270) std::swap (whole.width, whole.height);
            whole.video = { v };
            whole.video[0].layer = {};
            whole.video[0].layer.w = whole.width;
            whole.video[0].layer.h = whole.height;
            whole.video[0].layer.rotation = v.layer.rotation;
            ShotLook its = look;
            its.beat = {};   // (Disco / Jazz: not in a still)
            its.fixes = { i < look.fixes.size() ? look.fixes[i] : std::nullopt };
            SourcePicture p;
            p.rotation = v.layer.rotation;
            compositor.renderPreview (whole, { frames[i] }, 320, p.image, &its);
            std::lock_guard l (previewLock);
            auto& slot = sourcePictures[v.id];
            slot.first = std::move (p);
            ++slot.second;
            return;
        }
    }

    // The shot's main camera (the largest shown) as a small picture for the Look panel: after its Match fix, with the
    // light correction measured on it (none: no camera, or no picture yet)
    LookSource lookSource (const RenderShot& rs, const std::vector<Frame>& frames, const ShotLook& look)
    {
        LookSource out;
        const auto& shot = rs.shot;
        int main = -1;
        double biggest = -1;
        for (size_t i = 0; i < shot.video.size() && i < frames.size(); ++i)
        {
            const auto& v = shot.video[i];
            if (! takesLook (v) || ! frames[i] || ! v.layer.visible) continue;
            if (v.layer.w * v.layer.h > biggest) { biggest = v.layer.w * v.layer.h; main = (int) i; }
        }
        if (main < 0) return out;
        CVPixelBufferRef pb = frames[(size_t) main].get();
        if (pb == nullptr || CVPixelBufferGetPixelFormatType (pb) != kCVPixelFormatType_32BGRA) return out;
        constexpr int w = 128, h = 72;
        out.pixels.reserve (w * h);
        CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
        const auto* base = (const std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
        const size_t row = CVPixelBufferGetBytesPerRow (pb);
        const int fw = (int) CVPixelBufferGetWidth (pb), fh = (int) CVPixelBufferGetHeight (pb);
        if (base != nullptr)
        {
            // the middle 16:9 of the frame (a tall camera's middle), each thumbnail pixel the mean of a 2 x 2 patch
            const double sw = std::min ((double) fw, fh * 16.0 / 9.0), sh = sw * 9.0 / 16.0, x0 = (fw - sw) / 2, y0 = (fh - sh) / 2;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    look::Rgb sum {};
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx)
                        {
                            const int px = std::clamp ((int) (x0 + (x + 0.25 + dx * 0.5) * sw / w), 0, fw - 1);
                            const int py = std::clamp ((int) (y0 + (y + 0.25 + dy * 0.5) * sh / h), 0, fh - 1);
                            const auto* p = base + (size_t) py * row + (size_t) px * 4;
                            sum[0] += p[2]; sum[1] += p[1]; sum[2] += p[0];
                        }
                    out.pixels.push_back ({ sum[0] / 1020.0, sum[1] / 1020.0, sum[2] / 1020.0 });
                }
        }
        CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
        if (out.pixels.size() != (size_t) (w * h)) { out.pixels.clear(); return out; }
        if (look.on && (size_t) main < look.fixes.size() && look.fixes[(size_t) main])
            for (auto& p : out.pixels) p = look.fixes[(size_t) main]->apply (p);
        // Look on: the very correction the shot uses (measured on Match's reference camera); off: what it would be
        out.light = rs.look.lookOn && look.on ? look.common : look::lightFix (look::measure (out.pixels, w));
        out.width = w;
        out.height = h;
        return out;
    }
    // A frame's colour, from a grid of its pixels (BGRA)
    static constexpr int sampleCols = 64;
    // a 64 x 36 grid of the picture's pixels (a face and the clothes below it, even in a small camera)
    static std::vector<look::Rgb> samplePixels (const Frame& f)
    {
        CVPixelBufferRef pb = f.get();
        if (pb == nullptr || CVPixelBufferGetPixelFormatType (pb) != kCVPixelFormatType_32BGRA) return {};
        std::vector<look::Rgb> px;
        constexpr int cols = sampleCols, rows = 36;   // (a face and the clothes below it, even in a small camera)
        px.reserve (cols * rows);
        CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
        const auto* base = (const std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
        const size_t row = CVPixelBufferGetBytesPerRow (pb);
        const int w = (int) CVPixelBufferGetWidth (pb), h = (int) CVPixelBufferGetHeight (pb);
        if (base != nullptr)
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < cols; ++x)
                {
                    const auto* p = base + (size_t) ((y * 2 + 1) * h / (rows * 2)) * row + (size_t) ((x * 2 + 1) * w / (cols * 2)) * 4;
                    px.push_back ({ p[2] / 255.0, p[1] / 255.0, p[0] / 255.0 });
                }
        CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
        return px;
    }
    struct Age { double mean = -2; double lastTime = -1; };   // a capture's frames' age on arrival (s; -2: not yet)
    std::map<VideoCapture*, Age> ages;
    std::uint64_t ticks = 0;
    std::vector<std::vector<float>> scratch;
    std::vector<float> tmp;

    dispatch_queue_t renderQueue = nullptr, drainQueue = nullptr, measureQueue = nullptr;
    dispatch_source_t measureTimer = nullptr;   // (main thread)
    dispatch_queue_t learnQueue = nullptr;
    dispatch_source_t learnTimer = nullptr;
    dispatch_source_t micTimer = nullptr;
    bool micWaiting = false, micAsked = false;
    bool learning = false;
    std::map<std::string, double> learned;      // audio id -> ms, found in the background (main thread)
    std::map<std::string, double> learnedAt;    // audio id -> when (host seconds)
    std::map<std::string, std::vector<double>> learnedHistory;   // audio id -> the last finds (ms)
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);   // (false once closing)
    dispatch_source_t timer = nullptr, drainTimer = nullptr;
    int timerFps = 0;
};

std::unique_ptr<Engine> Engine::create() { return std::make_unique<MacEngine>(); }
} // namespace wuvi
