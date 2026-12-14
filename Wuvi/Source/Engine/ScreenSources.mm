// Displays, apps and windows, and the system's / one app's sound, through ScreenCaptureKit (macOS 13+).
// Every capture is one SCStream: its frames go to a FrameSlot (the compositor takes the latest), its sound to an
// AudioRing. macOS asks once for Screen Recording permission (System Settings > Privacy & Security); a new grant
// applies from the app's next launch.
#include "Capture.h"
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <algorithm>
#include <atomic>
#include <cmath>

using namespace wuvi;

// ------------------------------------------------------------------------------------------ the stream's output
@interface WuviStreamOutput : NSObject <SCStreamOutput, SCStreamDelegate>
@property (nonatomic) wuvi::FrameSlot* slot;
@property (nonatomic) std::shared_ptr<wuvi::AudioRing> ring;
@property (atomic, copy) NSString* problem;
@end

@implementation WuviStreamOutput
- (void) stream: (SCStream*) stream didOutputSampleBuffer: (CMSampleBufferRef) sample ofType: (SCStreamOutputType) type
{
    if (! CMSampleBufferIsValid (sample)) return;
    if (type == SCStreamOutputTypeScreen && self.slot != nullptr)
    {
        // only complete frames carry a new picture (idle ones repeat the last)
        CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray (sample, false);
        if (attachments != nullptr && CFArrayGetCount (attachments) > 0)
        {
            NSDictionary* a = (__bridge NSDictionary*) CFArrayGetValueAtIndex (attachments, 0);
            NSNumber* status = a[SCStreamFrameInfoStatus];
            if (status != nil && status.integerValue != SCFrameStatusComplete) return;
        }
        if (CVPixelBufferRef pb = CMSampleBufferGetImageBuffer (sample))
        {
            auto f = Frame::retain (pb);
            const CMTime pts = CMSampleBufferGetPresentationTimeStamp (sample);   // (the host clock)
            f.time = CMTIME_IS_VALID (pts) ? CMTimeGetSeconds (pts) : hostNow();
            self.slot->set (std::move (f));
        }
    }
    else if (type == SCStreamOutputTypeAudio && self.ring != nullptr)
    {
        const CMFormatDescriptionRef fmt = CMSampleBufferGetFormatDescription (sample);
        const AudioStreamBasicDescription* asbd = fmt != nullptr ? CMAudioFormatDescriptionGetStreamBasicDescription (fmt) : nullptr;
        if (asbd == nullptr || asbd->mFormatID != kAudioFormatLinearPCM || (asbd->mFormatFlags & kAudioFormatFlagIsFloat) == 0
            || asbd->mBitsPerChannel != 32) return;
        const int frames = (int) CMSampleBufferGetNumSamples (sample);
        const CMTime pts = CMSampleBufferGetPresentationTimeStamp (sample);
        const double captured = CMTIME_IS_VALID (pts) ? CMTimeGetSeconds (pts) : hostNow() - frames / asbd->mSampleRate;
        size_t listSize = 0;
        CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer (sample, &listSize, nullptr, 0, nullptr, nullptr, 0, nullptr);
        std::vector<std::uint8_t> storage (listSize);
        auto* list = reinterpret_cast<AudioBufferList*> (storage.data());
        CMBlockBufferRef block = nullptr;
        if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer (sample, nullptr, list, listSize, nullptr, nullptr,
                kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment, &block) != noErr) return;
        if ((asbd->mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0)
        {
            const float* planes[8] {};
            const int n = (int) std::min<UInt32> (8, list->mNumberBuffers);
            for (int c = 0; c < n; ++c) planes[c] = (const float*) list->mBuffers[c].mData;
            self.ring->push (planes, n, frames, captured);
        }
        else if (list->mNumberBuffers > 0)
            self.ring->pushInterleaved ((const float*) list->mBuffers[0].mData, (int) asbd->mChannelsPerFrame, frames, captured);
        if (block != nullptr) CFRelease (block);
    }
}

- (void) stream: (SCStream*) stream didStopWithError: (NSError*) error
{
    self.problem = error.localizedDescription ?: @"Capture stopped";
    if (self.ring != nullptr) self.ring->setRunning (false);
}
@end

