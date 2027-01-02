// Chop's Standalone app (1.3.0 on makeasound): the plug-in in a window of its own, on the Mac's audio output.
//
// makeasound's StandaloneHost plays the plug-in (its audio device and MIDI, the Audio / MIDI Settings window); this file
// adds what Chop's app always did: the File menu (Open, Record, Write, the last written folder), opening a recording
// from Finder ("Open With", the Dock) or as the first argument, all MIDI inputs on by default (the window's MIDI in
// menu picks others), the instrument remembered across runs (only it: the app starts empty), and the modes that draw
// the window into a PNG without a screen (the guide's and the release's pictures, checks):
//
//   --snapshot <recording | -> <png> [note n] [--keys <keys>] [--sheet] [--about] [--write] [--chosen <instrument>]
//              [--fx r,d,c,dl[,tone]] [--clear] [--then <recording>] [--envelope] [--instrument <i>]
//              [--play "<key>:<pressure>,..."]
//   --record-panel <png> [--device <name>] [--channels 1+2] [--folder <dir>] [--listen <s>] [--instrument <i>]
//              [--seconds <s> --save | --discard] [--inside-host] [--detect <s> [--detect-on <device>]]
//              [--detected <device> <channels>] [--spectrum-feed <wav> [from s] [to s]]
//   --progress-snapshot <recording> <png> <ms>
//   --preset-menu-check
//   --preset-switch-check   (2.13.1: after another preset, a key plays only the new one)
//   --host-keys-check       (2.20.1: in a music app Space and unused keys go on to the host; the app keeps Space)
//   --about-check           (the credits: opened from NY | CHOP, their links, the ways to close, a host's keys)
//   --icon <png>
// A relative <png> goes into the build folder; one inside Google Drive is refused (the owner's rule).

#include "ChopPlugin.h"
#include "../Gui/About.h"
#include "../Gui/Host.h"
#include "../Gui/TypingKeys.h"
#include "../BuildPaths.h"
#include "../Text.h"
#include <MakeASound/Plugin/Standalone/MakeASoundStandalone.h>
#include <MakeASound/Plugin/Standalone/AppCommands.h>
#include <eacp/Core/App/App.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Graphics/Menu/Menu.h>
#include <eacp/Graphics/Window/Window.h>
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#include <objc/runtime.h>
#include <chrono>
#include <iostream>
#include <thread>
#include <map>

namespace
{
namespace fs = std::filesystem;
namespace MS = MakeASound;
namespace G = eacp::Graphics;
using sc::gui::MainView;

std::vector<std::string> arguments;   // without the program's path

// --- files opened from Finder: they may arrive before the app exists, so they wait here ---
std::vector<std::string> openedFiles;
std::function<void (const std::string&)> openHandler;

void fileOpened (const std::string& path)
{
    if (openHandler)
        openHandler (path);
    else
        openedFiles.push_back (path);
}

// AppKit asks the application's delegate (eacp's) for application:openURLs:. It is added before the app starts, to
// every object (only the delegate is ever asked), so a file that launches the app isn't missed.
void installOpenHandler()
{
    IMP imp = imp_implementationWithBlock (^(id, NSApplication*, NSArray<NSURL*>* urls) {
        for (NSURL* u in urls)
            if (u.isFileURL)
                fileOpened (u.path.UTF8String);
    });
    class_addMethod ([NSObject class], @selector (application:openURLs:), imp, "v@:@@");
}

std::string value (const char* key)
{
    for (size_t i = 0; i + 1 < arguments.size(); ++i)
        if (arguments[i] == key)
            return arguments[i + 1];
    return {};
}
bool has (const char* key) { return std::find (arguments.begin(), arguments.end(), key) != arguments.end(); }
int indexOf (const char* key)
{
    const auto it = std::find (arguments.begin(), arguments.end(), key);
    return it == arguments.end() ? -1 : (int) (it - arguments.begin());
}
std::vector<std::string> split (const std::string& s, char by)
{
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size())
    {
        const auto at = s.find (by, start);
        out.push_back (s.substr (start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos)
            break;
        start = at + 1;
    }
    return out;
}
int instrumentNamed (const std::string& n) { return n == "bass" ? 1 : n == "drums" ? 2 : n == "chords" ? 3 : 0; }

void repaintTree (eacp::UI::Component& c)
{
    c.repaint();
    for (auto* child : c.getChildren())
        repaintTree (*child);
}

bool savePng (G::View& view, const fs::path& file, float scale = 1.0f)
{
    // drawn twice: the first paint makes the widgets' path shapes, the second draws them
    if (auto* host = dynamic_cast<eacp::UI::ComponentHost*> (&view); host != nullptr && host->getRootComponent() != nullptr)
    {
        (void) host->renderToImage (scale);
        repaintTree (*host->getRootComponent());
    }
    std::error_code ec;
    fs::create_directories (file.parent_path(), ec);
    fs::remove (file, ec);
    try
    {
        view.renderToImage (scale).save (eacp::FilePath (file.string()));
        return fs::exists (file);
    }
    catch (...)
    {
        return false;
    }
}

// a panel on its own (not in a window): drawn in a host of its own, at its size
bool savePng (sc::gui::Widget& w, const fs::path& file, float scale = 1.0f)
{
    if (auto* h = w.getHost())
        return savePng (*h, file, scale);
    eacp::UI::ComponentHost host;
    const auto b = w.placed();
    host.setBounds ({ 0, 0, b.w, b.h });
    host.resized();   // (a view outside a window is never told its size)
    host.setRootComponent (w);
    return savePng (host, file, scale);
}

// --- the icon (1.0.1, the owner's choice: Wuv's style, cyan): drawn by About.cpp, written here by --icon (Tools/make_icon.sh) ---
bool drawIcon (int size, const fs::path& file)
{
    sc::gui::IconView icon;
    icon.place ({ 0, 0, (float) size / 2, (float) size / 2 });
    return savePng (icon, file, 2.0f);
}

// --- the app ---
class ChopApp
{
public:
    ChopApp()
    {
        host.start();
        chop = dynamic_cast<sc::ChopPlugin*> (&host.plugin());
        // 0.34.0: the app starts with the instrument it had (the rest at their defaults, nothing loaded)
        chop->setParam (sc::params::instrument, (float) std::clamp (std::atoi (sc::Settings().get ("instrument", "0").c_str()), 0, 3));
        rememberedInstrument = (int) chop->instrumentChoice();
        setMidiInput ("*");   // every input, by default
        sc::AppSide side;
        side.standalone = true;
        side.midiInputs = [this]
        {
            std::vector<sc::gui::Player::MidiPort> ports;
            for (const auto& p : host.midi().getInputPorts())
                ports.push_back ({ p.name, p.name });   // (a name stays the same when devices come and go; an id may not)
            return ports;
        };
        side.midiInput = [this] { return midiChoice; };
        side.setMidiInput = [this] (const std::string& w) { setMidiInput (w); };
        side.refreshMidi = [this] { if (midiChoice == "*") setMidiInput ("*"); };
        side.deviceError = [this] { return host.config().output.has_value() ? std::string() : std::string ("no output device"); };
        side.setTitle = [this] (const std::string& t) { if (window != nullptr) window->setTitle (t); };
        chop->setAppSide (std::move (side));

        editor = MS::Standalone::createWindowEditor (*chop);
        auto options = MS::Standalone::editorWindowOptions (*editor, "Chop");
        options.onQuit = [] { eacp::Apps::quit(); };
        window = EA::makeOwned<G::Window> (options);
        window->setContentView (editor->view());
        editor->onAttached();
        installMenus();
        if (! arguments.empty() && fs::path (arguments[0]).is_absolute())
            openedFiles.push_back (arguments[0]);
        openHandler = [this] (const std::string& p) { main().openFile (p); };
        for (const auto& f : std::exchange (openedFiles, {}))
            main().openFile (f);
    }

