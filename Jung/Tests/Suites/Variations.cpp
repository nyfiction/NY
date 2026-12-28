// M6: variations (generator, store, playback, in the engine); M7: aftertouch -> pattern density (the control, in the
// engine). Ported from the old test file (1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Seq/VariationState.h"
#include "../../Source/Seq/Density.h"
#include "../../Source/StateXml.h"

#include <functional>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

std::string vel3 (float v) { return jung::text::fixed (v, 3); }

struct VariationGeneratorSuite final : Suite
{
    VariationGeneratorSuite() : Suite ("Variation generator", "M6") {}

    void run() override
    {
        namespace var = jung::variation;
        const auto groove = factoryGroove ("twostep");

        section ("Deterministic: same inputs, same bar; other seeds, other bars");
        {
            jung::VarBar a, b;
            int differing = 0;
            for (uint64_t seed = 1; seed <= 50; ++seed)
            {
                var::generate (groove->patterns[1], 1, 0, 0.8f, seed, a);
                var::generate (groove->patterns[1], 1, 0, 0.8f, seed, b);
                check (sameBar (a, b));
                jung::VarBar c;
                var::generate (groove->patterns[1], 1, 0, 0.8f, seed + 1000, c);
                differing += sameBar (a, c) ? 0 : 1;
            }
            check (differing > 40, std::to_string (differing) + " of 50 seeds differ");
        }

        section ("Every bar stays valid and keeps all accents ('X'), even at Amount 1");
        for (int pi = 0; pi < jung::numPatterns; ++pi)
        {
            const auto& p = groove->patterns[(size_t) pi];
            bool stop = false;
            for (int bar = 0; bar < p.bars && ! stop; ++bar)
            {
                const auto written = writtenBar (p, bar);
                for (uint64_t seed = 1; seed <= 40; ++seed)
                {
                    jung::VarBar v;
                    var::generate (p, pi, bar, 1.0f, seed * 7919, v, seed % 8 == 7 ? 2 : seed % 8 == 3 ? 1 : 0);
                    bool ok = true;
                    for (int i = 0; i < v.count; ++i)
                    {
                        const auto& h = v.hits[(size_t) i];
                        ok = ok && h.pos >= 0.0f && h.pos < (float) p.barLength() && h.voice >= 0 && h.voice < 8
                             && h.velocity > 0.0f && h.velocity <= 1.0f && (i == 0 || v.hits[(size_t) i - 1].pos <= h.pos);
                    }
                    // Accents outside a fill region must survive unchanged in voice and position.
                    const float fillFrom = (float) (p.barLength() - 2.0 * p.beatLength());
                    for (int i = 0; i < written.count; ++i)
                    {
                        const auto& w = written.hits[(size_t) i];
                        if (! w.accent || w.pos >= fillFrom)
                            continue;
                        bool found = false;
                        for (int j = 0; j < v.count && ! found; ++j)
                            found = v.hits[(size_t) j].accent && v.hits[(size_t) j].voice == w.voice && v.hits[(size_t) j].pos == w.pos;
                        ok = ok && found;
                    }
                    if (! ok)
                    {
                        check (false, "pattern " + std::to_string (pi + 1) + " bar " + std::to_string (bar) + " seed " + std::to_string ((int) seed));
                        return;
                    }
                }
            }
        }

        section ("Added ghost notes are quiet, on voice 5, on off-beat 16ths");
        {
            const auto& p = groove->patterns[0];   // Verse 1 has no ghost lane
            int ghosts = 0;
            bool ok = true;
            for (uint64_t seed = 1; seed <= 100; ++seed)
            {
                jung::VarBar v;
                var::generate (p, 0, 0, 1.0f, seed, v);
                for (int i = 0; i < v.count; ++i)
                {
                    const auto& h = v.hits[(size_t) i];
                    if (h.voice != var::ghost)
                        continue;
                    ++ghosts;
                    const int sixteenth = (int) std::lround (h.pos / 0.25f);
                    ok = ok && sixteenth % 2 == 1 && h.velocity < 0.45f;
                }
            }
            check (ok);
            check (ghosts > 25, std::to_string (ghosts) + " ghosts in 100 bars");
        }

        section ("Fills only at phrase ends (every 4th bar), often on every 8th");
        {
            // A plain two-step bar (the factory patterns now carry written fills in their ++ layers).
            jung::Pattern p;
            for (auto [pos, voice] : { std::pair { 0.0, 0 }, std::pair { 2.5, 0 }, std::pair { 1.0, 1 }, std::pair { 3.0, 1 } })
                p.steps.push_back ({ pos, voice, 1.0f, -1, 0, true });
            for (int i = 0; i < 8; ++i)
                p.steps.push_back ({ i * 0.5, 2, 0.8f, -1, 0, false });
            std::stable_sort (p.steps.begin(), p.steps.end(), [] (const auto& a, const auto& b) { return a.pos < b.pos; });
            const auto written = writtenBar (p, 0);
            const float lastBeat = 3.0f;
            int fillsAt3 = 0, fillsAt7 = 0, fillsElsewhere = 0;
            for (uint64_t seed = 1; seed <= 100; ++seed)
                for (int64_t bar : { 0, 1, 2, 3, 5, 6, 7 })
                {
                    jung::VarBar v;
                    var::generate (p, 0, 0, 1.0f, seed, v, var::fillBeats (p, 0, bar, 4.0, 0.66f, var::Rng (var::mix (seed, 9)).uniform()));
                    const bool fill = countVoice (v, var::snare, lastBeat) + countVoice (v, var::tom, lastBeat)
                                      > countVoice (written, var::snare, lastBeat) + 1;
                    (bar == 3 ? fillsAt3 : bar == 7 ? fillsAt7 : fillsElsewhere) += fill ? 1 : 0;
                }
            note ("  fills in 100 bars: bar 4 of the phrase " + std::to_string (fillsAt3) + ", bar 8 "
                  + std::to_string (fillsAt7) + ", elsewhere " + std::to_string (fillsElsewhere));
            same (fillsElsewhere, 0);
            check (fillsAt3 > 25 && fillsAt7 > fillsAt3, "more fills at the end of 8 bars");
        }

        section ("More Amount, more change");
        {
            const auto& p = groove->patterns[1];
            const auto written = writtenBar (p, 0);
            auto changes = [&] (float amount)
            {
                double total = 0;
                for (uint64_t seed = 1; seed <= 100; ++seed)
                {
                    jung::VarBar v;
                    var::generate (p, 1, 0, amount, seed, v);
                    total += std::abs (v.count - written.count);
                    for (int i = 0; i < std::min (v.count, written.count); ++i)
                        total += std::abs (v.hits[(size_t) i].velocity - written.hits[(size_t) i].velocity);
                }
                return total;
            };
            const double low = changes (0.1f), high = changes (1.0f);
            note ("  change score: amount 0.1 = " + jung::text::fixed (low, 1) + ", amount 1 = " + jung::text::fixed (high, 1));
            check (high > 3.0 * low);
        }
    }
};

