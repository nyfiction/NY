// Cameras, capture cards and iPhones (Continuity Camera) through eacp's Camera (AVFoundation on macOS; it has a
// Windows side too). The compositor takes each camera's latest frame zero-copy (its CVPixelBuffer).
#include "Capture.h"
#include <eacp/Camera/Camera.h>
#import <AVFoundation/AVFoundation.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <tuple>
#include <mutex>

namespace wuvi::cameras
{
namespace
{
std::optional<eacp::Cameras::CameraDevice> find (const std::string& id)
{
    for (auto& d : eacp::Cameras::Camera::devices())
        if (d.id == id) return d;
    return std::nullopt;
}

Permission convert (AVAuthorizationStatus s);

// The mode a camera is opened in: 16:9 first (the owner, 2026-12-17: an M4 MacBook Pro's camera came up 1080 x 1080,
// its square modes being larger), then the most pixels up to 4K, keeping up with `fps` if one does (fps 0: any).
// A camera with no 16:9 mode: its largest that keeps up.
std::pair<int, int> bestMode (const eacp::Cameras::CameraDevice& device, int fps)
{
    int bestW = 0, bestH = 0;
    bool bestWide = false, bestKeepsUp = false;
    for (const auto& f : eacp::Cameras::Camera::supportedFormats (device))
    {
        if (f.width <= 0 || f.height <= 0 || f.width * f.height > 3840 * 2160) continue;
        const bool wide = std::abs ((double) f.width / f.height - 16.0 / 9.0) < 0.02;
        const bool keepsUp = fps <= 0 || f.maxFrameRate >= fps - 0.1;
        const auto rank = std::make_tuple (wide, keepsUp, f.width * f.height);
        if (bestW == 0 || rank > std::make_tuple (bestWide, bestKeepsUp, bestW * bestH))
        {
            bestW = f.width; bestH = f.height; bestWide = wide; bestKeepsUp = keepsUp;
        }
    }
    return { bestW, bestH };
}

class CameraVideo : public VideoCapture
{
public:
    // Opened at once when it may; otherwise it keeps trying every second (on the main queue) until the camera is
    // allowed and connected (the owner, 2026-12-15: on another Mac the camera stayed unreachable after allowing it in
    // System Settings: the capture had given up when it was made). Never asked yet: macOS asks now.
    CameraVideo (const std::string& cameraId, int framesPerSecond, int width, int height)
        : id (cameraId), fps (framesPerSecond), wantW (width), wantH (height) { tryOpen(); }
    ~CameraVideo() override
    {
        alive->store (false);
        camera.stop();
        camera.setFrameCallback ({});
    }

    Frame latest() override { return slot.get(); }
    Frame at (double host) override { return slot.at (host); }
    bool keepsHistory() const override { return true; }
    std::string problem() const override { std::lock_guard<std::mutex> l (lock); return why; }

private:
    std::string id;
    int fps;
    int wantW = 0, wantH = 0;   // the mode chosen (0: Auto)
    FrameSlot slot { 4 };   // (a few: the render picks the one due; AVFoundation lends them from a pool too)
    eacp::Cameras::Camera camera;
    mutable std::mutex lock;
    std::string why;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    void setProblem (std::string w) { std::lock_guard<std::mutex> l (lock); why = std::move (w); }