// ------------------------------------------------------------------------------------------ helpers
namespace
{
std::string str (NSString* s) { return s != nil ? std::string (s.UTF8String) : std::string(); }

// The shareable content (blocks up to 3 s; the answer comes on another queue). onScreenOnly: only what's on screen
// now (the menus); otherwise every app with any window, shown or not (to find Wuvi itself before its window shows).
SCShareableContent* fetchContent (bool onScreenOnly = true)
{
    __block SCShareableContent* result = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create (0);
    [SCShareableContent getShareableContentExcludingDesktopWindows: YES onScreenWindowsOnly: onScreenOnly
                                                 completionHandler: ^(SCShareableContent* content, NSError*) {
        result = content;
        dispatch_semaphore_signal (done);
    }];
    dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
    return result;
}

std::pair<int, int> displayPixels (CGDirectDisplayID d)
{
    int w = (int) CGDisplayPixelsWide (d), h = (int) CGDisplayPixelsHigh (d);
    if (CGDisplayModeRef mode = CGDisplayCopyDisplayMode (d))
    {
        w = (int) CGDisplayModeGetPixelWidth (mode);
        h = (int) CGDisplayModeGetPixelHeight (mode);
        CGDisplayModeRelease (mode);
    }
    return { w, h };
}

double displayScale (CGDirectDisplayID d)
{
    const auto px = displayPixels (d);
    const double pts = (double) CGDisplayPixelsWide (d);
    return pts > 0 ? std::max (1.0, px.first / pts) : 2.0;
}

// Long side at most 3840 (a 5K or 6K display is captured at 4K), even sizes
std::pair<int, int> capSize (int w, int h)
{
    const double k = std::min (1.0, 3840.0 / std::max (w, h));
    w = std::max (2, (int) std::lround (w * k) & ~1);
    h = std::max (2, (int) std::lround (h * k) & ~1);
    return { w, h };
}

bool isOwnApp (SCRunningApplication* a)
{
    return a.processID == NSProcessInfo.processInfo.processIdentifier;
}

// Wuvi itself, to leave out of a display's picture and the Mac's sound (else the preview shows itself, over and over)
NSArray<SCRunningApplication*>* ownApps (SCShareableContent* content)
{
    NSMutableArray<SCRunningApplication*>* own = [NSMutableArray array];
    for (SCRunningApplication* a in content.applications) if (isOwnApp (a)) [own addObject: a];
    return own;
}

// ------------------------------------------------------------------------------------------ a picture stream
class ScreenVideo : public VideoCapture
{
public:
    ScreenVideo (VideoKind kind, const std::string& device, int fps, bool showCursor)
    {
        output = [WuviStreamOutput new];
        output.slot = &slot;
        if (screen::permission() != Permission::granted)
        {
            output.problem = @"Wuvi may not record the screen yet: allow it in System Settings > Privacy & Security > "
                              "Screen & System Audio Recording, then open Wuvi again";
            return;
        }
        SCShareableContent* content = fetchContent();
        if (content == nil) { output.problem = @"The screen's contents aren't available"; return; }
        SCContentFilter* filter = nil;
        int w = 0, h = 0;
        if (kind == VideoKind::display)
        {
            for (SCDisplay* d in content.displays)
                if (std::to_string (d.displayID) == device)
                {
                    // Everything on that display but Wuvi (all its windows: the main one, dialogs, menus, ones opened
                    // later). Wuvi is listed only once it has a window: looked for among every app's windows, shown
                    // or not, and if it isn't there yet, again every second until it is (see excludeSelfLater).
                    SCShareableContent* all = fetchContent (false);
                    NSArray<SCRunningApplication*>* own = ownApps (all != nil ? all : content);
                    filter = [[SCContentFilter alloc] initWithDisplay: d excludingApplications: own exceptingWindows: @[]];
                    std::tie (w, h) = displayPixels (d.displayID);
                    if (own.count == 0) { display = d; selfMissing = true; }
                }
        }
        else if (kind == VideoKind::window)
        {
            for (SCWindow* win in content.windows)
                if (std::to_string (win.windowID) == device)
                {
                    filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow: win];
                    const double scale = displayScale (CGMainDisplayID());
                    w = (int) std::lround (win.frame.size.width * scale);
                    h = (int) std::lround (win.frame.size.height * scale);
                }
        }
        else if (kind == VideoKind::app)
        {
            SCRunningApplication* app = nil;
            for (SCRunningApplication* a in content.applications)
                if (str (a.bundleIdentifier) == device) app = a;
            // the display showing most of its windows
            SCDisplay* best = content.displays.firstObject;
            int bestCount = -1;
            for (SCDisplay* d in content.displays)
            {
                int n = 0;
                for (SCWindow* win in content.windows)
                    if (win.owningApplication == app && CGRectIntersectsRect (win.frame, d.frame)) ++n;
                if (n > bestCount) { bestCount = n; best = d; }
            }
            if (app != nil && best != nil)
            {
                filter = [[SCContentFilter alloc] initWithDisplay: best includingApplications: @[app] exceptingWindows: @[]];
                std::tie (w, h) = displayPixels (best.displayID);
            }
        }
        if (filter == nil || w <= 0 || h <= 0)
        {
            output.problem = kind == VideoKind::window ? @"That window is closed or hidden"
                           : kind == VideoKind::app ? @"That app isn't running" : @"That display isn't connected";
            return;
        }
        std::tie (w, h) = capSize (w, h);
        SCStreamConfiguration* config = [SCStreamConfiguration new];
        config.width = (size_t) w;
        config.height = (size_t) h;
        config.minimumFrameInterval = CMTimeMake (1, std::max (1, fps));
        config.pixelFormat = kCVPixelFormatType_32BGRA;
        config.showsCursor = showCursor;
        config.queueDepth = 6;
        config.scalesToFit = YES;
        started = hostNow();
        start (filter, config, false);
        if (selfMissing && stream != nil) excludeSelfLater();
    }

