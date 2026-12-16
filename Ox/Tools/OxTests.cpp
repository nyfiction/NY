// Ox's offline tests: the plug-in driven as a host drives it (makeasound's ProcessContext, blocks of the host's audio),
// no host needed. Run by Tools/build.sh.
#include "OxPlugin.h"
#include "OxEditor.h"
#include "UserPresets.h"
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>
#include <fstream>
#include <filesystem>
#include <complex>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <new>
#include <random>
#include <set>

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

using namespace ox;
using namespace ox::plugin;
constexpr double pi = 3.14159265358979323846;

// The plug-in in a pretend host: blocks of 300 frames (never what it was prepared for), the sidechain on input 2
struct Host
{
    OxPlugin plugin;
    MakeASound::ProcessContext context;
    MakeASound::BusLayout layout;
    double rate;
    std::map<std::string, MakeASound::Parameter*> byPath;

    explicit Host (int channels = 2, double r = 48000.0, bool lite = false) : plugin (lite), rate (r)
    {
        layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 512;
        spec.layout = layout;
        plugin.prepare (spec);
        context.prepare (layout);
        plugin.params.forEach ([this] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                               { byPath[std::string (id)] = &p; });
    }
    void set (const std::string& path, float plain)
    {
        auto it = byPath.find (path);
        if (it == byPath.end()) { std::printf ("  no parameter %s\n", path.c_str()); ++failed; return; }
        it->second->setValue (plain);
    }
    void run (fx::Buffer& audio, fx::Buffer* key = nullptr, int block = 300, const std::function<void (int)>& before = {})
    {
        const int ch = audio.numChannels();
        for (int pos = 0; pos < audio.numFrames(); pos += block)
        {
            if (before) before (pos);
            const int n = std::min (block, audio.numFrames() - pos);
            float* io[2] { audio.writeChannel (0, pos), audio.writeChannel (ch - 1, pos) };
            float* side[2] {};
            static float silence[2][4096] {};
            for (int c = 0; c < 2; ++c) side[c] = key != nullptr ? key->writeChannel (std::min (c, key->numChannels() - 1), pos) : silence[c];
            context.inputs[0] = MakeASound::Buffer (io, ch, n);
            context.inputs[1] = MakeASound::Buffer (side, 2, n);
            context.outputs[0] = MakeASound::Buffer (io, ch, n);
            plugin.process (context);
        }
    }
};

static fx::Buffer tone (int ch, int n, double f, double rate, float amp)
{
    fx::Buffer b (ch, n);
    for (int c = 0; c < ch; ++c)
        for (int i = 0; i < n; ++i) b.setSampleAt (c, i, amp * (float) std::sin (2 * pi * f * i / rate + 0.3 * c));
    return b;
}
static double peakDb (const fx::Buffer& b, int from, int to = -1)
{
    float p = 0;
    for (int c = 0; c < b.numChannels(); ++c) p = std::max (p, b.peak (c, from, (to < 0 ? b.numFrames() : to) - from));
    return 20 * std::log10 (p + 1e-30);
}
// what lies above 6 kHz around a moment, for a 1 kHz tone: a click shows here
static double burstDb (const fx::Buffer& b, int from, int to, double rate)
{
    fx::BiquadFilter f[4];
    for (auto& x : f) x.set (fx::Biquad::highPass (rate, 6000, 0.7071));
    float worst = 0;
    for (int i = 0; i < to; ++i)
    {
        float y = b.sampleAt (0, i);
        for (auto& x : f) y = x.process (y);
        if (i >= from) worst = std::max (worst, std::abs (y));
    }
    return 20 * std::log10 (worst + 1e-30);
}

// the host's spec for a Host at 48 kHz (to prepare again after a preset changed the latency)
static MakeASound::ProcessSpec spec48 (Host& h)
{
    MakeASound::ProcessSpec spec;
    spec.sampleRate = h.rate;
    spec.maxBlockSize = 512;
    spec.layout = h.layout;
    return spec;
}

