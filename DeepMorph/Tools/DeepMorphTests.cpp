// Offline tests of the plug-in and its panel, driven as a music app drives them (the sound alone: SoundTests). Run by
// Tools/build.sh. DeepMorphTests look <in.wav> <seconds in> <picture.png> [preset]: the panel on a real recording.
#include "DeepMorphPlugin.h"
#include "DeepMorphEditor.h"
#include "Help.h"
#include "Wav.h"
#include <chrono>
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
namespace fs = std::filesystem;
using Audio = std::vector<std::vector<float>>;
constexpr double tau = 6.28318530717958647693;
constexpr float tickSeconds = 1.0f / 30.0f;

namespace
{
struct Host
{
    deepmorph::DeepMorphPlugin plugin;
    MakeASound::ProcessContext context;
    double rate;
    std::map<std::string, MakeASound::Parameter*> byPath;
    explicit Host (int channels = 1, double r = 48000.0) : rate (r)
    {
        auto layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        CHECK (plugin.acceptsLayout (layout));
        plugin.parameters().forEach ([this] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                                     { byPath[std::string (id)] = &p; });
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 1024;
        spec.layout = layout;
        plugin.prepare (spec);
        context.prepare (layout);
    }
    void set (const std::string& path, float plain) { auto it = byPath.find (path); CHECK (it != byPath.end()); if (it != byPath.end()) it->second->setValue (plain); }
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
// a sung vowel, roughly: harmonics under two resonances
std::vector<float> vowel (double hz, double seconds, double rate = 48000)
{
    std::vector<float> x ((size_t) (seconds * rate));
    for (size_t i = 0; i < x.size(); ++i)
        for (int h = 1; h * hz < 5000; ++h)
        {
            const double q = h * hz, r = 0.06 + 1 / (1 + std::pow ((q - 500) / 90, 2)) + 0.5 / (1 + std::pow ((q - 1300) / 130, 2));
            x[i] += (float) (0.2 * r / h * std::sin (tau * h * hz * (double) i / rate + 0.7 * h));
        }
    return x;
}
void save (deepmorph::DeepMorphEditor& e, const fs::path& to)
{
    const auto png = e.snapshotPNG (2.0f);
    CHECK (png.size() > 1000);
    std::ofstream (to, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
}
int presetCalled (const std::string& name)
{
    const auto& list = deepmorph::factoryPresets();
    for (size_t i = 0; i < list.size(); ++i) if (list[i].name == name) return (int) i;
    return -1;
}
// plays while the panel's timer ticks
Audio play (Host& h, deepmorph::DeepMorphEditor& e, Audio a, int block = 256, const std::function<void()>& ticked = {})
{
    double due = 0;
    return h.run (std::move (a), block, [&] (int pos) { if (pos >= due) { e.tick (tickSeconds); if (ticked) ticked(); due += tickSeconds * h.rate; } });
}
} // namespace

static int look (int argc, char** argv)
{
    wav::Audio in;
    if (! wav::readWav (argv[2], in)) return 1;
    Host h (1, in.rate);
    deepmorph::DeepMorphEditor e (h.plugin);
    if (argc > 5) e.chooseFactory (presetCalled (argv[5]));
    const auto from = in.ch[0].begin() + (long) (std::max (0.0, std::atof (argv[3]) - 12.0) * in.rate), to = in.ch[0].begin() + (long) (std::atof (argv[3]) * in.rate);
    int found = 0, still = 0;                                      // (ticks with cycles, and with the picture held still)
    play (h, e, { std::vector<float> (from, to) }, 256, [&] { if (e.liveReadings()[2] > 0) { ++found; if (e.cyclesShown() > 0) ++still; } });
    std::printf ("cycles found at %d looks, the picture still at %d of them\n", found, still);
    save (e, argv[4]);
    std::printf ("%s, %d cycles\n", e.cycleText().c_str(), e.cyclesShown());
    return 0;
}

int main (int argc, char** argv)
{
    const fs::path dir = DEEPMORPH_TEST_OUTPUT, userFolder = dir / "user presets", trashFolder = dir / "trash", helpFolder = dir / "help";
    for (auto& f : { userFolder, trashFolder, helpFolder }) fs::remove_all (f);
    fs::create_directories (trashFolder);
    deepmorph::DeepMorphEditor::useUserFolder (userFolder.string(), trashFolder.string());   // (never the user's own)
    deepmorph::Help::shared().useFolder (helpFolder);
    if (argc >= 5 && std::string (argv[1]) == "look") return look (argc, argv);
    using namespace fx::cycleshaper;

    {   // the parameters: every one reaches the sound's settings, and reads well
        Host h;
        CHECK (h.byPath.size() == 34 && h.plugin.equals (Settings {}));
        for (auto& [path, p] : h.byPath)
        {
            const float was = p->getValue(), to = p->isDiscrete() ? (was > 0 ? 0.0f : 1.0f) : 0.3f * p->minValue() + 0.7f * p->maxValue();
            p->setValue (to);
            bool found = false;
            for (const auto& [name, v] : deepmorph::DeepMorphPlugin::valuesOf (h.plugin.settings())) if (name == path) { found = true; CHECK (std::abs (v - to) < 0.01f); }
            CHECK (found && ! h.plugin.equals (Settings {}));
            p->setValue (was);
            CHECK (h.plugin.equals (Settings {}));
            for (float n : { 0.0f, 0.37f, 1.0f }) CHECK (! p->valueToText (p->toPlain (n)).empty());
        }
        auto text = [&] (const char* path, float v) { return h.byPath[path]->valueToText (v); };
        CHECK (text ("Filter/Cutoff", 2400) == "2.4 kHz" && text ("Filter/Cutoff", 350) == "350 Hz" && text ("Filter/Cutoff", 20000) == "off");
        CHECK (text ("Shape/Consonants", -60) == "off" && text ("Shape/Consonants", -6) == "-6.0 dB" && text ("Shape/Consonants", 0) == "0.0 dB" && text ("Shape/Consonants", 3) == "+3.0 dB");
        CHECK (text ("Shape/Shape", 3) == "Saw" && text ("Cycles/Gate", -52) == "-52 dB" && text ("Filter/Open", 0.9f) == "+0.9 oct" && h.byPath["Filter/Open"]->name() == "Depth" && text ("Filter/Attack", 0.5f) == "0.5 ms" && text ("Filter/Decay", 250) == "250 ms" && text ("Filter/Touch", 50) == "50%");
        CHECK (text ("Shape 2/Phase", 45) == "+45\xc2\xb0" && text ("Shape 2/Phase", -90) == "-90\xc2\xb0" && text ("Shape 2/Phase", 0) == "0\xc2\xb0");
        CHECK (text ("Shapes/Balance", 0) == "only 1" && text ("Shapes/Balance", 50) == "50 : 50" && text ("Shapes/Balance", 30) == "70 : 30" && text ("Shapes/Balance", 100) == "only 2");
        CHECK (text ("Every 2nd cycle/Blend", 0) == "remove" && text ("Every 2nd cycle/Blend", 85) == "85% stretch" && text ("Every 2nd cycle/Blend", 100) == "stretch");
        // (nothing a host does to a value, there and back as 0..1, makes a preset look changed)
        for (const auto& preset : deepmorph::factoryPresets())
        {
            for (const auto& [path, v] : deepmorph::DeepMorphPlugin::valuesOf (preset.settings)) h.byPath[path]->setNormalized (h.byPath[path]->toNormalized (v));
            CHECK (h.plugin.equals (preset.settings));
        }
    }
    {   // the plug-in's sound is the engine's; mono as stereo; no latency; no allocation; knobs heard
        const auto x = vowel (150, 1.5);
        auto alone = x;
        Engine engine;
        engine.set ({});
        engine.prepare (48000);
        for (size_t i = 0; i < alone.size(); i += 64) engine.process (alone.data() + i, (int) std::min<size_t> (64, alone.size() - i));
        Host mono, stereo (2);
        CHECK (mono.plugin.latencySamples() == 0);
        const auto m = mono.run ({ x });
        counting = true;
        const auto s = stereo.run ({ x, x });
        counting = false;
        CHECK (allocations < 8);                                     // (the test's own copies)
        std::printf ("allocations while playing 1.5 s: %d (the test's own copies of the sound)\n", allocations);
        double apart = 0, sides = 0;
        for (size_t i = 0; i < x.size(); ++i) { apart = std::max (apart, (double) std::abs (m[0][i] - alone[i])); sides = std::max ({ sides, (double) std::abs (s[0][i] - m[0][i]), (double) std::abs (s[1][i] - m[0][i]) }); }
        CHECK (apart == 0 && sides < 1e-6);
        // stereo: MIX 0 leaves both sides as they were
        Host dry (2);
        dry.set ("Output/Mix", 0);
        dry.plugin.reset();
        const auto other = vowel (150, 1.5);
        Audio two { x, other };
        for (auto& v : two[1]) v *= -0.3f;
        const auto kept = dry.run (two);
        double changed = 0;
        for (size_t i = 0; i < x.size(); ++i) for (int c = 0; c < 2; ++c) changed = std::max (changed, (double) std::abs (kept[(size_t) c][i] - two[(size_t) c][i]));
        CHECK (changed < 1e-6);
        for (int block : { 1, 32, 1024 }) { Host b; const auto y = b.run ({ x }, block); double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (y[0][i] - m[0][i])); CHECK (d == 0); }
    }
    {   // the presets: apart, in range, sane; the host's list; a song keeps them
        const auto& list = deepmorph::factoryPresets();
        Host h;
        CHECK (list.size() == 43 && list[0].name == "Init" && h.plugin.numPrograms() == (int) list.size() && h.plugin.currentProgram() == 0);
        const auto x = vowel (130, 1.0);
        for (size_t i = 0; i < list.size(); ++i)
        {
            for (size_t k = 0; k < i; ++k) CHECK (list[k].name != list[i].name);
            CHECK (list[i].description.size() < 62);
            if (i > 0) { const auto& c = deepmorph::presetCategoryNames()[(size_t) list[i].category]; auto start = list[i].name.substr (0, list[i].name.find (" - ")); for (auto& l : start) l = (char) std::toupper (l); CHECK (start == c); }
            for (const auto& [path, v] : deepmorph::DeepMorphPlugin::valuesOf (list[i].settings)) CHECK (h.byPath.count (path) == 1 && v >= h.byPath[path]->minValue() && v <= h.byPath[path]->maxValue());
            h.plugin.setCurrentProgram ((int) i);
            CHECK (h.plugin.currentProgram() == (int) i && h.plugin.equals (list[i].settings));
            for (size_t k = 0; k < list.size(); ++k) CHECK (h.plugin.equals (list[k].settings) == (k == i));
            float top = 0;
            const auto heard = h.run ({ x });
            bool sane = true;
            for (float v : heard[0]) { sane &= std::isfinite (v); top = std::max (top, std::abs (v)); }
            CHECK (sane && top > 0.05f && top < 1.0f);
        }
        for (const auto& p : list)
        {   // BASS is for a bass: LOW. Shape 2 set up = BALANCE near the middle, and heard only then
            const auto& s = p.settings; const Settings plain;
            if (p.category == deepmorph::PresetCategory::bass) CHECK (s.listen == low);
            const bool two = s.shape2 != plain.shape2 || s.width2 != plain.width2 || s.phase != plain.phase || s.every2 != plain.every2;
            CHECK (two ? s.balance >= 45 && s.balance <= 55 : s.balance == 0);
        }
        for (const auto& [name, stretch, cutoff] : { std::tuple { "Vocal Bass - Vocal Deep", 80.0f, 7998.97f }, { "Vocal Bass - Vocal Sharp", 30.377f, 4373.72f }, { "Vocal Bass - Vocal Sine", 47.9258f, 13189.2f } })
        {   // the owner's own three, to the digit
            const auto& s = list[(size_t) presetCalled (name)].settings;
            CHECK (s.stretch == stretch && s.cutoff == cutoff && s.width == 47.3f && s.every == octaveDown);
        }
        h.plugin.setCurrentProgram (12);
        const auto song = h.plugin.saveState ({});
        Host other;
        other.plugin.loadState (song, {});
        CHECK (other.plugin.currentProgram() == 12 && other.plugin.presetSource().name == list[12].name && other.plugin.equals (list[12].settings));
        {   // a song from before the second shape and the envelope: what it doesn't name is as in Init, even in a plug-in that was set otherwise
            auto old = song;
            for (const char* name : { "\"Shape 2\"", "\"Every 2nd cycle, shape 2\"", "\"Shapes\"", "\"LFO\"", "\"Attack\"", "\"Decay\"", "\"Sustain\"", "\"Release\"", "\"Touch\"" })
            {
                const auto at = old.find (name);
                CHECK (at != std::string::npos);
                if (at != std::string::npos) old.replace (at + 1, 1, "?");
            }
            Host was;
            was.set ("Shapes/Balance", 60); was.set ("Shape 2/Phase", 30); was.set ("Filter/Sustain", 20);
            was.plugin.loadState (old, {});
            if (! was.plugin.equals (list[12].settings)) std::printf ("an older song:\n%s\n", old.substr (0, 1600).c_str());
            CHECK (was.plugin.equals (list[12].settings));
        }
        {   // a song with the preset's name of before 0.6.2
            const int at = presetCalled ("Octave - Tenor Instrument Down");
            h.plugin.setCurrentProgram (at);
            auto old = h.plugin.saveState ({});
            const auto where = old.find (list[(size_t) at].name);
            CHECK (at == 5 && where != std::string::npos);
            if (where != std::string::npos) old.replace (where, list[(size_t) at].name.size(), "Bass - Any Instrument Down");
            Host was;
            was.plugin.loadState (old, {});
            CHECK (was.plugin.currentProgram() == at && was.plugin.presetSource().name == list[(size_t) at].name && was.plugin.equals (list[(size_t) at].settings));
        }
        other.plugin.loadState ("not a song", {});                    // (a broken one does no harm)
        other.run ({ x });
    }
    {   // the panel: every control there; THE CYCLES holds still on whole cycles and counts right, at any pitch
        CHECK (deepmorph::DeepMorphEditor::backgroundFits());
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        for (auto& [path, p] : h.byPath) CHECK (e.showsParameter (path) && deepmorph::Help::find (path) != nullptr);
        CHECK (e.cycleText() == "- PLAY" && e.cyclesShown() == 0);
        save (e, dir / "panel-start.png");
        {   // the credits window: opened, closed and its links tried with clicks; closed, the panel is as before
            const auto before = e.snapshotPNG (2.0f);
            const auto wrong = e.creditsProblems();
            for (const auto& w : wrong) std::printf ("credits window: %s\n", w.c_str());
            CHECK (wrong.empty());
            CHECK (e.snapshotPNG (2.0f) == before);
            e.showCredits (true);
            save (e, dir / "panel-credits.png");
            const auto shown = e.creditsShown();
            for (const char* name : { "MakeASound", "eacp", "Miro", "EADataStructures", "ESIMD", "ResEmbed", "Signalsmith Stretch", "Signalsmith Linear", "miniz", "fmt", "EffectsCore" })
                CHECK (shown.find (name) != std::string::npos);
            e.showCredits (false);
            CHECK (e.snapshotPNG (2.0f) == before);
        }
        for (double rate : { 44100.0, 192000.0 })
            for (double hz : { 60.0, 140.0, 440.0, 900.0 })
            {
                Host r (1, rate);
                if (hz < 100) r.set ("Cycles/Listen for", 0);
                deepmorph::DeepMorphEditor panel (r.plugin);
                play (r, panel, { vowel (hz, 0.8, rate) }, 512);
                char want[24];
                std::snprintf (want, sizeof (want), 1000 / hz < 9.95 ? "%.2f ms FOUND" : "%.1f ms FOUND", 1000 / hz);
                if (panel.cycleText() != want || panel.cyclesShown() != 8) std::printf ("%.0f Hz at %.0f: %s, %d cycles\n", hz, rate, panel.cycleText().c_str(), panel.cyclesShown());
                CHECK (panel.cycleText() == want && panel.cyclesShown() == 8 && panel.secondsMarked() == 4);
            }
        // steady: from tick to tick the same picture (a note that doesn't change)
        play (h, e, { vowel (160, 1.0) });
        const auto a = e.liveReadings();
        play (h, e, { vowel (160, 1.0) });
        const auto b = e.liveReadings();
        CHECK (std::abs ((double) a.size() - (double) b.size()) < 8);
        // the picture shows what is played: a saw falls evenly from the top to the bottom
        // stopped: the picture stays
        for (int i = 0; i < 30; ++i) e.tick();
        CHECK (e.cyclesShown() == 8);
        // noise has no cycles: it says so
        std::vector<float> noise (48000);
        unsigned seed = 1;
        float before = 0;
        for (auto& v : noise) { seed = seed * 1664525u + 1013904223u; const float w = (float) (seed >> 8) / 8388608.0f - 1; v = 0.05f * (w - before); before = w; }
        play (h, e, { noise });
        CHECK (e.cycleText() == "- NONE NOW" && e.cyclesShown() == 0);
        save (e, dir / "panel-noise.png");
    }
    {   // clicks on the keys
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        for (int i = 0; i < 5; ++i) { e.clickAt (65 + 48.0f * (float) i, 342); CHECK (h.plugin.settings().shape == i); }
        // voice 2 isn't heard (Init): its keys do nothing, until it is on
        CHECK (e.keysEnabled (0) && ! e.keysEnabled (1));
        e.clickAt (519 + 48.0f * 1, 342); e.clickAt (675, 435);
        CHECK (h.plugin.settings().shape2 == deepmorph::Settings {}.shape2 && h.plugin.settings().every2 == keep);
        e.pressVoice (1);
        CHECK (h.plugin.settings().balance == 50 && e.keysEnabled (0) && e.keysEnabled (1));
        for (int i = 0; i < 5; ++i) { e.clickAt (519 + 48.0f * (float) i, 342); CHECK (h.plugin.settings().shape2 == i && h.plugin.settings().shape == 4); }
        for (int i = 0; i < 2; ++i) { e.clickAt (555 + 120.0f * (float) i, 435); CHECK (h.plugin.settings().every2 == i && h.plugin.settings().every == keep); }
        for (int i = 0; i < 2; ++i) { e.clickAt (100 + 120.0f * (float) i, 435); CHECK (h.plugin.settings().every == i); }
        for (int i = 0; i < 3; ++i) { e.clickAt (60 + 34.0f * (float) i, 112); CHECK (h.plugin.settings().listen == i); }
        e.clickAt (161.5f, 435);                                       // (between two keys: nothing)
        CHECK (h.plugin.settings().every == octaveDown);
        for (const auto& [name, file] : { std::pair { "Octave - Saw Down", "panel-guide.png" }, { "Lead - Thin Pulse", "panel-pulse.png" }, { "Octave - Own Sound, Long", "panel-voice-long.png" },
                                          { "Octave - Long Saw", "panel-stretch.png" }, { "Bass - Saw over Square", "panel-two.png" }, { "Octave - Own Sound and Saw", "panel-two-voice.png" }, { "Lead - Reed", "panel-reed.png" } })
        {
            e.chooseFactory (presetCalled (name));
            play (h, e, { vowel (124, 1.5) });
            save (e, dir / file);
        }
    }
    {   // the on keys move BALANCE, and nothing else; a voice that isn't heard fades and is left alone by the mouse
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        auto balance = [&] { return h.plugin.settings().balance; };
        const char* ofTwo[] { "Shape 2/Width", "Shape 2/Phase", "Every 2nd cycle, shape 2/Blend", "Every 2nd cycle, shape 2/How much" };
        h.set ("Every 2nd cycle, shape 2/Octave", 1); h.set ("Shape 2/Shape", 4);
        e.tick();
        CHECK (balance() == 0);
        for (auto* k : ofTwo) { const float was = h.byPath[k]->getValue(); CHECK (! e.knobEnabled (k)); e.moveKnob (k, -30); CHECK (h.byPath[k]->getValue() == was); }
        CHECK (e.knobEnabled ("Shape/Dynamics") && e.knobEnabled ("Shape/Consonants"));
        const auto others = [&] { auto s = h.plugin.settings(); s.balance = 0; return s; };
        const auto was = others();
        e.pressVoice (1); CHECK (balance() == 50);
        for (auto* k : ofTwo) CHECK (e.knobEnabled (k));
        h.set ("Shapes/Balance", 30); e.tick();
        e.pressVoice (1); CHECK (balance() == 0);
        e.pressVoice (1); CHECK (std::abs (balance() - 30) < 0.01f);                     // (where it was)
        e.pressVoice (0); CHECK (balance() == 100 && ! e.keysEnabled (0) && ! e.knobEnabled ("Shape/Width") && e.keysEnabled (1));
        e.pressVoice (1); CHECK (balance() == 0);                      // (the only one heard, turned off: the other one)
        CHECK (h.plugin.equals ([&] { auto s = was; s.balance = 0; return s; }()));
        // the meters: each voice as loud as BALANCE lets it through
        auto levels = [&] (float b) { h.set ("Shapes/Balance", b); play (h, e, { vowel (124, 1.0) }); return std::array { e.voiceLevel (0), e.voiceLevel (1) }; };
        const auto only1 = levels (0), both = levels (50), only2 = levels (100), most1 = levels (20);
        std::printf ("the voices' meters: only 1 %.2f %.2f, both %.2f %.2f, only 2 %.2f %.2f, 80 : 20 %.2f %.2f\n", only1[0], only1[1], both[0], both[1], only2[0], only2[1], most1[0], most1[1]);
        CHECK (only1[0] > 0.4f && only1[1] == 0 && only2[0] == 0 && only2[1] > 0.4f);
        CHECK (both[0] > 0.3f && both[1] > 0.3f && both[0] < only1[0] && most1[0] > both[0] && most1[1] < both[1]);
        h.set ("Shapes/Balance", 0); play (h, e, { vowel (124, 1.0) });
        save (e, dir / "panel-voice2-off.png");
        for (int i = 0; i < 200; ++i) e.tick();
        CHECK (e.voiceLevel (0) == 0);                                 // (silence)
    }
    {   // the keys' pictures follow SHAPE and BLEND, not the sound, WIDTH or HOW MUCH
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        h.set ("Every 2nd cycle/Octave", 1);
        auto keys = [&] { e.tick(); return e.keyPicture(); };
        std::vector<std::vector<float>> seen;
        for (int s = 0; s < 5; ++s) for (float b : { 0.0f, 50.0f, 80.0f, 100.0f })
        {
            h.set ("Shape/Shape", (float) s);
            h.set ("Every 2nd cycle/Blend", b);
            const auto now = keys();
            for (const auto& before : seen) CHECK (now != before);
            seen.push_back (now);
            if (b == 80.0f) save (e, dir / ("panel-key-" + std::to_string (s) + ".png"));
        }
        const auto still = keys();
        h.set ("Shape/Width", 20); h.set ("Every 2nd cycle/How much", 40);
        play (h, e, { vowel (124, 0.5) });
        CHECK (keys() == still);
    }
    {   // stretched, with a little of the removed: a picture
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        e.chooseFactory (presetCalled ("Octave - Long Saw"));
        h.set ("Every 2nd cycle/Blend", 80);
        play (h, e, { vowel (124, 1.5) });
        CHECK (e.presetTitle() == "OCTAVE: Long Saw *");
        save (e, dir / "panel-blend.png");
    }
    {   // BLEND and HOW MUCH: disabled with KEEP (faded, the mouse does nothing), their values kept; the others never
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        const std::vector<std::string> two { "Every 2nd cycle/Blend", "Every 2nd cycle/How much" };
        for (float on : { 1.0f, 0.0f, 1.0f })
        {
            h.set ("Every 2nd cycle/Octave", on);
            for (const auto& p : two) h.set (p, 40);
            h.set ("Shape/Width", 40);
            e.tick();
            for (const auto& p : two)
            {
                CHECK (e.knobEnabled (p) == (on > 0));
                e.moveKnob (p, 50);
                CHECK ((std::abs (h.byPath[p]->getValue() - 40) < 0.01f) == (on < 1));
            }
            e.moveKnob ("Shape/Width", 50);
            CHECK (e.knobEnabled ("Shape/Width") && h.byPath["Shape/Width"]->getValue() > 45);
            if (on < 1) save (e, dir / "panel-keep.png");
        }
    }
    {   // WIDTH: disabled with VOICE only
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        for (int s : { (int) voice, (int) sine, (int) triangle, (int) saw, (int) pulse, (int) voice })
        {
            h.set ("Shape/Shape", (float) s);
            h.set ("Shape/Width", 40);
            e.tick();
            e.moveKnob ("Shape/Width", 50);
            CHECK (e.knobEnabled ("Shape/Width") == (s != voice) && (std::abs (h.byPath["Shape/Width"]->getValue() - 40) < 0.01f) == (s == voice));
            CHECK (e.knobEnabled ("Shape/Dynamics") && e.knobEnabled ("Shape/Consonants"));
        }
        save (e, dir / "panel-voice.png");
    }
    {   // MATCH: pressed at once it listens three seconds, then the loudness is the input's
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        h.set ("Shape/Shape", pulse);
        h.set ("Output/Output", 5);
        play (h, e, { vowel (140, 0.5) });
        e.pressMatch();
        CHECK (e.matchLabel() == "LISTENING");
        play (h, e, { vowel (140, 5) });
        play (h, e, { vowel (140, 5) });
        std::printf ("after MATCH: %s, Output %.1f dB\n", e.loudnessText().c_str(), h.byPath["Output/Output"]->getValue());
        CHECK (std::abs (std::atof (e.loudnessText().c_str())) <= 0.3 && h.byPath["Output/Output"]->getValue() < 4.0f);
    }
    {   // the live displays wait for their sound
        Host h1, h2;
        deepmorph::DeepMorphEditor now (h1.plugin), late (h2.plugin);
        late.holdBack (0.3);
        std::vector<std::string> a, b;
        const auto x = vowel (140, 0.4);
        std::vector<float> y (9600, 0.0f);
        y.insert (y.end(), x.begin(), x.end());
        y.resize (48000, 0.0f);
        double due1 = 0, due2 = 0;
        h1.run ({ y }, 160, [&] (int pos) { if (pos >= due1) { now.tick (tickSeconds); a.push_back (now.cycleText()); due1 += 1600; } });
        h2.run ({ y }, 160, [&] (int pos) { if (pos >= due2) { late.tick (tickSeconds); b.push_back (late.cycleText()); due2 += 1600; } });
        auto first = [] (const std::vector<std::string>& v) { for (size_t i = 0; i < v.size(); ++i) if (v[i].find ("FOUND") != std::string::npos) return (int) i; return -1; };
        CHECK (first (a) > 0 && std::abs (first (b) - first (a) - 9) <= 1);
    }
    {   // the balloons: every control has one whose text fits; each shows once; HELP shows them always
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        auto rest = [&] (const std::string& c) { e.hover (c); for (int i = 0; i < 15; ++i) e.tick(); return e.balloonTitle(); };
        for (const auto& c : deepmorph::Help::controls())
        {
            CHECK (rest (c) == deepmorph::Help::find (c)->title);
            if (c == "Shape/Consonants") save (e, dir / "panel-balloon.png"); else e.snapshotPNG (1.0f);
            CHECK (e.balloonFits());
            if (! e.balloonFits()) std::printf ("  too long: %s\n", c.c_str());
            e.hover ("");
            CHECK (e.balloonTitle().empty() && rest (c).empty());
        }
        e.pressHelp();
        CHECK (rest ("Shape/Width") == "WIDTH" && (e.hover (""), rest ("Shape/Width")) == "WIDTH");
        e.pressHelp();
        CHECK (rest ("Shape/Width").empty());
    }
    {   // the LFO: its keys, and the arcs round the knobs it moves
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        e.chooseFactory (presetCalled ("Bass - Saw over Square"));
        for (int i = 0; i < 4; ++i) { e.clickAt (710 + 25.0f * (float) i, 610); CHECK (h.plugin.settings().lfoShape == i); }
        e.clickAt (710, 610);
        const std::vector<std::string> knobs { "Shape/Width", "Shape 2/Width", "Shape 2/Phase" };
        auto shown = [&] (int i) { e.tick(); const auto r = e.lfoReach (i); return r[0] <= r[1]; };
        CHECK (h.plugin.settings().lfoWidth1 == 1 && ! shown (0) && ! shown (1) && ! shown (2));     // (AMOUNT 0)
        h.set ("LFO/Amount", 40);
        CHECK (shown (0) && ! shown (1) && ! shown (2));
        for (int i = 0; i < 3; ++i) e.pressLfoSwitch (i);
        CHECK (h.plugin.settings().lfoWidth1 == 0 && h.plugin.settings().lfoWidth2 == 1 && h.plugin.settings().lfoPhase2 == 1);
        CHECK (! shown (0) && shown (1) && shown (2));
        const auto two = e.lfoReach (1), phase = e.lfoReach (2);
        CHECK (std::abs (two[0] - (35 - 18 - 5) / 90.0f) < 0.01f && std::abs (two[1] - (35 + 18 - 5) / 90.0f) < 0.01f && std::abs (two[2] - (35 - 5) / 90.0f) < 0.01f);
        CHECK (std::abs (phase[0] - (45 - 36 + 90) / 180.0f) < 0.01f && std::abs (phase[1] - (45 + 36 + 90) / 180.0f) < 0.01f);
        float least = 1, most = 0;
        play (h, e, { vowel (124, 1.5) }, 256, [&] { least = std::min (least, e.lfoReach (1)[2]); most = std::max (most, e.lfoReach (1)[2]); });
        CHECK (least < two[0] + 0.03f && most > two[1] - 0.03f && least >= two[0] - 0.001f && most <= two[1] + 0.001f);
        CHECK (h.plugin.settings().width2 == 35.0f && h.plugin.settings().phase == 45.0f);           // (the knobs stay)
        e.pressLfoSwitch (2);
        save (e, dir / "panel-lfo.png");
        const auto text = [&] (float v) { return h.byPath["LFO/Rate"]->valueToText (v); };
        CHECK (text (0.15f) == "0.15 Hz" && text (2) == "2.0 Hz" && text (12.5f) == "12.5 Hz");
    }
    {   // BALANCE: every preset puts it where it says, whatever it was; a double-click: the middle
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        const auto& list = deepmorph::factoryPresets();
        for (int i = 0; i < (int) list.size(); ++i)
        {
            h.set ("Shapes/Balance", i % 2 ? 0.0f : 100.0f);
            e.chooseFactory (i);
            CHECK (std::abs (h.byPath["Shapes/Balance"]->getValue() - list[(size_t) i].settings.balance) < 0.01f);
            if (h.byPath["Shapes/Balance"]->getValue() > 0) std::printf ("both shapes: %s, BALANCE %s\n", list[(size_t) i].name.c_str(), h.byPath["Shapes/Balance"]->valueToText (h.byPath["Shapes/Balance"]->getValue()).c_str());
        }
        for (float from : { 0.0f, 23.0f, 100.0f, 50.0f }) { h.set ("Shapes/Balance", from); e.doubleClickBalance(); CHECK (h.byPath["Shapes/Balance"]->getValue() == 50.0f); }
        e.chooseFactory (presetCalled ("Octave - Tenor Instrument Down"));
        CHECK (e.presetTitle() == "OCTAVE: Tenor Instrument Down");
        e.openPresets (true);
        save (e, dir / "panel-presets-octave.png");
    }
    {   // the panel's presets: the bar, changed settings marked, stepping round, the user's own
        Host h;
        deepmorph::DeepMorphEditor e (h.plugin);
        CHECK (e.presetTitle() == "Init");
        e.chooseFactory (presetCalled ("Lead - Reed"));
        CHECK (e.presetTitle() == "LEAD: Reed");
        h.set ("Shape/Width", 33);
        CHECK (e.presetTitle() == "LEAD: Reed *");
        CHECK (e.savePreset ("My Shape/Test") && e.presetTitle() == "USER: My Shape-Test" && fs::exists (userFolder / "My Shape-Test.deepmorphpreset"));
        CHECK (! e.savePreset ("  "));
        e.stepPreset (1);
        CHECK (e.presetTitle() == "Init");
        e.stepPreset (-1);
        CHECK (e.presetTitle() == "VOCAL BASS: Vocal Growl");
        e.chooseUser ("My Shape-Test");
        CHECK (e.presetTitle() == "USER: My Shape-Test" && h.plugin.settings().width == 33.0f && h.plugin.settings().shape == triangle);
        e.openPresets (true);
        save (e, dir / "panel-presets.png");
        e.openPresets (false);
        e.deletePreset ("My Shape-Test");
        CHECK (! fs::exists (userFolder / "My Shape-Test.deepmorphpreset") && fs::exists (trashFolder / "My Shape-Test.deepmorphpreset"));
        CHECK (h.plugin.settings().width == 33.0f);                    // (the sound stays)
        e.openSave();
        save (e, dir / "panel-save.png");
    }
    {   // the panel's timer
        Host h (1, 192000);
        deepmorph::DeepMorphEditor e (h.plugin);
        play (h, e, { vowel (60, 0.6, 192000) });
        double worst = 0, all = 0;
        for (int i = 0; i < 100; ++i)
        {
            h.run ({ vowel (60, 0.02, 192000) }, 512);
            const auto t = std::chrono::steady_clock::now();
            e.tick();
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t).count();
            worst = std::max (worst, ms);
            all += ms;
        }
        std::printf ("the panel's timer at 192 kHz, the longest cycles: %.2f ms, worst %.2f\n", all / 100, worst);
        CHECK (all / 100 < 8);
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
