// WuviTests: the core (geometry, frame rates, the project file, names) and the engine on generated sources (a test
// pattern, test tones): it records two shots, then reads the files back (tracks, sizes, codecs, length). No camera,
// screen or microphone is used, so it needs no permission.
//   WuviTests <output folder>   (never in Google Drive: Tools/build.sh passes the build folder's test-output)
#include "Core/Align.h"
#include "Core/Arrange.h"
#include "Core/FrameRates.h"
#include "Core/Geometry.h"
#include "Core/Look.h"
#include "Core/Naming.h"
#include "Core/Windows.h"
#include "Core/ProjectFile.h"
#include "Engine/Engine.h"
#include "Engine/AudioSources.h"
#include "Engine/Channels.h"
#include "Engine/Compositor.h"
#include "Engine/AudioUnits.h"
#include "Engine/Rtmp.h"
#include "Core/Streaming.h"
#import <VideoToolbox/VideoToolbox.h>
#import <AudioToolbox/AudioToolbox.h>
#import <ImageIO/ImageIO.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <EffectsCore/Effect.h>
#import <AVFoundation/AVFoundation.h>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <unistd.h>
#include <cstdio>
#include <iostream>

using namespace wuvi;
namespace fs = std::filesystem;

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::cerr << "FAILED " << __FILE__ << ":" << __LINE__ << ": " #cond << std::endl; } } while (0)
// Real-time checks (sync, alignment, frame spacing) on sleep-paced generators. On a shared machine (GitHub's build
// runners: WUVI_LENIENT_TIMING=1) a miss is reported but not counted: those machines can't keep millisecond timing.
static const bool lenientTiming = std::getenv ("WUVI_LENIENT_TIMING") != nullptr;
static int timingMisses = 0;
#define TIMING_CHECK(cond) do { if (! lenientTiming) { CHECK (cond); break; } if (! (cond)) { ++timingMisses; std::cerr << "TIMING (not counted here) " << __FILE__ << ":" << __LINE__ << ": " #cond << std::endl; } } while (0)
static bool near (double a, double b, double tol = 0.51) { return std::abs (a - b) <= tol; }

static void runFor (double seconds)
{
    [[NSRunLoop mainRunLoop] runUntilDate: [NSDate dateWithTimeIntervalSinceNow: seconds]];
}

static VideoSource pattern (Project& p, const std::string& size)
{
    VideoSource v;
    v.id = p.newId ('v');
    v.name = "Pattern";
    v.kind = VideoKind::testPattern;
    v.device = size;
    const auto x = size.find ('x');
    v.nativeW = std::atoi (size.substr (0, x).c_str());
    v.nativeH = std::atoi (size.substr (x + 1).c_str());
    return v;
}

static AudioSource tone (Project& p, const std::string& hz, const std::string& name)
{
    AudioSource a;
    a.id = p.newId ('a');
    a.name = name;
    a.kind = AudioKind::testTone;
    a.device = hz;
    a.channels = 1;
    return a;
}

static void testGeometry()
{
    VideoSource v;
    v.nativeW = 1920; v.nativeH = 1080;
    geometry::fit (v, 1920, 1080);
    CHECK (near (v.layer.w, 1920) && near (v.layer.h, 1080) && near (v.layer.x, 0) && near (v.layer.y, 0));
    // a 16:9 picture in a 9:16 shot: fits the width
    geometry::fit (v, 1080, 1920);
    CHECK (near (v.layer.w, 1080) && near (v.layer.h, 607.5) && near (v.layer.y, (1920 - 607.5) / 2));
    // fill covers
    geometry::fill (v, 1080, 1920);
    CHECK (near (v.layer.h, 1920) && v.layer.w > 1080);
    // a quarter turn: the shape turns, the scale and centre stay
    geometry::fit (v, 1920, 1080);
    geometry::setWidth (v, 960);
    geometry::moveTo (v, 100, 100);
    const auto c0 = geometry::boxOf (v.layer).centre();
    geometry::setRotation (v, 90);
    CHECK (v.layer.rotation == 90 && near (v.layer.w, 540) && near (v.layer.h, 960));
    const auto c1 = geometry::boxOf (v.layer).centre();
    CHECK (near (c0.x, c1.x) && near (c0.y, c1.y));
    geometry::setRotation (v, -90);
    CHECK (v.layer.rotation == 270);
    geometry::setRotation (v, 360);
    CHECK (v.layer.rotation == 0 && near (v.layer.w, 960) && near (v.layer.h, 540));
    // a crop changes the aspect, keeps the scale (0.5)
    geometry::setCrop (v, { 0, 0, 480, 480 });   // 960 x 1080 left
    CHECK (near (v.layer.w, 480) && near (v.layer.h, 540));
    CHECK (near (geometry::aspect (v), 960.0 / 1080.0, 0.001));
    // a crop can't take everything
    geometry::setCrop (v, { 600, 600, 0, 0 });
    CHECK (v.layer.crop.top + v.layer.crop.bottom <= 1078 && geometry::croppedSize (v).h >= 2);
    // dragging a corner keeps the aspect and the opposite corner
    geometry::setCrop (v, {});
    geometry::moveTo (v, 100, 100);
    geometry::setWidth (v, 480);
    geometry::dragCorner (v, geometry::Corner::bottomRight, { 1000, 300 });
    CHECK (near (v.layer.x, 100) && near (v.layer.y, 100) && near (v.layer.w / v.layer.h, 16.0 / 9.0, 0.001));
    CHECK (near (v.layer.w, 900));
    geometry::dragCorner (v, geometry::Corner::topLeft, { 0, 0 });
    CHECK (near (v.layer.x + v.layer.w, 1000) && near (v.layer.y + v.layer.h, 100 + 900 * 9.0 / 16.0));
    // crop in the frame's own pixels when the frame arrives at another size
    geometry::setCrop (v, { 108, 0, 192, 0 });
    const auto fc = geometry::cropInFrame (v, 960, 540);
    CHECK (near (fc.x, 96) && near (fc.y, 54) && near (fc.w, 864) && near (fc.h, 486));
    // zoom 150 %: the crop's middle two thirds, same shape
    v.layer.zoom = 1.5;
    const auto fz = geometry::cropInFrame (v, 960, 540);
    CHECK (near (fz.w, 576) && near (fz.h, 324) && near (fz.x, 96 + 144) && near (fz.y, 54 + 81));
    v.layer.zoom = 1;
    // the real size arriving later: the aspect follows
    VideoSource u;
    u.layer = { 0, 0, 400, 300, 0, {}, true };
    geometry::setNativeSize (u, 1920, 1080);
    CHECK (near (u.layer.w / u.layer.h, 16.0 / 9.0, 0.001));
    // hit testing: topmost first
    Shot s;
    VideoSource a, b;
    a.layer = { 0, 0, 100, 100, 0, {}, true };
    b.layer = { 50, 50, 100, 100, 0, {}, true };
    s.video = { a, b };
    CHECK (geometry::layerAt (s, { 75, 75 }) == 1);
    CHECK (geometry::layerAt (s, { 10, 10 }) == 0);
    CHECK (geometry::layerAt (s, { 500, 500 }) == -1);
    CHECK (geometry::cornerAt ({ 0, 0, 100, 100 }, { 98, 103 }, 6) == geometry::Corner::bottomRight);
}

// Auto Arrange and the shot presets: every layout keeps each picture's aspect, inside the shot, the main one at the
// bottom; the first layouts are the owner's examples (the screen full + the camera in a corner, then the opposite)
static void testArrange()
{
    auto layoutOk = [] (const Shot& s)
    {
        bool ok = true;
        for (const auto& v : s.video)
        {
            const double a = geometry::aspect (v);
            ok = ok && std::abs (v.layer.w / v.layer.h - a) / a < 0.01;
            ok = ok && v.layer.x >= -1 && v.layer.y >= -1 && v.layer.x + v.layer.w <= s.width + 1 && v.layer.y + v.layer.h <= s.height + 1;
            ok = ok && v.layer.visible;
        }
        if (! ok) std::cerr << "  layout off in " << s.name << " (" << s.arrangement << ")" << std::endl;
        return ok;
    };
    auto camera = [] (Project& p, int w, int h)
    {
        VideoSource v;
        v.id = p.newId ('v');
        v.name = "Camera";
        v.kind = VideoKind::camera;
        v.nativeW = w; v.nativeH = h;
        return v;
    };
    Project p;
    {
        // landscape: a 1440p display and a 1080p camera
        auto& s = p.addShot ("Wide", 1920, 1080);
        auto d = pattern (p, "2560x1440");
        d.kind = VideoKind::display;
        auto c = camera (p, 1920, 1080);
        s.video = { c, d };
        CHECK (arrange::count (s) == 3 && arrange::next (s) == 0);
        arrange::apply (s, 0);
        CHECK (s.video[0].kind == VideoKind::display && near (s.video[0].layer.w, 1920) && near (s.video[0].layer.h, 1080));
        CHECK (s.video[1].layer.w < 1920 * 0.3 && s.video[1].layer.x > 1920 / 2 && s.video[1].layer.y > 1080 / 2);   // bottom right
        CHECK (layoutOk (s) && arrange::next (s) == 1);
        arrange::apply (s, arrange::next (s));
        CHECK (s.video[0].kind == VideoKind::camera && near (s.video[0].layer.w, 1920) && near (s.video[0].layer.h, 1080));
        CHECK (s.video[1].kind == VideoKind::display && s.video[1].layer.w < 1920 * 0.4 && ! s.video[1].layer.crop.any());
        CHECK (layoutOk (s));
        arrange::apply (s, arrange::next (s));
        // side by side: the screen whole on the left, the camera beside it, same height, no overlap
        const auto& a = s.video[0].layer;
        const auto& b = s.video[1].layer;
        CHECK (s.video[0].kind == VideoKind::display && ! a.crop.any() && near (a.h, b.h, 2) && a.x + a.w <= b.x + 1);
        CHECK (layoutOk (s) && arrange::next (s) == 0);
        // a camera turned a quarter (a phone held upright) is still filled, cropped across its own width (its long side)
        s.video[1].layer.rotation = 90;
        arrange::apply (s, 1);
        CHECK (s.video[0].layer.rotation == 90 && s.video[0].layer.crop.left > 0 && s.video[0].layer.crop.top == 0);
        CHECK (layoutOk (s) && near (s.video[0].layer.w, 1920, 2) && near (s.video[0].layer.h, 1080, 2));
        // three sources: the third layout is a grid
        s.video.push_back (camera (p, 1280, 720));
        arrange::apply (s, 2);
        CHECK (layoutOk (s) && arrange::name (s, 2) == "Grid");
    }
    {
        // the owner, 2026-12-26: muted pictures (and texts) take no part and stay as they are, at their place in the
        // list; the shown ones land exactly as without them; every rotation is kept, in every layout
        for (const bool tall : { false, true })
            for (const int rotation : { 0, 90, 180, 270 })
                for (const int cameras : { 1, 2 })
                {
                    auto& s = tall ? p.addShot ("Muted tall", 1080, 1920) : p.addShot ("Muted wide", 1920, 1080);
                    auto d = pattern (p, "2560x1440");
                    d.kind = VideoKind::display;
                    s.video = { d };
                    for (int i = 0; i < cameras; ++i)
                    {
                        s.video.push_back (camera (p, 1920, 1080));
                        geometry::setRotation (s.video.back(), rotation);
                    }
                    auto plain = s;
                    auto hiddenCamera = camera (p, 1280, 720);
                    geometry::setRotation (hiddenCamera, 270);
                    hiddenCamera.layer.x = 33;
                    hiddenCamera.layer.visible = false;
                    auto hiddenText = camera (p, 400, 100);
                    hiddenText.kind = VideoKind::text;
                    hiddenText.layer.visible = false;
                    s.video.insert (s.video.begin(), hiddenCamera);
                    s.video.push_back (hiddenText);
                    CHECK (arrange::count (s) == arrange::count (plain));
                    for (int k = 0; k < arrange::count (plain); ++k)
                    {
                        CHECK (arrange::name (s, k) == arrange::name (plain, k));
                        arrange::apply (s, k);
                        arrange::apply (plain, k);
                        CHECK (s.video.size() == plain.video.size() + 2 && layoutOk (plain));
                        CHECK (s.video.front().id == hiddenCamera.id && s.video.front().layer == hiddenCamera.layer);
                        CHECK (s.video.back().id == hiddenText.id && s.video.back().layer == hiddenText.layer);
                        bool same = true, turned = true;
                        for (size_t i = 0; i < plain.video.size(); ++i)
                        {
                            const auto& v = s.video[i + 1];
                            same = same && v.id == plain.video[i].id && v.layer == plain.video[i].layer;
                            turned = turned && v.layer.rotation == (v.kind == VideoKind::camera ? rotation : 0);
                        }
                        CHECK (same);
                        CHECK (turned);
                    }
                }
        // one shown of two: it alone, full; all muted: nothing to lay out, nothing moved
        auto& s = p.addShot ("One shown", 1920, 1080);
        s.video = { camera (p, 1920, 1080), camera (p, 1920, 1080) };
        s.video[1].layer.visible = false;
        CHECK (arrange::count (s) == 1);
        arrange::apply (s, arrange::next (s));
        CHECK (near (s.video[0].layer.w, 1920) && near (s.video[0].layer.h, 1080) && ! s.video[1].layer.visible);
        s.video[0].layer.visible = false;
        const auto before = s.video;
        arrange::apply (s, 0);
        CHECK (arrange::count (s) == 0 && s.video[0].layer == before[0].layer && s.video[1].layer == before[1].layer);
    }
    {
        // a new picture (the owner, 2026-12-15): the first fills the shot; the next small at the bottom right; the next
        // in that one's row (the same top and bottom) on the other side; then in a column with one of them
        auto& s = p.addShot ("New pictures", 1920, 1080);
        auto add = [&] (VideoSource v) { arrange::placeNew (v, s); s.video.push_back (v); return v.layer; };
        auto d = pattern (p, "2560x1440");
        d.kind = VideoKind::display;
        const auto full = add (d);
        CHECK (near (full.w, 1920) && near (full.h, 1080));
        const auto c1 = add (camera (p, 1280, 720));
        const double mg = arrange::margin (s);
        CHECK (near (c1.x + c1.w, 1920 - mg, 1) && near (c1.y + c1.h, 1080 - mg, 1) && c1.w < 1920 * 0.3);
        auto w = pattern (p, "1442x772");
        w.kind = VideoKind::window;
        const auto w1 = add (w);
        CHECK (near (w1.y, c1.y, 1) && near (w1.h, c1.h, 1) && near (w1.x, mg, 1));   // the row's other side
        const auto c2 = add (camera (p, 1080, 1920));   // an upright phone: in a column (same left and right)
        const bool column = (near (c2.x, c1.x, 1) && near (c2.w, c1.w, 1)) || (near (c2.x, w1.x, 1) && near (c2.w, w1.w, 1));
        const bool row = near (c2.y, c1.y, 1) && near (c2.h, c1.h, 1);
        CHECK ((column || row) && layoutOk (s));
        // a source changed (the owner, 2026-12-15): the window becomes a square one: still in c1's row (its top and
        // bottom), on its side; a big picture and one with nothing to line up with stay
        auto& wl = s.video[2];
        geometry::setNativeSize (wl, 900, 900);
        CHECK (! near (wl.layer.h, c1.h, 1) || ! near (wl.layer.y, c1.y, 1));
        CHECK (arrange::lineUp (wl, s) && near (wl.layer.y, c1.y, 1) && near (wl.layer.h, c1.h, 1) && near (wl.layer.w, c1.h, 1)
               && wl.layer.x < 1920 / 2 && layoutOk (s));
        CHECK (! arrange::lineUp (s.video[0], s));   // (the full display)
    }
    {
        // lined up (the owner, 2026-12-13): small pictures in one row share their top and bottom, in one column their
        // left and right, whatever their shapes (resized; a camera held both ways is cropped, a screen never)
        auto& s = p.addShot ("Lined up", 1920, 1080);
        auto d = pattern (p, "1920x1080");
        d.kind = VideoKind::display;
        auto w = pattern (p, "1442x772");
        w.kind = VideoKind::window;
        s.video = { d, camera (p, 1280, 960), w };   // a 4:3 webcam and a plug-in window in the bottom corners
        arrange::apply (s, 0);
        auto sameRow = [] (const Layer& a, const Layer& b) { return near (a.y, b.y, 1) && near (a.y + a.h, b.y + b.h, 1); };
        auto sameCol = [] (const Layer& a, const Layer& b) { return near (a.x, b.x, 1) && near (a.x + a.w, b.x + b.w, 1); };
        CHECK (sameRow (s.video[1].layer, s.video[2].layer) && layoutOk (s));
        CHECK (! s.video[2].layer.crop.any());   // (the window: never cropped)
        // three small ones: bottom right + bottom left in a row, bottom right + top right in a column
        auto c2 = camera (p, 1080, 1920);   // a phone, upright
        s.video.push_back (c2);
        arrange::apply (s, 0);
        const auto& br = s.video[1].layer;
        const auto& bl = s.video[2].layer;
        const auto& tr = s.video[3].layer;
        CHECK (sameRow (br, bl) && sameCol (br, tr) && layoutOk (s));
        for (size_t i = 1; i < s.video.size(); ++i)
            if (! arrange::isCamera (s.video[i])) CHECK (! s.video[i].layer.crop.any());
        // a grid of screens of different shapes: each row at one top and bottom
        auto& g = p.addShot ("Grid", 1920, 1080);
        auto s1 = pattern (p, "1920x1080"); s1.kind = VideoKind::display;
        auto s2 = pattern (p, "1442x772"); s2.kind = VideoKind::window;
        auto s3 = pattern (p, "1024x768"); s3.kind = VideoKind::window;
        g.video = { s1, s2, s3, camera (p, 1920, 1080) };
        arrange::apply (g, 2);
        CHECK (sameRow (g.video[0].layer, g.video[1].layer) && sameRow (g.video[2].layer, g.video[3].layer) && layoutOk (g));
        // two screens side by side: one height
        auto& t = p.addShot ("Two screens", 1920, 1080);
        t.video = { s1, s3 };
        arrange::apply (t, 2);
        CHECK (sameRow (t.video[0].layer, t.video[1].layer) && layoutOk (t));
    }
    {
        // vertical: stacked, the screen cropped square on top, the camera filling the rest
        auto& s = p.addShot ("Tall", 1080, 1920);
        auto d = pattern (p, "2560x1440");
        d.kind = VideoKind::display;
        s.video = { camera (p, 1920, 1080), d };
        arrange::apply (s, 0);
        const auto& top = s.video[0].layer;
        CHECK (s.video[0].kind == VideoKind::display && top.crop.left == 560 && top.crop.right == 560);
        CHECK (near (top.x, 0) && near (top.y, 0) && near (top.w, 1080) && near (top.h, 1080));
        CHECK (near (s.video[1].layer.y, 1080) && near (s.video[1].layer.h, 840, 2) && near (s.video[1].layer.w, 1080, 2));
        CHECK (layoutOk (s));
        arrange::apply (s, 1);   // the camera full, the screen a card at the top
        CHECK (s.video[0].kind == VideoKind::camera && near (s.video[0].layer.h, 1920, 2) && s.video[1].layer.y < 200);
        CHECK (layoutOk (s));
        arrange::apply (s, 2);   // the screen across, the camera in a corner
        CHECK (s.video[0].kind == VideoKind::display && near (s.video[0].layer.w, 1080) && layoutOk (s));
    }
    {
        // presets
        arrange::PresetDevices dev;
        dev.displayId = "1"; dev.displayName = "Display"; dev.displayW = 3024; dev.displayH = 1964;
        dev.cameraId = "cam"; dev.cameraName = "Camera"; dev.cameraW = 1920; dev.cameraH = 1080;
        dev.micDevice = "Mic device";
        auto& s = p.addShot ("Desktop and Cam", 1920, 1080);
        arrange::applyPreset (p, s, arrange::Preset::desktopCam, dev);
        // (0.3.0: the sound is the project's: the preset adds the input and the Mac's sound to it, once)
        CHECK (s.video.size() == 2 && p.audio.size() == 2 && s.arrangement == 0 && layoutOk (s));
        CHECK (s.video[0].kind == VideoKind::display && s.video[1].kind == VideoKind::camera && s.video[1].device == "cam");
        CHECK (p.audio[0].kind == AudioKind::input && p.audio[0].device == "Mic device" && p.audio[1].kind == AudioKind::system);
        auto& v = p.addShot ("Vertical Desktop", 1080, 1920);
        dev.micDevice.clear();
        arrange::applyPreset (p, v, arrange::Preset::verticalDesktop, dev);
        CHECK (v.video.size() == 1 && p.audio.size() == 2 && arrange::count (v) == 1 && layoutOk (v));
        CHECK (near (v.video[0].layer.w, 1080) && near (v.video[0].layer.h, 1080));   // its middle, square
        auto& vc = p.addShot ("Vertical Desktop and Cam", 1080, 1920);
        arrange::applyPreset (p, vc, arrange::Preset::verticalDesktopCam, dev);
        CHECK (vc.video.size() == 2 && layoutOk (vc));
        auto& e = p.addShot ("Empty", 1920, 1080);
        arrange::applyPreset (p, e, arrange::Preset::empty, dev);
        CHECK (e.video.empty() && p.audio.size() == 2);
    }
}

