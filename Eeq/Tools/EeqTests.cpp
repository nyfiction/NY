// Eeq's offline tests: the plug-in driven as a host drives it (makeasound's ProcessContext), LEARN end to end on
// sounds whose resonances are known, the panel (every parameter has a control; a picture). Run by Tools/build.sh.
#include "EeqPlugin.h"
#include "EeqEditor.h"
#include "PanelPicture.h"
#include <eacp/Graphics/Graphics.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <new>
#include <random>
#include <set>
#include <thread>
#include <chrono>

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
constexpr double pi = 3.14159265358979323846;

namespace
{

// The plug-in in a pretend host: blocks of `block` frames of the host's audio, in place
struct Host
{
    eeq::EeqPlugin plugin;
    MakeASound::ProcessContext context;
    MakeASound::BusLayout layout;
    double rate;
    std::map<std::string, MakeASound::Parameter*> byPath;
    explicit Host (int channels = 2, double r = 48000.0) : rate (r)
    {
        layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 512;
        spec.layout = layout;
        plugin.prepare (spec);
        context.prepare (layout);
        plugin.parameters().forEach ([this] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                                     { byPath[std::string (id)] = &p; });
    }
    bool set (const std::string& path, float plain)
    {
        auto it = byPath.find (path);
        if (it == byPath.end()) return false;
        it->second->setValue (plain);
        return true;
    }
    float get (const std::string& path) { auto it = byPath.find (path); return it == byPath.end() ? -999.0f : it->second->getValue(); }
    // (between blocks: `between (pos)`, e.g. Learn's worker step or a panel tick)
    void run (std::vector<std::vector<float>>& ch, int block = 300, const std::function<void (int)>& between = {})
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
    }
    // Learn on these samples (threadless: the worker's steps between blocks), then apply; returns the bands set
    int learn (std::vector<std::vector<float>> audio, int source = 0)
    {
        set ("Learn/Source", (float) source);
        plugin.learner().threadless = true;
        plugin.startLearning();
        run (audio, 512, [this] (int pos) { if (pos % 2048 == 0) plugin.learner().workForTests(); });
        plugin.learner().stop();
        return plugin.applyIfReady();
    }
};

// pinkish noise through a +10 dB Q 15 resonance at 450 Hz, and a 3150 Hz whistle; stereo
std::vector<std::vector<float>> resonant (int n, double rate)
{
    std::mt19937 rng (3);
    std::normal_distribution<float> g (0, 0.05f);
    std::vector<std::vector<float>> s (2, std::vector<float> ((size_t) n));
    const double A = std::pow (10.0, 10.0 / 40.0), w = 2 * pi * 450 / rate, al = std::sin (w) / 30, a0 = 1 + al / A;
    const double b0 = (1 + al * A) / a0, b1 = -2 * std::cos (w) / a0, b2 = (1 - al * A) / a0, a2 = (1 - al / A) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, lp = 0;
    for (int i = 0; i < n; ++i)
    {
        const double wn = g (rng);
        lp = 0.97 * lp + 0.03 * wn;
        const double x = 0.5 * wn + 4 * lp;
        const double y = b0 * x + b1 * x1 + b2 * x2 - b1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        const float v = (float) (y + 0.01 * std::sin (2 * pi * 3150 * i / rate));
        s[0][(size_t) i] = v;
        s[1][(size_t) i] = 0.9f * v;
    }
    return s;
}

// a drum: a hit every 0.5 s (a noise crack, a 180 Hz body gone in ~80 ms, a 410 Hz overtone ringing on); stereo
std::vector<std::vector<float>> drum (int n, double rate)
{
    std::mt19937 rng (6);
    std::normal_distribution<float> g (0, 1.0f);
    std::vector<std::vector<float>> s (2, std::vector<float> ((size_t) n));
    const int every = (int) (0.5 * rate);
    for (int i = 0; i < n; ++i)
    {
        const double t = (i % every) / rate;
        const float v = (float) (0.3 * g (rng) * std::exp (-t / 0.015) + 0.6 * std::sin (2 * pi * 180 * t) * std::exp (-t / 0.08)
                                 + 0.12 * std::sin (2 * pi * 410 * t) * std::exp (-t / 0.35)) + 0.0005f * g (rng);
        s[0][(size_t) i] = s[1][(size_t) i] = v;
    }
    return s;
}
double rmsDb (const std::vector<float>& x, int from, int to)
{
    double s = 0;
    for (int i = from; i < to; ++i) s += (double) x[(size_t) i] * x[(size_t) i];
    return 10 * std::log10 (s / std::max (1, to - from) + 1e-30);
}
} // namespace