int main()
{
    const double rate = 48000;
    // the parameters: every section's group, ids unique, what songs will keep
    {
        Host h;
        std::set<std::string> ids;
        int count = 0;
        h.plugin.params.forEach ([&] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
        {
            ++count;
            ids.insert (std::string (id));
            // 0.4.0's additions (Quick mode) 2, 0.10.0's (LEVEL, SPEED) 3, 0.12.0's (Quick's LIMITER) 4, the rest 1:
            // Logic's parameter numbers of 0.3 never move
            // (0.12.1's COMP KEY 5, 0.14.0's Duck and Quick's DUCK 6)
            const bool added4 = id == "Quick/Limiter", added5 = id == "Quick/Comp key";
            const bool added6 = id.starts_with ("Duck/") || id == "Quick/Duck";
            const bool added3 = id == "Output/Level mode" || id == "Output/Lift" || id == "Quick/Speed";
            const bool added = ! added3 && ! added4 && ! added5 && ! added6 && (id.starts_with ("Quick/") || id == "Panel/Quick panel");
            CHECK (p.versionHint() == (added6 ? 6 : added5 ? 5 : added4 ? 4 : added3 ? 3 : added ? 2 : 1));
        });
        CHECK ((int) ids.size() == count);
        for (const char* path : { "Input/Trim", "Input/Polarity invert", "Filters/On", "Filters/HPF type", "Filters/LPF resonance",
                                  "Gate/Threshold", "EQ/Channels", "EQ/Low shape", "EQ/High-mid Q", "Compressor/Threshold",
                                  "Compressor/Sidechain", "Drive/Character", "Limiter/Mode", "Routing/Order", "Output/Width", "Output/Level" })
            CHECK (h.byPath.count (path) == 1);
        CHECK (h.byPath.count ("EQ/HPF") == 0 && h.byPath.count ("Filters/Low") == 0);   // each Channel EQ shows its half
        CHECK (h.byPath.count ("EQ/Output") == 1 && h.byPath.count ("Panel/Analyser") == 1);
        bool analyserAutomatable = true;
        h.plugin.params.forEach ([&] (MakeASound::Parameter&, std::string_view id, std::string_view, bool automatable, bool, auto)
                                 { if (id == "Panel/Analyser") analyserAutomatable = automatable; });
        CHECK (! analyserAutomatable);   // a panel setting: saved, never offered for automation
        std::printf ("%d parameters\n", count);
    }
    // layouts: mono or stereo, the sidechain mono or stereo
    {
        OxPlugin p;
        auto l = p.getBusLayout();
        CHECK (p.acceptsLayout (l));
        l.inputs[0].numChannels = l.outputs[0].numChannels = 1;
        CHECK (p.acceptsLayout (l));
        l.inputs[1].numChannels = 1;
        CHECK (p.acceptsLayout (l));
        l.outputs[0].numChannels = 2;
        CHECK (! p.acceptsLayout (l));
    }
    // neutral (the drive off, everything else as new): the sound passes bit for bit
    {
        Host h;
        h.set ("Drive/On", 0);
        fx::Buffer a = tone (2, 48000, 440, rate, 0.5f), b = a;
        h.run (b);
        bool same = true;   // (after the drive's 10 ms fade out: it was on when Ox started)
        for (int c = 0; c < 2; ++c) for (int i = 1000; i < 48000; ++i) same = same && a.sampleAt (c, i) == b.sampleAt (c, i);
        CHECK (same);
        CHECK (h.plugin.latencySamples() == 0);
    }
    // every section switched on and off while playing: no clicks (what reaches over 6 kHz stays 60 dB under the tone)
    {
        const std::vector<std::pair<std::string, std::vector<std::pair<std::string, float>>>> cases {
            { "Filters/On", { { "Filters/HPF", 1 }, { "Filters/HPF frequency", 300 } } },
            { "Gate/On", { { "Gate/Threshold", -20 } } },
            { "EQ/On", { { "EQ/High-mid", 9 } } },
            { "Compressor/On", { { "Compressor/Threshold", -30 } } },
            { "Drive/On", { { "Drive/Drive", 60 } } },
            { "Limiter/On", { { "Limiter/Mode", 1 } } },   // (Fast: its delay is kept while off, so on / off can't jump)
            { "Input/Polarity invert", {} } };
        for (const auto& [toggle, setup] : cases)
        {
            Host h;
            h.set ("Drive/On", 0);
            for (const auto& [p, v] : setup) h.set (p, v);
            fx::Buffer b = tone (2, 48000, 1000, rate, 0.3f);
            h.run (b, nullptr, 300, [&] (int pos)
            {
                if (pos == 15000) h.set (toggle, 1);
                if (pos == 30000) h.set (toggle, 0);
            });
            const double burst = burstDb (b, 14000, 34000, rate);
            CHECK (burst < -60.0);
            if (burst >= -60.0) std::printf ("  %s: %.1f dBFS over 6 kHz while switching\n", toggle.c_str(), burst);
        }
    }
    // latency: as reported, also with the limiter switched off (its delay kept); a Vintage filter adds 31
    {
        for (int mode = 0; mode < 3; ++mode)
            for (int on = 0; on < 2; ++on)
            {
                Host h;
                h.set ("Drive/On", 0);
                h.set ("Limiter/Mode", (float) mode);
                h.set ("Limiter/On", (float) on);
                h.plugin.applyParameters();
                h.plugin.strip().reset();
                fx::Buffer imp (2, 4000);
                imp.setSampleAt (0, 1000, 0.1f);
                imp.setSampleAt (1, 1000, 0.1f);
                h.run (imp);
                int at = -1;
                for (int i = 0; i < 4000 && at < 0; ++i) if (std::abs (imp.sampleAt (0, i)) > 0.05f) at = i;
                CHECK (at - 1000 == h.plugin.latencySamples());
                if (at - 1000 != h.plugin.latencySamples()) std::printf ("  limiter mode %d on %d: %d late, says %d\n", mode, on, at - 1000, h.plugin.latencySamples());
            }
        Host h;
        h.set ("Filters/HPF", 1);
        h.set ("Filters/HPF type", 8);
        CHECK (h.plugin.latencySamples() == 31);
        CHECK (h.plugin.takeLatencyChanged() && ! h.plugin.takeLatencyChanged());
        h.set ("Filters/On", 0);
        CHECK (h.plugin.latencySamples() == 0);
        CHECK (h.plugin.maxLatencySamples() >= 31 + 480 + 31);
    }
    // mono
    {
        Host h (1);
        h.set ("Compressor/On", 1);
        h.set ("Limiter/On", 1);
        fx::Buffer b = tone (1, 48000, 200, rate, 0.9f);
        h.run (b);
        CHECK (std::abs (peakDb (b, 24000) - (-18.0 + (-0.92 + 18.0) / 4.0)) < 0.3);   // -0.9 dBFS through -18 dB, 4:1
    }
    // the sidechain: a kick on input 2 turns the track down
    {
        Host h;
        h.set ("Drive/On", 0);
        h.set ("Compressor/On", 1);
        h.set ("Compressor/Sidechain", 1);
        h.set ("Compressor/Threshold", -30);
        fx::Buffer b = tone (2, 48000, 300, rate, 0.1f), key = tone (2, 48000, 60, rate, 0.9f);
        h.run (b, &key);
        CHECK (peakDb (b, 24000) < 20 * std::log10 (0.1) - 10);
    }
    // the EQ on the side only leaves a centred (mono) sound alone; on the mid it shapes it
    {
        for (int target = 1; target <= 2; ++target)
        {
            Host h;
            h.set ("Drive/On", 0);
            h.set ("EQ/Channels", (float) target);
            h.set ("EQ/High-mid", 12);
            fx::Buffer b (2, 48000);
            for (int i = 0; i < 48000; ++i) { const float v = 0.2f * (float) std::sin (2 * pi * 2500 * i / rate); b.setSampleAt (0, i, v); b.setSampleAt (1, i, v); }
            h.run (b);
            const double level = peakDb (b, 24000) - 20 * std::log10 (0.2);
            CHECK (target == 2 ? std::abs (level) < 0.01 : level > 11.0);
        }
    }
    // the order: a boost before the compressor is squeezed by it; after it, it isn't
    {
        double out[2];
        for (int order = 0; order < 2; ++order)
        {
            Host h;
            h.set ("Drive/On", 0);
            h.set ("Compressor/On", 1);
            h.set ("Compressor/Threshold", -30);
            h.set ("Compressor/Ratio", 10);
            h.set ("EQ/High-mid", 12);
            h.set ("Routing/Order", (float) order);
            fx::Buffer b = tone (2, 48000, 2500, rate, 0.1f);
            h.run (b);
            out[order] = peakDb (b, 24000);
        }
        CHECK (out[1] > out[0] + 6.0);
    }
    // the EQ's output trim
    {
        Host h;
        h.set ("Drive/On", 0);
        h.set ("EQ/Output", -6);
        fx::Buffer b = tone (2, 48000, 500, rate, 0.5f);
        h.run (b);
        CHECK (std::abs (peakDb (b, 24000) - (20 * std::log10 (0.5) - 6.0)) < 0.05);
    }
    // width 0: mono; output level
    {
        Host h;
        h.set ("Drive/On", 0);
        h.set ("Output/Width", 0);
        h.set ("Output/Level", -6);
        fx::Buffer b = tone (2, 48000, 500, rate, 0.5f);
        h.run (b);
        float diff = 0;
        for (int i = 24000; i < 48000; ++i) diff = std::max (diff, std::abs (b.sampleAt (0, i) - b.sampleAt (1, i)));
        CHECK (diff < 1e-6f);
    }
    // nothing allocates while playing, every section on, every setting moving, the key fed
    {
        Host h;
        for (const char* on : { "Filters/On", "Gate/On", "EQ/On", "Compressor/On", "Drive/On", "Limiter/On" }) h.set (on, 1);
        fx::Buffer b = tone (2, 48000, 300, rate, 0.5f), key = tone (2, 48000, 80, rate, 0.5f);
        std::mt19937 rng (3);
        std::vector<MakeASound::Parameter*> all;
        for (auto& [path, p] : h.byPath) all.push_back (p);
        h.run (b, &key);   // (warm up)
        counting = true;
        allocations = 0;
        h.run (b, &key, 256, [&] (int)
        {
            for (auto* p : all)
                if (std::uniform_int_distribution<int> (0, 9) (rng) == 0)
                    p->setValue (p->minValue() + (p->maxValue() - p->minValue()) * std::uniform_real_distribution<float> (0, 1) (rng));
        });
        counting = false;
        CHECK (allocations == 0);
        bool finite = true;
        for (int i = 0; i < 48000; ++i) finite = finite && std::isfinite (b.sampleAt (0, i));
        CHECK (finite);
        if (allocations) std::printf ("  %d allocations while playing\n", allocations);
    }
    // Duck (0.14.0, the owner): a bass ducked by a kick on the sidechain, by DUCK DEPTH, back between the hits; with
    // nothing on the sidechain (or Duck off) the bass is untouched; no latency
    {
        Host h;
        h.set ("Filters/On", 0); h.set ("EQ/On", 0); h.set ("Drive/On", 0);
        const int latency = h.plugin.latencySamples();
        auto bassThrough = [&h] (bool withKick)
        {
            fx::Buffer bass = tone (2, 96000, 110, h.rate, 0.25f), kick = tone (2, 96000, 60, h.rate, 0.5f);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 96000; ++i) if (i % 24000 >= 4800) kick.setSampleAt (c, i, 0.0f);
            h.run (bass, withKick ? &kick : nullptr);
            return std::pair { peakDb (bass, 48000 + 1500, 48000 + 4000) - 20 * std::log10 (0.25),
                               peakDb (bass, 48000 + 19000, 48000 + 23500) - 20 * std::log10 (0.25) };
        };
        const auto [offHit, offGap] = bassThrough (true);
        CHECK (std::abs (offHit) < 0.05 && std::abs (offGap) < 0.05);   // Duck off (a new Ox)
        h.set ("Duck/On", 1);
        h.set ("Duck/Depth", 6);
        const auto [hit, gap] = bassThrough (true);
        std::printf ("  Duck 6 dB: %.2f dB under a kick, %.2f dB between\n", hit, gap);
        CHECK (std::abs (hit + 6.0) < 0.3 && std::abs (gap) < 0.3 && h.plugin.latencySamples() == latency);
        const auto [quietHit, quietGap] = bassThrough (false);
        CHECK (std::abs (quietHit) < 0.05 && std::abs (quietGap) < 0.05);   // nothing on the sidechain
        // the track's own sound on the sidechain (a host's "none", or the track chosen as its own key), even quieter:
        // no ducking (0.14.0, the owner)
        {
            fx::Buffer bass = tone (2, 96000, 110, h.rate, 0.25f), self = tone (2, 96000, 110, h.rate, 0.25f * 0.3f);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 96000; ++i)   // a bass line that comes and goes
                if (i % 24000 >= 9600) { bass.setSampleAt (c, i, bass.sampleAt (c, i) * 0.1f); self.setSampleAt (c, i, self.sampleAt (c, i) * 0.1f); }
            h.run (bass, &self);
            CHECK (std::abs (peakDb (bass, 48000 + 1500, 48000 + 4000) - 20 * std::log10 (0.25)) < 0.05);
        }
    }
    // the panel: every parameter has a control; with sound going through, a picture (test-output/panel.png)
    {
        Host h;
        h.set ("Panel/Quick panel", 1);   // (the pictures show the QUICK column: the guide is made from them)
        OxEditor editor (h.plugin);
        int missing = 0;
        for (const auto& [path, p] : h.byPath)
            // (Output/Lift: set by the presets, no control: the owner chose a LEVEL switch without a number, 0.10.0;
            // Duck/Release likewise: the owner chose option A, DUCK and its depth only, 0.14.0)
            if (path != "Bypass" && path != "Output/Lift" && path != "Duck/Release" && ! editor.showsParameter (path)) { ++missing; std::printf ("  no control for %s\n", path.c_str()); }
        CHECK (missing == 0);
        // a busy mix: noise tilted towards the lows, a kick every half second; some settings to show
        for (const auto& [p, v] : std::vector<std::pair<std::string, float>> {
                 { "Filters/HPF", 1 }, { "Filters/HPF frequency", 60 }, { "EQ/Low", 3 }, { "EQ/Low frequency", 90 },
                 { "EQ/Low-mid", -4 }, { "EQ/Low-mid frequency", 350 }, { "EQ/Low-mid Q", 1.4f }, { "EQ/High-mid", 2.5f },
                 { "EQ/High-mid frequency", 3200 }, { "EQ/High", 4 }, { "EQ/High frequency", 9000 }, { "Compressor/On", 1 },
                 { "Compressor/Threshold", -24 }, { "Compressor/Ratio", 4 }, { "Limiter/On", 1 }, { "Gate/On", 1 }, { "Gate/Threshold", -60 },
                 { "Duck/On", 1 }, { "Duck/Depth", 4 } })   // (0.14.0: DUCK keyed by the kick, its blue bar in the limiter's meter)
            h.set (p, v);
        std::mt19937 rng (11);
        std::normal_distribution<float> noise (0, 1);
        fx::Buffer b (2, 48000 * 2), kickKey (2, 48000 * 2);
        float lp = 0, lp2 = 0;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            lp += 0.05f * (noise (rng) - lp);
            lp2 += 0.3f * (noise (rng) - lp2);
            const float t = (float) (i % 24000) / 48000.0f;
            const float kick = 0.8f * std::exp (-t * 18.0f) * (float) std::sin (2 * pi * (55.0 + 120.0 * std::exp (-t * 40.0)) * t);
            const float v = 0.35f * lp + 0.08f * lp2 + 0.02f * noise (rng) + kick;
            b.setSampleAt (0, i, v);
            b.setSampleAt (1, i, v * 0.9f + 0.02f * noise (rng));
            kickKey.setSampleAt (0, i, kick);
            kickKey.setSampleAt (1, i, kick);
        }
        h.run (b, &kickKey, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
        const auto png = editor.snapshotPNG (2.0f);
        CHECK (! png.empty());
        const auto dir = std::filesystem::path (OX_TEST_OUTPUT);
        std::filesystem::create_directories (dir);
        std::ofstream (dir / "panel.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        std::printf ("panel: %s (%zu bytes)\n", (dir / "panel.png").string().c_str(), png.size());   // (.string(): Windows)
    }
    // a mono track: the panel draws (one bar each for in and out; the phase dim)
    {
        Host h (1);
        OxEditor editor (h.plugin);
        fx::Buffer b = tone (1, 48000, 300, rate, 0.4f);
        h.run (b, nullptr, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
        const auto png = editor.snapshotPNG (1.0f);
        CHECK (! png.empty());
        const auto dir = std::filesystem::path (OX_TEST_OUTPUT);
        std::ofstream (dir / "panel-mono.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
    }
    // A restored state brings back the factory preset its values equal (0.11.0: the VST3 hosts' program parameter)
    {
        Host h;
        auto& p = h.plugin;
        p.setCurrentProgram (5);
        const auto saved = p.saveState (MakeASound::StateContext::Session);
        p.setCurrentProgram (9);
        CHECK (p.currentProgram() == 9);
        p.loadState (saved, MakeASound::StateContext::Session);
        CHECK (p.currentProgram() == 5);
        h.set ("EQ/Low", 7.5f);   // no factory preset is that any more
        p.loadState (p.saveState (MakeASound::StateContext::Session), MakeASound::StateContext::Session);
        CHECK (p.currentProgram() == -1);
    }
    // LEVEL and SPEED (0.10.0): Match by default (the sound as before); Lift adds its gain at the output, or in Quick
    // to the limiter's GAIN; SPEED Normal is each mode's timing, Fast / Slow change only the attack and release
    {
        Host h;
        auto& p = h.plugin;
        auto effectValue = [&] (ox::Section sec, const char* name)
        {
            auto& e = p.strip().effect (sec);
            for (int i = 0; i < (int) e.params().size(); ++i) if (e.params()[(size_t) i].name == name) return e.get (i);
            return -999.0f;
        };
        h.set ("Output/Level", -2);
        p.applyParameters();
        CHECK (p.strip().settings.outputDb == -2.0f);                      // Match (default): no lift
        h.set ("Output/Level mode", 1);
        p.applyParameters();
        CHECK (std::abs (p.strip().settings.outputDb - 1.0f) < 1e-4f);     // Lift: + its 3 dB (default)
        h.set ("Output/Lift", 5.5f);
        p.applyParameters();
        CHECK (std::abs (p.strip().settings.outputDb - 3.5f) < 1e-4f);
        h.set ("Quick/On", 1); h.set ("Quick/Gain", 2);
        p.applyParameters();
        CHECK (std::abs (effectValue (ox::limiter, "Gain") - 7.5f) < 1e-4f && p.strip().settings.outputDb == 0.0f);   // into Quick's GAIN
        h.set ("Quick/Gain", 20); h.set ("Output/Lift", 12);
        p.applyParameters();
        CHECK (effectValue (ox::limiter, "Gain") == 24.0f);                // (the limiter's range)
        h.set ("Output/Level mode", 0); h.set ("Quick/Gain", 0);
        const auto normal = ox::quickValues ({});
        CHECK (normal[(size_t) ox::quickSlotOf ("Compressor/Attack")].value == 3.0f);   // Voice, Normal: as before 0.10.0
        ox::QuickFaders slow; slow.speed = ox::QuickSpeed::slow;
        const auto slowed = ox::quickValues (slow);
        CHECK (slowed[(size_t) ox::quickSlotOf ("Compressor/Attack")].value == 30.0f && slowed[(size_t) ox::quickSlotOf ("Compressor/Release")].value == 100.0f);
        ox::QuickFaders fast; fast.speed = ox::QuickSpeed::fast;
        CHECK (ox::quickValues (fast)[(size_t) ox::quickSlotOf ("Compressor/Attack")].value < 3.0f);
        int differ = 0;
        for (int i = 0; i < ox::quickValueCount; ++i) differ += normal[(size_t) i].value != slowed[(size_t) i].value;
        CHECK (differ == 3);                                               // attack, release, auto release only
        h.set ("Quick/Speed", 2);
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Attack") == 30.0f);
    }
    // Quick mode: its values in place of the sections' own while on, theirs back when off; the modes differ; latency
    // never moves; "Edit in full" copies them in (the sound the same) and turns Quick off; the panel fits a 14" MacBook
    {
        Host h;
        auto& p = h.plugin;
        auto effectValue = [&] (ox::Section sec, const char* name)
        {
            auto& e = p.strip().effect (sec);
            for (int i = 0; i < (int) e.params().size(); ++i) if (e.params()[(size_t) i].name == name) return e.get (i);
            return -999.0f;
        };
        h.set ("Gate/Threshold", -33); h.set ("Compressor/Ratio", 10); h.set ("Output/Level", -3);
        h.set ("Quick/Gate", -50); h.set ("Quick/Comp", 10); h.set ("Quick/Gain", 4);
        const int latencyBefore = p.latencySamples();
        p.applyParameters();
        CHECK (effectValue (ox::gate, "Threshold") == -33.0f);           // off: the sections' own
        h.set ("Quick/On", 1);
        p.applyParameters();
        CHECK (effectValue (ox::gate, "Threshold") == -50.0f);           // on: Quick's
        CHECK (std::abs (effectValue (ox::compressor, "Ratio") - (2.5f + 10 * 2.5f / 24)) < 0.01f);   // Voice
        CHECK (effectValue (ox::compressor, "Threshold") == -20.0f);                                  // -14 - 0.6 x 10
        CHECK (effectValue (ox::limiter, "Gain") == 4.0f);
        CHECK (p.strip().settings.on[ox::gate] && p.strip().settings.on[ox::compressor] && p.strip().settings.on[ox::limiter]);
        CHECK (p.strip().settings.outputDb == 0.0f);
        CHECK (p.latencySamples() == latencyBefore);                       // Quick never moves the track in time
        h.set ("Quick/Mode", 2);                                           // Drums: a real gate, punchier ratios
        p.applyParameters();
        CHECK (effectValue (ox::gate, "Mode") == 0.0f);
        CHECK (std::abs (effectValue (ox::compressor, "Ratio") - (3.0f + 10 * 3.5f / 24)) < 0.01f);
        h.set ("Quick/Mode", 1);                                           // Guitars: slower attack, feedback
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Attack") == 15.0f && effectValue (ox::compressor, "Character") == 1.0f);
        h.set ("Quick/Mode", 3);                                           // Bass (0.8.0): even levelling, RMS, feedback
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Attack") == 12.0f && effectValue (ox::compressor, "Detector") == 1.0f);
        CHECK (h.byPath["Quick/Mode"]->valueToText (3) == "Bass" && h.byPath["Quick/Mode"]->valueToText (2) == "Drums");
        h.set ("Quick/Mode", 4);                                           // Mix (0.12.0): glue, a gentle expander
        p.applyParameters();
        CHECK (h.byPath["Quick/Mode"]->valueToText (4) == "Mix");
        CHECK (effectValue (ox::compressor, "Attack") == 30.0f && effectValue (ox::compressor, "Knee") == 12.0f);
        CHECK (effectValue (ox::gate, "Mode") == 1.0f && effectValue (ox::gate, "Range") == 6.0f);
        CHECK (p.latencySamples() == latencyBefore);
        // LIMITER (0.12.0): Quick's limiter mode, and only it, moves the latency (Fast: 0.4 ms; Brickwall: more)
        h.set ("Quick/Limiter", 1);
        p.applyParameters();
        CHECK (effectValue (ox::limiter, "Mode") == 1.0f);
        const int fastLatency = p.latencySamples();
        CHECK (fastLatency > latencyBefore && fastLatency <= latencyBefore + 24);
        h.set ("Quick/Limiter", 2);
        p.applyParameters();
        CHECK (effectValue (ox::limiter, "Mode") == 2.0f && p.latencySamples() > fastLatency);
        h.set ("Quick/On", 0);                                             // off: the limiter section's own mode
        CHECK (p.latencySamples() == latencyBefore);
        h.set ("Quick/On", 1);
        h.set ("Quick/Limiter", 0);
        CHECK (p.latencySamples() == latencyBefore);
        // COMP KEY (0.12.1): Auto is the mode's own sidechain high-pass (Mix: 90 Hz); the others set it
        CHECK (effectValue (ox::compressor, "Sidechain high-pass") == 90.0f);
        h.set ("Quick/Comp key", 2);
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Sidechain high-pass") == 250.0f && p.latencySamples() == latencyBefore);
        h.set ("Quick/Comp key", 3);
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Sidechain high-pass") == 500.0f);
        h.set ("Quick/Comp key", 0);
        p.applyParameters();
        CHECK (effectValue (ox::compressor, "Sidechain high-pass") == 90.0f);
        // DUCK (0.14.0): Off leaves the Duck section off; 6 dB turns it on at that depth, release 120 ms; no latency
        CHECK (! p.strip().settings.on[ox::duck]);
        h.set ("Quick/Duck", 2);
        p.applyParameters();
        CHECK (p.strip().settings.on[ox::duck] && effectValue (ox::duck, "Depth") == 6.0f
               && effectValue (ox::duck, "Release") == 120.0f && p.latencySamples() == latencyBefore);
        h.set ("Quick/Duck", 0);
        p.applyParameters();
        CHECK (! p.strip().settings.on[ox::duck]);
        h.set ("Quick/Mode", 1);
        h.set ("Quick/Gain", -6);                                          // down: the output level, the limiter at 0
        p.applyParameters();
        CHECK (p.strip().settings.outputDb == -6.0f && effectValue (ox::limiter, "Gain") == 0.0f);
        h.set ("Quick/Gate", -80);                                         // GATE at the bottom: off
        p.applyParameters();
        CHECK (! p.strip().settings.on[ox::gate]);
        CHECK (h.byPath["Quick/Gate"]->valueToText (-80) == "Off" && h.byPath["Quick/Gain"]->valueToText (2) == "+2.0 dB");
        h.set ("Quick/On", 0);
        p.applyParameters();
        CHECK (effectValue (ox::gate, "Threshold") == -33.0f && effectValue (ox::compressor, "Ratio") == 10.0f);
        CHECK (p.strip().settings.outputDb == -3.0f);

        // the panel: a control for each; its size with and without the column. Ox opens with QUICK hidden (0.13.0, the owner)
        CHECK (h.byPath["Panel/Quick panel"]->defaultValue() == 0.0f);
        {
            OxEditor fresh (h.plugin);
            CHECK (fresh.size().first < 1400);
            // keys the panel does not use (the space bar: the music app's transport) are not kept (2026-12-14, the
            // owner): on macOS they go on to the host (HostKeys); here, without one, they come back unclaimed
            eacp::Graphics::KeyEvent space { .characters = " ", .charactersIgnoringModifiers = " ",
                                             .keyCode = eacp::Graphics::KeyCode::Space };
            CHECK (! fresh.view().dispatchKeyEvent (space));
            space.type = eacp::Graphics::KeyEventType::Up;
            CHECK (! fresh.view().dispatchKeyEvent (space));
        }
        h.set ("Panel/Quick panel", 1);
        OxEditor editor (h.plugin);
        CHECK (editor.showsParameter ("Quick/Mode") && editor.showsParameter ("Quick/Gate") && editor.showsParameter ("Panel/Quick panel"));
        const auto [wideW, wideH] = editor.size();
        std::printf ("  panel %d x %d with the QUICK column", wideW, wideH);
        CHECK (wideW <= 1490 && wideH <= 760);                             // a 14" MacBook: 1512 x 982 points
        h.set ("Panel/Quick panel", 0);
        editor.tick();
        const auto [narrowW, narrowH] = editor.size();
        std::printf (", %d x %d without\n", narrowW, narrowH);
        CHECK (narrowW < wideW && narrowH == wideH);
        h.set ("Panel/Quick panel", 1);
        editor.tick();
        CHECK (editor.size().first == wideW);

        // Edit in full: the same settings, now the sections' own; Quick off
        h.set ("Quick/Mode", 0); h.set ("Quick/Gate", -52); h.set ("Quick/Gain", 2); h.set ("Quick/On", 1);
        p.applyParameters();
        const float thr = effectValue (ox::compressor, "Threshold"), gateThr = effectValue (ox::gate, "Threshold");
        editor.editQuickInFull();
        p.applyParameters();
        CHECK (h.byPath["Quick/On"]->getValue() == 0.0f);
        CHECK (h.byPath["Gate/Threshold"]->getValue() == -52.0f && effectValue (ox::gate, "Threshold") == gateThr);
        CHECK (std::abs (h.byPath["Compressor/Threshold"]->getValue() - thr) < 0.01f && h.byPath["Limiter/Gain"]->getValue() == 2.0f);
        CHECK (h.byPath["Gate/On"]->getValue() == 1.0f && h.byPath["Compressor/Auto makeup"]->getValue() == 1.0f);

        // a picture: Quick on (Voice), with sound going through
        h.set ("Quick/On", 1); h.set ("Quick/Comp", 8.5f); h.set ("Filters/HPF", 1); h.set ("Filters/HPF frequency", 80);
        h.set ("EQ/High", 3); h.set ("EQ/Low-mid", -3); h.set ("EQ/Low-mid frequency", 300);
        fx::Buffer b = tone (2, 96000, 220, rate, 0.4f);
        h.run (b, nullptr, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
        const auto png = editor.snapshotPNG (2.0f);
        CHECK (! png.empty());
        const auto dir = std::filesystem::path (OX_TEST_OUTPUT);
        std::ofstream (dir / "panel-quick.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        // COMP held: the settings it moves uncovered and ringed; let go, the rings fade within half a second
        editor.touchQuickFader (1, true);
        h.set ("Quick/Comp", 14);
        editor.tick();
        const auto held = editor.snapshotPNG (2.0f);
        CHECK (! held.empty() && held != png);
        std::ofstream (dir / "panel-quick-held.png", std::ios::binary).write ((const char*) held.data(), (std::streamsize) held.size());
        editor.touchQuickFader (1, false);
        editor.tick (0.6f);
        h.set ("Quick/Comp", 8.5f);
        editor.tick();
    }
    // factory presets: names unique, every value names a parameter in its range; choosing one resets the rest (the
    // panel's settings stay) and the host sees it as the current program
    {
        Host h;
        auto& p = h.plugin;
        CHECK (p.numPrograms() == (int) ox::factoryPresets().size() && p.numPrograms() >= 40);
        std::set<std::string> names;
        int unknown = 0, outside = 0;
        for (const auto& preset : ox::factoryPresets())
        {
            names.insert (std::string (preset.name));
            for (const auto& v : preset.values)
            {
                auto it = h.byPath.find (std::string (v.path));
                if (it == h.byPath.end()) { ++unknown; std::printf ("  %s: no parameter %s\n", std::string (preset.name).c_str(), std::string (v.path).c_str()); continue; }
                if (v.value < it->second->minValue() || v.value > it->second->maxValue())
                { ++outside; std::printf ("  %s: %s = %g outside its range\n", std::string (preset.name).c_str(), std::string (v.path).c_str(), v.value); }
            }
        }
        CHECK ((int) names.size() == p.numPrograms() && unknown == 0 && outside == 0);
        h.set ("Panel/Analyser", 2); h.set ("EQ/Low", 6);
        int kick = -1;
        for (int i = 0; i < p.numPrograms(); ++i) if (p.programName (i) == "Kick - Thump") kick = i;
        p.setCurrentProgram (kick);
        CHECK (p.currentProgram() == kick && kick >= 0);
        CHECK (h.byPath["Gate/On"]->getValue() == 1.0f && std::abs (h.byPath["EQ/Low frequency"]->getValue() - 63.6f) < 0.01f);
        CHECK (h.byPath["Panel/Analyser"]->getValue() == 2.0f);   // the panel's own setting stays
        p.setCurrentProgram (0);                                    // Init: every setting at its default
        CHECK (h.byPath["EQ/Low"]->getValue() == 0.0f && h.byPath["Gate/On"]->getValue() == 0.0f);
        // each preset on a busy signal: finite, and within 24 dB of where it came in
        bool sane = true;
        for (int i = 0; i < p.numPrograms(); ++i)
        {
            p.setCurrentProgram (i);
            p.prepare (spec48 (h));
            fx::Buffer b = tone (2, 24000, 220, rate, 0.3f);
            h.run (b);
            for (int k = 0; k < 24000; ++k) sane = sane && std::isfinite (b.sampleAt (0, k)) && std::abs (b.sampleAt (0, k)) < 16.0f;
        }
        CHECK (sane);
    }
    // the preset browser: choosing one (as a click), the bar's text, an edit marks it; user presets saved, listed,
    // loaded, sent to the trash (folders of the test's own); pictures of the browser and the save question
    {
        Host h;
        h.set ("Panel/Quick panel", 1);   // (as the guide's pictures were made)
        OxEditor editor (h.plugin);
        const auto dir = std::filesystem::path (OX_TEST_OUTPUT);
        int lead = -1;
        for (int i = 0; i < h.plugin.numPrograms(); ++i) if (h.plugin.programName (i) == "Vocal - Clean Lead") lead = i;
        editor.choosePreset (lead);
        CHECK (editor.presetLabel() == "VOCAL Clean Lead");
        // (set as the host sets it, through the 0-1 scale: within rounding)
        CHECK (h.plugin.currentProgram() == lead && std::abs (h.byPath["Filters/HPF frequency"]->getValue() - 28.1f) < 0.01f);
        h.set ("EQ/High", 6);
        editor.tick();
        CHECK (editor.presetLabel() == "VOCAL Clean Lead *");
        editor.choosePreset (0);
        CHECK (editor.presetLabel() == "Init" && h.byPath["EQ/High"]->getValue() == 0.0f);
        // a song reopened: nothing chosen, settings that equal a preset read as it
        {
            Host h2;
            h2.plugin.setCurrentProgram (lead);
            h2.plugin.noteProgram (-1);
            OxEditor e2 (h2.plugin);
            e2.tick();
            CHECK (e2.presetLabel() == "VOCAL Clean Lead");
        }
        // the song keeps the preset (0.14.1, the owner): reopened, a changed preset reads "<preset> *", an unchanged one
        // its name (and the host's program); a song restored with the panel open; songs from before keep the old way
        {
            Host h3;
            OxEditor e3 (h3.plugin);
            e3.choosePreset (lead);
            const auto same = h3.plugin.saveState (MakeASound::StateContext::Session);
            h3.set ("EQ/High", 6);
            e3.tick();
            const auto changed = h3.plugin.saveState (MakeASound::StateContext::Session);
            CHECK (changed.find ("\"presetName\":\"Vocal - Clean Lead\"") != std::string::npos);
            Host h4;
            h4.plugin.loadState (changed, MakeASound::StateContext::Session);
            CHECK (h4.plugin.currentProgram() == -1);
            OxEditor e4 (h4.plugin);
            e4.tick();
            CHECK (e4.presetLabel() == "VOCAL Clean Lead *");
            h4.plugin.loadState (same, MakeASound::StateContext::Session);   // (undo, or the song again, panel open)
            CHECK (h4.plugin.currentProgram() == lead);
            e4.tick();
            CHECK (e4.presetLabel() == "VOCAL Clean Lead");
            h3.plugin.notePresetSource ({});   // a song saved before 0.14.1
            Host h5;
            h5.plugin.loadState (h3.plugin.saveState (MakeASound::StateContext::Session), MakeASound::StateContext::Session);
            OxEditor e5 (h5.plugin);
            e5.tick();
            CHECK (e5.presetLabel() == "Custom settings");
            // a user preset, changed: "USER <name> *" in a new plug-in; gone from the folder: as before
            const auto kept = dir / "user-presets-kept";
            std::filesystem::remove_all (kept);
            CHECK (e3.saveUserPreset ("Kept Vox", kept.string()));
            h3.set ("EQ/Low", 2);
            e3.tick();
            Host h6;
            h6.plugin.loadState (h3.plugin.saveState (MakeASound::StateContext::Session), MakeASound::StateContext::Session);
            OxEditor e6 (h6.plugin);
            e6.useUserPresetFolder (kept.string());
            e6.tick();
            CHECK (e6.presetLabel() == "USER Kept Vox *");
            std::filesystem::remove_all (kept);
            OxEditor e7 (h6.plugin);
            e7.useUserPresetFolder (kept.string());
            e7.tick();
            CHECK (e7.presetLabel() == "Custom settings");
        }
        // user presets
        const auto folder = dir / "user-presets", trash = dir / "user-trash";
        std::filesystem::remove_all (folder);
        std::filesystem::remove_all (trash);
        std::filesystem::create_directories (trash);
        h.set ("EQ/Low", 4.5f); h.set ("Compressor/On", 1);
        CHECK (editor.saveUserPreset ("My: Lead/Vox", folder.string()));
        CHECK (editor.presetLabel() == "USER My- Lead-Vox");
        ox::UserPresets up (folder);
        up.trash = trash;
        CHECK (up.list().size() == 1 && up.list()[0].name == "My- Lead-Vox");
        const auto values = ox::UserPresets::load (up.list()[0].file);
        bool hasLow = false;
        for (const auto& [path, v] : values) { if (path == "EQ/Low") hasLow = v == 4.5f; CHECK (! path.starts_with ("Panel/")); }
        CHECK (hasLow && values.size() > 60);
        editor.choosePreset (0);
        CHECK (h.byPath["EQ/Low"]->getValue() == 0.0f);
        CHECK (ox::UserPresets::cleanName (" .. ") .empty() && ox::UserPresets::cleanName ("  Snare Room B ") == "Snare Room B");
        CHECK (up.remove ("My- Lead-Vox") && up.list().empty() && std::filesystem::exists (trash / "My- Lead-Vox.oxpreset"));
        // pictures
        editor.choosePreset (lead);
        editor.openPresetBrowser (1);
        editor.tick();
        auto png = editor.snapshotPNG (2.0f);
        CHECK (! png.empty());
        std::ofstream (dir / "panel-presets.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        editor.openPresetBrowser (0);
        png = editor.snapshotPNG (1.0f);
        std::ofstream (dir / "panel-presets-all.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        std::filesystem::remove_all (folder);
        std::filesystem::remove_all (trash);
    }
    // OxLite (0.9.0): Quick always on, its own presets (names unique, values in range, each sane on a busy signal),
    // a preset's mode reaching the strip; its panel: size, controls, a picture with sound going through, the browser
    {
        Host h (2, 48000.0, true);
        auto& p = h.plugin;
        auto effectValue = [&] (ox::Section sec, const char* name)
        {
            auto& e = p.strip().effect (sec);
            for (int i = 0; i < (int) e.params().size(); ++i) if (e.params()[(size_t) i].name == name) return e.get (i);
            return -999.0f;
        };
        CHECK (p.isLite() && p.name() == "OxLite" && p.quickActive());
        h.set ("Quick/On", 0);
        CHECK (p.quickActive());   // (OxLite ignores Quick's ON: it is always Quick)
        CHECK (p.numPrograms() == (int) ox::litePresets().size() && p.numPrograms() >= 13);
        std::set<std::string> names;
        int bad = 0;
        for (const auto& preset : ox::litePresets())
        {
            names.insert (std::string (preset.name));
            for (const auto& v : preset.values)
            {
                auto it = h.byPath.find (std::string (v.path));
                if (it == h.byPath.end() || v.value < it->second->minValue() || v.value > it->second->maxValue())
                { ++bad; std::printf ("  %s: %s = %g\n", std::string (preset.name).c_str(), std::string (v.path).c_str(), v.value); }
            }
            CHECK (preset.usesQuick());
        }
        CHECK ((int) names.size() == p.numPrograms() && bad == 0);
        // the MIX tab (0.12.0, the owner): seven Mix-mode presets that set only what OxLite shows (TONE, DRIVE, the
        // faders and switches, LEVEL); none of Ox's own sections' hidden settings
        int mixPresets = 0, hidden = 0;
        for (const auto& preset : ox::litePresets())
        {
            if (preset.category != ox::PresetCategory::mix || preset.name == "Init") continue;
            ++mixPresets;
            bool mixMode = false;
            for (const auto& v : preset.values)
            {
                const std::string_view path = v.path;
                if (path == "Quick/Mode") mixMode = v.value == 4.0f;
                const bool shown = path.starts_with ("Quick/") || path.starts_with ("Drive/") || path.starts_with ("Output/Level mode")
                                || path == "Output/Lift" || path.starts_with ("EQ/") || path.starts_with ("Filters/");
                const bool tucked = path == "EQ/Q style" || path == "EQ/Low shape" || path == "EQ/High shape" || path.ends_with (" type");
                if (! shown || (tucked && v.value != h.byPath[std::string (path)]->defaultValue()))
                { ++hidden; std::printf ("  hidden in %s: %s\n", std::string (preset.name).c_str(), std::string (path).c_str()); }
            }
            CHECK (mixMode);
        }
        CHECK (mixPresets == 7 && hidden == 0);
        int round = -1;
        for (int i = 0; i < p.numPrograms(); ++i) if (p.programName (i) == "Bass - Round") round = i;
        p.setCurrentProgram (round);
        p.applyParameters();
        CHECK (round > 0 && effectValue (ox::compressor, "Attack") == 12.0f && effectValue (ox::compressor, "Detector") == 1.0f);
        bool sane = true;
        for (int i = 0; i < p.numPrograms(); ++i)
        {
            p.setCurrentProgram (i);
            fx::Buffer b = tone (2, 24000, 220, rate, 0.3f);
            h.run (b);
            for (int k = 0; k < 24000; ++k) sane = sane && std::isfinite (b.sampleAt (0, k)) && std::abs (b.sampleAt (0, k)) < 16.0f;
        }
        CHECK (sane);

        OxEditor editor (p);
        const auto noUserPresets = std::filesystem::path (OX_TEST_OUTPUT) / "no-user-presets";
        std::filesystem::create_directories (noUserPresets);
        editor.useUserPresetFolder (noUserPresets.string());   // (the guide's picture: none of the owner's presets)
        const auto [w, hgt] = editor.size();
        std::printf ("  OxLite panel %d x %d\n", w, hgt);
        CHECK (w == 424 && hgt == 850);
        CHECK (editor.showsParameter ("Quick/Mode") && editor.showsParameter ("Quick/Gate") && editor.showsParameter ("Quick/Gain"));
        CHECK (! editor.showsParameter ("Compressor/Threshold") && ! editor.showsParameter ("Panel/Quick panel"));
        int clear = -1;
        for (int i = 0; i < p.numPrograms(); ++i) if (p.programName (i) == "Voice - Clear") clear = i;
        editor.choosePreset (clear);
        CHECK (editor.presetLabel() == "VOICE Clear");
        h.set ("Quick/Comp", 10); h.set ("Quick/Gate", -50);
        fx::Buffer b = tone (2, 96000, 220, rate, 0.4f);
        for (int k = 0; k < 96000; ++k)   // bursts, so the gate opens and closes
            if ((k / 9600) % 3 == 2) { b.writeChannel (0, k)[0] *= 0.01f; b.writeChannel (1, k)[0] *= 0.01f; }
        h.run (b, nullptr, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
        editor.tick();
        const auto dir = std::filesystem::path (OX_TEST_OUTPUT);
        auto png = editor.snapshotPNG (2.0f);
        CHECK (! png.empty());
        std::ofstream (dir / "panel-lite.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        // DUCK on (0.14.0): its column beside LIM, keyed by a kick (test-output/panel-lite-duck.png)
        {
            h.set ("Quick/Duck", 2);
            fx::Buffer bass = tone (2, 48000, 110, rate, 0.3f), kick = tone (2, 48000, 60, rate, 0.6f);
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 48000; ++k) if (k % 24000 >= 4800) kick.setSampleAt (c, k, 0.0f);
            h.run (bass, &kick, 512, [&] (int pos) { if (pos % 1536 == 0) editor.tick (1536.0f / 48000.0f); });
            editor.tick();
            const auto duckPng = editor.snapshotPNG (2.0f);
            CHECK (! duckPng.empty());
            std::ofstream (dir / "panel-lite-duck.png", std::ios::binary).write ((const char*) duckPng.data(), (std::streamsize) duckPng.size());
            h.set ("Quick/Duck", 0);
            editor.tick();
        }
        editor.openPresetBrowser (0);
        editor.tick();
        png = editor.snapshotPNG (2.0f);
        std::ofstream (dir / "panel-lite-presets.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    if (failed == 0) std::printf ("ALL TESTS PASSED\n");
    return failed == 0 ? 0 : 1;
}