// The Layout section (the owner, 2026-12-29): every layout for every mix of cameras and screens, wide, tall and square;
// a second click swaps cameras, then screens; Only mutes the rest and the next layout shows them again; the user's own
// mutes stay; moved by hand: none chosen; texts stay where they are in a swap
static void testLayouts()
{
    std::cout << "== layouts ==" << std::endl;
    Project p;
    int looked = 0;
    auto source = [&p] (bool camera, int w, int h, int rotation)
    {
        VideoSource v;
        v.id = p.newId ('v');
        v.kind = camera ? VideoKind::camera : VideoKind::window;
        v.nativeW = w; v.nativeH = h;
        v.layer = { 5, 5, (double) w / 4, (double) h / 4 };
        geometry::setRotation (v, rotation);
        return v;
    };
    auto ids = [] (const Shot& s) { std::vector<std::string> o; for (const auto& o2 : arrange::options (s)) o.push_back (o2.id); return o; };
    auto inside = [] (const Shot& s)
    {
        for (const auto& v : s.video)
        {
            if (! v.layer.visible) continue;
            const auto& l = v.layer;
            const double a = geometry::aspect (v);
            const double t = 1 + 2 * geometry::scaleOf (v);   // (crops are whole source pixels: a small window shown large lands a hair over)
            if (std::abs (l.w / l.h - a) / a > 0.012 || l.x < -t || l.y < -t || l.x + l.w > s.width + t || l.y + l.h > s.height + t)
            {
                std::cerr << "  outside: " << l.x << "," << l.y << " " << l.w << "x" << l.h << " aspect " << a << std::endl;
                return false;
            }
            if (! s.fill && ! arrange::isCamera (v) && v.layer.crop.any() && ! s.portrait()) return false;   // (screens: whole)
        }
        return true;
    };
    // Fill: no point of the shot without a picture
    auto covered = [] (const Shot& s)
    {
        for (double x = 1.5; x < s.width; x += 13.7)
            for (double y = 1.5; y < s.height; y += 13.7)
                if (std::none_of (s.video.begin(), s.video.end(), [&] (const VideoSource& v)
                    { const auto& l = v.layer; return l.visible && x >= l.x - 1 && x <= l.x + l.w + 1 && y >= l.y - 1 && y <= l.y + l.h + 1; })) return false;
        return true;
    };
    using Ids = std::vector<std::string>;
    const std::pair<int, int> sizes[] = { { 1920, 1080 }, { 1080, 1920 }, { 1080, 1080 }, { 1080, 1350 } };
    for (const auto& [W, H] : sizes)
        for (int cameras = 0; cameras <= 3; ++cameras)
            for (int screens = 0; screens <= 3; ++screens)
                for (const int turned : { 0, 90 })
                for (const bool fill : { false, true })
                {
                    Shot s;
                    s.fill = fill;
                    s.width = W; s.height = H;
                    const int n = cameras + screens;
                    // (cameras of several shapes, one turned; a narrow window among the screens)
                    for (int i = 0; i < cameras; ++i) s.video.push_back (source (true, i == 1 ? 1280 : 1920, i == 1 ? 960 : 1080, i == 0 ? turned : 0));
                    for (int i = 0; i < screens; ++i) s.video.push_back (source (false, i == 1 ? 500 : 2560, i == 1 ? 1100 : 1440, 0));
                    // the user's own muted camera and a title: never touched by the pictures' places
                    auto mine = source (true, 1280, 720, 270);
                    mine.layer.setMuted (true);
                    s.video.insert (s.video.begin(), mine);
                    Ids want;
                    if (n == 1) want = { "full" };
                    else if (n > 1)
                    {
                        if (H > W) want.push_back ("stack");
                        if (screens > 0) want.push_back ("screenBig");
                        if (cameras > 0) want.push_back ("cameraBig");
                        if (H <= W) { if (n == 2) want.push_back ("side"); else { want.push_back ("grid"); want.push_back ("column"); } }
                        if (screens > 0) want.push_back ("screenOnly");
                        if (cameras > 0) want.push_back ("cameraOnly");
                    }
                    CHECK (ids (s) == want);
                    bool ok = true;
                    for (const auto& id : want)
                    {
                        arrange::use (s, id);
                        ok = ok && (! fill || covered (s));
                        ok = ok && inside (s) && arrange::currentOption (s) == id && ids (s) == want;   // (the Only ones keep the list)
                        ok = ok && s.video.front().id == mine.id && s.video.front().layer == mine.layer;
                        const bool only = id == "screenOnly" || id == "cameraOnly";
                        const auto visible = std::count_if (s.video.begin(), s.video.end(), [] (const VideoSource& v) { return v.layer.visible; });
                        ok = ok && visible == (only ? 1 : n);
                        const auto rotation = [&] { int t = 0; for (const auto& v : s.video) t += v.layer.rotation; return t; };
                        ok = ok && rotation() == 270 + (cameras > 0 ? turned : 0);
                        // which swaps there are, taking turns, and all the way round to where it began
                        const bool c = cameras > 1 && id != "screenOnly", d = screens > 1 && id != "cameraOnly";
                        const auto began = s.video;
                        CHECK (arrange::nextSwap (s, id) == (c ? arrange::Swap::cameras : d ? arrange::Swap::screens : arrange::Swap::none));
                        if (! c && ! d)
                        {
                            CHECK (arrange::swap (s, id) == arrange::Swap::none);
                            for (size_t i = 0; i < began.size(); ++i) ok = ok && began[i].id == s.video[i].id && began[i].layer == s.video[i].layer;
                            continue;
                        }
                        int round = 1;
                        if (c) round *= cameras;
                        if (d) round *= screens;
                        if (c && d) round = 2 * std::lcm (cameras, screens);
                        for (int k = 0; k < round; ++k)
                        {
                            const auto before = s.video;
                            const auto which = arrange::swap (s, id);
                            ok = ok && which == (c && d ? (k % 2 == 0 ? arrange::Swap::cameras : arrange::Swap::screens) : c ? arrange::Swap::cameras : arrange::Swap::screens);
                            // each place in the list keeps its kind; those of the swapped kind have another picture, the rest the same one
                            for (size_t i = 1; i < before.size(); ++i)
                            {
                                const bool cam = arrange::isCamera (before[i]);
                                ok = ok && cam == arrange::isCamera (s.video[i]);
                                ok = ok && (before[i].id != s.video[i].id) == (cam == (which == arrange::Swap::cameras));
                            }
                            if (ok && ! (inside (s) && arrange::currentOption (s) == id))
                                std::cerr << "  swap " << k << " of " << id << ": inside " << inside (s) << ", chosen '" << arrange::currentOption (s) << "'" << std::endl;
                            ok = ok && inside (s) && arrange::currentOption (s) == id;
                        }
                        for (size_t i = 0; i < began.size(); ++i) ok = ok && began[i].id == s.video[i].id && (began[i].layer == s.video[i].layer || began[i].layer.mutedByLayout);   // (one an Only mutes: its box doesn't matter)
                        ++looked;
                        if (! ok)
                        {
                            std::cerr << "  after " << id << ": inside " << inside (s) << ", chosen '" << arrange::currentOption (s) << "'";
                            for (const auto& v : s.video) std::cerr << " | " << (arrange::isCamera (v) ? "camera " : "screen ") << v.layer.x << "," << v.layer.y << " " << v.layer.w << "x" << v.layer.h << " aspect " << geometry::aspect (v);
                            std::cerr << std::endl;
                            break;
                        }
                    }
                    if (! ok) std::cerr << "  layouts: " << W << "x" << H << ", " << cameras << " cameras, " << screens << " screens, turned " << turned << (fill ? ", Fill" : "") << std::endl;
                    CHECK (ok);
                }
    {
        // the owner's example: area A shows camera 1 and area B camera 2; the second click puts 2 in A and 1 in B
        Shot s;
        s.video = { source (false, 1920, 1080, 0), source (true, 1920, 1080, 0), source (true, 1920, 1080, 0) };
        const auto c1 = s.video[1].id, c2 = s.video[2].id;
        for (const char* id : { "screenBig", "cameraBig", "grid", "column" })
        {
            arrange::use (s, id);
            const auto a = s.findVideo (c1)->layer, b = s.findVideo (c2)->layer;
            CHECK (a.x != b.x || a.y != b.y);
            arrange::swap (s, id);
            CHECK (s.findVideo (c1)->layer == b && s.findVideo (c2)->layer == a);
            arrange::swap (s, id);
            CHECK (s.findVideo (c1)->layer == a && s.findVideo (c2)->layer == b);
        }
        // nothing covered in a column
        arrange::use (s, "column");
        CHECK (near (s.video[0].layer.w, 1440) && near (s.video[1].layer.x, 1440) && near (s.video[2].layer.y, s.video[1].layer.y + s.video[1].layer.h, 2));
        // moved by hand: none chosen; the click puts it back, unswapped
        arrange::use (s, "grid");
        const auto was = s.video;
        geometry::moveTo (s.video[1], 700, 100);
        CHECK (arrange::currentOption (s).empty());
        arrange::use (s, "grid");
        CHECK (arrange::currentOption (s) == "grid" && s.video[1].id == was[1].id && s.video[1].layer == was[1].layer);
        // a title: placed with a layout, left alone by a swap, and moving it changes no layout
        VideoSource t = source (true, 400, 100, 0);
        t.kind = VideoKind::text;
        s.video.push_back (t);
        arrange::use (s, "cameraBig");
        s.findVideo (t.id)->layer.x = 77;
        CHECK (arrange::currentOption (s) == "cameraBig");
        const auto title = s.findVideo (t.id)->layer;
        arrange::swap (s, "cameraBig");
        CHECK (s.findVideo (t.id)->layer == title && s.video.back().id == t.id);
        // Only: the rest muted by the layout, kept in the file, shown again by the next one and by Auto Arrange
        arrange::use (s, "cameraOnly");
        CHECK (s.findVideo (t.id)->layer.visible && ! s.findVideo (c1)->layer.visible != ! s.findVideo (c2)->layer.visible);
        Project q;
        q.addShot ("Only") = s;
        auto back = projectfile::fromJson (projectfile::toJson (q)).shots[0];
        CHECK (arrange::currentOption (back) == "cameraOnly" && arrange::count (back) == 3);
        arrange::use (back, "grid");
        for (const auto& v : back.video) CHECK (v.layer.visible && ! v.layer.mutedByLayout);
        arrange::apply (s, 0);
        for (const auto& v : s.video) CHECK (v.layer.visible && ! v.layer.mutedByLayout);
        // one the user shows and mutes again during an Only is the user's: it stays muted
        arrange::use (s, "screenOnly");
        s.findVideo (c1)->layer.setMuted (false);
        CHECK (arrange::currentOption (s).empty());
        s.findVideo (c1)->layer.setMuted (true);
        arrange::use (s, "side");
        CHECK (! s.findVideo (c1)->layer.visible && s.findVideo (c2)->layer.visible);
        // Auto Arrange goes on from the layout chosen here
        s.findVideo (c1)->layer.setMuted (false);
        arrange::use (s, "cameraBig");
        CHECK (arrange::next (s) == 2);
        // a camera's real size arrives after the layout: the same layout again, the shot filled, nothing swapped back
        arrange::swap (s, "cameraBig");
        const auto order = s.video;
        for (auto& v : s.video) if (arrange::isCamera (v)) geometry::setNativeSize (v, 1600, 1200);
        CHECK (arrange::currentOption (s).empty());
        arrange::refit (s, "cameraBig");
        CHECK (arrange::currentOption (s) == "cameraBig" && near (s.video[0].layer.w, 1920, 1) && near (s.video[0].layer.h, 1080, 1));
        for (size_t i = 0; i < order.size(); ++i) CHECK (order[i].id == s.video[i].id);
        // not one of its layouts: nothing happens
        const auto still = s.video;
        arrange::use (s, "stack");
        CHECK (s.video[0].layer == still[0].layer && arrange::nextSwap (s, "stack") == arrange::Swap::none);
    }
    {
        // Fill (the owner's mockup, 2026-12-29): a wide window, a 16:9 and a 4:3 camera
        Shot s;
        s.video = { source (false, 2820, 1276, 0), source (true, 1920, 1080, 0), source (true, 1600, 1200, 0) };
        const auto w = s.video[0].id, c1 = s.video[1].id, c2 = s.video[2].id;
        auto box = [&] (const std::string& id, double x, double y, double bw, double bh)
        { const auto& l = s.findVideo (id)->layer; return near (l.x, x, 1.5) && near (l.y, y, 1.5) && near (l.w, bw, 2.5) && near (l.h, bh, 2.5); };
        auto alike = [&] (const std::string& a, const std::string& b)
        { const auto& p2 = s.findVideo (a)->layer; const auto& q2 = s.findVideo (b)->layer; return near (p2.w, q2.w, 2) && near (p2.h, q2.h, 2); };
        arrange::use (s, "screenBig");
        CHECK (! covered (s) && ! alike (c1, c2));   // Fit: black above and below the window
        const auto fitted = s.video;
        arrange::setFill (s, true);
        CHECK (s.fill && arrange::currentOption (s) == "screenBig" && covered (s) && alike (c1, c2) && box (w, 0, 0, 1920, 1080));
        arrange::setFill (s, false);   // and back: as it was
        for (size_t i = 0; i < fitted.size(); ++i) CHECK (s.video[i].id == fitted[i].id && s.video[i].layer == fitted[i].layer);
        arrange::setFill (s, true);
        arrange::use (s, "cameraBig");
        CHECK (box (c1, 0, 0, 1920, 1080) && alike (w, c2));
        arrange::use (s, "screenBig");
        arrange::use (s, "grid");
        CHECK (box (w, 0, 0, 960, 540) && box (c2, 0, 540, 960, 540) && box (c1, 960, 0, 960, 1080));
        // a swap, then the switch: still swapped
        arrange::swap (s, "grid");
        CHECK (box (c1, 0, 540, 960, 540) && box (c2, 960, 0, 960, 1080));
        arrange::setFill (s, false);
        CHECK (arrange::currentOption (s) == "grid" && s.findVideo (c1)->layer.y >= 539);
        arrange::setFill (s, true);
        arrange::use (s, "column");
        CHECK (box (w, 0, 0, 1440, 1080) && alike (c1, c2));
        // Only, switched: still the one picture, and the rest come back
        arrange::use (s, "screenOnly");
        arrange::setFill (s, false);
        CHECK (arrange::currentOption (s) == "screenOnly" && ! covered (s));
        arrange::setFill (s, true);
        CHECK (covered (s));
        arrange::use (s, "grid");
        CHECK (s.findVideo (c1)->layer.visible && s.findVideo (c2)->layer.visible);
        // moved by hand: the switch moves nothing
        geometry::moveTo (*s.findVideo (c1), 300, 200);
        const auto still = s.video;
        arrange::setFill (s, false);
        for (size_t i = 0; i < still.size(); ++i) CHECK (s.video[i].layer == still[i].layer);
        // kept in the file; a new shot (and an older file's): Fit
        s.fill = true;
        Project q;
        q.addShot ("Fill") = s;
        CHECK (projectfile::fromJson (projectfile::toJson (q)).shots[0].fill && ! Shot().fill);
        // vertical: equal bands; the screen above, the cameras sharing the rest; an upright window covers it all
        s.width = 1080; s.height = 1920;
        arrange::use (s, "stack");
        CHECK (box (w, 0, 0, 1080, 640) && alike (c1, c2) && alike (w, c1));
        arrange::use (s, "screenBig");
        CHECK (box (w, 0, 0, 1080, 1296) && alike (c1, c2) && near (s.findVideo (c1)->layer.w, 540, 2));
        geometry::setNativeSize (*s.findVideo (w), 1000, 1700);
        arrange::use (s, "screenBig");
        CHECK (box (w, 0, 0, 1080, 1920) && covered (s));
    }
    {
        // the part of a turned picture its box shows
        VideoSource v = source (true, 1000, 500, 0);
        v.layer.crop = { 50, 0, 100, 200 };   // top, bottom, left, right
        auto is = [&] (double x, double y, double w, double h)
        { const auto r = geometry::shownPart (v); return near (r.x, x, 1e-3) && near (r.y, y, 1e-3) && near (r.w, w, 1e-3) && near (r.h, h, 1e-3); };
        CHECK (is (0.1, 0.1, 0.7, 0.9));
        v.layer.rotation = 90;    // (its top now at the right, its left at the top)
        CHECK (is (0, 0.1, 0.9, 0.7));
        v.layer.rotation = 180;
        CHECK (is (0.2, 0, 0.7, 0.9));
        v.layer.rotation = 270;   // (its top at the left, its right at the top)
        CHECK (is (0.1, 0.2, 0.9, 0.7));
        v.layer = { 0, 0, 100, 50 };
        v.layer.zoom = 2;
        CHECK (is (0.25, 0.25, 0.5, 0.5));
    }
    std::cout << "  " << looked << " layouts swapped all the way round" << std::endl;
}

// The Layout section's small pictures: each source's whole picture, turned as its layer; muted ones too; a turned one
// anew at once, also while recording
static void testSourcePictures (const fs::path& out)
{
    std::cout << "== the layouts' small pictures ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Small", 1280, 720);
    auto a = pattern (p, "1280x720"), b = pattern (p, "640x480");
    b.layer.setMuted (true);
    s.video = { a, b };
    p.settings.folder = out.string();
    arrange::use (s, "full");
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    std::map<std::string, SourcePicture> got;
    std::map<std::string, std::uint64_t> seq;
    auto wait = [&] (const std::string& id)
    {
        for (int i = 0; i < 30; ++i) { runFor (0.1); if (engine->takeSourcePicture (id, got[id], seq[id])) return true; }
        return false;
    };
    CHECK (wait (a.id) && got[a.id].image.width() == 320 && got[a.id].image.height() == 180);
    CHECK (wait (b.id) && got[b.id].image.width() == 320 && got[b.id].image.height() == 240);
    std::error_code ec;
    fs::create_directories (out / "small", ec);
    std::string error;
    CHECK (engine->startRecording (out / "small", error));
    geometry::setRotation (s.video[0], 90);
    engine->sync (p, { s.id });
    CHECK (wait (a.id) && got[a.id].rotation == 90 && got[a.id].image.width() == 180 && got[a.id].image.height() == 320);
    bool stopped = false;
    engine->stopRecording ([&] (auto&&...) { stopped = true; });
    for (int i = 0; i < 50 && ! stopped; ++i) runFor (0.1);
    CHECK (stopped);
    engine->forgetProject();
    std::uint64_t none = 0;
    SourcePicture gone;
    CHECK (! engine->takeSourcePicture (a.id, gone, none));
}

static void testRates()
{
    CHECK (rates::common ({}) == rates::standard());
    CHECK ((rates::common ({ { 30.0, 30.0 }, { 60.0, 24.0 } }) == std::vector<int> { 24, 25, 30 }));
    CHECK ((rates::common ({ { 29.97 } }) == std::vector<int> { 24, 25, 30 }));
    CHECK ((rates::common ({ { 15.0 } }) == std::vector<int> { 24 }));
    CHECK (rates::choose (60, { 24, 25, 30 }) == 30);
    CHECK (rates::choose (25, { 24, 25, 30 }) == 25);
    CHECK (rates::choose (20, { 24, 25, 30 }) == 24);
}

// A window source finds its window again after it, its app or Wuvi was restarted (the owner, 2026-12-21)
static void testWindows()
{
    std::cout << "== windows found again ==" << std::endl;
    using windows::Info;
    const Info synth { "10", "com.a.host", "Host", "", 1014, 764, 1, true };
    const Info main { "11", "com.a.host", "Host", "Song - Tracks", 1920, 1009, 1, true };
    VideoSource v;
    v.kind = VideoKind::window;
    v.device = "10";
    v.deviceName = "Host: untitled window 1014 \xC3\x97 764";
    // from before 0.6.2 (nothing remembered): by its shown name
    CHECK (windows::current (v, { main, synth }) != nullptr && windows::shownName ("Host", "", 1014, 764) == v.deviceName);
    auto synth2 = synth; synth2.id = "90"; synth2.pid = 2;
    auto main2 = main; main2.id = "91"; main2.pid = 2;
    const std::vector<Info> restarted { main2, synth2 };
    CHECK (windows::current (v, restarted) == nullptr);
    const auto* f = windows::find (v, restarted, {});
    CHECK (f != nullptr && f->id == "90");
    // remembered: an untitled one by app and size
    CHECK (windows::remember (v, synth) && ! windows::remember (v, synth));
    f = windows::find (v, restarted, {});
    CHECK (f != nullptr && f->id == "90");
    // the same size in another app, or hidden: no; two alike: no guess, unless one was open beside it before
    auto other = synth2; other.app = "com.b.other";
    auto hidden = synth2; hidden.onScreen = false;
    CHECK (windows::find (v, { main2, other, hidden }, {}) == nullptr);
    auto twin = synth2; twin.id = "92";
    bool several = false;
    CHECK (windows::find (v, { synth2, twin }, {}, &several) == nullptr && several);
    const std::vector<Info> l1 { synth2, twin };
    f = windows::find (v, l1, { "92" }, &several);
    CHECK (f != nullptr && f->id == "90" && ! several);
    // a titled one: by its title at any size; two of that title: the same size; a new title: the same size
    VideoSource t;
    t.kind = VideoKind::window;
    t.device = "11";
    windows::remember (t, main);
    auto resized = main2; resized.width = 1200;
    const std::vector<Info> l2 { synth2, resized };
    f = windows::find (t, l2, {});
    CHECK (f != nullptr && f->id == "91");
    auto big = main2; big.id = "93";
    const std::vector<Info> l3 { resized, big };
    f = windows::find (t, l3, {});
    CHECK (f != nullptr && f->id == "93");
    auto renamed = main2; renamed.title = "Other song - Tracks";
    const std::vector<Info> l4 { synth2, renamed };
    f = windows::find (t, l4, {});
    CHECK (f != nullptr && f->id == "91");
    // its number now another app's: not its window
    auto reused = other; reused.id = "11";
    CHECK (windows::current (t, { reused }) == nullptr);
    // kept in the project
    Project p;
    auto& s = p.addShot ("W", 640, 360);
    t.id = p.newId ('v');
    s.video.push_back (t);
    const auto back = projectfile::fromJson (projectfile::toJson (p));
    const auto& b = back.shots[0].video[0];
    CHECK (b.windowApp == "com.a.host" && b.windowTitle == "Song - Tracks" && b.windowW == 1920 && b.windowH == 1009);
}

