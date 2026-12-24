// Mug Synth for the web: the page's shell around Mug's own plug-in (MugSynthMS) and panel (MugEditorMS), as the Audio
// Unit is the Mac's. Modelled on Chop's web shell (DEV/Chop/Source/Web/WebMain.cpp). Built by Web/CMakeLists.txt
// (Tools/build_web.sh) with Emscripten; eacp draws the panel on the page's canvas with WebGPU. What it adds:
//   - sound: Emscripten's Wasm Audio Worklet: the browser's audio thread runs the plug-in's process() on the shared
//     memory, 128 frames at a time, as a host's audio thread would;
//   - MIDI: Web MIDI in the page -> raw bytes into a lock-free ring -> the plug-in's MIDI input at the next block
//     (every input, like the standalone's "all inputs"; the page decides which tab plays);
//   - the computer keyboard: A W S E D F T G Y H U J K O L P ; ' play C3 .. F4, Z / X octave, C / V velocity
//     (the scheme Chop's window uses), only while no dialog is typing;
//   - for the phone and iPad page (touch.js; the desktop page doesn't use them): the sound's output node handed to the page
//     (its stereo picture), the preset's name, the next / previous preset in menu order, the panel's window hidden while
//     that page shows (mugShowPanel), and in WebTouch.h the parameters, presets and live readings its controls need;
//   - the sound kept between visits: the plug-in's session state in the browser's storage (IndexedDB, synced by the
//     page), like a song; User presets live there too (their usual folder under the page's home folder).
// Everything compiled with -pthread (the worklet's shared memory); eacp runs on the page's thread.

#include "MS/MugSynthMS.h"
#include "MS/MugEditorMS.h"
#include "Presets.h"

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/Core/Threads/Timer.h>
#include <emscripten/em_asm.h>
#include <emscripten/em_js.h>
#include <emscripten/threading.h>
#include <emscripten/webaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
namespace MS = MakeASound;
namespace ui = eacp::Graphics;
using mug::ms::MugSynthMS;
using mug::ms::MugEditorMS;

// --- MIDI from the page (and the computer keyboard) into the audio thread ---
struct RawMidi { unsigned char b[3]; int size; };
constexpr int ringSize = 2048;
std::array<RawMidi, ringSize> ring;
std::atomic<int> ringWrite { 0 }, ringRead { 0 };

void pushMidi (int b0, int b1, int b2, int size)
{
    const int w = ringWrite.load(), next = (w + 1) % ringSize;
    if (next == ringRead.load())
        return;   // full: dropped
    ring[(size_t) w] = { { (unsigned char) b0, (unsigned char) b1, (unsigned char) b2 }, size };
    ringWrite = next;
}

// --- the plug-in, as a host holds it ---
MugSynthMS& plugin() { static MugSynthMS p; return p; }
MS::ProcessContext context;
constexpr int maxBlock = 1024;
float left[maxBlock], right[maxBlock];

bool render (int, const AudioSampleFrame*, int numOutputs, AudioSampleFrame* outputs, int, const AudioParamFrame*, void*)
{
    if (numOutputs < 1)
        return true;
    auto& o = outputs[0];
    const int frames = std::min (o.samplesPerChannel, maxBlock);
    context.clearMidi();
    for (int r = ringRead.load(); r != ringWrite.load(); r = (r + 1) % ringSize)
    {
        const auto& m = ring[(size_t) r];
        if (const auto e = MS::MIDI::convertMidi (m.b, m.size, 0))
            context.mainMidiIn().add (*e);
        ringRead = (r + 1) % ringSize;
    }
    float* channels[2] { left, right };
    context.outputs[0] = MS::Buffer (channels, 2, frames);
    plugin().process (context);
    // the worklet's output is planar: channel 0, then channel 1
    std::copy (left, left + frames, o.data);
    if (o.numberOfChannels > 1)
        std::copy (right, right + frames, o.data + o.samplesPerChannel);
    return true;
}

alignas (16) uint8_t audioStack[64 * 1024];

void outputReady (EMSCRIPTEN_WEBAUDIO_T audio, bool ok, void*)
{
    if (! ok)
        return;
    int outs[1] { 2 };
    EmscriptenAudioWorkletNodeCreateOptions o { .numberOfInputs = 0, .numberOfOutputs = 1, .outputChannelCounts = outs };
    auto node = emscripten_create_wasm_audio_worklet_node (audio, "mug-output", &o, &render, nullptr);
    emscripten_audio_node_connect (node, audio, 0, 0);
    EM_ASM ({ if (Module.mugWeb.outputReady) Module.mugWeb.outputReady (emscriptenGetAudioObject ($0)); }, node);
}

