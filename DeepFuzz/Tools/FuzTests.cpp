// FuzTests: offline checks of DeepFuzz's sound (not shipped). Exit code 1 if any fails.
//   FuzTests look <in.wav> <seconds> [preset number]   a real part on the panel: the notes it shows (CSV), a picture at the end
//   FuzTests            all; or one of: follower delay alias rates safe leveler gate plugin panel heard wave fuzz   (independent: may run side by side)
#include "FuzPlugin.h"
#include "FuzEditor.h"
#include "Help.h"
#include "Wav.h"
#include <atomic>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <fstream>
#include <new>

static std::atomic<long> allocations { 0 };
void* operator new (size_t n) { ++allocations; if (void* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, size_t) noexcept { std::free (p); }

static int failed = 0, passed = 0;
static void check (bool ok, const char* what, double value = 0)
{
    std::printf ("%s %s (%.3g)\n", ok ? "  ok  " : "FAILED", what, value);
    ok ? ++passed : ++failed;
}

using Samples = std::vector<float>;
constexpr double turn = 6.283185307179586;

// a plucked string: 24 partials falling 9 dB an octave, the higher ones sooner, with a short pick noise
static void pluck (Samples& x, double rate, double at, double seconds, double hz, float level)
{
    const size_t b = (size_t) (at * rate), n = (size_t) (seconds * rate);
    unsigned dice = 7;
    for (size_t i = 0; i < n && b + i < x.size(); ++i)
    {
        const double t = (double) i / rate, end = std::min (1.0, (seconds - t) / 0.01);
        double v = 0;
        for (int p = 1; p <= 24 && p * hz < 0.45 * rate; ++p) v += std::sin (turn * p * hz * t + p) * std::pow (p, -1.5) * std::exp (-t * (0.5 + 0.35 * p));
        dice = dice * 1664525u + 1013904223u;
        v += std::exp (-t / 0.003) * 0.4 * ((double) (dice >> 16) / 32768 - 1);
        x[b + i] += (float) (v * level * end * std::min (1.0, t / 0.0005));
    }
}

static void run (fuz::Engine& e, Samples& x, int block = 128)
{
    for (size_t i = 0; i < x.size(); i += (size_t) block) e.process (x.data() + i, (int) std::min<size_t> ((size_t) block, x.size() - i));
}

static void follower()
{
    const double rate = 48000;
    double worst = 0, slowest = 0;
    int wrong = 0;
    for (int midi = 23; midi <= 67; ++midi)   // low B of a five-string to G4
    {
        const double hz = 440 * std::pow (2.0, (midi - 69) / 12.0);
        Samples x ((size_t) (1.0 * rate));
        pluck (x, rate, 0.2, 0.8, hz, 0.3f);
        fuz::NoteFollower f;
        f.prepare (rate);
        double known = -1;
        for (size_t i = 0; i < x.size(); ++i)
        {
            if (i == (size_t) (0.2 * rate)) f.pluck();
            if (! f.push (x[i]) || ! f.known() || i < (size_t) (0.2 * rate)) continue;
            const double cents = std::abs (1200 * std::log2 (f.hz() / hz));
            if (cents > 50) { if (wrong++ % 20 == 0) std::printf ("       MIDI %d (%.1f Hz) read as %.1f at %.0f ms\n", midi, hz, f.hz(), 1000.0 * (double) i / rate - 200); continue; }
            if (known < 0) known = (double) i / rate - 0.2;
            if ((double) i / rate > 0.4) worst = std::max (worst, cents);
        }
        if (known < 0) { std::printf ("       never: MIDI %d\n", midi); known = 1; }
        slowest = std::max (slowest, known / std::max (0.02, 3.6 / hz));   // (a high note: 20 ms, whatever its period)
    }
    check (slowest < 1, "B0 to G4: every note known within 3.6 of its periods or 20 ms, share of that", slowest);
    check (wrong <= 8, "wrong readings in 45 notes (each 2.5 ms)", wrong);
    check (worst < 15, "the reading's own error, cents (the oscillators are locked closer)", worst);
    // what the oscillators play, on average, once a note has settled
    double off = 0;
    for (int midi = 23; midi <= 67; midi += 2)
    {
        const double hz = 440 * std::pow (2.0, (midi - 69) / 12.0);
        Samples x ((size_t) (1.2 * rate));
        pluck (x, rate, 0.1, 1.1, hz, 0.3f);
        fuz::Engine e;
        e.prepare (rate, 1);
        double sum = 0;
        int n = 0;
        for (size_t i = 0; i < x.size(); ++i) { e.process (&x[i], 1); if (i > (size_t) (0.4 * rate) && i < (size_t) (1.1 * rate)) { sum += e.oscillatorHz(); ++n; } }
        off = std::max (off, std::abs (1200 * std::log2 (sum / n / hz)));
    }
    check (off < 2, "the oscillators against the string, cents", off);
}

// how late the sound itself comes: the first moment the output passes a tenth of its size in the first 30 ms
static void delay()
{
    for (auto& p : fuz::factoryPresets())
    {
        const double rate = 48000;
        Samples x ((size_t) rate);
        pluck (x, rate, 0.5, 0.5, 55, 0.3f);
        auto y = x;
        fuz::Engine e;
        e.set (p.settings);
        e.prepare (rate, 128);
        run (e, y);
        auto first = [&] (const Samples& v) { float top = 0; const size_t b = (size_t) (0.5 * rate), n = (size_t) (0.03 * rate); for (size_t i = b; i < b + n; ++i) top = std::max (top, std::abs (v[i])); size_t i = b; while (std::abs (v[i]) < 0.1f * top) ++i; return 1000.0 * (double) (i - b) / rate; };
        check (first (y) - first (x) < 4, ("the attack comes at most 4 ms after the string's, ms: " + p.name).c_str(), first (y) - first (x));
    }
}

// what lies between the harmonics of a steady high note through the hardest fuzz
static void alias()
{
    const double rate = 48000, hz = 48000.0 * 227 / 32768;   // 332.5 Hz: whole cycles in the window
    auto s = fuz::factoryPresets()[0].settings;
    s.sustain = 100; s.fuzzSource = 0; s.cleanLevel = s.synthLevel = -60; s.fuzzLevel = -6; s.tone = 100; s.glue = 0; s.swell = 0;
    Samples x (65536 + 8192);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.4 * std::sin (turn * hz * (double) i / rate));
    fuz::Engine e;
    e.set (s);
    e.prepare (rate, 128);
    run (e, x);
    fx::RealFFT fft (15);
    Samples d (65536);
    for (size_t i = 0; i < 32768; ++i) d[i] = x[40000 - 8192 + i + 8192] * (float) (0.42 - 0.5 * std::cos (turn * (double) i / 32768) + 0.08 * std::cos (2 * turn * (double) i / 32768));
    fft.forward (d.data());
    double tones = 0, rest = 0, where[4] {};
    for (size_t k = 8; k < 16384; ++k)
    {
        const double p = d[2 * k] * d[2 * k] + d[2 * k + 1] * d[2 * k + 1];
        const size_t m = k % 227;
        (m < 5 || m > 222 ? tones : rest) += p;
        if (m >= 5 && m <= 222) where[k < 2731 ? 0 : k < 6827 ? 1 : k < 10923 ? 2 : 3] += p;
    }
    for (int i = 0; i < 4; ++i) std::printf ("       %s kHz: %.1f dB\n", i == 0 ? "0-4" : i == 1 ? "4-10" : i == 2 ? "10-16" : "16-24", 10 * std::log10 (where[i] / tones));
    check (10 * std::log10 (rest / tones) < -60, "aliasing, dB under the fuzz", 10 * std::log10 (rest / tones));
}

static void rates()
{
    double loud[4] {};
    int n = 0;
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Samples x ((size_t) (2 * rate));
        for (int k = 0; k < 6; ++k) pluck (x, rate, 0.1 + 0.3 * k, 0.3, 41.2 * std::pow (2.0, k * 2 / 12.0), 0.3f);
        fuz::Engine e;
        e.set (fuz::factoryPresets()[0].settings);
        e.prepare (rate, 128);
        const auto start = std::chrono::steady_clock::now();
        run (e, x);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / 2;
        double p = 0;
        for (float v : x) p += v * v;
        loud[n++] = 10 * std::log10 (p / (double) x.size());
        std::printf ("       %.0f Hz: %.1f dB, %.1f %% of a core\n", rate, loud[n - 1], 100 * took);
        check (took < 0.25, "share of one core", took);
    }
    for (int i = 1; i < 4; ++i) check (std::abs (loud[i] - loud[0]) < 0.8, "the same loudness as at 44.1 kHz, dB", loud[i] - loud[0]);
}