    ~ScreenVideo() override { stop(); }
    Frame latest() override { return slot.get(); }
    double lastNewPicture() const override
    {
        const auto f = const_cast<FrameSlot&> (slot).get();
        return f && f.time > 0 ? std::max (f.time, started) : started;
    }
    std::string problem() const override { return str (output.problem); }

protected:
    void start (SCContentFilter* filter, SCStreamConfiguration* config, bool audio)
    {
        queue = dispatch_queue_create ("wuvi.screen", DISPATCH_QUEUE_SERIAL);
        stream = [[SCStream alloc] initWithFilter: filter configuration: config delegate: output];
        NSError* error = nil;
        [stream addStreamOutput: output type: SCStreamOutputTypeScreen sampleHandlerQueue: queue error: &error];
        if (audio)
            [stream addStreamOutput: output type: SCStreamOutputTypeAudio sampleHandlerQueue: queue error: &error];
        if (error != nil) { output.problem = error.localizedDescription; stream = nil; return; }
        WuviStreamOutput* out = output;
        [stream startCaptureWithCompletionHandler: ^(NSError* e) {
            if (e != nil) out.problem = e.localizedDescription;
            else if (out.ring != nullptr) out.ring->setRunning (true);
        }];
    }
    // Until Wuvi is found: every second, look again and give the stream a filter that leaves it out
    void excludeSelfLater()
    {
        retry = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue (QOS_CLASS_UTILITY, 0));
        dispatch_source_set_timer (retry, dispatch_time (DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), NSEC_PER_SEC, NSEC_PER_SEC / 10);
        SCStream* s = stream;
        SCDisplay* d = display;
        dispatch_source_t timer = retry;
        dispatch_source_set_event_handler (retry, ^{
            NSArray<SCRunningApplication*>* own = ownApps (fetchContent (false));
            if (own.count == 0) return;
            dispatch_source_cancel (timer);
            [s updateContentFilter: [[SCContentFilter alloc] initWithDisplay: d excludingApplications: own exceptingWindows: @[]]
                 completionHandler: ^(NSError*) {}];
        });
        dispatch_resume (retry);
    }
    void stop()
    {
        if (retry != nil) { dispatch_source_cancel (retry); retry = nil; }
        if (stream != nil)
        {
            dispatch_semaphore_t done = dispatch_semaphore_create (0);
            [stream stopCaptureWithCompletionHandler: ^(NSError*) { dispatch_semaphore_signal (done); }];
            dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
            stream = nil;
        }
        output.slot = nullptr;
    }
    ScreenVideo() { output = [WuviStreamOutput new]; }

    FrameSlot slot;
    WuviStreamOutput* output = nil;
    SCStream* stream = nil;
    dispatch_queue_t queue = nil;
    SCDisplay* display = nil;
    bool selfMissing = false;
    double started = -1;
    dispatch_source_t retry = nil;
};