struct VariationStoreSuite final : Suite
{
    VariationStoreSuite() : Suite ("Variation store", "M6") {}

    void run() override
    {
        jung::VarBar bar;
        bar.add ({ 0.5f, 0.7f, 1, 0, -1, false });

        section ("Insert, find, clear (generation), reuse");
        {
            auto store = std::make_unique<jung::VariationStore> (42);
            check (store->find (3, 17) == nullptr);
            check (store->insert (3, 17, bar) != nullptr);
            check (store->find (3, 17) != nullptr && store->find (3, 17)->count == 1);
            check (store->find (4, 17) == nullptr && store->find (3, 18) == nullptr);
            same (store->counts()[3], 1);
            store->requestClear (3);
            check (store->find (3, 17) != nullptr, "clear waits for the audio thread");
            store->applyClearRequests();
            check (store->find (3, 17) == nullptr);
            same (store->counts()[3], 0);
            same ((int) store->generation (3), 1);
            check (store->insert (3, 17, bar) != nullptr, "slot reused");
            int valid = 0;
            store->forEachValid ([&] (int, int64_t, const jung::VarBar&) { ++valid; });
            same (valid, 1);
        }

        section ("A full table plays unstored bars instead of failing");
        {
            auto store = std::make_unique<jung::VariationStore> (1);
            int stored = 0;
            for (int i = 0; i < jung::VariationStore::capacity + 10; ++i)
                stored += store->insert (i % jung::numPatterns, i, bar) != nullptr ? 1 : 0;
            same (stored, jung::VariationStore::capacity);
            check (store->find (0, 0) != nullptr);
        }

        section ("Save/load keeps every entry, the seed and the clear generations");
        {
            auto store = std::make_unique<jung::VariationStore> (0x1234567890abcdefull);
            const auto groove = factoryGroove ("jungle");
            for (int i = 0; i < 40; ++i)
            {
                jung::VarBar v;
                jung::variation::generate (groove->patterns[(size_t) (i % 12)], i % 12, 0, 0.9f, (uint64_t) i + 1, v, i % 4 == 3 ? 1 : 0);
                store->insert (i % 12, i, v);
            }
            store->requestClear (5);
            store->applyClearRequests();   // pattern 6 cleared: its entries are not saved
            std::string error;
            const auto element = jung::variationsToElement (*store);
            const auto loaded = jung::variationsFromElement (&element, error);
            check (error.empty(), error);
            same ((int64_t) loaded->getSeed(), (int64_t) store->getSeed());
            same ((int) loaded->generation (5), 1);
            int compared = 0;
            bool allSame = true;
            store->forEachValid ([&] (int p, int64_t key, const jung::VarBar& v)
            {
                const auto* other = loaded->find (p, key);
                allSame = allSame && other != nullptr && sameBar (*other, v);
                ++compared;
            });
            check (allSame);
            same (compared, 40 - 3);   // 40 bars minus pattern 6's three
            same (loaded->counts()[5], 0);
            note ("  saved data: " + std::to_string (element.get ("data").size()) + " characters for 37 bars");
        }

        section ("Broken or missing data gives an empty store, no crash");
        {
            std::string error;
            auto empty = jung::variationsFromElement (nullptr, error);
            check (empty != nullptr && error.empty());
            jung::xml::Element bad (jung::variationsTag);
            bad.set ("seed", "5");
            bad.set ("data", "!!!not base64!!!");
            auto broken = jung::variationsFromElement (&bad, error);
            check (broken != nullptr && ! error.empty());
        }
    }
};