static void safe()
{
    const double rate = 48000;
    fuz::Engine e;
    e.prepare (rate, 512);
    // silence stays silent; a hum under the gate opens nothing
    Samples x (48000);
    run (e, x);
    float top = 0;
    for (float v : x) top = std::max (top, std::abs (v));
    check (top == 0, "silence in, silence out", top);
    // every setting thrown about while notes play: no allocation, nothing over the ceiling, nothing that is not a number
    Samples y ((size_t) (6 * rate));
    for (int k = 0; k < 20; ++k) pluck (y, rate, 0.3 * k, 0.3, 41.2 * std::pow (2.0, (k * 7 % 25) / 12.0), k % 3 ? 0.5f : 0.1f);
    const auto a = fuz::factoryPresets()[0].settings, b = fuz::factoryPresets()[1].settings;
    unsigned dice = 3;
    const long before = allocations;
    bool sound = true;
    top = 0;
    for (size_t i = 0; i + 64 <= y.size(); i += 64)
    {
        dice = dice * 1664525u + 1013904223u;
        if (dice >> 28 == 0) e.set (dice & 0x100000 ? a : b);
        e.process (y.data() + i, 64);
        for (size_t k = i; k < i + 64; ++k) { sound = sound && std::isfinite (y[k]); top = std::max (top, std::abs (y[k])); }
    }
    check (allocations == before, "memory allocated while playing", (double) (allocations - before));
    check (sound, "every sample is a number");
    check (top <= 0.8913f * 1.02f, "never over the -1 dB ceiling", top);
    // a steady note: switching between the two sounds leaves no step bigger than the sound's own
    auto stepOf = [&] (bool change)
    {
        Samples z ((size_t) (2 * rate));
        for (size_t i = 0; i < z.size(); ++i) z[i] = (float) (0.3 * std::sin (turn * 55 * (double) i / rate) + 0.1 * std::sin (turn * 110 * (double) i / rate));
        fuz::Engine g;
        g.set (b);
        g.prepare (rate, 64);
        float worst = 0, last = 0, last2 = 0;
        for (size_t i = 0; i + 64 <= z.size(); i += 64)
        {
            if (change && i > 48000) g.set ((i / 64) % 200 < 100 ? a : b);
            g.process (z.data() + i, 64);
            for (size_t k = i; k < i + 64; ++k) { if (k > 48000) worst = std::max (worst, std::abs (z[k] - 2 * last + last2)); last2 = last; last = z[k]; }
        }
        return worst;
    };
    const float calm = stepOf (false), moved = stepOf (true);
    check (moved < 1.6f * calm, "switching sounds under a held note: the sharpest bend against the sound's own", moved / calm);
}

// soft and hard notes: brought together, each keeping its own fade; hiss is never lifted
static void leveler()
{
    const double rate = 48000;
    auto s = fuz::factoryPresets()[0].settings;
    s.cleanLevel = s.synthLevel = -60; s.glue = 0; s.swell = 0; s.output = 0;   // the fuzz alone
    auto loud = [&] (const Samples& y, double at, double len) { double p = 0; const size_t b = (size_t) (at * rate), n = (size_t) (len * rate); for (size_t i = b; i < b + n; ++i) p += y[i] * y[i]; return 10 * std::log10 (p / (double) n + 1e-12); };
    double apart[2] {}, fade[2] {};
    for (int on = 0; on < 2; ++on)
    {
        s.leveler = on ? 60.0f : 0.0f;
        s.sustain = 25;
        Samples x ((size_t) (4 * rate));
        for (int k = 0; k < 8; ++k) pluck (x, rate, 0.2 + 0.45 * k, 0.45, 55, k % 2 ? 0.035f : 0.28f);   // 18 dB apart
        fuz::Engine e;
        e.set (s);
        e.prepare (rate, 64);
        run (e, x, 64);
        double hard = 0, soft = 0;
        for (int k = 2; k < 8; ++k) (k % 2 ? soft : hard) += loud (x, 0.2 + 0.45 * k + 0.08, 0.2) / 3;
        apart[on] = hard - soft;
        // the clean layer of one long note: does it still fade?
        auto c = s;
        c.cleanLevel = 0; c.fuzzLevel = -60; c.cleanEven = 0; c.warmth = 0;
        Samples z ((size_t) (2.5 * rate));
        pluck (z, rate, 0.2, 2.2, 55, 0.2f);
        fuz::Engine g;
        g.set (c);
        g.prepare (rate, 64);
        run (g, z, 64);
        fade[on] = loud (z, 0.3, 0.1) - loud (z, 1.5, 0.1);
    }
    check (apart[0] > 4, "(the test's notes, 18 dB apart, differ without it: their fuzz, dB)", apart[0]);
    check (apart[1] < 0.5 * apart[0], "with it at 60 %", apart[1]);
    check (fade[1] > 0.5 * fade[0], "a note still fades: over 1.2 s, dB", fade[1]);
    s = fuz::factoryPresets()[0].settings;
    s.leveler = 100;
    Samples hiss ((size_t) (2 * rate)), same;
    unsigned dice = 5;
    for (auto& v : hiss) { dice = dice * 1664525u + 1013904223u; v = 0.0012f * ((float) (dice >> 16) / 32768 - 1); }
    same = hiss;
    fuz::Engine e, g;
    e.set (s); e.prepare (rate, 64); run (e, hiss, 64);
    s.leveler = 0;
    g.set (s); g.prepare (rate, 64); run (g, same, 64);
    check (loud (hiss, 0.5, 1.4) < loud (same, 0.5, 1.4) + 0.1, "hiss under the gate is not lifted, dB", loud (hiss, 0.5, 1.4) - loud (same, 0.5, 1.4));
}

// the gate: hum between notes is gone from every preset, after a soft note too (the leveler had turned that one up);
// a note that ends fades, it is not chopped; and no note is lost
static void gate()
{
    const double rate = 48000;
    auto loud = [&] (const Samples& y, double at, double len) { double p = 0; const size_t b = (size_t) (at * rate), n = (size_t) (len * rate); for (size_t i = b; i < b + n; ++i) p += y[i] * y[i]; return 10 * std::log10 (p / (double) n + 1e-14); };
    double hum = -200, quietest = 0, steepest = 0, late = -200;
    for (auto& preset : fuz::factoryPresets())
    {
        Samples x ((size_t) (4 * rate));
        pluck (x, rate, 0.2, 0.5, 30.9, 0.02f);   // a low B
        pluck (x, rate, 1.8, 0.5, 55, 0.25f);
        for (size_t i = 0; i < x.size(); ++i) x[i] += (float) (0.0010 * std::sin (turn * 50 * (double) i / rate) + 0.0003 * std::sin (turn * 150 * (double) i / rate));   // -60 dBFS
        fuz::Engine e;
        e.set (preset.settings);
        e.prepare (rate, 64);
        run (e, x, 64);
        hum = std::max ({ hum, loud (x, 0.02, 0.15), loud (x, 1.35, 0.4), loud (x, 3.05, 0.9) });
        quietest = std::min ({ quietest, loud (x, 0.3, 0.2), loud (x, 0.5, 0.15), loud (x, 1.9, 0.2) });
        late = std::max ({ late, loud (x, 1.15, 0.05), loud (x, 2.75, 0.05) });
        // the clean layer alone over a note's end: how much it loses in any 10 ms
        fuz::Engine c;
        c.hear = { true, false, false };
        auto s = preset.settings;
        s.gateDb = -35;                    // (shuts while the note still rings)
        c.set (s);
        c.prepare (rate, 64);
        Samples z ((size_t) (4 * rate));
        pluck (z, rate, 0.2, 3.5, 55, 0.12f);
        run (c, z, 64);
        for (double at = 0.4; at < 3.4; at += 0.02)
            if (const double now = loud (z, at, 0.02), next = loud (z, at + 0.02, 0.02); now > -70) steepest = std::max (steepest, now - next);
    }
    // RELEASE: the same end of a note, let go quickly and slowly
    double after[2] {};
    for (int slow = 0; slow < 2; ++slow)
    {
        auto s = fuz::factoryPresets()[0].settings;
        s.gateDb = -35;
        s.release = slow ? 1500.0f : 50.0f;
        Samples z ((size_t) (4 * rate));
        pluck (z, rate, 0.2, 3.7, 55, 0.12f);
        fuz::Engine e;
        e.set (s);
        e.prepare (rate, 64);
        run (e, z, 64);
        size_t shut = 0;       // the moment it starts to close: 12 dB under the note before
        const double ring = loud (z, 0.5, 0.1);
        for (double at = 0.5; at < 3.5 && shut == 0; at += 0.01) if (loud (z, at, 0.01) < ring - 12) shut = (size_t) (at * rate);
        after[slow] = loud (z, (double) shut / rate + 0.15, 0.05) - ring;
    }
    check (after[1] > after[0] + 15, "RELEASE long against short: how much more is left, dB", after[1] - after[0]);
    check (hum < -100, "hum at -60 dB between notes, every preset, dB", hum);
    check (late < -50, "and nearly gone 0.45 s after a note stops, dB", late);
    check (quietest > -45, "and every note sounds, the weakest, dB", quietest);
    check (steepest < 8, "shut while a note rings, the clean layer loses at most this in 20 ms, dB", steepest);
}