int main()
{
    const double rate = 48000;
    // the parameters: what songs will keep; everything off by default (the filters too: the owner)
    {
        Host h;
        std::set<std::string> ids;
        int count = 0;
        h.plugin.parameters().forEach ([&] (MakeASound::Parameter&, std::string_view id, std::string_view, bool, bool, auto) { ++count; ids.insert (std::string (id)); });
        CHECK ((int) ids.size() == count);
        for (int k = 1; k <= 8; ++k)
            for (const char* p : { "On", "Frequency", "Cut", "Q", "Mode", "Threshold", "Kind" })
                CHECK (ids.count ("Band " + std::to_string (k) + "/" + p) == 1);
        for (const char* p : { "Filters/HPF", "Filters/HPF frequency", "Filters/HPF type", "Filters/LPF", "Filters/LPF frequency", "EQ/Depth",
                               "EQ/Output", "EQ/Listen", "Learn/Source", "Learn/Sensitivity" })
            CHECK (ids.count (p) == 1);
        CHECK (h.get ("Filters/HPF") == 0.0f && h.get ("Filters/LPF") == 0.0f && h.get ("Band 1/On") == 0.0f);
        CHECK (h.plugin.latencySamples() == 0);
        // as it opens: the sound untouched, bit for bit
        auto a = resonant (48000, rate), b = a;
        h.run (b);
        bool same = true;
        for (int c = 0; c < 2; ++c) for (size_t i = 0; i < a[0].size(); ++i) same = same && a[(size_t) c][i] == b[(size_t) c][i];
        CHECK (same);
        // a Vintage filter: 31 samples late, reported
        h.set ("Filters/HPF", 1); h.set ("Filters/HPF type", 8);
        CHECK (h.plugin.latencySamples() == 31 && h.plugin.takeLatencyChanged());
        h.set ("Filters/HPF", 0);
        CHECK (h.plugin.latencySamples() == 0);
    }
    // nothing allocates while playing, with every setting moving
    {
        Host h;
        auto a = resonant (48000, rate);
        counting = true;
        allocations = 0;
        int step = 0;
        h.run (a, 300, [&] (int)
        {
            ++step;
            for (auto& [path, p] : h.byPath)
                if (path != "Bypass") p->setValue (p->minValue() + (p->maxValue() - p->minValue()) * (float) ((step * 7 + (int) path.size()) % 10) / 9.0f);
        });
        counting = false;
        CHECK (allocations == 0);
    }
    // LEARN: the resonance and the whistle found, set as bands, and the output has them lower
    {
        Host h;
        const auto in = resonant (48000 * 12, rate);
        const int set = h.learn (in);
        CHECK (set >= 2);
        bool at450 = false, at3150 = false;
        for (int k = 0; k < 8; ++k)
        {
            const std::string b = "Band " + std::to_string (k + 1) + "/";
            if (h.get (b + "On") < 0.5f) continue;
            const float f = h.get (b + "Frequency");
            std::printf ("  learned band %d: %.1f Hz Q %.1f cut %.1f %s %s\n", k + 1, f, h.get (b + "Q"), h.get (b + "Cut"),
                         h.get (b + "Mode") >= 0.5f ? "dynamic" : "static", eeq::kindNames()[(size_t) h.get (b + "Kind")].c_str());
            if (std::abs (f / 450.0f - 1.0f) < 0.02f) at450 = h.get (b + "Cut") <= -5.0f && h.get (b + "Kind") == 3.0f;   // Boxy
            if (std::abs (f / 3150.0f - 1.0f) < 0.01f) at3150 = h.get (b + "Cut") <= -6.0f;
        }
        CHECK (at450 && at3150);
        // the output: a narrow band around 450 Hz comes down by about the cut, the octave around 1 kHz is left alone
        auto out = in;
        h.plugin.reset();
        h.run (out);
        auto bandRms = [&] (const std::vector<float>& x, double f, double q)
        {
            fx::BiquadFilter bp;
            bp.set (fx::Biquad::bandPass (rate, f, q));
            std::vector<float> y (x.size());
            for (size_t i = 0; i < x.size(); ++i) y[i] = bp.process (x[i]);
            return rmsDb (y, 48000, (int) y.size());
        };
        const double down450 = bandRms (in[0], 450, 20) - bandRms (out[0], 450, 20), down1k = bandRms (in[0], 1000, 1.4) - bandRms (out[0], 1000, 1.4);
        std::printf ("  450 Hz down %.1f dB, 1 kHz octave down %.2f dB\n", down450, down1k);
        CHECK (down450 > 4.0 && std::abs (down1k) < 0.5);
        // a song keeps it
        const auto saved = h.plugin.saveState (MakeASound::StateContext::Session);
        Host h2;
        h2.plugin.loadState (saved, MakeASound::StateContext::Session);
        CHECK (h2.get ("Band 1/On") == h.get ("Band 1/On") && h2.get ("Band 1/Frequency") == h.get ("Band 1/Frequency") && h2.get ("Band 1/Kind") == h.get ("Band 1/Kind"));
    }
    // LEARN with too little sound: nothing changes
    {
        Host h;
        std::vector<std::vector<float>> quiet (2, std::vector<float> (48000, 0.0f));
        CHECK (h.learn (quiet) == 0 && h.get ("Band 1/On") == 0.0f);
    }
    // LEARN on its own thread, as in a host
    {
        Host h;
        h.plugin.startLearning();
        auto a = resonant (48000 * 5, rate);
        h.run (a, 512, [] (int pos) { if (pos % 4096 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (2)); });
        std::this_thread::sleep_for (std::chrono::milliseconds (150));
        CHECK (h.plugin.learner().secondsHeard() > 3.0);
        // STOP returns at once (the panel never waits for the analysis: the worker finishes it)
        const auto t0 = std::chrono::steady_clock::now();
        h.plugin.learner().stop();
        CHECK (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds (20));
        int set = 0;
        for (int i = 0; i < 200 && set == 0; ++i) { set = h.plugin.applyIfReady(); if (set == 0) std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        CHECK (set > 0 && h.get ("Band 1/On") == 1.0f);
    }
    // LEARN stops by itself once it has learned: a steady sound after ~8 s of it; a drum (recognised under General)
    // after a few hits
    {
        Host h;
        h.plugin.learner().threadless = true;
        h.set ("Learn/Source", 0);
        h.plugin.startLearning();
        auto a = resonant (48000 * 20, rate);
        h.run (a, 512, [&] (int pos) { if (pos % 2048 == 0) h.plugin.learner().workForTests(); });
        const auto& l = h.plugin.learner();
        std::printf ("  steady sound: stopped by itself after %.1f s\n", l.secondsHeard());
        CHECK (l.stoppedByItself() && l.secondsHeard() >= eeq::Learner::otherSeconds && l.secondsHeard() < 12.0);
        CHECK (h.plugin.applyIfReady() > 0);
        CHECK (h.get ("EQ/Release") == 150.0f);   // (0.5.0) not a drum: the default release

        Host d;
        d.plugin.learner().threadless = true;
        d.set ("Learn/Source", 0);
        d.plugin.startLearning();
        auto hits = drum (48000 * 20, rate);
        d.run (hits, 512, [&] (int pos) { if (pos % 2048 == 0) d.plugin.learner().workForTests(); });
        const auto& m = d.plugin.learner();
        std::printf ("  drum: heard as %s, stopped by itself after %.1f s, %d clean hits\n", rs::sourceName (m.recognised().source),
                     m.secondsHeard(), m.hitsHeard());
        CHECK (m.recognised().source == rs::Source::snareTom);
        CHECK (m.stoppedByItself() && m.secondsHeard() <= eeq::Learner::drumMaxSeconds + 0.5 && m.hitsHeard() >= eeq::Learner::drumHits);
        CHECK (d.plugin.applyIfReady() > 0);
        // (0.5.0) a drum that rings: Learn sets the release to hold the cut from hit to hit (hits every 0.5 s), and
        // its rings cut from 0 dB on
        std::printf ("  drum: release %.0f ms\n", d.get ("EQ/Release"));
        CHECK (d.get ("EQ/Release") >= 600.0f && d.get ("EQ/Release") <= 800.0f);
        int rings = 0;
        for (int k = 1; k <= eeq::bandCount; ++k)
        {
            const std::string b = "Band " + std::to_string (k) + "/";
            if (d.get (b + "On") >= 0.5f && eeq::kindNames()[(size_t) d.get (b + "Kind")] == "Ring") { ++rings; CHECK (d.get (b + "Threshold") == 0.0f); }
        }
        CHECK (rings > 0);
    }
    // (0.7.2) a drum played too fast for clean hits (a hit every 0.15 s: no hit's tail is heard to its end) doesn't
    // stop at 12 s with no ring measured: it listens on to 20 s
    {
        Host f;
        f.plugin.learner().threadless = true;
        f.set ("Learn/Source", 3);   // (Snare / Tom)
        f.plugin.startLearning();
        std::vector<std::vector<float>> fast (2, std::vector<float> ((size_t) (48000 * 25)));
        std::mt19937 rng (12);
        std::normal_distribution<float> g (0, 1.0f);
        const int every = (int) (0.15 * rate);
        for (size_t i = 0; i < fast[0].size(); ++i)
        {
            const double t = (double) ((int) i % every) / rate;
            fast[0][i] = fast[1][i] = (float) (0.3 * g (rng) * std::exp (-t / 0.015) + 0.6 * std::sin (2 * pi * 180 * t) * std::exp (-t / 0.08)
                                               + 0.12 * std::sin (2 * pi * 410 * t) * std::exp (-t / 0.35));
        }
        f.run (fast, 512, [&] (int pos) { if (pos % 2048 == 0) f.plugin.learner().workForTests(); });
        const auto& l = f.plugin.learner();
        std::printf ("  fast drum: %d clean hits, stopped after %.1f s\n", l.hitsHeard(), l.secondsHeard());
        CHECK (l.hitsHeard() < eeq::Learner::drumRingHits && l.secondsHeard() >= eeq::Learner::maxSeconds - 0.5);
    }
    // the panel: every parameter has a control (Kind: shown in its band's title; Listen: the bands' LISTEN keys;
    // the filters' resonance: Mug Synth's characters, not on the panel yet); LEARN's button; a picture
    {
        Host h;
        eeq::EeqEditor editor (h.plugin);
        int missing = 0;
        for (const auto& [path, p] : h.byPath)
            if (path != "Bypass" && ! path.ends_with ("/Kind") && path != "EQ/Listen" && path != "Filters/HPF resonance"
                && path != "Filters/LPF resonance" && ! editor.showsParameter (path)) { ++missing; std::printf ("  no control for %s\n", path.c_str()); }
        CHECK (missing == 0);
        h.plugin.learner().threadless = true;
        editor.pressLearn();
        CHECK (editor.learnLabel() == "LEARNING...");   // (0.8.0, the owner: not "STOP")
        auto a = resonant (48000 * 6, rate);   // (less than Learn needs to stop by itself: STOP below)
        h.run (a, 512, [&] (int pos) { if (pos % 2048 == 0) h.plugin.learner().workForTests(); if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
        namespace fs = std::filesystem;
        const fs::path dir = EEQ_TEST_OUTPUT;
        fs::create_directories (dir);
        auto shot = [&] (const char* name)
        {
            const auto png = editor.snapshotPNG (2.0f);
            CHECK (png.size() > 1000);
            std::ofstream (dir / name, std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        };
        shot ("panel-listening.png");
        // (0.7.0) twelve bands, eight showing: the row scrolls to band 12 and back
        CHECK (editor.bandsScrolled() == 0.0f);
        editor.showBand (11);
        CHECK (editor.bandsScrolled() > 0.0f);
        shot ("panel-bands-9-12.png");
        editor.showBand (0);
        CHECK (editor.bandsScrolled() == 0.0f);
        editor.pressLearn();   // STOP: applied on the next tick
        editor.tick();
        CHECK (editor.learnLabel() == "LEARN" && h.get ("Band 1/On") == 1.0f);
        h.set ("Filters/HPF", 1); h.set ("Filters/HPF frequency", 60);
        auto b = resonant (48000 * 2, rate);
        h.run (b, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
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
        // (0.9.0) the metal background: built in, made for this panel's size, and drawn (an empty part of the frame, at
        // the bottom left by the screw, looks as in the picture)
        {
            using eacp::Graphics::Image;
            const auto metal = Image::decode (eeq::PanelPicture, eeq::PanelPictureSize);
            const auto [w, hgt] = editor.size();
            CHECK (metal.isValid() && metal.width() == w * 2 && metal.height() == hgt * 2);
            const auto png = editor.snapshotPNG (2.0f);
            const auto drawn = Image::decode (png.data(), (int) png.size());
            CHECK (drawn.width() == metal.width() && drawn.height() == metal.height());
            double apart = 0.0;
            int n = 0;
            for (int y = metal.height() - 60; y < metal.height() - 10; ++y)
                for (int x = 4; x < 40; ++x, ++n)
                    apart += std::abs (metal.at (x, y).g - drawn.at (x, y).g);
            std::printf ("  background: %.4f from the picture\n", apart / n);
            CHECK (apart / n < 0.02);
        }
        // CLEAR: every setting but the Source at its default (the filters too), not learned; every click; also while
        // Learn listens; and the panel opening again afterwards does not start Learn (the bands stay cleared)
        CHECK (h.plugin.hasLearned());
        auto notCleared = [&]
        {
            int n = 0;
            for (const auto& [path, p] : h.byPath)
                if (path != "Bypass" && path != "Learn/Source" && p->getValue() != p->defaultValue()) { ++n; std::printf ("  not cleared: %s\n", path.c_str()); }
            return n;
        };
        h.set ("Learn/Source", 4);   // Kick
        h.set ("Learn/Sensitivity", 150);
        editor.pressClear();
        editor.tick();
        CHECK (notCleared() == 0 && h.get ("Filters/HPF") == 0.0f && ! h.plugin.hasLearned() && h.get ("Learn/Source") == 4.0f);
        // (0.7.5, the owner: "when I press CLEAR all the cut-boosts get set to -6 dB; it should be zero")
        for (int k = 1; k <= 12; ++k) CHECK (h.get ("Band " + std::to_string (k) + "/Cut") == 0.0f);
        // (0.7.6, the owner: "after CLEAR the graph's line keeps showing bands lowered") with no sound since (the
        // host's transport stopped), the live curve and every band's bar are flat at once
        {
            auto* live = dynamic_cast<fx::ResonanceView*> (&h.plugin.eq());
            CHECK (live != nullptr);
            double worst = 0.0;
            for (double hz = 30.0; hz < 18000.0; hz *= 1.02) worst = std::max (worst, std::abs (20.0 * std::log10 (live->liveMagnitudeAt (hz, rate))));
            CHECK (worst < 0.01);
            for (int k = 0; k < 12; ++k) CHECK (live->cutNowDb (k) == 0.0f);
        }
        for (int round = 0; round < 3; ++round)
        {
            h.set ("Band 2/On", 1); h.set ("Band 2/Cut", 9); h.set ("EQ/Depth", 60); h.set ("Filters/LPF", 1);
            editor.pressClear();
            editor.tick();
            CHECK (notCleared() == 0 && h.get ("Learn/Source") == 4.0f);
        }
        editor.onRemoved();
        editor.onAttached();
        CHECK (h.plugin.learner().phase() == eeq::Learner::Phase::idle);
        h.set ("Learn/Source", 0);
        editor.pressLearn();
        CHECK (editor.learnLabel() == "LEARNING...");   // (0.8.0, the owner: not "STOP")
        editor.pressClear();
        CHECK (editor.learnLabel() == "LEARN" && h.plugin.learner().phase() == eeq::Learner::Phase::idle);
        shot ("panel-cleared.png");
        // (0.8.0) POPS: dim, "Voice only", outside Voice; lit on Voice
        h.set ("Pops/Fix", 50);
        editor.tick();
        shot ("panel-pops-general.png");
        h.set ("Learn/Source", 1);
        editor.tick();
        shot ("panel-pops-voice.png");
        std::printf ("  pictures: %s\n", dir.string().c_str());
    }
    // CLEAR while a Learn on its own thread is finishing, or has finished but is not applied yet: nothing comes back
    for (const bool waitForReady : { false, true })
    {
        Host h;
        eeq::EeqEditor editor (h.plugin);
        h.plugin.startLearning();
        auto a = resonant (48000 * 5, rate);
        h.run (a, 512, [] (int pos) { if (pos % 4096 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (2)); });
        std::this_thread::sleep_for (std::chrono::milliseconds (150));
        h.plugin.learner().stop();
        if (waitForReady)
            for (int i = 0; i < 300 && h.plugin.learner().phase() != eeq::Learner::Phase::ready; ++i) std::this_thread::sleep_for (std::chrono::milliseconds (10));
        editor.pressClear();
        std::this_thread::sleep_for (std::chrono::milliseconds (300));
        for (int i = 0; i < 5; ++i) editor.tick();
        int on = 0;
        for (int k = 0; k < 8; ++k) on += h.get ("Band " + std::to_string (k + 1) + "/On") >= 0.5f ? 1 : 0;
        CHECK (on == 0 && h.plugin.learner().phase() == eeq::Learner::Phase::idle && ! h.plugin.hasLearned());
    }
    // the panel opening: an Eeq that has not learned starts Learn; one that has does not; a song from before 0.3.0
    // (no "learned") counts as learned when a band is on
    {
        Host h;
        h.plugin.learner().threadless = true;
        eeq::EeqEditor editor (h.plugin);
        editor.onAttached();
        CHECK (h.plugin.learner().phase() == eeq::Learner::Phase::listening);
        editor.onRemoved();
        h.plugin.learner().cancel();

        Host g;
        g.plugin.learner().threadless = true;
        CHECK (g.learn (resonant (48000 * 12, rate)) >= 2 && g.plugin.hasLearned());
        const auto saved = g.plugin.saveState (MakeASound::StateContext::Session);
        Host g2;
        g2.plugin.loadState (saved, MakeASound::StateContext::Session);
        CHECK (g2.plugin.hasLearned());
        eeq::EeqEditor e2 (g2.plugin);
        e2.onAttached();
        CHECK (g2.plugin.learner().phase() == eeq::Learner::Phase::idle);
        e2.onRemoved();
        std::string old = saved;
        if (const auto at = old.find ("\"learned\""); at != std::string::npos)
        {
            const auto end = old.find_first_of (",}", at);
            old.erase (at, end - at + (old[end] == ',' ? 1 : 0));
        }
        CHECK (old.find ("learned") == std::string::npos);
        Host g3;
        g3.plugin.loadState (old, MakeASound::StateContext::Session);
        CHECK (g3.plugin.hasLearned());
        Host fresh;
        fresh.plugin.loadState (Host().plugin.saveState (MakeASound::StateContext::Session), MakeASound::StateContext::Session);
        CHECK (! fresh.plugin.hasLearned());
    }
    // a band boosts too (0 dB is the middle of its range): +6 dB at its frequency
    {
        Host h;
        h.set ("Band 1/On", 1); h.set ("Band 1/Frequency", 1000); h.set ("Band 1/Cut", 6); h.set ("Band 1/Q", 8);
        h.plugin.applyParameters();
        CHECK (std::abs (20 * std::log10 (h.plugin.eq().magnitudeAt (1000, rate)) - 6.0) < 0.01);
    }
    // (0.6.0, the owner) LEARN clears first: every setting back to its default but Learn's own (Source, Sensitivity)
    // and the analyser's view; LEARN ALL the same in every Eeq it reaches
    {
        eeq::LearnAll::busForTests = "Eeq.tests.learnClears";
        Host a, b;
        for (Host* h : { &a, &b })
        {
            h->plugin.learner().threadless = true;
            h->set ("Filters/HPF", 1.0f);
            h->set ("Band 5/On", 1.0f);
            h->set ("Band 5/Cut", -9.0f);
            h->set ("EQ/Depth", 50.0f);
            h->set ("EQ/Release", 700.0f);
            h->set ("Learn/Source", 4.0f);
            h->set ("Learn/Sensitivity", 150.0f);
            h->set ("Panel/Analyser", 2.0f);
        }
        auto cleared = [] (Host& h)
        {
            return h.get ("Filters/HPF") == 0.0f && h.get ("Band 5/On") == 0.0f && h.get ("Band 5/Cut") == 0.0f
                   && h.get ("EQ/Depth") == 100.0f && h.get ("EQ/Release") == 150.0f
                   && h.get ("Learn/Source") == 4.0f && h.get ("Learn/Sensitivity") == 150.0f && h.get ("Panel/Analyser") == 2.0f;
        };
        eeq::EeqEditor editor (a.plugin);
        editor.pressLearn();
        CHECK (cleared (a) && a.plugin.learner().phase() == eeq::Learner::Phase::listening && ! a.plugin.hasLearned());
        CHECK (b.get ("Filters/HPF") == 1.0f);   // (LEARN: this Eeq only)
        editor.pressLearn();   // (stop)
        a.plugin.learner().workForTests();
        editor.pressLearnAll();
        b.plugin.tickTimer();
        CHECK (cleared (b) && b.plugin.learner().phase() == eeq::Learner::Phase::listening);
        editor.pressLearnAll();   // (STOP ALL)
        for (Host* h : { &a, &b }) { h->plugin.tickTimer(); h->plugin.learner().workForTests(); h->plugin.tickTimer(); }
        eeq::LearnAll::busForTests.clear();
    }

    // LEARN ALL (0.4.0): a click in one panel starts Learn in every Eeq (their panels closed: the plug-ins' own timers);
    // each stops by itself and sets itself; the panel tells how many have finished and, at the end, how it went.
    // A silent track waits until STOP ALL (then: heard too little). An Eeq made afterwards does not join that request.
    {
        eeq::LearnAll::busForTests = "Eeq.tests.learnAll";
        Host a, b, c;
        for (Host* h : { &a, &b, &c }) h->plugin.learner().threadless = true;
        a.plugin.trackNameForTests = "Kick";
        b.plugin.trackNameForTests = "Snare";
        c.plugin.trackNameForTests = "Tom 1";
        eeq::EeqEditor editor (a.plugin);
        CHECK (editor.allLabel() == "LEARN ALL");
        editor.pressLearnAll();
        b.plugin.tickTimer();
        c.plugin.tickTimer();
        for (Host* h : { &a, &b, &c }) CHECK (h->plugin.learner().phase() == eeq::Learner::Phase::listening);
        auto o = a.plugin.learnAll().overview();
        CHECK (o.total == 3 && o.listening == 3 && o.running());
        CHECK (editor.allLabel() == "STOP ALL 0/3");
        editor.tick();
        CHECK (editor.note() == "Still learning: 3 of 3 Eeqs");
        CHECK ((editor.allRows() == std::vector<std::string> { "Kick (here): 0 s", "Snare: 0 s", "Tom 1: 0 s" }));
        auto play = [] (Host& h, std::vector<std::vector<float>> audio)
        {
            h.run (audio, 512, [&] (int pos)
            {
                if (pos % 2048 == 0) h.plugin.learner().workForTests();
                if (pos % 4096 == 0) h.plugin.tickTimer();
            });
            h.plugin.learner().workForTests();
            h.plugin.tickTimer();
        };
        play (b, drum (48000 * 20, rate));   // b first: a closed panel sets itself
        CHECK (b.plugin.hasLearned() && b.get ("Band 1/On") == 1.0f);
        play (a, resonant (48000 * 20, rate));
        editor.tick();
        CHECK (a.plugin.hasLearned() && a.get ("Band 1/On") == 1.0f);
        o = a.plugin.learnAll().overview();
        std::printf ("  LEARN ALL: %s, %d of %d set\n", editor.allLabel().c_str(), o.set, o.total);
        CHECK (o.set == 2 && o.listening == 1 && editor.allLabel() == "STOP ALL 2/3");
        // which track's Eeq is still learning: first in the list
        auto rows = editor.allRows();
        for (auto& r : rows) std::printf ("    %s\n", r.c_str());
        // (0.4.2) and what each heard its sound as: the drum a snare / tom, the steady sound something else
        CHECK (rows.size() == 3 && rows[0] == "Tom 1: 0 s" && rows[1] == "Kick (here): other, set" && rows[2] == "Snare: snare/tom, set");
        CHECK (editor.note() == "Still learning: 1 of 3 Eeqs");
        {
            const auto png = editor.snapshotPNG (2.0f);
            CHECK (png.size() > 1000);
            std::filesystem::create_directories (EEQ_TEST_OUTPUT);
            std::ofstream (std::filesystem::path (EEQ_TEST_OUTPUT) / "panel-learn-all.png", std::ios::binary)
                .write ((const char*) png.data(), (std::streamsize) png.size());
        }
        // c's track is silent: STOP ALL
        editor.pressLearnAll();
        c.plugin.tickTimer();
        c.plugin.learner().workForTests();
        c.plugin.tickTimer();
        editor.tick();
        std::printf ("  after STOP ALL: \"%s\"\n", editor.note().c_str());
        CHECK (editor.allLabel() == "LEARN ALL" && editor.note() == "2 of 3 set; 1 heard too little");
        CHECK (! c.plugin.hasLearned() && c.get ("Band 1/On") == 0.0f);
        rows = editor.allRows();
        CHECK (rows.size() == 3 && rows[2] == "Tom 1: quiet");
        // again, every track playing: all three set; a fourth Eeq made meanwhile stays out of it
        editor.pressLearnAll();
        Host d;
        b.plugin.tickTimer(); c.plugin.tickTimer(); d.plugin.tickTimer();
        CHECK (d.plugin.learner().phase() == eeq::Learner::Phase::idle);
        play (b, drum (48000 * 20, rate));
        play (c, drum (48000 * 20, rate));
        play (a, resonant (48000 * 20, rate));
        editor.tick();
        std::printf ("  second LEARN ALL: \"%s\"\n", editor.note().c_str());
        CHECK (editor.note() == "All 3 Eeqs learned and set" && c.plugin.hasLearned());
        // (0.4.2, the owner) after it, LEARN is this Eeq's alone: the others stay as they are, LEARN ALL isn't running,
        // and STOP ALL can't touch it; LEARN ALL again is all of them again
        editor.pressLearn();
        for (Host* h : { &b, &c, &d }) h->plugin.tickTimer();
        CHECK (a.plugin.learner().phase() == eeq::Learner::Phase::listening);
        CHECK (b.plugin.learner().phase() == eeq::Learner::Phase::idle && c.plugin.learner().phase() == eeq::Learner::Phase::idle);
        CHECK (! a.plugin.learnAll().overview().running() && editor.allLabel() == "LEARN ALL" && editor.allRows().empty());
        a.plugin.learnAll().requestStop();
        a.plugin.tickTimer();
        CHECK (a.plugin.learner().phase() == eeq::Learner::Phase::listening);   // (still its own Learn)
        editor.pressLearn();   // (stop it)
        a.plugin.learner().workForTests();
        a.plugin.tickTimer();
        editor.pressLearnAll();
        for (Host* h : { &b, &c }) h->plugin.tickTimer();
        CHECK (a.plugin.learnAll().overview().listening == 3);
        editor.pressLearnAll();   // (STOP ALL: done with)
        for (Host* h : { &a, &b, &c }) { h->plugin.tickTimer(); h->plugin.learner().workForTests(); h->plugin.tickTimer(); }
        // an Eeq that goes away leaves the bus
        { Host e; CHECK (e.plugin.learnAll().available()); }
        CHECK (a.plugin.learnAll().overview().total == 3);
        eeq::LearnAll::busForTests.clear();
    }

    // (0.8.0, the owner: "vocalists singing B and P too close to the mic") POPS: its own parameter, off by default and
    // after every older one; it acts only on Voice (the owner); LEARN on Voice turns it on when it hears pops and
    // leaves it off on a voice without them; LEARN anywhere else, and CLEAR, put it off
    {
        // short sung syllables (130 Hz, ten harmonics), one every 0.6 s; with pops: a 35 Hz thump before each
        auto voice = [&] (bool pops)
        {
            const int n = 48000 * 12;
            std::vector<std::vector<float>> s (2, std::vector<float> ((size_t) n));
            for (int i = 0; i < n; ++i)
            {
                const double t = std::fmod (i / rate, 0.6);
                double v = 0;
                if (t >= 0.05 && t < 0.4)
                    for (int k = 1; k <= 10; ++k) v += 0.08 / k * std::sin (2 * pi * 130.0 * k * i / rate) * std::min (1.0, (t - 0.05) / 0.01) * std::min (1.0, (0.4 - t) / 0.02);
                if (pops && t < 0.05) v += 0.3 * std::sin (pi * t / 0.05) * std::sin (2 * pi * 35.0 * t);
                s[0][(size_t) i] = s[1][(size_t) i] = (float) v;
            }
            return s;
        };
        Host h;
        std::string last;
        h.plugin.parameters().forEach ([&] (MakeASound::Parameter&, std::string_view id, std::string_view, bool, bool, auto) { last = std::string (id); });
        CHECK (last == "Pops/Fix" && h.get ("Pops/Fix") == 0.0f);
        CHECK (h.byPath["Pops/Fix"]->valueToText (0.0f) == "off" && h.byPath["Pops/Fix"]->valueToText (50.0f) == "50%");
        // on General it does nothing (the sound bit for bit); on Voice it takes the thumps down
        h.set ("Pops/Fix", 100);
        auto in = voice (true), general = in, onVoice = in;
        h.run (general, 512);
        CHECK (general == in);
        h.set ("Learn/Source", 1);
        h.plugin.reset();
        h.run (onVoice, 512);
        const double before = rmsDb (in[0], 48000 * 3, 48000 * 3 + 2400), after = rmsDb (onVoice[0], 48000 * 3, 48000 * 3 + 2400);
        std::printf ("  POPS 100%% on Voice: a thump %.1f dB -> %.1f dB\n", before, after);
        CHECK (after < before - 8.0);
        // LEARN on Voice
        Host v, w, x;
        v.learn (voice (true), 1);
        std::printf ("  LEARN on Voice: %d pops heard, POPS %.0f\n", v.plugin.learner().popsHeard(), v.get ("Pops/Fix"));
        CHECK (v.get ("Pops/Fix") == eeq::EeqPlugin::learnedPops);
        w.learn (voice (false), 1);
        CHECK (w.plugin.learner().popsHeard() == 0 && w.get ("Pops/Fix") == 0.0f);
        x.set ("Pops/Fix", 70);
        x.learn (voice (true), 0);   // (General: LEARN clears it; it is no Voice)
        CHECK (x.get ("Pops/Fix") == 0.0f);
        v.plugin.clearAll();
        CHECK (v.get ("Pops/Fix") == 0.0f);
    }

    // (0.9.1, the owner: the displays showed sounds a bit before they were heard) live readings wait for their sound;
    // settings show at once
    {
        Host h;
        eeq::EeqEditor editor (h.plugin);
        eeq::EeqEditor late (h.plugin);   // (the second only checks the bars and the curve: a tap feeds one analyser)
        h.set ("Band 1/On", 1); h.set ("Band 1/Frequency", 1000); h.set ("Band 1/Q", 8);
        h.set ("Band 1/Cut", -12); h.set ("Band 1/Mode", 1); h.set ("Band 1/Threshold", 3); h.set ("EQ/Depth", 80);
        constexpr int wait = 10, frames = 1600;   // (a third of a second: a song with a slow plug-in)
        late.setHeardWait (wait / 30.0);
        // noise, then a tone that stands out of it, then noise again
        std::mt19937 rng (5);
        std::normal_distribution<float> noise (0.0f, 0.01f);
        std::vector<float> now, shown;
        double curveOff = 0.0;
        for (int t = 0; t < 60; ++t)
        {
            std::vector<std::vector<float>> a (2, std::vector<float> (frames));
            for (int i = 0; i < frames; ++i)
            {
                const double tone = t >= 20 && t < 40 ? 0.3 * std::sin (2.0 * pi * 1000.0 * (t * frames + i) / 48000.0) : 0.0;
                a[0][(size_t) i] = a[1][(size_t) i] = noise (rng) + (float) tone;
            }
            h.run (a, 400);
            editor.tick();
            late.tick();
            now.push_back (editor.shownCutDb (0));
            shown.push_back (late.shownCutDb (0));
            curveOff = std::max (curveOff, std::abs (late.shownCurveDb (1000.0f) - late.shownCutDb (0)));
        }
        float deepest = 0.0f, apart = 0.0f, worst = 0.0f;
        for (size_t t = wait; t < now.size(); ++t)
        {
            deepest = std::min (deepest, now[t]);
            apart = std::max (apart, std::abs (shown[t] - now[t]));
            worst = std::max (worst, std::abs (shown[t] - now[t - wait]));
        }
        std::printf ("  heard time: a Dynamic band's bar down to %.1f dB; %d ticks late within %.2f dB (up to %.1f dB from the newest); curve within %.2f dB\n",
                     deepest, wait, worst, apart, curveOff);
        CHECK (deepest < -6.0f && deepest > -9.7f);   // (-12 dB at 80 %)
        CHECK (apart > 2.0f);      // the bar does wait
        CHECK (worst < 0.11f);     // ... that long (a bar moves in steps of 0.05 dB)
        CHECK (curveOff < 0.12);   // and the curve with it
        // settings, with no sound since: at once, with no tick of the timer between
        h.set ("Band 1/Mode", 0);
        late.tick();
        CHECK (std::abs (late.shownCutDb (0) + 9.6f) < 0.06f && std::abs (late.shownCurveDb (1000.0f) + 9.6) < 0.06);
        late.pressClear();
        CHECK (late.shownCutDb (0) == 0.0f && std::abs (late.shownCurveDb (1000.0f)) < 0.01);
    }
    // the host's own figure (its delay compensation) reaches the clock the panel waits by
    {
        Host h;
        std::vector<std::vector<float>> a (2, std::vector<float> (4096));
        h.run (a, 512);
        const double without = h.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        static_cast<ny::HostLatencyTarget&> (h.plugin).hostLatency (2.0);
        const double with = h.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        std::printf ("  heard time: the panel waits %.3f s; %.3f s when the host says 2 s\n", without, with);
        CHECK (without < 1.0 && with > 1.9 && with < 2.2);
    }
    // (0.9.2) a VST3 host's figure, in samples (IAudioPresentationLatency), the same way
    {
        Host h;
        std::vector<std::vector<float>> a (2, std::vector<float> (4096));
        h.run (a, 512);
        static_cast<ny::HostLatencyTarget&> (h.plugin).hostLatencySamples (96000.0);
        const double with = h.plugin.heardClock.secondsToWait (48000.0, 1.0 / 30.0);
        std::printf ("  heard time: %.3f s when a VST3 host says 96000 samples at 48 kHz\n", with);
        CHECK (with > 1.9 && with < 2.2);
    }
    // the spectrum: a burst shows after the wait, not before
    {
        Host h;
        eeq::EeqEditor editor (h.plugin);
        editor.setHeardWait (0.1);
        auto peak = [&] { const auto& s = editor.shownSpectrumAfter(); return *std::max_element (s.begin(), s.end()); };
        int first = -1;
        for (int t = 0; t < 20; ++t)
        {
            std::vector<std::vector<float>> a (2, std::vector<float> (1600));
            for (int i = 0; i < 1600; ++i) a[0][(size_t) i] = a[1][(size_t) i] = t >= 10 ? (float) (0.3 * std::sin (2.0 * pi * 1000.0 * i / 48000.0)) : 0.0f;
            h.run (a, 400);
            editor.tick();
            if (first < 0 && peak() > -60.0f) first = t;
        }
        CHECK (first == 13);
    }

    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
