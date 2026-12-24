// Deep's offline tests: the plug-in driven as a host drives it. Run by Tools/build.sh.
#include "DeepPlugin.h"
#include "DeepEditor.h"
#include "KnobEffect.h"
#include "Wav.h"
#include <tuple>
#include <chrono>
#include "Help.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <new>

static bool counting = false;
static int allocations = 0;
void* operator new (std::size_t n)
{
    if (counting) ++allocations;
    if (void* p = std::malloc (n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
#define CHECK_NEAR(a, b, tol) do { ++checks; const double va = (a), vb = (b); if (! (std::abs (va - vb) <= (tol))) { ++failed; std::printf ("FAILED line %d: %s = %g, expected %g\n", __LINE__, #a, va, vb); } } while (0)
constexpr double pi = 3.14159265358979323846;

namespace
{
using Audio = std::vector<std::vector<float>>;

struct Host
{
    deep::DeepPlugin plugin;
    MakeASound::ProcessContext context;
    double rate;
    std::map<std::string, MakeASound::Parameter*> byPath;
    // (opened: as a music app opens Deep, at the bass-guitar start; else at the sung-bass start, Settings {}, which the
    // tests of the sound were written for)
    explicit Host (int channels = 1, double r = 48000.0, bool opened = false) : rate (r)
    {
        auto layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        CHECK (plugin.acceptsLayout (layout));
        plugin.parameters().forEach ([this] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                                     { byPath[std::string (id)] = &p; });
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 512;
        spec.layout = layout;
        plugin.prepare (spec);
        context.prepare (layout);
        if (! opened) for (const auto& [path, v] : deep::DeepPlugin::valuesOf (deep::Settings {})) set (path, v);
    }
    void set (const std::string& path, float plain) { auto it = byPath.find (path); CHECK (it != byPath.end()); if (it != byPath.end()) it->second->setValue (plain); }
    void neutral()   // everything that changes the sound off
    {
        for (const char* p : { "Bass/Sub", "Bass/Boom", "Bass/Harmonics", "Bass/Smooth", "Bass/Octave", "Tone/Mud", "Tone/Highs", "Tone/Tone", "Level/Even notes" }) set (p, 0);
        set ("Tone/Low cut", 20);
    }
    Audio run (Audio ch, int block = 300, const std::function<void (int)>& between = {})
    {
        const int n = (int) ch[0].size(), c = (int) ch.size();
        for (int pos = 0; pos < n; pos += block)
        {
            const int len = std::min (block, n - pos);
            float* io[2] { ch[0].data() + pos, ch[(size_t) c - 1].data() + pos };
            context.inputs[0] = MakeASound::Buffer (io, c, len);
            context.outputs[0] = MakeASound::Buffer (io, c, len);
            plugin.process (context);
            if (between) between (pos);
        }
        return ch;
    }
};

Audio note (double f, std::vector<double> amps, int channels = 1, int n = 96000, double rate = 48000)
{
    Audio a ((size_t) channels, std::vector<float> ((size_t) n));
    for (int i = 0; i < n; ++i)
    {
        double v = 0;
        for (size_t h = 0; h < amps.size(); ++h) v += amps[h] * std::sin (2 * pi * f * (double) (h + 1) * i / rate + 0.7 * (double) h);
        for (auto& c : a) c[(size_t) i] = (float) v;
    }
    return a;
}

double levelAt (const std::vector<float>& x, double f, double rate = 48000)   // dB of a sine at f, the last 24000 samples
{
    double re = 0, im = 0;
    const int n = 24000, from = (int) x.size() - n;
    for (int i = 0; i < n; ++i)
    {
        const double v = x[(size_t) (from + i)] * (1 - std::cos (2 * pi * i / n));
        re += v * std::cos (2 * pi * f * i / rate);
        im += v * std::sin (2 * pi * f * i / rate);
    }
    return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / n + 1e-12);
}
double peak (const Audio& a) { float p = 0; for (auto& c : a) for (float v : c) p = std::max (p, std::abs (v)); return p; }
bool finite (const Audio& a) { for (auto& c : a) for (float v : c) if (! std::isfinite (v)) return false; return true; }
} // namespace

// DeepTests look <in.wav> <seconds in>: what the panel shows of a real track with each knob in hand (pictures beside the tests')
static int look (const char* file, double from)
{
    wav::Audio in;
    if (! wav::readWav (file, in)) return 1;
    Host h;
    deep::DeepEditor editor (h.plugin);
    Audio part;
    const int start = (int) (from * in.rate), n = (int) (2.0 * in.rate);
    for (const auto& [path, value, name] : { std::tuple { "Bass/Sub", 90.0f, "sub" }, { "Bass/Boom", 90.0f, "boom" }, { "Bass/Harmonics", 70.0f, "harmonics" }, { "Bass/Smooth", 60.0f, "smooth" },
                                             { "Tone/Tone", 5.0f, "tone" }, { "Tone/Highs", -12.0f, "highs" }, { "Tone/Mud", -7.0f, "mud" }, { "Level/Even notes", 70.0f, "even" } })
    {
        part.assign (1, std::vector<float> (in.ch[0].begin() + start, in.ch[0].begin() + start + n));
        editor.turnKnob (path, value);
        h.run (part, 320, [&] (int pos) { if (pos % 1600 == 0) editor.tick (1600.0f / 48000.0f); });
        const auto png = editor.snapshotPNG (2.0f);
        std::ofstream (std::filesystem::path (DEEP_TEST_OUTPUT) / ("look-" + std::string (name) + ".png"), std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        editor.letGo (path);
        for (const auto& [p, v] : deep::DeepPlugin::valuesOf ({})) h.set (p, v);
    }
    return 0;
}

int main (int argc, char** argv)
{
    if (argc == 4 && std::string (argv[1]) == "look") return look (argv[2], std::atof (argv[3]));
    // never the user's own presets
    const std::filesystem::path userFolder = std::filesystem::path (DEEP_TEST_OUTPUT) / "user presets", trashFolder = std::filesystem::path (DEEP_TEST_OUTPUT) / "trash";
    std::filesystem::remove_all (userFolder);
    std::filesystem::remove_all (trashFolder);
    std::filesystem::create_directories (trashFolder);
    deep::DeepEditor::useUserFolder (userFolder.string(), trashFolder.string());
    const std::vector<double> octaver { 0.03, 0.09, 0.08, 0.008, 0.03, 0.04, 0.004, 0.02 };   // an octaver's low note
    {
        // the parameters: the ids songs keep, the defaults = the settings the owner heard, how they read
        Host h;
        const deep::Settings d;
        const std::map<std::string, float> expected { { "Bass/Sub", d.sub }, { "Bass/Boom", d.boom }, { "Bass/Harmonics", d.harmonics },
            { "Bass/Smooth", d.smooth }, { "Bass/Octave", d.octave }, { "Bass/Octave from", d.octaveFrom }, { "Tone/Tone", d.tone },
            { "Tone/Low cut", d.lowCut }, { "Tone/Mud", d.mud }, { "Tone/Highs", d.highs }, { "Level/Even notes", d.even }, { "Level/Output", d.output } };
        CHECK (h.byPath.size() == expected.size());
        for (auto& [path, value] : expected) { CHECK (h.byPath.count (path) == 1); if (h.byPath.count (path)) CHECK_NEAR (h.byPath[path]->getValue(), value, 0.01); }
        CHECK (h.byPath["Bass/Sub"]->valueToText (67) == "67%" && h.byPath["Bass/Sub"]->valueToText (0) == "off");
        CHECK (h.byPath["Tone/Mud"]->valueToText (-2) == "-2.0 dB" && h.byPath["Tone/Low cut"]->valueToText (35) == "35 Hz");
        CHECK (h.byPath["Bass/Octave from"]->valueToText (82.4f) == "E2  82 Hz");
        CHECK (h.plugin.latencySamples() == 0);
        auto layout = h.plugin.getBusLayout();
        layout.outputs[0].numChannels = 1;
        CHECK (! h.plugin.acceptsLayout (layout));   // (stereo in, mono out)
    }
    {
        // the whole of it on an octaver's note: the fundamental comes up against its harmonics, the hole at the 4th fills
        Host h;
        const auto in = note (65.4, octaver), out = h.run (in);
        auto ratio = [] (const Audio& a, double f, double g) { return levelAt (a[0], f) - levelAt (a[0], g); };
        CHECK (ratio (out, 65.4, 130.8) > ratio (in, 65.4, 130.8) + 6.0);
        CHECK (ratio (out, 261.6, 196.2) > ratio (in, 261.6, 196.2) + 3.0);
        CHECK (finite (out) && peak (out) <= 0.9);
        // any block size gives the same sound
        Host h2;
        const auto again = h2.run (in, 64);
        double worst = 0;
        for (size_t i = 0; i < in[0].size(); ++i) worst = std::max (worst, (double) std::abs (again[0][i] - out[0][i]));
        CHECK (worst < 1e-6);
    }
    {
        // everything off: the level of every part stays; Tone turns the mids against the bass by what it says
        const std::vector<double> flat { 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05, 0.05 };
        const auto in = note (100, flat);
        Host h;
        h.neutral();
        const auto same = h.run (in);
        for (double f : { 100.0, 300.0, 1000.0 }) CHECK_NEAR (levelAt (same[0], f), levelAt (in[0], f), 0.15);
        for (float t : { -6.0f, 6.0f })
        {
            Host g;
            g.neutral();
            g.set ("Tone/Tone", t);
            const auto out = g.run (in);
            const double was = levelAt (in[0], 1200) - levelAt (in[0], 100), now = levelAt (out[0], 1200) - levelAt (out[0], 100);
            CHECK_NEAR (now - was, t, 0.8);
        }
    }
    {
        // Output comes before the limiter: pushed hard, nothing passes -1 dBFS; silence stays silent
        Host h (2);
        h.set ("Level/Output", 12);
        const auto loud = h.run (note (65.4, { 0.5, 0.3, 0.2 }, 2));
        CHECK (finite (loud) && peak (loud) <= 0.892);
        CHECK (loud[0] == loud[1]);
        Host quiet;
        CHECK (peak (quiet.run (Audio (1, std::vector<float> (48000)))) == 0.0);
    }
    {
        // nothing allocates while it plays, every setting moving; every rate works
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            Host h (2, rate);
            auto a = note (65.4, octaver, 2, 60000, rate);
            std::vector<MakeASound::Parameter*> all;
            for (auto& [path, p] : h.byPath) all.push_back (p);
            float* io[2] { a[0].data(), a[1].data() };
            allocations = 0;
            for (int pos = 0, k = 0; pos + 480 <= 60000; pos += 480, ++k)
            {
                for (size_t i = 0; i < all.size(); ++i)
                    if (k > 40) all[i]->setValue (all[i]->minValue() + (all[i]->maxValue() - all[i]->minValue()) * (float) ((k * 7 + (int) i * 3) % 10) / 9.0f);
                float* at[2] { io[0] + pos, io[1] + pos };
                h.context.inputs[0] = MakeASound::Buffer (at, 2, 480);
                h.context.outputs[0] = MakeASound::Buffer (at, 2, 480);
                counting = true;
                h.plugin.process (h.context);
                counting = false;
            }
            CHECK (allocations == 0);
            CHECK (finite (a) && peak (a) <= 1.0);
        }
    }
    {
        // the panel: a control for every parameter; the note and its name; MATCH brings the loudness to the input's
        const std::filesystem::path helpFolder = std::filesystem::path (DEEP_TEST_OUTPUT) / "help";   // (never the user's own)
        std::filesystem::remove_all (helpFolder);
        deep::Help::shared().useFolder (helpFolder);
        Host h;
        deep::DeepEditor editor (h.plugin);
        for (auto& [path, p] : h.byPath) { CHECK (editor.showsParameter (path)); if (! editor.showsParameter (path)) std::printf ("  no control for %s\n", path.c_str()); }
        const std::filesystem::path dir = DEEP_TEST_OUTPUT;
        std::filesystem::create_directories (dir);
        auto shot = [&] (const char* name)
        {
            const auto png = editor.snapshotPNG (2.0f);
            CHECK (png.size() > 1000);
            std::ofstream (dir / name, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        };
        CHECK (deep::DeepEditor::backgroundFits());
        shot ("panel-empty.png");
        CHECK (editor.noteName().empty() && editor.loudnessText() == "- LU");
        // MATCH before anything was heard: it listens, then sets OUTPUT by itself; a second click calls it off
        CHECK (editor.matchLabel() == "MATCH");
        editor.pressMatch();
        CHECK (editor.matchLabel() == "LISTENING" && h.byPath["Level/Output"]->getValue() == 0.0f);
        editor.pressMatch();
        CHECK (editor.matchLabel() == "MATCH");
        h.set ("Level/Output", -5);
        editor.pressMatch();
        shot ("panel-match-listening.png");
        h.run (note (65.4, octaver, 1, 48000 * 4), 320, [&] (int pos) { if (pos % 1600 == 0) editor.tick (1600.0f / 48000.0f); });
        CHECK (editor.matchLabel() != "LISTENING" && std::abs (h.byPath["Level/Output"]->getValue() + 5.0f) > 1.0f);
        h.set ("Level/Output", -5);
        // a setting changed while the music app is stopped: nothing is heard, so MATCH has nothing to go by
        for (int i = 0; i < 200; ++i) editor.tick();
        CHECK (editor.loudnessText() == "- LU" && editor.noteName().empty());
        auto play = [&] (double f, int frames) { h.run (note (f, octaver, 1, frames), 320, [&] (int pos) { if (pos % 1600 == 0) editor.tick (1600.0f / 48000.0f); }); };
        play (65.4, 48000 * 6);
        CHECK (editor.noteName() == "C2");
        const double off = std::atof (editor.loudnessText().c_str());
        CHECK (std::abs (off) > 1.0);
        editor.pressMatch();
        CHECK_NEAR (h.byPath["Level/Output"]->getValue(), -5.0 - off, 0.11);
        play (65.4, 48000 * 6);
        CHECK (std::abs (std::atof (editor.loudnessText().c_str())) < 0.4);
        shot ("panel.png");
        // the credits window: opened, closed and its links tried with clicks; closed, the panel is as before
        {
            const auto before = editor.snapshotPNG (2.0f);
            const auto wrong = editor.creditsProblems();
            for (const auto& w : wrong) std::printf ("credits window: %s\n", w.c_str());
            CHECK (wrong.empty());
            CHECK (editor.snapshotPNG (2.0f) == before);
            editor.showCredits (true);
            shot ("credits.png");
            editor.showCredits (false);
        }
        {
            // the guide's picture: a sung C2 as the owner's octaver leaves it (measured), Init, matched
            Host g;
            deep::DeepEditor guide (g.plugin);
            std::vector<double> sung;
            for (double db : { -5, -3, 0, -18, -11, -9, -24, -12, -17, -25, -21, -26 }) sung.push_back (0.12 * std::pow (10.0, db / 20.0));
            auto sing = [&] (int frames) { g.run (note (65.4, sung, 1, frames), 320, [&] (int pos) { if (pos % 1600 == 0) guide.tick (1600.0f / 48000.0f); }); };
            sing (48000 * 5);
            guide.pressMatch();
            sing (48000 * 5);
            const auto png = guide.snapshotPNG (2.0f);
            CHECK (png.size() > 1000 && guide.noteName() == "C2");
            std::ofstream (dir / "panel-guide.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        }
        h.set ("Bass/Octave", 60);
        play (98.0, 48000 * 4);
        CHECK (editor.noteName() == "G2");
        shot ("panel-octave.png");
        h.run (Audio (1, std::vector<float> (48000)), 320, [&] (int pos) { if (pos % 1600 == 0) editor.tick (1600.0f / 48000.0f); });
        CHECK (editor.noteName().empty());
    }
    {
        // HeardTime: told to wait 3 ticks' time, every live display shows exactly what it would have shown, 3 ticks later: silence,
        // two notes, and the music app stopping; the sound is the same to the bit
        auto session = [&] (double wait, Audio& played)
        {
            Host h;
            deep::DeepEditor editor (h.plugin);
            editor.holdBack (wait);
            std::vector<std::vector<float>> drawn;
            Audio song (1, std::vector<float> (48000));
            for (const double f : { 65.4, 98.0 }) { const auto n = note (f, octaver, 1, 48000); song[0].insert (song[0].end(), n[0].begin(), n[0].end()); }
            played = h.run (song, 320, [&] (int pos) { if (pos % 1600 == 0) { editor.tick (1600.0f / 48000.0f); drawn.push_back (editor.liveReadings()); } });
            for (int i = 0; i < 30; ++i) { editor.tick (1600.0f / 48000.0f); drawn.push_back (editor.liveReadings()); }
            return drawn;
        };
        Audio soundNow, soundLater;
        const auto now = session (0, soundNow), later = session (3 * 1600.0 / 48000.0, soundLater);
        CHECK (soundNow == soundLater && now.size() == later.size() && now.size() == 120);
        float apart = 0.0f, unmoved = 0.0f;   // (the wait must matter: without the shift the two differ)
        for (size_t t = 20; t + 3 < now.size(); ++t)
            for (size_t i = 0; i < now[t].size(); ++i)
            {
                apart = std::max (apart, std::abs (later[t + 3][i] - now[t][i]));
                unmoved = std::max (unmoved, std::abs (later[t][i] - now[t][i]));
            }
        std::printf ("displays held back 3 ticks: %.4f from the same 3 ticks later, %.1f from no wait\n", apart, unmoved);
        CHECK (apart < 0.01f && unmoved > 10.0f);
        // the block size reaches the clock
        Host h;
        h.run (Audio (1, std::vector<float> (4096)), 1024);
        const double wait = h.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        // and so does the host's delay compensation, through the adapter's own way in
        auto* target = dynamic_cast<ny::HostLatencyTarget*> (static_cast<MakeASound::Plugin*> (&h.plugin));
        CHECK (target != nullptr);
        if (target != nullptr) target->hostLatency (0.5);
        const double compensated = h.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        std::printf ("the wait here at blocks of 1024: %.0f ms; with a host that says 500 ms: %.0f ms\n", 1000 * wait, 1000 * compensated);
        CHECK (wait >= 0 && wait < 0.5 && compensated > 0.45 && compensated > wait);
        // a VST3 host's figure (samples), and one that says 0 (unknown): as if it said nothing
        Host v, zero;
        v.run (Audio (1, std::vector<float> (4096)), 1024);
        zero.run (Audio (1, std::vector<float> (4096)), 1024);
        static_cast<ny::HostLatencyTarget&> (v.plugin).hostLatencySamples (0.5 * 48000);
        static_cast<ny::HostLatencyTarget&> (zero.plugin).hostLatencySamples (0);
        const double vst3 = v.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0), none = zero.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        std::printf ("a VST3 host that says 24000 samples: %.0f ms; one that says 0: %.0f ms\n", 1000 * vst3, 1000 * none);
        CHECK (std::abs (vst3 - compensated) < 1e-9 && std::abs (none - wait) < 1e-9);
    }
    {
        // the balloons: every control has one whose text fits; each shows once, after a short rest; HELP shows them always
        const std::filesystem::path dir = DEEP_TEST_OUTPUT, helpFolder = dir / "help";
        std::filesystem::remove_all (helpFolder);
        deep::Help::shared().useFolder (helpFolder);
        Host h;
        deep::DeepEditor editor (h.plugin);
        auto rest = [&] (const std::string& c) { editor.hover (c); for (int i = 0; i < 15; ++i) editor.tick(); return editor.balloonTitle(); };
        auto shot = [&] (const std::string& name)
        {
            const auto png = editor.snapshotPNG (2.0f);
            if (! name.empty()) std::ofstream (dir / name, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        };
        for (auto& [path, p] : h.byPath) CHECK (deep::Help::find (path) != nullptr);
        editor.hover ("Bass/Smooth");
        editor.tick();
        CHECK (editor.balloonTitle().empty());             // (only passing over it)
        for (const auto& c : deep::Help::controls())
        {
            CHECK (rest (c) == deep::Help::find (c)->title);
            shot (c == "Bass/Smooth" ? "panel-balloon.png" : c == "The note" ? "panel-balloon-note.png" : c == "Match" ? "panel-balloon-match.png" : c == "Help" ? "panel-balloon-help.png" : "");
            CHECK (editor.balloonFits());
            if (! editor.balloonFits()) std::printf ("  too long: %s\n", c.c_str());
            editor.hover ("");
            CHECK (editor.balloonTitle().empty());
            CHECK (rest (c).empty());                      // the second time: none
        }
        {
            deep::Help::shared().useFolder (helpFolder);   // (as a new session reads it)
            deep::DeepEditor another (h.plugin);
            another.hover ("Bass/Sub");
            for (int i = 0; i < 15; ++i) another.tick();
            CHECK (another.balloonTitle().empty());
        }
        editor.pressHelp();
        CHECK (rest ("Bass/Sub") == "SUB" && (editor.hover (""), rest ("Bass/Sub")) == "SUB");
        editor.pressHelp();
        CHECK (rest ("Bass/Sub").empty());
    }
    {
        // the factory presets: names apart, Init = the defaults, every value within its parameter's range, all different;
        // each is kept by the parameters exactly; the host's menu lists and sets them
        const auto& list = deep::factoryPresets();
        Host h (1, 48000.0, true);
        CHECK (list.size() == 16 && list[0].name == "Init" && h.plugin.equals (list[0].settings) && h.plugin.equals (deep::bassStart()));
        // (the owner, 0.9.2) bass guitar first, then sung bass; the old start kept as a preset
        CHECK (list[1].category == deep::PresetCategory::guitar && list[3].category == deep::PresetCategory::guitar && list[4].category == deep::PresetCategory::natural);
        CHECK (deep::presetCategoryNames()[0] == "GUITAR" && deep::presetCategoryNames().size() == 6);
        int sungStart = -1;
        for (size_t i = 0; i < list.size(); ++i) if (list[i].name == "Natural - Sung Start") sungStart = (int) i;
        CHECK (sungStart > 0 && h.plugin.programName (sungStart) == "Natural - Sung Start");
        {
            // a song made before 0.9.2 with Init, the sung start: the same sound, now shown as Natural - Sung Start
            Host old;   // (at Settings {}, still named Init)
            const auto song = old.plugin.saveState ({});
            Host now (1, 48000.0, true);
            now.plugin.loadState (song, {});
            CHECK (now.plugin.equals (deep::Settings {}) && now.plugin.presetSource().name == "Natural - Sung Start" && now.plugin.currentProgram() == sungStart);
        }
        CHECK (h.plugin.numPrograms() == (int) list.size() && h.plugin.currentProgram() == 0);
        for (size_t i = 0; i < list.size(); ++i)
        {
            for (size_t k = 0; k < i; ++k) CHECK (list[k].name != list[i].name);
            const auto values = deep::DeepPlugin::valuesOf (list[i].settings);
            CHECK (values.size() == h.byPath.size());
            for (const auto& [path, v] : values)
            {
                CHECK (h.byPath.count (path) == 1);
                if (h.byPath.count (path)) CHECK (v >= h.byPath[path]->minValue() - 0.001f && v <= h.byPath[path]->maxValue() + 0.001f);
            }
            h.plugin.setCurrentProgram ((int) i);
            CHECK (h.plugin.currentProgram() == (int) i && h.plugin.programName ((int) i) == list[i].name && h.plugin.equals (list[i].settings));
            for (size_t k = 0; k < list.size(); ++k) CHECK (h.plugin.equals (list[k].settings) == (k == i));
            const auto out = h.run (note (65.4, octaver));
            CHECK (finite (out) && peak (out) <= 0.9);
        }
        // a song keeps the settings and the preset's name
        h.plugin.setCurrentProgram (3);
        const auto song = h.plugin.saveState ({});
        Host other;
        other.plugin.loadState (song, {});
        CHECK (other.plugin.currentProgram() == 3 && other.plugin.presetSource().name == list[3].name && other.plugin.equals (list[3].settings));
    }
    {
        // the panel's presets: the bar, changed settings marked, stepping round, the user's own saved, chosen, replaced,
        // deleted to the trash
        const std::filesystem::path dir = DEEP_TEST_OUTPUT;
        Host h (1, 48000.0, true);
        deep::DeepEditor editor (h.plugin);
        auto shot = [&] (const char* name)
        {
            const auto png = editor.snapshotPNG (2.0f);
            CHECK (png.size() > 1000);
            std::ofstream (dir / name, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        };
        CHECK (editor.presetTitle() == "Init");
        int round = 0;
        for (size_t i = 0; i < deep::factoryPresets().size(); ++i) if (deep::factoryPresets()[i].name == "Deep - Round") round = (int) i;
        editor.chooseFactory (round);
        CHECK (editor.presetTitle() == "DEEP: Round" && h.plugin.currentProgram() == round);
        h.set ("Bass/Sub", 33);
        CHECK (editor.presetTitle() == "DEEP: Round *");
        CHECK (editor.savePreset ("My Bass/Test"));
        CHECK (editor.presetTitle() == "USER: My Bass-Test" && std::filesystem::exists (userFolder / "My Bass-Test.deeppreset"));
        CHECK (! editor.savePreset ("  "));
        editor.stepPreset (1);
        CHECK (editor.presetTitle() == "Init" && h.byPath["Bass/Sub"]->getValue() == 67.0f);
        editor.stepPreset (-1);
        CHECK (editor.presetTitle() == "FIX: Uneven");
        editor.chooseUser ("My Bass-Test");
        CHECK (editor.presetTitle() == "USER: My Bass-Test" && h.byPath["Bass/Sub"]->getValue() == 33.0f && h.byPath["Tone/Tone"]->getValue() == -3.0f);
        h.set ("Bass/Sub", 44);
        CHECK (editor.presetTitle() == "USER: My Bass-Test *");
        CHECK (editor.savePreset ("My Bass-Test") && editor.presetTitle() == "USER: My Bass-Test");
        editor.openPresets (true);
        shot ("panel-presets-user.png");
        editor.hover ("Bass/Sub");
        for (int i = 0; i < 15; ++i) editor.tick();
        CHECK (editor.balloonTitle().empty());   // (no balloon over the list)
        editor.openPresets (false);
        editor.deletePreset ("My Bass-Test");
        CHECK (! std::filesystem::exists (userFolder / "My Bass-Test.deeppreset") && std::filesystem::exists (trashFolder / "My Bass-Test.deeppreset"));
        CHECK (h.byPath["Bass/Sub"]->getValue() == 44.0f);   // (the sound stays)
        editor.chooseFactory (0);
        editor.openPresets (true);
        shot ("panel-presets.png");
        editor.openPresets (false);
        editor.openSave();
        shot ("panel-save.png");
    }
    const std::vector<double> sung = []
    {
        std::vector<double> v;
        for (double db : { -5, -3, 0, -18, -11, -9, -24, -12, -17, -25, -21, -26 }) v.push_back (0.12 * std::pow (10.0, db / 20.0));
        return v;
    }();
    {
        // what SPECTRUM shows a knob does is what is heard: the curve against the sound with the knob as it is and off
        deep::KnobEffect effect;
        auto curveAt = [&] (Host& h, const std::string& path, std::vector<float> hz, float evenDb = 0)
        {
            auto& v = h.plugin.sound().view();
            deep::NoteNow n { v.noteHz(), {}, v.balanceDb() };
            for (int k = 0; k < 12; ++k) n.levelsDb[(size_t) k] = v.partialDb (k + 1);
            std::vector<float> db;
            effect.curve (path, h.plugin.settings(), n, evenDb, 48000, hz, db);
            return db;
        };
        struct Case { const char* path; float value, off; double note; };
        for (const auto& c : { Case { "Bass/Sub", 90, 0, 65.4 }, Case { "Bass/Boom", 90, 0, 55 }, Case { "Bass/Harmonics", 80, 0, 98 }, Case { "Bass/Smooth", 60, 0, 65.4 },
                               Case { "Bass/Smooth", 100, 0, 98 }, Case { "Tone/Tone", 6, 0, 65.4 }, Case { "Tone/Tone", -6, 0, 65.4 }, Case { "Tone/Mud", -8, 0, 98 },
                               Case { "Tone/Highs", -12, 0, 190 }, Case { "Level/Output", -7, 0, 65.4 } })
        {
            Host on, off;
            auto amps = sung;
            if (std::string (c.path) == "Bass/Boom") amps[0] *= 8;
            if (std::string (c.path) == "Bass/Harmonics") amps[0] *= 4;
            for (auto* h : { &on, &off }) { h->set ("Level/Even notes", 0); if (std::string (c.path) == "Bass/Boom") h->set ("Bass/Sub", 0); }
            if (std::string (c.path) == "Tone/Mud" || std::string (c.path) == "Tone/Highs")   // (they come before BASS, which makes up for part of them: their own work here)
                for (auto* h : { &on, &off }) for (const char* k : { "Bass/Sub", "Bass/Boom", "Bass/Harmonics", "Bass/Smooth" }) h->set (k, 0);
            on.set (c.path, c.value);
            off.set (c.path, c.off);
            const auto a = on.run (note (c.note, amps)), b = off.run (note (c.note, amps));
            std::vector<float> hz;
            for (int k = 1; k <= 12; ++k) hz.push_back ((float) (c.note * k));
            const auto shown = curveAt (on, c.path, hz);
            double worst = 0, most = 0;
            for (int k = 1; k <= 12; ++k)
            {
                const double heard = levelAt (a[0], c.note * k) - levelAt (b[0], c.note * k);
                worst = std::max (worst, std::abs (heard - shown[(size_t) k - 1]));
                most = std::max (most, std::abs (heard));
            }
            std::printf ("%s %.0f at %.1f Hz: changes up to %.1f dB, shown within %.2f dB\n", c.path, c.value, c.note, most, worst);
            CHECK (most > 2.0);      // (the case does something)
            CHECK (worst < 1.0);
        }
        Host h;
        h.run (note (65.4, sung));
        for (auto& [path, p] : h.byPath)   // every knob has a curve, but for those this note needs nothing from
        {
            if (path == "Tone/Tone") h.set (path, 3);
            if (path == "Level/Output") h.set (path, 3);
            float most = 0;
            std::vector<float> hz;
            for (float f = 20; f < 20000; f *= 1.01f) hz.push_back (f);
            for (float d : curveAt (h, path, hz, -2)) { CHECK (std::isfinite (d)); most = std::max (most, std::abs (d)); }
            const bool none = path.rfind ("Bass/Octave", 0) == 0 || path == "Bass/Boom" || path == "Bass/Harmonics";   // (this note has no boom, and harmonics enough)
            if (none != (most < 0.05f)) std::printf ("%s: %.2f dB\n", path.c_str(), most);
            CHECK (none == (most < 0.05f));
        }
        CHECK (std::abs (curveAt (h, "Level/Even notes", { 100 }, -2)[0] + 2) < 0.01f);
        h.set ("Level/Even notes", 0);
        CHECK (curveAt (h, "Level/Even notes", { 100 }, -2)[0] == 0.0f);
        Host high;
        high.set ("Bass/Octave", 50);
        high.run (note (98, sung));
        const auto octave = curveAt (high, "Bass/Octave", { 49, 98 });
        CHECK (std::abs (octave[0] - 6) < 0.01f && std::abs (octave[1]) < 0.1f);
        Host silent;   // no note heard yet: nothing to show, and no harm
        for (const char* path : { "Bass/Sub", "Bass/Smooth", "Bass/Octave" }) CHECK (curveAt (silent, path, { 60 })[0] == 0.0f);
    }
    {
        // Sub has an effect all the way round, also with Boom at work; and a stronger note never ends up under a weaker one
        std::array<double, 12> levels {};
        for (int k = 0; k < 12; ++k) levels[(size_t) k] = 20 * std::log10 (sung[(size_t) k]);
        auto sub = [&] (double amount, double first = 0) { auto l = levels; l[0] += first; return l[0] + fx::deep::liftsFor (55, l, { amount, 0.75, 0.4, 0.6 }).all[0]; };
        for (double a : { 0.7, 0.8, 0.9 }) CHECK (sub (a + 0.1) > sub (a) + 0.5);
        CHECK (sub (1.0) > sub (0.67) + 4);
        for (double a : { 0.3, 0.67, 0.8, 1.0 }) for (double up = -12; up < 18; up += 0.5) CHECK (sub (a, up + 0.5) >= sub (a, up) - 0.001);
        // a section's graph is the sum of what its knobs do, for TONE (BASS's lean on each other)
        deep::KnobEffect effect;
        deep::Settings s;
        s.tone = 4;
        const std::vector<float> hz { 25, 60, 420, 1000, 8000 };
        std::vector<float> whole, sum (hz.size(), 0.0f), one;
        effect.curve ("Tone", s, {}, 0, 48000, hz, whole);
        for (const char* path : { "Tone/Tone", "Tone/Low cut", "Tone/Mud", "Tone/Highs" })
        {
            effect.curve (path, s, {}, 0, 48000, hz, one);
            for (size_t i = 0; i < hz.size(); ++i) sum[i] += one[i];
        }
        for (size_t i = 0; i < hz.size(); ++i) CHECK (std::abs (whole[i] - sum[i]) < 0.01f);
    }
    {
        // SPECTRUM in the panel: the curve comes while a knob is held, stays a moment, goes; it follows the note
        const std::filesystem::path dir = DEEP_TEST_OUTPUT;
        Host h;
        deep::DeepEditor editor (h.plugin);
        auto sing = [&] (double f, int frames = 48000) { h.run (note (f, sung, 1, frames), 320, [&] (int pos) { if (pos % 1600 == 0) editor.tick (1600.0f / 48000.0f); }); };
        auto shot = [&] (const char* name)
        {
            const auto png = editor.snapshotPNG (2.0f);
            CHECK (png.size() > 1000);
            std::ofstream (dir / name, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        };
        sing (65.4);
        CHECK (editor.litStrength() == 0.0f && editor.litSection() == -1);
        CHECK (editor.sectionChange (0, 4 * 65.4f) > 2 && editor.sectionChange (1, 5000) < -4 && editor.sectionChange (1, 20) < -6);   // (the graphs are there with no knob in hand)
        shot ("panel-spectrum.png");
        editor.turnKnob ("Bass/Smooth", 60);
        editor.tick();
        CHECK (editor.litStrength() > 0.0f && editor.litStrength() < 1.0f);   // (it slides in)
        sing (65.4);
        CHECK (editor.litStrength() == 1.0f);
        CHECK (editor.knobChange (4 * 65.4f) > 2 && editor.knobChange (3 * 65.4f) < -0.5f && std::abs (editor.knobChange (65.4f)) < 2);
        shot ("panel-spectrum-smooth.png");
        editor.letGo ("Bass/Smooth");
        for (int i = 0; i < 15; ++i) editor.tick();
        CHECK (editor.litStrength() == 1.0f);          // half a second after: still there
        for (int i = 0; i < 22; ++i) editor.tick();
        CHECK (editor.litStrength() > 0.0f && editor.litStrength() < 1.0f);
        for (int i = 0; i < 20; ++i) editor.tick();
        CHECK (editor.litStrength() == 0.0f && editor.knobChange (4 * 65.4f) == 0.0f);
        editor.turnKnob ("Tone/Tone", 5);
        sing (65.4);
        CHECK (editor.knobChange (60) < -1.5f && editor.knobChange (2000) > 1.5f);
        CHECK (editor.litSection() == 1);
        shot ("panel-spectrum-tone-mids.png");
        editor.turnKnob ("Tone/Tone", -5);
        sing (65.4);
        CHECK (editor.knobChange (60) > 1.5f && editor.knobChange (2000) < -1.5f);
        shot ("panel-spectrum-tone-bass.png");
        editor.turnKnob ("Tone/Tone", 0);
        sing (65.4);
        CHECK (std::abs (editor.knobChange (60)) < 0.01f);   // (at its middle: nothing)
        editor.letGo ("Tone/Tone");
        editor.turnKnob ("Bass/Sub", 20);
        sing (65.4);
        const float little = editor.knobChange (65.4f);
        shot ("panel-spectrum-sub-little.png");
        editor.turnKnob ("Bass/Sub", 90);
        sing (65.4);
        CHECK (editor.knobChange (65.4f) > little + 1 && editor.litSection() == 0);
        shot ("panel-spectrum-sub.png");
        sing (98.0);
        std::printf ("SUB at G2: %.2f dB at 98 Hz, %.2f at 65\n", editor.knobChange (98), editor.knobChange (65.4f));
        CHECK (editor.knobChange (98) > 1 && editor.knobChange (65.4f) < 0.7f * editor.knobChange (98));   // (it follows the note)
        editor.letGo ("Bass/Sub");
        for (const auto& [path, name] : { std::pair { "Level/Even notes", "even" }, { "Tone/Low cut", "lowcut" }, { "Tone/Highs", "highs" }, { "Bass/Harmonics", "harmonics" } })
        {
            editor.turnKnob (path, std::string (name) == "harmonics" ? 80.0f : std::string (name) == "highs" ? -12.0f : 70.0f);
            sing (98.0);
            shot (("panel-spectrum-" + std::string (name) + ".png").c_str());
            editor.letGo (path);
        }
        for (int i = 0; i < 60; ++i) editor.tick (0.033f);
        const auto idle = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i) editor.tick (0.033f);
        std::printf ("the panel's timer at rest: %.2f ms\n", std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - idle).count() / 200);
        const auto began = std::chrono::steady_clock::now();
        editor.turnKnob ("Bass/Smooth", 100);
        for (int i = 0; i < 200; ++i) editor.tick (0.033f);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count() / 200;
        std::printf ("the panel's timer with a knob in hand: %.2f ms\n", ms);
        CHECK (ms < 12);
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