// the plug-in as a host drives it
static void plugin()
{
    const double rate = 48000;
    auto through = [&] (fuz::FuzPlugin& p, int channels, Samples x, int block)
    {
        auto layout = p.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        check (p.acceptsLayout (layout), "takes this many channels", channels);
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 512;
        spec.layout = layout;
        p.prepare (spec);
        MakeASound::ProcessContext context;
        context.prepare (layout);
        Samples right = x;
        const long before = allocations;
        for (int pos = 0; pos < (int) x.size(); pos += block)
        {
            const int n = std::min (block, (int) x.size() - pos);
            float* io[2] { x.data() + pos, right.data() + pos };
            context.inputs[0] = MakeASound::Buffer (io, channels, n);
            context.outputs[0] = MakeASound::Buffer (io, channels, n);
            p.process (context);
        }
        check (allocations == before, "memory allocated in process()", (double) (allocations - before));
        if (channels == 2) check (x == right, "both sides the same");
        return x;
    };
    Samples x ((size_t) rate);
    pluck (x, rate, 0.1, 0.4, 41.2, 0.3f);
    pluck (x, rate, 0.5, 0.5, 65.4, 0.3f);
    int settings = 0;
    for (int i = 0; i < (int) fuz::factoryPresets().size(); ++i)
    {
        const auto& preset = fuz::factoryPresets()[(size_t) i];
        fuz::FuzPlugin p;
        p.setCurrentProgram (i);
        // every setting reaches the engine: none clipped by its knob's range, none without a knob
        const auto now = p.settings();
        settings = 0;
        for (auto& [name, field] : fuz::settingNames())
        {
            ++settings;
            if (std::abs (now.*field - preset.settings.*field) > 0.002f * std::max (1.0f, std::abs (preset.settings.*field))) check (false, ("a preset's value arrives: " + name).c_str(), now.*field);
        }
        fuz::Engine e;
        e.set (now);
        e.prepare (rate, 64);
        auto wanted = x;
        run (e, wanted, 64);
        check (through (p, 1, x, 512) == wanted, ("the engine's own sound, mono: " + preset.name).c_str());
        check (through (p, 2, x, 512) == wanted, ("... and stereo: " + preset.name).c_str());
        // a saved song comes back as it was
        p.parameters().fuzz.swell.setValue (33.5f);
        const auto kept = p.saveState (MakeASound::StateContext::Session);
        fuz::FuzPlugin q;
        q.loadState (kept, MakeASound::StateContext::Session);
        const auto a = p.settings(), b = q.settings();
        bool same = true;
        for (auto& f : fuz::settingNames()) same = same && std::abs (a.*f.second - b.*f.second) < 1e-3f * std::max (1.0f, std::abs (a.*f.second));
        check (same && q.currentProgram() == -1, "a song's settings come back, marked as changed");
    }
    int count = 0, toggles = 0;
    fuz::FuzPlugin p;
    p.parameters().forEach ([&] (MakeASound::Parameter& q, std::string_view, std::string_view, bool, bool, auto) { (dynamic_cast<fuz::SettingParam*> (&q) ? count : toggles)++; });
    check (count == settings && count == 43, "a parameter for every setting", count);
    check (p.parameters().clean.top.maxValue() >= 3000 && p.parameters().clean.top.minValue() <= 70, "CLEAN TOP reaches 3 kHz (0.11.0)");
    check (toggles == 6, "and MUTE and SOLO for each layer", toggles);
    check (p.currentProgram() == 0, "a new DeepFuzz starts on the first preset");
}