// Every shot, source and plug-in slot has an id of its own that stays (the owner, 2026-12-21)
static void testIds()
{
    std::cout << "== ids ==" << std::endl;
    auto all = [] (const Project& p)
    {
        std::vector<std::string> ids;
        for (const auto& s : p.shots) { ids.push_back (s.id); for (const auto& v : s.video) ids.push_back (v.id); }
        for (const auto& a : p.audio) { ids.push_back (a.id); for (const auto& x : a.strip.plugins) ids.push_back (x.id); }
        for (const auto& x : p.master.strip.plugins) ids.push_back (x.id);
        return ids;
    };
    auto unique = [] (const std::vector<std::string>& ids)
    {
        return std::set<std::string> (ids.begin(), ids.end()).size() == ids.size() && std::count (ids.begin(), ids.end(), "") == 0;
    };
    // everything with the same name: told apart all the same; saved and read back: the same ids, renamed or moved
    Project p;
    for (int i = 0; i < 2; ++i)
    {
        auto& s = p.addShot ("Same", 640, 360);
        for (int k = 0; k < 2; ++k) s.video.push_back (pattern (p, "320x180"));
        auto a = tone (p, "440", "Same");
        a.strip.plugins.push_back ({ p.newId ('p'), "x", "Same", "", true });
        p.audio.push_back (a);
    }
    const auto ids = all (p);
    CHECK (unique (ids));
    CHECK (all (projectfile::fromJson (projectfile::toJson (p))) == ids);
    // a deleted one's id is never given again, also after a save
    const auto gone = p.addShot ("Gone", 640, 360).id;
    p.removeShot (gone);
    auto back = projectfile::fromJson (projectfile::toJson (p));
    CHECK (back.addShot ("New", 640, 360).id != gone);
    // a file with ids missing or there twice: the first keeps its own, the others get new ones
    auto bad = p;
    bad.shots[1].id = bad.shots[0].id;
    bad.shots[1].video[0].id = bad.shots[0].video[0].id;
    bad.shots[1].video[1].id.clear();
    bad.audio[1].id = "master";
    bad.audio[1].strip.plugins[0].id = bad.audio[0].strip.plugins[0].id;
    const auto fixed = projectfile::fromJson (projectfile::toJson (bad));
    CHECK (unique (all (fixed)) && fixed.audio[1].id != "master");
    CHECK (fixed.shots[0].id == p.shots[0].id && fixed.shots[0].video[0].id == p.shots[0].video[0].id && fixed.audio[0].id == p.audio[0].id);
}

static void testProjectFile (const fs::path& out)
{
    Project p = projectfile::starter();
    CHECK (p.shots.size() == 1 && p.shots[0].name == "Shot 1");
    auto& s2 = p.addShot ("Camera close-up \xE2\x80\x94 \"vertical\"", 1080, 1920);
    s2.active = false;
    auto v = pattern (p, "1280x720");
    v.layer = { 10.5, 20, 300, 168.75, 90, { 1, 2, 3, 4 }, true };
    s2.video.push_back (v);
    auto a = tone (p, "440", "Mic");
    a.gainDb = -6.5;
    a.channels = 2;
    a.firstChannel = 2;
    a.strip.eqOn = true;
    a.strip.bands[1] = { 4.5, 1200, 2 };
    a.strip.compOn = true;
    a.strip.threshold = -24;
    a.strip.pan = -0.4;
    a.strip.plugins.push_back ({ p.newId ('p'), "AudioUnit:Effects/aufx,dely,appl", "A delay", "c3RhdGU=", false });
    p.audio.push_back (a);
    p.master.gainDb = -3;
    p.master.mono = true;
    p.master.strip.limitOn = true;
    p.master.strip.ceilingDb = -2;
    p.settings.container = Container::mp4;
    p.settings.codec = VideoCodec::hevc;
    p.settings.fps = 25;
    std::string error;
    const auto file = out / "roundtrip.wuvi";
    CHECK (projectfile::save (p, file, error));
    Project q;
    CHECK (projectfile::load (file, q, error));
    CHECK (q.shots.size() == 2);
    CHECK (q.shots[1].name == s2.name && ! q.shots[1].active && q.shots[1].width == 1080);
    CHECK (q.shots[1].video.size() == 1 && q.shots[1].video[0].layer == v.layer && q.shots[1].video[0].nativeW == 1280);
    CHECK (q.audio.size() == 1 && near (q.audio[0].gainDb, -6.5, 1e-9) && q.audio[0].firstChannel == 2);
    CHECK (q.audio.size() == 1 && q.audio[0].strip == a.strip);   // the channel: EQ, compressor, pan, plug-ins
    CHECK (q.master == p.master);
    // a file from 0.2 (the sound per shot): every shot's sources become the project's, the same source once
    {
        const std::string old = R"({"wuvi":1,"nextId":9,"settings":{},"shots":[
            {"id":"s1","name":"A","video":[],"audio":[{"id":"a2","name":"Mic","kind":"input","device":"Interface","firstChannel":0,"channels":1,"gainDb":-3},
                                                    {"id":"a3","name":"System audio","kind":"system","channels":2}]},
            {"id":"s4","name":"B","video":[],"audio":[{"id":"a5","name":"Mic again","kind":"input","device":"Interface","firstChannel":0,"channels":1},
                                                    {"id":"a6","name":"Guitar","kind":"input","device":"Interface","firstChannel":1,"channels":1}]}]})";
        json::Value j;
        std::string e;
        CHECK (json::read (old, j, e));
        const auto m = projectfile::fromJson (j);
        CHECK (m.audio.size() == 3);
        if (m.audio.size() == 3)
            CHECK (m.audio[0].id == "a2" && near (m.audio[0].gainDb, -3, 1e-9) && m.audio[1].kind == AudioKind::system && m.audio[2].name == "Guitar");
    }
    CHECK (q.settings.container == Container::mp4 && q.settings.codec == VideoCodec::hevc && q.settings.fps == 25);
    CHECK (q.nextId == p.nextId);
    CHECK (q.newId ('v') != v.id);
    // the Look panel, global (2026-12-15): kept in the settings; an older file's per-shot look becomes everyone's
    {
        Project l = projectfile::starter();
        l.settings.cameraLook = { true, true, 0.25, -0.5, 0.1, 0.3, "jazz", "moody", 0.2, -0.4, 0.6, -0.8 };
        Project back = projectfile::fromJson (projectfile::toJson (l));
        const auto& c = back.settings.cameraLook;
        CHECK (near (c.lookHighlights, 0.2, 1e-9) && near (c.lookMidtones, -0.4, 1e-9) && near (c.lookShadows, 0.6, 1e-9) && near (c.lookBlacks, -0.8, 1e-9));
        CHECK (c.lookOn && c.matchOn && near (c.lookBrightness, 0.25, 1e-9) && near (c.lookContrast, -0.5, 1e-9)
               && near (c.lookSaturation, 0.3, 1e-9) && c.beat == "jazz" && c.look == "moody");
        json::Value old;
        CHECK (json::read ("{\"wuvi\": 1, \"settings\": {}, \"shots\": [{\"id\": \"s1\"}, {\"id\": \"s2\", \"lookOn\": true, "
                           "\"look\": \"vintage\", \"beat\": \"disco\", \"lookHue\": 0.5}]}", old, error));
        const auto& o = projectfile::fromJson (old).settings.cameraLook;
        CHECK (o.lookOn && o.look == "vintage" && o.beat == "disco" && near (o.lookHue, 0.5, 1e-9));
    }
    // not a project
    json::Value j;
    CHECK (! json::read ("{\"a\":", j, error));
    CHECK (json::read ("{\"a\": [1, 2.5, \"x\\u00e9\", true, null]}", j, error) && j["a"].items().size() == 5
           && j["a"].items()[2].str() == "x\xC3\xA9");
    // formats
    CHECK (! fits (Container::mp4, wuvi::AudioCodec::pcm24) && effectiveAudio ({ Container::mp4, VideoCodec::h264, wuvi::AudioCodec::pcm24 }) == wuvi::AudioCodec::aac);
    CHECK (! fits (Container::mp4, VideoCodec::prores422) && fits (Container::mov, VideoCodec::prores422));
}

// Measure Picture Delay's "hands meet" point, without the engine's timing: pictures 4 ms apart whose movement comes in
// uneven steps (7, 14, 0, 7 ...: a bar crossing a coarse grid), stopping 80 ms after each clap. A dip between two
// steps must not count as the stop (the engine test measured ~42 ms like that, now and then).
static void testPictureStop()
{
    std::cout << "== align: the picture's stop, moving in uneven steps ==" << std::endl;
    const double rate = 48000, late = 0.08;
    std::vector<float> audio ((size_t) (rate * 6.5), 0.0f);
    std::uint32_t seed = 99;
    auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / (float) (1u << 24) * 2.0f - 1.0f; };
    for (int c = 1; c <= 5; ++c)
        for (int i = 0; i < (int) (0.1 * rate); ++i) audio[(size_t) (c * rate) + (size_t) i] = 0.5f * rnd();
    std::vector<double> t, m;
    const double cycle[4] = { 7, 14, 0, 7 };
    for (int k = 0; k * 0.004 < 6.4; ++k)
    {
        const double at = k * 0.004;
        double motion = 0;
        for (int c = 1; c <= 5; ++c)
        {
            const double stop = c + late, from = stop - 0.15;
            if (at > from && at <= stop)
            {
                const int last = (int) std::floor ((stop - at) / 0.004 + 1e-9);   // 0 = the last moving picture
                motion = last <= 2 ? 7.0 : cycle[k % 4];                             // (ends in even steps)
            }
        }
        t.push_back (at);
        m.push_back (motion);
    }
    const auto r = align::measurePictureDelay (t, m, audio, 0.0, rate);
    std::cout << "  measured " << r.seconds * 1000 << " ms from " << r.used << " claps (spread " << r.spread * 1000 << " ms)" << std::endl;
    CHECK (r.found && r.used >= 4);
    CHECK (std::abs (r.seconds - late) <= 0.008);
}

static void testAlign()
{
    // a noisy "voice" heard by two microphones: b 37.5 ms later, quieter, with its own hiss
    const int rate = 48000, n = rate * 3, delay = 1800;
    std::vector<float> src ((size_t) (n + delay));
    std::uint32_t seed = 12345;
    auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / (float) (1u << 24) * 2.0f - 1.0f; };
    for (size_t i = 0; i < src.size(); ++i)
    {
        const float env = ((i / 2400) % 3 == 0) ? 0.0f : 0.3f;   // bursts, like syllables
        src[i] = env * rnd();
    }
    std::vector<float> a ((size_t) n), b ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        a[(size_t) i] = src[(size_t) (i + delay)] + 0.01f * rnd();
        b[(size_t) i] = 0.5f * src[(size_t) i + 0] * 1.0f + 0.01f * rnd();   // b[i] = src[i]: a's sound, delay later
    }
    auto r = align::measure (a, b, rate / 2);
    CHECK (r.found && r.lag == delay);
    r = align::measure (b, a, rate / 2);
    CHECK (r.found && r.lag == -delay);
    // nothing in common (two different noises): not found
    std::vector<float> c ((size_t) n);
    for (auto& v : c) v = 0.3f * rnd();
    CHECK (! align::measure (a, c, rate / 2).found);
    // silence: not found
    CHECK (! align::measure (a, std::vector<float> ((size_t) n, 0.0f), rate / 2).found);
    // a different rate: resampled first
    const auto b44 = align::resample (b, 48000, 44100);
    CHECK (std::abs ((double) b44.size() - n * 44100.0 / 48000.0) < 2);
    r = align::measure (a, align::resample (b44, 44100, 48000), rate / 2);
    CHECK (r.found && std::abs (r.lag - delay) <= 2);
}

static void testNaming()
{
    CHECK (naming::safeName ("a/b:c") == "a-b-c");
    CHECK (naming::safeName ("  .hidden ") == "hidden");
    CHECK (naming::safeName ("") == "Shot");
    CHECK (naming::cameraAndItsMic ("Desk Screen Camera", "Desk Screen Microphone"));
    CHECK (naming::cameraAndItsMic ("USB Cam", "USB Cam"));
    CHECK (! naming::cameraAndItsMic ("Desk Screen Camera", "Laptop Microphone"));
    CHECK (! naming::cameraAndItsMic ("Desk Screen Camera", "Desk Screen Speakers"));
    CHECK (! naming::cameraAndItsMic ("Camera", "Microphone"));
    CHECK (! naming::cameraAndItsMic ("", ""));
    Shot a, b;
    a.name = "Same"; b.name = "Same";
    const auto files = naming::shotFiles ("/x", { &a, &b }, Container::mp4);
    CHECK (files.size() == 2 && files[0].filename() == "Same.mp4" && files[1].filename() == "Same 2.mp4");
    // one shot alone (2026-12-17): no folder, the date and time in its name; several: a take folder
    std::tm tm {};
    tm.tm_year = 126; tm.tm_mon = 11; tm.tm_mday = 17; tm.tm_hour = 14; tm.tm_min = 5; tm.tm_sec = 12; tm.tm_isdst = -1;
    const auto when = std::chrono::system_clock::from_time_t (std::mktime (&tm));
    const auto one = naming::takeFiles ("/nowhere", when, { &a }, Container::mov);
    CHECK (one.files.size() == 1 && one.files[0] == "/nowhere/Same 2026-12-17 14.05.12.mov" && one.place == one.files[0]);
    const auto two = naming::takeFiles ("/nowhere", when, { &a, &b }, Container::mov);
    CHECK (two.files.size() == 2 && two.place == "/nowhere/Wuvi 2026-12-17 14.05.12" && two.files[1] == "/nowhere/Wuvi 2026-12-17 14.05.12/Same 2.mov");
    CHECK (naming::stillFile ("/nowhere", when, a) == "/nowhere/Same 2026-12-17 14.05.12.png");
}

// Camera colour (Core/Look): a dark, blue-cast picture is brightened and neutralised; a second camera with a warm
// cast is matched to the first; the presets differ from Natural and keep grey grey (except the tinted ones)
// Match (2026-12-14): the camera with the cooler skin is the reference and stays as it is; in the other, the face's
// skin and the clothes below it are brought near the reference's; a dark red wall isn't skin; the face and the clothes
// are found on a grid; one camera alone is left as it is
// Evening out (2026-12-18, the owner's two cameras): DELICATE (the owner's take: a balance per channel and a curve
// through the face looked very odd) - one brightness, one contrast, one saturation, small. A near-white face is
// brought down a little, a warm colourful one calmed a little; no pixel moves far; a picture already fine is left
static void testEvenOut()
{
    std::cout << "== evening out ==" << std::endl;
    using namespace look;
    auto camera = [] (Rgb room, Rgb face)
    {
        std::vector<Rgb> px;
        for (int y = 0; y < 36; ++y)
            for (int x = 0; x < 64; ++x)
            {
                const double k = 0.3 + 1.2 * (((x * 7 + y * 13) % 10) / 10.0);
                Rgb c { room[0] * k, room[1] * k, room[2] * k };
                if (x >= 28 && x < 36 && y >= 8 && y < 20) c = face;
                px.push_back ({ std::clamp (c[0], 0.0, 1.0), std::clamp (c[1], 0.0, 1.0), std::clamp (c[2], 0.0, 1.0) });
            }
        return px;
    };
    const Face face { 28 / 64.0, 8 / 36.0, 8 / 64.0, 12 / 36.0 };
    const auto lumaOf = [] (const Rgb& c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; };
    const auto bright = camera ({ 0.55, 0.40, 0.36 }, { 0.86, 0.88, 0.92 }), warm = camera ({ 0.40, 0.30, 0.27 }, { 0.80, 0.58, 0.44 });
    const auto rb = evenOut (bright, 64, face), rw = evenOut (warm, 64, face);
    std::cout << "  bright: gamma " << rb.gamma << " contrast " << rb.contrast << " saturation " << rb.saturation
              << "; warm: gamma " << rw.gamma << " contrast " << rw.contrast << " saturation " << rw.saturation << std::endl;
    CHECK (rb.gamma > 1 && rb.gamma <= 1.15);                    // (the near-white face down, a little)
    CHECK (rw.saturation < 1 && rw.saturation >= 0.88);          // (the colourful face calmed, a little)
    for (const auto* r : { &rb, &rw })
        for (const auto& px : { bright, warm })
            for (size_t i = 0; i < px.size(); i += 37)
            {
                const auto o = r->apply (px[i]);
                for (size_t c = 0; c < 3; ++c) CHECK (std::abs (o[c] - px[i][c]) < 0.13);   // (no pixel moves far)
            }
    CHECK (lumaOf (rb.apply ({ 0.86, 0.88, 0.92 })) < lumaOf ({ 0.86, 0.88, 0.92 }));
    // no colour cast added: a grey stays grey
    const auto g = rw.apply ({ 0.5, 0.5, 0.5 });
    CHECK (std::abs (g[0] - g[2]) < 1e-6 && std::abs (g[0] - g[1]) < 1e-6);
}

// Match worked out once (2026-12-18, the owner): turned on, "matching" for a moment, then held (no more work)
static void testMatchHeld()
{
    std::cout << "== Match held ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Two", 1280, 720);
    auto a = pattern (p, "1280x720"), b = pattern (p, "640x360");
    geometry::fit (a, s.width, s.height);
    geometry::fit (b, 640, 360);
    s.video.push_back (a);
    s.video.push_back (b);
    p.settings.cameraLook.matchOn = true;
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    engine->setPreviewSize (s.id, 640);
    bool sawBusy = false, done = false;
    double took = 0;
    for (int i = 0; i < 60 && ! done; ++i)
    {
        runFor (0.05);
        if (engine->matching()) sawBusy = true;
        else if (sawBusy) { done = true; took = (i + 1) * 0.05; }
    }
    std::cout << "  worked out in about " << took << " s" << std::endl;
    CHECK (sawBusy && done && took < 2.5);
    runFor (0.5);
    CHECK (! engine->matching());   // (held: not worked out again)
}

