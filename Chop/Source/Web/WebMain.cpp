// Chop for the web (2.10.0): the page's shell around Chop's own window (Source/Gui) and engine, as Source/Shell is the
// Mac's. Built by Web/CMakeLists.txt (Tools/build_web.sh) with Emscripten; eacp draws the window on the page's canvas
// with WebGPU. What it adds for the browser:
//   - the player (parameters as atomics: the audio thread reads them) and the engine's host;
//   - sound: Emscripten's Wasm Audio Worklet - the browser's audio thread runs Engine::process on the shared memory;
//   - MIDI: Web MIDI, raw bytes into a lock-free ring the audio thread drains (an input chosen in the window, or all);
//   - the window's platform (gui::Platform): a worker's call handed to the page's thread (eacp's callAsync is one-thread
//     on the web), Open through the page's file input, written folders downloaded as zip files, no folder choosing,
//     no Auto Detect;
//   - files dropped on the page opened; the home folder kept in the browser (IndexedDB, synced by the page).
// Everything compiled with -pthread: eacp itself still runs on the page's thread (it starts no threads on the web);
// Chop's engine and window start theirs as Web Workers.

#include "Gui/Host.h"
#include "Gui/Player.h"
#include "Gui/Platform.h"
#include "Web/WebAudio.h"
#include <SampleCore/Files.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Timer.h>
#include <emscripten/em_asm.h>
#include <emscripten/em_js.h>
#include <emscripten/threading.h>
#include <emscripten/webaudio.h>
#include <array>
#include <atomic>
#include <fstream>
#include <thread>
#include <map>

namespace
{
    // --- the window's thread ---
    void runOnPage (void* p)
    {
        auto* f = static_cast<std::function<void()>*> (p);
        eacp::Threads::callAsync (*f);
        delete f;
    }

    void toPage (std::function<void()> f)
    {
        if (emscripten_is_main_runtime_thread())
            eacp::Threads::callAsync (std::move (f));
        else
            emscripten_async_run_in_main_runtime_thread (EM_FUNC_SIG_VI, runOnPage, new std::function<void()> (std::move (f)));
    }

    // --- MIDI from the page into the audio thread ---
    constexpr int ringSize = 2048;
    std::array<sc::Engine::Midi, ringSize> ring;
    std::atomic<int> ringWrite { 0 }, ringRead { 0 };

    // the page's MIDI inputs ("id\tname" lines) and the one chosen ("*" all, "" none)
    EM_JS (char*, pageMidiInputs, (), {
        const list = (Module.chopMidi && Module.chopMidi.list) ? Module.chopMidi.list() : "";
        return stringToNewUTF8 (list);
    });
    EM_JS (void, pageChooseMidi, (const char* id), { if (Module.chopMidi) Module.chopMidi.choose (UTF8ToString (id)); });
    EM_JS (void, pageTitle, (const char* t), { document.title = UTF8ToString (t); });

    struct WebPlayer final : sc::Engine::Host, sc::gui::Player
    {
        std::array<std::atomic<float>, sc::params::count> values;
        std::string midiChoice = "*";
        sc::Engine eng { *this };

        WebPlayer()
        {
            for (int p = 0; p < sc::params::count; ++p)
                values[(size_t) p] = sc::params::info ((sc::params::Id) p).def;
            // as the Mac app: only the instrument is remembered between visits
            if (const auto v = sc::Settings().get ("instrument"); ! v.empty())
                values[(size_t) sc::params::instrument] = (float) std::atof (v.c_str());
        }
        // Engine::Host and Player
        float param (sc::params::Id p) const override { return values[(size_t) p].load(); }
        void setParam (sc::params::Id p, float v) override
        {
            values[(size_t) p] = v;
            if (p == sc::params::instrument)
                sc::Settings().set ("instrument", std::to_string ((int) std::lround (v)));
        }
        void post (std::function<void()> f) override { toPage (std::move (f)); }
        bool onMessageThread() const override { return emscripten_is_main_runtime_thread(); }
        bool editorOpen() const override { return true; }
        sc::Engine& engine() override { return eng; }
        void beginEdit (sc::params::Id) override {}
        void endEdit (sc::params::Id) override {}
        bool insideHost() const override { return false; }
        bool canChooseMidi() const override { return true; }
        std::vector<MidiPort> midiInputs() const override
        {
            std::vector<MidiPort> ports;
            char* text = pageMidiInputs();
            std::string all (text != nullptr ? text : "");
            free (text);
            size_t at = 0;
            while (at < all.size())
            {
                auto end = all.find ('\n', at);
                const auto line = all.substr (at, end == std::string::npos ? std::string::npos : end - at);
                if (const auto tab = line.find ('\t'); tab != std::string::npos)
                    ports.push_back ({ line.substr (0, tab), line.substr (tab + 1) });
                if (end == std::string::npos)
                    break;
                at = end + 1;
            }
            return ports;
        }
        std::string midiInput() const override { return midiChoice; }
        void setMidiInput (const std::string& id) override { midiChoice = id; pageChooseMidi (id.c_str()); }
        void setTitle (const std::string& t) override { pageTitle (t.c_str()); }
    };