// the panel, off screen: what it shows while a note plays, its presets, its help; pictures in test-output
static void panel()
{
    namespace fs = std::filesystem;
    const fs::path out = FUZ_TEST_OUTPUT, user = out / "user presets", trash = out / "trash";
    for (auto& f : { user, trash, out / "help" }) fs::remove_all (f);
    fs::create_directories (trash);
    fuz::FuzEditor::useUserFolder (user.string(), trash.string());
    fuz::Help::shared().useFolder (out / "help");
    const double rate = 48000;
    fuz::FuzPlugin p;
    auto layout = p.getBusLayout();
    layout.inputs[0].numChannels = layout.outputs[0].numChannels = 1;
    MakeASound::ProcessSpec spec;
    spec.sampleRate = rate;
    spec.maxBlockSize = 512;
    spec.layout = layout;
    p.prepare (spec);
    MakeASound::ProcessContext context;
    context.prepare (layout);
    fuz::FuzEditor e (p);
    auto picture = [&] (const std::string& name)
    {
        const auto png = e.snapshotPNG (2.0f);
        std::ofstream (out / (name + ".png"), std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
        return ! png.empty();
    };
    double at = 0;
    auto play = [&] (double hz, double seconds, float level = 0.3f)
    {
        Samples x ((size_t) (seconds * rate));
        pluck (x, rate, 0, seconds, hz, level);
        for (size_t i = 0; i + 1600 <= x.size(); i += 1600)
        {
            for (size_t k = i; k < i + 1600; k += 400)
            {
                float* io[1] { x.data() + k };
                context.inputs[0] = MakeASound::Buffer (io, 1, 400);
                context.outputs[0] = MakeASound::Buffer (io, 1, 400);
                p.process (context);
            }
            e.tick();
            at += 1.0 / 30;
        }
    };
    check (e.hasBackground(), "the background picture is built in and fits the window");
    for (int i = 0; i < 12; ++i) e.tick();
    check (e.noteName().empty() && e.waveHeight (fuz::mix) < 0.01f, "nothing played: no note, flat screens");
    check (picture ("panel-empty"), "a picture of the empty panel");
    play (65.4, 0.8);
    check (e.noteName() == "C2", "the note played is named");
    bool all = true;
    for (int l = 0; l < fuz::layerCount; ++l) if (l != fuz::synth) all = all && e.waveHeight (l) > 0.9f;
    check (all, "the string, clean, fuzz and the mix fill their screens");
    check (e.waveLevel (fuz::clean) > e.waveLevel (fuz::fuzz) && e.waveLevel (fuz::fuzz) > e.waveLevel (fuz::synth), "Grit's layers: clean over fuzz over synth, by their bars");
    check (e.laneMeter (0) == e.waveLevel (fuz::clean) && e.laneMeter (1) == e.waveLevel (fuz::synth) && e.laneMeter (2) == e.waveLevel (fuz::fuzz) && e.laneMeter (1) > -60,
           "each fader's meter shows its own layer", e.laneMeter (1));
    p.parameters().clean.mute.setOn (true);
    e.tick();
    check (e.laneMeter (0) <= -100 && e.laneMeter (1) == e.waveLevel (fuz::synth), "a muted layer's meter shows nothing, the others theirs", e.laneMeter (0));
    p.parameters().clean.mute.setOn (false);
    e.tick();
    check (picture ("panel"), "a picture of the panel");
    // the credits window (2026-12-24): opened, closed and its links tried with real clicks; closed, the panel is as before
    {
        const auto before = e.snapshotPNG (2.0f);
        const auto wrong = e.creditsProblems();
        for (const auto& w : wrong) std::printf ("credits window: %s\n", w.c_str());
        check (wrong.empty(), "the credits window: NY | DeepFuzz opens it, its links, scrolling, Esc, the x and a click outside work", (double) wrong.size());
        check (e.snapshotPNG (2.0f) == before, "the credits window closed: the panel is as before");
        e.showCredits (true);
        check (picture ("credits"), "a picture of the credits window");
        e.showCredits (false);
    }
    const float loudLift = e.levelerDb();
    check (e.gateOpen() && e.gateLevel() > -25 && loudLift < 0.5f, "a strong note: the gate lit, the leveler not lifting, dB", loudLift);
    play (65.4, 0.8, 0.02f);
    check (e.gateOpen() && e.levelerDb() > loudLift + 6, "a soft note: lifted, dB", e.levelerDb());
    picture ("panel-soft");
    play (65.4, 0.8, 0.0008f);
    check (! e.gateOpen() && e.gateLevel() < -50 && std::abs (e.levelerDb()) < 0.5f, "under the gate: shut, nothing lifted, level dB", e.gateLevel());
    picture ("panel-shut");
    play (65.4, 0.8);
    check (e.screenPlace ("string") == e.screenPlace ("clean") && e.screenPlace ("mix") == e.screenPlace ("clean") && e.screenPlace ("notes") == e.screenPlace ("synth"),
           "STRING's and OUTPUT's screens stand level with CLEAN's, the notes with SYNTH's", e.screenPlace ("clean").second);
    // the notes going by: a line of eight, one struck twice
    for (int i = 0; i < 150; ++i) e.tick();
    check (e.rollNotes().empty(), "after a while of silence the roll is empty");
    const double line[8] { 55, 65.406, 55, 55, 61.735, 73.416, 82.407, 41.203 };
    const int wanted[8] { 33, 36, 33, 33, 35, 38, 40, 28 };
    for (double hz : line) play (hz, 0.4);
    const auto roll = e.rollNotes();
    bool right = roll.size() == 8;
    for (size_t i = 0; right && i < 8; ++i) right = (int) roll[i][0] == wanted[i] && (i == 7 || std::abs (roll[i][1] - 0.4) < 0.09);
    if (! right) for (auto& n : roll) std::printf ("       %d for %.2f s\n", (int) n[0], n[1]);
    check (right, "eight notes played: eight bars, the right pitches and lengths", (double) roll.size());
    picture ("panel-notes");
    auto feed = [&] (Samples& x)
    {
        for (size_t i = 0; i + 1600 <= x.size(); i += 1600)
        {
            for (size_t k = i; k < i + 1600; k += 400)
            {
                float* io[1] { x.data() + k };
                context.inputs[0] = MakeASound::Buffer (io, 1, 400);
                context.outputs[0] = MakeASound::Buffer (io, 1, 400);
                p.process (context);
            }
            e.tick();
        }
    };
    // a pulled string: up a whole tone and back, then a vibrato; one bar each, bending
    for (int shape = 0; shape < 2; ++shape)
    {
        for (int i = 0; i < 150; ++i) e.tick();
        Samples x ((size_t) (1.6 * rate));
        double phase = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate;
            const double by = shape == 0 ? 2.0 * std::clamp ((t - 0.35) / 0.2, 0.0, 1.0) * std::clamp ((1.2 - t) / 0.2, 0.0, 1.0) : t > 0.4 ? 0.6 * std::sin (turn * 5 * (t - 0.4)) : 0.0;
            phase += 98.0 * std::pow (2.0, by / 12) / rate;
            for (int k = 1; k <= 12; ++k) x[i] += (float) (0.2 * std::sin (turn * k * phase + k) * std::pow (k, -1.5) * std::exp (-t * (0.4 + 0.2 * k)) * std::min (1.0, t / 0.001));
        }
        feed (x);
        const auto bars = e.rollNotes();
        check (bars.size() == 1 && (int) bars[0][0] == 43 && std::abs (bars[0][4] - (shape == 0 ? 2.0 : 0.6)) < 0.25, shape == 0 ? "a string pulled a whole tone and let back: one bar, bent by (semitones)" : "a vibrato: one bar, wavering by", bars.empty() ? -1 : bars[0][4]);
        picture (shape == 0 ? "panel-bend" : "panel-vibrato");
    }
    // two strings: a fifth, a fourth, a tenth, a third high up; and one note alone is one bar
    const int pairs[6][2] { { 33, 40 }, { 28, 35 }, { 35, 40 }, { 33, 49 }, { 48, 52 }, { 36, 0 } };
    int rightPairs = 0;
    for (auto& two : pairs)
    {
        for (int i = 0; i < 150; ++i) e.tick();
        Samples x ((size_t) (1.2 * rate));
        for (int m : two) if (m) pluck (x, rate, 0, 1.2, 440 * std::pow (2.0, (m - 69) / 12.0), 0.15f);
        feed (x);
        std::vector<int> got, want;
        for (auto& n : e.rollNotes()) got.push_back ((int) n[0]);
        for (int m : two) if (m) want.push_back (m);
        std::sort (got.begin(), got.end());
        if (got == want) ++rightPairs;
        else { std::printf ("       %d + %d shown as", two[0], two[1]); for (int m : got) std::printf (" %d", m); std::printf ("\n"); }
        if (two[0] == 35) picture ("panel-two");
    }
    check (rightPairs == 6, "two strings at once shown as two bars, one as one, of 6", rightPairs);
    e.chooseFactory (0);
    for (int i = 0; i < 12; ++i) e.tick();
    // the drawing keeps up: a pass of the timer
    {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 300; ++i) e.tick (0.0f);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 300;
        check (ms < 3, "a pass of the panel's timer, ms", ms);
    }
    // sixteen knobs; every one, and every screen, has a balloon that fits
    int shown = 0, hidden = 0;
    p.parameters().forEach ([&] (MakeASound::Parameter&, std::string_view id, std::string_view, bool, bool, auto)
    {
        const bool has = e.showsParameter (std::string (id));
        (has ? shown : hidden)++;
        if (has != (fuz::Help::find (std::string (id)) != nullptr)) check (false, ("a balloon for each knob shown, and no other: " + std::string (id)).c_str());
    });
    check (shown == 49 && hidden == 0, "a control for every parameter", shown);
    bool fits = true;
    for (const auto& c : fuz::Help::controls())
    {
        e.hover (c);
        for (int i = 0; i < 15; ++i) e.tick();
        const bool up = e.balloonTitle() == fuz::Help::find (c)->title;
        e.snapshotPNG (1.0f);
        if (! up || ! e.balloonFits()) { fits = false; std::printf ("       balloon: %s\n", c.c_str()); }
        if (c == "Fuzz/Tone") picture ("panel-balloon");
    }
    check (fits, "every balloon shows and fits");
    e.hover ("Fuzz/Tone");
    for (int i = 0; i < 15; ++i) e.tick();
    const bool again = ! e.balloonTitle().empty();
    e.pressHelp();
    e.hover ("Fuzz/Tone");
    for (int i = 0; i < 15; ++i) e.tick();
    check (! again && e.balloonTitle() == "TONE", "a balloon shows once; with HELP on, every time");
    e.pressHelp();
    e.hover ("");
    // presets: choose, change, save, delete
    check (e.presetTitle() == "CLASSIC: Grit", "a new DeepFuzz names its preset");
    for (int i = 0; i < (int) fuz::factoryPresets().size(); ++i)
    {
        e.chooseFactory (i);
        if (! p.equals (fuz::factoryPresets()[(size_t) i].settings) || p.currentProgram() != i) check (false, ("a preset arrives whole: " + fuz::factoryPresets()[(size_t) i].name).c_str());
    }
    e.chooseFactory (0);
    p.parameters().fuzz.tone.setValue (40);
    e.tick();
    check (e.presetTitle() == "CLASSIC: Grit *", "a changed preset is marked");
    {
        fuz::FuzEditor asking (p);           // (a panel of its own: the question stays open)
        asking.openSave();
        const auto png = asking.snapshotPNG (2.0f);
        std::ofstream (out / "panel-save.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
    }
    check (e.savePreset ("Test/One") && fs::exists (user / "Test-One.deepfuzzpreset"), "SAVE writes the user's preset");
    e.chooseFactory (1);
    e.chooseUser ("Test-One");
    check (std::abs (p.parameters().fuzz.tone.getValue() - 40) < 0.01f && e.presetTitle() == "USER: Test-One", "and it comes back");
    e.openPresets (true);
    check (picture ("panel-presets"), "a picture of the browser");
    e.openPresets (false);
    e.deletePreset ("Test-One");
    check (! fs::exists (user / "Test-One.deepfuzzpreset") && fs::exists (trash / "Test-One.deepfuzzpreset"), "deleting moves it to the Trash");
    e.chooseFactory (0);
    e.openPresets (true);
    picture ("panel-presets-guide");         // (the guide's: no preset of a user's)
    e.openPresets (false);
    // MATCH: pressed too early it listens, then sets Output
    e.chooseFactory (0);
    p.parameters().output.level.setValue (-12);
    e.tick();
    e.pressMatch();
    check (e.matchLabel() == "LISTENING", "MATCH listens first");
    for (int i = 0; i < 9; ++i) play (55, 0.5);
    check (p.parameters().output.level.getValue() > -8, "then sets Output, dB", p.parameters().output.level.getValue());
    e.chooseFactory (1);
    play (65.4, 0.8);
    picture ("panel-fizz");
}