struct VariationPlaybackSuite final : Suite
{
    VariationPlaybackSuite() : Suite ("Variation playback", "M6") {}

    struct Rig
    {
        jung::Clock clock;
        jung::Launcher launcher;
        jung::Variations variations;
        std::unique_ptr<jung::VariationStore> store;
        Rig (const jung::Groove* g, uint64_t seed, float amount)
            : store (std::make_unique<jung::VariationStore> (seed))
        {
            clock.prepare (48000.0);
            launcher.setGroove (g);
            variations.setGroove (g);
            variations.setStore (store.get());
            variations.setAmount (amount);
            launcher.getPlayer().setVariations (&variations);
        }
    };

    static std::string hitText (const Played& p, int64_t at) { return std::to_string (at) + ":" + std::to_string (p.voice) + ":" + vel3 (p.velocity); }

    static std::string asText (const std::vector<Played>& played, int64_t from, int64_t to)
    {
        std::vector<std::string> out;
        for (const auto& p : played)
            if (p.sample >= from && p.sample < to)
                out.push_back (hitText (p, p.sample - from));
        return jung::text::join (out, " ");
    }

    void run() override
    {
        const auto groove = factoryGroove ("twostep");
        auto host120 = [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 4, 4, true); };
        constexpr int64_t bar = 96000;

        section ("Amount 0 plays the pattern exactly as written");
        {
            Rig plain (groove.get(), 1, 0.0f);
            jung::Clock c;
            c.prepare (sr);
            jung::Launcher reference;
            reference.setGroove (groove.get());
            const auto a = runLauncher (plain.clock, plain.launcher, 4 * bar, 512, host120, { { 0, 61 } }, [] (int64_t) {});
            const auto b = runLauncher (c, reference, 4 * bar, 512, host120, { { 0, 61 } }, [] (int64_t) {});
            same (asText (a, 0, 4 * bar), asText (b, 0, 4 * bar));
            same (plain.store->counts()[1], 0, "nothing stored at Amount 0");
        }