    ~ChopApp()
    {
        openHandler = nullptr;
        closeSettings();
        editor->onRemoved();
        window.reset();
        editor.reset();
    }

private:
    MainView& main() { return static_cast<sc::gui::WindowHost&> (editor->view()).main(); }

    void setMidiInput (const std::string& which)
    {
        midiChoice = which;
        for (const auto& p : host.midi().getInputPorts())
        {
            const bool want = which == "*" || p.name == which;
            if (host.midi().isInputOpen (p.id) != want)
                host.setMidiInputOpen (p.id, want);
        }
    }

    void installMenus()
    {
        G::Menu app = G::standardApplicationMenu ("Chop");
        app.items[0].action = [this] { main().showAbout(); };   // 2.0.1: Chop's own About (credits)
        app.add (G::MenuItem::separator());
        app.add (G::MenuItem::withAction ("Audio / MIDI Settings...", [this] { showSettings(); }, G::commandKey (",")));
        G::Menu file ("File");
        file.add (G::MenuItem::withAction ("Open...", [this] { main().chooseFile(); }, G::commandKey ("o")));
        file.add (G::MenuItem::withAction ("Record...", [this] { main().openRecorder(); }, G::commandKey ("r")));
        file.add (G::MenuItem::withAction ("Write...", [this] { main().writeOutputs(); }, G::commandKey ("s"),
                                           [this] { return main().canWrite(); }));
        file.add (G::MenuItem::separator());
        file.add (G::MenuItem::withAction ("Show the last written folder in Finder", [this] { main().showLastWritten(); }, {},
                                           [this] { return fs::is_directory (main().lastWrittenFolder()); }));
        G::MenuBar bar;
        bar.add (app);
        bar.add (file);
        bar.add (G::standardEditMenu());
        G::setApplicationMenuBar (bar, *window);
    }

    void showSettings()
    {
        if (settingsWindow != nullptr)
            return;
        panel = EA::makeOwned<MS::Standalone::SettingsPanel> (host.devices(), host.midi(),
                                                             MS::Standalone::SettingsPanelOptions::forLayout (host.busLayout()));
        auto& shown = *panel;
        shown.onConfigChanged = [this, &shown] (const MS::StreamConfig& c) { host.applyConfig (c); shown.setConfig (host.config()); };
        shown.onMidiInputToggled = [this] (int id, bool open) { midiChoice = open ? midiChoice : std::string(); host.setMidiInputOpen (id, open); };
        shown.onMidiOutputChanged = [this, &shown] (std::optional<int> id) { host.setMidiOutput (id); shown.setMidiOutput (host.midiOutput()); };
        shown.onTestOutput = [this] { host.playTestTone(); };
        shown.setConfig (host.config());
        shown.setMidiOutput (host.midiOutput());
        G::WindowOptions o;
        o.title = "Audio / MIDI Settings";
        o.width = panel->preferredWidth();
        o.height = panel->preferredHeight();
        o.isPrimary = false;
        o.hidesOnClose = true;
        MS::Standalone::removeResizable (o);
        settingsWindow = EA::makeOwned<G::Window> (o);
        settingsWindow->setContentView (*panel);
        settingsWindow->events.onHidden = [this, weak = std::weak_ptr<bool> (alive)]
        {
            eacp::Threads::callAsync ([this, weak] { if (weak.lock()) closeSettings(); });
        };
    }

    void closeSettings()
    {
        settingsWindow.reset();
        panel.reset();
    }

    void poll()
    {
        if (host.poll() && panel != nullptr)
        {
            panel->setMidiOutput (host.midiOutput());
            panel->refresh();
        }
        if (const int i = (int) chop->instrumentChoice(); i != rememberedInstrument)   // 0.34.0: remembered
        {
            rememberedInstrument = i;
            sc::Settings().set ("instrument", std::to_string (i));
        }
    }