static int look (const char* file, double seconds, int preset)
{
    wav::Audio in;
    if (! wav::readWav (file, in)) { std::fprintf (stderr, "can't read %s\n", file); return 1; }
    fuz::FuzPlugin p;
    p.setCurrentProgram (preset);
    auto layout = p.getBusLayout();
    layout.inputs[0].numChannels = layout.outputs[0].numChannels = 1;
    MakeASound::ProcessSpec spec;
    spec.sampleRate = in.rate;
    spec.maxBlockSize = 512;
    spec.layout = layout;
    p.prepare (spec);
    MakeASound::ProcessContext context;
    context.prepare (layout);
    fuz::FuzEditor e (p);
    auto& x = in.ch[0];
    const int hop = (int) (in.rate / 30);
    std::printf ("start,midi,length,second,pulled\n");
    std::map<std::pair<double, int>, std::array<double, 5>> ended;
    for (size_t i = 0; i + (size_t) hop <= x.size() && (double) i / in.rate < seconds; i += (size_t) hop)
    {
        for (int k = 0; k < hop; k += 210)
        {
            float* io[1] { x.data() + i + k };
            const int n = std::min (210, hop - k);
            context.inputs[0] = MakeASound::Buffer (io, 1, n);
            context.outputs[0] = MakeASound::Buffer (io, 1, n);
            p.process (context);
        }
        e.tick (1.0f / 30);
        for (auto& n : e.rollNotes()) if (n[1] >= 0) ended[{ n[2], (int) n[3] }] = n;   // (as they stand when they leave the roll)
    }
    for (auto& [key, n] : ended) std::printf ("%.2f,%d,%.2f,%d,%.1f\n", n[2], (int) n[0], n[1], (int) n[3], n[4]);
    const auto png = e.snapshotPNG (2.0f);
    std::ofstream (std::filesystem::path (FUZ_TEST_OUTPUT) / "look.png", std::ios::binary).write ((const char*) png.data(), (std::streamsize) png.size());
    return 0;
}

// The live displays wait until their sound is heard: a panel held back must show exactly what one that is not
// shows, that much later (the meters, the note, and the wave itself)
static void heardTime()
{
    const double rate = 48000;
    const int per = 1600;
    const std::filesystem::path own = std::filesystem::path (FUZ_TEST_OUTPUT) / "heard";      // (never the user's own folders)
    std::filesystem::create_directories (own / "trash");
    fuz::FuzEditor::useUserFolder ((own / "presets").string(), (own / "trash").string());
    fuz::Help::shared().useFolder (own / "help");
    auto run = [&] (int ticks)
    {
        fuz::FuzPlugin p;
        auto layout = p.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = 1;
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = per;
        spec.layout = layout;
        p.prepare (spec);
        MakeASound::ProcessContext context;
        context.prepare (layout);
        fuz::FuzEditor e (p);
        e.holdBack (ticks / 30.0);
        Samples x ((size_t) (rate * 2), 0.0f);
        pluck (x, rate, 0.5, 1.2, 55.0, 0.3f);
        std::vector<std::array<float, 5>> seen;
        for (size_t i = 0; i + per <= x.size(); i += per)
        {
            float* io[1] { x.data() + i };
            context.inputs[0] = MakeASound::Buffer (io, 1, per);
            context.outputs[0] = MakeASound::Buffer (io, 1, per);
            p.process (context);
            e.tick();
            seen.push_back ({ e.gateLevel(), e.gateOpen() ? 1.0f : 0.0f, e.levelerDb(), e.noteName().empty() ? 0.0f : 1.0f, e.waveHeight (0) });
        }
        return seen;
    };
    const auto now = run (0);
    const char* what[] { "the GATE meter", "the gate's light", "the LEV meter", "the note's name", "the string's wave" };
    for (const size_t wait : { 1, 5, 11, 33 })         // (33 ms to 1.1 s; a song with slow plug-ins was 0.35 s)
    {
    const auto later = run ((int) wait);
    for (size_t k = 0; k < 5; ++k)
    {
        float off = 0, moved = 0, early = 0;
        for (size_t t = wait; t < now.size(); ++t)
        {
            off = std::max (off, std::abs (later[t][k] - now[t - wait][k]));
            early = std::max (early, std::abs (later[t][k] - now[t][k]));
            moved = std::max (moved, std::abs (now[t][k] - now[0][k]));
        }
        check (moved > 0.2f && early > 0.1f && off < 0.02f * moved + 0.001f, (std::string (what[k]) + ": the same, " + std::to_string (wait * 1000 / 30) + " ms later; off by").c_str(), off);
    }
    }
    fuz::FuzPlugin p;
    p.heardClock.rendered (1024);
    const double alone = p.heardClock.secondsToWait (rate, 1.0 / 30);
    p.hostLatency (0.302);                             // (what Logic said in a real song; its own two blocks come on top)
    const double song = p.heardClock.secondsToWait (rate, 1.0 / 30);
    check (song > 0.27 && song < 0.36 && song > alone, "the host's own figure counts: the wait in a song with slow plug-ins, s", song);
}