        section ("Variations are stored once: replaying bars (a loop) gives the same hits, even after Amount changes");
        {
            Rig rig (groove.get(), 99, 1.0f);
            // 4 bars, then the host loops back to bar 1 and plays 4 bars again; Amount drops to
            // 0.2 for the second pass.
            auto host = [] (int64_t s) { return playingAt ((double) (s % (4 * bar)) / 24000.0, 120.0, 4, 4, true); };
            const auto played = runLauncher (rig.clock, rig.launcher, 8 * bar, 480, host, { { 0, 61 } },
                                             [&] (int64_t s) { if (s == 4 * bar) rig.variations.setAmount (0.2f); });
            // Positions relative to each pass: both passes must read identically.
            std::vector<std::string> first, second;
            for (const auto& p : played)
                (p.sample < 4 * bar ? first : second).push_back (hitText (p, p.sample % (4 * bar)));
            same (jung::text::join (second, " "), jung::text::join (first, " "));
            same (rig.store->counts()[1], 4, "Verse 2, Pattern + Bar: one variation per song bar");

            Rig written (groove.get(), 99, 0.0f);
            const auto plain = runLauncher (written.clock, written.launcher, 4 * bar, 480, host120, { { 0, 61 } }, [] (int64_t) {});
            check (asText (plain, 0, 4 * bar) != asText (played, 0, 4 * bar), "Amount 1 really changed something");
        }

        section ("Same seed, same song: identical; another instance seed: different");
        {
            Rig a (groove.get(), 7, 0.7f), b (groove.get(), 7, 0.7f), c (groove.get(), 8, 0.7f);
            const auto pa = runLauncher (a.clock, a.launcher, 8 * bar, 512, host120, { { 0, 60 } }, [] (int64_t) {});
            const auto pb = runLauncher (b.clock, b.launcher, 8 * bar, 0, host120, { { 0, 60 } }, [] (int64_t) {});
            const auto pc = runLauncher (c.clock, c.launcher, 8 * bar, 512, host120, { { 0, 60 } }, [] (int64_t) {});
            same (asText (pb, 0, 8 * bar), asText (pa, 0, 8 * bar));
            check (asText (pc, 0, 8 * bar) != asText (pa, 0, 8 * bar));
        }

        section ("Clear: the pattern's bars are generated anew with a new seed");
        {
            Rig rig (groove.get(), 5, 1.0f);
            auto host = [] (int64_t s) { return playingAt ((double) (s % (4 * bar)) / 24000.0, 120.0, 4, 4, true); };
            const auto played = runLauncher (rig.clock, rig.launcher, 8 * bar, 480, host, { { 0, 60 } },
                                             [&] (int64_t s)
                                             {
                                                 if (s == 4 * bar)
                                                 {
                                                     rig.store->requestClear (0);
                                                     rig.store->applyClearRequests();
                                                 }
                                             });
            std::vector<std::string> first, second;
            for (const auto& p : played)
                (p.sample < 4 * bar ? first : second).push_back (hitText (p, p.sample % (4 * bar)));
            check (jung::text::join (first, " ") != jung::text::join (second, " "));
            same (rig.store->counts()[0], 4);
        }

        section ("Pattern Only (cycle 4): song bars 1 and 5 play the same variation");
        {
            Rig rig (groove.get(), 11, 1.0f);
            rig.variations.setMode (jung::Variations::Mode::patternOnly);
            rig.variations.setCycle (4);
            const auto played = runLauncher (rig.clock, rig.launcher, 8 * bar, 512, host120, { { 0, 60 } }, [] (int64_t) {});
            std::vector<std::string> bars[8];
            for (const auto& p : played)
                bars[p.sample / bar].push_back (hitText (p, p.sample % bar));
            for (int b = 0; b < 4; ++b)
                same (jung::text::join (bars[b + 4], " "), jung::text::join (bars[b], " "));
            same (rig.store->counts()[0], 4);
            same (jung::Variations::keyFor (jung::Variations::Mode::patternOnly, 8, 2, 13),
                  jung::Variations::keyFor (jung::Variations::Mode::patternOnly, 8, 2, 5));
        }
    }
};

