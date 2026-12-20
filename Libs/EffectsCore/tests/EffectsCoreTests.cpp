// EffectsCore's own tests: the building blocks, then every effect (clean output, what it should do). Apps test the
// effects again in their own use (Wuv's WuvTests: presets, chains, the voice recipes).
#include "EffectsCore/EffectsCore.h"
#include "EffectsCore/Filters.h"
#include <functional>
#include <cstdio>
#include <cstring>
#include <random>
#include <complex>
#include <cstdlib>
#include <new>
#include <tuple>

// Allocations are counted while `counting` is on: the channel-strip effects (and the effects 1.7.0 fixed) must not
// allocate while the sound plays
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

using namespace fx;
static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
#define CHECK_NEAR(a, b, tol) do { ++checks; const double va = (a), vb = (b); if (std::abs (va - vb) > (tol)) { ++failed; std::printf ("FAILED line %d: %s = %g, expected %g\n", __LINE__, #a, va, vb); } } while (0)

static Buffer sine (int channels, int n, double freq, double rate, float amp)
{
    Buffer b (channels, n);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < n; ++i) b.setSampleAt (c, i, amp * (float) std::sin (2.0 * pi * freq * i / rate));
    return b;
}
static double rmsDb (const Buffer& b, int c, int from, int to)
{
    double s = 0;
    for (int i = from; i < to; ++i) s += (double) b.sampleAt (c, i) * b.sampleAt (c, i);
    return 10.0 * std::log10 (s / std::max (1, to - from) + 1e-30);
}
static bool finite (const Buffer& b)
{
    for (int c = 0; c < b.numChannels(); ++c)
        for (int i = 0; i < b.numFrames(); ++i) if (! std::isfinite (b.sampleAt (c, i))) return false;
    return true;
}