// MIDS, BIAS, OCTAVE (0.10.0): each does what it says to a steady note through the fuzz alone, and stays clean of aliasing
static void fuzzShape()
{
    const double rate = 48000, hz = 110;
    auto through = [&] (float mids, float bias, float octave)
    {
        Samples x ((size_t) rate);
        for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.25 * std::sin (turn * hz * (double) i / rate));
        auto s = fuz::factoryPresets()[0].settings;
        s.mids = mids; s.bias = bias; s.octave = octave; s.swell = 0; s.glue = 0; s.gateDb = -75;
        fuz::Engine e;
        e.set (s);
        e.hear = { false, false, true };
        e.prepare (rate, 128);
        run (e, x);
        return x;
    };
    auto at = [&] (const Samples& y, double f)   // dB of the partial at f over 0.5-1.0 s
    {
        double re = 0, im = 0;
        for (size_t i = (size_t) (0.5 * rate); i < y.size(); ++i) { re += y[i] * std::cos (turn * f * (double) i / rate); im -= y[i] * std::sin (turn * f * (double) i / rate); }
        return 10 * std::log10 (re * re + im * im + 1e-20);
    };
    auto band = [&] (const Samples& y, double from, double to) { double p = 0; for (double f = hz * std::ceil (from / hz); f <= to; f += hz) p += std::pow (10.0, at (y, f) / 10); return 10 * std::log10 (p); };
    const auto plain = through (0, 0, 0), up = through (12, 0, 0), down = through (-12, 0, 0);
    check (band (up, 700, 1400) - band (plain, 700, 1400) > 6, "MIDS +12: 0.7-1.4 kHz up, dB", band (up, 700, 1400) - band (plain, 700, 1400));
    check (band (down, 700, 1400) - band (plain, 700, 1400) < -6, "MIDS -12: down, dB", band (down, 700, 1400) - band (plain, 700, 1400));
    const auto biased = through (0, 50, 0);
    const double even0 = at (plain, 2 * hz) - at (plain, hz), even1 = at (biased, 2 * hz) - at (biased, hz);
    check (even0 < -60 && even1 > -25, "BIAS 50 %: a second harmonic (none without), dB under the note", even1);
    const auto half = through (0, 0, 50), full = through (0, 0, 100);
    const double oct0 = at (plain, 2 * hz) - at (plain, hz), oct1 = at (half, 2 * hz) - at (half, hz), oct2 = at (full, 2 * hz) - at (full, hz);
    check (oct0 < -60 && std::abs (oct1) < 20, "OCTAVE 50 %: the note and its octave both, dB between them", oct1);
    check (oct2 > 40, "OCTAVE 100 %: (on a pure tone) the octave alone", oct2);
    // PUNCH: through the clean layer alone with EVEN up, the pluck stands further over the note held after it
    {
        auto clean = [&] (float punch)
        {
            Samples x ((size_t) rate);
            pluck (x, rate, 0.1, 0.8, 55, 0.3f);
            auto s = fuz::factoryPresets()[0].settings;
            s.punch = punch; s.cleanEven = 80; s.glue = 0;
            fuz::Engine e;
            e.set (s);
            e.hear = { true, false, false };
            e.prepare (rate, 128);
            run (e, x);
            auto peak = [&] (double from, double to) { float m = 0; for (size_t i = (size_t) (from * rate); i < (size_t) (to * rate); ++i) m = std::max (m, std::abs (x[i])); return 20 * std::log10 (m + 1e-9f); };
            return peak (0.1, 0.13) - peak (0.4, 0.45);
        };
        const double none = clean (0), full = clean (100);
        check (full - none > 3, "PUNCH 100 %: the pluck over the held note, dB more than without", full - none);
    }
    // aliasing with both full, on a high note (as `alias`)
    {
        const double ah = 48000.0 * 227 / 32768;
        auto s = fuz::factoryPresets()[0].settings;
        s.sustain = 100; s.fuzzSource = 0; s.cleanLevel = s.synthLevel = -60; s.fuzzLevel = -6; s.tone = 100; s.glue = 0; s.swell = 0; s.bias = 100; s.octave = 100; s.mids = 12;
        Samples x (65536 + 8192);
        for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.4 * std::sin (turn * ah * (double) i / rate));
        fuz::Engine e;
        e.set (s);
        e.prepare (rate, 128);
        run (e, x);
        fx::RealFFT fft (15);
        Samples d (65536);
        for (size_t i = 0; i < 32768; ++i) d[i] = x[40000 + i] * (float) (0.42 - 0.5 * std::cos (turn * (double) i / 32768) + 0.08 * std::cos (2 * turn * (double) i / 32768));
        fft.forward (d.data());
        double tones = 0, rest = 0;
        for (size_t k = 8; k < 16384; ++k)
        {
            const double p = d[2 * k] * d[2 * k] + d[2 * k + 1] * d[2 * k + 1];
            const size_t m = k % 227;
            (m < 5 || m > 222 ? tones : rest) += p;
        }
        check (10 * std::log10 (rest / tones) < -50, "aliasing with BIAS, OCTAVE and MIDS full, dB under the fuzz", 10 * std::log10 (rest / tones));
    }
}

// WAVE (0.10.0): every waveform locks to the string in the same phase as the saw, about as loud, and a change under a note does not click
static void waves()
{
    const double rate = 48000;
    for (double hz : { 41.2, 98.0, 220.0 })
    {
        double sawLoud = 0, sawPhase = 0;
        const std::pair<int, float> kinds[] { { 0, 50 }, { 1, 50 }, { 1, 20 }, { 1, 5 }, { 2, 50 } };
        for (auto [w, width] : kinds)
        {
            Samples x ((size_t) (1.5 * rate));
            pluck (x, rate, 0.05, 1.4, hz, 0.3f);
            const auto string = x;
            auto s = fuz::factoryPresets()[0].settings;
            s.wave = (float) w; s.width = width; s.detune = 0; s.sub = -60; s.cutoff = 4000; s.resonance = 0; s.sweep = 0; s.follow = 0; s.glue = 0; s.output = -12;
            fuz::Engine e;
            e.set (s);
            e.hear = { false, true, false };
            e.prepare (rate, 128);
            double played = 0;
            int reads = 0;
            bool in = true;
            for (size_t i = 0; i < x.size(); i += 128)
            {
                e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
                if (i >= (size_t) (0.6 * rate) && i < (size_t) (1.2 * rate)) { played += e.oscillatorHz(); ++reads; in = in && e.oscillatorsIn() > 0.99f; }
            }
            const double cents = 1200 * std::log2 (played / reads / hz);
            const std::string at = " (" + fx::bassfuzz::waveNames()[(size_t) w] + (w == 1 ? " " + std::to_string ((int) width) + " %" : "") + ", " + std::to_string ((int) hz) + " Hz)";
            check (std::abs (cents) < 2 && in, ("locked to the string over 0.6-1.2 s, cents" + at).c_str(), cents);
            // the fundamental of the synth and of the string over 0.6-1.2 s
            double sr = 0, si = 0, xr = 0, xi = 0, p = 0;
            for (size_t i = (size_t) (0.6 * rate); i < (size_t) (1.2 * rate); ++i)
            {
                const double a = turn * hz * (double) i / rate;
                sr += x[i] * std::cos (a); si -= x[i] * std::sin (a);
                xr += string[i] * std::cos (a); xi -= string[i] * std::sin (a);
                p += x[i] * x[i];
            }
            const double loud = 10 * std::log10 (p), phase = std::remainder (std::atan2 (si, sr) - std::atan2 (xi, xr), turn) * 360 / turn;
            if (w == 0) { sawLoud = loud; sawPhase = phase; continue; }
            check (std::abs (std::remainder (phase - sawPhase, 360.0)) < 12, ("its fundamental where the saw's is, degrees" + at).c_str(), std::remainder (phase - sawPhase, 360.0));
            // (a very narrow pulse is quieter, as on an analogue synth: its tall thin peaks are rounded off by the filter's drive)
            check (width >= 20 ? std::abs (loud - sawLoud) < 1 : loud - sawLoud > -5 && loud - sawLoud < 0, ((width >= 20 ? "as loud as the saw, dB" : "a 5 % pulse a little quieter, dB") + at).c_str(), loud - sawLoud);
        }
    }
    // a change of waveform, of the pulse's width, or a layer muted, under a ringing note: no step larger than the sound's own
    for (int w = 1; w < fx::bassfuzz::waveCount + 2; ++w)
    {
        Samples x ((size_t) (1.2 * rate));
        pluck (x, rate, 0.05, 1.1, 55, 0.3f);
        auto s = fuz::factoryPresets()[0].settings;
        s.glue = 0;
        if (w == fx::bassfuzz::waveCount) s.wave = 1;
        fuz::Engine e;
        e.set (s);
        e.hear = { false, true, false };
        e.prepare (rate, 64);
        const size_t change = (size_t) (0.6 * rate);
        for (size_t i = 0; i < x.size(); i += 64)
        {
            if (i == change)
            {
                if (w < fx::bassfuzz::waveCount) s.wave = (float) w;
                if (w == fx::bassfuzz::waveCount) s.width = 8;   // (under a pulse already playing)
                e.set (s);
                if (w == fx::bassfuzz::waveCount + 1) e.hear.synth = false;
            }
            e.process (x.data() + i, (int) std::min<size_t> (64, x.size() - i));
        }
        auto steepest = [&] (size_t from, size_t to) { float m = 0; for (size_t i = from + 1; i < to; ++i) m = std::max (m, std::abs (x[i] - x[i - 1])); return m; };
        const float before = steepest (change - (size_t) (0.2 * rate), change), during = steepest (change, change + (size_t) (0.03 * rate)), after = steepest (change + (size_t) (0.1 * rate), change + (size_t) (0.3 * rate));
        const std::string what = w < fx::bassfuzz::waveCount ? "the wave changes to " + fx::bassfuzz::waveNames()[(size_t) w] : w == fx::bassfuzz::waveCount ? "the width goes 50 -> 8 %" : "the layer is muted";
        check (during <= 1.2f * std::max (before, w == fx::bassfuzz::waveCount + 1 ? before : after), ("no click when " + what + ": steepest step against the notes'").c_str(), during / std::max (before, after));
        if (w == fx::bassfuzz::waveCount + 1) check (steepest (change + (size_t) (0.05 * rate), x.size()) == 0, "... and then silent");
    }
    // the parameter: its names, and a new DeepFuzz on the saw
    fuz::FuzPlugin p;
    auto& wave = p.parameters().synth.wave;
    check (wave.valueToText (0) == "Saw" && wave.valueToText (1) == "Pulse" && wave.valueToText (2) == "Triangle", "WAVE reads Saw, Pulse, Triangle");
    check (wave.textToValue ("pulse") == 1 && wave.textToValue ("Tri") == 2, "... and is set by name");
    check (wave.numSteps() == 2 && wave.get() == 0 && p.parameters().synth.width.get() == 50, "three steps, a new DeepFuzz on the saw, WIDTH at 50 %", wave.get());
    wave.setValue (1.4f);
    check (wave.get() == 1, "a value between two steps goes to the nearer", wave.get());
    // a song or a preset saved before 0.10.0 names no Wave: the saw
    const auto older = fuz::FuzPlugin::settingsOf ({ { "Fuzz/Tone", 30 } });
    check (older.wave == 0, "settings from before 0.10.0: the saw");
    int theirs = 0;
    for (const auto& pr : fuz::factoryPresets()) if (pr.settings.wave != 0) ++theirs;
    check (theirs == 5 && fuz::factoryPresets().size() == 30, "five presets use the other waves (0.10.0; FILTER's Blip too)", theirs);
    // MUTE and SOLO: the layers heard, as the engine hears them; never part of a preset
    {
        const double r = 48000;
        Samples x ((size_t) r);
        pluck (x, r, 0.1, 0.8, 55, 0.3f);
        auto through = [&] (fuz::FuzPlugin& q)
        {
            auto layout = q.getBusLayout();
            layout.inputs[0].numChannels = layout.outputs[0].numChannels = 1;
            MakeASound::ProcessSpec spec;
            spec.sampleRate = r; spec.maxBlockSize = 512; spec.layout = layout;
            q.prepare (spec);
            MakeASound::ProcessContext context;
            context.prepare (layout);
            Samples y = x;
            for (int pos = 0; pos < (int) y.size(); pos += 512)
            {
                float* io[1] { y.data() + pos };
                const int n = std::min (512, (int) y.size() - pos);
                context.inputs[0] = MakeASound::Buffer (io, 1, n);
                context.outputs[0] = MakeASound::Buffer (io, 1, n);
                q.process (context);
            }
            return y;
        };
        auto engineWith = [&] (fuz::Engine::Layers heard) { fuz::Engine e; e.set (fuz::factoryPresets()[0].settings); e.hear = heard; e.prepare (r, 64); Samples y = x; run (e, y, 64); return y; };
        auto near = [] (const Samples& a, const Samples& b) { double d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max (d, (double) std::abs (a[i] - b[i])); return d; };
        fuz::FuzPlugin q;
        q.parameters().synth.solo.setOn (true);
        q.parameters().clean.mute.setOn (true);
        check (near (through (q), engineWith ({ false, true, false })) < 1e-6, "SOLO on SYNTH: the synth alone (a mute elsewhere does not matter)");
        q.parameters().synth.solo.setOn (false);
        check (near (through (q), engineWith ({ false, true, true })) < 1e-6, "MUTE on CLEAN: synth and fuzz");
        check (q.currentProgram() == 0 && q.equals (fuz::factoryPresets()[0].settings), "MUTE and SOLO leave the preset as it was");
        const auto kept = q.saveState (MakeASound::StateContext::Session);
        fuz::FuzPlugin back;
        back.loadState (kept, MakeASound::StateContext::Session);
        check (back.parameters().clean.mute.isOn() && ! back.parameters().synth.solo.isOn(), "a song keeps them");
    }
}