// Looks and Match are for cameras only (the owner, 2026-12-21): a screen's picture never changes, whatever is moved
// around it while a look is on; a muted camera takes no part in matching
static void testLookCamerasOnly (const fs::path& out)
{
    std::cout << "== looks: cameras only ==" << std::endl;
    // a "screen": a flat orange picture (as the grey:0 camera's)
    const auto orange = out / "Orange.png";
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    {
        CGContextRef c = CGBitmapContextCreate (nullptr, 320, 180, 8, 0, cs, kCGImageAlphaPremultipliedLast);
        CGContextSetRGBFillColor (c, 200 / 255.0, 120 / 255.0, 60 / 255.0, 1);
        CGContextFillRect (c, CGRectMake (0, 0, 320, 180));
        CGImageRef img = CGBitmapContextCreateImage (c);
        CGImageDestinationRef d = CGImageDestinationCreateWithURL ((__bridge CFURLRef) [NSURL fileURLWithPath: [NSString stringWithUTF8String: orange.c_str()]],
                                                                   CFSTR ("public.png"), 1, nullptr);
        CGImageDestinationAddImage (d, img, nullptr);
        CGImageDestinationFinalize (d);
        CFRelease (d);
        CGImageRelease (img);
        CGContextRelease (c);
    }
    Project p;
    auto& s = p.addShot ("Cameras only", 640, 360);
    const auto id = s.id;
    auto source = [&] (const std::string& device, double x)
    {
        auto v = pattern (p, "320x180");
        v.device = device;
        v.layer.x = x; v.layer.y = 0; v.layer.w = 320; v.layer.h = 180;
        return v;
    };
    const auto camera = source ("grey:0", 0), screen = source ("picture:screen|" + orange.string(), 320);
    s.video = { camera, screen };
    p.settings.cameraLook.lookOn = true;
    p.settings.cameraLook.look = "mono";
    auto engine = Engine::create();
    engine->sync (p, { id });
    engine->setPreviewSize (id, 640);
    // how colourful (red less blue) the picture is around x, in a still of the shot
    auto colourAt = [&] (int x) -> double
    {
        const auto file = out / "Cameras only.png";
        std::error_code ec;
        fs::remove (file, ec);
        bool answered = false;
        engine->takeScreenshot (id, file, [&] (bool, std::string) { answered = true; });
        for (int i = 0; i < 80 && ! answered; ++i) runFor (0.05);
        CGImageSourceRef src = CGImageSourceCreateWithURL ((__bridge CFURLRef) [NSURL fileURLWithPath: [NSString stringWithUTF8String: file.c_str()]], nullptr);
        CGImageRef img = src != nullptr ? CGImageSourceCreateImageAtIndex (src, 0, nullptr) : nullptr;
        double result = -1;
        if (img != nullptr)
        {
            std::vector<std::uint8_t> px (640 * 360 * 4);
            CGContextRef c = CGBitmapContextCreate (px.data(), 640, 360, 8, 640 * 4, cs, kCGImageAlphaPremultipliedLast);
            CGContextDrawImage (c, CGRectMake (0, 0, 640, 360), img);
            const auto* q = px.data() + (90 * 640 + x) * 4;   // (the top row of layers)
            result = q[0] - q[2];
            CGContextRelease (c);
            CGImageRelease (img);
        }
        if (src != nullptr) CFRelease (src);
        return result;
    };
    auto settle = [&]
    {
        runFor (0.2);
        for (int i = 0; i < 60 && engine->matching(); ++i) runFor (0.05);
        runFor (0.1);
    };
    settle();
    double cam = colourAt (160), scr = colourAt (480);
    std::cout << "  Black & White on: the camera's colour " << cam << ", the screen's " << scr << std::endl;
    CHECK (std::abs (cam) < 12 && scr > 90);
    // the pictures' order changed, the look still on: the look stays with the camera
    p.findShot (id)->video = { screen, camera };
    engine->sync (p, { id });
    settle();
    cam = colourAt (160); scr = colourAt (480);
    std::cout << "  after a new order: the camera " << cam << ", the screen " << scr << std::endl;
    CHECK (std::abs (cam) < 12 && scr > 90);
    // the camera's source changed to a screen (its Edit dialog: the same source, another kind of picture)
    p.findShot (id)->video[1].device = screen.device;
    engine->sync (p, { id });
    settle();
    cam = colourAt (160);
    std::cout << "  the camera made a screen: " << cam << std::endl;
    CHECK (cam > 90);

    // Match: a muted camera takes no part, so with one left there is nothing to match
    auto second = source ("320x180", 320);
    second.layer.visible = false;
    p.findShot (id)->video = { camera, second };
    p.settings.cameraLook = {};
    p.settings.cameraLook.matchOn = true;
    engine->sync (p, { id });
    bool worked = false;
    for (int i = 0; i < 20; ++i) { runFor (0.05); worked = worked || engine->matching(); }
    CHECK (! worked);
    // shown: matched; muted and shown again: as it was matched, not worked out again
    auto show = [&] (bool on) { p.findShot (id)->video[1].layer.visible = on; engine->sync (p, { id }); };
    show (true);
    for (int i = 0; i < 20 && ! worked; ++i) { runFor (0.05); worked = engine->matching(); }
    CHECK (worked);
    settle();
    CHECK (! engine->matching());
    show (false);
    runFor (0.2);
    show (true);
    worked = false;
    for (int i = 0; i < 20; ++i) { runFor (0.05); worked = worked || engine->matching(); }
    CHECK (! worked);
    // the knobs with Look and Match off (the owner, 2026-12-21): on the camera, never the screen
    p.findShot (id)->video = { camera, screen };
    p.settings.cameraLook = {};
    engine->sync (p, { id });
    settle();
    const double camBefore = colourAt (160);
    p.settings.cameraLook.lookBrightness = 1;
    engine->sync (p, { id });
    settle();
    cam = colourAt (160); scr = colourAt (480);
    std::cout << "  Brightness up, Look off: the camera " << camBefore << " -> " << cam << ", the screen " << scr << std::endl;
    CHECK (std::abs (cam - camBefore) > 20 && scr > 135 && scr < 145);
    CGColorSpaceRelease (cs);
}

static void testMatch()
{
    std::cout << "== Match ==" << std::endl;
    using namespace look;
    // a camera on a 32 x 18 grid: a room, a face (lit skin, a darker side), and a sweater under it
    auto camera = [] (Rgb room, Rgb skin, Rgb sweater)
    {
        std::vector<Rgb> px;
        for (int y = 0; y < 18; ++y)
            for (int x = 0; x < 32; ++x)
            {
                const double k = 0.6 + 0.8 * (((x * 7 + y * 13) % 10) / 10.0);
                Rgb c = room;
                if (x >= 13 && x < 19 && y >= 3 && y < 9) c = x < 17 ? skin : Rgb { skin[0] * 0.7, skin[1] * 0.7, skin[2] * 0.7 };
                else if (x >= 9 && x < 23 && y >= 11) c = sweater;
                else c = { c[0] * k, c[1] * k, c[2] * k };
                px.push_back ({ std::clamp (c[0], 0.0, 1.0), std::clamp (c[1], 0.0, 1.0), std::clamp (c[2], 0.0, 1.0) });
            }
        return measure (px, 32);
    };
    CHECK (isSkin ({ 0.57, 0.48, 0.41 }) && isSkin ({ 0.38, 0.32, 0.31 }));
    CHECK (! isSkin ({ 0.40, 0.08, 0.08 }) && ! isSkin ({ 0.5, 0.5, 0.5 }) && ! isSkin ({ 0.2, 0.3, 0.6 }));
    const auto cool = camera ({ 0.24, 0.23, 0.26 }, { 0.68, 0.61, 0.59 }, { 0.05, 0.09, 0.15 });   // the big camera, about
    const auto warm = camera ({ 0.30, 0.29, 0.27 }, { 0.82, 0.67, 0.58 }, { 0.02, 0.03, 0.07 });  // the small one
    CHECK (cool.hasClothes && warm.hasClothes);
    std::cout << "  clothes found: " << cool.clothes[0] << " " << cool.clothes[1] << " " << cool.clothes[2] << " / "
              << warm.clothes[0] << " " << warm.clothes[1] << " " << warm.clothes[2] << std::endl;
    CHECK (std::abs (cool.clothes[2] - 0.15) < 0.02 && std::abs (warm.clothes[2] - 0.07) < 0.02);
    const std::vector<Stats> both { warm, cool };
    const int ref = matchReference (both);
    CHECK (ref == 1);
    const auto fixes = matchCameras (both, ref);
    CHECK (fixes[1].same (ColourFix {}, 1e-9));   // the reference as it is
    const auto lumaOf = [] (const Rgb& c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; };
    auto share = [&] (const Rgb& c, int k) { return c[(size_t) k] / lumaOf (c); };
    for (int which = 0; which < 2; ++which)
    {
        const auto before = which == 0 ? warm.skin : warm.clothes, target = which == 0 ? cool.skin : cool.clothes;
        const auto after = fixes[0].apply (before);
        std::cout << "  " << (which == 0 ? "skin " : "clothes ") << before[0] << " " << before[1] << " " << before[2] << " -> " << after[0]
                  << " " << after[1] << " " << after[2] << " (the reference: " << target[0] << " " << target[1] << " " << target[2] << ")" << std::endl;
        // brightness: gently (the curve may only bend a little, 2026-12-15): the face closer, the clothes no further
        const double gapBefore = std::abs (lumaOf (before) - lumaOf (target)), gapAfter = std::abs (lumaOf (after) - lumaOf (target));
        CHECK (which == 0 ? gapAfter < 0.8 * gapBefore : gapAfter <= gapBefore + 0.005);
        CHECK (std::abs (share (after, 2) - share (target, 2)) < 0.6 * std::abs (share (before, 2) - share (target, 2)));   // colour: closer
    }
    // the curve keeps rising (no band of colours turned backwards)
    double last = -1;
    bool rising = true;
    for (int k = 0; k <= 100; ++k) { const double y = fixes[0].tone (k / 100.0); rising = rising && y >= last - 1e-9; last = y; }
    CHECK (rising);
    // never bent too far (the owner's take, 2026-12-15): a flat-lit reference (a dim face, a navy hoodie) and a contrasty
    // camera (a bright face, a black hoodie): every part of its curve keeps its slope within 0.85 .. 1.18, so its blacks
    // stay dark and its face isn't pushed down flat (it had been: darks 3x up, a washed-out picture, glaring red walls)
    {
        Stats flat = warm, punchy = warm;
        flat.skin = { 0.52, 0.47, 0.40 };     flat.clothes = { 0.12, 0.25, 0.42 };   flat.skinShare = 0.1;
        punchy.skin = { 0.84, 0.78, 0.69 };   punchy.clothes = { 0.06, 0.12, 0.20 }; punchy.skinShare = 0.3;
        flat.hasClothes = punchy.hasClothes = true;
        const auto bent = matchCameras ({ flat, punchy }, 0)[1];
        double steepest = 0, flattest = 9;
        for (int k = 0; k < 100; ++k)
        {
            const double slope = (bent.tone ((k + 1) / 100.0) - bent.tone (k / 100.0)) * 100;
            steepest = std::max (steepest, slope);
            flattest = std::min (flattest, slope);
        }
        std::cout << "  a flat reference: slopes " << flattest << " .. " << steepest << ", 0.07 -> " << bent.tone (0.07)
                  << ", 0.78 -> " << bent.tone (0.78) << std::endl;
        CHECK (flattest > 0.84 && steepest < 1.19 && bent.tone (0.07) < 0.09 && bent.tone (0.78) > 0.7 && bent.tone (0.78) < 0.78);
    }
    // one camera: nothing to match
    const auto alone = matchCameras ({ warm }, 0);
    CHECK (alone.size() == 1 && alone[0].same (ColourFix {}, 1e-9));
}

static void testLook()
{
    using namespace look;
    auto picture = [] (Rgb cast, double level, double spread)
    {
        std::vector<Rgb> px;
        for (int i = 0; i < 400; ++i)
        {
            const double v = level + spread * (((i * 37) % 100) / 50.0 - 1);
            px.push_back ({ v * cast[0], v * cast[1], v * cast[2] });
        }
        return measure (px);
    };
    auto lum = [] (const Rgb& c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; };
    const auto dark = picture ({ 0.85, 0.95, 1.15 }, 0.2, 0.08);
    const auto f = autoFix (dark);
    const auto fixed = f.apply (dark);
    CHECK (lum (fixed.mean) > 0.3 && lum (fixed.mean) < 0.56);   // (brightened at most 1.7 times, as the first version)
    CHECK (std::abs (fixed.mean[2] - fixed.mean[0]) < 0.8 * std::abs (dark.mean[2] - dark.mean[0]) * lum (fixed.mean) / lum (dark.mean));
    // a well-exposed neutral picture is nearly left alone
    const auto fine = picture ({ 1, 1, 1 }, 0.46, 0.35);
    const auto ff = autoFix (fine);
    for (int c = 0; c < 3; ++c) CHECK (std::abs (ff.balance[c] - 1) < 0.03);
    CHECK (std::abs (ff.lift) < 0.1 && ff.contrast < 1.05);
    // never burnt out (the owner's take: a lift had clipped a hand and white keys): nothing passes white, and a dark
    // picture with a few bright parts is lifted less and keeps their differences
    auto withLights = [&] (double level)
    {
        std::vector<Rgb> px;
        for (int i = 0; i < 400; ++i) { const double v = i % 20 == 0 ? 0.93 : level + 0.06 * (((i * 37) % 100) / 50.0 - 1); px.push_back ({ v, v, v * 1.1 }); }
        return measure (px);
    };
    const auto lit = autoFix (withLights (0.25));
    {
        const auto hi = lit.apply (Rgb { 0.93, 0.93, 0.93 }), mid = lit.apply (Rgb { 0.85, 0.85, 0.85 });
        CHECK (hi[1] < 0.995 && hi[1] - mid[1] > 0.03);
    }
    // the lift is for the midtones (the owner: "not for colours that are too bright"): a quarter-grey lifted, 0.93 kept
    {
        const auto q = lit.apply (Rgb { 0.25, 0.25, 0.25 }), b = lit.apply (Rgb { 0.93, 0.93, 0.93 });
        CHECK (lum (q) > 0.3 && std::abs (lum (b) - 0.93) < 0.03);
    }
    for (const auto& fx : { f, lit })
    {
        const auto w = fx.apply (Rgb { 1, 1, 1 });
        CHECK (std::max ({ w[0], w[1], w[2] }) <= 1.0 && lum (w) > 0.93);
    }
    // a strong colour keeps its colour (the owner's red hat went dull with curves per channel): its channels' order
    // and most of its saturation
    {
        const Rgb red { 0.75, 0.12, 0.1 };
        const auto o = f.apply (red);
        CHECK (o[0] > o[1] && o[1] >= o[2] - 0.02 && (o[0] - o[2]) / std::max (0.01, o[0]) > 0.75 * (red[0] - red[2]) / red[0]);
    }
    // Look's light correction (2026-12-14): the automatic fix half way - closer than none, gentler than all of it
    {
        const auto full = autoFix (dark), light = lightFix (dark);
        const double none = lum (dark.mean), all = lum (full.apply (dark).mean), half = lum (light.apply (dark).mean);
        std::cout << "  light correction: " << none << " -> " << half << " (all of it: " << all << ")" << std::endl;
        CHECK (half > none + 0.25 * (all - none) && half < all - 0.1 * (all - none));
        CHECK (partly (full, 0).same (ColourFix {}, 1e-9) && partly (full, 1).same (full, 1e-9));
    }
    // the Look panel's knobs (2026-12-14): none = as it was; brightness lifts the middle, black and white stay; contrast
    // spreads the middle, black and white stay; hue turns colours, grey stays; saturation 0 = grey
    {
        const Rgb mid { 0.4, 0.4, 0.4 }, red { 0.7, 0.2, 0.15 };
        auto same = [] (const Rgb& a, const Rgb& b) { return std::abs (a[0] - b[0]) + std::abs (a[1] - b[1]) + std::abs (a[2] - b[2]) < 1e-3; };
        CHECK (same (adjust ({}, red), red));
        // brightness's range (the owner, 2026-12-21: 1.5 times the first one): the middle grey from 0.20 to 0.74
        CHECK (std::abs (adjust ({ 1, 0, 0, 0 }, { 0.5, 0.5, 0.5 })[0] - 0.743) < 0.01 && std::abs (adjust ({ -1, 0, 0, 0 }, { 0.5, 0.5, 0.5 })[0] - 0.203) < 0.01);
        CHECK (adjust ({ 0.5, 0, 0, 0 }, mid)[0] > 0.45 && same (adjust ({ 0.5, 0, 0, 0 }, { 0, 0, 0 }), { 0, 0, 0 }) && same (adjust ({ 0.5, 0, 0, 0 }, { 1, 1, 1 }), { 1, 1, 1 }));
        CHECK (adjust ({ 0, 0.8, 0, 0 }, { 0.3, 0.3, 0.3 })[0] < 0.3 && adjust ({ 0, 0.8, 0, 0 }, { 0.7, 0.7, 0.7 })[0] > 0.7 && same (adjust ({ 0, 0.8, 0, 0 }, { 1, 1, 1 }), { 1, 1, 1 }));
        const auto turned = adjust ({ 0, 0, 1.0 / 3, 0 }, red);   // (a third of a half turn: 60 degrees)
        CHECK (same (adjust ({ 0, 0, 0.7, 0 }, mid), mid) && ! same (turned, red) && turned[0] < red[0]);
        // the tone curve (the owner, 2026-12-21): none = as it was; each tone moves its own part, black and white stay
        // (blacks: lifted to 0.12, or the darkest 0.08 down to black); never falls back as it rises; colours kept
        auto tone = [] (double h, double m, double s, double b, double x) { return toneCurve ({ 0, 0, 0, 0, h, m, s, b }, x); };
        CHECK (std::abs (tone (0, 0, 0, 0, 0.3) - 0.3) < 1e-9);
        CHECK (std::abs (tone (0, 0, 1, 0, 0.25) - 0.37) < 1e-6 && std::abs (tone (0, 0, 1, 0, 0.75) - 0.75) < 0.02 && tone (0, 0, 1, 0, 0) < 1e-9);
        CHECK (std::abs (tone (-1, 0, 0, 0, 0.75) - 0.63) < 1e-6 && std::abs (tone (-1, 0, 0, 0, 1) - 1) < 1e-9);
        CHECK (std::abs (tone (0, 1, 0, 0, 0.5) - 0.62) < 1e-6);
        CHECK (std::abs (tone (0, 0, 0, 1, 0) - 0.12) < 1e-9 && std::abs (tone (0, 0, 0, 1, 1) - 1) < 1e-9 && tone (0, 0, 0, -1, 0.08) < 1e-9);
        bool rising = true;
        for (double h : { -1.0, 1.0 }) for (double m : { -1.0, 1.0 }) for (double s : { -1.0, 1.0 }) for (double b : { -1.0, 1.0 })
        {
            double last = -1;
            for (int k = 0; k <= 200; ++k) { const double y = tone (h, m, s, b, k / 200.0); rising = rising && y >= last - 1e-9; last = y; }
        }
        CHECK (rising);
        const auto lighter = adjust ({ 0, 0, 0, 0, 0, 1, 0, 0 }, red);
        CHECK (lighter[0] > red[0] && std::abs (lighter[1] / lighter[0] - red[1] / red[0]) < 1e-6);
        const auto grey = adjust ({ 0, 0, 0, -1 }, red);
        CHECK (std::abs (grey[0] - grey[1]) < 1e-3 && std::abs (grey[1] - grey[2]) < 1e-3);
    }
    // Disco / Jazz's ears (2026-12-14, tuned on the owner's album): made-up drums in 10 s of sound, heard in blocks of
    // 1/30 s as the engine does - kicks under a loud held chord, snares (a body and a crack), hi-hats alone (none), a
    // kick and a snare 150 ms apart (two moves), the chord alone (at most its start)
    {
        const double rate = 48000;
        const int block = 1600;
        std::uint32_t seed = 1;
        auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (double) (seed >> 8) / (double) (1u << 24) * 2 - 1; };
        // what: bit 1 chord, 2 kick on the beat, 4 snare on the off-beat, 8 hi-hats every 1/8 s, 16 a snare 150 ms after each kick
        auto run = [&] (int what, bool jazz)
        {
            BeatEars ears (rate);
            BeatFollower f;
            f.jazz = jazz;
            int moves = 0;
            std::vector<float> buf ((size_t) block);
            double hpState = 0, last = 0, rumble = 0;
            for (int b = 0; b < 300; ++b)
            {
                for (int i = 0; i < block; ++i)
                {
                    const double t = (b * block + i) / rate, beat = std::fmod (t, 0.5), off = std::fmod (t + 0.25, 0.5), eighth = std::fmod (t, 0.125);
                    double v = 0;
                    if (what & 1) v += 0.2 * (std::sin (2 * M_PI * 440 * t) + std::sin (2 * M_PI * 554 * t) + std::sin (2 * M_PI * 660 * t));
                    if (what & 2) v += 0.5 * std::sin (2 * M_PI * 55 * beat) * std::exp (-beat / 0.08);
                    const double sn = (what & 16) ? std::fmod (t + 0.35, 0.5) : off;   // (16: 150 ms after the kick)
                    if (what & (4 | 16)) v += (0.25 * std::sin (2 * M_PI * 200 * sn) + 0.2 * noise()) * std::exp (-sn / 0.06);
                    if (what & 8)
                    {
                        const double w = noise();   // (a hi-hat: noise over ~6 kHz, a crude high-pass)
                        hpState = w - last; last = w;
                        v += 0.15 * hpState * std::exp (-eighth / 0.02);
                    }
                    if (what & 32)   // (a room's noise: a low rumble, about -50 dBFS)
                    {
                        rumble += 0.02 * (noise() - rumble);   // (one pole at ~150 Hz)
                        v += 0.06 * rumble;
                    }
                    if (what & 64) v *= 0.1;   // (20 dB quieter)
                    buf[(size_t) i] = (float) v;
                }
                if (f.feed (ears.hear (buf.data(), block), (b + 1) * block / rate)) ++moves;
            }
            return moves;
        };
        const int kicks = run (1 | 2, false), jazz = run (1 | 2, true), snares = run (1 | 4, false), both = run (2 | 4, false);
        const int hats = run (8, false), chord = run (1, false), close = run (2 | 16, false);
        const int room = run (32, false), quietKicks = run (1 | 2 | 64, false);
        std::cout << "  beat (10 s): kicks under a chord " << kicks << " (Jazz " << jazz << "), snares " << snares << ", kick + snare "
                  << both << ", hi-hats alone " << hats << ", the chord alone " << chord << ", kick + snare 150 ms apart " << close
                  << ", room noise " << room << ", kicks 20 dB quieter " << quietKicks << std::endl;
        CHECK (kicks >= 19 && kicks <= 21 && jazz >= 9 && jazz <= 11);
        CHECK (snares >= 19 && snares <= 21 && both >= 38 && both <= 42);
        CHECK (hats <= 2 && chord <= 1);
        CHECK (close >= 38 && close <= 42);
        CHECK (room <= 1 && quietKicks >= 19 && quietKicks <= 21);
    }
    // the presets
    CHECK (presets().size() >= 6 && std::string (presets().front().id) == "natural");
    const Rgb skin { 0.85, 0.62, 0.5 };
    for (const auto& p : presets())
    {
        const auto o = applyLook (p.id, skin);
        const double moved = std::abs (o[0] - skin[0]) + std::abs (o[1] - skin[1]) + std::abs (o[2] - skin[2]);
        CHECK ((std::string (p.id) == "natural") == (moved < 1e-9));
    }
    // no preset burns the whites (the owner's screenshots: their contrast had cut them off): bright greys keep apart
    for (const auto& p : presets())
    {
        const auto a = applyLook (p.id, { 0.92, 0.92, 0.92 }), b = applyLook (p.id, { 0.84, 0.84, 0.84 });
        CHECK (lum (a) - lum (b) > 0.04 && lum (a) < 0.995);
    }
    const auto mono = applyLook ("mono", skin);
    CHECK (std::abs (mono[0] - mono[1]) < 1e-9 && std::abs (mono[1] - mono[2]) < 1e-9);
    CHECK (sampleScene (64, 36, "orangeTeal").size() == 64 * 36 * 4);
}

