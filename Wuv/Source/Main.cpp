// Wuv (by NY): an audio file editor in the spirit of Sound Forge and ocenaudio. Each file opens in its own tab.
// 0.45.0: no JUCE - the window is on Wuv's UI kit (Source/UI/Kit, on eacp), the app is an eacp app.
//
// Besides the normal app, a command-line mode (for checking the app without a screen, as Chop does):
//   Wuv --snapshot <png> [options] <audio files...>   opens the files, does what the options say, saves a picture
//       of the window and quits. Options: --size <w>x<h>, --select <from s> <to s>, --cursor <s>, --tab <n>,
//       --do <command> (repeatable: selectAll, zoomSel, zoomFit, zoomIn, fadeIn, fadeOut, reverse, cut, crop,
//       silence, undo, redo, toMono, swap, left, right, samples, copy, paste, pasteNew, captureNoise),
//       --effect <name> [--settings "0=1000,3=6"]: also "<png>-effect.png", that effect's dialog; --preset <name>: with that preset; --apply: applies it,
//       --ranges "1-2,4-5.5" (more ranges besides --select, as Cmd-drag), --markers "1.5:Intro,10+4.5:Chorus" (seconds; +length = a region), --markerlist: also "<png>-markers.png",
//       --do addMarker / addRegion / nextMarker / prevMarker / clearMarkers,
//       --analysis: also "<png>-spectrum.png" and "<png>-loudness.png"; --do viewSpectrogram / viewSplit / viewWaveform,
//       --setting key=value (repeatable, before anything opens), --do applyToolbarChain,
//       --release-shot: no audio device names (the GitHub screenshot, Tools/build.sh),
//       --save-choice "mp3,48000,192" / --bar-save <file>: the bottom bar's Save settings, and a save with them,
//       --saveas <file>: saves the tab there (by its extension: .wav / .aif / .flac, 24-bit; never into Google Drive),
//       --chain "<name>": also "<png>-chain.png", the Effect Chain window with that chain (with --apply: applied;
//       with --analyse: after its Room Tone Analysis' Analyse button, the report printed),
//       --stretch <0 = time stretch, 1 = change speed> <new length %>, --about: the About card over the window (--about-links: and clicks on its links, addresses printed),
//       --solo L|R (the meters' Solo key, 1.2.0), --two-mic-question ("<png>-twomic.png"), --breath-notice (the first-Apply notice of Breath Reduction), --toolbar-breath (its button: shown? on?),
//       --progress: also "<png>-progress.png", the progress window shown while an effect or chain applies
//   Settings in snapshot mode go to a scratch file next to the PNG, never the owner's.
#include "Core/DevPaths.h"
#include "Core/Platform.h"
#include "Core/Settings.h"
#include "Core/Text.h"
#include "UI/MainComponent.h"
#include "UI/Dialogs.h"
#include "UI/SaveFolder.h"
#include "UI/RecordWindow.h"
#include "UI/BatchWindow.h"
#include "Core/PluginSkipList.h"
#include "UI/Kit/FileDialogs.h"
#include <eacp/Core/App/App.h>
#include <eacp/Core/App/AppEnvironment.h>
#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>

namespace wuv
{
namespace fs = std::filesystem;

namespace
{
double number (const std::string& s)
{
    std::istringstream in (s);
    in.imbue (std::locale::classic());
    double v = 0;
    in >> v;
    return v;
}
std::string unquoted (std::string s)
{
    if (s.size() >= 2 && (s.front() == '"' || s.front() == '\'') && s.back() == s.front()) s = s.substr (1, s.size() - 2);
    return s;
}
std::string before (const std::string& s, char c) { const auto at = s.find (c); return at == std::string::npos ? s : s.substr (0, at); }
std::string after (const std::string& s, char c) { const auto at = s.find (c); return at == std::string::npos ? std::string() : s.substr (at + 1); }
bool savePng (const eacp::Graphics::Image& image, const fs::path& f)
{
    if (! image.isValid()) return false;
    std::error_code ec;
    fs::remove (f, ec);
    image.save (eacp::FilePath (f.string()));
    return fs::exists (f, ec);
}
} // namespace

struct WuvApp
{
    ui::Commands commands;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<MainComponent> main;
    std::unique_ptr<ui::Window> window;
    std::unique_ptr<RecordWindow> snapshotRecord;
    std::unique_ptr<BatchWindow> snapshotBatch;
    std::unique_ptr<UserPresets> snapshotPresets;
    std::vector<std::string> args;
    bool quitting = false;