// the envelope filter (0.11.0): off it changes nothing; on the fuzz it leaves the bass and the synth alone; each note opens it and it closes again
// SWELL at a new note while the last still sounds (the owner heard clicks, 0.11.0): the fuzz falls to the note's start over a few
// ms, never in one sample; from silence it starts as it did; with SWELL 0 nothing changes
static void swellClick()
{
    const double rate = 44100;
    auto fuzzOf = [&] (fuz::Settings s, bool legato)
    {
        Samples x ((size_t) (1.2 * rate));
        if (legato) { pluck (x, rate, 0.1, 0.45, 55, 0.3f); pluck (x, rate, 0.5, 0.6, 73.4, 0.3f); }   // (the second starts as the first ends)
        else pluck (x, rate, 0.5, 0.6, 73.4, 0.3f);
        fuz::Engine e;
        e.set (s);
        e.hear = { false, false, true };
        e.prepare (rate, 128);
        for (size_t i = 0; i < x.size(); i += 128) e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
        return x;
    };
    auto biggestStep = [&] (const Samples& y, double from, double to)
    {
        float most = 0;
        for (size_t i = (size_t) (from * rate); i < (size_t) (to * rate); ++i) most = std::max (most, std::abs (y[i] - y[i - 1]));
        return most;
    };
    const auto& list = fuz::factoryPresets();
    for (const char* name : { "Classic - Grit", "Synth - Slow Bloom", "Classic - Halfway" })
    {
        const auto it = std::find_if (list.begin(), list.end(), [&] (const fuz::Preset& p) { return p.name == name; });
        auto flat = it->settings;
        flat.swell = 0;   // (the pluck itself steps too: what SWELL adds is measured against the same notes without it)
        const float atChange = biggestStep (fuzzOf (it->settings, true), 0.49, 0.53), plain = biggestStep (fuzzOf (flat, true), 0.49, 0.53);
        check (atChange < 1.15f * plain, (std::string ("SWELL: no jump where a note follows another (") + name + "), x the same without SWELL").c_str(), atChange / plain);
    }
    auto flat = list[0].settings;
    flat.swell = 0;
    const float fromSilence = biggestStep (fuzzOf (list[0].settings, false), 0.49, 0.53), plain = biggestStep (fuzzOf (flat, false), 0.49, 0.53);
    check (fromSilence < 1.15f * plain, "SWELL: a note out of silence starts no harder than without SWELL", fromSilence / plain);
}

