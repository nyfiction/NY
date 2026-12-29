// Wuvi (by NY): a video + audio recorder made of shots. Every active shot records its own file at the same time.
//
// Besides the app, a snapshot mode for checking the window without a screen or any permission:
//   Wuvi --snapshot <png> [--size WxH] [--gallery] [--layer] [--source-dialog] [--video-dialog] [--shot-dialog] [--recording] [--portrait] [--arrange N] [--two-cameras] [--layout <id>[,<id>...]] [--fill] [--screen-dialog] [--system-dialog] [--input-dialog] [--mix] [--text] [--edit-text] [--text-bg] [--colour-picker] [--look <preset>] [--match] [--beat disco|jazz] [--samples <folder>] [--big-mixer] [--no-sharpen] [--stream-dialog] [--stream-live <rtmp url> [--stream-stop]] [--quit ask|confirm|force]
// builds a demo project from generated sources (test patterns, test tones), waits for the pictures, saves the window
// as a PNG and quits. Never into Google Drive.
#include "Core/Geometry.h"
#include "Core/ProjectFile.h"
#include "Engine/Keychain.h"
#include "Kit/FileDialogs.h"
#include "Kit/Window.h"
#include "UI/MainComponent.h"
#include "UI/BigMixer.h"
#include "Core/Arrange.h"
#include "UI/MacWindow.h"
#include "Engine/Capture.h"
#include <chrono>
#include <thread>
#include <eacp/Core/App/App.h>
#include <eacp/Core/App/AppEnvironment.h>
#include "Core/Json.h"
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <iostream>

namespace wuvi
{
namespace fs = std::filesystem;

namespace
{
fs::path supportFolder()
{
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "/tmp") / "Library" / "Application Support" / "Wuvi";
}

// What Wuvi reopens with (State.json next to the default project): the project file last open, the shot shown, shot
// or gallery view, the window's place. Written on every change of these and when quitting.
struct LastState
{
    fs::path project;
    std::string shot, window;
    bool gallery = false;
};

LastState readState()
{
    LastState s;
    std::ifstream in (supportFolder() / "State.json");
    if (! in) return s;
    std::stringstream text;
    text << in.rdbuf();
    json::Value v;
    std::string error;
    if (! json::read (text.str(), v, error)) return s;
    s.project = v["project"].str();
    s.shot = v["shot"].str();
    s.window = v["window"].str();
    s.gallery = v["gallery"].flag();
    return s;
}

void writeState (const LastState& s)
{
    std::error_code ec;
    fs::create_directories (supportFolder(), ec);
    const auto path = supportFolder() / "State.json", temp = supportFolder() / "State.json.saving";
    {
        std::ofstream out (temp);
        if (! out) return;
        out << json::write (json::Object { { "project", s.project.string() }, { "shot", s.shot },
                                           { "gallery", s.gallery }, { "window", s.window } });
    }
    fs::rename (temp, path, ec);
}

// The snapshot's demo: three active shots and one inactive, made of test patterns and tones. With `samples` (a folder,
// Wuvi/docs/samples), the pictures are its sample pictures instead of the bars: "Robot Piano.jpg" stands in for the
// screen, "Synth Screen Sample.jpg" for a window and "Robot Piano Closeup.jpg" for the camera (all 16:9).
Project demoProject (const fs::path& samples = {})
{
    Project p;
    auto pattern = [&p] (const std::string& name, int w, int h)
    {
        VideoSource v;
        v.id = p.newId ('v');
        v.name = name;
        v.kind = VideoKind::testPattern;
        v.device = std::to_string (w) + "x" + std::to_string (h);
        v.nativeW = w;
        v.nativeH = h;
        return v;
    };
    // a sample picture (as a screen or a camera) if there's one, else the bars at w x h
    auto picture = [&] (const std::string& name, const char* file, bool camera, int w, int h)
    {
        auto v = pattern (name, w, h);
        if (! samples.empty() && fs::exists (samples / file))
        {
            v.device = std::string ("picture:") + (camera ? "camera|" : "screen|") + (samples / file).string();
            v.nativeW = 1920;
            v.nativeH = 1080;
        }
        return v;
    };
    const bool withSamples = ! samples.empty();
    auto tone = [&p] (const std::string& name, int channels, const std::string& hz)
    {
        AudioSource a;
        a.id = p.newId ('a');
        a.name = name;
        a.kind = AudioKind::testTone;
        a.device = hz;
        a.channels = channels;
        return a;
    };
    {
        auto& s = p.addShot ("Screen + cam", 1920, 1080);
        auto d = picture ("Display 1", "Robot Piano.jpg", false, 2560, 1440);
        geometry::fit (d, s.width, s.height);
        auto c = picture ("Camera 1", "Robot Piano Closeup.jpg", true, 1280, 720);
        geometry::place (c, s, false);
        s.video = { d, c };
        if (withSamples)
        {
            // the synth as a second, small picture (a window), both small ones lined up in the corners
            s.video.push_back (picture ("Window: Synth", "Synth Screen Sample.jpg", false, 1920, 1080));
            arrange::apply (s, 0);
            // the owner's choice (2026-12-14): the close-up on the left, the synth on the right
            VideoSource* cam = nullptr; VideoSource* win = nullptr;
            for (auto& v : s.video)
            {
                if (v.name == "Camera 1") cam = &v;
                if (v.name == "Window: Synth") win = &v;
            }
            if (cam != nullptr && win != nullptr && cam->layer.x > win->layer.x)
            {
                const double camX = win->layer.x, winX = cam->layer.x + cam->layer.w - win->layer.w;
                cam->layer.x = camX;
                win->layer.x = winX;
            }
        }
        auto mic = tone ("Mic", 1, "440");
        auto sys = tone ("System", 2, "660");
        sys.gainDb = -6;
        auto app = tone ("App", 2, "880");
        app.gainDb = -9;
        p.audio = { mic, sys, app };
    }
    {
        auto& s = p.addShot ("Camera close-up", 1080, 1920);
        auto c = picture ("Camera 2", "Robot Piano Closeup.jpg", true, 1920, 1080);
        if (withSamples) geometry::fill (c, s.width, s.height);   // a phone-style close-up: the picture cropped to fill
        else
        {
            geometry::setRotation (c, 90);
            geometry::fit (c, s.width, s.height);
        }
        s.video = { c };
    }
    {
        auto& s = p.addShot ("Slides only", 1920, 1080);
        auto w = withSamples ? picture ("Window: Synth", "Synth Screen Sample.jpg", false, 1920, 1080)
                             : pattern ("Window: Slides", 1920, 1080);
        if (withSamples) s.name = "Synth only";
        geometry::fit (w, s.width, s.height);
        s.video = { w };
    }
    {
        auto& s = p.addShot ("Overhead desk", 3840, 2160);
        s.active = false;
        auto c = picture ("Camera 3", "Robot Piano.jpg", true, 3840, 2160);
        geometry::fit (c, s.width, s.height);
        s.video = { c };
    }
    return p;
}
} // namespace