    WuvApp()
    {
        for (const auto& a : eacp::Apps::commandLineArgs()) args.push_back (a);
        ui::loadMetal (platform::resourceFolder());
        if (args.size() >= 3 && args[1] == "--snapshot")
        {
            runSnapshot();
            return;
        }
        settings = std::make_unique<Settings> (Settings::defaultFile());
        main = std::make_unique<MainComponent> (commands, *settings);
        commands.setTarget (main.get());
        ui::WindowSpec spec;
        spec.title = "Wuv";
        spec.width = 1400; spec.height = 880;
        spec.minWidth = main->minimumWidth(); spec.minHeight = 600;   // (1.0.21: one toolbar row, always)
        spec.resizable = true;
        spec.primary = true;
        spec.background = colours::chrome;
        window = std::make_unique<ui::Window> (*main, spec);
        window->centre();
        if (const auto saved = settings->getValue ("window"); ! saved.empty()) window->restoreState (saved);
        main->onTitleChanged = [this] { window->setTitle (main->windowTitle()); };
        main->onMenusChanged = [this] { installMenus(); };
        window->onClose = [this] { requestQuit(); };
        installMenus();
        window->setVisible (true);
        main->grabKeyboardFocus();
        // the quit menu item, Cmd-Q, logging out: ask about unsaved files first
        eacp::Apps::setQuitHandler ([this]
        {
            if (quitting) return true;
            requestQuit();
            return false;
        });
        ui::onOpenDocuments ([this] (std::vector<fs::path> files) { if (main != nullptr) main->openFiles (files); });
        openFromCommandLine();
    }

    ~WuvApp()
    {
        if (window != nullptr && settings != nullptr) settings->setValue ("window", window->stateString());
        window.reset();
        main.reset();
    }

    void installMenus()
    {
        if (main != nullptr && window != nullptr) ui::setMenuBar ("Wuv", main->menus(), *window, [m = main.get()] { m->showAbout(); });
    }

    void requestQuit()
    {
        if (main->isWorking()) return;   // (1.0.2: a render under way: its window is up; quit when it's done)
        main->closeAll ([this] (bool ok)
        {
            if (! ok) { window->setVisible (true); return; }   // cancelled: Wuv stays open
            settings->setValue ("window", window->stateString());
            quitting = true;
            eacp::Apps::quit();
        });
    }

    void openFromCommandLine()
    {
        std::vector<fs::path> files;
        for (size_t i = 1; i < args.size(); ++i)
        {
            const fs::path f (unquoted (args[i]));
            std::error_code ec;
            if (! args[i].empty() && args[i][0] != '-' && f.is_absolute() && fs::is_regular_file (f, ec)) files.push_back (f);
        }
        if (! files.empty()) main->openFiles (files);
    }

    // ------------------------------------------------------------------------------------------------ --snapshot
    std::string value (const char* key, int offset = 1) const
    {
        for (size_t k = 0; k < args.size(); ++k)
            if (args[k] == key) return k + (size_t) offset < args.size() ? unquoted (args[k + (size_t) offset]) : std::string();
        return {};
    }
    bool has (const char* key) const { return std::find (args.begin(), args.end(), key) != args.end(); }

    void finish (int code)
    {
        eacp::Apps::setReturnValue (code);
        quitting = true;
        eacp::Apps::quit (code);
    }