static void filterTest()
{
    const double rate = 48000, hz = 55;
    auto render = [&] (fuz::Settings s, fuz::Engine::Layers hear, std::vector<int>* stages = nullptr)
    {
        Samples x ((size_t) (1.6 * rate));
        pluck (x, rate, 0.1, 0.9, hz, 0.3f);
        fuz::Engine e;
        e.set (s);
        e.hear = hear;
        e.prepare (rate, 128);
        for (size_t i = 0; i < x.size(); i += 128)
        {
            e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
            if (stages) stages->push_back (e.shownFilterStage());
        }
        return x;
    };
    const auto grit = fuz::factoryPresets()[0].settings;
    const fuz::Engine::Layers all { true, true, true }, cleanSynth { true, true, false }, fuzzOnly { false, false, true }, cleanOnly { true, false, false };
    {
        auto moved = grit;
        moved.filterCutoff = 900; moved.filterDepth = 5; moved.filterEmphasis = 80; moved.filterAll = 1; moved.filterAttack = 50;
        check (render (grit, all) == render (moved, all), "FILTER off: its other settings change nothing, sample for sample");
    }
    auto on = grit;
    on.filterOn = 1; on.filterCutoff = 150; on.filterDepth = 4; on.filterEmphasis = 30; on.filterAttack = 2; on.filterDecay = 150; on.filterSustain = 0; on.filterRelease = 100;
    check (render (grit, cleanSynth) == render (on, cleanSynth), "FILTER on the fuzz: the bass and the synth as without it, sample for sample");
    auto bright = [&] (const Samples& y, double from, double to)   // how much of it lies high: its slope's level over its own, dB
    {
        double d = 0, v = 0;
        for (size_t i = (size_t) (from * rate); i < (size_t) (to * rate); ++i) { d += (double) (y[i] - y[i - 1]) * (y[i] - y[i - 1]); v += (double) y[i] * y[i]; }
        return 10 * std::log10 ((d + 1e-20) / (v + 1e-20));
    };
    std::vector<int> stages;
    const auto swept = render (on, fuzzOnly, &stages), plainFuzz = render (grit, fuzzOnly);
    const double opened = bright (swept, 0.11, 0.16), closed = bright (swept, 0.7, 0.8);
    check (opened - closed > 6, "FILTER: open at the note's start, closed later on, dB brighter", opened - closed);
    check (bright (plainFuzz, 0.7, 0.8) - closed > 6, "FILTER: closed, the fuzz darker than without the filter, dB", bright (plainFuzz, 0.7, 0.8) - closed);
    const auto stageAt = [&] (double t) { return stages[std::min (stages.size() - 1, (size_t) (t * rate / 128))]; };
    check (stageAt (0.115) == 1 || stageAt (0.115) == 2, "FILTER: the pluck starts its envelope", stageAt (0.115));
    check (stageAt (1.55) == 0, "FILTER: after the note it has closed and rests", stageAt (1.55));
    auto partial = [&] (const Samples& y, double f)   // dB of the partial at f over 0.4-0.8 s
    {
        double re = 0, im = 0;
        for (size_t i = (size_t) (0.4 * rate); i < (size_t) (0.8 * rate); ++i) { re += y[i] * std::cos (turn * f * (double) i / rate); im -= y[i] * std::sin (turn * f * (double) i / rate); }
        return 10 * std::log10 (re * re + im * im + 1e-20);
    };
    auto lowAll = on;
    lowAll.filterAll = 1; lowAll.filterCutoff = 4000; lowAll.filterDepth = 0; lowAll.filterEmphasis = 80;
    const double kept = partial (render (lowAll, cleanOnly), hz) - partial (render (grit, cleanOnly), hz);
    check (std::abs (kept) < 1.5, "FILTER on all, EMPHASIS 80 %: the note under the cutoff keeps its level, dB", kept);
    auto darkAll = on;
    darkAll.filterAll = 1; darkAll.filterCutoff = 60; darkAll.filterDepth = 0;
    const double cut = partial (render (darkAll, cleanOnly), 3 * hz) - partial (render (grit, cleanOnly), 3 * hz);
    check (cut < -12, "FILTER on all: the bass itself filtered too (its third harmonic), dB", cut);
    // TOUCH: a loud note, then a soft one (14 dB under it)
    auto two = [&] (fuz::Settings s)
    {
        Samples x ((size_t) (2.0 * rate));
        pluck (x, rate, 0.1, 0.8, hz, 0.3f);
        pluck (x, rate, 1.0, 0.8, hz, 0.06f);
        fuz::Engine e;
        e.set (s);
        e.hear = fuzzOnly;
        e.prepare (rate, 128);
        for (size_t i = 0; i < x.size(); i += 128) e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
        return x;
    };
    auto touched = on;
    touched.filterTouch = 100;
    const auto flat = two (on), felt = two (touched);
    check (std::abs (bright (felt, 0.11, 0.16) - bright (flat, 0.11, 0.16)) < 1.5, "FILTER TOUCH 100: the loud note opens it as far as TOUCH 0 does, dB", bright (felt, 0.11, 0.16) - bright (flat, 0.11, 0.16));
    check (bright (flat, 1.01, 1.06) - bright (felt, 1.01, 1.06) > 3, "FILTER TOUCH 100: the soft note opens it less, dB darker", bright (flat, 1.01, 1.06) - bright (felt, 1.01, 1.06));
    auto follow = on;
    follow.filterSustain = 100; follow.filterTouch = 100;
    auto openAt = [&] (fuz::Settings s, double t)   // the envelope as shown (TOUCH in it), t s into one loud note
    {
        Samples x ((size_t) (1.2 * rate));
        pluck (x, rate, 0.1, 0.9, hz, 0.3f);
        fuz::Engine e;
        e.set (s);
        e.prepare (rate, 128);
        float shown = 0;
        for (size_t i = 0; i < x.size() && (double) i < (0.1 + t) * rate; i += 128) { e.process (x.data() + i, 128); shown = e.shownFilterEnvelope(); }
        return shown;
    };
    const float early = openAt (follow, 0.05), late = openAt (follow, 0.75);
    check (early > 0.9f && late < early - 0.1f, "FILTER TOUCH 100, SUSTAIN 100 (a follower): open at the pluck, closing as the note dies away", late);
    follow.filterTouch = 0;
    check (openAt (follow, 0.75) > 0.98f, "... and with TOUCH 0 held open (SUSTAIN 100)", openAt (follow, 0.75));
    // the presets: the 19 from before 0.11.0 keep it off; all after them use it (4 in their kinds, then 7 in FILTER)
    const auto& list = fuz::factoryPresets();
    int before = 0, onFuzz = 0, onAll = 0, inFilter = 0, followers = 0, adsr = 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (i < 19) before += list[i].settings.filterOn != 0;
        else
        {
            const auto& t = list[i].settings;
            onFuzz += t.filterOn == 1 && t.filterAll == 0; onAll += t.filterOn == 1 && t.filterAll == 1;
            if (list[i].category == fuz::PresetCategory::filter) { ++inFilter; followers += t.filterTouch == 100 && t.filterSustain == 100; adsr += t.filterTouch == 0; }
        }
    check (before == 0 && onFuzz == 4 && onAll == 7 && list.size() == 30, "FILTER: off in the 19 older presets; the 11 new ones use it (4 on the fuzz)", (double) list.size());
    check (inFilter == 7 && followers == 4 && adsr == 2, "FILTER: 7 presets in its own kind, 4 of them followers and 2 plain ADSR", inFilter);
    check (fuz::presetCategoryNames().back() == "FILTER", "FILTER: its kind's name");
    // MUTE with the filter (the owner asked): the fuzz muted is gone, on FUZZ or ALL, every filter preset, a note ringing when it is muted
    {
        auto playing = [&] (const fuz::Settings& st, fuz::Engine::Layers hear, bool muteHalfway)
        {
            Samples x ((size_t) (1.6 * rate));
            pluck (x, rate, 0.1, 1.2, hz, 0.3f);
            fuz::Engine e;
            e.set (st);
            e.prepare (rate, 128);
            for (size_t i = 0; i < x.size(); i += 128)
            {
                e.hear = muteHalfway && i < (size_t) (0.5 * rate) ? all : hear;
                e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
            }
            return x;
        };
        int tried = 0, loud = 0;
        for (size_t i = 19; i < list.size(); ++i)
        {
            ++tried;
            const auto& st = list[i].settings;
            const auto none = playing (st, { false, false, false }, true);
            float most = 0;
            for (size_t k = (size_t) (0.6 * rate); k < none.size(); ++k) most = std::max (most, std::abs (none[k]));   // (10 ms to fade; on ALL a resonant filter rings on up to ~70 ms, as any filter does once its sound stops)
            loud += most > 1e-5f;
        }
        check (tried == 11 && loud == 0, "MUTE with the filter on: muted while a note rings, nothing is heard 100 ms later (11 presets, FUZZ and ALL)", loud);
        auto onFuzz = list[25].settings, onAll = list[23].settings;   // (Fuzz Wah, Auto Wah)
        const auto fuzzWahMuted = playing (onFuzz, { true, true, false }, false);
        auto fuzzSilent = onFuzz;
        fuzzSilent.filterOn = 0;
        check (fuzzWahMuted == playing (fuzzSilent, { true, true, false }, false), "MUTE on FUZZ with the filter on FUZZ: the rest exactly as with no filter");
        double fuzzLeft = 0;
        const auto allOn = playing (onAll, { false, false, true }, false), allOff = playing (onAll, { false, false, false }, false);
        for (size_t k = 0; k < allOn.size(); ++k) fuzzLeft += (double) allOff[k] * allOff[k];
        check (fuzzLeft < 1e-12, "MUTE all three with the filter on ALL: silence", fuzzLeft);
    }
    check (fuz::FuzPlugin::settingsOf ({ { "Fuzz/Tone", 30 } }).filterOn == 0, "FILTER: settings from before 0.11.0 have it off");
    fuz::FuzPlugin p;
    auto& f = p.parameters().filter;
    check (f.on.valueToText (1) == "On" && f.on.valueToText (0) == "Off" && f.all.valueToText (0) == "Fuzz" && f.all.valueToText (1) == "All", "FILTER: ON and APPLY TO read as words");
    check (f.all.textToValue ("all") == 1 && f.on.numSteps() == 1 && f.all.numSteps() == 1, "... set by name, two steps each");
}

int main (int argc, char** argv)
{
    if (argc >= 4 && std::string (argv[1]) == "look") return look (argv[2], std::atof (argv[3]), argc > 4 ? std::atoi (argv[4]) : 0);
    const std::string only = argc > 1 ? argv[1] : "";
    const std::pair<const char*, void (*)()> tests[] { { "follower", follower }, { "delay", delay }, { "alias", alias }, { "rates", rates }, { "safe", safe }, { "leveler", leveler }, { "gate", gate }, { "plugin", plugin }, { "panel", panel }, { "heard", heardTime }, { "wave", waves }, { "fuzz", fuzzShape }, { "filter", filterTest }, { "swell", swellClick } };
    for (auto& [name, test] : tests) if (only.empty() || only == name) test();
    std::printf ("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