    // calls tryOpen again later on the main queue, unless this capture is gone by then
    void again (double seconds)
    {
        auto stillHere = alive;
        dispatch_after (dispatch_time (DISPATCH_TIME_NOW, (int64_t) (seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            if (stillHere->load()) tryOpen();
        });
    }

    void tryOpen()
    {
        const auto status = convert ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeVideo]);
        if (status == Permission::notAsked)
        {
            setProblem ("Waiting for camera access: allow it in the window macOS shows");
            auto stillHere = alive;
            [AVCaptureDevice requestAccessForMediaType: AVMediaTypeVideo completionHandler: ^(BOOL) {
                dispatch_async (dispatch_get_main_queue(), ^{ if (stillHere->load()) tryOpen(); });
            }];
            return;
        }
        if (status != Permission::granted)
        {
            setProblem ("Wuvi may not use the camera yet: allow it in System Settings > Privacy & Security > Camera");
            again (1);
            return;
        }
        const auto device = find (id);
        if (! device) { setProblem ("That camera isn't connected"); again (1); return; }
        eacp::Cameras::CameraConfig config;
        config.deviceId = id;
        config.frameRate = fps;
        auto [bestW, bestH] = bestMode (*device, fps);
        // the mode chosen in its Edit dialog, if the camera has it (else Auto)
        if (wantW > 0 && wantH > 0)
            for (const auto& f : eacp::Cameras::Camera::supportedFormats (*device))
                if (f.width == wantW && f.height == wantH) { bestW = wantW; bestH = wantH; break; }
        if (bestW > 0) { config.width = bestW; config.height = bestH; }
        else { config.width = 1920; config.height = 1080; }
        config.pixelFormat = eacp::Cameras::PixelFormat::BGRA8;
        // every frame with its capture time (AVFoundation's presentation time: the host clock; checked, as a camera
        // on another clock would be far off)
        camera.setFrameCallback ([this] (const eacp::Cameras::CameraFrame& cf)
        {
            auto f = Frame::retain ((CVPixelBufferRef) cf.nativeBuffer());
            if (! f) return;
            const double now = hostNow(), t = cf.timestampSeconds();
            f.time = t > 0 && t <= now + 0.05 && t > now - 2.0 ? t : now;
            slot.set (std::move (f));
        });
        if (camera.start (config)) setProblem ({});
        else { setProblem ("The camera can't be opened (another app may be using it)"); again (2); }
    }
};

Permission convert (AVAuthorizationStatus s)
{
    switch (s)
    {
        case AVAuthorizationStatusAuthorized: return Permission::granted;
        case AVAuthorizationStatusNotDetermined: return Permission::notAsked;
        default: return Permission::denied;
    }
}
} // namespace

std::vector<Choice> list()
{
    std::vector<Choice> out;
    for (auto& d : eacp::Cameras::Camera::devices())
    {
        Choice c;
        c.id = d.id;
        c.name = d.name;
        const auto [w, h] = bestMode (d, 0);
        c.width = w;
        c.height = h;
        if (w > 0) c.detail = std::to_string (w) + " \xC3\x97 " + std::to_string (h);
        out.push_back (std::move (c));
    }
    return out;
}

std::vector<double> rates (const std::string& id)
{
    std::vector<double> out;
    if (const auto d = find (id))
        for (const auto& f : eacp::Cameras::Camera::supportedFormats (*d))
            out.push_back (f.maxFrameRate);
    return out;
}

std::unique_ptr<VideoCapture> make (const std::string& id, int fps, int width, int height)
{
    return std::make_unique<CameraVideo> (id, fps, width, height);
}

std::vector<CameraMode> modes (const std::string& id)
{
    std::vector<CameraMode> out;
    if (const auto d = find (id))
        for (const auto& f : eacp::Cameras::Camera::supportedFormats (*d))
        {
            if (f.width <= 0 || f.height <= 0 || f.width * f.height > 3840 * 2160) continue;
            auto it = std::find_if (out.begin(), out.end(), [&] (const CameraMode& m) { return m.width == f.width && m.height == f.height; });
            if (it == out.end()) out.push_back ({ f.width, f.height, f.maxFrameRate });
            else it->maxRate = std::max (it->maxRate, (double) f.maxFrameRate);
        }
    std::sort (out.begin(), out.end(), [] (const CameraMode& a, const CameraMode& b)
               { return a.width * a.height != b.width * b.height ? a.width * a.height > b.width * b.height : a.width > b.width; });
    return out;
}

std::pair<int, int> autoMode (const std::string& id, int fps)
{
    const auto d = find (id);
    return d ? bestMode (*d, fps) : std::pair<int, int> {};
}

Permission permission() { return convert ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeVideo]); }
Permission microphonePermission() { return convert ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeAudio]); }

void requestAccess (std::function<void()> done)
{
    // refused before: macOS won't ask again, the Settings pane is the only way
    if (permission() == Permission::denied || microphonePermission() == Permission::denied)
    {
        screen::openPrivacySettings (permission() == Permission::denied ? PrivacyPane::camera : PrivacyPane::microphone);
        if (done) done();
        return;
    }
    auto finish = std::make_shared<std::function<void()>> (std::move (done));
    [AVCaptureDevice requestAccessForMediaType: AVMediaTypeVideo completionHandler: ^(BOOL) {
        [AVCaptureDevice requestAccessForMediaType: AVMediaTypeAudio completionHandler: ^(BOOL) {
            dispatch_async (dispatch_get_main_queue(), ^{ if (*finish) (*finish)(); });
        }];
    }];
}
} // namespace wuvi::cameras