    WebPlayer& player() { static WebPlayer p; return p; }
    sc::gui::WindowHost* window = nullptr;

    // --- sound ---
    bool render (int, const AudioSampleFrame*, int numOutputs, AudioSampleFrame* outputs, int, const AudioParamFrame*, void*)
    {
        static sc::Engine::Midi midi[128];
        int n = 0;
        for (int r = ringRead.load(); r != ringWrite.load() && n < 128; r = (r + 1) % ringSize)
        {
            midi[n++] = ring[(size_t) r];
            ringRead = (r + 1) % ringSize;
        }
        if (numOutputs < 1)
            return true;
        auto& o = outputs[0];
        const int frames = o.samplesPerChannel;
        float* ch[2] { o.data, o.numberOfChannels > 1 ? o.data + frames : o.data };
        player().engine().process (ch, std::min (2, o.numberOfChannels), frames, midi, n);
        return true;
    }

    alignas (16) uint8_t audioStack[64 * 1024];

    void outputReady (EMSCRIPTEN_WEBAUDIO_T context, bool ok, void*)
    {
        if (! ok)
            return;
        int outs[1] { 2 };
        EmscriptenAudioWorkletNodeCreateOptions o { .numberOfInputs = 0, .numberOfOutputs = 1, .outputChannelCounts = outs };
        auto node = emscripten_create_wasm_audio_worklet_node (context, "chop-output", &o, &render, nullptr);
        emscripten_audio_node_connect (node, context, 0, 0);
        chopweb::audioReady (context);   // the recorder's processor too (WebAudio.h)
    }

    void threadReady (EMSCRIPTEN_WEBAUDIO_T context, bool ok, void*)
    {
        if (! ok)
            return;
        WebAudioWorkletProcessorCreateOptions o { .name = "chop-output" };
        emscripten_create_wasm_audio_worklet_processor_async (context, &o, &outputReady, nullptr);
    }

    // --- Chop's window in the page's window (as the Mac app puts it in its own) ---
    struct ChopApp
    {
        explicit ChopApp (const eacp::Graphics::WindowOptions& options) : window (host, options)
        {
            ::window = &host;
        }
        sc::gui::WindowHost host { player() };
        eacp::Graphics::Window window;
        // 2.13.1: the engine's housekeeping twice a second, as the Mac's plug-in does (old sample sets freed off the
        // audio thread, presets rescanned, the reverb following the instrument); the web had never run it
        eacp::Threads::Timer idle { [] { player().engine().idle(); }, 2 };
    };
}

namespace chopweb
{
    EMSCRIPTEN_WEBAUDIO_T context = 0;
    EMSCRIPTEN_WEBAUDIO_T audioContext() { return context; }
}

// --- called by the page ---
extern "C"
{
    // one raw MIDI message (Web MIDI, already filtered to the chosen input)
    EMSCRIPTEN_KEEPALIVE void chopMidi (int b0, int b1, int b2, int size)
    {
        const int w = ringWrite.load(), next = (w + 1) % ringSize;
        if (next == ringRead.load())
            return;   // full: dropped
        ring[(size_t) w] = { 0, { (unsigned char) b0, (unsigned char) b1, (unsigned char) b2 }, size };
        ringWrite = next;
    }
    // a file the page put in the file system (Open, or dropped): opened in the window
    EMSCRIPTEN_KEEPALIVE void chopOpen (const char* path)
    {
        if (window != nullptr)
            window->main().openFile (path);
    }
    // the page's answer to chooseAudioFile
    EMSCRIPTEN_KEEPALIVE 
void chopChosen (const char* path);
}