    MS::Standalone::StandaloneHost host;
    sc::ChopPlugin* chop = nullptr;
    std::string midiChoice = "*";
    int rememberedInstrument = 0;
    MS::OwningPointer<MS::Editor> editor;
    MS::OwningPointer<G::Window> window;
    MS::OwningPointer<MS::Standalone::SettingsPanel> panel;
    MS::OwningPointer<G::Window> settingsWindow;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    eacp::Threads::Timer pollTimer { [this] { poll(); }, 1 };
};

// --- the modes without a screen ---
class Snapshots
{
public:
    Snapshots()
    {
        const auto mode = arguments.empty() ? std::string() : arguments[0];
        if (mode == "--text-metrics")   // 2.1.0: text widths as eacp draws them (to match CoreText's spacing)
        {
            const std::vector<std::string> strings { "Space play / stop  Up / Down select  X include  L long / short  1-8 label  R undo  Cmd-O open  Cmd-S write",
                                                     "Dynamic (aftertouch: long / vibrato)", "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789" };
            for (bool bold : { false, true })
                for (float size : { 10.0f, 10.5f, 11.0f, 11.5f, 12.0f, 12.5f, 13.0f, 14.0f, 15.0f, 17.0f, 22.0f, 26.0f, 31.0f })
                {
                    const sc::gui::Type t { size, bold, nullptr };
                    std::cout << (bold ? "bold " : "plain ") << size << " points " << sc::gui::Canvas::fontOf (t).pointSize
                              << " spacing " << sc::gui::Canvas::fontOf (t).letterSpacing;
                    for (const auto& str : strings)
                        std::cout << " " << sc::gui::Canvas::width (str, t);
                    std::cout << "\n";
                }
            finish (0);
            return;
        }
        if (mode == "--icon" && arguments.size() >= 2)
        {
            finish (drawIcon (1024, arguments[1]) ? 0 : 1);
            return;
        }
        if ((mode == "--snapshot" || mode == "--progress-snapshot" || mode == "--record-panel") && arguments.size() >= 2)
        {
            png = sc::buildpaths::outputFile (arguments[mode == "--record-panel" ? 1 : 2 < arguments.size() ? 2 : 1]);
            if (sc::buildpaths::refuseDrive (png, "the snapshot"))
            {
                finish (2);
                return;
            }
        }
        if (mode == "--snapshot" && arguments.size() >= 3)
            snapshot();
        else if (mode == "--record-panel")
            recordPanel();
        else if (mode == "--preset-menu-check")
            presetMenuCheck();
        else if (mode == "--preset-switch-check")
            presetSwitchCheck();
        else if (mode == "--host-keys-check")
            hostKeysCheck();
        else if (mode == "--about-check")
            aboutCheck();
        else if (mode == "--progress-snapshot" && arguments.size() >= 4)
            progressSnapshot();
        else
            unknown();
    }

    void unknown()
    {
        std::cerr << "unknown mode" << std::endl;
        finish (1);
    }

private:
    sc::ChopPlugin& plugin()
    {
        if (chop == nullptr)
        {
            chop = std::make_unique<sc::ChopPlugin>();
            chop->prepare ({ 48000.0, 512, MS::BusLayout::instrument() });
            sc::AppSide side;   // the Standalone's (as the app: no MIDI-in menu here, recording at 48 kHz)
            side.standalone = true;
            chop->setAppSide (std::move (side));
        }
        return *chop;
    }
    sc::gui::WindowHost& windowHost()
    {
        if (host == nullptr)
        {
            host = std::make_unique<sc::gui::WindowHost> (plugin());
            host->setBounds ({ 0, 0, 1280, 800 });
            host->resized();   // (a view outside a window is never told its size)
        }
        return *host;
    }
    MainView& window() { return windowHost().main(); }
    fs::path sibling (const std::string& suffix) const { return png.parent_path() / (png.stem().string() + suffix + ".png"); }
    std::vector<std::string> opened;   // --about-check
    int aboutFailures = 0;
    void finish (int code)
    {
        eacp::Apps::setReturnValue (code);
        eacp::Threads::callAsync ([code] { eacp::Apps::quit (code); });
    }

    void render (int frames, const std::vector<sc::Engine::Midi>& midi)
    {
        float left[512] {}, right[512] {};
        float* out[2] { left, right };
        plugin().engine().process (out, 2, frames, midi.data(), (int) midi.size());
    }