struct WuviApp
{
    ui::Commands commands;
    std::unique_ptr<MainComponent> main;
    std::unique_ptr<ui::Window> window;
    std::unique_ptr<VideoCapture> probe;   // (--probe-window)
    std::vector<std::string> args;
    std::function<void()> tryLog;          // (--try-window)
    struct TryTimer : ui::Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } };
    std::unique_ptr<TryTimer> tryTimer;

    WuviApp()
    {
        for (const auto& a : eacp::Apps::commandLineArgs()) args.push_back (a);
        // Wuvi --probe-window <window id> <seconds> <out file>: a diagnosis (2026-12-13, a covered window's capture
        // froze): captures that window and writes, every second, how many new pictures came
        if (args.size() >= 5 && args[1] == "--probe-window")
        {
            probe = screen::makeVideo (VideoKind::window, args[2], 30, false);
            const double seconds = std::atof (args[3].c_str());
            const std::string out = args[4];
            std::thread ([this, seconds, out]
            {
                std::ofstream f (out);
                f << "problem: " << probe->problem() << std::endl;
                double last = -1;
                int n = 0;
                const auto start = std::chrono::steady_clock::now();
                int second = 0;
                while (std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() < seconds)
                {
                    const auto fr = probe->latest();
                    if (fr && fr.time != last) { last = fr.time; ++n; }
                    const int now = (int) std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
                    if (now != second) { f << second << " s: " << n << " new pictures" << std::endl; n = 0; second = now; }
                    std::this_thread::sleep_for (std::chrono::milliseconds (5));
                }
                f.close();
                ui::callAfter (0, [] { eacp::Apps::quit (0); });
            }).detach();
            return;
        }
        if (args.size() >= 3 && args[1] == "--snapshot")
        {
            runSnapshot();
            return;
        }
        // the project last open (if it's still there), else the default one
        const auto last = readState();
        std::error_code ec;
        const bool lastThere = ! last.project.empty() && fs::exists (last.project, ec);
        // --demo-window [<rtmp url> [youtube|twitch <channel>]]: the window with the demo project (nothing of the user's
        // read or kept), streaming to a test server, with that channel's chat: to try the chat by hand
        demoWindow = has ("--demo-window");
        if (demoWindow)
        {
            ChatWeb::onlySay = Credits::onlySay = true;
            keychain::useMemoryOnly();
            StreamDialog::forChecks = true;
            main = std::make_unique<MainComponent> (commands, fs::path(), false);
            {
                // --try-window "<name as in the menu>" <log>: the first shot also shows that window (found by its name,
                // as a source from before 0.6.2), and every second the log says which window it has and how it fares
                auto demo = demoProject();
                if (const auto w = value ("--try-window"); ! w.empty())
                {
                    VideoSource v;
                    v.id = demo.newId ('v');
                    v.kind = VideoKind::window;
                    v.name = "Tried window";
                    v.device = "closed";
                    v.deviceName = w;
                    v.nativeW = 1200; v.nativeH = 800;
                    v.layer = { 0, 0, 960, 640 };
                    demo.shots.front().video.push_back (v);
                    const auto at = std::find (args.begin(), args.end(), "--try-window") - args.begin();
                    const fs::path log = args.size() > (size_t) at + 2 ? fs::path (args[(size_t) at + 2]) : fs::path();
                    tryLog = [this, id = v.id, log]
                    {
                        const auto* shot = main->currentShot();
                        const auto* src = shot != nullptr ? const_cast<Shot*> (shot)->findVideo (id) : nullptr;
                        if (src == nullptr || log.empty()) return;
                        std::ofstream f (log, std::ios::app);
                        f << "window " << src->device << " | app " << src->windowApp << " | " << src->windowW << "x" << src->windowH
                          << " | no new picture for " << (int) main->engine().secondsWithoutPicture (id) << " s | "
                          << main->engine().problem (id) << std::endl;
                    };
                    tryTimer = std::make_unique<TryTimer>();
                    tryTimer->f = [this] { if (tryLog) tryLog(); };
                    tryTimer->startTimer (1000);
                }
                main->setProject (demo, {});
            }
            StreamDialog::checkServer = value ("--demo-window");
            std::error_code gone;
            fs::remove (fs::temp_directory_path() / "wuvi-check-streams.json", gone);
            // (with a channel: streams by itself; else from the Stream dialog, as the user does)
            if (const auto url = value ("--demo-window"); ! url.empty() && args.back() != url)
                ui::callAfter (1500, [this, url]
                {
                    streaming::Preset p;
                    const auto at = std::find (args.begin(), args.end(), url) - args.begin();
                    p.server = url;
                    if (args.size() > (size_t) at + 1) p.service = streaming::serviceFrom (args[(size_t) at + 1]);
                    if (args.size() > (size_t) at + 2) p.channel = args[(size_t) at + 2];
                    std::string error;
                    if (! main->startStream (p, "test", error)) std::cout << error << std::endl;
                });
        }
        else
        main = std::make_unique<MainComponent> (commands, lastThere ? last.project : supportFolder() / "Project.wuvi", true);
        if (! demoWindow && ! last.project.empty() && ! lastThere)
            main->message ("The last project (" + last.project.filename().string() + ") isn't there any more: "
                           "the default project was opened");
        if (! demoWindow) main->restoreView (last.shot, last.gallery);
        commands.setTarget (main.get());
        ui::WindowSpec spec;
        spec.title = "Wuvi";
        spec.width = 1440;
        spec.height = 940;
        spec.minWidth = 1100;
        spec.minHeight = 700;
        spec.resizable = true;
        spec.primary = true;
        spec.background = colours::window;
        window = std::make_unique<ui::Window> (*main, spec);
        window->centre();
        if (! last.window.empty()) window->restoreState (last.window);
        main->attachNativeView (window->native().getContentViewHandle());   // (the text editor goes in it)
        letWindowsBelowKeepDrawing (window->native().getHandle());          // (what's under Wuvi keeps drawing)
        window->setTitle (main->windowTitle());
        main->onTitleChanged = [this] { window->setTitle (main->windowTitle()); installMenus(); };
        main->onStateChanged = [this] { keepState(); };
        // quitting: never in the middle of a recording or a stream without asking (the owner, 2026-12-18). Cmd-Q, the
        // app menu and the Dock come through the quit handler, the close button through onClose
        main->onNeedsWindow = [this] { window->toFront(); };
        main->onQuit = [this] { keepState(); main->saveNow(); eacp::Apps::quit(); };
        eacp::Apps::setQuitHandler ([this] { return main == nullptr || main->mayQuit(); });
        window->onClose = [this] { if (main->mayQuit()) main->onQuit(); };
        window->onUnhandledKey = [this] (const ui::Key& k) { return main->keyPressed (k); };   // (its number keys, then the commands)
        installMenus();
        window->setVisible (true);
        ui::onOpenDocuments ([this] (std::vector<fs::path> files)
        {
            for (const auto& f : files)
                if (f.extension() == ".wuvi") { main->openProject (f); break; }
        });
    }

    ~WuviApp()
    {
        eacp::Apps::setQuitHandler ({});
        if (main != nullptr) main->finishForced();   // (a logout doesn't ask: the take is completed)
        if (main != nullptr && window != nullptr) { keepState(); main->saveNow(); }
        window.reset();
        main.reset();
    }

    void keepState()
    {
        if (main == nullptr || window == nullptr || demoWindow) return;
        writeState ({ main->projectFile(), main->shownShot(), window->stateString(), main->galleryShown() });
    }

    bool demoWindow = false;

    void installMenus()
    {
        std::vector<ui::Menu> bar;
        ui::Menu file (commands, "File");
        file.add (cmd::newProject); file.add (cmd::open); file.add (cmd::saveAs);
        file.addSeparator();
        file.add (cmd::newShot);
        bar.push_back (std::move (file));
        ui::Menu record (commands, "Record");
        record.add (cmd::record); record.add (cmd::revealTakes);
        bar.push_back (std::move (record));
        ui::Menu view (commands, "View");
        view.add (cmd::shotView); view.add (cmd::gallery);
        bar.push_back (std::move (view));
        ui::setMenuBar ("Wuvi", bar, *window);
    }

    std::string value (const std::string& key) const
    {
        for (size_t i = 0; i + 1 < args.size(); ++i) if (args[i] == key) return args[i + 1];
        return {};
    }
    bool has (const std::string& key) const { return std::find (args.begin(), args.end(), key) != args.end(); }

    void finish (int code)
    {
        eacp::Apps::setReturnValue (code);
        eacp::Apps::quit (code);
    }

    void runSnapshot()
    {
        const fs::path png = args[2];
        const auto s = png.string();
        if (! png.is_absolute() || s.find ("/Library/CloudStorage/") != std::string::npos || s.find ("/My Drive/") != std::string::npos)
        {
            std::cerr << "snapshots need an absolute path outside Google Drive" << std::endl;
            finish (2);
            return;
        }
        std::error_code ec;
        fs::create_directories (png.parent_path(), ec);
        keychain::useMemoryOnly();   // (never the user's stream keys or presets: macOS asked them at every check)
        StreamDialog::forChecks = true;
        main = std::make_unique<MainComponent> (commands, fs::path(), false);
        commands.setTarget (main.get());
        float w = 1440, h = 940;
        if (const auto size = value ("--size"); ! size.empty())
        {
            const auto x = size.find ('x');
            w = std::stof (size.substr (0, x));
            h = std::stof (size.substr (x + 1));
        }
        main->setSize (w, h);
        {
            // --portrait: the first shot vertical; --arrange N: its Auto Arrange layout N (from 1)
            auto demo = demoProject (value ("--samples"));
            auto& first = demo.shots.front();
            if (has ("--portrait")) std::swap (first.width, first.height);
            if (has ("--mix")) demo.settings.mixdown = true;
            // --look <preset>: the first shot's camera look on (its thumbnails in the Look panel)
            auto& cl = demo.settings.cameraLook;   // (global: every shot)
            if (const auto l = value ("--look"); ! l.empty()) { cl.lookOn = true; cl.look = l; }
            if (has ("--match")) cl.matchOn = true;   // (Match: needs two cameras)
            if (has ("--mute-camera")) first.video.back().layer.visible = false;   // (with no --samples: one camera of two left)
            if (const auto b = value ("--beat"); ! b.empty()) cl.beat = b;   // (disco / jazz)
            // --tones h,m,s,b: the tone knobs (highlights, midtones, shadows, blacks), the curve shown over the looks
            if (const auto t = value ("--tones"); ! t.empty())
                std::sscanf (t.c_str(), "%lf,%lf,%lf,%lf", &cl.lookHighlights, &cl.lookMidtones, &cl.lookShadows, &cl.lookBlacks);
            if (has ("--text") || has ("--edit-text"))
            {
                // a title on the first shot, at its natural size, in the lower middle (Auto Arrange's place)
                VideoSource t;
                t.id = demo.newId ('v');
                t.kind = VideoKind::text;
                t.name = "Text 1";
                t.richText = defaultTitleRtf();
                t.font = defaultTitleFont();
                if (has ("--text-bg")) t.textBackground = "#111111";
                first.video.push_back (t);
            }
            if (has ("--screen-dialog"))
            {
                // the first layer as an app capture (not running here: its dialog shows the Desktop / App / Window menu)
                first.video.front().kind = VideoKind::app;
                first.video.front().device = "com.example.none";
                first.video.front().deviceName = first.video.front().name = "Some App";
            }
            if (const auto n = value ("--arrange"); ! n.empty()) arrange::apply (first, std::atoi (n.c_str()) - 1);
            else if (has ("--portrait")) arrange::apply (first, 0);
            // --two-cameras: a second camera on the first shot (with --samples)
            if (has ("--two-cameras") && first.video.size() > 2)
            {
                auto c = first.video[1];
                for (const auto& v : first.video) if (arrange::isCamera (v)) c = v;
                c.id = demo.newId ('v');
                c.name = "Camera 2";
                c.device = "picture:camera|" + (fs::path (value ("--samples")) / "Robot Piano.jpg").string();
                for (auto& v : first.video) if (! arrange::isCamera (v) && v.name != "Window: Synth") v.layer.visible = false;
                first.video.push_back (c);
                arrange::use (first, "cameraBig");
            }
            main->setProject (demo, {});
            if (has ("--fill")) main->setFill (true);   // (the layouts: Fill)
            // --layout <id>[,<id>...]: those layouts pressed, one after the other (twice the same: a swap)
            for (std::stringstream list (value ("--layout")); list.good();)
            {
                std::string id;
                std::getline (list, id, ',');
                if (! id.empty()) main->pressLayout (id);
            }
            if (has ("--tones")) main->showToneCurve();
            if (has ("--text") || has ("--edit-text"))
                if (auto* shot = main->currentShot(); shot != nullptr && ! shot->video.empty() && shot->video.back().kind == VideoKind::text)
                {
                    auto& t = shot->video.back();
                    const auto [w, h] = main->textSize (t);
                    t.nativeW = w; t.nativeH = h;
                    t.layer = { (shot->width - w) / 2.0, shot->height - 70.0 - h, (double) w, (double) h };
                    main->changed (true);
                }
        }
        if (has ("--gallery")) main->showGallery (true);
        if (has ("--recording"))
        {
            // a real recording of the demo into a temporary folder (the REC look; the files are removed after)
            main->project().settings.folder = (png.parent_path() / "snapshot-takes").string();
            main->toggleRecord();
        }
        ui::callAfter (900, [this, png]
        {
            main->pumpPreviews();
            auto* shot = main->currentShot();
            if (has ("--layer") && shot != nullptr && shot->video.size() > 1) main->openLayerDialog (shot->video[1].id);
            if (has ("--source-dialog") && shot != nullptr && ! main->project().audio.empty()) main->editSource (main->project().audio.front().id);
            if (has ("--video-dialog") && shot != nullptr && shot->video.size() > 1) main->editSource (shot->video[1].id);
            if (has ("--shot-dialog")) main->shotDialog ({});
            if (has ("--stream-dialog")) main->openStreamDialog();
            if (has ("--credits")) main->showCredits();
            if (has ("--try-credits") && ! main->tryCredits()) std::cerr << "FAILED: the credits" << std::endl;
            // --stream-live <url>: streams to a test server from the open dialog (which then goes by itself), pictured
            // 3 s later; --stream-stop: the Stream button pressed once more first
            if (const auto url = value ("--stream-live"); ! url.empty())
            {
                main->openStreamDialog();
                streaming::Preset p;
                p.service = streaming::Service::other;
                p.server = url;
                std::string error;
                const bool began = main->startStream (p, "test", error);
                std::cout << "stream: " << (began ? "started" : error) << ", dialog " << (main->streamDialogShown() ? "shown" : "gone") << std::endl;
                if (has ("--stream-stop")) ui::callAfter (2500, [this] { main->pressStream(); });
            }
            // --quit (with --recording and / or --stream-live): a quit request, as Cmd-Q makes it. ask: pictured; confirm:
            // pictured, then its button pressed; force: a quit that can't be asked (a logout)
            if (const auto how = value ("--quit"); ! how.empty())
            {
                eacp::Apps::setQuitHandler ([this] { return main->mayQuit(); });
                main->onQuit = [this] { std::cout << "quit: after stopping, recording " << main->recording() << std::endl; finish (0); };
                if (how != "force") ui::callAfter (value ("--stream-live").empty() ? 100 : 2500, [] { eacp::Apps::requestQuit(); });
            }
            // --no-sharpen: every picture's sharpening off (to compare)
            if (has ("--no-sharpen"))
            {
                for (auto& sh : main->project().shots) for (auto& v : sh.video) v.sharpness = 0;
                main->changed (true);
            }
            if (has ("--edit-text") && shot != nullptr && ! shot->video.empty())
            {
                main->keepWritingOnResize = true;
                main->editText (shot->video.back().id);
                if (has ("--colour-picker")) main->showColourPicker (true);
            }
            if (has ("--screen-dialog") && shot != nullptr) main->editSource (shot->video.front().id);
            // --system-dialog: the second audio source as the Mac's sound; --input-dialog: the first as the input with the most channels
            auto& sounds = main->project().audio;
            if (has ("--system-dialog") && sounds.size() > 1)
            {
                sounds[1].kind = AudioKind::system;
                sounds[1].name = "System audio";
                main->editSource (sounds[1].id);
            }
            if (has ("--input-dialog") && ! sounds.empty())
            {
                auto& a = sounds[0];
                a.kind = AudioKind::input;
                // the input with the most channels (to show the channel menu)
                size_t most = 0;
                for (const auto& d : main->engine().audioInputs())
                    if (d.channels.size() > most) { most = d.channels.size(); a.device = d.name; }
                a.deviceName = a.device;
                a.channels = 2;
                a.firstChannel = 0;
                main->editSource (a.id);
            }
            ui::callAfter (value ("--stream-live").empty() ? 300 : 3500, [this, png]
            {
                if (! value ("--stream-live").empty())
                    std::cout << "stream: state " << (int) main->engine().streamStatus().state << ", dialog " << (main->streamDialogShown() ? "shown" : "gone") << std::endl;
                main->pumpPreviews();
                main->resized();
                bool ok = false;
                if (has ("--big-mixer"))
                {
                    // the big mixer (0.3.0): the first two channels chosen, the first with its EQ and compressor, the Master's
                    // limiter on
                    auto& pr = main->project();
                    if (! pr.audio.empty())
                    {
                        auto& st = pr.audio[0].strip;
                        st.eqOn = st.hpfOn = true;
                        st.bands[0] = { -3, 250, 1.2 };
                        st.bands[2] = { 2.5, 3000, 1 };
                        st.high = { 2, 10000, 0.71 };
                        st.compOn = true;
                    }
                    pr.master.strip.limitOn = true;
                    main->changed (true);
                    BigMixer big (*main);
                    big.setSize (1400, 860);
                    if (pr.audio.size() > 1) { big.choose (pr.audio[0].id); }
                    big.meters();   // (its sound: the waveform, the spectrum)
                    ok = ui::snapshot (big, png, 2.0f);
                }
                else ok = ui::snapshot (*main, png, 2.0f);
                std::cout << (ok ? "wrote " : "failed: ") << png.string() << std::endl;
                if (const auto how = value ("--quit"); ! how.empty())
                {
                    std::cout << "quit: question " << (main->quitQuestion().isVisible() ? "shown" : "not shown") << ", recording " << main->recording() << std::endl;
                    if (how == "confirm") { main->quitQuestion().press(); return; }
                    if (how == "force") { finish (0); return; }
                }
                if (main->recording())
                {
                    main->toggleRecord();
                    ui::callAfter (1500, [this, ok, png]
                    {
                        std::error_code e;
                        fs::remove_all (png.parent_path() / "snapshot-takes", e);
                        finish (ok ? 0 : 1);
                    });
                    return;
                }
                finish (ok ? 0 : 1);
            });
        });
    }
};
} // namespace wuvi

int main (int argc, char* argv[])
{
    return eacp::Apps::run<wuvi::WuviApp> (argc, argv);
}