// ------------------------------------------------------------------------------------------ a sound stream
class ScreenAudio : public screen::AudioCapture
{
public:
    ScreenAudio (const std::string& bundleId, int sampleRate)
    {
        output = [WuviStreamOutput new];
        out = std::make_shared<AudioRing> (2, (double) sampleRate);
        output.ring = out;
        if (screen::permission() != Permission::granted)
        {
            output.problem = @"Wuvi may not record the Mac's sound yet: allow Screen & System Audio Recording in "
                              "System Settings > Privacy & Security, then open Wuvi again";
            return;
        }
        SCShareableContent* content = fetchContent();
        SCDisplay* display = content.displays.firstObject;
        if (display == nil) { output.problem = @"The Mac's sound isn't available"; return; }
        SCContentFilter* filter = nil;
        if (bundleId.empty())
        {
            SCShareableContent* all = fetchContent (false);
            NSArray<SCRunningApplication*>* own = ownApps (all != nil ? all : content);
            filter = [[SCContentFilter alloc] initWithDisplay: display excludingApplications: own exceptingWindows: @[]];
        }
        else
        {
            SCRunningApplication* app = nil;
            for (SCRunningApplication* a in content.applications)
                if (str (a.bundleIdentifier) == bundleId) app = a;
            if (app == nil) { output.problem = @"That app isn't running"; return; }
            filter = [[SCContentFilter alloc] initWithDisplay: display includingApplications: @[app] exceptingWindows: @[]];
        }
        SCStreamConfiguration* config = [SCStreamConfiguration new];
        config.capturesAudio = YES;
        config.excludesCurrentProcessAudio = YES;
        config.sampleRate = sampleRate;
        config.channelCount = 2;
        // the picture is required but unused: as small and slow as it gets
        config.width = 2;
        config.height = 2;
        config.minimumFrameInterval = CMTimeMake (1, 1);
        config.queueDepth = 3;
        queue = dispatch_queue_create ("wuvi.sound", DISPATCH_QUEUE_SERIAL);
        stream = [[SCStream alloc] initWithFilter: filter configuration: config delegate: output];
        NSError* error = nil;
        [stream addStreamOutput: output type: SCStreamOutputTypeAudio sampleHandlerQueue: queue error: &error];
        if (error != nil) { output.problem = error.localizedDescription; stream = nil; return; }
        WuviStreamOutput* o = output;
        auto ring = out;
        [stream startCaptureWithCompletionHandler: ^(NSError* e) {
            if (e != nil) o.problem = e.localizedDescription;
            else ring->setRunning (true);
        }];
    }
    ~ScreenAudio() override
    {
        if (stream != nil)
        {
            dispatch_semaphore_t done = dispatch_semaphore_create (0);
            [stream stopCaptureWithCompletionHandler: ^(NSError*) { dispatch_semaphore_signal (done); }];
            dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
        }
        out->setRunning (false);
    }
    std::shared_ptr<AudioRing> ring() override { return out; }
    std::string problem() const override { return str (output.problem); }

private:
    std::shared_ptr<AudioRing> out;
    WuviStreamOutput* output = nil;
    SCStream* stream = nil;
    dispatch_queue_t queue = nil;
};
} // namespace