struct MovieInfo
{
    int videoTracks = 0, audioTracks = 0, width = 0, height = 0;
    double seconds = 0;
    FourCharCode videoCodec = 0, audioFormat = 0;
};

static MovieInfo inspect (const fs::path& f)
{
    MovieInfo info;
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    NSArray<AVAssetTrack*>* video = [asset tracksWithMediaType: AVMediaTypeVideo];
    NSArray<AVAssetTrack*>* audio = [asset tracksWithMediaType: AVMediaTypeAudio];
    info.videoTracks = (int) video.count;
    info.audioTracks = (int) audio.count;
    if (video.count > 0)
    {
        info.width = (int) video[0].naturalSize.width;
        info.height = (int) video[0].naturalSize.height;
        if (video[0].formatDescriptions.count > 0)
            info.videoCodec = CMFormatDescriptionGetMediaSubType ((__bridge CMFormatDescriptionRef) video[0].formatDescriptions[0]);
    }
    if (audio.count > 0 && audio[0].formatDescriptions.count > 0)
        info.audioFormat = CMFormatDescriptionGetMediaSubType ((__bridge CMFormatDescriptionRef) audio[0].formatDescriptions[0]);
    info.seconds = CMTimeGetSeconds (asset.duration);
    return info;
}

// The first frame's pixel at (x, y), as RGB
static std::array<int, 3> pixelOfFirstFrame (const fs::path& f, double x, double y)
{
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    AVAssetImageGenerator* gen = [AVAssetImageGenerator assetImageGeneratorWithAsset: asset];
    gen.requestedTimeToleranceBefore = kCMTimeZero;
    gen.requestedTimeToleranceAfter = kCMTimeZero;
    CGImageRef img = [gen copyCGImageAtTime: CMTimeMakeWithSeconds (0.5, 600) actualTime: nil error: nil];
    if (img == nullptr) return { -1, -1, -1 };
    const size_t w = CGImageGetWidth (img), h = CGImageGetHeight (img);
    std::vector<std::uint8_t> px (w * h * 4);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate (px.data(), w, h, 8, w * 4, cs, kCGImageAlphaPremultipliedLast);
    CGContextDrawImage (ctx, CGRectMake (0, 0, w, h), img);
    CGContextRelease (ctx);
    CGColorSpaceRelease (cs);
    CGImageRelease (img);
    const size_t ix = (size_t) (x * (w - 1)), iy = (size_t) (y * (h - 1));   // (bitmap rows: top first)
    const auto* p = px.data() + (iy * w + ix) * 4;
    return { p[0], p[1], p[2] };
}

// One audio track of a file, as float samples (mono: the first channel)
static std::vector<float> readTrack (const fs::path& f, int index, int channel = 0)
{
    std::vector<float> out;
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType: AVMediaTypeAudio];
    if (index >= (int) tracks.count) return out;
    AVAssetReader* reader = [AVAssetReader assetReaderWithAsset: asset error: nil];
    NSDictionary* settings = @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @32,
                                AVLinearPCMIsFloatKey: @YES, AVLinearPCMIsNonInterleaved: @NO, AVLinearPCMIsBigEndianKey: @NO };
    AVAssetReaderTrackOutput* o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: tracks[(NSUInteger) index] outputSettings: settings];
    [reader addOutput: o];
    [reader startReading];
    while (CMSampleBufferRef sb = [o copyNextSampleBuffer])
    {
        CMBlockBufferRef bb = CMSampleBufferGetDataBuffer (sb);
        size_t len = 0;
        char* data = nullptr;
        CMBlockBufferGetDataPointer (bb, 0, nullptr, &len, &data);
        const auto* fmt = CMAudioFormatDescriptionGetStreamBasicDescription (CMSampleBufferGetFormatDescription (sb));
        const int ch = (int) std::max<UInt32> (1, fmt->mChannelsPerFrame);
        const auto* p = (const float*) data;
        for (size_t i = 0; i < len / sizeof (float); i += (size_t) ch) out.push_back (p[i + (size_t) std::min (channel, ch - 1)]);
        CFRelease (sb);
    }
    return out;
}

// Two "microphones" hearing the same sound, the second 40 ms later: with alignment the file's tracks line up
static void testAlignment (const fs::path& out, bool alignOn)
{
    std::cout << "== engine: alignment " << (alignOn ? "on" : "off") << " ==" << std::endl;
    Project p;
    p.settings.alignAudio = alignOn;
    auto& s = p.addShot ("Two mics", 320, 180);
    auto v = pattern (p, "320x180");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "noise:0", "Interface"));
    p.audio.push_back (tone (p, "noise:40", "Webcam mic"));
    p.audio.push_back (tone (p, "440", "Not an input"));
    const auto aId = p.audio[0].id, bId = p.audio[1].id, cId = p.audio[2].id;
    auto engine = Engine::create();
    engine->sync (p, {});
    runFor (3.4);   // (the measure takes the last 3 s)
    if (alignOn)
    {
        // learned before any Record (every 2 s, once 3 s are there)
        for (int i = 0; i < 40 && engine->learnedAlignment().count (bId) == 0; ++i) runFor (0.1);
        const auto learned = engine->learnedAlignment();
        std::cout << "  learned before Record: webcam mic " << (learned.count (bId) ? std::to_string (learned.at (bId)) + " ms" : "nothing") << std::endl;
        TIMING_CHECK (learned.count (bId) == 1 && near (learned.at (bId), 40.0, 6.0) && learned.count (cId) == 0);
    }
    else CHECK (engine->learnedAlignment().empty());
    std::string error;
    const auto take = out / (alignOn ? "take-align-on" : "take-align-off");
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    const auto measured = engine->alignment();
    if (alignOn)
    {
        CHECK (measured.count (aId) == 1 && measured.count (bId) == 1 && measured.count (cId) == 0);
        if (measured.count (bId) == 1)
        {
            std::cout << "  measured: interface " << measured.at (aId) << " ms, webcam mic " << measured.at (bId) << " ms" << std::endl;
            // (40 ms, give or take the test sources' 5 ms block timing, which is measured along with it)
            TIMING_CHECK (near (measured.at (aId), 0.0, 0.05) && near (measured.at (bId), 40.0, 6.0));
        }
    }
    else CHECK (measured.empty());
    runFor (1.5);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.error.empty() && result.files.size() == 1);
    if (result.files.size() != 1) return;
    const auto a = readTrack (result.files[0], 0), b = readTrack (result.files[0], 1);
    CHECK (a.size() > 48000 && b.size() > 48000);
    const size_t n = std::min ({ a.size(), b.size(), (size_t) 48000 });
    const auto r = align::measure ({ a.begin(), a.begin() + (long) n }, { b.begin(), b.begin() + (long) n }, 24000);
    std::cout << "  in the file: the webcam mic's track is " << r.lag / 48.0 << " ms after the interface's" << std::endl;
    CHECK (r.found);
    if (alignOn) TIMING_CHECK (std::abs (r.lag) <= 2);
    else TIMING_CHECK (std::abs (r.lag - 1920) <= 288);
}

// The video track's frames as (time, brightness 0..1 of the middle pixel)
static std::vector<std::pair<double, double>> readBrightness (const fs::path& f)
{
    std::vector<std::pair<double, double>> out;
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    AVAssetTrack* track = [asset tracksWithMediaType: AVMediaTypeVideo].firstObject;
    if (track == nil) return out;
    AVAssetReader* reader = [AVAssetReader assetReaderWithAsset: asset error: nil];
    AVAssetReaderTrackOutput* o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: track
        outputSettings: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
    [reader addOutput: o];
    [reader startReading];
    while (CMSampleBufferRef sb = [o copyNextSampleBuffer])
    {
        if (CVPixelBufferRef pb = CMSampleBufferGetImageBuffer (sb))
        {
            CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
            const auto* base = (const std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
            const size_t row = CVPixelBufferGetBytesPerRow (pb);
            const auto* p = base + row * (CVPixelBufferGetHeight (pb) / 2) + 4 * (CVPixelBufferGetWidth (pb) / 2);
            out.push_back ({ CMTimeGetSeconds (CMSampleBufferGetPresentationTimeStamp (sb)), p[1] / 255.0 });
            CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
        }
        CFRelease (sb);
    }
    return out;
}

// A camera that delivers its frames `lateMs` late (stamped with when they were taken) and a sound at the same
// instants: in the file the flash and the click must line up (within a frame)
static void testSync (const fs::path& out, int lateMs)
{
    std::cout << "== engine: picture / sound sync, frames " << lateMs << " ms late ==" << std::endl;
    Project p;
    p.settings.fps = 30;
    auto& s = p.addShot ("Sync", 320, 180);
    VideoSource v = pattern (p, "320x180");
    v.device = "flash:" + std::to_string (lateMs);
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "click", "Clap"));
    auto engine = Engine::create();
    engine->sync (p, {});
    runFor (0.5);
    std::string error;
    const auto take = out / ("take-sync-" + std::to_string (lateMs));
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    runFor (2.6);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.error.empty() && result.files.size() == 1);
    if (result.files.size() != 1) return;
    const auto frames = readBrightness (result.files[0]);
    const auto audio = readTrack (result.files[0], 0);
    // the flashes' starts (a dark frame, then a bright one)
    std::vector<double> flashes, clicks;
    for (size_t i = 1; i < frames.size(); ++i)
        if (frames[i - 1].second < 0.5 && frames[i].second >= 0.5) flashes.push_back (frames[i].first);
    // the clicks' starts (sound after at least 0.5 s of silence)
    int quiet = 0;
    for (size_t i = 0; i < audio.size(); ++i)
    {
        if (std::abs (audio[i]) > 0.02f)
        {
            if (quiet > 24000) clicks.push_back (i / 48000.0);
            quiet = 0;
        }
        else ++quiet;
    }
    CHECK (! flashes.empty() && ! clicks.empty());
    double worst = 0;
    int pairs = 0;
    for (double f : flashes)
        for (double c : clicks)
            if (std::abs (f - c) < 0.5)
            {
                // a frame shows what was captured at its time; the flash began somewhere in the frame before
                std::cout << "  flash at " << f << " s, click at " << c << " s: " << (f - c) * 1000 << " ms" << std::endl;
                worst = std::max (worst, std::abs (f - c));
                ++pairs;
            }
    CHECK (pairs >= 1);
    TIMING_CHECK (worst <= 0.040);   // within a frame (33 ms) and a little
}

// Disco in a take (the owner, 2026-12-15: the moves came ~145 ms before the drums): a camera 150 ms late (stamped
// right) and a click every second; the file's picture must change on the click, not before it
static void testDiscoTiming (const fs::path& out)
{
    const int lateMs = 150;
    std::cout << "== engine: Disco in a take, camera " << lateMs << " ms late ==" << std::endl;
    Project p;
    p.settings.fps = 30;
    auto& s = p.addShot ("Disco", 320, 180);
    VideoSource v = pattern (p, "320x180");
    v.device = "grey:" + std::to_string (lateMs);
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "kick", "Kick"));
    p.settings.cameraLook.beat = "disco";
    auto engine = Engine::create();
    engine->sync (p, {});
    runFor (0.6);
    std::string error;
    const auto take = out / "take-disco";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    runFor (3.6);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.error.empty() && result.files.size() == 1);
    if (result.files.size() != 1) return;
    const auto frames = readBrightness (result.files[0]);
    const auto audio = readTrack (result.files[0], 0);
    std::vector<double> moves, clicks;
    for (size_t i = 1; i < frames.size(); ++i)
        if (std::abs (frames[i].second - frames[i - 1].second) > 0.004) moves.push_back (frames[i].first);
    int quiet = 0;
    for (size_t i = 0; i < audio.size(); ++i)
    {
        if (std::abs (audio[i]) > 0.02f) { if (quiet > 24000) clicks.push_back (i / 48000.0); quiet = 0; }
        else ++quiet;
    }
    // each click: the nearest move (a move can be too small to see: a random brightness near 0)
    int pairs = 0;
    double worst = 0;
    for (double c : clicks)
    {
        double best = 1;
        for (double m : moves) if (std::abs (m - c) < std::abs (best)) best = m - c;
        if (std::abs (best) > 0.4) continue;
        std::cout << "  click at " << c << " s: the picture moved " << best * 1000 << " ms after it" << std::endl;
        worst = std::max (worst, std::abs (best - 0.02));   // (heard at the end of an 8 ms slice, shown in the next frame)
        ++pairs;
    }
    CHECK (pairs >= 2);
    TIMING_CHECK (worst <= 0.045);
}

// A camera whose frames are stamped on arrival, its picture 80 ms late: measured from the claps (a flash and a click
// at the same moments)
static void testPictureDelay (int lateMs)
{
    std::cout << "== engine: picture delay measured, camera " << lateMs << " ms late ==" << std::endl;
    Project p;
    p.settings.fps = 30;
    auto& s = p.addShot ("Delay", 320, 180);
    VideoSource v = pattern (p, "320x180");
    v.device = "lag:" + std::to_string (lateMs);
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "click", "Clap"));
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    runFor (0.5);
    bool done = false;
    PictureDelayResult result;
    engine->measurePictureDelay (s.id, v.id, 5.0, [&] (PictureDelayResult r) { result = r; done = true; });
    for (int i = 0; i < 120 && ! done; ++i) runFor (0.05);
    std::cout << "  " << (result.found ? "measured " + std::to_string (result.ms) + " ms from " + std::to_string (result.claps) + " claps" : "not found: " + result.why) << std::endl;
    CHECK (done && result.found && result.claps >= 3);
    TIMING_CHECK (std::abs (result.ms - lateMs) <= 12);
}

// Measure refuses (no such source, no microphone of the camera's own, already measuring): the answer comes after the
// call has returned, so it must not lean on anything of the caller's (0.7.0 and earlier crashed here)
static void testMeasureRefused()
{
    std::cout << "== engine: Measure refuses, and says why ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Refused", 320, 180);
    VideoSource v = pattern (p, "320x180");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    runFor (0.3);
    struct Answers { std::vector<std::string> why; };
    auto answers = std::make_shared<Answers>();
    const auto ask = [&] (const std::string& id, double seconds)
    {
        engine->measurePictureDelay (s.id, id, seconds, [answers, kept = std::string (200, 'x')] (PictureDelayResult r)
        {
            answers->why.push_back (kept.size() == 200 && ! r.found ? r.why : "?");
        });
        std::vector<std::string> over (64, std::string (300, 'y'));   // (other work before the answer comes)
        CHECK (over.size() == 64);
    };
    ask ("no such source", 1);
    runFor (0.1);
    CHECK (answers->why.size() == 1 && answers->why[0] == "That picture source isn't in the shot");
    ask (v.id, 1);
    runFor (0.1);
    CHECK (answers->why.size() == 2 && answers->why.back().find ("no microphone") != std::string::npos);
    p.audio.push_back (tone (p, "click", "Clap"));
    engine->sync (p, { s.id });
    runFor (0.5);
    ask (v.id, 0.5);
    ask (v.id, 0.5);
    runFor (0.1);
    CHECK (answers->why.size() == 3 && answers->why.back() == "A measurement is already running");
    for (int i = 0; i < 60 && answers->why.size() < 4; ++i) runFor (0.05);
    CHECK (answers->why.size() == 4);   // (the first one still ends, too short to find claps)
}

// A camera like a USB one: 30 frames a second arriving with up to 12 ms of jitter, stamped on arrival, its picture
// 70 ms late (the delay measured, then set as its Picture delay). In the file: frames evenly spaced, none shown twice
// (or only rarely), and the flash on the click (within a frame).
static void testJitterCamera (const fs::path& out)
{
    std::cout << "== engine: a camera with jitter, 70 ms late ==" << std::endl;
    Project p;
    p.settings.fps = 30;
    auto& s = p.addShot ("Jitter", 320, 180);
    VideoSource v = pattern (p, "320x180");
    v.device = "jitter:70";
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "click", "Clap"));
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    runFor (0.5);
    // measured first, as the owner would (Measure in the camera's dialog)
    bool measured = false;
    PictureDelayResult m;
    engine->measurePictureDelay (s.id, v.id, 5.0, [&] (PictureDelayResult r) { m = r; measured = true; });
    for (int i = 0; i < 120 && ! measured; ++i) runFor (0.05);
    std::cout << "  measured " << m.ms << " ms (" << m.claps << " claps)" << std::endl;
    TIMING_CHECK (m.found && std::abs (m.ms - 70) <= 20);
    s.video[0].delayMs = m.found ? m.ms : 70;
    engine->sync (p, { s.id });
    runFor (0.3);
    std::string error;
    const auto take = out / "take-jitter";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    runFor (3.6);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.files.size() == 1);
    if (result.files.size() != 1) return;
    // the frames: time, centre (the flash), corner (the counter)
    std::vector<std::array<double, 3>> frames;
    {
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: result.files[0].c_str()]] options: nil];
        AVAssetTrack* track = [asset tracksWithMediaType: AVMediaTypeVideo].firstObject;
        AVAssetReader* reader = [AVAssetReader assetReaderWithAsset: asset error: nil];
        AVAssetReaderTrackOutput* o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: track
            outputSettings: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
        [reader addOutput: o];
        [reader startReading];
        while (CMSampleBufferRef sb = [o copyNextSampleBuffer])
        {
            if (CVPixelBufferRef pb = CMSampleBufferGetImageBuffer (sb))
            {
                CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
                const auto* base = (const std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
                const size_t row = CVPixelBufferGetBytesPerRow (pb);
                const auto* c = base + row * (CVPixelBufferGetHeight (pb) / 2) + 4 * (CVPixelBufferGetWidth (pb) / 2);
                const auto* k = base + row * 8 + 4 * 8;
                frames.push_back ({ CMTimeGetSeconds (CMSampleBufferGetPresentationTimeStamp (sb)), c[1] / 255.0, (double) k[1] });
                CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
            }
            CFRelease (sb);
        }
    }
    int uneven = 0, repeated = 0;
    for (size_t i = 2; i < frames.size(); ++i)
    {
        if (std::abs (frames[i][0] - frames[i - 1][0] - 1.0 / 30) > 0.006) ++uneven;
        if (std::abs (frames[i][2] - frames[i - 1][2]) < 3) ++repeated;
    }
    std::cout << "  " << frames.size() << " frames: " << uneven << " unevenly spaced, " << repeated << " repeated" << std::endl;
    TIMING_CHECK (frames.size() > 90 && uneven <= 2 && repeated <= 3);
    const auto audio = readTrack (result.files[0], 0);
    std::vector<double> flashes, clicks;
    for (size_t i = 1; i < frames.size(); ++i)
        if (frames[i - 1][1] < 0.5 && frames[i][1] >= 0.5) flashes.push_back (frames[i][0]);
    int quiet = 0;
    for (size_t i = 0; i < audio.size(); ++i)
    {
        if (std::abs (audio[i]) > 0.02f) { if (quiet > 24000) clicks.push_back (i / 48000.0); quiet = 0; }
        else ++quiet;
    }
    double worst = 0;
    int pairs = 0;
    for (double f : flashes)
        for (double c : clicks)
            if (std::abs (f - c) < 0.5) { std::cout << "  flash - click: " << (f - c) * 1000 << " ms" << std::endl; worst = std::max (worst, std::abs (f - c)); ++pairs; }
    TIMING_CHECK (pairs >= 2 && worst <= 0.040);
}