struct VariationPluginSuite final : Suite
{
    VariationPluginSuite() : Suite ("Variations in the plugin", "M6") {}

    void run() override
    {
        const double bar = 4.0 * 60.0 / 174.0;

        section ("A restored song plays exactly the stored variations (another instance seed would not)");
        {
            Transport headA;
            TestJung a;
            a.transport = &headA;
            a.setLayout (false);
            a.set (jung::id::varAmount, 1.0f);
            const auto first = render (a, { { 0.0, patternKeyVoice + 1 } }, 8 * bar);
            const auto saved = a.saveState();
            const auto counts = a.engine.variationCounts();
            same (counts[1], 8);

            Transport headB;
            TestJung b;
            b.transport = &headB;
            b.setLayout (false);
            b.loadState (saved);
            check (b.engine.variationCounts()[1] >= 8, "Verse 2 kept its stored bars");
            b.set (jung::id::varAmount, 0.3f);   // existing bars are not regenerated
            const auto again = render (b, { { 0.0, patternKeyVoice + 1 } }, 8 * bar, 0);
            check (buffersIdentical (first, again));

            Transport headC;
            TestJung c;
            c.transport = &headC;
            c.setLayout (false);
            c.set (jung::id::varAmount, 1.0f);
            const auto other = render (c, { { 0.0, patternKeyVoice + 1 } }, 8 * bar);
            bool allSame = true;
            for (int n = 0; n < first.frames() && allSame; ++n)
                allSame = first.at (0, n) == other.at (0, n);
            check (! allSame, "a new instance (new seed) varies differently");
            writeWav (first, "m6_verse2_variations_8_bars.wav");
        }

        section ("The state holds the variations; Clear all empties them");
        {
            Transport head;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.set (jung::id::varAmount, 0.6f);
            render (p, { { 0.0, patternKeyVoice + 4 } }, 4 * bar);
            const auto blob = p.saveState();
            const auto tree = jung::xml::fromBinary (blob.data(), blob.size());
            const auto* vars = tree ? tree->child (jung::variationsTag) : nullptr;
            check (vars != nullptr && ! vars->get ("data").empty());
            head.playing = false;
            render (p, {}, 0.05, 512, false);   // transport stop: the pattern stops
            p.engine.clearAllVariations();
            render (p, {}, 0.05, 512, false);   // the audio thread applies the clear
            same (p.engine.variationCounts()[3], 0);
        }
    }
};

//==============================================================================
// M7: aftertouch -> pattern density.

struct DensitySuite final : Suite
{
    DensitySuite() : Suite ("Pressure density control", "M7") {}

