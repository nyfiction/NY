// Cameras, capture cards and iPhones (Continuity Camera) through eacp's Camera (AVFoundation on macOS; it has a
// Windows side too). The compositor takes each camera's latest frame zero-copy (its CVPixelBuffer).
#include "Capture.h"
#include <eacp/Camera/Camera.h>
#import <AVFoundation/AVFoundation.h>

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

class CameraVideo : public VideoCapture
{
public:
    CameraVideo (const std::string& id, int fps)
    {
        if (permission() != Permission::granted)
        {
            why = "Wuvi may not use the camera yet: allow it in System Settings > Privacy & Security > Camera";
            return;
        }
        const auto device = find (id);
        if (! device) { why = "That camera isn't connected"; return; }
        eacp::Cameras::CameraConfig config;
        config.deviceId = id;
        config.frameRate = fps;
        // the largest mode up to 4K that keeps up with the rate (else the largest up to 4K)
        int bestW = 0, bestH = 0;
        bool bestKeepsUp = false;
        for (const auto& f : eacp::Cameras::Camera::supportedFormats (*device))
        {
            if (f.width * f.height > 3840 * 2160) continue;
            const bool keepsUp = f.maxFrameRate >= fps - 0.1;
            if ((keepsUp && ! bestKeepsUp) || (keepsUp == bestKeepsUp && f.width * f.height > bestW * bestH))
            {
                bestW = f.width; bestH = f.height; bestKeepsUp = keepsUp;
            }
        }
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
        if (! camera.start (config)) why = "The camera can't be opened (another app may be using it)";
    }
    ~CameraVideo() override
    {
        camera.stop();
        camera.setFrameCallback ({});
    }

    Frame latest() override { return slot.get(); }
    Frame at (double host) override { return slot.at (host); }
    bool keepsHistory() const override { return true; }
    std::string problem() const override { return why; }

private:
    FrameSlot slot { 4 };   // (a few: the render picks the one due; AVFoundation lends them from a pool too)
    eacp::Cameras::Camera camera;
    std::string why;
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
        int w = 0, h = 0;
        for (const auto& f : eacp::Cameras::Camera::supportedFormats (d))
            if (f.width * f.height > w * h && f.width * f.height <= 3840 * 2160) { w = f.width; h = f.height; }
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

std::unique_ptr<VideoCapture> make (const std::string& id, int fps) { return std::make_unique<CameraVideo> (id, fps); }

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