// The owner's chain (2026-12-13): a camera whose picture is 110 ms late and whose own microphone hears the claps 40 ms
// late, beside an interface microphone on time. Measure: the picture against the camera's OWN mic: 70 ms. At Record the
// alignment lines the camera's mic up with the interface (40 ms) and the picture follows it: the flash on the
// interface's click.
static void testCameraChain (const fs::path& out)
{
    std::cout << "== engine: camera picture 110 ms late, its mic 40 ms late ==" << std::endl;
    Project p;
    p.settings.fps = 30;
    auto& s = p.addShot ("Chain", 320, 180);
    VideoSource v = pattern (p, "320x180");
    v.device = "jitter:110";
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "noiseclick:40", "Camera mic"));   // (the camera's own: the first test tone)
    p.audio.push_back (tone (p, "noiseclick:0", "Interface"));
    const auto camMic = p.audio[0].id;
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    runFor (0.5);
    bool measured = false;
    PictureDelayResult m;
    engine->measurePictureDelay (s.id, v.id, 5.0, [&] (PictureDelayResult r) { m = r; measured = true; });
    for (int i = 0; i < 120 && ! measured; ++i) runFor (0.05);
    std::cout << "  measured against " << m.reference << ": " << m.ms << " ms (" << m.claps << " claps)" << (m.found ? "" : " " + m.why) << std::endl;
    TIMING_CHECK (m.found && m.reference == "Camera mic" && std::abs (m.ms - 70) <= 20);
    s.video[0].delayMs = m.found ? m.ms : 70;
    engine->sync (p, { s.id });
    runFor (3.2);   // (the alignment hears the last 3 s)
    std::string error;
    const auto take = out / "take-chain";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    const auto al = engine->alignment();
    std::cout << "  the camera's mic lined up: " << (al.count (camMic) ? std::to_string (al.at (camMic)) + " ms" : "not measured") << std::endl;
    TIMING_CHECK (al.count (camMic) == 1 && std::abs (al.at (camMic) - 40) <= 8);
    runFor (3.6);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.files.size() == 1);
    if (result.files.size() != 1) return;
    const auto frames = readBrightness (result.files[0]);
    const auto audio = readTrack (result.files[0], 1);   // the interface's track
    std::vector<double> flashes, clicks;
    for (size_t i = 1; i < frames.size(); ++i)
        if (frames[i - 1].second < 0.5 && frames[i].second >= 0.5) flashes.push_back (frames[i].first);
    int quiet = 0;
    for (size_t i = 0; i < audio.size(); ++i)
    {
        if (std::abs (audio[i]) > 0.08f) { if (quiet > 24000) clicks.push_back (i / 48000.0); quiet = 0; }   // (the noise under it: below 0.05)
        else ++quiet;
    }
    double worst = 0;
    int pairs = 0;
    for (double f : flashes)
        for (double c : clicks)
            if (std::abs (f - c) < 0.5) { std::cout << "  flash - interface click: " << (f - c) * 1000 << " ms" << std::endl; worst = std::max (worst, std::abs (f - c)); ++pairs; }
    TIMING_CHECK (pairs >= 2 && worst <= 0.040);
}

// The owner's choice C (2026-12-13): a take started with nothing measured (Record pressed at once: no 3 s to measure
// on, nothing kept) is recorded as it is; its delays are found during it / at Stop, reported, and kept for the next
static void testLearnDuringTake (const fs::path& out)
{
    std::cout << "== engine: delays found during a take ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Learn", 320, 180);
    auto v = pattern (p, "320x180");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "noise:0", "Interface"));
    p.audio.push_back (tone (p, "noise:40", "Webcam mic"));
    const auto bId = p.audio[1].id;
    auto engine = Engine::create();
    engine->sync (p, {});
    runFor (0.5);
    std::string error;
    const auto take = out / "take-learn";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    CHECK (engine->alignment().empty());   // (nothing to measure on yet)
    runFor (4.5);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    std::cout << "  at Stop: " << (result.syncNote.empty() ? "(no note)" : result.syncNote) << std::endl;
    const auto learned = engine->learnedAlignment();
    CHECK (done && result.error.empty());
    CHECK (result.syncNote.find ("Webcam mic +") != std::string::npos);
    TIMING_CHECK (learned.count (bId) == 1 && near (learned.at (bId), 40.0, 6.0));
}

// The owner's synth (2026-12-13): an interface hearing a synth directly, a webcam hearing it 40 ms later. A tonal sound's
// waves match at many shifts: the alignment goes by loudness and still finds 40 ms (in the background, before Record)
static void testSynthAlignment()
{
    std::cout << "== engine: a synth heard by two inputs ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Synth", 320, 180);
    auto v = pattern (p, "320x180");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "synth:0", "Interface"));
    p.audio.push_back (tone (p, "synth:40", "Webcam mic"));
    const auto bId = p.audio[1].id;
    auto engine = Engine::create();
    engine->sync (p, {});
    for (int i = 0; i < 80 && engine->learnedAlignment().count (bId) == 0; ++i) runFor (0.1);
    const auto learned = engine->learnedAlignment();
    std::cout << "  learned: webcam mic " << (learned.count (bId) ? std::to_string (learned.at (bId)) + " ms" : "nothing") << std::endl;
    TIMING_CHECK (learned.count (bId) == 1 && near (learned.at (bId), 40.0, 8.0));   // (by loudness: to within a few ms)
}

// "Tracks: Mix" (the owner, 2026-12-13): one stereo track, the sources mixed by their faders and mutes. Three tones:
// 440 Hz at 0 dB, 660 Hz at -6 dB, 880 Hz muted: in the file, 440 at full level, 660 at half, no 880.
static void testMixdown (const fs::path& out)
{
    std::cout << "== engine: Tracks: Mix ==" << std::endl;
    Project p;
    p.settings.mixdown = true;
    auto& s = p.addShot ("Mixed", 320, 180);
    auto v = pattern (p, "320x180");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "440", "A"));
    p.audio.push_back (tone (p, "660", "B"));
    p.audio.push_back (tone (p, "880", "C"));
    p.audio[1].gainDb = -6.0206;
    p.audio[2].mute = true;
    auto engine = Engine::create();
    engine->sync (p, {});
    runFor (0.4);
    std::string error;
    const auto take = out / "take-mix";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    runFor (2.0);
    bool done = false;
    RecordResult result;
    // (no autorelease pool of the caller's here: the engine must let go of the file by itself)
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.error.empty() && result.files.size() == 1);
    if (result.files.size() != 1) return;
    // one shot (2026-12-17): straight in the recordings folder, its name with the date and time
    std::cout << "  the file: " << result.files[0].filename().string() << std::endl;
    CHECK (result.files[0].parent_path() == take && result.files[0].filename().string().rfind ("Mixed 20", 0) == 0);
    // (the owner, 2026-12-13: a finished file must be free to delete) nothing in this process holds it open
    {
        std::string cmd = "/usr/sbin/lsof -p " + std::to_string (getpid()) + " 2>/dev/null";
        std::string listing;
        if (FILE* f = popen (cmd.c_str(), "r"))
        {
            char line[1024];
            while (fgets (line, sizeof line, f) != nullptr) listing += line;
            pclose (f);
        }
        const bool held = listing.find (result.files[0].filename().string()) != std::string::npos;
        std::cout << "  the finished file " << (held ? "is STILL OPEN in this process" : "is closed") << std::endl;
        if (held)
        {
            runFor (2.0);
            std::string again;
            if (FILE* f = popen (cmd.c_str(), "r"))
            {
                char line[1024];
                while (fgets (line, sizeof line, f) != nullptr) again += line;
                pclose (f);
            }
            std::cout << "  2 s later: " << (again.find (result.files[0].filename().string()) != std::string::npos ? "still open" : "closed") << std::endl;
            for (size_t p = again.find ("Mixed"); p != std::string::npos; p = again.find ("Mixed", p + 1))
            {
                const auto ls = again.rfind ('\n', p), le = again.find ('\n', p);
                std::cout << "    " << again.substr (ls + 1, le - ls - 1) << std::endl;
            }
        }
        CHECK (! listing.empty() && ! held);
    }
    const auto info = inspect (result.files[0]);
    CHECK (info.audioTracks == 1);
    const auto a = readTrack (result.files[0], 0);   // (its left side)
    auto level = [&] (double hz)   // the tone's amplitude in the middle second
    {
        double re = 0, im = 0;
        const size_t from = a.size() / 4, n = std::min<size_t> (48000, a.size() / 2);
        for (size_t i = 0; i < n; ++i)
        {
            const double ph = 2 * M_PI * hz * (double) i / 48000.0;
            re += a[from + i] * std::cos (ph);
            im += a[from + i] * std::sin (ph);
        }
        return 2 * std::sqrt (re * re + im * im) / (double) n;
    };
    const double l440 = level (440), l660 = level (660), l880 = level (880);
    std::cout << "  440 Hz " << l440 << ", 660 Hz " << l660 << ", 880 Hz " << l880 << " (a tone alone: 0.251)" << std::endl;
    CHECK (near (l440, 0.251, 0.03) && near (l660, 0.126, 0.02) && l880 < 0.005);
}

// A tone's amplitude in the middle of a recording (its second quarter onwards, a second at most)
static double toneLevel (const std::vector<float>& a, double hz, double rate = 48000)
{
    double re = 0, im = 0;
    const size_t from = a.size() / 4, n = std::min<size_t> ((size_t) rate, a.size() / 2);
    for (size_t i = 0; i < n; ++i)
    {
        const double ph = 2 * M_PI * hz * (double) i / rate;
        re += a[from + i] * std::cos (ph);
        im += a[from + i] * std::sin (ph);
    }
    return n > 0 ? 2 * std::sqrt (re * re + im * im) / (double) n : 0.0;
}

// Sharpening after scaling down (the owner, 2026-12-17): its strength, kept in the project, and in the picture
static void testSharpening (const fs::path& out)
{
    std::cout << "== sharpening ==" << std::endl;
    Project p;
    auto cam = pattern (p, "1280x720");
    cam.kind = VideoKind::camera;
    auto screen = cam;
    screen.kind = VideoKind::display;
    CHECK (near (sharpnessOf (cam), 0.3) && near (sharpnessOf (screen), 0.5));
    CHECK (sharpenStrength (screen, 1.0) == 0 && sharpenStrength (screen, 2.0) == 0 && sharpenStrength (screen, 0.98) == 0);
    CHECK (near (sharpenStrength (screen, 0.5), 0.5) && near (sharpenStrength (cam, 0.5), 0.3));
    CHECK (sharpenStrength (screen, 0.9) > 0 && sharpenStrength (screen, 0.9) < sharpenStrength (screen, 0.7));
    screen.sharpness = 0;
    CHECK (sharpenStrength (screen, 0.5) == 0);
    VideoSource text;
    text.kind = VideoKind::text;
    text.sharpness = 1;
    CHECK (sharpenStrength (text, 0.3) == 0);
    {
        // kept in the project (Auto: -1)
        auto& s = p.addShot ("Sharp", 640, 360);
        screen.sharpness = 0.8;
        cam.modeW = 1280;   // (a camera's chosen mode, 2026-12-17)
        cam.modeH = 720;
        s.video = { screen, cam };
        std::string e;
        CHECK (projectfile::save (p, out / "sharp.wuvi", e));
        Project q;
        CHECK (projectfile::load (out / "sharp.wuvi", q, e) && q.shots.size() == 1 && q.shots[0].video.size() == 2);
        if (q.shots.size() == 1 && q.shots[0].video.size() == 2)
            CHECK (near (q.shots[0].video[0].sharpness, 0.8) && q.shots[0].video[1].sharpness == -1);
        if (q.shots.size() == 1 && q.shots[0].video.size() == 2)
            CHECK (q.shots[0].video[1].modeW == 1280 && q.shots[0].video[1].modeH == 720 && q.shots[0].video[0].modeW == 0);
    }
    // in the picture: stripes 6 px wide (black / white) shown at half their size come out crisper with sharpening;
    // at their own size nothing changes
    CVPixelBufferRef pb = nullptr;
    const int W = 768, H = 96;
    NSDictionary* attrs = @{ (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };
    CVPixelBufferCreate (kCFAllocatorDefault, W, H, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef) attrs, &pb);
    CHECK (pb != nullptr);
    if (pb == nullptr) return;
    CVPixelBufferLockBaseAddress (pb, 0);
    auto* base = (std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
    const size_t stride = CVPixelBufferGetBytesPerRow (pb);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const std::uint8_t v = (x / 6) % 2 ? 230 : 25;
            std::uint8_t* px = base + (size_t) y * stride + (size_t) x * 4;
            px[0] = px[1] = px[2] = v;
            px[3] = 255;
        }
    CVPixelBufferUnlockBaseAddress (pb, 0);
    const std::vector<Frame> frames { Frame::adopt (pb) };
    auto edges = [&] (double sharpness, int shotW)
    {
        // the shot shows the whole picture, scaled to shotW wide; the stripes' steepness: mean |step| along a row
        Shot s;
        s.width = shotW;
        s.height = shotW * H / W;
        VideoSource v;
        v.kind = VideoKind::display;
        v.sharpness = sharpness;
        v.nativeW = W;
        v.nativeH = H;
        v.layer = { 0, 0, (double) s.width, (double) s.height };
        s.video = { v };
        Compositor c;
        eacp::Graphics::Image img;
        c.renderPreview (s, frames, s.width, img);
        double sum = 0;
        const int y = img.height() / 2;
        for (int x = 8; x + 1 < img.width() - 8; ++x) sum += std::abs (img.at (x + 1, y).g - img.at (x, y).g);
        return sum / std::max (1, img.width() - 17);
    };
    const double soft = edges (0, W / 2), sharp = edges (0.5, W / 2), fullSoft = edges (0, W), fullSharp = edges (0.5, W);
    std::cout << "  at half size: steepness " << soft << " plain, " << sharp << " sharpened; at full size " << fullSoft
              << " / " << fullSharp << std::endl;
    CHECK (sharp > soft * 1.08);
    CHECK (std::abs (fullSharp - fullSoft) < 1e-6);
}

// The mixer's channels (the owner, 2026-12-15: the big mixer): EQ, compressor, limiter and pan, on their own
// A stereo pair with sound on one side only (the owner, 2026-12-21): after 1.5 s that side fills both; sound on the
// other side again: stereo again at once; a mono source from such a pair: that side at its full level
static void testOneSide()
{
    std::cout << "== one side of a stereo pair ==" << std::endl;
    const double rate = 48000;
    for (const int channels : { 2, 1 })
    {
        auto ring = std::make_shared<AudioRing> (2, rate, 8.0);
        ChannelStage st;
        st.in = ring;
        st.first = 0;
        st.count = 2;
        st.channels = channels;
        st.out = std::make_shared<AudioRing> (channels, rate, 8.0);
        st.chain.prepare (rate, channels, ChannelStage::block);
        std::int64_t at = 0;
        // `seconds` of a 0.25 tone on the left, the right silent (or a 0.1 tone too); the outputs' levels over its last 0.2 s
        auto feed = [&] (double seconds, bool rightToo)
        {
            const int n = (int) (seconds * rate);
            std::vector<float> l ((size_t) n), r ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                l[(size_t) i] = 0.25f * (float) std::sin (2 * M_PI * 440 * (double) (at + i) / rate);
                r[(size_t) i] = rightToo ? 0.1f * (float) std::sin (2 * M_PI * 660 * (double) (at + i) / rate) : 0.f;
            }
            for (int k = 0; k < n; k += 480)
            {
                const float* p[2] = { l.data() + k, r.data() + k };
                ring->push (p, 2, std::min (480, n - k));
                st.run();
            }
            at += n;
            std::array<double, 2> level {};
            const int m = (int) (0.2 * rate);
            std::vector<float> x ((size_t) m);
            for (int c = 0; c < channels; ++c)
            {
                st.out->read (c, st.out->written() - m, m, x.data());
                double sum = 0;
                for (float v : x) sum += (double) v * v;
                level[(size_t) c] = std::sqrt (2 * sum / m);   // (a sine's amplitude)
            }
            return level;
        };
        const auto first = feed (1.0, false);    // not yet: as it is
        const auto later = feed (1.5, false);    // the left fills both
        const auto both = feed (0.5, true);      // the right has sound: stereo again
        if (channels == 2)
        {
            std::cout << "  stereo: after 1 s " << first[0] << " / " << first[1] << ", after 2.5 s " << later[0] << " / " << later[1]
                      << ", the right heard again " << both[0] << " / " << both[1] << std::endl;
            CHECK (near (first[0], 0.25, 0.01) && first[1] < 0.01);
            CHECK (near (later[0], 0.25, 0.01) && near (later[1], 0.25, 0.01));
            CHECK (near (both[0], 0.25, 0.01) && near (both[1], 0.1, 0.01));
        }
        else
        {
            std::cout << "  mono from the pair: after 1 s " << first[0] << ", after 2.5 s " << later[0] << std::endl;
            CHECK (near (first[0], 0.125, 0.01) && near (later[0], 0.25, 0.01));
        }
    }
}

static void testChannels()
{
    std::cout << "== the mixer's channels ==" << std::endl;
    const double rate = 48000;
    auto run = [&] (const ChannelStrip& st, double hz, float amp, bool peak = false)
    {
        ChannelChain chain;
        chain.prepare (rate, 1, 512);
        chain.set (st);
        std::vector<float> x (48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2 * M_PI * hz * (double) i / rate);
        float* ptrs[1] = { x.data() };
        chain.process (ptrs, 1, (int) x.size());
        if (peak)
        {
            float p = 0;
            for (size_t i = x.size() / 2; i < x.size(); ++i) p = std::max (p, std::abs (x[i]));
            return (double) p;
        }
        return toneLevel (x, hz, rate);
    };
    ChannelStrip flat;
    // a new source and the Master start with everything off (the owner, 2026-12-23: the compressor too), and then the
    // sound's level is untouched, loud sound included
    CHECK (flat.flat() && AudioSource().strip.flat() && MasterBus().strip.flat());
    CHECK (near (run (flat, 1000, 0.98f, true), 0.98, 0.0005));
    CHECK (near (run (flat, 1000, 0.25f), 0.25, 0.005));   // all off: as it was
    ChannelStrip eq;
    eq.eqOn = true;
    eq.bands[1] = { 12, 1000, 1 };
    const double boosted = run (eq, 1000, 0.1f);
    std::cout << "  bell 2 +12 dB at 1 kHz: 0.1 -> " << boosted << " (+12 dB: 0.398); its curve " << eqResponseDb (eq, 1000) << " dB" << std::endl;
    CHECK (near (boosted, 0.398, 0.03));
    CHECK (near (eqResponseDb (eq, 1000), 12, 0.5) && std::abs (eqResponseDb (eq, 40)) < 0.5);
    ChannelStrip hp;
    hp.eqOn = hp.hpfOn = true;
    hp.hpfHz = 400;
    CHECK (run (hp, 50, 0.25f) < 0.025);   // three octaves under a 12 dB high-pass
    ChannelStrip comp;
    comp.compOn = true;
    comp.threshold = -30;
    comp.ratio = 4;
    const double squeezed = run (comp, 1000, 0.5f);
    std::cout << "  compressor -30 dB 4:1 on -6 dBFS: " << squeezed << std::endl;
    CHECK (squeezed < 0.15 && squeezed > 0.02);
    ChannelStrip lim;
    lim.limitOn = true;
    lim.ceilingDb = -6;
    CHECK (run (lim, 1000, 0.9f, true) < 0.53);
    CHECK (panGains (-1) == std::make_pair (1.0f, 0.0f) && panGains (0.5) == std::make_pair (0.5f, 1.0f) && panGains (0) == std::make_pair (1.0f, 1.0f));
}

// An Audio Unit in a channel (0.3.0): the delay built into macOS loads, runs in a chain, and the engine loads a
// slot's plug-in by itself
static void testPluginSlot()
{
    std::cout << "== the mixer's plug-ins ==" << std::endl;
    setUserSkipListFile (fs::temp_directory_path() / "wuvi-tests-skiplist.txt");
    const std::string delay = "AudioUnit:Effects/aufx,dely,appl";
    const auto& catalog = audioUnitCatalog();
    const bool listed = std::any_of (catalog.usable.begin(), catalog.usable.end(), [&] (const PluginInfo& i) { return i.identifier == delay; });
    std::cout << "  " << catalog.usable.size() << " effects listed, " << catalog.skipped.size() << " skipped; the built-in delay " << (listed ? "listed" : "NOT listed") << std::endl;
    CHECK (listed);
    std::string why;
    std::shared_ptr<fx::Effect> e (createAudioUnitEffect (delay, why));
    CHECK (e != nullptr);
    if (e == nullptr) { std::cerr << "  " << why << std::endl; return; }
    ChannelChain chain;
    chain.prepare (48000, 1, 512);
    chain.setPlugins ({ e }, { true });
    std::vector<float> x (96000, 0.0f);
    x[0] = 1.0f;   // a click: the delay repeats it later (its default: 1 s)
    float* ptrs[1] = { x.data() };
    chain.process (ptrs, 1, (int) x.size());
    float late = 0.0f;
    for (size_t i = 24000; i < x.size(); ++i) late = std::max (late, std::abs (x[i]));
    std::cout << "  the click heard again (after 0.5 s): " << late << std::endl;
    CHECK (late > 0.05f && std::isfinite (late));
    CHECK (! e->getState().empty());
    // the engine: a slot on a source is loaded at sync
    Project p;
    p.addShot ("Shot", 320, 180);
    auto a = tone (p, "440", "A");
    a.strip.plugins.push_back ({ p.newId ('p'), delay, "A delay", "", true });
    p.audio.push_back (a);
    auto engine = Engine::create();
    engine->sync (p, {});
    const auto slot = p.audio[0].strip.plugins[0].id;
    CHECK (engine->plugin (slot) != nullptr && ! engine->pluginState (slot).empty());
    // another project with the same ids (each counts from 1): its own plug-in, not the one before with its settings
    const auto* before = engine->plugin (slot);
    engine->sync (p, {});
    CHECK (engine->plugin (slot) == before);   // (the same project: the same one)
    engine->forgetProject();
    CHECK (engine->plugin (slot) == nullptr);
    engine->sync (p, {});
    CHECK (engine->plugin (slot) != nullptr && engine->plugin (slot) != before);
}