    void run() override
    {
        using Src = jung::DensityControl::Source;
        const int64_t tau = 2880;   // 60 ms at 48 kHz
        const int64_t settle = 20 * tau;

        section ("Smoothing: 60 ms time constant, continuous when the pressure changes again");
        {
            jung::DensityControl d;
            d.prepare (48000.0);
            d.sharedPressure (1.0f, 1000);
            near (d.smoothedAt (1000), 0.0f, 1.0e-6f);
            near (d.smoothedAt (1000 + tau), 0.632f, 0.002f);
            const float before = d.smoothedAt (1000 + tau);
            d.sharedPressure (0.0f, 1000 + tau);
            near (d.smoothedAt (1000 + tau), before, 1.0e-6f);
            near (d.smoothedAt (1000 + 2 * tau), before * 0.368f, 0.002f);
            near (d.smoothedAt (500), before, 1.0e-6f, "a loop back in time holds the value");
        }

        section ("Hysteresis: level 1 at 0.2 (off below 0.1), level 2 at 0.42 (off below 0.32)");
        {
            jung::DensityControl d;
            d.prepare (48000.0);
            d.setThreshold (0.2f);
            d.setThreshold2 (0.42f);
            int64_t t = 0;
            auto levelAfter = [&] (float pressure)
            {
                d.sharedPressure (pressure, t);
                t += settle;
                return d.evaluate (t);
            };
            same (levelAfter (0.15f), 0);
            same (levelAfter (0.25f), 1);
            same (levelAfter (0.15f), 1, "stays");
            same (levelAfter (0.09f), 0);
            same (levelAfter (0.50f), 2, "straight to 2");
            same (levelAfter (0.35f), 2, "stays");
            same (levelAfter (0.30f), 1);
            same (levelAfter (0.05f), 0);
            d.setThreshold (0.6f);
            d.setThreshold2 (0.9f);
            same (levelAfter (0.55f), 0, "higher thresholds need more pressure");
            same (levelAfter (0.95f), 2);
            d.setThreshold2 (0.3f);
            same (levelAfter (0.35f), 2, "level 2 wins when set below level 1");
            d.reset();
            same (d.getLevel(), 0);
        }

        section ("Sources: off, channel, poly, both; a released key drops its poly pressure");
        {
            auto level = [&] (Src src, float channel, float poly)
            {
                jung::DensityControl d;
                d.prepare (48000.0);
                d.setThreshold (0.15f);    // the levels this test was written for (the library's defaults are 0.4 / 0.8)
                d.setThreshold2 (0.35f);
                d.setSource (src, 0);
                d.sharedPressure (channel, 0);
                d.keyPressure (60, poly, 0);
                return d.evaluate (settle);
            };
            same (level (Src::off, 0.95f, 0.95f), 0);
            same (level (Src::channel, 0.95f, 0.0f), 2);
            same (level (Src::channel, 0.0f, 0.95f), 0);
            same (level (Src::poly, 0.0f, 0.3f), 1);
            same (level (Src::poly, 0.95f, 0.0f), 0);
            same (level (Src::both, 0.1f, 0.3f), 1);
            same (level (Src::both, 0.3f, 0.5f), 2);

            jung::DensityControl d;
            d.prepare (48000.0);
            d.keyPressure (61, 0.95f, 0);
            same (d.evaluate (settle), 2);
            d.keyReleased (61, settle);
            same (d.evaluate (2 * settle), 0);
        }
    }
};

struct DensityPluginSuite final : Suite
{
    DensityPluginSuite() : Suite ("Aftertouch polyrhythm in the plugin", "M7") {}

    // Two-Step Break 4 (hats on 8ths), 120 bpm, no variations; returns the hat positions in
    // quarter notes. Pressure turns a break's hats into triplets (3 per beat) at level 1 and 2.
    static std::vector<double> hats (const std::vector<Hit>& events, double seconds, int blockSize = 512,
                                     std::function<void (TestJung&)> setup = {})
    {
        Transport head;
        head.bpm = 120.0;
        TestJung p;
        p.transport = &head;
        p.setLayout (false);
        p.engine.selectFactoryGroove ("twostep");   // Two-Step Break 4 (verses and choruses keep their hats)
        p.set (jung::id::varAmount, 0.0f);
        if (setup)
            setup (p);
        p.set (jung::id::pressIntensity, 0.0f);   // Triplets alone (1.10.0)
        std::vector<jung::JungEngine::TriggerRecord> log;
        p.engine.testTriggerLog = &log;
        render (p, events, seconds, blockSize);
        p.engine.testTriggerLog = nullptr;
        return hatPositions (log);
    }