int main()
{
    const double rate = 48000.0;
    // Buffer: owning copies, referring views
    {
        Buffer a (2, 100);
        a.setSampleAt (1, 50, 0.5f);
        Buffer view (a.channelPointers(), 2, 40, 20);
        CHECK (view.sampleAt (1, 10) == 0.5f && view.numFrames() == 20);
        view.setSampleAt (0, 0, 0.25f);
        CHECK (a.sampleAt (0, 40) == 0.25f);
        Buffer copy (view);
        copy.setSampleAt (0, 0, 1.0f);
        CHECK (a.sampleAt (0, 40) == 0.25f && copy.owns());
        a.resize (2, 60, true);
        CHECK (a.sampleAt (1, 50) == 0.5f && a.numFrames() == 60);
    }
    // FFT: round trip, a bin where the sine is
    {
        RealFFT fft (11);
        std::vector<float> d (4096, 0.0f), orig (2048);
        std::mt19937 rng (1);
        std::uniform_real_distribution<float> u (-1, 1);
        for (int i = 0; i < 2048; ++i) d[(size_t) i] = orig[(size_t) i] = u (rng);
        fft.forward (d.data());
        fft.inverse (d.data());
        float worst = 0;
        for (int i = 0; i < 2048; ++i) worst = std::max (worst, std::abs (d[(size_t) i] - orig[(size_t) i]));
        CHECK (worst < 1e-5f);
        std::fill (d.begin(), d.end(), 0.0f);
        for (int i = 0; i < 2048; ++i) d[(size_t) i] = (float) std::cos (2.0 * pi * 64 * i / 2048);
        fft.forward (d.data());
        CHECK_NEAR (d[2 * 64], 1024.0, 0.01);   // unscaled: N / 2 for a full-scale cosine
        CHECK_NEAR (d[2 * 63], 0.0, 0.01);
    }
    // biquads: -3 dB at the corner (Q 0.707), peaks and shelves where asked
    {
        CHECK_NEAR (gainToDb ((float) Biquad::highPass (rate, 100, 1 / std::sqrt (2.0)).magnitudeAt (100, rate)), -3.01, 0.02);
        CHECK_NEAR (gainToDb ((float) Biquad::lowPass (rate, 5000, 1 / std::sqrt (2.0)).magnitudeAt (5000, rate)), -3.01, 0.02);
        CHECK_NEAR (gainToDb ((float) Biquad::peak (rate, 1000, 1, dbToGain (6)).magnitudeAt (1000, rate)), 6.0, 0.01);
        CHECK_NEAR (gainToDb ((float) Biquad::lowShelf (rate, 100, 0.707, dbToGain (-6)).magnitudeAt (20, rate)), -6.0, 0.2);
        CHECK_NEAR (gainToDb ((float) Biquad::highShelf (rate, 8000, 0.707, dbToGain (4)).magnitudeAt (20000, rate)), 4.0, 0.3);
        CHECK (Biquad::notch (rate, 50, 30).magnitudeAt (50, rate) < 1e-3);
        CHECK_NEAR (Biquad::bandPass (rate, 1000, 1).magnitudeAt (1000, rate), 1.0, 1e-6);
    }
    // every effect: creates, renders noise cleanly, keeps the length (with no tail)
    {
        Buffer noise (2, 48000);
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> u (-0.3f, 0.3f);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 48000; ++i) noise.setSampleAt (c, i, u (rng));
        int made = 0;
        for (const auto& info : builtInEffects())
        {
            auto e = createEffect (info.name);
            CHECK (e != nullptr);
            if (e == nullptr) continue;
            ++made;
            const auto out = renderEffect (*e, noise, rate, false);
            if (! finite (out) || out.numFrames() != 48000)
                std::printf ("  %s: %d samples, finite %d\n", info.name.c_str(), out.numFrames(), (int) finite (out));
            CHECK (finite (out) && out.numFrames() == 48000);
            CHECK (! e->summary().empty() || e->params().empty());
        }
        CHECK (made == (int) builtInEffects().size() && made == 37);
        CHECK (createEffect ("No Such Effect") == nullptr);
    }
    // high-pass at 80 Hz (24 dB/oct): 30 Hz down a lot, 1 kHz untouched
    {
        auto hp = createEffect ("High-pass");
        const auto low = renderEffect (*hp, sine (1, 48000, 30, rate, 0.5f), rate, false);
        const auto high = renderEffect (*hp, sine (1, 48000, 1000, rate, 0.5f), rate, false);
        CHECK (rmsDb (low, 0, 24000, 48000) - rmsDb (sine (1, 48000, 30, rate, 0.5f), 0, 24000, 48000) < -15.0);
        CHECK_NEAR (rmsDb (high, 0, 24000, 48000), rmsDb (sine (1, 48000, 1000, rate, 0.5f), 0, 24000, 48000), 0.05);
    }
    // compressor: a loud tone comes down by about (level - threshold) * (1 - 1/ratio); a quiet one passes
    {
        auto comp = createEffect ("Compressor");   // -18 dB, 4:1
        const auto loud = renderEffect (*comp, sine (1, 48000, 440, rate, 0.5f), rate, false);   // peaks -6 dB
        const double reduction = rmsDb (loud, 0, 24000, 48000) - rmsDb (sine (1, 48000, 440, rate, 0.5f), 0, 24000, 48000);
        CHECK (reduction < -5.0 && reduction > -10.0);
        const auto quiet = renderEffect (*comp, sine (1, 48000, 440, rate, 0.01f), rate, false);
        CHECK_NEAR (rmsDb (quiet, 0, 24000, 48000), rmsDb (sine (1, 48000, 440, rate, 0.01f), 0, 24000, 48000), 0.01);
    }
    // limiter: nothing over the ceiling (-1 dB)
    {
        auto lim = createEffect ("Limiter");
        lim->set (0, 12.0f);
        const auto out = renderEffect (*lim, sine (2, 48000, 220, rate, 0.9f), rate, false);
        CHECK (out.peak (0, 0, 48000) <= dbToGain (-1.0f) + 1e-5f);
    }
    // noise gate: a tone under the threshold is turned well down
    {
        auto gate = createEffect ("Noise Gate");   // -50 dB
        const auto out = renderEffect (*gate, sine (1, 48000, 440, rate, 0.001f), rate, false);   // -60 dB
        CHECK (rmsDb (out, 0, 24000, 48000) < rmsDb (sine (1, 48000, 440, rate, 0.001f), 0, 24000, 48000) - 30.0);
    }
    // echo: the input comes back after Time
    {
        auto delay = createEffect ("Delay / Echo");   // 350 ms
        Buffer click (1, 48000);
        click.setSampleAt (0, 0, 1.0f);
        const auto out = renderEffect (*delay, click, rate, false);
        CHECK_NEAR (out.sampleAt (0, 16800), 0.3, 1e-4);   // 350 ms, mix 30 %
    }
    // reverb: a tail after the input ends
    {
        auto reverb = createEffect ("Reverb");
        Buffer click (2, 4800);
        click.setSampleAt (0, 0, 1.0f);
        click.setSampleAt (1, 0, 1.0f);
        const auto out = renderEffect (*reverb, click, rate, true);
        CHECK (out.numFrames() > 4800 && out.peak (0, 4800, out.numFrames() - 4800) > 1e-4f);
    }
    // chorus, flanger, phaser: change the sound, stay in range
    for (const char* name : { "Chorus", "Flanger", "Phaser" })
    {
        auto e = createEffect (name);
        const auto in = sine (2, 48000, 440, rate, 0.5f);
        const auto out = renderEffect (*e, in, rate, false);
        double diff = 0;
        for (int i = 0; i < 48000; ++i) diff += std::abs (out.sampleAt (0, i) - in.sampleAt (0, i));
        CHECK (diff > 100.0 && out.peak (0, 0, 48000) < 1.5f);
    }
    // pitch shift: +12 semitones doubles a tone's frequency (zero crossings), same length
    {
        auto ps = createEffect ("Pitch Shift");
        ps->set (0, 12.0f);
        const auto out = renderEffect (*ps, sine (1, 48000, 220, rate, 0.5f), rate, false);
        int crossings = 0;
        for (int i = 12001; i < 36000; ++i) if ((out.sampleAt (0, i - 1) < 0) != (out.sampleAt (0, i) < 0)) ++crossings;
        CHECK (out.numFrames() == 48000);
        CHECK_NEAR (crossings / 2.0 / 0.5, 440.0, 10.0);
    }
    // noise reduction at 0 dB reduction gives the input back exactly (it is lined up for its delay)
    {
        auto nr = createEffect ("Noise Reduction");
        nr->set (0, 0.0f);
        const auto in = sine (1, 48000, 440, rate, 0.3f);
        const auto out = renderEffect (*nr, in, rate, false);
        float worst = 0;
        for (int i = 4096; i < 44000; ++i) worst = std::max (worst, std::abs (out.sampleAt (0, i) - in.sampleAt (0, i)));
        CHECK (worst < 1e-4f);
        CHECK (noiseProfileOf (*nr) == nullptr && setNoiseProfile (*nr, captureNoiseProfile (in, rate, -1, true)) && noiseProfileOf (*nr) != nullptr);
    }
    // click removal: a click in a tone is rebuilt
    {
        auto in = sine (1, 48000, 440, rate, 0.3f);
        const float before = in.sampleAt (0, 20000);
        in.setSampleAt (0, 20000, 0.95f);
        auto cr = createEffect ("Click Removal");
        const auto out = renderEffect (*cr, in, rate, false);
        CHECK_NEAR (out.sampleAt (0, 20000), before, 0.05);
    }
    // the other apps' effects (1.1.0)
    {
        const auto stereo = sine (2, 48000, 440, rate, 0.5f);
        auto width = createEffect ("Stereo Width");
        width->set (0, 0.0f);
        Buffer noisy = stereo;
        for (int i = 0; i < 48000; ++i) noisy.setSampleAt (1, i, 0.2f * (float) std::sin (2.0 * pi * 300.0 * i / rate));
        const auto mono = renderEffect (*width, noisy, rate, false);
        float apart = 0;
        for (int i = 0; i < 48000; ++i) apart = std::max (apart, std::abs (mono.sampleAt (0, i) - mono.sampleAt (1, i)));
        CHECK (apart < 1e-6f);                                                     // width 0: mono
        auto drive = createEffect ("Guitar Drive");
        drive->set (0, 0.0f);
        const auto untouched = renderEffect (*drive, stereo, rate, false);
        CHECK (untouched.sampleAt (0, 1234) == stereo.sampleAt (0, 1234));        // amount 0: bit for bit
        auto lim = createEffect ("Look-ahead Limiter");
        auto loud = sine (2, 48000, 220, rate, 1.5f);
        const auto limited = renderEffect (*lim, loud, rate, false);
        CHECK (limited.numFrames() == 48000 && limited.peak (0, 0, 48000) <= dbToGain (-1.0f) + 1e-5f);
        CHECK_NEAR (limited.sampleAt (0, 30000) / loud.sampleAt (0, 30000), dbToGain (-1.0f) / 1.5f, 0.02);   // lined up (no delay)
        {   // 1.4.0: a ceiling down to -60 dB, and the deepest gain since last asked
            auto deep = createEffect ("Look-ahead Limiter");
            deep->set (0, -45.0f);
            CHECK (deep->get (0) == -45.0f);
            deep->prepare (rate, 2, 48000);
            CHECK (deep->takeLowestGain() == 1.0f);
            auto quiet = sine (2, 4800, 220, rate, 0.001f);   // under -45 dB (-60): untouched
            deep->process (quiet);
            CHECK (deep->takeLowestGain() == 1.0f);
            auto hot = sine (2, 48000, 220, rate, 0.5f);
            deep->process (hot);
            CHECK (hot.peak (0, 4800, 43200) <= dbToGain (-45.0f) * 1.0001f);
            CHECK_NEAR (deep->takeLowestGain(), dbToGain (-45.0f) / 0.5f, 0.002);
            CHECK (deep->takeLowestGain() == 1.0f);           // asked again with nothing played since: a fresh count
            CHECK (createEffect ("Plate Reverb")->takeLowestGain() == 1.0f);
        }
        auto comp = createEffect ("Bass Compressor");
        comp->set (0, 0.0f);
        CHECK (renderEffect (*comp, stereo, rate, false).sampleAt (1, 777) == stereo.sampleAt (1, 777));   // 0 dB: off
        auto ladder = createEffect ("Ladder Filter");
        ladder->set (0, 300.0f);
        const auto dark = renderEffect (*ladder, sine (1, 48000, 5000, rate, 0.3f), rate, false);
        CHECK (rmsDb (dark, 0, 24000, 48000) < rmsDb (sine (1, 48000, 5000, rate, 0.3f), 0, 24000, 48000) - 40.0);
        CHECK (ladder->magnitudeAt (5000, rate) < 0.01 && ladder->magnitudeAt (50, rate) > 0.5);
        auto eq = createEffect ("Bass EQ");
        eq->set (3, 6.0f);
        CHECK_NEAR (gainToDb ((float) eq->magnitudeAt (800, rate)), 6.0, 0.01);
        for (const char* name : { "Hall Reverb", "Plate Reverb", "Ping-Pong Delay", "Guitar Delay" })
        {
            auto e = createEffect (name);
            Buffer click (2, 4800);
            click.setSampleAt (0, 0, 1.0f);
            const auto out = renderEffect (*e, click, rate, true);
            CHECK (out.numFrames() > 4800 && out.peak (0, 4800, out.numFrames() - 4800) + out.peak (1, 4800, out.numFrames() - 4800) > 1e-4f);
        }
        for (const char* name : { "Vintage Chorus", "Guitar Chorus", "Soft Drive", "State-Variable Filter" })
        {
            auto e = createEffect (name);
            const auto out = renderEffect (*e, stereo, rate, false);
            double diff = 0;
            for (int i = 0; i < 48000; ++i) diff += std::abs (out.sampleAt (0, i) - stereo.sampleAt (0, i));
            CHECK (diff > 10.0 && out.peak (0, 0, 48000) < 2.0f);
        }
    }
    // Mug Synth's output section (StereoBlocks.h, 1.5.0): the four effects built on it give exactly what they gave
    // before the blocks existed (an exact fingerprint of every output sample, recorded with 1.4.0).
    {
        Buffer in (2, 48000);
        for (int i = 0; i < 48000; ++i)
        {
            in.setSampleAt (0, i, 0.4f * (float) std::sin (2 * 3.14159265358979 * 220 * i / 48000.0) + (i % 9600 == 0 ? 0.5f : 0.0f));
            in.setSampleAt (1, i, 0.3f * (float) std::sin (2 * 3.14159265358979 * 331 * i / 48000.0));
        }
        auto fingerprint = [] (const Buffer& b)
        {
            unsigned long long h = 1469598103934665603ull;
            for (int c = 0; c < b.numChannels(); ++c)
                for (int i = 0; i < b.numFrames(); ++i)
                {
                    float v = b.sampleAt (c, i);
                    unsigned int bits;
                    std::memcpy (&bits, &v, 4);
                    h = (h ^ bits) * 1099511628211ull;
                }
            return h;
        };
        struct Case { const char* name; std::vector<std::pair<int, float>> set; unsigned long long ref; };
        const Case cases[] { { "Stereo Width", { { 0, 150.0f } }, 17313840671248548762ull },
                             { "Vintage Chorus", { { 0, 1.0f }, { 1, 1.0f } }, 15682652555517835067ull },
                             { "Vintage Chorus", { { 0, 0.0f } }, 11315782947407045293ull },
                             { "Ping-Pong Delay", { { 0, 333.0f }, { 1, 60.0f }, { 2, 40.0f } }, 14371239861478410582ull },
                             { "Hall Reverb", { { 0, 3.0f }, { 1, 50.0f }, { 2, 140.0f } }, 7720205830194320804ull } };
        for (const auto& k : cases)
        {
            auto e = createEffect (k.name);
            for (auto [i, v] : k.set) e->set (i, v);
            const auto h = fingerprint (renderEffect (*e, in, rate, false));
            if (h != k.ref) std::printf ("  %s: fingerprint %lluull\n", k.name, h);
            CHECK (h == k.ref);
        }
    }
    // Mug Synth's filters (Filters.h, 1.2.0): reference outputs, recorded when they matched Mug Synth 0.34 bit for bit.
    // A failure here means a filter's sound changed - and Mug's presets with it, once Mug uses these.
    {
        using namespace fx::filters;
        auto input = [] (int i) { const double t = i / 48000.0; return 0.6f * (float) std::sin (2 * 3.14159265358979 * 110 * t) + 0.2f * (float) std::sin (2 * 3.14159265358979 * 2750 * t); };
        auto cutoff = [] (int i) { return (float) (200.0 * std::pow (60.0, 0.5 + 0.5 * std::sin (2 * 3.14159265358979 * 0.7 * i / 48000.0))); };
        auto emphasis = [] (int i) { return (float) (0.5 + 0.45 * std::sin (2 * 3.14159265358979 * 0.23 * i / 48000.0)); };
        auto check = [] (const char* name, double sumRef, double lastRef, std::function<float (int)> f)
        {
            double sum = 0; float last = 0;
            for (int i = 0; i < 48000; ++i) { last = f (i); sum += std::abs (last); }
            const bool ok = std::abs (sum - sumRef) <= 1e-5 * sumRef && std::abs (last - lastRef) <= 1e-5;
            if (! ok) std::printf ("  %s: %.9g, %.9g (reference %.9g, %.9g)\n", name, sum, last, sumRef, lastRef);
            CHECK (ok);
        };
        { Ladder24 f; check ("Ladder24", 19530.0395, -0.358053237, [&] (int i) { return f.process (input (i) * 2, cutoff (i), 4 * emphasis (i), 48000.0); }); }
        { VintageLadder24 f (9); check ("VintageLadder24", 19729.2521, -0.648112416, [&] (int i) { return f.process (input (i) * 2, cutoff (i), 4 * emphasis (i), 48000.0); }); }
        { SynthLowPass12 f; check ("SynthLowPass12", 29176.6342, -0.217063293, [&] (int i) { return f.process (input (i) * 2, cutoff (i), emphasis (i), 48000.0); }); }
        { HighPass12 f; check ("HighPass12", 3136.59967, 0.0504749268, [&] (int i) { return f.process (input (i), HighPass12::coefficient (cutoff (i), 48000.0)); }); }
        { Crossover24 f; check ("Crossover24", 18714.9033, -0.477502555, [&] (int i) { float lo, hi; f.process (input (i), HighPass12::coefficient (250.0f, 48000.0), lo, hi); return lo - 2 * hi; }); }
        { Upsampler2x u; Downsampler2x d; check ("Up/Down2x", 27996.018, -0.111513861, [&] (int i) { float a, b; u.process (input (i), a, b); return d.process (a, b) + 0.5f * a; }); }
        // Vintage in Wuv's Ladder Filter: lined up (no delay) in offline renders
        auto ladder = createEffect ("Ladder Filter");
        ladder->set (0, 15000.0f);
        ladder->set (1, 0.0f);
        ladder->set (2, 2.0f);
        const auto tone = sine (1, 48000, 200, rate, 0.1f);
        const auto out = renderEffect (*ladder, tone, rate, false);
        CHECK (out.numFrames() == 48000);
        CHECK_NEAR (out.sampleAt (0, 30000), tone.sampleAt (0, 30000), 0.01);
    }
    // registry: an app's own effect
    {
        struct Mute : Effect
        {
            Mute() : Effect ("Test Mute", {}) {}
            void prepare (double, int, int) override {}
            void reset() override {}
            void process (Buffer& b) override { b.clear(); }
        };
        addEffectResolver ([] (const std::string& n) -> std::unique_ptr<Effect> { if (n == "Test Mute") return std::make_unique<Mute>(); return nullptr; });
        auto m = createEffect ("Test Mute");
        CHECK (m != nullptr && renderEffect (*m, sine (1, 100, 440, rate, 0.5f), rate, false).peak (0, 0, 100) == 0.0f);
    }
    // parameter text
    {
        auto comp = createEffect ("Compressor");
        CHECK (comp->valueText (0) == "-18.0 dB" && comp->valueText (1) == "4.0:1" && comp->paramIndex ("Makeup") == 4);
        auto geq = createEffect ("Graphic EQ");
        CHECK (geq->params()[0].name == "31.2" && geq->params()[1].name == "62.5" && geq->params()[2].name == "125" && geq->params()[5].name == "1k");
    }
    {   // 1.6.1 Noise Reduction on a whole file: the first moments are cleaned like the rest (it hears the start mirrored
        // before it, so it has settled by then; before, the first ~100 ms went through)
        const double rate = 48000.0;
        Buffer noisy (1, 48000);
        std::uint32_t seed = 7;
        for (int i = 0; i < 48000; ++i) { seed = seed * 1664525u + 1013904223u; noisy.setSampleAt (0, i, (float) (0.01 * ((seed >> 8) / 16777216.0 - 0.5))); }
        auto nr = createEffect ("Noise Reduction");
        const auto clean = renderEffect (*nr, noisy, rate, false);
        auto rmsDb = [&] (int from, int len) { double e = 0; for (int i = from; i < from + len; ++i) e += (double) clean.sampleAt (0, i) * clean.sampleAt (0, i); return 10 * std::log10 (e / len + 1e-20); };
        CHECK (clean.numFrames() == 48000);
        CHECK (rmsDb (0, 2400) <= rmsDb (20000, 9600) + 3.0);   // the first 50 ms: within 3 dB of the middle
    }
    {   // 1.6.0 Brickwall: never over its ceiling between the samples either, however hard it's pushed; no distortion
        const double rate = 48000.0;
        // an independent true-peak meter: 16 points per interval, a 64-tap windowed sinc (finer than Brickwall's own)
        auto truePeakDb = [] (const Buffer& b, int from)
        {
            double top = 0;
            for (int c = 0; c < b.numChannels(); ++c)
                for (int n = from + 32; n + 33 < b.numFrames(); ++n)
                    for (int f = 0; f < 16; ++f)
                    {
                        double v = 0;
                        for (int k = -31; k <= 32; ++k)
                        {
                            const double t = k - f / 16.0, w = 0.42 + 0.5 * std::cos (M_PI * t / 32) + 0.08 * std::cos (2 * M_PI * t / 32);
                            v += b.sampleAt (c, n + k) * (t == 0 ? 1.0 : std::sin (M_PI * t) / (M_PI * t)) * w;
                        }
                        top = std::max (top, std::abs (v));
                    }
            return 20 * std::log10 (top + 1e-12);
        };
        // distortion: what's left of the output once a smooth gain (2 ms steps, joined linearly) explains it, in dB
        auto distortionDb = [] (const Buffer& in, const Buffer& out, int from)
        {
            const int g = 96;
            std::vector<double> gains;
            for (int p = from; p + g <= in.numFrames(); p += g)
            {
                double xy = 0, xx = 0;
                for (int k = p; k < p + g; ++k) { xy += (double) in.sampleAt (0, k) * out.sampleAt (0, k); xx += (double) in.sampleAt (0, k) * in.sampleAt (0, k); }
                gains.push_back (xx > 1e-12 ? xy / xx : 0.0);
            }
            double res = 0, tot = 0;
            for (size_t k = 0; k + 1 < gains.size(); ++k)
                for (int j = 0; j < g; ++j)
                {
                    const int i = from + (int) k * g + g / 2 + j;
                    const double t = (double) j / g, gg = gains[k] * (1 - t) + gains[k + 1] * t, e = out.sampleAt (0, i) - gg * in.sampleAt (0, i);
                    res += e * e; tot += (double) out.sampleAt (0, i) * out.sampleAt (0, i);
                }
            return 10 * std::log10 (res / (tot + 1e-20) + 1e-20);
        };
        auto brickwall = [&] (const Buffer& in, float gainDb, float ceilingDb)
        {
            auto bw = createEffect ("Brickwall");
            bw->set (0, gainDb); bw->set (1, ceilingDb);
            return renderEffect (*bw, in, rate, false);
        };
        const int n = 96000;
        Buffer torture[6] = { Buffer (1, n), Buffer (1, n), Buffer (1, n), Buffer (1, n), Buffer (1, n), Buffer (2, n) };
        std::uint32_t seed = 1;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            torture[0].setSampleAt (0, i, (float) (0.9 * std::sin (2 * M_PI * 997 * t)));                    // a sine, pushed 20 dB
            torture[1].setSampleAt (0, i, (float) (0.9 * std::sin (2 * M_PI * 12000 * t + M_PI / 4)));        // samples 3 dB under its crest
            torture[2].setSampleAt (0, i, (i / 240) % 2 == 0 ? 0.9f : -0.9f);                                 // a square wave
            torture[3].setSampleAt (0, i, i % 4800 == 100 ? 1.0f : 0.0f);                                      // lone clicks
            seed = seed * 1664525u + 1013904223u;
            torture[4].setSampleAt (0, i, (float) ((seed >> 8) / 16777216.0 - 0.5));                          // noise
            torture[5].setSampleAt (0, i, (float) (0.05 * std::sin (2 * M_PI * 440 * t)));                    // stereo: a quiet left,
            torture[5].setSampleAt (1, i, (float) (0.95 * std::sin (2 * M_PI * 300 * t)));                    // a loud right
        }
        int which = 0;
        for (const auto& t : torture)
        {
            for (float ceiling : { -1.0f, -6.0f })
            {
                const auto out = brickwall (t, 24.0f, ceiling);
                CHECK (out.numFrames() == t.numFrames());
                const double tp = truePeakDb (out, 0);
                CHECK (tp <= ceiling + 0.1);
                if (tp > ceiling + 0.1) std::printf ("  Brickwall torture %d, ceiling %.0f: true peak %.2f dBTP\n", which, ceiling, tp);
            }
            ++which;
        }
        {   // the linked channels: both turned down alike (the quiet left keeps its place in the picture)
            const auto out = brickwall (torture[5], 12.0f, -1.0f);
            CHECK_NEAR (out.sampleAt (0, 70000) / torture[5].sampleAt (0, 70000), out.sampleAt (1, 70000) / torture[5].sampleAt (1, 70000), 0.01);
        }
        {   // under the ceiling: the sound comes out bit for bit, lined up (no delay)
            Buffer quiet = torture[0];
            quiet.multiply (0.3f);
            const auto out = brickwall (quiet, 0.0f, -1.0f);
            bool same = true;
            for (int i = 0; i < n; ++i) same = same && out.sampleAt (0, i) == quiet.sampleAt (0, i);
            CHECK (same);
        }
        {   // a voice-like sound (110 Hz with harmonics, syllables every 0.25 s) limited by about 10 and 20 dB: clean
            Buffer voice (1, n);
            for (int i = 0; i < n; ++i)
            {
                const double t = i / rate, env = 0.2 + 0.8 * std::pow (std::sin (M_PI * t * 4), 2);
                double v = 0;
                for (int k = 1; k <= 20; ++k) v += std::sin (2 * M_PI * 110 * k * t + k) / k;
                voice.setSampleAt (0, i, (float) (0.25 * env * v));
            }
            for (auto [push, worst] : { std::pair<float, double> { 10.0f, -45.0 }, std::pair<float, double> { 20.0f, -40.0 } })
            {
                const float top = voice.peak (0, 0, n);
                auto bw = createEffect ("Brickwall");
                bw->set (0, push); bw->set (1, 20 * std::log10 (top));   // ceiling at the peak: `push` dB of limiting
                Buffer pushed = voice;
                pushed.multiply (dbToGain (push));
                const auto out = renderEffect (*bw, voice, rate, false);
                const double d = distortionDb (pushed, out, 4800);
                CHECK (d <= worst);
                if (d > worst) std::printf ("  Brickwall at %.0f dB: distortion %.1f dB\n", push, d);
            }
        }
        CHECK (createEffect ("Brickwall")->params().size() == 6);
    }
    // ------------------------------------------------------------------------------------------------ 1.7.0
    // the effects 1.7.0 changed inside (no allocation while playing; Brickwall's shortcut) sound exactly as in 1.6.1:
    // fingerprints of their output, settings moved halfway (recorded with 1.6.1)
    {
        const int n = 48000 * 3;
        Buffer src (2, n);
        std::mt19937 rng (7);
        std::normal_distribution<float> g (0, 0.15f);
        for (int i = 0; i < n; ++i)
        {
            const float env = (i / 4800) % 3 == 0 ? 2.5f : 0.4f;
            for (int c = 0; c < 2; ++c) src.setSampleAt (c, i, env * (0.3f * (float) std::sin (2 * pi * 110 * i / rate + c) + g (rng)));
        }
        const std::pair<const char*, std::uint64_t> kept[] {
            { "Compressor", 0x99db092582f894dfull }, { "Brickwall", 0x21cd31bb1040f4edull }, { "Parametric EQ", 0xf966ab989c08d348ull },
            { "Graphic EQ", 0xbeaab496cd478011ull }, { "High-pass", 0x648cbf262a7be8e5ull }, { "Low-pass", 0xd4f222af64a2d0d4ull },
            { "Band-pass", 0x5dad14c15e2ea431ull }, { "Notch / Hum Remover", 0xe076d88342470e9dull } };
        for (const auto& [name, expected] : kept)
        {
            auto e = createEffect (name);
            e->prepare (rate, 2, 1024);
            e->reset();
            Buffer b (src);
            int pos = 0, k = 0;
            const int sizes[] = { 1, 17, 512, 1024, 333, 64 };
            while (pos < n)
            {
                const int len = std::min (sizes[k++ % 6], n - pos);
                if (pos >= n / 2 && pos - len < n / 2)
                    for (int p = 0; p < (int) e->params().size(); ++p)
                    {
                        const auto& sp = e->params()[(size_t) p];
                        if (sp.choices.empty()) e->set (p, sp.def + 0.3f * (sp.max - sp.def));
                    }
                Buffer view (b.channelPointers(), 2, pos, len);
                e->process (view);
                pos += len;
            }
            std::uint64_t h = 1469598103934665603ull;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) { float v = b.sampleAt (c, i); std::uint32_t u; std::memcpy (&u, &v, 4); h = (h ^ u) * 1099511628211ull; }
            CHECK (h == expected);
            if (h != expected) std::printf ("  %s: fingerprint %016llx\n", name, (unsigned long long) h);
        }
    }
    // 1.11.0 moved the matched design out of ChannelStrip.cpp (into src/Matched.h, shared with Resonance EQ): the
    // channel strip sounds exactly as before (fingerprints recorded with 1.10.0, settings moving mid-way)
    {
        const int n = 48000 * 2;
        Buffer src (2, n);
        std::mt19937 rng (11);
        std::normal_distribution<float> g (0, 0.2f);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c) src.setSampleAt (c, i, 0.3f * (float) std::sin (2 * pi * 82.4 * i / rate + c) + g (rng));
        struct Case { const char* name; std::vector<std::pair<const char*, float>> before, after; std::uint64_t ref; };
        const Case cases[] {
            { "Channel EQ", { { "HPF", 1 }, { "HPF type", 3 }, { "LPF", 1 }, { "Low", 4 }, { "Low-mid", -6 }, { "High-mid", 5 }, { "High", -3 }, { "High shape", 1 } },
                            { { "HPF frequency", 140 }, { "Low shape", 1 }, { "Low-mid frequency", 900 }, { "Low-mid Q", 4 }, { "High", 6 }, { "Q style", 1 } }, 0xfcee90a3c37a76dbull },
            { "Channel Compressor", { { "Threshold", -30 } }, { { "Threshold", -20 } }, 0x1940341953b6c7d4ull },
            { "Channel Gate", { { "Threshold", -20 } }, { { "Threshold", -12 } }, 0xec686956d9b77047ull },
            { "Console Drive", {}, { { "Drive", 60 } }, 0x6f5dfabb07a1f9c2ull } };
        for (const auto& k : cases)
        {
            auto e = createEffect (k.name);
            for (const auto& [p, v] : k.before) if (e->paramIndex (p) >= 0) e->set (e->paramIndex (p), v);
            e->prepare (rate, 2, 512);
            Buffer b (src);
            for (int pos = 0; pos < n; pos += 300)
            {
                if (pos == 48000) for (const auto& [p, v] : k.after) if (e->paramIndex (p) >= 0) e->set (e->paramIndex (p), v);
                Buffer view (b.channelPointers(), 2, pos, std::min (300, n - pos));
                e->process (view);
            }
            std::uint64_t h = 1469598103934665603ull;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) { float v = b.sampleAt (c, i); std::uint32_t u; std::memcpy (&u, &v, 4); h = (h ^ u) * 1099511628211ull; }
            CHECK (h == k.ref);
            if (h != k.ref) std::printf ("  %s: fingerprint 0x%016llxull\n", k.name, (unsigned long long) h);
        }
    }
    // the channel strip: five effects, found by name, not in the apps' menus
    {
        CHECK (channelStripEffects().size() == 6);
        for (const auto& info : channelStripEffects()) CHECK (createEffect (info.name) != nullptr);
        CHECK (builtInEffects().size() == 37);
    }
    auto runBlocks = [] (Effect& e, Buffer& b, int block)
    {
        for (int p = 0; p < b.numFrames(); p += block)
        {
            Buffer v (b.channelPointers(), b.numChannels(), p, std::min (block, b.numFrames() - p));
            e.process (v);
        }
    };
    auto peakDb = [] (const Buffer& b, int from)
    {
        float p = 0;
        for (int c = 0; c < b.numChannels(); ++c) p = std::max (p, b.peak (c, from, b.numFrames() - from));
        return 20.0 * std::log10 (p + 1e-30);
    };
    // Channel EQ: bells and shelves follow the analog curve up to 20 kHz even at 44.1 kHz (matched sections; the
    // cookbook's are off by ~9 dB at the top); flat is bit-transparent; the pass filters measure as drawn
    {
        const double r = 44100;
        auto eq = createEffect ("Channel EQ");
        auto* bands = dynamic_cast<BandView*> (eq.get());
        CHECK (bands != nullptr && bands->bandCount() == 6);
        double worst = 0;
        for (int style = 0; style < 3; ++style)   // 0 bells (constant Q), 1 low shelf, 2 high shelf
            for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 16000.0 })
                for (double gdb : { -18.0, -6.0, 6.0, 18.0 })
                    for (double q : { 0.5, 1.0, 3.0 })
                    {
                        if ((style == 1 && f > 800) || (style == 2 && f < 1000) || (style == 0 && f < 400)) continue;
                        eq->resetParams();
                        eq->set (eq->paramIndex ("Q style"), 1);
                        const char* g = style == 0 ? "High-mid" : style == 1 ? "Low" : "High";
                        eq->set (eq->paramIndex (g), (float) gdb);
                        eq->set (eq->paramIndex (std::string (g) + " frequency"), (float) f);
                        eq->set (eq->paramIndex (std::string (g) + " Q"), (float) std::min (q, style == 0 ? 8.0 : 2.0));
                        const double qq = std::min (q, style == 0 ? 8.0 : 2.0), A = std::sqrt (std::pow (10, gdb / 20)), rr = std::sqrt (A) / qq;
                        for (double x = 20; x < 20000; x *= 1.05)
                        {
                            const std::complex<double> s (0, x / f);
                            const auto h = style == 0 ? (s * s + s * (A / qq) + 1.0) / (s * s + s / (A * qq) + 1.0)
                                         : style == 1 ? A * (s * s + rr * s + A) / (A * s * s + rr * s + 1.0)
                                                      : A * (A * s * s + rr * s + 1.0) / (s * s + rr * s + A);
                            const int band = style == 0 ? 3 : style == 1 ? 1 : 4;
                            worst = std::max (worst, std::abs (20 * std::log10 (bands->bandMagnitudeAt (band, x, r)) - 20 * std::log10 (std::abs (h))));
                        }
                    }
        CHECK (worst < 1.6);
        if (worst >= 1.6) std::printf ("  Channel EQ: %.2f dB from the analog curves\n", worst);
        // the drawn curve is what it does: a 6 dB bell at 3 kHz measured with a tone
        auto bell = createEffect ("Channel EQ");
        bell->set (bell->paramIndex ("High-mid"), 6);
        bell->set (bell->paramIndex ("High-mid frequency"), 3000);
        bell->prepare (r, 1, 256);
        Buffer t = sine (1, 22050, 3000, r, 0.25f);
        runBlocks (*bell, t, 256);
        CHECK_NEAR (peakDb (t, 11000) + 12.04, 20 * std::log10 (bell->magnitudeAt (3000, r)), 0.05);
        // flat: the sound untouched, bit for bit
        auto flat = createEffect ("Channel EQ");
        flat->prepare (r, 2, 256);
        Buffer a = sine (2, 8000, 440, r, 0.5f), b = a;
        runBlocks (*flat, b, 100);
        bool same = true;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 8000; ++i) same = same && a.sampleAt (c, i) == b.sampleAt (c, i);
        CHECK (same);
        // every high-pass and low-pass type: a tone an octave out measures as drawn; the passband stays; latency
        for (int type = 0; type < 9; ++type)
            for (int high = 0; high < 2; ++high)
            {
                auto e = createEffect ("Channel EQ");
                e->set (high ? 0 : 4, 1);
                e->set (high ? 1 : 5, high ? 200.0f : 5000.0f);
                e->set (high ? 2 : 6, (float) type);
                const double out = high ? 100 : 10000, in = high ? 2000 : 500;
                e->prepare (r, 1, 256);
                Buffer stop = sine (1, 44100, out, r, 0.25f), pass = sine (1, 44100, in, r, 0.25f);
                runBlocks (*e, stop, 256);
                e->reset();
                runBlocks (*e, pass, 256);
                CHECK_NEAR (peakDb (stop, 22050) + 12.04, 20 * std::log10 (e->magnitudeAt (out, r)), 0.6);
                CHECK (std::abs (peakDb (pass, 22050) + 12.04) < 0.25);
                CHECK (e->latencySamples() == (type == 8 ? 31 : 0));
            }
        // a clean high-pass is -3 dB at its frequency
        auto hp = createEffect ("Channel EQ");
        hp->set (0, 1); hp->set (1, 120); hp->set (2, 3);
        CHECK_NEAR (20 * std::log10 (hp->magnitudeAt (120, rate)), -3.01, 0.05);
    }
    // 1.11.0 Resonance EQ: a band cuts (or boosts) exactly what it is set to at its frequency (Q 40 at 30 Hz too, at 96 kHz), and
    // leaves the rest alone; the drawn curve is what it does; all off is bit-transparent; a dynamic band cuts a tone
    // that stands out and leaves an evenly spread sound alone; Listen plays the band alone
    {
        using namespace resonance;
        auto bandAt = [] (Effect& e, int k, float hz, float cutDb, float qv, bool dynamic)
        {
            e.set (bandParam (k, on), 1);
            e.set (bandParam (k, frequency), hz);
            e.set (bandParam (k, cut), cutDb);
            e.set (bandParam (k, q), qv);
            e.set (bandParam (k, mode), dynamic ? 1.0f : 0.0f);
        };
        CHECK (resonanceEffects().size() == 2 && createEffect ("Resonance EQ") != nullptr);   // (1.12.0: and Pop Guard)
        CHECK (createEffect ("Resonance EQ")->params().size() == (size_t) count);
        CHECK (builtInEffects().size() == 37);   // (not in the apps' menus)
        for (const double r : { 44100.0, 96000.0 })
            for (const auto& [hz, qv, cutDb] : { std::tuple { 30.0f, 40.0f, -12.0f }, std::tuple { 250.0f, 10.0f, -6.0f },
                                                 std::tuple { 3150.0f, 20.0f, -18.0f }, std::tuple { 16000.0f, 8.0f, -9.0f },
                                                 std::tuple { 630.0f, 12.0f, 6.0f }, std::tuple { 60.0f, 30.0f, 18.0f } })   // (boosts too)
            {
                auto e = createEffect ("Resonance EQ");
                bandAt (*e, 2, hz, cutDb, qv, false);
                CHECK_NEAR (20 * std::log10 (e->magnitudeAt (hz, r)), cutDb, 0.01);
                if (hz * 4 < r * 0.45) CHECK (std::abs (20 * std::log10 (e->magnitudeAt (hz * 4, r))) < 0.2);
                CHECK (std::abs (20 * std::log10 (e->magnitudeAt (hz / 4, r))) < 0.2);
                e->prepare (r, 1, 512);
                const int len = (int) r * (hz < 100 ? 8 : 2);   // (Q 40 at 30 Hz takes ~0.4 s to settle)
                Buffer t = sine (1, len, hz, r, 0.25f);
                runBlocks (*e, t, 512);
                CHECK_NEAR (rmsDb (t, 0, len / 2, len) + 15.05, cutDb, 0.05);   // (RMS: peaks can miss the crest)
                Buffer far = sine (1, len, hz < 1000 ? hz * 6 : hz / 6, r, 0.25f);
                e->reset();
                runBlocks (*e, far, 512);
                CHECK (std::abs (rmsDb (far, 0, len / 2, len) + 15.05) < 0.15);
            }
        // all bands off: the sound untouched, bit for bit
        {
            auto e = createEffect ("Resonance EQ");
            e->prepare (rate, 2, 256);
            Buffer a = sine (2, 8000, 440, rate, 0.5f), b = a;
            runBlocks (*e, b, 100);
            bool same = true;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 8000; ++i) same = same && a.sampleAt (c, i) == b.sampleAt (c, i);
            CHECK (same);
        }
        // dynamic: white noise alone stays (nearly) uncut; with a tone at the band standing out, the band cuts it
        {
            std::mt19937 rng (21);
            std::normal_distribution<float> g (0, 0.1f);
            const int len = 48000 * 3;
            Buffer noise (2, len), toned (2, len);
            for (int i = 0; i < len; ++i)
            {
                const float t = 0.3f * (float) std::sin (2 * pi * 700.0 * i / rate);
                for (int c = 0; c < 2; ++c) { const float v = g (rng); noise.setSampleAt (c, i, v); toned.setSampleAt (c, i, v + t); }
            }
            auto e = createEffect ("Resonance EQ");
            bandAt (*e, 0, 700, -12, 12, true);
            auto* view = dynamic_cast<ResonanceView*> (e.get());
            CHECK (view != nullptr && dynamic_cast<BandView*> (e.get()) != nullptr);
            e->prepare (rate, 2, 512);
            runBlocks (*e, noise, 512);
            CHECK (view->cutNowDb (0) > -1.0f);
            CHECK (std::abs (view->standOutDb (0)) < 3.0f);
            e->reset();
            runBlocks (*e, toned, 512);
            CHECK (view->cutNowDb (0) < -11.5f);
            CHECK (view->standOutDb (0) > 12.0f);
            CHECK_NEAR (20 * std::log10 (view->liveMagnitudeAt (700, rate)), view->cutNowDb (0), 0.05);
        }
        // (1.11.2, the owner: "after CLEAR the graph's line still shows the bands lowered") what a band cuts now follows
        // the settings with no sound running (a host stops calling process() while stopped): Static at its whole cut
        // or boost, off nothing, a Dynamic one never past its whole cut; bands 9-12 are drawn too (they were not)
        {
            auto e = createEffect ("Resonance EQ");
            auto* view = dynamic_cast<ResonanceView*> (e.get());
            e->prepare (rate, 1, 512);
            bandAt (*e, 0, 700, -12, 8, true);   // (Dynamic: it cuts when its frequency stands out)
            Buffer b = sine (1, 48000, 700, rate, 0.25f);
            runBlocks (*e, b, 512);
            CHECK (view->cutNowDb (0) < -6.0f);
            bandAt (*e, 0, 700, -4, 8, true);    // (no sound since: never past its whole cut)
            CHECK_NEAR (view->cutNowDb (0), -4.0f, 0.01);
            e->set (bandParam (0, BandParam::on), 0);   // (CLEAR: off, with no sound since)
            CHECK (view->cutNowDb (0) == 0.0f && std::abs (view->liveMagnitudeAt (700, rate) - 1.0) < 1.0e-9);
            bandAt (*e, 10, 3000, 6, 4, false);  // band 11, Static, a boost
            CHECK_NEAR (view->cutNowDb (10), 6.0f, 0.01);
            CHECK_NEAR (20 * std::log10 (view->liveMagnitudeAt (3000, rate)), 6.0, 0.05);
            CHECK_NEAR (20 * std::log10 (e->magnitudeAt (3000, rate)), 6.0, 0.05);
        }
        // Listen: the band alone - its own frequency passes, two octaves away is far down
        {
            auto e = createEffect ("Resonance EQ");
            bandAt (*e, 4, 1000, -6, 10, false);
            e->set (listen, 5);
            e->prepare (rate, 1, 512);
            Buffer at = sine (1, 48000, 1000, rate, 0.25f), off = sine (1, 48000, 4000, rate, 0.25f);
            runBlocks (*e, at, 512);
            e->reset();
            runBlocks (*e, off, 512);
            CHECK (std::abs (rmsDb (at, 0, 24000, 48000) + 15.05) < 0.1);
            CHECK (rmsDb (off, 0, 24000, 48000) + 15.05 < -20.0);
        }
    }
    // 1.12.0 Pop Guard: a voice without pops passes bit for bit (Amount 0 always); a blast of air in a pause (a burst
    // under 60 Hz) and a booming B (a low swell far over the voice, from silence) are found and turned down; the
    // voice before them is untouched; a held low note (an "m" after a vowel) is no pop
    {
        CHECK (resonanceEffects().size() == 2 && createEffect ("Pop Guard") != nullptr);
        auto sung = [&] (Buffer& b, int from, int to, double f0, float amp)   // a note with eight harmonics
        {
            for (int i = from; i < to; ++i)
            {
                double v = 0;
                for (int h = 1; h <= 8; ++h) v += amp / h * std::sin (2 * pi * f0 * h * i / rate);
                b.setSampleAt (0, i, (float) v);
            }
        };
        auto burst = [&] (Buffer& b, int from, int len, double hz, float amp)   // a swell and fall (half a sine)
        {
            for (int i = 0; i < len; ++i)
                b.setSampleAt (0, from + i, b.sampleAt (0, from + i) + amp * (float) (std::sin (pi * i / len) * std::sin (2 * pi * hz * i / rate)));
        };
        auto guard = [&] (float amount) { auto e = createEffect ("Pop Guard"); e->set (pops::amount, amount); e->prepare (rate, 1, 512); return e; };
        auto heard = [] (Effect& e) { return dynamic_cast<PopView&> (e).popsHeard(); };
        auto same = [] (const Buffer& a, const Buffer& b, int from, int to)
        {
            for (int i = from; i < to; ++i) if (a.sampleAt (0, i) != b.sampleAt (0, i)) return false;
            return true;
        };
        const int n = 72000;
        // a voice: two phrases, a pause between; a held low note
        {
            Buffer in (1, n);
            sung (in, 0, 30000, 220, 0.1f);
            sung (in, 40000, n, 110, 0.15f);
            Buffer out (in);
            auto e = guard (100);
            runBlocks (*e, out, 512);
            CHECK (heard (*e) == 0 && same (in, out, 0, n));
        }
        // a blast of air in the pause before the second phrase
        {
            Buffer in (1, n);
            sung (in, 0, 24000, 220, 0.1f);
            burst (in, 30000, 2880, 35, 0.3f);   // 60 ms at 35 Hz
            sung (in, 32880, n, 220, 0.1f);
            Buffer out (in), off (in);
            auto e = guard (50);
            runBlocks (*e, out, 512);
            CHECK (heard (*e) >= 1 && same (in, out, 0, 29000));
            CHECK (rmsDb (out, 0, 30000, 32880) < rmsDb (in, 0, 30000, 32880) - 8.0);
            CHECK (std::abs (rmsDb (out, 0, 40000, n) - rmsDb (in, 0, 40000, n)) < 0.1);   // (the phrase after it)
            auto zero = guard (0);
            runBlocks (*zero, off, 512);
            CHECK (heard (*zero) == 0 && same (in, off, 0, n));
        }
        // a booming B: a 120 Hz swell from silence, far over the voice, then the sung word
        {
            Buffer in (1, n);
            burst (in, 24000, 2880, 120, 0.4f);
            sung (in, 26880, n, 120, 0.08f);
            Buffer out (in);
            auto e = guard (50);
            runBlocks (*e, out, 512);
            CHECK (heard (*e) >= 1 && same (in, out, 0, 24000));
            CHECK (rmsDb (out, 0, 24000, 26880) < rmsDb (in, 0, 24000, 26880) - 4.0);
            CHECK (dynamic_cast<PopView&> (*e).reductionDb() < 0.1f);   // (let go since)
        }
    }
    // 1.13.0 Deep Bass: the pitch is found from the low end (also under a much stronger second harmonic, at every
    // rate); a missing fundamental is lifted to its target and one that is there is left alone; missing harmonics come
    // back; the octave sounds only under high notes; all at 0 = the input bit for bit; silence and noise add nothing
    {
        CHECK (bassEffects().size() == 2 && createEffect ("Deep Bass") != nullptr);
        {
            // Bass Fuzz (1.16.0): every setting has its parameter; silence stays silent; both sides get the sum's sound
            auto fuzz = createEffect ("Bass Fuzz");
            CHECK (fuzz != nullptr && fuzz->params().size() == bassfuzz::settingNames().size() && fuzz->latencySamples() == 0);
            fuzz->prepare (48000, 2, 512);
            Buffer quiet (2, 4800), played (2, 24000);
            for (int at = 0; at < 4800; at += 480) { float* to[2] { quiet.writeChannel (0), quiet.writeChannel (1) }; Buffer part (to, 2, at, 480); fuzz->process (part); }
            float most = 0;
            for (int i = 0; i < 4800; ++i) most = std::max (most, std::abs (quiet.sampleAt (0, i)));
            CHECK (most == 0.0f);
            for (int i = 0; i < 24000; ++i)
            {
                const double s = i / 48000.0;
                played.setSampleAt (0, i, (float) (0.4 * std::exp (-2 * s) * (std::sin (2 * pi * 55 * s) + 0.5 * std::sin (2 * pi * 110 * s))));
                played.setSampleAt (1, i, 0.0f);
            }
            for (int at = 0; at < 24000; at += 480) { float* to[2] { played.writeChannel (0), played.writeChannel (1) }; Buffer part (to, 2, at, 480); fuzz->process (part); }
            bool same = true;
            double power = 0;
            for (int i = 0; i < 24000; ++i) { same = same && played.sampleAt (0, i) == played.sampleAt (1, i); power += played.sampleAt (0, i) * played.sampleAt (0, i); }
            CHECK (same && power / 24000 > 1e-5);
        }
        auto note = [] (int n, double r, double f, std::vector<double> amps)
        {
            Buffer b (1, n);
            for (int i = 0; i < n; ++i)
            {
                double v = 0;
                for (size_t h = 0; h < amps.size(); ++h) v += amps[h] * std::sin (2 * pi * f * (double) (h + 1) * i / r + 0.7 * (double) h);
                b.setSampleAt (0, i, (float) v);
            }
            return b;
        };
        auto levelAt = [] (const Buffer& b, double r, double f, int from, int n)   // dB of a sine at f (Hann window)
        {
            double re = 0, im = 0;
            for (int i = 0; i < n; ++i)
            {
                const double v = b.sampleAt (0, from + i) * (1 - std::cos (2 * pi * i / n));
                re += v * std::cos (2 * pi * f * i / r); im += v * std::sin (2 * pi * f * i / r);
            }
            return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / n + 1e-12);
        };
        auto deepBass = [] (double r, float sub, float harm, float oct)
        {
            auto e = createEffect ("Deep Bass");
            e->set (deep::sub, sub); e->set (deep::boom, 0); e->set (deep::smooth, 0); e->set (deep::harmonics, harm); e->set (deep::octave, oct);
            e->prepare (r, 1, 512);
            return e;
        };
        for (double r : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (double f : { 36.7, 55.0, 82.4, 123.5, 174.6 })
            {
                BassPitch p;
                p.prepare (r);
                const auto b = note ((int) (r * 0.5), r, f, { 0.04, 0.12, 0.08, 0.04 });   // the fundamental 9.5 dB under the 2nd
                for (int i = 0; i < b.numFrames(); ++i) p.push (b.sampleAt (0, i));
                CHECK (p.sounding() && std::abs (1200 * std::log2 (p.hz() / f)) < 10);
            }
        const int n = 96000;
        {
            // C2, its fundamental 9.5 dB under the 2nd harmonic: Sub 67 % brings it level, the rest stays
            const Buffer in = note (n, rate, 65.4, { 0.04, 0.12, 0.08, 0.04 });
            Buffer out (in);
            auto e = deepBass (rate, 100.0f * 12 / 18, 0, 0);
            runBlocks (*e, out, 512);
            CHECK_NEAR (levelAt (out, rate, 65.4, 48000, 24000) - levelAt (in, rate, 65.4, 48000, 24000), 9.54, 0.7);
            CHECK_NEAR (levelAt (out, rate, 130.8, 48000, 24000) - levelAt (in, rate, 130.8, 48000, 24000), 0.0, 0.5);
            CHECK_NEAR (levelAt (out, rate, 196.2, 48000, 24000) - levelAt (in, rate, 196.2, 48000, 24000), 0.0, 0.5);
            auto& v = dynamic_cast<DeepBassView&> (*e);
            CHECK_NEAR (v.noteHz(), 65.4, 0.5);
            CHECK_NEAR (v.liftDb (1), 9.54, 0.7);
            CHECK_NEAR (v.partialDb (1), 20 * std::log10 (0.04), 0.5);
            CHECK_NEAR (v.partialDb (2), 20 * std::log10 (0.12), 0.5);
            // uneven blocks give the same samples
            Buffer again (in);
            auto e2 = deepBass (rate, 100.0f * 12 / 18, 0, 0);
            runBlocks (*e2, again, 77);
            bool same = true;
            for (int i = 0; i < n; ++i) same = same && again.sampleAt (0, i) == out.sampleAt (0, i);
            CHECK (same);
        }
        {
            // a note with a strong fundamental: Sub leaves it; Harmonics raises its 2nd towards the fundamental
            const Buffer in = note (n, rate, 98.0, { 0.2, 0.05, 0.02, 0.01 });
            Buffer a (in), b (in), c (in);
            auto e = deepBass (rate, 67, 0, 0);
            runBlocks (*e, a, 512);
            for (double f : { 98.0, 196.0, 294.0 }) CHECK_NEAR (levelAt (a, rate, f, 48000, 24000) - levelAt (in, rate, f, 48000, 24000), 0.0, 0.1);
            auto h = deepBass (rate, 0, 50, 0);
            runBlocks (*h, b, 512);
            CHECK_NEAR (levelAt (b, rate, 196.0, 48000, 24000) - levelAt (in, rate, 196.0, 48000, 24000), 6.0, 0.8);
            CHECK_NEAR (levelAt (b, rate, 98.0, 48000, 24000) - levelAt (in, rate, 98.0, 48000, 24000), 0.0, 0.3);
            auto o = deepBass (rate, 0, 0, 50);
            runBlocks (*o, c, 512);
            CHECK_NEAR (levelAt (c, rate, 49.0, 48000, 24000), levelAt (in, rate, 98.0, 48000, 24000) - 6.0, 0.7);
            // nothing is added under a four-string bass's low E (41.2 Hz): no octave of D2 or A1, no lift of D1
            for (double f : { 55.0, 73.4 })
            {
                Buffer low = note (n, rate, f, { 0.2, 0.05, 0.02, 0.01 });
                auto o2 = deepBass (rate, 0, 0, 100);
                runBlocks (*o2, low, 512);
                CHECK (levelAt (low, rate, f / 2, 48000, 24000) < -80);
            }
            const Buffer d1 = note (n, rate, 36.7, { 0.04, 0.12, 0.08, 0.04 });
            Buffer kept (d1);
            auto o3 = deepBass (rate, 100, 0, 0);
            runBlocks (*o3, kept, 512);
            CHECK_NEAR (levelAt (kept, rate, 36.7, 48000, 24000) - levelAt (d1, rate, 36.7, 48000, 24000), 0.0, 0.2);
        }
        {
            // Boom: a fundamental 7.2 dB over the body of its note comes down to 50 % = level with it; a high note's stays
            auto level = [&] (double f, float b)
            {
                const Buffer in = note (n, rate, f, { 0.24, 0.08, 0.06, 0.03 });
                Buffer out (in);
                auto e = deepBass (rate, 0, 0, 0);
                e->set (deep::boom, b);
                runBlocks (*e, out, 512);
                return levelAt (out, rate, f, 48000, 24000) - levelAt (in, rate, f, 48000, 24000);
            };
            CHECK_NEAR (level (61.7, 50), -7.23, 0.8);
            CHECK_NEAR (level (61.7, 25), -4.23, 0.8);
            CHECK_NEAR (level (123.5, 100), 0.0, 0.1);
        }
        {
            // Smooth: an octaver's holes (partials 4 and 7) fill, its bump (6) comes down, noise between the partials
            // drops; a note that already falls evenly keeps its partials
            auto smoothed = [&] (const Buffer& in, float amount)
            {
                Buffer out (in);
                auto e = deepBass (rate, 0, 0, 0);
                e->set (deep::smooth, amount);
                runBlocks (*e, out, 512);
                return out;
            };
            const double f = 65.4;
            Buffer rough = note (n, rate, f, { 0.1, 0.1, 0.1, 0.01, 0.05, 0.06, 0.004, 0.04, 0.02 });
            const Buffer even = smoothed (rough, 100);
            auto change = [&] (int k) { return levelAt (even, rate, f * k, 48000, 24000) - levelAt (rough, rate, f * k, 48000, 24000); };
            CHECK (change (4) - change (6) > 11.0 && change (7) - change (8) > 13.0);
            CHECK_NEAR (change (1), 0.0, 0.5);
            std::vector<double> string;
            for (int k = 1; k <= 12; ++k) string.push_back (0.1 * std::pow (10.0, -12.0 * std::max (0.0, std::log2 (f * k / 150.0)) / 20));
            const Buffer plain = note (n, rate, f, string), same = smoothed (plain, 100);
            for (int k = 1; k <= 10; ++k) CHECK_NEAR (levelAt (same, rate, f * k, 48000, 24000) - levelAt (plain, rate, f * k, 48000, 24000), 0.0, 1.0);
            Buffer gritty (plain);
            std::mt19937 rng (4);
            std::normal_distribution<float> hiss (0, 0.02f);
            for (int i = 0; i < n; ++i) gritty.setSampleAt (0, i, gritty.sampleAt (0, i) + hiss (rng));
            const Buffer clean = smoothed (gritty, 100);
            auto high = [&] (const Buffer& b) { double p = 0; for (int i = 48001; i < n; ++i) { const double d = b.sampleAt (0, i) - b.sampleAt (0, i - 1); p += d * d; } return 10 * std::log10 (p); };
            CHECK (high (clean) < high (gritty) - 8.0);
            // the mids keep their level against the bass, whether Smooth would take from them or fill them
            auto balance = [&] (const Buffer& b, double hz)
            {
                double bass = 0, mids = 0;
                for (int k = 1; k <= 14; ++k)   // (a partial near the split, 330 Hz, counts partly as each: 48 dB an octave)
                {
                    const double p = std::pow (10.0, levelAt (b, rate, hz * k, 48000, 24000) / 10), up = 1.0 / (1.0 + std::pow (330.0 / (hz * k), 16));
                    mids += p * up;
                    bass += p * (1 - up);
                }
                return 10 * std::log10 (mids / bass);
            };
            const Buffer holes = note (n, rate, 60.0, { 0.1, 0.1, 0.1, 0.01, 0.05, 0.06, 0.004, 0.04, 0.02 });
            const Buffer thin = note (n, rate, 60.0, { 0.2, 0.1, 0.08, 0.01, 0.006, 0.002, 0.002, 0.001, 0.001, 0.001 });
            for (const Buffer* b : { &holes, &thin })
                for (float amount : { 60.0f, 100.0f })
                    CHECK_NEAR (balance (smoothed (*b, amount), 60.0), balance (*b, 60.0), 0.5);
        }
        {
            const Buffer in = note (n, rate, 65.4, { 0.04, 0.12, 0.08, 0.04 });
            Buffer out (in), quiet (1, n), noise (1, n);
            auto off = deepBass (rate, 0, 0, 0);
            runBlocks (*off, out, 512);
            bool same = true;
            for (int i = 0; i < n; ++i) same = same && out.sampleAt (0, i) == in.sampleAt (0, i);
            CHECK (same);
            auto e = deepBass (rate, 100, 100, 100);
            runBlocks (*e, quiet, 512);
            CHECK (quiet.peak (0, 0, n) == 0.0f);
            std::mt19937 rng (3);
            std::normal_distribution<float> hiss (0, 0.05f);
            for (int i = 0; i < n; ++i) noise.setSampleAt (0, i, hiss (rng));
            const double before = rmsDb (noise, 0, 0, n);
            e->reset();
            runBlocks (*e, noise, 512);
            CHECK (rmsDb (noise, 0, 0, n) - before < 0.5);
        }
        {
            // a line that jumps an octave and a fifth, with gaps: no click (no step bigger than the notes' own by much),
            // and after the last note it lets go
            Buffer in (1, n);
            const double fs[] { 55.0, 110.0, 73.4, 110.0 };
            for (int k = 0; k < 4; ++k)
            {
                const Buffer b = note (20000, rate, fs[k], { 0.04, 0.12, 0.08, 0.04 });
                for (int i = 0; i < 20000; ++i)
                    in.setSampleAt (0, k * 21000 + i, b.sampleAt (0, i) * (float) std::min ({ 1.0, i / 400.0, (19999 - i) / 400.0 }));
            }
            Buffer out (in);
            auto e = deepBass (rate, 100, 50, 50);
            runBlocks (*e, out, 512);
            double most = 0, own = 0;
            for (int i = 2; i < n; ++i)   // (the second difference: a click's, not a bass note's)
            {
                auto bend = [i] (const Buffer& b) { return std::abs (b.sampleAt (0, i) - 2.0 * b.sampleAt (0, i - 1) + b.sampleAt (0, i - 2)); };
                most = std::max (most, bend (out));
                own = std::max (own, bend (in));
            }
            CHECK (most < 2.0 * own);
            if (most >= 2.0 * own) std::printf ("  bend %g against %g\n", most, own);
            CHECK (out.peak (0, 93000, n - 93000) < 0.001f);
        }
        {
            // stereo: each side gets its own fundamental back (the right half as loud), nothing from the other
            Buffer in (2, n);
            const Buffer b = note (n, rate, 65.4, { 0.04, 0.12, 0.08, 0.04 });
            for (int i = 0; i < n; ++i) { in.setSampleAt (0, i, b.sampleAt (0, i)); in.setSampleAt (1, i, 0.5f * b.sampleAt (0, i)); }
            auto e = createEffect ("Deep Bass");
            e->prepare (rate, 2, 512);
            runBlocks (*e, in, 512);
            CHECK_NEAR (rmsDb (in, 0, 48000, n) - rmsDb (in, 1, 48000, n), 6.02, 0.05);
        }
    }
    // Channel Compressor: steady tones land on the static curve (feed-forward and feedback, peak and RMS); the key
    // input; Mix 0 is the dry sound exactly
    {
        for (int character = 0; character < 2; ++character)
            for (int detector = 0; detector < 2; ++detector)
            {
                auto c = createEffect ("Channel Compressor");
                c->set (c->paramIndex ("Knee"), 0);
                c->set (c->paramIndex ("Detector"), (float) detector);
                c->set (c->paramIndex ("Character"), (float) character);
                c->prepare (rate, 2, 256);
                Buffer b = sine (2, 96000, 1000, rate, 0.5f);   // -6 dBFS peak, -9 dBFS RMS; threshold -18, 4:1
                runBlocks (*c, b, 256);
                const float heard = detector ? -9.03f : -6.02f;
                CHECK_NEAR (peakDb (b, 72000), dynamic_cast<DynamicsView*> (c.get())->curveDb (heard) + (heard + 6.02f) * -1.0f, 0.1);
                CHECK_NEAR (dynamic_cast<DynamicsView*> (c.get())->gainDb(), -(heard + 18.0f) * 0.75f, 0.1);
                CHECK (c->takeLowestGain() < 0.5f);
            }
        auto c = createEffect ("Channel Compressor");
        auto* sc = dynamic_cast<SidechainInput*> (c.get());
        CHECK (sc != nullptr);
        c->set (c->paramIndex ("Sidechain"), 1);
        c->prepare (rate, 1, 256);
        Buffer quiet = sine (1, 48000, 300, rate, 0.05f), key = sine (1, 48000, 60, rate, 0.9f);
        for (int p = 0; p < 48000; p += 256)
        {
            const int len = std::min (256, 48000 - p);
            Buffer v (quiet.channelPointers(), 1, p, len), k (key.channelPointers(), 1, p, len);
            sc->setSidechain (&k);
            c->process (v);
        }
        CHECK (peakDb (quiet, 24000) < 20 * std::log10 (0.05) - 8.0);   // ducked by the key
        auto dry = createEffect ("Channel Compressor");
        dry->set (dry->paramIndex ("Mix"), 0);
        dry->prepare (rate, 1, 256);
        Buffer a = sine (1, 9600, 200, rate, 0.9f), b = a;
        runBlocks (*dry, b, 256);
        bool same = true;
        for (int i = 0; i < 9600; ++i) same = same && a.sampleAt (0, i) == b.sampleAt (0, i);
        CHECK (same);
    }
    // Channel Gate: closed by its range under the threshold, untouched above it
    {
        auto g = createEffect ("Channel Gate");
        g->prepare (rate, 2, 256);
        Buffer quiet = sine (2, 48000, 300, rate, 0.003f), loud = sine (2, 48000, 300, rate, 0.1f), copy = loud;
        runBlocks (*g, quiet, 256);
        g->reset();
        runBlocks (*g, loud, 256);
        CHECK_NEAR (peakDb (quiet, 30000) - 20 * std::log10 (0.003), -40.0, 0.2);
        bool same = true;
        for (int i = 24000; i < 48000; ++i) same = same && loud.sampleAt (0, i) == copy.sampleAt (0, i);
        CHECK (same);
        g->set (g->paramIndex ("Mode"), 1);   // expander, 2:1: 10 dB under the threshold -> 10 dB lower
        g->reset();
        Buffer under = sine (2, 48000, 300, rate, dbToGain (-55));
        runBlocks (*g, under, 256);
        CHECK_NEAR (peakDb (under, 30000), -65.0, 0.3);
    }
    // Channel Ducker (1.10.0): with no key the sound is untouched; a kick-like key (60 Hz bursts, 100 ms every 500 ms)
    // takes it down by the depth while it plays, whether the key is loud or quiet, and it comes back between hits
    {
        for (float keyLevel : { 0.5f, 0.02f })
        {
            auto d = createEffect ("Channel Ducker");
            auto* sc = dynamic_cast<SidechainInput*> (d.get());
            CHECK (sc != nullptr);
            d->set (d->paramIndex ("Depth"), 6);
            d->prepare (rate, 2, 256);
            Buffer bass = sine (2, 96000, 110, rate, 0.25f), key = sine (1, 96000, 60, rate, keyLevel);
            for (int i = 0; i < 96000; ++i) if (i % 24000 >= 4800) key.setSampleAt (0, i, 0.0f);
            for (int p = 0; p < 96000; p += 256)
            {
                const int len = std::min (256, 96000 - p);
                Buffer v (bass.channelPointers(), 2, p, len), k (key.channelPointers(), 1, p, len);
                sc->setSidechain (&k);
                d->process (v);
            }
            auto peakIn = [&] (int from, int to)
            {
                float m = 0.0f;
                for (int i = from; i < to; ++i) m = std::max (m, std::abs (bass.sampleAt (1, i)));
                return 20 * std::log10 (m / 0.25f);
            };
            CHECK_NEAR (peakIn (48000 + 1500, 48000 + 4000), -6.0, 0.3);   // during a hit
            CHECK_NEAR (peakIn (48000 + 19000, 48000 + 23500), 0.0, 0.3);   // back before the next one
            CHECK (d->takeLowestGain() < 0.55f);
        }
        auto d = createEffect ("Channel Ducker");
        d->prepare (rate, 2, 256);
        Buffer a = sine (2, 9600, 200, rate, 0.5f), b = a;
        runBlocks (*d, b, 256);
        bool same = true;
        for (int i = 0; i < 9600; ++i) same = same && a.sampleAt (0, i) == b.sampleAt (0, i);
        CHECK (same);
    }
    // Console Drive: quiet sounds pass flat (the oversampling to 20 kHz within 0.01 dB); driven hard, what folds
    // back under half the sample rate stays ~100 dB down
    {
        const double r = 44100;
        for (double f : { 100.0, 1000.0, 10000.0, 20000.0 })
        {
            auto d = createEffect ("Console Drive");
            d->set (0, 0);
            d->prepare (r, 1, 256);
            Buffer b = sine (1, 44100, f, r, 0.001f);
            runBlocks (*d, b, 256);
            CHECK (std::abs (peakDb (b, 22050) + 60.0) < 0.01);
            if (std::abs (peakDb (b, 22050) + 60.0) >= 0.01) std::printf ("  Console Drive at %.0f Hz: %.3f dB\n", f, peakDb (b, 22050) + 60.0);
        }
        auto bin = [] (const Buffer& b, double f, double r)
        {
            std::complex<double> a = 0;
            const int n = b.numFrames() - 10000;
            for (int i = 0; i < n; ++i) a += (0.5 - 0.5 * std::cos (2 * pi * i / n)) * (double) b.sampleAt (0, 10000 + i) * std::polar (1.0, -2 * pi * f * i / r);
            return 20 * std::log10 (std::abs (a) + 1e-30);
        };
        for (int character = 0; character < 4; ++character)
        {
            auto d = createEffect ("Console Drive");
            d->set (0, 100);
            d->set (1, (float) character);
            d->prepare (r, 1, 256);
            Buffer b = sine (1, 44100, 7000, r, 0.9f);
            runBlocks (*d, b, 256);
            CHECK (finite (b));
            CHECK (bin (b, 16100, r) - bin (b, 7000, r) < -100.0);   // 28 kHz's alias
            CHECK (bin (b, 9100, r) - bin (b, 7000, r) < -100.0);    // 35 kHz's alias
        }
    }
    // Channel Limiter: each mode keeps its ceiling (Zero by the samples, Fast and Brickwall between them too) and
    // is as late as it says
    {
        const double r = 44100;
        for (int m = 0; m < 3; ++m)
        {
            auto l = createEffect ("Channel Limiter");
            l->set (0, 12);
            l->set (4, (float) m);
            l->prepare (r, 2, 256);
            Buffer b = sine (2, 88200, 11025 * 0.97, r, 0.5f);
            runBlocks (*l, b, 256);
            float tp = 0;   // true peak by 16x windowed-sinc interpolation
            for (int i = 1000; i < 88200 - 40; i += 3)
                for (int f = 0; f < 16; ++f)
                {
                    double v = 0;
                    for (int k = -16; k <= 16; ++k) { const double t = k - f / 16.0; v += (t == 0 ? 1 : std::sin (pi * t) / (pi * t)) * (0.5 + 0.5 * std::cos (pi * t / 17)) * b.sampleAt (0, i + k); }
                    tp = std::max (tp, (float) std::abs (v));
                }
            CHECK (peakDb (b, 1000) <= -1.0 + 1e-4);
            CHECK (20 * std::log10 (tp) <= (m == 0 ? -0.7 : m == 1 ? -0.9 : -0.95));
            Buffer impulse (1, 2000);
            impulse.setSampleAt (0, 100, 0.1f);
            auto late = createEffect ("Channel Limiter");
            late->set (4, (float) m);
            late->prepare (r, 1, 256);
            runBlocks (*late, impulse, 256);
            int at = -1;
            for (int i = 0; i < 2000 && at < 0; ++i) if (std::abs (impulse.sampleAt (0, i)) > 0.05f) at = i;
            CHECK (at - 100 == late->latencySamples());
        }
    }
    // the limiter's settings reach its Brickwall mode (a -6 dB ceiling)
    {
        auto l = createEffect ("Channel Limiter");
        l->set (l->paramIndex ("Gain"), 12);
        l->set (l->paramIndex ("Ceiling"), -6);
        l->set (l->paramIndex ("Mode"), 2);
        l->prepare (rate, 1, 256);
        Buffer b = sine (1, 48000, 300, rate, 0.5f);
        runBlocks (*l, b, 256);
        CHECK (peakDb (b, 2000) <= -5.95);
        for (const auto& info : channelStripEffects())   // and every setting is found by its name
        {
            auto e = createEffect (info.name);
            for (int i = 0; i < (int) e->params().size(); ++i) CHECK (e->paramIndex (e->params()[(size_t) i].name) == i);
        }
    }
    // a view of the app's audio (up to 16 channels) allocates nothing: a plug-in wraps the host's audio every block
    {
        Buffer owner (2, 256);
        counting = true;
        allocations = 0;
        Buffer view (owner.channelPointers(), 2, 10, 100);
        Buffer moved (std::move (view));
        counting = false;
        CHECK (allocations == 0 && moved.numFrames() == 100 && moved.writeChannel (1) == owner.writeChannel (1, 10));
        Buffer wide (20, 8), wideView (wide.channelPointers(), 20, 8);
        CHECK (wideView.writeChannel (19) == wide.writeChannel (19));
    }
    // switching the limiter's mode dips the sound and brings it back, even when switched straight back
    {
        auto l = createEffect ("Channel Limiter");
        l->prepare (rate, 1, 64);
        Buffer b = sine (1, 48000, 500, rate, 0.3f);
        for (int p = 0, k = 0; p < 48000; p += 64, ++k)
        {
            if (k == 100) l->set (4, 1);
            if (k == 102) l->set (4, 0);    // back before the dip has ended
            if (k == 300) l->set (4, 2);
            Buffer v (b.channelPointers(), 1, p, 64);
            l->process (v);
        }
        CHECK_NEAR (peakDb (b, 40000), 20 * std::log10 (0.3), 0.05);
    }
    // EVERY effect is fit for a plug-in (the owner, 2026-12-11): nothing allocates while the sound plays. As a host
    // drives it: views of its audio, uneven blocks, every setting moving, a key where there's a key input
    {
        auto all = builtInEffects();
        for (const auto& e : channelStripEffects()) all.push_back (e);
        for (const auto& e : resonanceEffects()) all.push_back (e);
        for (const auto& e : bassEffects()) all.push_back (e);
        Buffer host = sine (2, 512, 300, rate, 0.8f), key = sine (2, 512, 90, rate, 0.5f);
        for (const auto& info : all)
        {
            auto e = createEffect (info.name);
            e->prepare (rate, 2, 512);
            counting = true;
            allocations = 0;
            for (int k = 0; k < 80; ++k)   // (80 blocks: Click Removal's preview cleans a chunk or two)
            {
                if (k >= 40)
                    for (int p = 0; p < (int) e->params().size(); ++p)
                    {
                        const auto& sp = e->params()[(size_t) p];
                        e->set (p, sp.min + (sp.max - sp.min) * (float) ((k * 7 + p * 3) % 10) / 9.0f);
                    }
                const int len = 64 + (k * 37) % 449;
                Buffer view (host.channelPointers(), 2, 0, len), keyView (key.channelPointers(), 2, 0, len);
                if (auto* sc = dynamic_cast<SidechainInput*> (e.get())) sc->setSidechain (&keyView);
                e->process (view);
                e->takeLowestGain();
                e->latencySamples();
            }
            counting = false;
            CHECK (allocations == 0 && finite (host));
            if (allocations != 0) std::printf ("  %s: %d allocations while playing\n", info.name.c_str(), allocations);
        }
        // the restoration effects on real work: Noise Reduction with a noise profile, Click Removal on clicks, mouth
        // clicks and Listen on
        Buffer clicky (2, 48000 * 2);
        std::mt19937 rng (5);
        std::normal_distribution<float> hiss (0, 0.002f);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < clicky.numFrames(); ++i)
            {
                const double t = i / rate;
                const float v = std::fmod (t, 1.0) < 0.55 ? 0.2f * (float) std::sin (2 * pi * 140 * t) : 0.0f;
                clicky.setSampleAt (c, i, v + hiss (rng) + (i % 7919 == 0 ? 0.6f : 0.0f) + (i % 24001 < 300 && i > 24000 ? 0.05f * (float) std::sin (i * 0.9) : 0.0f));
            }
        auto nr = createEffect ("Noise Reduction");
        setNoiseProfile (*nr, captureNoiseProfile (Buffer (sine (2, 8192, 1, rate, 0.0f)), rate, -1, false));
        Buffer quietHiss (2, 8192);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 8192; ++i) quietHiss.setSampleAt (c, i, hiss (rng));
        setNoiseProfile (*nr, captureNoiseProfile (quietHiss, rate, -1, false));
        auto cr = createEffect ("Click Removal");
        cr->set (2, 1);
        cr->set (3, 1);
        for (auto* e : { nr.get(), cr.get() })
        {
            e->prepare (rate, 2, 512);
            Buffer b (clicky);
            counting = true;
            allocations = 0;
            for (int p = 0; p < b.numFrames(); p += 480)
            {
                Buffer v (b.channelPointers(), 2, p, std::min (480, b.numFrames() - p));
                e->process (v);
            }
            counting = false;
            CHECK (allocations == 0 && finite (b));
            if (allocations != 0) std::printf ("  %s on real work: %d allocations\n", e->name().c_str(), allocations);
        }
        CHECK (cr->latencySamples() == 2048 + 8192);
    }
    // 1.8.0 analysis: the tap keeps the newest samples in order, without allocating; the analyser reads a full-scale
    // sine as 0 dB at its frequency, silence at the floor, and lets levels fall at the set rate
    {
        SampleTap tap;
        tap.prepare (1000);   // (1024)
        std::vector<float> a (700), b (700);
        for (int i = 0; i < 700; ++i) { a[(size_t) i] = (float) i; b[(size_t) i] = (float) i + 2; }
        counting = true;
        allocations = 0;
        tap.push (a.data(), b.data(), 700);   // averaged: i + 1
        tap.push (a.data(), nullptr, 700);    // mono: i
        counting = false;
        CHECK (allocations == 0 && tap.written() == 1400);
        float out[1024];
        CHECK (tap.readLatest (out, 1024) == 1024);
        CHECK (out[1023] == 699.0f && out[1022] == 698.0f && out[323] == 699.0f + 1.0f && out[0] == 376.0f + 1.0f);
        SampleTap fresh;
        fresh.prepare (64);
        CHECK (fresh.readLatest (out, 64) == 0);

        SpectrumAnalyzer an (12);
        std::vector<float> s ((size_t) an.fftSize());
        for (int i = 0; i < an.fftSize(); ++i) s[(size_t) i] = 0.5f * (float) std::sin (2 * pi * 1000.0 * i / rate);
        an.analyse (s.data(), rate, 0.03f);
        float at1k = -200, elsewhere = -200;
        for (size_t k = 0; k < an.frequencies().size(); ++k)
        {
            const float f = an.frequencies()[k];
            if (f > 950 && f < 1050) at1k = std::max (at1k, an.levelsDb()[k]);
            if (f > 4000 || f < 250) elsewhere = std::max (elsewhere, an.levelsDb()[k]);
        }
        CHECK_NEAR (at1k, -6.02, 1.45);   // (a tone between two bins reads up to 1.42 dB low: the Hann window)
        CHECK (elsewhere < -60.0f);
        std::fill (s.begin(), s.end(), 0.0f);
        an.analyse (s.data(), rate, 1.0f);   // silence a second later: 30 dB/s down
        float after = -200;
        for (size_t k = 0; k < an.frequencies().size(); ++k)
            if (an.frequencies()[k] > 950 && an.frequencies()[k] < 1050) after = std::max (after, an.levelsDb()[k]);
        CHECK_NEAR (after, at1k - 30.0f, 0.6);
        SpectrumAnalyzer low (12);   // a low tone between bins is interpolated, not lost
        for (int i = 0; i < low.fftSize(); ++i) s[(size_t) i] = 0.5f * (float) std::sin (2 * pi * 45.0 * i / rate);
        low.analyse (s.data(), rate, 0.03f);
        float at45 = -200;
        for (size_t k = 0; k < low.frequencies().size(); ++k)
            if (low.frequencies()[k] > 40 && low.frequencies()[k] < 50) at45 = std::max (at45, low.levelsDb()[k]);
        CHECK (at45 > -9.0f);

        PeakMeter m;
        m.update (0.5f, 0.01f);
        CHECK_NEAR (m.levelDb(), -6.02, 0.01);
        m.update (0.0f, 0.5f);   // falls 12 dB in half a second; the held peak stays
        CHECK_NEAR (m.levelDb(), -18.02, 0.05);
        CHECK_NEAR (m.heldDb(), -6.02, 0.01);
        CHECK (! m.clipped());
        m.update (1.2f, 0.01f);
        CHECK (m.clipped());
    }
    // 1.9.0: loudness (BS.1770): a -20 dBFS 997 Hz sine in both channels reads -20 LUFS, in one -23; true peak finds a
    // crest that falls between the samples; correlation +1 / -1 / ~0; harmonics; drive view; no allocation
    {
        for (double r : { 44100.0, 48000.0, 96000.0 })
        {
            for (int channels : { 2, 1 })
            {
                LoudnessMeter lm;
                lm.prepare (r, 2);
                Buffer b (2, (int) (r * 4));
                for (int i = 0; i < b.numFrames(); ++i)
                {
                    const float v = 0.1f * (float) std::sin (2 * pi * 997.0 * i / r);
                    b.setSampleAt (0, i, v);
                    b.setSampleAt (1, i, channels == 2 ? v : 0.0f);
                }
                for (int p = 0; p < b.numFrames(); p += 512)
                    lm.process (Buffer (b.channelPointers(), 2, p, std::min (512, b.numFrames() - p)));
                CHECK_NEAR (lm.shortTermLufs(), channels == 2 ? -20.0 : -23.01, 0.1);
                CHECK_NEAR (lm.momentaryLufs(), channels == 2 ? -20.0 : -23.01, 0.1);
            }
        }
        LoudnessMeter tp;
        tp.prepare (rate, 1);
        Buffer s (1, 4800);
        for (int i = 0; i < 4800; ++i) s.setSampleAt (0, i, 0.5f * (float) std::sin (2 * pi * 12000.0 * i / rate + pi / 4));   // samples miss the crest by 3 dB
        counting = true;
        allocations = 0;
        tp.process (s);
        counting = false;
        CHECK (allocations == 0);
        CHECK (s.peak (0, 0, 4800) < 0.36f);
        CHECK_NEAR (20 * std::log10 (tp.takeTruePeak()), 20 * std::log10 (0.5), 0.3);
        CHECK (tp.takeTruePeak() == 0.0f);

        CorrelationMeter cm;
        cm.prepare (rate);
        Buffer same = sine (2, 48000, 300, rate, 0.5f);
        cm.process (same);
        CHECK (cm.isStereo() && cm.correlation() > 0.99f);
        for (int i = 0; i < 48000; ++i) same.setSampleAt (1, i, -same.sampleAt (0, i));
        cm.reset();   // (its 300 ms memory would carry the last case over)
        cm.process (same);
        CHECK (cm.correlation() < -0.99f);
        std::mt19937 rng (9);
        std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 48000; ++i) same.setSampleAt (c, i, u (rng));
        cm.reset();
        cm.process (same);
        CHECK (std::abs (cm.correlation()) < 0.1f);
        Buffer mono (1, 100);
        cm.process (mono);
        CHECK (! cm.isStereo() && cm.correlation() == 1.0f);

        float h2 = 0, h3 = 0;
        harmonicsOf ([] (float x) { return std::tanh (2.0f * x); }, 0.8f, h2, h3);
        CHECK (h2 < -100.0f && h3 > -30.0f && h3 < -10.0f);   // symmetric: odd only
        harmonicsOf ([] (float x) { return std::tanh (2.0f * x + 0.3f) - std::tanh (0.3f); }, 0.8f, h2, h3);
        CHECK (h2 > -40.0f);   // uneven: even harmonics too
        auto drive = createEffect ("Console Drive");
        auto* dv = dynamic_cast<DriveView*> (drive.get());
        CHECK (dv != nullptr);
        CHECK_NEAR (dv->shapeAt (0.001f) / 0.001f, 1.0, 0.01);   // quiet sounds pass at their level
        drive->prepare (rate, 1, 512);
        Buffer t = sine (1, 512, 200, rate, 0.7f);
        drive->process (t);
        CHECK_NEAR (dv->takeInputPeak(), 0.7, 0.01);
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