// The channels in the files: a separate track carries its channel's EQ; the Mix track its pan and the Master
static void testChannelsInFiles (const fs::path& out)
{
    for (const bool mix : { false, true })
    {
        std::cout << "== engine: channels in the file (" << (mix ? "Mix" : "separate tracks") << ") ==" << std::endl;
        Project p;
        p.settings.mixdown = mix;
        auto& s = p.addShot ("Channels", 320, 180);
        auto v = pattern (p, "320x180");
        geometry::fit (v, s.width, s.height);
        s.video.push_back (v);
        auto a = tone (p, "440", "A");   // (-12 dBFS: 0.251)
        if (! mix)
        {
            a.strip.eqOn = true;
            a.strip.bands[0] = { 6.0206, 440, 1 };   // twice as loud
        }
        else
        {
            a.strip.pan = -1;                         // the left side only
            p.master.gainDb = -6.0206;                // half
        }
        p.audio.push_back (a);
        auto engine = Engine::create();
        engine->sync (p, {});
        runFor (0.4);
        std::string error;
        const auto take = out / (mix ? "take-channels-mix" : "take-channels");
        std::error_code ec;
        fs::remove_all (take, ec);
        CHECK (engine->startRecording (take, error));
        runFor (1.6);
        bool done = false;
        RecordResult result;
        engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
        for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
        CHECK (done && result.error.empty() && result.files.size() == 1);
        if (result.files.size() != 1) continue;
        const double left = toneLevel (readTrack (result.files[0], 0, 0), 440), right = toneLevel (readTrack (result.files[0], 0, 1), 440);
        std::cout << "  440 Hz: left " << left << ", right " << right << (mix ? " (panned left, Master -6 dB: 0.126 / 0)" : " (EQ +6 dB: 0.502)") << std::endl;
        if (mix) CHECK (near (left, 0.126, 0.02) && right < 0.005);
        else CHECK (near (left, 0.502, 0.04));
    }
}

// A mono source is never on one side only (the owner, 2026-12-29): in the Mix and in its own track, always stereo, it's on
// both sides, the same samples with its pan in the centre; a pan makes the sides differ, by just that much
static int trackChannels (const fs::path& f, int index)
{
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType: AVMediaTypeAudio];
    if (index >= (int) tracks.count || tracks[(NSUInteger) index].formatDescriptions.count == 0) return 0;
    const auto* d = CMAudioFormatDescriptionGetStreamBasicDescription ((__bridge CMAudioFormatDescriptionRef) tracks[(NSUInteger) index].formatDescriptions[0]);
    return d != nullptr ? (int) d->mChannelsPerFrame : 0;
}

// A file's track as the Mac plays it on two speakers: left and right
static std::array<std::vector<float>, 2> playedTrack (const fs::path& f, int index)
{
    std::array<std::vector<float>, 2> out;
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.c_str()]] options: nil];
    NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType: AVMediaTypeAudio];
    if (index >= (int) tracks.count) return out;
    AVAssetReader* reader = [AVAssetReader assetReaderWithAsset: asset error: nil];
    NSDictionary* settings = @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @32, AVNumberOfChannelsKey: @2,
                                AVLinearPCMIsFloatKey: @YES, AVLinearPCMIsNonInterleaved: @NO, AVLinearPCMIsBigEndianKey: @NO };
    AVAssetReaderAudioMixOutput* o = [AVAssetReaderAudioMixOutput assetReaderAudioMixOutputWithAudioTracks: @[ tracks[(NSUInteger) index] ] audioSettings: settings];
    [reader addOutput: o];
    [reader startReading];
    while (CMSampleBufferRef sb = [o copyNextSampleBuffer])
    {
        size_t len = 0;
        char* data = nullptr;
        CMBlockBufferGetDataPointer (CMSampleBufferGetDataBuffer (sb), 0, nullptr, &len, &data);
        const auto* p = (const float*) data;
        for (size_t i = 0; i + 1 < len / sizeof (float); i += 2) { out[0].push_back (p[i]); out[1].push_back (p[i + 1]); }
        CFRelease (sb);
    }
    return out;
}

static void testMonoOnBothSides (const fs::path& out)
{
    struct Case { const char* hz; double pan; int channels; double left, right; };
    // (a tone is 0.251; the last: a "stereo" source whose device has one channel)
    const std::vector<Case> cases { { "440", 0, 1, 0.251, 0.251 }, { "700", 0.5, 1, 0.1256, 0.251 }, { "1100", -1, 1, 0.251, 0 }, { "1700", 0, 2, 0.251, 0.251 } };
    for (const bool mix : { false, true })
        for (const auto codec : { wuvi::AudioCodec::pcm24, wuvi::AudioCodec::aac })
        {
            std::cout << "== engine: mono on both sides (" << (mix ? "Mix" : "separate tracks") << (codec == wuvi::AudioCodec::aac ? ", AAC" : ", PCM") << ") ==" << std::endl;
            Project p;
            p.settings.mixdown = mix;
            p.settings.container = Container::mov;
            p.settings.audio = codec;
            auto& s = p.addShot ("Mono", 320, 180);
            auto v = pattern (p, "320x180");
            geometry::fit (v, s.width, s.height);
            s.video.push_back (v);
            for (const auto& c : cases)
            {
                auto a = tone (p, c.hz, c.hz);
                a.channels = c.channels;
                a.strip.pan = c.pan;
                p.audio.push_back (a);
            }
            auto engine = Engine::create();
            engine->sync (p, {});
            runFor (0.4);
            std::string error;
            const auto take = out / (std::string ("take-mono-") + (mix ? "mix" : "separate") + (codec == wuvi::AudioCodec::aac ? "-aac" : "-pcm"));
            std::error_code ec;
            fs::remove_all (take, ec);
            CHECK (engine->startRecording (take, error));
            runFor (1.6);
            bool done = false;
            RecordResult result;
            engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
            for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
            CHECK (done && result.error.empty() && result.files.size() == 1);
            if (result.files.size() != 1) continue;
            for (size_t k = 0; k < cases.size(); ++k)
            {
                const auto& c = cases[k];
                const int track = mix ? 0 : (int) k;
                const auto l = readTrack (result.files[0], track, 0), r = readTrack (result.files[0], track, 1);
                const double hz = std::atof (c.hz), left = toneLevel (l, hz), right = toneLevel (r, hz);
                std::cout << "  " << c.hz << " Hz, pan " << c.pan << (c.channels == 2 ? " (stereo, one channel)" : "") << ": left " << left << ", right " << right << std::endl;
                CHECK (trackChannels (result.files[0], track) == 2);
                const auto played = playedTrack (result.files[0], track);
                const double pl = toneLevel (played[0], hz), pr = toneLevel (played[1], hz);
                std::cout << "     " << "played on two speakers: " << pl << " / " << pr << std::endl;
                if (c.pan == 0) CHECK (near (pl, 0.251, 0.01) && near (pl, pr, 0.002));   // (at full level)
                CHECK (near (left, c.left, 0.02) && near (right, c.right, 0.02));
                if (! mix && c.pan == 0 && codec == wuvi::AudioCodec::pcm24) CHECK (! l.empty() && l == r);   // (the same samples)
            }
        }
}

// Live streaming (2026-12-18): the presets and what Wuvi works out, then a whole stream from the engine to a small
// RTMP server here (the handshake, connect, publish with the key, the metadata, then every picture decoded by the
// Mac's H.264 decoder at the stream's size and the sound decoded from AAC, the test tone at its level)
namespace
{
struct TestServer
{
    int listener = -1, port = 0;
    std::thread thread;
    // what it saw
    std::string app, key, publishType;
    int metaW = 0, metaH = 0, decoded = 0, decodedW = 0, decodedH = 0, videoFrames = 0, audioPackets = 0, keyFrames = 0;
    bool videoTimesRise = true, audioTimesRise = true, sawAsc = false;
    double toneLevel = 0;
    std::atomic<bool> stop { false };

    bool open()
    {
        listener = socket (AF_INET, SOCK_STREAM, 0);
        sockaddr_in a {};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
        a.sin_port = 0;
        if (bind (listener, (sockaddr*) &a, sizeof a) != 0 || listen (listener, 1) != 0) return false;
        socklen_t len = sizeof a;
        getsockname (listener, (sockaddr*) &a, &len);
        port = ntohs (a.sin_port);
        thread = std::thread ([this] { run(); });
        return true;
    }
    void close()
    {
        stop = true;
        if (thread.joinable()) thread.join();
        ::close (listener);
    }
    static bool readExactly (int fd, std::uint8_t* p, size_t n)
    {
        while (n > 0) { const auto r = recv (fd, p, n, 0); if (r <= 0) return false; p += r; n -= (size_t) r; }
        return true;
    }
    static void sendAll (int fd, const std::vector<std::uint8_t>& b) { size_t at = 0; while (at < b.size()) { const auto r = ::send (fd, b.data() + at, b.size() - at, 0); if (r <= 0) return; at += (size_t) r; } }
    void reply (int fd, const std::string& name, double txn, const std::vector<std::uint8_t>& rest, std::uint32_t sid = 0)
    {
        std::vector<std::uint8_t> body;
        rtmp::putString (body, name);
        rtmp::putNumber (body, txn);
        body.insert (body.end(), rest.begin(), rest.end());
        std::vector<std::uint8_t> out;
        rtmp::writeMessage (out, 3, 20, sid, 0, body, 128);
        sendAll (fd, out);
    }
    void run()
    {
        timeval tv { 0, 200000 };
        setsockopt (listener, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        int fd = -1;
        for (int i = 0; i < 50 && fd < 0 && ! stop; ++i) fd = accept (listener, nullptr, nullptr);
        if (fd < 0) return;
        timeval rt { 0, 200000 };
        setsockopt (fd, SOL_SOCKET, SO_RCVTIMEO, &rt, sizeof rt);
        std::vector<std::uint8_t> c0c1 (1537);
        if (! readExactly (fd, c0c1.data(), c0c1.size())) { ::close (fd); return; }
        std::vector<std::uint8_t> s012 (1 + 1536 + 1536, 7);
        s012[0] = 3;
        std::copy (c0c1.begin() + 1, c0c1.end(), s012.begin() + 1 + 1536);   // S2 = C1
        sendAll (fd, s012);
        std::vector<std::uint8_t> c2 (1536);
        if (! readExactly (fd, c2.data(), c2.size())) { ::close (fd); return; }
        rtmp::ChunkReader reader;
        std::vector<std::uint8_t> in;
        std::int64_t lastV = -1, lastA = -1;
        CMVideoFormatDescriptionRef fmt = nullptr;
        VTDecompressionSessionRef vt = nullptr;
        AudioConverterRef aac = nullptr;
        std::vector<float> pcm;
        while (! stop)
        {
            std::uint8_t buf[65536];
            const auto r = recv (fd, buf, sizeof buf, 0);
            if (r == 0) break;
            if (r < 0) continue;
            in.insert (in.end(), buf, buf + r);
            std::vector<rtmp::ChunkReader::Message> msgs;
            if (! reader.read (in, msgs)) break;
            for (auto& m : msgs)
            {
                if (m.type == 20)
                {
                    std::vector<rtmp::Amf> v;
                    if (! rtmp::readAll (m.body.data(), m.body.size(), v) || v.size() < 2) continue;
                    const auto& name = v[0].str;
                    if (name == "connect" && v.size() > 2)
                    {
                        if (const auto* a = v[2]["app"]) app = a->str;
                        std::vector<std::uint8_t> rest;
                        rtmp::putNull (rest);
                        rtmp::Amf code;
                        code.type = rtmp::Amf::string;
                        code.str = "NetConnection.Connect.Success";
                        rtmp::putObject (rest, { { "code", code } });
                        reply (fd, "_result", v[1].num, rest);
                    }
                    else if (name == "createStream")
                    {
                        std::vector<std::uint8_t> rest;
                        rtmp::putNull (rest);
                        rtmp::putNumber (rest, 1);
                        reply (fd, "_result", v[1].num, rest);
                    }
                    else if (name == "publish" && v.size() > 4)
                    {
                        key = v[3].str;
                        publishType = v[4].str;
                        std::vector<std::uint8_t> rest;
                        rtmp::putNull (rest);
                        rtmp::Amf code;
                        code.type = rtmp::Amf::string;
                        code.str = "NetStream.Publish.Start";
                        rtmp::putObject (rest, { { "code", code } });
                        reply (fd, "onStatus", 0, rest, 1);
                    }
                }
                else if (m.type == 18)
                {
                    std::vector<rtmp::Amf> v;
                    if (rtmp::readAll (m.body.data(), m.body.size(), v) && v.size() >= 3)
                    {
                        if (const auto* w = v[2]["width"]) metaW = (int) w->num;
                        if (const auto* h = v[2]["height"]) metaH = (int) h->num;
                    }
                }
                else if (m.type == 9 && m.body.size() > 5)
                {
                    const auto& b = m.body;
                    if (b[1] == 0)
                    {
                        // the AVC decoder configuration record: its SPS and PPS
                        size_t at = 5 + 5;
                        const size_t spsLen = ((size_t) b[at + 1] << 8) | b[at + 2];
                        const std::uint8_t* sps = b.data() + at + 3;
                        at += 3 + spsLen;
                        const size_t ppsLen = ((size_t) b[at + 1] << 8) | b[at + 2];
                        const std::uint8_t* pps = b.data() + at + 3;
                        const uint8_t* sets[2] = { sps, pps };
                        const size_t sizes[2] = { spsLen, ppsLen };
                        if (fmt != nullptr) CFRelease (fmt);
                        CMVideoFormatDescriptionCreateFromH264ParameterSets (nullptr, 2, sets, sizes, 4, &fmt);
                        if (fmt != nullptr && vt == nullptr) VTDecompressionSessionCreate (nullptr, fmt, nullptr, nullptr, nullptr, &vt);
                        continue;
                    }
                    ++videoFrames;
                    if (b[0] == 0x17) ++keyFrames;
                    if ((std::int64_t) m.ms < lastV) videoTimesRise = false;
                    lastV = m.ms;
                    if (vt == nullptr) continue;
                    CMBlockBufferRef block = nullptr;
                    CMBlockBufferCreateWithMemoryBlock (nullptr, nullptr, b.size() - 5, nullptr, nullptr, 0, b.size() - 5, 0, &block);
                    CMBlockBufferReplaceDataBytes (b.data() + 5, block, 0, b.size() - 5);
                    CMSampleBufferRef sample = nullptr;
                    const size_t sizeOne = b.size() - 5;
                    CMSampleBufferCreateReady (nullptr, block, fmt, 1, 0, nullptr, 1, &sizeOne, &sample);
                    __block int w = 0, h = 0;
                    const OSStatus st = VTDecompressionSessionDecodeFrameWithOutputHandler (vt, sample, 0, nullptr,
                        ^(OSStatus status, VTDecodeInfoFlags, CVImageBufferRef image, CMTime, CMTime) {
                            if (status == noErr && image != nullptr) { w = (int) CVPixelBufferGetWidth (image); h = (int) CVPixelBufferGetHeight (image); }
                        });
                    VTDecompressionSessionWaitForAsynchronousFrames (vt);
                    if (st == noErr && w > 0) { ++decoded; decodedW = w; decodedH = h; }
                    CFRelease (sample);
                    CFRelease (block);
                }
                else if (m.type == 8 && m.body.size() > 2)
                {
                    const auto& b = m.body;
                    if (b[1] == 0)
                    {
                        sawAsc = b.size() == 4 && b[2] == 0x11 && b[3] == 0x90;   // AAC-LC, 48 kHz, stereo
                        AudioStreamBasicDescription src {}, dst {};
                        src.mSampleRate = 48000; src.mFormatID = kAudioFormatMPEG4AAC; src.mFormatFlags = kMPEG4Object_AAC_LC;
                        src.mChannelsPerFrame = 2; src.mFramesPerPacket = 1024;
                        dst.mSampleRate = 48000; dst.mFormatID = kAudioFormatLinearPCM; dst.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
                        dst.mChannelsPerFrame = 2; dst.mBitsPerChannel = 32; dst.mFramesPerPacket = 1; dst.mBytesPerFrame = dst.mBytesPerPacket = 8;
                        AudioConverterNew (&src, &dst, &aac);
                        continue;
                    }
                    ++audioPackets;
                    if ((std::int64_t) m.ms < lastA) audioTimesRise = false;
                    lastA = m.ms;
                    if (aac == nullptr) continue;
                    struct Feed { const std::uint8_t* p; UInt32 n; bool given; AudioStreamPacketDescription d; } feedOne { b.data() + 2, (UInt32) (b.size() - 2), false, {} };
                    float out[2048];
                    AudioBufferList list {};
                    list.mNumberBuffers = 1;
                    list.mBuffers[0].mNumberChannels = 2;
                    list.mBuffers[0].mData = out;
                    list.mBuffers[0].mDataByteSize = sizeof out;
                    UInt32 frames = 1024;
                    AudioConverterFillComplexBuffer (aac, [] (AudioConverterRef, UInt32* count, AudioBufferList* l, AudioStreamPacketDescription** desc, void* ref) -> OSStatus
                    {
                        auto* f = (Feed*) ref;
                        if (f->given) { *count = 0; return 1; }
                        f->given = true;
                        l->mNumberBuffers = 1;
                        l->mBuffers[0].mData = (void*) f->p;
                        l->mBuffers[0].mDataByteSize = f->n;
                        l->mBuffers[0].mNumberChannels = 2;
                        f->d = { 0, 0, f->n };
                        if (desc != nullptr) *desc = &f->d;
                        *count = 1;
                        return noErr;
                    }, &feedOne, &frames, &list, nullptr);
                    for (UInt32 i = 0; i < frames; ++i) pcm.push_back (out[i * 2]);
                }
            }
        }
        if (pcm.size() > 48000) toneLevel = ::toneLevel (std::vector<float> (pcm.end() - 48000, pcm.end()), 440);
        if (vt != nullptr) { VTDecompressionSessionInvalidate (vt); CFRelease (vt); }
        if (fmt != nullptr) CFRelease (fmt);
        if (aac != nullptr) AudioConverterDispose (aac);
        ::close (fd);
    }
};
} // namespace

// The Screenshot button (2026-12-18): the shot's picture at its own size, as a PNG; a shot not drawn: an answer, no file
static void testScreenshot (const fs::path& out)
{
    std::cout << "== screenshot ==" << std::endl;
    Project p;
    auto& s = p.addShot ("Still", 1280, 720);
    auto v = pattern (p, "1280x720");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    engine->setPreviewSize (s.id, 640);
    runFor (0.4);
    const auto file = out / "Still.png";
    std::error_code ec;
    fs::remove (file, ec);
    int answers = 0;
    bool ok = false, missingOk = true;
    engine->takeScreenshot (s.id, file, [&] (bool o, std::string) { ok = o; ++answers; });
    engine->takeScreenshot ("no-such-shot", out / "None.png", [&] (bool o, std::string) { missingOk = o; ++answers; });
    for (int i = 0; i < 40 && answers < 2; ++i) runFor (0.1);
    CHECK (answers == 2 && ok && ! missingOk && ! fs::exists (out / "None.png"));
    CGImageSourceRef src = CGImageSourceCreateWithURL ((__bridge CFURLRef) [NSURL fileURLWithPath: [NSString stringWithUTF8String: file.c_str()]], nullptr);
    CGImageRef img = src != nullptr ? CGImageSourceCreateImageAtIndex (src, 0, nullptr) : nullptr;
    CHECK (img != nullptr && CGImageGetWidth (img) == 1280 && CGImageGetHeight (img) == 720);
    if (img != nullptr)
    {
        // not black: the test pattern's bars
        std::vector<std::uint8_t> px (1280 * 720 * 4);
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef c = CGBitmapContextCreate (px.data(), 1280, 720, 8, 1280 * 4, cs, kCGImageAlphaPremultipliedLast);
        CGContextDrawImage (c, CGRectMake (0, 0, 1280, 720), img);
        double sum = 0;
        for (size_t i = 0; i < px.size(); i += 4) sum += px[i] + px[i + 1] + px[i + 2];
        CHECK (sum / (1280.0 * 720 * 3) > 40);
        CGContextRelease (c);
        CGColorSpaceRelease (cs);
        CGImageRelease (img);
    }
    if (src != nullptr) CFRelease (src);
    std::cout << "  " << file.filename().string() << ": " << (ok ? "written" : "missing") << std::endl;
}

static void testStreaming()
{
    std::cout << "== live streaming ==" << std::endl;
    using namespace streaming;
    // what Wuvi works out
    const auto yt = autoQuality (Service::youtube, 1920, 1080, 30);
    CHECK (yt.width == 1920 && yt.height == 1080 && yt.videoKbps == 6000 && yt.audioKbps == 160);
    const auto tw4k = autoQuality (Service::twitch, 3840, 2160, 60);
    CHECK (tw4k.width == 1920 && tw4k.height == 1080 && tw4k.videoKbps == 6000);
    const auto vert = autoQuality (Service::twitch, 1080, 1920, 30);
    CHECK (vert.width == 1080 && vert.height == 1920 && vert.videoKbps == 4500);
    CHECK (autoQuality (Service::youtube, 3840, 2160, 30).width == 3840 && autoQuality (Service::youtube, 1920, 1080, 30, 9000).videoKbps == 9000);
    CHECK (yt.describe() == "1920 \xC3\x97 1080, 30 fps, 6 Mbps");
    Url u;
    CHECK (parseUrl (defaultServer (Service::youtube), u) && u.tls && u.host == "a.rtmps.youtube.com" && u.port == 443 && u.app == "live2");
    CHECK (parseUrl ("rtmp://example.org/live/", u) && ! u.tls && u.port == 1935 && u.app == "live" && u.tcUrl == "rtmp://example.org/live");
    CHECK (! parseUrl ("https://example.org/live", u) && ! parseUrl ("rtmp://example.org", u));
    // the presets file: the built-in two when there's none; kept as written
    const auto file = fs::temp_directory_path() / "wuvi-tests-streams.json";
    std::error_code ec;
    fs::remove (file, ec);
    auto presets = load (file);
    CHECK (presets.size() == 2 && presets[0].service == Service::youtube && presets[1].service == Service::twitch);
    presets.push_back ({ "p9", "My server", Service::other, "rtmp://example.org/live", 3500, "@me" });
    std::string error;
    CHECK (save (presets, file, error) && load (file) == presets);
    fs::remove (file, ec);

    // the chat's place, from what's typed; a channel's live page
    {
        using Kind = ChatPlace::Kind;
        const auto yt = [] (const char* s) { return chatPlace (Service::youtube, s); };
        CHECK (yt ("@SomeChannel") == (ChatPlace { Kind::youtubeChannel, "@SomeChannel" }) && yt (" SomeChannel ") == yt ("https://www.youtube.com/@SomeChannel/streams"));
        for (const char* l : { "https://www.youtube.com/watch?v=abcDEF123_-&t=3", "https://youtu.be/abcDEF123_-?si=abc", "https://www.youtube.com/live/abcDEF123_-",
                               "https://studio.youtube.com/video/abcDEF123_-/livestreaming" })
            CHECK (yt (l) == (ChatPlace { Kind::youtubeVideo, "abcDEF123_-" }));
        CHECK (yt ("https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv").id == "channel/UCabcdefghijklmnopqrstuv");
        CHECK (yt ("").kind == Kind::none && yt ("https://example.org/x").kind == Kind::none && yt ("\"><b>").kind == Kind::none);
        CHECK (channelLivePage (yt ("@SomeChannel")) == "https://www.youtube.com/@SomeChannel/live" && channelLivePage (yt ("@\xD7\xA9")) == "https://www.youtube.com/@%D7%A9/live");
        const auto tw = [] (const char* s) { return chatPlace (Service::twitch, s); };
        CHECK (tw ("SomeChannel") == (ChatPlace { Kind::twitchChannel, "somechannel" }) && tw ("https://www.twitch.tv/somechannel?x=1") == tw ("somechannel") && tw ("a b/c").kind == Kind::none);
        CHECK (chatPlace (Service::other, "x").kind == Kind::none);
        const std::string page = "<link rel=\"canonical\" href=\"https://www.youtube.com/watch?v=abcDEF123_-\">";
        CHECK (liveVideoId (page + "\"isLiveNow\":true") == "abcDEF123_-" && liveVideoId (page).empty() && liveVideoId ("\"isLiveNow\":true").empty());
        CHECK (chatAddress (yt ("https://youtu.be/abcDEF123_-")) == "https://www.youtube.com/live_chat?is_popout=1&dark_theme=1&v=abcDEF123_-");
    }

    // a whole stream, to a server here
    TestServer server;
    CHECK (server.open());
    Project p;
    auto& s = p.addShot ("Live", 1280, 720);
    auto v = pattern (p, "1280x720");
    geometry::fit (v, s.width, s.height);
    s.video.push_back (v);
    p.audio.push_back (tone (p, "440", "Tone"));   // (-12 dBFS: 0.251)
    auto engine = Engine::create();
    engine->sync (p, { s.id });
    runFor (0.4);
    Engine::StreamSettings set;
    set.shotId = s.id;
    set.url = "rtmp://127.0.0.1:" + std::to_string (server.port) + "/live";
    set.key = "test-key-123";
    set.width = 640;
    set.height = 360;
    set.fps = 30;
    set.videoKbps = 1500;
    CHECK (engine->startStreaming (set, error));
    for (int i = 0; i < 40 && engine->streamStatus().state != Engine::StreamStatus::State::live; ++i) runFor (0.05);
    CHECK (engine->streamStatus().state == Engine::StreamStatus::State::live);
    runFor (3.0);
    const auto status = engine->streamStatus();
    engine->stopStreaming();
    runFor (0.8);
    server.close();
    std::cout << "  app '" << server.app << "', key '" << server.key << "' (" << server.publishType << "), metadata "
              << server.metaW << "x" << server.metaH << "; " << server.videoFrames << " pictures (" << server.keyFrames << " key), "
              << server.decoded << " decoded at " << server.decodedW << "x" << server.decodedH << "; " << server.audioPackets
              << " sound packets, the tone at " << server.toneLevel << " (0.251); sending " << (int) status.kbps << " kbps, "
              << status.dropped << " dropped" << std::endl;
    CHECK (server.app == "live" && server.key == "test-key-123" && server.publishType == "live");
    CHECK (server.metaW == 640 && server.metaH == 360);
    CHECK (server.videoFrames >= 60 && server.decoded == server.videoFrames && server.decodedW == 640 && server.decodedH == 360);
    CHECK (server.keyFrames >= 2 && server.videoTimesRise && server.audioTimesRise);
    CHECK (server.sawAsc && server.audioPackets >= 100);
    CHECK (near (server.toneLevel, 0.251, 0.03));
}

// Text elements (the owner, 2026-12-13): drawn into the file where their layer is (white letters, the picture around
// them untouched), kept in the project file, placed by Auto Arrange
static void testText (const fs::path& out)
{
    std::cout << "== text elements ==" << std::endl;
    // Auto Arrange: a title goes to the bottom middle, in front; one that would cover the camera in the corner goes
    // to the top; one wider than 80% of the shot is made smaller
    {
        Project p;
        auto& s = p.addShot ("Titled", 1920, 1080);
        VideoSource d = pattern (p, "2560x1440");
        d.kind = VideoKind::display;
        VideoSource c = pattern (p, "1920x1080");
        c.kind = VideoKind::camera;
        VideoSource t;
        t.id = p.newId ('v');
        t.kind = VideoKind::text;
        t.name = "Text 1";
        t.nativeW = 300; t.nativeH = 160;
        t.layer = { 0, 0, 300, 160 };
        s.video = { t, d, c };
        arrange::apply (s, 0);
        const auto& tl = s.video.back().layer;
        CHECK (s.video.back().kind == VideoKind::text && near (tl.x + tl.w / 2, 960, 1) && tl.y > 1080 / 2 && near (tl.w, 300, 1));
        s.video.back().layer = { 0, 0, 1400, 160 * 1400.0 / 300 };   // wide: it would cover the corner camera
        s.video.back().nativeW = 1400;
        s.video.back().nativeH = (int) (160 * 1400.0 / 300);
        arrange::apply (s, 0);
        const auto& wide = s.video.back().layer;
        CHECK (wide.y < 1080 / 2 && near (wide.w, 1400, 1));
        s.video.back().layer.w = 1900;
        s.video.back().layer.h = 1900 * 160 / 300.0;
        arrange::apply (s, 0);
        CHECK (near (s.video.back().layer.w, 1920 * 0.8, 1) && near (s.video.back().layer.w / s.video.back().layer.h, 300 / 160.0, 0.01));
    }
    // drawn into the file
    Project p;
    auto& s = p.addShot ("Text", 640, 360);
    VideoSource t;
    t.id = p.newId ('v');
    t.kind = VideoKind::text;
    t.name = "Text 1";
    t.richText = defaultTitleRtf();
    t.font = defaultTitleFont();
    t.textBackground = "#FF0000";   // (a red box behind it)
    // colours as hex codes
    CHECK (parseColour ("#FF0000").has_value() && toHex (*parseColour ("#ff0000")) == "#FF0000");
    CHECK (toHex (*parseColour ("#11223380")) == "#11223380" && ! parseColour ("red").has_value() && ! parseColour ("").has_value());
    auto engine = Engine::create();
    const auto [w, h] = engine->textSize (t.richText, t.font);
    std::cout << "  \"Title\" at 120 px: " << w << " x " << h << " px" << std::endl;
    CHECK (w > 200 && w < 500 && h > 100 && h < 250);
    t.nativeW = w; t.nativeH = h;
    t.layer = { 20, 20, w / 2.0, h / 2.0 };   // (half size: drawn at that size)
    s.video.push_back (t);
    // kept in the project file
    {
        const auto f = out / "text.wuvi";
        std::string error;
        CHECK (projectfile::save (p, f, error));
        Project q;
        CHECK (projectfile::load (f, q, error) && q.shots.size() == 1 && q.shots[0].video.size() == 1);
        if (q.shots.size() == 1 && q.shots[0].video.size() == 1)
            CHECK (q.shots[0].video[0].kind == VideoKind::text && q.shots[0].video[0].richText == t.richText && q.shots[0].video[0].font == t.font
                   && q.shots[0].video[0].textBackground == "#FF0000");
    }
    engine->sync (p, { s.id });
    runFor (0.4);
    std::string error;
    const auto take = out / "take-text";
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    runFor (1.0);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done && result.files.size() == 1);
    if (result.files.size() != 1) return;
    // a frame: white letters on a red box where the text is, black outside it
    int inside = 0, outside = 0, red = 0, redOutside = 0;
    {
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: result.files[0].c_str()]] options: nil];
        AVAssetTrack* track = [asset tracksWithMediaType: AVMediaTypeVideo].firstObject;
        AVAssetReader* reader = [AVAssetReader assetReaderWithAsset: asset error: nil];
        AVAssetReaderTrackOutput* o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: track
            outputSettings: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
        [reader addOutput: o];
        [reader startReading];
        int n = 0;
        while (CMSampleBufferRef sb = [o copyNextSampleBuffer])
        {
            if (++n == 10)
                if (CVPixelBufferRef pb = CMSampleBufferGetImageBuffer (sb))
                {
                    CVPixelBufferLockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
                    const auto* base = (const std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
                    const size_t row = CVPixelBufferGetBytesPerRow (pb);
                    for (int y = 0; y < 360; ++y)
                        for (int x = 0; x < 640; ++x)
                        {
                            const auto* px = base + (size_t) y * row + (size_t) x * 4;
                            const bool white = px[0] > 200 && px[1] > 200 && px[2] > 200;
                            const bool isRed = px[2] > 200 && px[1] < 60 && px[0] < 60;   // (BGRA)
                            const bool in = x >= 20 && x < 20 + w / 2 && y >= 20 && y < 20 + h / 2;
                            if (white) (in ? inside : outside)++;
                            if (isRed) (in ? red : redOutside)++;
                        }
                    CVPixelBufferUnlockBaseAddress (pb, kCVPixelBufferLock_ReadOnly);
                }
            CFRelease (sb);
        }
    }
    std::cout << "  white pixels: " << inside << " in the text's box, " << outside << " outside it; red (its background): "
              << red << " in it, " << redOutside << " outside" << std::endl;
    CHECK (inside > 500 && outside == 0);
    CHECK (red > (w / 2) * (h / 2) / 2 && redOutside == 0);
}