void threadReady (EMSCRIPTEN_WEBAUDIO_T audio, bool ok, void*)
{
    if (! ok)
        return;
    WebAudioWorkletProcessorCreateOptions o { .name = "mug-output" };
    emscripten_create_wasm_audio_worklet_processor_async (audio, &o, &outputReady, nullptr);
}

// --- the sound kept between visits (the page syncs the home folder to IndexedDB) ---
std::filesystem::path sessionFile()
{
    const char* home = std::getenv ("HOME");
    return std::filesystem::path (home != nullptr ? home : "/home/web_user") / "Mug Synth" / "session.json";
}

std::string readFile (const std::filesystem::path& p)
{
    std::ifstream f (p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// --- the computer keyboard ---
class TypingKeys final : public ui::WindowInputListener
{
public:
    std::function<bool()> blocked;   // a dialog is typing: the keys are its own

    void windowKeyEvent (const ui::KeyEvent& e) override
    {
        namespace K = ui::KeyCode;
        if (e.type == ui::KeyEventType::Up)
        {
            release (e.keyCode);
            return;
        }
        if (e.isRepeat || e.modifiers.command || e.modifiers.control || e.modifiers.alt || (blocked && blocked()))
            return;
        if (e.keyCode == K::Z || e.keyCode == K::X)
        {
            base = std::clamp (base + (e.keyCode == K::Z ? -12 : 12), 0, 108);
            return;
        }
        if (e.keyCode == K::C || e.keyCode == K::V)
        {
            static constexpr int steps[] { 1, 20, 40, 60, 80, 100, 127 };
            int i = (int) (std::find (std::begin (steps), std::end (steps), velocity) - std::begin (steps));
            i = std::clamp (i + (e.keyCode == K::C ? -1 : 1), 0, 6);
            velocity = steps[i];
            return;
        }
        const int semitone = semitoneFor (e.keyCode);
        if (semitone < 0 || e.keyCode >= held.size() || held[e.keyCode] >= 0)
            return;
        const int note = std::min (127, base + semitone);
        held[e.keyCode] = note;
        pushMidi (0x90, note, velocity, 3);
    }

    void windowActivationChanged (bool isKey) override
    {
        if (! isKey)
            allOff();
    }

    void allOff()
    {
        for (auto& n : held)
            if (n >= 0)
            {
                pushMidi (0x80, n, 0, 3);
                n = -1;
            }
    }

private:
    int base = 60;        // A plays C3 (Mug's names: middle C = C3)
    int velocity = 100;
    std::array<int, 128> held = [] { std::array<int, 128> a; a.fill (-1); return a; }();

    static int semitoneFor (uint16_t code)
    {
        namespace K = ui::KeyCode;
        static constexpr uint16_t keys[] { K::A, K::W, K::S, K::E, K::D, K::F, K::T, K::G, K::Y, K::H, K::U, K::J,
                                           K::K, K::O, K::L, K::P, K::Semicolon, K::Quote };
        for (int i = 0; i < (int) std::size (keys); ++i)
            if (keys[i] == code)
                return i;
        return -1;
    }

    void release (uint16_t code)
    {
        if (code < held.size() && held[code] >= 0)
        {
            pushMidi (0x80, held[code], 0, 3);
            held[code] = -1;
        }
    }
};

// the page's window holds the panel, as the Mac's standalone puts an editor in its window
struct NoResize final : MS::EditorHost
{
    bool resizeEditor (MS::EditorSize) override { return false; }
    bool drawsResizeHandle() const override { return false; }
};

TypingKeys* typing = nullptr;
struct MugApp;
MugApp* app = nullptr;   // the panel's window (the tablet page hides it while its keyboard is showing)

struct MugApp
{
    explicit MugApp (const ui::WindowOptions& options) : window (editor->view(), options)
    {
        keys.blocked = [this] { return panel != nullptr && panel->openDialog() == MugEditorMS::Dialog::name; };
        typing = &keys;
        app = this;
        window.events.input.addListener (keys);
        editor->setHost (&host);
        editor->onAttached();
    }
    ~MugApp()
    {
        typing = nullptr;
        app = nullptr;
        window.events.input.removeListener (keys);
        editor->onRemoved();
        editor->setHost (nullptr);
    }

    MS::OwningPointer<MS::Editor> editor = plugin().createEditor();
    MugEditorMS* panel = dynamic_cast<MugEditorMS*> (editor.get());
    NoResize host;
    TypingKeys keys;
    ui::Window window;

    // the sound as it is now, kept for the next visit when it changed (the page writes it to IndexedDB)
    std::string lastSaved;
    eacp::Threads::Timer keep { [this] { saveSession(); }, 1 };

    void saveSession()
    {
        auto s = plugin().saveState (MS::StateContext::Session);
        if (s == lastSaved)
            return;
        std::error_code ec;
        std::filesystem::create_directories (sessionFile().parent_path(), ec);
        std::ofstream (sessionFile(), std::ios::binary | std::ios::trunc) << s;
        lastSaved = std::move (s);
    }
};
} // namespace

#include "WebTouch.h"

// --- called by the page ---
extern "C"
{
    // one raw MIDI message (Web MIDI)
    EMSCRIPTEN_KEEPALIVE void mugMidi (int b0, int b1, int b2, int size) { pushMidi (b0, b1, b2, size); }

    // another tab took the keyboard, or the page is hidden: let every note go
    EMSCRIPTEN_KEEPALIVE void mugAllNotesOff()
    {
        if (typing != nullptr)
            typing->allOff();
        for (int ch = 0; ch < 16; ++ch)
            pushMidi (0xB0 | ch, 123, 0, 3);
    }

    // the phone / iPad page: Mug's panel shown (an iPad's FULL PANEL) or hidden (all the rest of the time). A hidden eacp window draws
    // nothing, so the page's thread stays free for the touches. The desktop page never calls it.
    // 1 when done, 0 while the panel doesn't exist yet (the page tries again)
    EMSCRIPTEN_KEEPALIVE int mugShowPanel (int shown)
    {
        if (app == nullptr)
            return 0;
        app->window.setVisible (shown != 0);
        return 1;
    }

    // the tablet page's first visit starts on this factory preset (by name) instead of Twin Horizons; 0 if there is none
    EMSCRIPTEN_KEEPALIVE int mugChoosePreset (const char* name)
    {
        const int i = name != nullptr ? mug::presetIndex (name) : -1;
        if (i < 0)
            return 0;
        plugin().setCurrentProgram (i);
        return 1;
    }

    // the preset shown on the tablet page: a User preset's name, else the factory preset's "Category: Name"
    EMSCRIPTEN_KEEPALIVE const char* mugPresetName()
    {
        static std::string name;
        auto& p = plugin();
        name = ! p.currentUserPreset().empty() ? "User: " + p.currentUserPreset() : p.programName (p.currentProgram());
        if (p.isModifiedSincePresetLoad())
            name += " *";
        return name.c_str();
    }

    // the next (+1) or previous (-1) factory preset in the PRESET menu's order (categories, then each one's order)
    EMSCRIPTEN_KEEPALIVE void mugStepPreset (int step)
    {
        std::vector<int> order;
        for (const auto& category : mug::presetCategories())
            for (int i : mug::presetMenuOrder (category))
                order.push_back (i);
        if (order.empty())
            return;
        auto& p = plugin();
        const auto at = std::find (order.begin(), order.end(), p.currentProgram());
        const int here = at == order.end() ? -1 : (int) (at - order.begin());
        const int n = (int) order.size();
        const int next = here < 0 ? 0 : ((here + step) % n + n) % n;
        p.setCurrentProgram (order[(size_t) next]);
    }
}

int main()
{
    // the last visit's sound (a new visitor starts on Twin Horizons, as a new instance does)
    std::error_code ec;
    if (std::filesystem::exists (sessionFile(), ec))
        if (const auto s = readFile (sessionFile()); ! s.empty())
            plugin().loadState (s, MS::StateContext::Session);

    const auto audio = emscripten_create_audio_context (nullptr);
    MS::ProcessSpec spec;
    spec.sampleRate = emscripten_audio_context_sample_rate (audio);
    spec.maxBlockSize = maxBlock;
    spec.layout = MS::BusLayout::instrument();
    plugin().prepare (spec);
    context.prepare (spec.layout);
    emscripten_start_wasm_audio_worklet_thread_async (audio, audioStack, sizeof (audioStack), &threadReady, nullptr);
    EM_ASM ({ Module.mugWeb.audioStarted (emscriptenGetAudioObject ($0)); }, audio);

    auto options = ui::WindowOptions {};
    options.title = "Mug Synth";
    options.width = 1096;
    options.height = 628;
    return eacp::Apps::run<MugApp> (options);
}