    void runSnapshot()
    {
        // a bare or relative name goes to <build folder>/snaps; never into Google Drive (Core/DevPaths.h)
        const fs::path png = devOutputFile (unquoted (args[2]), "snaps");
        if (! temporaryOutputAllowed (png, "snapshots")) { finish (2); return; }
        std::error_code ec;
        fs::create_directories (png.parent_path(), ec);
        const auto sibling = [png] (const std::string& suffix) { return png.parent_path() / (png.stem().string() + suffix); };
        settings = std::make_unique<Settings> (sibling (".settings"));
        // --setting key=value (repeatable): a setting as if the owner had chosen it (e.g. toolbarChain=..., fadeInCurve=1)
        for (size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i] == "--setting")
            {
                const auto kv = unquoted (args[i + 1]);
                settings->setValue (before (kv, '='), after (kv, '='));
            }
        setUserSkipListFile (sibling ("-skiplist.txt"));   // never the owner's
        main = std::make_unique<MainComponent> (commands, *settings);
        auto& m = *main;
        m.synchronousWork = true;   // (1.0.2: effects render on the spot, so the picture shows the result)
        commands.setTarget (&m);
        float w = 1400, h = 860;
        if (const auto size = value ("--size"); ! size.empty())
        {
            w = (float) number (before (size, 'x'));
            h = (float) number (after (size, 'x'));
        }
        m.setSize (w, h);
        std::vector<fs::path> files;
        static const std::vector<std::string> withValue { "--size", "--cursor", "--tab", "--do", "--effect", "--settings", "--preset", "--chain",
            "--markers", "--ranges", "--saveas", "--save-choice", "--bar-save", "--record-device", "--record-channels", "--record-rate", "--record-bits", "--record-seconds",
            "--batch-run", "--setting", "--record-detect", "--record-then", "--record-warning", "--record-room", "--meters", "--save-name", "--play-check" };
        for (size_t i = 3; i < args.size(); ++i)
        {
            if (text::startsWith (args[i], "--"))
            {
                const auto& k = args[i];
                i += k == "--select" ? 2 : std::find (withValue.begin(), withValue.end(), k) != withValue.end() ? 1 : 0;
                if (k == "--stretch") i += 2;
                continue;
            }
            files.emplace_back (unquoted (args[i]));
        }
        m.openFiles (files);
        // --meters "Lpeak,Lrms,Lhold,Rpeak,Rrms,Rhold" (dB): the level meters as if that were playing (a hold >= 0 = clipped)
        if (const auto v = text::split (value ("--meters"), ','); v.size() == 6)
        {
            const float l[3] = { (float) number (v[0]), (float) number (v[1]), (float) number (v[2]) };
            const float r[3] = { (float) number (v[3]), (float) number (v[4]), (float) number (v[5]) };
            m.levelMeters().showLevels (l, r);
        }
        if (! value ("--tab").empty()) m.selectTab ((int) number (value ("--tab")));
        if (auto* v = m.activeView())
        {
            auto& d = v->document();
            const double rate = d.sampleRate();
            if (! value ("--select").empty())
                d.setSelection ({ (int64) (number (value ("--select")) * rate), (int64) (number (value ("--select", 2)) * rate), -1 });
            // --markers "1.5:Intro,10+4.5:Chorus": markers (seconds) and regions (start+length), loaded with the file
            if (! value ("--markers").empty())
            {
                Markers list;
                for (const auto& item : text::split (value ("--markers"), ','))
                {
                    const auto when = before (item, ':');
                    Marker mk;
                    mk.id = (int) list.size() + 1;
                    mk.position = (int64) (number (before (when, '+')) * rate);
                    mk.length = when.find ('+') != std::string::npos ? (int64) (number (after (when, '+')) * rate) : 0;
                    mk.name = after (item, ':');
                    list.push_back (mk);
                }
                d.loadMarkers (list);
            }
            // --ranges "1-2,4-5.5": more ranges selected besides --select (seconds), as Cmd-drag adds them
            if (! value ("--ranges").empty())
            {
                std::vector<Selection> extra;
                for (const auto& item : text::split (value ("--ranges"), ','))
                    extra.push_back ({ (int64) (number (before (item, '-')) * rate), (int64) (number (after (item, '-')) * rate), -1 });
                d.setExtraRanges (extra);
            }
            if (! value ("--cursor").empty())
            {
                const auto c = (int64) (number (value ("--cursor")) * rate);
                d.setSelection ({ c, c, -1 });
            }
        }
        static const std::map<std::string, int> names {
            { "selectAll", cmd::selectAll }, { "zoomSel", cmd::zoomSel }, { "zoomFit", cmd::zoomFit }, { "zoomIn", cmd::zoomIn },
            { "fadeIn", cmd::fadeIn }, { "fadeOut", cmd::fadeOut }, { "reverse", cmd::reverse }, { "cut", cmd::cut },
            { "crop", cmd::crop }, { "silence", cmd::silence }, { "undo", cmd::undo }, { "redo", cmd::redo },
            { "toMono", cmd::toMono }, { "swap", cmd::swapChannels }, { "left", cmd::selectLeft }, { "right", cmd::selectRight },
            { "samples", cmd::unitSamples }, { "copy", cmd::copy }, { "paste", cmd::paste }, { "pasteNew", cmd::pasteNew },
            { "captureNoise", cmd::captureNoise }, { "addMarker", cmd::addMarker }, { "addRegion", cmd::addRegion },
            { "nextMarker", cmd::nextMarker }, { "viewWaveform", cmd::viewWaveform }, { "viewSpectrogram", cmd::viewSpectrogram },
            { "viewSplit", cmd::viewSplit }, { "applyToolbarChain", cmd::applyToolbarChain }, { "prevMarker", cmd::prevMarker }, { "clearMarkers", cmd::clearMarkers } };
        for (size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i] == "--do")
            {
                const auto it = names.find (args[i + 1]);
                if (it == names.end()) std::cout << "unknown --do " << args[i + 1] << std::endl;
                else commands.invoke (it->second);
            }
        const auto effectName = value ("--effect");
        const auto effectSettings = value ("--settings");
        if (! value ("--stretch").empty())
            m.timeStretch ((int) number (value ("--stretch")), number (value ("--stretch", 2)));
        if (has ("--apply") && ! effectName.empty())
            m.applyEffectByName (effectName, effectSettings, value ("--preset"));
        if (has ("--apply") && ! value ("--chain").empty())
        {
            m.onRoomReport = [] (const std::string& t) { std::cout << "room report:\n" << t << std::endl; };
            m.applyChainByName (value ("--chain"));
        }
        m.hideOutputName = has ("--release-shot");   // the GitHub screenshot: no device names (0.19.2)
        if (! value ("--save-choice").empty())   // --save-choice "mp3,48000,192": the bar's format / rate / bits
            m.setSaveChoice (value ("--save-choice"));
        if (! value ("--bar-save").empty())      // --bar-save <file>: as the bar's Save would, written there
            if (const auto f = devOutputFile (value ("--bar-save"), "snaps"); temporaryOutputAllowed (f, "--bar-save"))
                m.saveFromBar (f);
        if (! value ("--saveas").empty())   // --saveas <file.wav>: as Save As would (24-bit), markers included
            if (const auto f = devOutputFile (value ("--saveas"), "snaps"); temporaryOutputAllowed (f, "--saveas"))
                m.saveActiveAs (f);
        const auto presetName = value ("--preset");
        const auto chainName = value ("--chain");
        // --record-window [--record-device D] [--record-channels 1+2] [--record-seconds N]: the Record window (listening,
        // or recording N seconds, the take opened as a tab); also "<png>-record.png". Use a virtual device for tests.
        int recordMs = 0;
        if (has ("--record-window"))
        {
            // (takes go to "Recordings" next to the snapshot's settings file: never the owner's)
            snapshotRecord = std::make_unique<RecordWindow> (*settings);
            // --record-then save / discard: the take saved with the bar's Save, or closed with "Don't Save" (0.18.0)
            const auto then = value ("--record-then");
            // --save-name <name>: the name a saved take gets (the window that asks is skipped); --record-then name-window: that
            // window as "<png>-savename.png" (0.26.0)
            m.snapshotTakeName = value ("--save-name");
            {   // a snapshot's takes are saved inside the build folder (<png folder>/saved), never into the owner's folders
                const auto savedDir = png.parent_path() / "saved";
                const auto chosen = chosenSaveFolder (*settings);
                if (chosen.empty() || ! text::startsWith (fs::weakly_canonical (chosen).string(), fs::weakly_canonical (devOutputFolder()).string()))
                {
                    fs::create_directories (savedDir, ec);
                    settings->setValue ("saveFolder", savedDir.string());
                }
            }
            snapshotRecord->onRecorded = [this, then, png, sibling] (const fs::path& f)
            {
                main->openFiles ({ f });
                if (then == "save")
                {
                    if (main->snapshotTakeName.empty()) main->snapshotTakeName = f.stem().string();
                    main->saveFromBar();
                    std::cout << "saved as " << (main->activeView() != nullptr ? main->activeView()->document().file.string() : std::string()) << std::endl;
                }
                if (then == "name-window")
                {
                    auto panel = dialogs::makeRecordingNamePanel (f.stem().string(), ".wav", platform::musicFolder() / "Podcast");
                    const auto out = sibling ("-savename.png");
                    if (savePng (ui::renderImage (*panel), out)) std::cout << "wrote " << out.string() << std::endl;
                }
                if (then == "discard") main->discardActiveTab();
                std::error_code e2;
                std::cout << "take " << f.filename().string() << (fs::exists (f, e2) ? " still in " : " gone from ") << f.parent_path().string() << std::endl;
            };
            // --record-warning loud / quiet / room: the banner as if the input were too loud / too quiet (0.21.0)
            if (value ("--record-warning") == "loud") snapshotRecord->showLevelWarning (LevelWatch::Warning::tooLoud);
            if (value ("--record-warning") == "quiet") snapshotRecord->showLevelWarning (LevelWatch::Warning::tooQuiet);
            if (value ("--record-warning") == "room") snapshotRecord->showLevelWarning (LevelWatch::Warning::noisyRoom);
            if (! value ("--record-device").empty()) snapshotRecord->selectInput (value ("--record-device"), value ("--record-channels"));
            // --record-rate <Hz> / --record-bits <16, 24, 32>: as if chosen in the menus (1.4.0; a rate switches the device)
            if (! value ("--record-rate").empty() || ! value ("--record-bits").empty())
                snapshotRecord->selectFormat (number (value ("--record-rate")), (int) number (value ("--record-bits")));
            // --record-room <dB>: the room noise as if measured at that level (0.28.0)
            if (! value ("--record-room").empty()) snapshotRecord->simulateRoom ((float) number (value ("--record-room")));
            // --record-detect <seconds>: Auto Detect on the real interfaces for that long, Cancel, then the input menu
            // refreshed (as the owner did when 0.14.0 crashed)
            if (! value ("--record-detect").empty())
            {
                const int ms = (int) (number (value ("--record-detect")) * 1000.0);
                snapshotRecord->startAutoDetect();
                recordMs = ms + 1500;
                ui::callAfter (ms, [this, sibling]
                {
                    {   // what the window says while still listening (0.15.0)
                        auto& rw = *snapshotRecord;
                        rw.resized();
                        const auto f = sibling ("-scan.png");
                        if (savePng (ui::renderImage (rw), f)) std::cout << "wrote " << f.string() << std::endl;
                    }
                    snapshotRecord->cancelAutoDetect();
                    std::cout << "auto detect cancelled; input: " << snapshotRecord->currentDevice() << std::endl;
                    ui::callAfter (300, [this]
                    {
                        for (int i = 0; i < 3; ++i) snapshotRecord->refreshDevices();
                        std::cout << "input menu refreshed 3 times, no crash; input: " << snapshotRecord->currentDevice() << std::endl;
                    });
                });
            }
            const double secs = number (value ("--record-seconds"));
            if (secs > 0)
            {
                recordMs = (int) (secs * 1000.0);
                snapshotRecord->startRecording();
            }
            ui::callAfter (std::max (400, recordMs), [this, sibling]
            {
                auto& rw = *snapshotRecord;
                rw.resized();
                const auto f = sibling ("-record.png");
                if (savePng (ui::renderImage (rw), f)) std::cout << "wrote " << f.string() << std::endl;
                std::cout << "record window: listening " << (rw.isListening() ? "yes" : "no") << ", recorded "
                          << rw.theRecorder().seconds() << " s" << std::endl;
                rw.stopRecording();
            });
        }
        // --batch-run <chain id>: the Batch window with the files given, run with that chain (2 = the first ready chain)
        // to "<png folder>/batch", then "<png>-batch.png"
        int batchMs = 0;
        if (! value ("--batch-run").empty())
        {
            settings->setValue ("batchFolder", (png.parent_path() / "batch").string());
            settings->setValue ("batchChain", (int) number (value ("--batch-run")));
            snapshotPresets = std::make_unique<UserPresets> (png.parent_path() / "snapshot-presets.xml");
            snapshotBatch = std::make_unique<BatchWindow> (*settings, *snapshotPresets);
            snapshotBatch->addFiles (files);
            snapshotBatch->start();
            batchMs = 1500 + 1500 * (int) files.size();
            ui::callAfter (batchMs - 200, [this, sibling]
            {
                auto& bw = *snapshotBatch;
                bw.resized();
                const auto f = sibling ("-batch.png");
                if (savePng (ui::renderImage (bw), f)) std::cout << "wrote " << f.string() << (bw.isRunning() ? " (still running)" : "") << std::endl;
            });
        }
        ui::callAfter (700 + batchMs + recordMs + (recordMs > 0 ? 500 : 0), [this, png, sibling, effectName, effectSettings, presetName, chainName]
        {
            auto& mc = *main;
            mc.resized();
            if (has ("--about")) mc.showAbout();   // --about: the About card over the window (0.46.0)
            if (has ("--about-links"))   // clicks on the card's links: the addresses are printed, no browser opens
            {
                auto& card = mc.aboutCard();
                mc.showAbout();
                std::string got;
                AboutCard::opener = [&got] (const std::string& a) { got = a; };
                const auto click = [&] (ui::Point down, ui::Point up)
                {
                    got.clear();
                    ui::Mouse m;
                    m.position = m.downPosition = down;
                    card.mouseDown (m);
                    m.position = up;
                    card.mouseUp (m);
                    return (got.empty() ? std::string ("nothing") : got) + (card.isVisible() ? "" : ", closed");
                };
                const auto centre = [&card] (AboutCard::Link l) { const auto b = card.linkBox (l); return ui::Point { b.getX() + b.getWidth() / 2, b.getY() + b.getHeight() / 2 }; };
                const auto site = centre (AboutCard::Link::site), apps = centre (AboutCard::Link::apps);
                std::cout << "about links: name " << click (site, site) << "; here " << click (apps, apps) << "; pressed here, let go on the name "
                          << click (apps, site) << "; beside the name " << click ({ site.x + 120, site.y }, { site.x + 120, site.y });
                std::cout << "; outside " << click ({ 4, 4 }, { 4, 4 }) << std::endl;
                AboutCard::opener = nullptr;
                mc.showAbout();
            }
            if (has ("--min-width")) std::cout << "minimum width " << mc.minimumWidth() << std::endl;   // (1.0.21)
            const bool ok = savePng (ui::renderImage (mc), png);
            if (auto* v = mc.activeView())
            {
                auto& d = v->document();
                std::cout << "tab: " << d.title() << ", " << d.numChannels() << " ch, " << d.sampleRate() << " Hz, "
                          << d.numSamples() << " samples, selection " << d.selection.start << "-" << d.selection.end
                          << " mask " << d.selection.channelMask << ", undo: " << d.undoName() << " (" << d.undoDepth() << ")"
                          << ", markers: " << (int) d.markers().size() << std::endl;
            }
            std::cout << (ok ? "wrote " : "FAILED ") << png.string() << std::endl;
            if (! effectName.empty())
            {
                const auto f = sibling ("-effect.png");
                if (savePng (mc.effectDialogImage (effectName, effectSettings, presetName), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            for (bool spectrum : { true, false })   // --analysis: also "<png>-spectrum.png" and "<png>-loudness.png"
            {
                if (! has ("--analysis")) break;
                const auto f = sibling (spectrum ? "-spectrum.png" : "-loudness.png");
                if (savePng (mc.analysisImage (spectrum), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (has ("--progress"))   // --progress: the progress window as "<png>-progress.png" (1.0.2)
            {
                struct Preview final : ui::Component
                {
                    void paint (ui::Painter& g) override
                    { ProgressWindow::drawCard (g, getLocalBox(), "Applying Chain: Podcast (peaks -3)", 3, 8, "Noise Reduction", 4.2); }
                };
                Preview p;
                p.setSize (ProgressWindow::cardW, ProgressWindow::cardH);
                const auto f = sibling ("-progress.png");
                if (savePng (ui::renderImage (p), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (has ("--markerlist"))
            {
                const auto f = sibling ("-markers.png");
                if (savePng (mc.markerListImage(), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (has ("--dialog-keys"))   // --dialog-keys: which button each key presses in "Save the recording?" (0.31.0)
            {
                std::string keys;
                auto panel = dialogs::makeQuestionPanel ("Save the recording?", "test", "Save", "Don't Save", &keys);
                std::cout << "keys: " << keys << std::endl;
            }
            if (has ("--breath-notice"))   // --breath-notice: Breath Reduction's first-Apply notice as "<png>-breathnotice.png" (1.0.13)
            {
                auto panel = dialogs::makeTwoPanel (MainComponent::breathNoticeTitle, MainComponent::breathNoticeText, "Apply");
                const auto f = sibling ("-breathnotice.png");
                if (savePng (ui::renderImage (*panel), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (has ("--two-mic-question"))   // --two-mic-question: the question after a two-microphone chain (1.2.0), Podcast's
            {
                auto panel = dialogs::makeQuestionPanel (MainComponent::twoMicTitle, MainComponent::twoMicQuestion (true), "Mono", "Keep Apart");
                const auto f = sibling ("-twomic.png");
                if (savePng (ui::renderImage (*panel), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (has ("--toolbar-breath"))   // --toolbar-breath: whether the breath button shows, and its state (1.0.13)
                std::cout << "breath button: " << (mc.toolbarBreathShown() ? "shown" : "hidden") << ", " << (mc.toolbarBreathOn() ? "on" : "off") << std::endl;
            if (const auto so = value ("--solo"); ! so.empty())   // --solo L|R: the meters' Solo key (1.2.0)
                mc.levelMeters().soloChannel (so == "R" ? 1 : 0);
            if (const auto pc = value ("--play-check"); ! pc.empty())   // --play-check <seconds> (0.35.0)
                std::cout << mc.playCheck (number (pc)) << std::endl;
            if (has ("--output-device"))   // --output-device: the Output Device window as "<png>-output.png" (0.29.0)
            {
                auto& out = mc.outputDevice();
                std::cout << "output now: " << out.currentName() << " at " << out.currentRate()
                          << " Hz, block " << out.currentBufferSize() << ", outputs " << out.firstChannel() + 1
                          << "+" << out.firstChannel() + 2 << " of " << out.outputCount() << "; rates offered:";
                for (int r : out.sampleRates()) std::cout << " " << r;
                std::cout << "; buffers:";
                for (int b : out.bufferSizes()) std::cout << " " << b;
                std::cout << std::endl;
                std::cout << "outputs offered: " << text::join (out.deviceNames(), " | ") << std::endl;
                const auto f = sibling ("-output.png");
                if (savePng (mc.outputDeviceImage(), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            if (! chainName.empty() && ! has ("--apply"))
            {
                const auto f = sibling ("-chain.png");
                if (savePng (mc.chainDialogImage (chainName, has ("--analyse"), has ("--preview")), f)) std::cout << "wrote " << f.string() << std::endl;
            }
            snapshotRecord.reset();
            snapshotBatch.reset();
            finish (ok ? 0 : 1);
        });
    }
};
} // namespace wuv

int main (int argc, char* argv[])
{
    return eacp::Apps::run<wuv::WuvApp> (argc, argv);
}