static void testEngine (const fs::path& out, GeneralSettings settings, const std::string& label)
{
    std::cout << "== engine: " << label << " ==" << std::endl;
    Project p;
    p.settings = settings;
    auto& wide = p.addShot ("Wide", 640, 360);
    auto v = pattern (p, "1280x720");
    geometry::fit (v, wide.width, wide.height);
    wide.video.push_back (v);
    p.audio.push_back (tone (p, "440", "Tone A"));
    auto stereo = tone (p, "660", "Tone B");
    stereo.channels = 2;
    p.audio.push_back (stereo);
    auto& tall = p.addShot ("Tall", 360, 640);
    auto r = pattern (p, "1280x720");
    geometry::fit (r, tall.width, tall.height);
    geometry::setRotation (r, 90);
    geometry::fit (r, tall.width, tall.height);
    tall.video.push_back (r);
    p.addShot ("Off", 320, 240).active = false;
    // (addShot may move the shots: look them up again)
    const Shot& wideShot = p.shots[0];

    auto engine = Engine::create();
    engine->sync (p, { wideShot.id });
    engine->setPreviewSize (wideShot.id, 320);
    runFor (0.4);
    eacp::Graphics::Image preview;
    std::uint64_t seq = 0;
    CHECK (engine->takePreview (wideShot.id, preview, seq));
    CHECK (preview.width() == 320 && preview.height() == 180);
    if (preview.width() == 320)
    {
        // top-left: the first colour bar (light grey); bottom: the counter strip (black or white)
        const auto tl = preview.at (2, 2), bottom = preview.at (2, 178);
        CHECK (tl.r > 0.6f && tl.g > 0.6f && tl.b > 0.6f);
        CHECK (std::abs (bottom.r - bottom.g) < 0.05f && (bottom.r < 0.2f || bottom.r > 0.8f));
        // the last bar (blue) at the right edge
        const auto tr = preview.at (317, 60);
        CHECK (tr.b > 0.6f && tr.r < 0.2f && tr.g < 0.2f);
    }
    CHECK (! engine->takePreview (wideShot.id, preview, seq) || seq > 0);
    CHECK (engine->frameSize (v).has_value() && engine->frameSize (v)->first == 1280);
    CHECK (engine->takePeak (p.audio[0]) > 0.2f);   // -12 dBFS = 0.25

    std::string error;
    const auto take = out / ("take-" + label);
    std::error_code ec;
    fs::remove_all (take, ec);
    CHECK (engine->startRecording (take, error));
    CHECK (engine->isRecording());
    runFor (1.6);
    bool done = false;
    RecordResult result;
    engine->stopRecording ([&] (RecordResult r) { result = std::move (r); done = true; });
    for (int i = 0; i < 100 && ! done; ++i) runFor (0.05);
    CHECK (done);
    CHECK (result.error.empty());
    if (! result.error.empty()) std::cerr << "  " << result.error << std::endl;
    CHECK (result.files.size() == 2);
    if (result.files.size() != 2) return;
    const auto a = inspect (result.files[0]), b = inspect (result.files[1]);
    std::cout << "  " << result.files[0].filename().string() << ": " << a.width << "x" << a.height << ", " << a.audioTracks
              << " audio tracks, " << a.seconds << " s; " << result.files[1].filename().string() << ": " << b.width << "x"
              << b.height << ", " << b.audioTracks << " audio tracks, " << b.seconds << " s; dropped " << result.droppedFrames << std::endl;
    CHECK (a.videoTracks == 1 && a.width == 640 && a.height == 360);
    CHECK (a.audioTracks == 2);   // one per source, no mix track (the owner's rule)
    CHECK (b.videoTracks == 1 && b.width == 360 && b.height == 640 && b.audioTracks == 2);   // (the project's sound, in every shot)
    CHECK (a.seconds > 1.2 && a.seconds < 2.5);
    CHECK (result.files[0].extension() == "." + extensionOf (settings.container));
    const auto vcodec = effectiveVideo (settings);
    CHECK (a.videoCodec == (vcodec == VideoCodec::hevc ? kCMVideoCodecType_HEVC
                          : vcodec == VideoCodec::prores422 ? kCMVideoCodecType_AppleProRes422 : kCMVideoCodecType_H264));
    CHECK (a.audioFormat == (effectiveAudio (settings) == wuvi::AudioCodec::pcm24 ? kAudioFormatLinearPCM : kAudioFormatMPEG4AAC));
    // the picture in the file: right way up (bars on top, the counter at the bottom), the turned one too
    const auto top = pixelOfFirstFrame (result.files[0], 0.02, 0.1), blue = pixelOfFirstFrame (result.files[0], 0.98, 0.3);
    CHECK (top[0] > 150 && top[1] > 150 && top[2] > 150);
    CHECK (blue[2] > 150 && blue[0] < 60 && blue[1] < 60);
    // turned a quarter clockwise: the pattern's left (the grey bar) is at the top, its right (blue) at the bottom,
    // its bottom (the counter strip: grey levels) on the left
    const auto tTop = pixelOfFirstFrame (result.files[1], 0.6, 0.03), tBottom = pixelOfFirstFrame (result.files[1], 0.6, 0.97),
               tLeft = pixelOfFirstFrame (result.files[1], 0.02, 0.5);
    CHECK (tTop[0] > 150 && tTop[1] > 150 && tTop[2] > 150);
    CHECK (tBottom[2] > 150 && tBottom[0] < 60 && tBottom[1] < 60);
    CHECK (std::abs (tLeft[0] - tLeft[1]) < 30 && std::abs (tLeft[1] - tLeft[2]) < 30);
    // (nothing for the inactive shot)
    for (const auto& f : result.files) CHECK (f.filename().string().rfind ("Off", 0) != 0);
    CHECK (result.files[0].parent_path().parent_path() == take);   // (two shots: a take folder in the recordings folder)
}

int main (int argc, char** argv)
{
    @autoreleasepool
    {
        // WuviTests --probe-clock <device> ...: a real input's ring clock against what it has written (diagnosis)
        if (argc > 2 && std::string (argv[1]) == "--probe-clock")
        {
            InputStreams streams;
            std::vector<std::pair<std::string, std::shared_ptr<AudioRing>>> rings;
            for (int i = 2; i < argc; ++i)
            {
                std::string error;
                auto r = streams.open (argv[i], 2, 48000, error);
                std::cout << argv[i] << ": " << (r ? "open, rate " + std::to_string (r->rate()) : "can't open: " + error) << std::endl;
                if (r) rings.push_back ({ argv[i], r });
            }
            for (int k = 0; k < 10; ++k)
            {
                runFor (0.5);
                const double now = hostNow();
                for (const auto& [name, r] : rings)
                {
                    const auto w = r->written();
                    const auto at = r->hasClock() ? r->indexAt (now) : -1;
                    std::printf ("  %.1f s  %-24s written %9lld  clock says now = %9lld  (%+.1f ms ahead of written)\n",
                                 (k + 1) * 0.5, name.c_str(), (long long) w, (long long) at, (at - w) * 1000.0 / r->rate());
                }
            }
            return 0;
        }
        fs::path out = argc > 1 ? fs::path (argv[1]) : fs::temp_directory_path() / "WuviTests";
        const auto s = out.string();
        if (s.find ("/Library/CloudStorage/") != std::string::npos || s.find ("/My Drive/") != std::string::npos)
        {
            std::cerr << "refusing to write test output into Google Drive: " << s << std::endl;
            return 2;
        }
        fs::create_directories (out);
        setenv ("WUVI_LOG_DIR", (out / "logs").c_str(), 1);   // (measurement logs: not the user's)
        testGeometry();
        testArrange();
        testLayouts();
        // WuviTests <folder> --layouts: only the layouts (quick, while working on them)
        if (argc > 2 && std::string (argv[2]) == "--layouts")
        {
            testSourcePictures (out);
            std::cout << checks - failures << " of " << checks << " checks passed (layouts only)" << std::endl;
            return failures == 0 ? 0 : 1;
        }
        // --measure: only Measure's refusals and measurements
        if (argc > 2 && std::string (argv[2]) == "--measure")
        {
            setenv ("WUVI_LOG_DIR", (out / "logs").c_str(), 1);
            testMeasureRefused();
            testPictureDelay (80);
            std::cout << checks - failures << " of " << checks << " checks passed (Measure only)" << std::endl;
            return failures == 0 ? 0 : 1;
        }
        // --mono: only the mono sources in the files
        if (argc > 2 && std::string (argv[2]) == "--mono")
        {
            testMonoOnBothSides (out);
            std::cout << checks - failures << " of " << checks << " checks passed (mono only)" << std::endl;
            return failures == 0 ? 0 : 1;
        }
        testRates();
        testIds();
        testWindows();
        testProjectFile (out);
        testNaming();
        testLook();
        testMatch();
        testEvenOut();
        testAlign();
        testPictureStop();
        {
            // the monitor opens the default output and runs (with nothing to play: silent)
            Monitor m;
            std::string error;
            const bool started = m.start ({}, error);
            if (! started) std::cout << "  (no audio output here: " << error << ")" << std::endl;
            else
            {
                m.setInputs ({}, 1.0f);
                runFor (0.3);
                CHECK (m.running() && m.takePeak() == 0.0f);
                m.stop();
                CHECK (! m.running());
            }
        }
        testSync (out, 80);
        testSync (out, 0);
        testDiscoTiming (out);
        testMeasureRefused();
        testPictureDelay (80);
        testPictureDelay (0);
        testJitterCamera (out);
        testCameraChain (out);
        testLearnDuringTake (out);
        testSynthAlignment();
        testMixdown (out);
        testSharpening (out);
        testOneSide();
        testChannels();
        testPluginSlot();
        testChannelsInFiles (out);
        testMonoOnBothSides (out);
        testStreaming();
        testScreenshot (out);
        testSourcePictures (out);
        testMatchHeld();
        testLookCamerasOnly (out);
        testText (out);
        testAlignment (out, true);
        testAlignment (out, false);
        testEngine (out, { Container::mov, VideoCodec::h264, wuvi::AudioCodec::pcm24 }, "mov-h264-pcm");
        testEngine (out, { Container::mp4, VideoCodec::hevc, wuvi::AudioCodec::pcm24 }, "mp4-hevc-aac");
        testEngine (out, { Container::mov, VideoCodec::prores422, wuvi::AudioCodec::aac }, "mov-prores-aac");
        std::cout << (failures == 0 ? "All " : "") << checks - failures << " of " << checks << " checks passed" << std::endl;
        if (lenientTiming) std::cout << "(timing checks not counted on this machine; " << timingMisses << " missed)" << std::endl;
        return failures == 0 ? 0 : 1;
    }
}