    void run() override
    {
        const Hit key { 0.0, patternKeyVoice + 11 };   // Break 4 - Halftime: hats on 8ths (breaks pulse in tuplets)
        auto channel = [] (double ppq, int value) { return Hit { ppq * 0.5, 0, 1.0f, value }; };   // 0.5 s per beat

        section ("No pressure: 8 straight hats per bar; pressure: 12 triplets, from the first beat after it settles");
        {
            const auto plain = hats ({ key }, 4.0);
            same (countIn (plain, 0.0, 4.0), 8);
            same (countIn (plain, 4.0, 8.0), 8);
            for (int pressure : { 76, 115 })   // 0.6 = level 1, 0.9 = level 2 (0.37.0 defaults 0.4 / 0.8): the hats are the same
            {
                const auto pressed = hats ({ key, channel (0.0, pressure) }, 4.0);
                check (! containsPosition (pressed, 1.0 / 3.0), "beat 1 still straight (beat 1 was evaluated at pressure 0)");
                check (containsPosition (pressed, 0.5) && containsPosition (pressed, 4.0 / 3.0) && containsPosition (pressed, 5.0 / 3.0), "triplets from beat 2");
                same (countIn (pressed, 0.0, 4.0), 11);
                same (countIn (pressed, 4.0, 8.0), 12);
            }
        }

        section ("Pressure arriving mid-beat waits for the next beat");
        {
            const auto h = hats ({ key, channel (1.3, 115) }, 3.0);
            check (containsPosition (h, 1.5) && ! containsPosition (h, 5.0 / 3.0), "that beat stays straight");
            check (containsPosition (h, 7.0 / 3.0), "triplets from beat 3");
        }

        section ("Releasing switches back on a beat, once the smoothed pressure falls below 0.1");
        {
            const auto h = hats ({ key, channel (0.0, 115), channel (4.5, 0) }, 4.0);
            check (containsPosition (h, 14.0 / 3.0), "the beat that began pressed stays in triplets");
            check (! containsPosition (h, 16.0 / 3.0) && containsPosition (h, 5.5), "straight 8ths from the next beat");
            same (countIn (h, 5.0, 8.0), 6);
        }

        section ("Hysteresis: easing off to 0.32 keeps level 1 (on at 0.4)");
        {
            const auto h = hats ({ key, channel (0.0, 76), channel (2.0, 41) }, 4.0);
            same (countIn (h, 4.0, 8.0), 12);
        }

        section ("Poly pressure on the pattern key counts; on a direct-play key it doesn't; source Off");
        {
            const auto poly = hats ({ key, Hit { 0.0, patternKeyVoice, 1.0f, 115, true } }, 4.0);
            same (countIn (poly, 4.0, 8.0), 12);
            const auto other = hats ({ key, Hit { 0.0, 1, 1.0f, 115, true } }, 4.0);
            same (countIn (other, 4.0, 8.0), 8);
            const auto off = hats ({ key, channel (0.0, 115) }, 4.0, 512,
                                   [] (TestJung& p) { p.set (jung::id::patPressure, 0.0f); });
            same (countIn (off, 4.0, 8.0), 8);
        }

        section ("Identical with any block sizes, pressure ramps included");
        {
            std::vector<Hit> events { key };
            for (int i = 0; i <= 40; ++i)
                events.push_back (channel (i * 0.2, (i * 13) % 128));
            const auto a = hats (events, 5.0, 512), b = hats (events, 5.0, 0);
            check (a == b);
            check (countIn (a, 0.0, 10.0) > 20, "more than the 20 hats as written: " + std::to_string (countIn (a, 0.0, 10.0)));
        }

        section ("174 bpm: the level switches on the same samples at any block size");
        {
            std::vector<Hit> events { key };
            for (int i = 0; i <= 40; ++i)
                events.push_back ({ i * 0.17, 0, 1.0f, (i * 29) % 128 });
            auto at174 = [&] (int blockSize)
            {
                Transport head;   // 174 bpm
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.engine.selectFactoryGroove ("twostep");
                std::vector<jung::JungEngine::TriggerRecord> log;
                p.engine.testTriggerLog = &log;
                render (p, events, 7.0, blockSize);
                p.engine.testTriggerLog = nullptr;
                std::vector<int64_t> h;
                for (const auto& r : log)
                    if (r.voice == 2)
                        h.push_back (r.sample);
                return h;
            };
            const auto a = at174 (512), b = at174 (0), c = at174 (7);
            check (a == b && a == c);
            check (a.size() > 40);
        }

        section ("Transport stop resets the level");
        {
            Transport head;
            head.bpm = 120.0;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.set (jung::id::varAmount, 0.0f);
            p.engine.selectFactoryGroove ("twostep");
            render (p, { key, channel (0.0, 115) }, 3.0);
            same (p.engine.densityLevel.load(), 2, "full pressure = level 2");
            head.playing = false;
            render (p, {}, 0.1, 512, false);
            same (p.engine.densityLevel.load(), 0);
        }
    }
};

VariationGeneratorSuite variationGeneratorSuite;
VariationStoreSuite variationStoreSuite;
VariationPlaybackSuite variationPlaybackSuite;
VariationPluginSuite variationPluginSuite;
DensitySuite densitySuite;
DensityPluginSuite densityPluginSuite;
} // namespace