namespace
{
    std::function<void (const std::filesystem::path&)> pendingChoice;

    EM_JS (void, pageChooseFile, (), { Module.chopWeb.chooseFile(); });
    EM_JS (void, pageSaveFolder, (const char* folder, int token), { Module.chopWeb.saveFolder (UTF8ToString (folder), token); });
    std::map<int, std::function<void (const std::string&)>> pendingSaves;
    int nextSave = 1;
    EM_JS (void, pageDownloadFolder, (const char* folder), { Module.chopWeb.downloadFolder (UTF8ToString (folder)); });
    // 2.19.1: the empty window's links, in a new tab (called from the click itself, so the browser allows it)
    EM_JS (void, pageOpenLink, (const char* url), { window.open (UTF8ToString (url), '_blank', 'noopener'); });
    // 2.21.1: a wheel the window didn't use scrolls the page (a browser window lower than Chop's least height)
    EM_JS (void, pageScroll, (float points), { window.scrollBy (0, points); });
}

// the page's answer to a folder saved (deliverWritten): where it went, or why not
extern "C" EMSCRIPTEN_KEEPALIVE void chopSaved (int token, const char* where)
{
    if (const auto it = pendingSaves.find (token); it != pendingSaves.end())
    {
        auto done = std::move (it->second);
        pendingSaves.erase (it);
        done (where != nullptr ? where : "");
    }
}

void chopChosen (const char* path)
{
    if (auto f = std::exchange (pendingChoice, {}); f && path != nullptr && *path != 0)
        f (path);
}

int main()
{
    auto& p = sc::gui::platform();
    p.toPage = toPage;
    p.chooseAudioFile = [] (std::function<void (const std::filesystem::path&)> done) { pendingChoice = std::move (done); pageChooseFile(); };
    p.canChooseFolders = false;
    p.canAutoDetect = false;
    p.reveal = [] (const std::filesystem::path& what)
    {
        // a written folder (or the folder of a written file) downloaded as one zip
        std::error_code ec;
        const auto folder = std::filesystem::is_directory (what, ec) ? what : what.parent_path();
        pageDownloadFolder (folder.string().c_str());
    };
    p.revealLabel = "Download";
    p.openLink = [] (const std::string& url) { pageOpenLink (url.c_str()); };   // 2.19.1: PLAYING and the links in the empty window
    p.openWebPage = p.openLink;
    p.scrollPage = [] (float points) { pageScroll (points); };
    // About: the web version's licences, a file beside the page (Tools/build_web.sh makes it)
    p.licencesNote = "Their licences: Credits and Licenses.txt, beside this page (click to open).";
    p.licencesUrl = "credits-and-licenses.txt";
    // Write (the owner): the files go to the computer as one zip, where chosen each time; no preset
    p.writeMakesPresets = false;
    // (the owner: one zip at a time, straight to the folder chosen - Downloads too)
    p.writeLocationText = "After Write, choose where to save them, as one zip file";
    p.deliverWritten = [] (const std::filesystem::path& folder, std::function<void (const std::string&)> done)
    {
        const int token = nextSave++;
        pendingSaves[token] = std::move (done);
        pageSaveFolder (folder.string().c_str(), token);
    };

    chopweb::context = emscripten_create_audio_context (nullptr);
    player().engine().prepare (emscripten_audio_context_sample_rate (chopweb::context), 128);
    emscripten_start_wasm_audio_worklet_thread_async (chopweb::context, audioStack, sizeof (audioStack), &threadReady, nullptr);
    EM_ASM ({ Module.chopWeb.audioStarted (emscriptenGetAudioObject ($0)); }, chopweb::context);

    auto options = eacp::Graphics::WindowOptions {};
    options.title = "Chop";
    options.width = 1280;
    options.height = 800;
    return eacp::Apps::run<ChopApp> (options);
}