namespace wuvi::screen
{
Permission permission()
{
    return CGPreflightScreenCaptureAccess() ? Permission::granted : Permission::notAsked;
}

void requestPermission()
{
    // macOS shows its prompt only the first time an app asks; after that the request does nothing visible, so Wuvi
    // opens the Settings pane itself
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    if (! [d boolForKey: @"askedScreenRecording"])
    {
        [d setBool: YES forKey: @"askedScreenRecording"];
        CGRequestScreenCaptureAccess();
        return;
    }
    CGRequestScreenCaptureAccess();   // (puts Wuvi in the pane's list if it isn't)
    openPrivacySettings (PrivacyPane::screen);
}

void openPrivacySettings (PrivacyPane p)
{
    NSString* anchor = p == PrivacyPane::screen ? @"Privacy_ScreenCapture"
                     : p == PrivacyPane::camera ? @"Privacy_Camera" : @"Privacy_Microphone";
    NSString* url = [@"x-apple.systempreferences:com.apple.preference.security?" stringByAppendingString: anchor];
    [NSWorkspace.sharedWorkspace openURL: [NSURL URLWithString: url]];
}

std::vector<Choice> displays()
{
    std::vector<Choice> out;
    // (CoreGraphics lists displays without the permission; names come from NSScreen)
    uint32_t count = 0;
    CGDirectDisplayID ids[16];
    if (CGGetActiveDisplayList (16, ids, &count) != kCGErrorSuccess) return out;
    for (uint32_t i = 0; i < count; ++i)
    {
        Choice c;
        c.id = std::to_string (ids[i]);
        const auto px = displayPixels (ids[i]);
        c.width = px.first;
        c.height = px.second;
        c.name = "Display " + std::to_string (i + 1);
        for (NSScreen* s in NSScreen.screens)
        {
            NSNumber* n = s.deviceDescription[@"NSScreenNumber"];
            if (n != nil && n.unsignedIntValue == ids[i]) c.name = str (s.localizedName);
        }
        c.detail = std::to_string (c.width) + " \xC3\x97 " + std::to_string (c.height);
        out.push_back (std::move (c));
    }
    return out;
}

std::vector<Choice> apps()
{
    std::vector<Choice> out;
    if (permission() != Permission::granted) return out;
    SCShareableContent* content = fetchContent();
    for (SCRunningApplication* a in content.applications)
    {
        if (isOwnApp (a) || a.bundleIdentifier.length == 0 || a.applicationName.length == 0) continue;
        bool hasWindow = false;
        for (SCWindow* w in content.windows)
            if (w.owningApplication == a && w.windowLayer == 0 && w.frame.size.width > 40) { hasWindow = true; break; }
        if (! hasWindow) continue;
        out.push_back ({ str (a.bundleIdentifier), str (a.applicationName), {}, 0, 0 });
    }
    std::sort (out.begin(), out.end(), [] (const Choice& a, const Choice& b) { return a.name < b.name; });
    return out;
}

std::vector<Choice> windows()
{
    std::vector<Choice> out;
    if (permission() != Permission::granted) return out;
    SCShareableContent* content = fetchContent();
    const double scale = displayScale (CGMainDisplayID());
    for (SCWindow* w in content.windows)
    {
        // Ordinary windows (layer 0) and floating panels up to modal panels (layer 8): a plug-in's window in a host
        // (music apps often make them floating panels), palettes, inspectors. Not the Dock, the menu bar, status items, pop-ups.
        if (w.windowLayer < 0 || w.windowLayer > 8 || w.frame.size.width < 80 || w.frame.size.height < 60) continue;
        if (w.owningApplication == nil || isOwnApp (w.owningApplication)) continue;
        Choice c;
        c.id = std::to_string (w.windowID);
        const auto app = str (w.owningApplication.applicationName);
        const auto title = str (w.title);
        const auto size = std::to_string ((int) w.frame.size.width) + " \xC3\x97 " + std::to_string ((int) w.frame.size.height);
        c.name = title.empty() ? app + ": untitled window " + size : app + ": " + title;
        if (c.name.size() > 70) c.name = c.name.substr (0, 67) + "...";
        c.width = (int) std::lround (w.frame.size.width * scale);
        c.height = (int) std::lround (w.frame.size.height * scale);
        c.detail = app;
        out.push_back (std::move (c));
    }
    std::stable_sort (out.begin(), out.end(), [] (const Choice& a, const Choice& b) { return a.detail < b.detail; });
    return out;
}

std::unique_ptr<VideoCapture> makeVideo (VideoKind kind, const std::string& device, int fps, bool showCursor)
{
    return std::make_unique<ScreenVideo> (kind, device, fps, showCursor);
}

std::unique_ptr<AudioCapture> makeAudio (const std::string& bundleId, int sampleRate)
{
    return std::make_unique<ScreenAudio> (bundleId, sampleRate);
}
} // namespace wuvi::screen