    void snapshot()
    {
        auto& v = window();
        v.askHook = [this] (const std::string& title, const std::string& message, const std::vector<std::string>& buttons)
        {
            std::cout << "asked: " << title << ": " << message << " [" << (buttons.empty() ? "" : buttons[0]) << "]" << std::endl;
            sc::gui::AskCard card (title, message, buttons, 0);   // 2.1.0: the window's question card, as "<png>-ask.png"
            card.place ({ 0, 0, sc::gui::AskCard::width, card.height() });
            savePng (card, sibling ("-ask"));
            return 0;
        };
        if (const auto chosen = value ("--chosen"); ! chosen.empty())
            v.pickInstrumentForTest (instrumentNamed (chosen));
        const bool ok = arguments[1] == "-" || v.openFileNow (arguments[1]);   // "-" = the empty window
        if (arguments.size() >= 4 && arguments[3][0] != '-')
            v.selectNote (std::atoi (arguments[3].c_str()) - 1);
        if (const auto fx = value ("--fx"); ! fx.empty())
        {
            const auto parts = split (fx, ',');
            for (int e = 0; e < sc::Effects::count && e < (int) parts.size(); ++e)
                plugin().setParam (sc::params::effect (e), (float) std::atof (parts[(size_t) e].c_str()));
            if ((int) parts.size() > sc::Effects::count)
                plugin().setParam (sc::params::fxTone, (float) std::atof (parts[(size_t) sc::Effects::count].c_str()));
        }
        if (has ("--clear"))
        {
            v.clearForTest();
            std::cout << "after Clear: effects";
            for (int e = 0; e < sc::Effects::count; ++e)
                std::cout << " " << plugin().param (sc::params::effect (e));
            std::cout << ", tone " << plugin().param (sc::params::fxTone) << std::endl;
        }
        if (const auto then = value ("--then"); ! then.empty())
        {
            v.openFileNow (then);
            std::cout << "Play: " << plugin().kind() << " (Dynamic = " << sc::gui::Player::dynamicPlay << ")" << std::endl;
        }
        if (const auto keys = value ("--keys"); ! keys.empty())
            for (char c : keys)
            {
                G::KeyEvent k;
                k.keyCode = c == 'u' ? G::KeyCode::UpArrow : c == 'd' ? G::KeyCode::DownArrow : (uint16_t) 0xffff;
                k.characters = k.charactersIgnoringModifiers = c == 'u' || c == 'd' ? std::string() : std::string (1, c);
                if (c == 'x' || c == 'l')   // 2.14.0: leaving out / long-short are Option-X / Option-L (X and L play notes)
                {
                    k.keyCode = c == 'x' ? G::KeyCode::X : G::KeyCode::L;
                    k.modifiers.alt = true;
                }
                v.keyDown (k);
            }
        if (has ("--keymap"))
            v.showKeymap();
        if (has ("--envelope"))
            plugin().setParam (sc::params::envOn, 1.0f);
        if (const auto i = value ("--instrument"); ! i.empty())
        {
            plugin().setInstrument ((sc::gui::Player::Choice) instrumentNamed (i));
            v.followProcessor();
        }
        // 2.2.0: the overview draws the takes as they play: wait for them (built on the worker), then let the window see them
        if (v.hasRecording())
            for (int tries = 0; tries < 1200 && ! plugin().engine().takesReady(); ++tries)
                std::this_thread::sleep_for (std::chrono::milliseconds (25));
        v.timerTickForTest();
        if (const auto play = value ("--play"); ! play.empty())
        {
            for (int tries = 0; tries < 1200 && ! plugin().engine().hasZones(); ++tries)   // the takes are built on the worker
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (25));
                render (512, {});
            }
            std::vector<sc::Engine::Midi> midi;
            for (const auto& item : split (play, ','))
            {
                const int key = std::atoi (item.c_str());
                const float pressure = (float) std::atof (item.substr (item.find (':') + 1).c_str());
                midi.push_back ({ 0, { 0x90, (unsigned char) key, (unsigned char) std::lround (0.8f * 127.0f) }, 3 });
                midi.push_back ({ 1, { 0xa0, (unsigned char) key, (unsigned char) std::lround (127.0f * pressure) }, 3 });
            }
            render (512, midi);
            for (int b = 0; b < 40; ++b)   // ~0.4 s: the pressure has settled, any take change is done
                render (512, {});
        }
        // 2.14.0: the computer's note keys, held (a capital = with Shift; z x c v: octave / velocity), as typed
        if (const auto typedKeys = value ("--type"); ! typedKeys.empty())
        {
            for (int tries = 0; tries < 1200 && ! plugin().engine().hasZones(); ++tries)   // the takes are built on the worker
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (25));
                render (512, {});
            }
            for (char c : typedKeys)
            {
                const char lower = (char) std::tolower ((unsigned char) c);
                G::KeyEvent k;
                k.keyCode = 0xffff;
                for (const auto& n : sc::gui::typing::noteKeys)
                    if (n.label[0] == std::toupper ((unsigned char) lower) || (n.label[0] == lower && ! std::isalpha ((unsigned char) lower)))
                        k.keyCode = n.code;
                if (lower == 'z') k.keyCode = sc::gui::typing::octaveDown;
                if (lower == 'x') k.keyCode = sc::gui::typing::octaveUp;
                if (lower == 'c') k.keyCode = sc::gui::typing::velocityDown;
                if (lower == 'v') k.keyCode = sc::gui::typing::velocityUp;
                k.characters = k.charactersIgnoringModifiers = std::string (1, lower);
                k.modifiers.shift = std::isupper ((unsigned char) c) != 0;
                v.keyDown (k);
            }
            for (int b = 0; b < 40; ++b)   // the window's notes reach the engine with the next block
                render (512, {});
        }
        const bool wrote = ! has ("--write") || v.writeDefaults();
        if (has ("--sheet"))   // the Write sheet, as "<png>-sheet.png"
            if (auto sheet = v.makeWriteSheet())
            {
                sheet->place ({ 0, 0, sc::gui::WriteSheet::width, sc::gui::WriteSheet::height });
                savePng (*sheet, sibling ("-sheet"));
            }
        if (has ("--about"))   // 2.0.1: About Chop over the window, as "<png>-about.png"
            v.showAbout();
        // 2.1.0: --hover x,y: the pointer rests there (the tooltip shows after 0.7 s)
        int waitMs = 0;
        if (const auto at = value ("--hover"); ! at.empty())
        {
            G::MouseEvent e;
            e.type = G::MouseEventType::Moved;
            e.pos = { (float) std::atof (at.c_str()), (float) std::atof (at.substr (at.find (',') + 1).c_str()) };
            windowHost().mouseMoved (e);
            waitMs = 1000;
        }
        // after the edits the keys queued
        eacp::Threads::callAfter (eacp::Time::MS { waitMs }, [this, ok, wrote]
        {
            window().timerTickForTest();
            const float scale = value ("--scale") == "2" ? 2.0f : 1.0f;   // --scale 2: the window at Retina size (the release screenshot)
            const bool saved = savePng (windowHost(), has ("--about") ? sibling ("-about") : png, scale);
            finish (ok && wrote && saved ? 0 : 1);
        });
    }

    void recordPanel()
    {
        if (has ("--with-window"))
            window();
        auto panel = std::make_shared<sc::gui::RecordPanel> (png.parent_path() / (png.stem().string() + ".settings"), has ("--inside-host"));
        panel->place ({ 0, 0, sc::gui::RecordPanel::width, sc::gui::RecordPanel::height });
        record = panel;
        if (const auto d = value ("--device"); ! d.empty())
            panel->selectDevice (d);
        if (const auto c = value ("--channels"); ! c.empty())
            panel->selectChannels (sc::record::channelsFrom (c));
        if (const auto f = value ("--folder"); ! f.empty())
            panel->setFolder (f);
        auto& p = plugin();
        panel->getInstrument = [&p] { return (int) p.instrumentChoice(); };
        panel->setInstrument = [&p] (int i) { p.setInstrument ((sc::gui::Player::Choice) i); };
        if (const auto i = value ("--instrument"); ! i.empty())
            p.setInstrument ((sc::gui::Player::Choice) instrumentNamed (i));
        panel->syncInstrument();
        if (const int k = indexOf ("--detected"); k >= 0 && k + 1 < (int) arguments.size())
        {
            const auto dev = arguments[(size_t) k + 1];
            const auto chans = sc::record::channelsFrom (k + 2 < (int) arguments.size() ? arguments[(size_t) k + 2] : std::string ("1"));
            std::cout << "panel before: " << panel->currentDevice() << " input " << sc::record::channelsText (panel->currentChannels()) << std::endl;
            panel->closeInputForTest();
            panel->detected (dev, chans);
            std::cout << "panel after: " << panel->currentDevice() << " input " << sc::record::channelsText (panel->currentChannels())
                      << ", listening " << (panel->isListening() ? "yes" : "NO") << std::endl;
            return finish (panel->isListening() ? 0 : 1);
        }
        if (const auto d = value ("--detect"); ! d.empty())
        {
            std::cout << "audio interfaces:";
            for (const auto& i : panel->interfaces())
                std::cout << " " << i;
            std::cout << std::endl;
            for (const auto& c : sc::Recorder::connections())
                std::cout << "  " << c.name << " (" << c.transport << ", " << c.inputs << " in)" << std::endl;
            std::cout << "default input: " << sc::Recorder::defaultInput() << std::endl;
            for (const auto& i : panel->interfaces())
            {
                std::vector<int> skipped;
                for (int s : sc::Recorder::skippedInputsOf (i))
                    skipped.push_back (s - 1);
                std::cout << "skipped on " << i << ": " << sc::record::channelsText (skipped) << std::endl;
            }
            std::cout << "panel opens: " << panel->currentDevice() << " input " << sc::record::channelsText (panel->currentChannels()) << std::endl;
            auto listenTo = panel->interfaces();
            if (const auto on = value ("--detect-on"); ! on.empty())
                listenTo = { on };
            panel->closeInputForTest();
            auto dialog = std::make_shared<sc::gui::DetectDialog> (listenTo);
            dialog->place ({ 0, 0, sc::gui::DetectDialog::width, sc::gui::DetectDialog::height });
            eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) ((int) (std::atof (d.c_str()) * 1000)) }, [this, panel, dialog]
            {
                dialog->tick();
                const auto& s = dialog->scannerForTest();
                for (size_t k = 0; k < s.sources().size(); ++k)
                    std::cout << "source " << s.sources()[k].device << ": " << s.sources()[k].channels << " inputs, " << s.rate ((int) k)
                              << " Hz, blocks heard " << s.detector ((int) k)->blocksHeard() << std::endl;
                for (size_t k = 0; k < s.sources().size(); ++k)
                    for (int c = 0; c < s.sources()[k].channels; ++c)
                        if (s.levelDb ((int) k, c) > -90.0f)
                            std::cout << "  " << s.sources()[k].device << " input " << (c + 1) << ": " << sc::text::fixed (s.levelDb ((int) k, c), 1) << " dB" << std::endl;
                savePng (*dialog, sibling ("-detect"));
                std::cout << "listening: " << (dialog->isListening() ? "yes" : "no") << std::endl;
                const auto f = dialog->found();
                std::cout << "found: " << (f.channels.empty() ? std::string ("nothing") : f.device + " input " + sc::record::channelsText (f.channels)) << std::endl;
                panel->detected (f.channels.empty() ? std::string() : f.device, f.channels);
                panel->refreshNow();
                std::cout << "panel after: " << panel->currentDevice() << " input " << sc::record::channelsText (panel->currentChannels())
                          << ", listening " << (panel->isListening() ? "yes" : "NO") << std::endl;
                finish (savePng (*panel, png) ? 0 : 1);
            });
            return;
        }
        const double seconds = std::atof (value ("--seconds").c_str());
        if (seconds <= 0.0)
        {
            eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) ((int) (std::atof (value ("--listen").c_str()) * 1000)) }, [this, panel]
            {
                panel->refreshNow();
                if (const int k = indexOf ("--spectrum-feed"); k >= 0 && k + 1 < (int) arguments.size())
                {   // 2.18.0: a recording (from / to seconds) fed to the spectrogram, as if played into the input
                    sc::Audio audio;
                    std::string error;
                    if (! sc::loadAudio (arguments[(size_t) k + 1], audio, error))
                    {
                        std::cout << error << std::endl;
                        return finish (1);
                    }
                    const double from = k + 2 < (int) arguments.size() ? std::atof (arguments[(size_t) k + 2].c_str()) : 0.0;
                    const double to = k + 3 < (int) arguments.size() ? std::atof (arguments[(size_t) k + 3].c_str()) : 1e9;
                    std::vector<float> mono;
                    const int a = std::clamp ((int) (from * audio.rate), 0, audio.frames()), b = std::clamp ((int) (to * audio.rate), a, audio.frames());
                    for (int i = a; i < b; ++i)
                    {
                        float v = 0.0f;
                        for (const auto& ch : audio.channels)
                            v += ch[(size_t) i];
                        mono.push_back (v / (float) std::max<size_t> (1, audio.channels.size()));
                    }
                    panel->feedSpectrumForTest (mono, audio.rate);
                }
                finish (savePng (*panel, png) ? 0 : 1);
            });
            return;
        }
        panel->startRecording();
        const bool save = has ("--save");
        eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) ((int) (seconds * 1000)) }, [this, panel, save]
        {
            panel->refreshNow();
            panel->stopRecording();
            savePng (*panel, sibling ("-stopped"));
            bool ok = true;
            if (save)
            {
                const auto f = panel->saveTake();
                std::cout << "saved: " << f.string() << std::endl;
                ok = fs::exists (f) && window().processRecordingNow (f);   // as Save and Process
                savePng (windowHost(), sibling ("-main"));
            }
            else
                panel->discardTake();
            finish (ok && savePng (*panel, png) ? 0 : 1);
        });
    }

    // 2.13.1 (the owner: "when I select a preset, play, then select another preset, pressing any key now would play both
    // sound from the new preset and the old preset"): through the window's own path, every ordered pair of presets: A
    // chosen, a key played and let go, B chosen, a key played - compared with B chosen after Clear. Steps run on a timer,
    // so the worker's results and the window's posted steps arrive as in the app.
    std::unique_ptr<eacp::Threads::Timer> switchTimer;
    std::vector<std::function<bool()>> switchSteps;   // each returns true when done (else it is tried again next tick)
    size_t switchAt = 0;
    int switchFailures = 0;
    std::vector<float> heard;
    std::vector<float> renderKey (int key, int blocksOn, int blocksAfter)
    {
        std::vector<float> all;
        float left[512] {}, right[512] {};
        float* out[2] { left, right };
        for (int b = 0; b < blocksOn + blocksAfter; ++b)
        {
            std::vector<sc::Engine::Midi> m;
            if (b == 0 && blocksOn > 0)
                m.push_back ({ 0, { 0x90, (unsigned char) key, 100 }, 3 });
            if (b == blocksOn && blocksOn > 0)
                m.push_back ({ 0, { 0x80, (unsigned char) key, 0 }, 3 });
            std::fill (std::begin (left), std::end (left), 0.0f);
            std::fill (std::begin (right), std::end (right), 0.0f);
            plugin().engine().process (out, 2, 512, m.data(), (int) m.size());
            all.insert (all.end(), std::begin (left), std::end (left));
        }
        return all;
    }
    void presetSwitchCheck()
    {
        auto& v = window();
        auto& e = plugin().engine();
        const auto entries = e.presetEntries();
        auto ready = [this, &e]
        {
            window().timerTickForTest();
            render (512, {});
            return e.takesReady() && e.hasZones() && e.document().audio != nullptr && e.currentPresetName() == pendingName;
        };
        auto settle = std::make_shared<int> (0);
        auto waitTicks = [settle] (int n) { return [settle, n] { if (++*settle < n) return false; *settle = 0; return true; }; };
        for (size_t a = 0; a < entries.size(); ++a)
            for (size_t b = 0; b < entries.size(); ++b)
            {
                if (a == b)
                    continue;
                const int key = 60;
                const auto nameA = entries[a].name, nameB = entries[b].name;
                switchSteps.push_back ([this, &v, a, nameA] { pendingName = nameA; v.choosePresetForTest ((int) a + 1); return true; });
                switchSteps.push_back (ready);
                switchSteps.push_back (waitTicks (10));
                switchSteps.push_back ([this, key] { renderKey (key, 90, 200); return true; });
                switchSteps.push_back ([this, &v, b, nameB] { pendingName = nameB; v.choosePresetForTest ((int) b + 1); return true; });
                switchSteps.push_back (ready);
                switchSteps.push_back (waitTicks (10));
                switchSteps.push_back ([this, key] { renderKey (0, 0, 300); heard = renderKey (key, 90, 0); return true; });
                // the reference: Clear, then B alone
                switchSteps.push_back ([this, &v, b, nameB] { v.clearForTest(); pendingName = nameB; v.choosePresetForTest ((int) b + 1); return true; });
                switchSteps.push_back (ready);
                switchSteps.push_back (waitTicks (10));
                switchSteps.push_back ([this, &v, key, nameA, nameB]
                {
                    renderKey (0, 0, 300);
                    const auto want = renderKey (key, 90, 0);
                    double diff = 0.0, peak = 0.0, heardPeak = 0.0;
                    for (size_t i = 0; i < want.size(); ++i)
                    {
                        diff = std::max (diff, (double) std::abs (heard[i] - want[i]));
                        peak = std::max (peak, (double) std::abs (want[i]));
                        heardPeak = std::max (heardPeak, (double) std::abs (heard[i]));
                    }
                    const bool ok = diff <= 1.0e-4 && peak > 0.001;
                    std::cout << (ok ? "ok    " : "WRONG ") << nameA << " -> " << nameB << ": peak " << heardPeak << " (alone "
                              << peak << "), largest difference " << diff << std::endl;
                    if (! ok)
                        ++switchFailures;
                    v.clearForTest();
                    return true;
                });
            }
        switchTimer = std::make_unique<eacp::Threads::Timer> ([this]
        {
            if (switchAt >= switchSteps.size())
                return;
            if (switchSteps[switchAt]())
                ++switchAt;
            if (switchAt >= switchSteps.size())
            {
                std::cout << (switchFailures == 0 ? "all ok" : std::to_string (switchFailures) + " wrong") << std::endl;
                finish (switchFailures == 0 ? 0 : 1);
            }
        }, 50);
    }
    std::string pendingName;

    // 2.20.1 (the owner: a plug-in's window must not keep the keys the host uses, above all the space bar): the same
    // preset opened in the plug-in's window inside a host and in the app's window, a note selected, then keys sent
    // through each window's own dispatch. Kept = the window used it; passed on = it went (or would go) to the host.
    // the credits window in the app's window and in a hosted one: no browser is opened, the addresses are only noted
    void aboutCheck()
    {
        hosted = std::make_unique<sc::ChopPlugin>();   // no AppSide: as inside a music app
        hosted->prepare ({ 48000.0, 512, MS::BusLayout::instrument() });
        hostedEditor = hosted->createEditor();
        auto& hostView = static_cast<sc::gui::WindowHost&> (hostedEditor->view());
        hostView.setBounds ({ 0, 0, 1280, 800 });
        hostView.resized();
        sc::gui::platform().openWebPage = [this] (const std::string& url) { opened.push_back (url); };
        aboutSteps (hostView, true, [this] { aboutSteps (windowHost(), false, [this] { finish (aboutFailures == 0 ? 0 : 1); }); });
    }

    static void clickAt (sc::gui::WindowHost& v, float x, float y)
    {
        G::MouseEvent e;
        e.pos = { x, y };
        e.type = G::MouseEventType::Down;
        v.dispatchMouseEvent (e);
        e.type = G::MouseEventType::Up;
        v.dispatchMouseEvent (e);
    }

    static bool keyKept (sc::gui::WindowHost& v, uint16_t code, const char* text)
    {
        eacp::Graphics::KeyEvent k;
        k.keyCode = code;
        k.characters = k.charactersIgnoringModifiers = text;
        k.type = eacp::Graphics::KeyEventType::Down;
        return v.dispatchKeyEvent (k);
    }

    void aboutSteps (sc::gui::WindowHost& v, bool inHost, std::function<void()> then)
    {
        namespace K = eacp::Graphics::KeyCode;
        auto expect = [this, inHost] (const std::string& what, bool ok)
        {
            std::cout << (ok ? "ok    " : "WRONG ") << (inHost ? "in a host: " : "in the app: ") << what << std::endl;
            aboutFailures += ok ? 0 : 1;
        };
        auto open = [&v] { return v.main().aboutForTest(); };
        opened.clear();
        clickAt (v, 100, 38);
        expect ("a click on NY | CHOP opens the credits", open() != nullptr);
        if (open() == nullptr)
            return then();
        const auto at = open()->placed(), name = open()->nameBoxForTest(), more = open()->moreBoxForTest();
        expect ("the panel is inside the window", at.y >= 0 && at.bottom() <= 800);
        clickAt (v, at.x + name.cx(), at.y + name.cy());
        clickAt (v, at.x + more.cx(), at.y + more.cy());
        expect ("the two links", opened == std::vector<std::string> { "https://niryaniv.com/", "https://niryaniv.com/apps/" });
        if (inHost)
        {
            expect ("Space goes on to the music app", ! keyKept (v, K::Space, " "));
            expect ("B goes on to the music app", ! keyKept (v, K::B, "b"));
        }
        clickAt (v, at.cx(), at.cy());
        eacp::Threads::callAfter (eacp::Time::MS { 100 }, [this, &v, open, expect, then, at]
        {
            expect ("a click inside leaves it open", open() != nullptr);
            clickAt (v, at.x - 60, at.cy());
            eacp::Threads::callAfter (eacp::Time::MS { 100 }, [this, &v, open, expect, then]
            {
                expect ("a click beside it closes it", open() == nullptr);
                clickAt (v, 60, 38);
                expect ("it opens again", open() != nullptr);
                expect ("Escape is kept", keyKept (v, K::Escape, ""));
                eacp::Threads::callAfter (eacp::Time::MS { 100 }, [open, expect, then]
                {
                    expect ("Escape closes it", open() == nullptr);
                    then();
                });
            });
        });
    }

    void hostKeysCheck()
    {
        // 2.21.8: Cmd-. as "cancel" (Logic's helper process) becomes a key again in a host only; the app's view, made
        // first, doesn't take it (the class of view is shared here, so it is read before the hosted one exists)
        auto takesCancel = [] (eacp::Graphics::View& v)
        { return [(__bridge NSView*) v.getHandle() respondsToSelector: @selector (cancelOperation:)] == YES; };
        const bool appTakesCancel = takesCancel (windowHost());
        hosted = std::make_unique<sc::ChopPlugin>();   // no AppSide: as inside a music app
        hosted->prepare ({ 48000.0, 512, MS::BusLayout::instrument() });
        hostedEditor = hosted->createEditor();
        auto& hostView = static_cast<sc::gui::WindowHost&> (hostedEditor->view());
        hostView.setBounds ({ 0, 0, 1280, 800 });
        hostView.resized();
        const bool hostTakesCancel = takesCancel (hostView);
        auto& appView = windowHost();
        hostView.main().choosePresetForTest (1);
        appView.main().choosePresetForTest (1);
        switchTimer = std::make_unique<eacp::Threads::Timer> ([this, &hostView, &appView, appTakesCancel, hostTakesCancel]
        {
            if (switchAt >= 100000)   // (done: the hosted window is gone, and the timer may fire once more before the app quits)
                return;
            hostView.main().timerTickForTest();
            appView.main().timerTickForTest();
            render (512, {});   // (both engines run, as in a host: the takes are handed over while they play)
            float left[512] {}, right[512] {};
            float* out[2] { left, right };
            hosted->engine().process (out, 2, 512, nullptr, 0);
            hosted->renderedForTest (1024);
            const bool ready = hosted->engine().takesReady() && plugin().engine().takesReady()
                            && ! hostView.main().busyForTest() && ! appView.main().busyForTest();
            if (++switchAt > 600)
            {
                std::cout << "WRONG the preset never became ready" << std::endl;
                finish (1);
                return;
            }
            if (! ready || switchAt < 20 || switchAt >= 100000)
                return;
            switchAt = 100000;   // (once: the timer keeps its lambda alive, so it isn't reset from inside it)
            hostView.main().selectNote (0);
            appView.main().selectNote (0);
            namespace K = eacp::Graphics::KeyCode;
            auto keep = [] (eacp::Graphics::View& v, uint16_t code, const char* text, bool down)
            {
                eacp::Graphics::KeyEvent k;
                k.keyCode = code;
                k.characters = k.charactersIgnoringModifiers = text;
                k.type = down ? eacp::Graphics::KeyEventType::Down : eacp::Graphics::KeyEventType::Up;
                return v.dispatchKeyEvent (k);
            };
            int failures = 0;
            auto expect = [&failures] (const char* what, bool kept, bool want)
            {
                std::cout << (kept == want ? "ok    " : "WRONG ") << what << ": " << (kept ? "kept" : "passed on") << std::endl;
                failures += kept == want ? 0 : 1;
            };
            expect ("in a host, Space down", keep (hostView, K::Space, " ", true), false);
            expect ("in a host, Space up", keep (hostView, K::Space, " ", false), false);
            expect ("in a host, the cancel command (Cmd-. in a helper process)", hostTakesCancel, true);
            expect ("in the app, the cancel command (as before)", appTakesCancel, false);
            expect ("in a host, B (unused) down", keep (hostView, K::B, "b", true), false);
            expect ("in a host, A (plays a note) down", keep (hostView, K::A, "a", true), true);
            expect ("in a host, A up", keep (hostView, K::A, "a", false), true);
            expect ("in a host, Down arrow (next note)", keep (hostView, K::DownArrow, "", true), true);
            expect ("in the app, Space down (the preview)", keep (appView, K::Space, " ", true), true);
            keep (appView, K::Space, " ", true);   // (stops the preview again)
            // 2.21.2: a key struck in a host shows as playing when it is heard (heardWait later: here the host says its
            // delay compensation is 0.3 s); in the app at once
            for (int i = 0; i < 400; ++i)   // (what the key checks played dies away)
            {
                hosted->engine().process (out, 2, 512, nullptr, 0);
                plugin().engine().process (out, 2, 512, nullptr, 0);
            }
            hosted->hostLatency (0.3);
            auto secondsUntilShown = [&] (sc::ChopPlugin& p, sc::gui::MainView& v)
            {
                using Clock = std::chrono::steady_clock;
                auto settle = Clock::now() + std::chrono::milliseconds (600);   // (the readings of the silence)
                while (Clock::now() < settle)
                {
                    p.renderedForTest (1024);
                    v.timerTickForTest();
                    std::this_thread::sleep_for (std::chrono::milliseconds (5));
                }
                p.engine().playKey (52, 100);
                p.engine().process (out, 2, 512, nullptr, 0);
                const auto start = Clock::now();
                auto passed = [&] { return std::chrono::duration<double> (Clock::now() - start).count(); };
                for (v.timerTickForTest(); v.playingForTest() < 0 && passed() < 3.0; v.timerTickForTest())
                    std::this_thread::sleep_for (std::chrono::milliseconds (5));
                return passed();
            };
            const double inHost = secondsUntilShown (*hosted, hostView.main()), inApp = secondsUntilShown (plugin(), appView.main());
            const double wait = hosted->heardWait;
            const bool timed = wait > 0.3 && std::abs (inHost - wait) < 0.03 && inApp < 0.02;
            std::cout << (timed ? "ok    " : "WRONG ") << "a key is shown after " << inHost << " s in a host (blocks of 1024, the host says 0.3 s: "
                      << wait << " expected), " << inApp << " in the app" << std::endl;
            failures += timed ? 0 : 1;
            std::cout << (failures == 0 ? "all ok" : std::to_string (failures) + " wrong") << std::endl;
            hostedEditor = {};   // (the hosted window and plug-in closed before the app quits)
            hosted.reset();
            finish (failures == 0 ? 0 : 1);
        }, 50);
    }
    std::unique_ptr<sc::ChopPlugin> hosted;
    MS::OwningPointer<MS::Editor> hostedEditor;

    void presetMenuCheck()
    {
        // 0.36.0: every preset chosen through the menu's own path from another one, a timer tick, then exactly its
        // category marked and the preset ticked; choosing it again reloads it
        auto& v = window();
        auto& e = plugin().engine();
        const auto entries = e.presetEntries();
        int failures = 0;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& entry = entries[i];
            const auto& other = entries[(i + 1) % entries.size()];
            v.choosePresetForTest ((int) ((i + 1) % entries.size()) + 1);
            v.timerTickForTest();
            v.choosePresetForTest ((int) i + 1);
            v.timerTickForTest();
            int marked = 0;
            const auto menu = v.presetMenuForTest (marked);
            std::vector<std::string> ticked, tickedPresets;
            for (const auto& item : menu)
            {
                if (item.ticked)
                    ticked.push_back (item.text);
                for (const auto& p : item.sub)
                    if (p.ticked)
                        tickedPresets.push_back (p.text);
            }
            const int before = e.presetsVersion();
            v.choosePresetForTest ((int) i + 1);   // the same again: a reload
            const bool reloaded = e.presetsVersion() != before && e.currentPresetName() == entry.name;
            const bool ok = e.currentPresetName() == entry.name && ticked == std::vector<std::string> { entry.category }
                            && tickedPresets == std::vector<std::string> { entry.name } && reloaded;
            failures += ok ? 0 : 1;
            std::cout << (ok ? "ok    " : "FAIL  ") << entry.category << ": " << entry.name << " (from " << other.name << "): ticked "
                      << (ticked.empty() ? "-" : ticked[0]) << " / " << (tickedPresets.empty() ? "-" : tickedPresets[0])
                      << (reloaded ? ", reloads" : ", NO RELOAD") << "\n";
        }
        std::cout << entries.size() << " presets, " << failures << " failures\n";
        finish (failures == 0 && ! entries.empty() ? 0 : 1);
    }

    void progressSnapshot()
    {
        auto& v = window();
        v.openFile (arguments[1]);
        eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) (std::atoi (arguments[3].c_str())) }, [this]
        {
            window().timerTickForTest();
            std::cout << "at the snapshot: " << (window().progressShownForTest() ? "progress shown" : "no progress bar") << "\n";
            savePng (windowHost(), png);
            waitDone();
        });
    }

    void waitDone()
    {
        eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) (50) }, [this]
        {
            window().timerTickForTest();
            if (window().busyForTest())
                return waitDone();
            std::cout << "done: " << (window().progressShownForTest() ? "progress STILL shown" : "progress gone") << "\n";
            savePng (windowHost(), sibling ("-done"));
            finish (0);
        });
    }

    fs::path png;
    std::unique_ptr<sc::ChopPlugin> chop;
    std::unique_ptr<sc::gui::WindowHost> host;
    std::shared_ptr<sc::gui::RecordPanel> record;
};

bool isSnapshotMode()
{
    if (arguments.empty())
        return false;
    for (const char* m : { "--snapshot", "--record-panel", "--progress-snapshot", "--preset-menu-check", "--preset-switch-check", "--host-keys-check", "--about-check", "--icon", "--text-metrics" })
        if (arguments[0] == m)
            return true;
    return false;
}
} // namespace

int main (int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
        if (std::string a (argv[i]); ! a.starts_with ("-psn_"))   // (an old Finder launch argument)
            arguments.push_back (a);
    if (isSnapshotMode())
    {
        MS::setCurrentPluginFormat (MS::PluginFormat::Standalone);
        return eacp::Apps::run<Snapshots>();
    }
    installOpenHandler();
    return eacp::Apps::run<ChopApp>();
}
