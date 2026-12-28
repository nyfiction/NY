// M4-M5: the sequencer clock, the sequencer in the plugin, Grooves, pattern launch (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"

using namespace jungtest;

namespace
{
// "a b c" of parts [from, from + count) (count < 0 = to the end), as the old test's joined strings
std::string joined (const std::vector<std::string>& parts, size_t from = 0, int count = -1)
{
    const size_t end = count < 0 ? parts.size() : std::min (parts.size(), from + (size_t) count);
    std::vector<std::string> some;
    for (size_t i = from; i < end; ++i)
        some.push_back (parts[i]);
    return jung::text::join (some, " ");
}

// The part at `i`, or "" past the end
std::string partAt (const std::vector<std::string>& parts, size_t i) { return i < parts.size() ? parts[i] : std::string(); }

void removeAttribute (jung::xml::Element& e, std::string_view name)
{
    auto& a = e.attributes;
    a.erase (std::remove_if (a.begin(), a.end(), [&] (const auto& kv) { return kv.first == name; }), a.end());
}

struct SequencerSuite final : Suite
{
    SequencerSuite() : Suite ("Sequencer clock", "M4") {}

    void run() override
    {
        const auto pattern16 = sixteenths();
        auto noop = [] (int64_t, int, const jung::BlockTime&) {};

        section ("16ths at 120 bpm land exactly every 6000 samples, whatever the block sizes");
        for (int blockSize : { 512, 0, 1, 6000 })
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            const auto played = runSequencer (clock, player, 2 * 96000, blockSize,
                                              [] (int64_t s) { return playingAt ((double) s / 24000.0); }, noop);
            bool exact = played.size() == 32;
            for (size_t i = 0; i < played.size() && exact; ++i)
                exact = played[i].sample == (int64_t) i * 6000 && played[i].velocity == (float) (i % 16 + 1) / 16.0f;
            check (exact, "block size " + std::to_string (blockSize) + ": " + std::to_string (played.size()) + " events");
        }

        section ("174 bpm (steps fall between samples): no step lost or doubled at any block size");
        {
            std::vector<int64_t> reference;
            for (int blockSize : { 512, 0, 1, 7, 6000 })
            {
                jung::Clock clock;
                clock.prepare (sr);
                jung::PatternPlayer player;
                player.play (&pattern16, 0.0);
                const double pps = 174.0 / (60.0 * 48000.0);
                const auto played = runSequencer (clock, player, 4 * 66207, blockSize,
                                                  [&] (int64_t s) { return playingAt ((double) s * pps, 174.0, 4, 4, true); }, noop);
                std::vector<int64_t> samples;
                for (const auto& p : played)
                    samples.push_back (p.sample);
                same ((int) samples.size(), 64, "block size " + std::to_string (blockSize));
                if (reference.empty())
                    reference = samples;
                check (samples == reference, "same samples at block size " + std::to_string (blockSize));
            }
            same (reference.size() > 5 ? reference[5] : (int64_t) 0,
                  (int64_t) std::ceil (5 * 0.25 * 60.0 * 48000.0 / 174.0), "the first sample at or after the step");
        }

        section ("A host loop (one bar, 3 times) replays the pattern, no doubles or gaps");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            const auto played = runSequencer (clock, player, 3 * 96000, 480,
                                              [] (int64_t s) { return playingAt ((double) (s % 96000) / 24000.0, 120.0, 4, 4, true); }, noop);
            bool ok = played.size() == 48;
            for (size_t i = 0; i < played.size() && ok; ++i)
                ok = played[i].sample == (int64_t) (i / 16) * 96000 + (int64_t) (i % 16) * 6000;
            check (ok, std::to_string (played.size()) + " events");
        }

        section ("Tempo change: steps follow the host's ppq (120 -> 174 bpm)");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            // 120 bpm for the first bar (96000 samples), then 174 bpm.
            auto host = [] (int64_t s)
            {
                const double ppq = s < 96000 ? (double) s / 24000.0 : 4.0 + (double) (s - 96000) * 174.0 / (60.0 * 48000.0);
                return playingAt (ppq, s < 96000 ? 120.0 : 174.0);
            };
            const auto played = runSequencer (clock, player, 96000 + 66207, 256, host, noop);
            same ((int) played.size(), 32, "events");
            const double step174 = 0.25 * 60.0 / 174.0 * 48000.0;   // 4137.9 samples
            bool ok = played.size() == 32;
            for (size_t i = 17; i < played.size() && ok; ++i)
                ok = std::abs ((double) (played[i].sample - played[i - 1].sample) - step174) <= 1.0;
            check (ok, "174 bpm spacing");
        }

        section ("Meter 3/4: a 4/4 pattern is cut to 3 beats per bar");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            const auto played = runSequencer (clock, player, 3 * 72000, 512,
                                              [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 3, 4); }, noop);
            bool ok = played.size() == 36;
            for (size_t i = 0; i < played.size() && ok; ++i)
                ok = played[i].sample == (int64_t) i * 6000 && played[i].velocity == (float) (i % 12 + 1) / 16.0f;
            check (ok, std::to_string (played.size()) + " events");
        }

        section ("Meter 5/4: the pattern's last beat repeats to fill beat 5");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            const auto played = runSequencer (clock, player, 2 * 120000, 512,
                                              [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 5, 4); }, noop);
            bool ok = played.size() == 40;
            for (size_t i = 0; i < played.size() && ok; ++i)
            {
                const int k = (int) (i % 20);
                const int step = k < 16 ? k : 12 + (k - 16);
                ok = played[i].sample == (int64_t) i * 6000 && played[i].velocity == (float) (step + 1) / 16.0f;
            }
            check (ok, std::to_string (played.size()) + " events");
        }

        section ("Meter 7/8: 3.5 quarter notes per bar, the rest of the pattern is cut");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 0.0);
            const auto played = runSequencer (clock, player, 2 * 84000, 700,
                                              [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 7, 8, true); }, noop);
            same ((int) played.size(), 28, "events");
            if (played.size() == 28)
                same (played[14].sample, (int64_t) 84000, "bar 2 starts after 3.5 beats");
        }

        section ("A 2-bar pattern alternates its bars with the host's bar number");
        {
            jung::Pattern two;
            two.bars = 2;
            two.steps = { { 0.0, 0, 1.0f, -1 }, { 4.0, 1, 1.0f, -1 } };
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&two, 0.0);
            // Start the host at bar 3 (odd): the pattern's second bar must play first.
            const auto played = runSequencer (clock, player, 4 * 96000, 512,
                                              [] (int64_t s) { return playingAt (12.0 + (double) s / 24000.0, 120.0, 4, 4, true); }, noop);
            bool ok = played.size() == 4;
            for (size_t i = 0; i < played.size() && ok; ++i)
                ok = played[i].voice == (i % 2 == 0 ? 1 : 0);
            check (ok, "bars alternate");
        }

        section ("Launch mid-bar: the pattern joins at the bar position, earlier steps skipped");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            player.play (&pattern16, 1.5);
            const auto played = runSequencer (clock, player, 96000, 512,
                                              [] (int64_t s) { return playingAt ((double) s / 24000.0); }, noop);
            same ((int) played.size(), 10, "events");
            if (! played.empty())
            {
                same (played[0].sample, (int64_t) 36000, "first");
                check (played[0].velocity == 7.0f / 16.0f, "step 7 of the bar");
            }
        }

        section ("Host stopped: a key press starts the internal clock at bar 1, beat 1");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::PatternPlayer player;
            jung::HostInfo stopped;   // playing = false, 120 bpm, 4/4
            const auto played = runSequencer (clock, player, 96000, 512, [&] (int64_t) { return stopped; },
                                              [&] (int64_t s, int n, const jung::BlockTime& t)
                                              {
                                                  if (s <= 1000 && 1000 < s + n && ! t.running)
                                                  {
                                                      const auto started = clock.startInternal ((int) (1000 - s));
                                                      player.play (&pattern16, started.ppqAt ((double) (1000 - s)));
                                                  }
                                              });
            bool ok = played.size() == 16;
            for (size_t i = 0; i < played.size() && ok; ++i)
                ok = played[i].sample == 1000 + (int64_t) i * 6000 && played[i].velocity == (float) (i + 1) / 16.0f;
            check (ok, std::to_string (played.size()) + " events");
        }

        section ("Clock: transport start/stop detection, bar from ppq when the host gives none");
        {
            jung::Clock clock;
            clock.prepare (sr);
            auto t = clock.advance (playingAt (9.0, 120.0, 3, 4), 512);
            check (clock.didTransportStart(), "start");
            same (t.barStartPpq, 9.0, "bar start");
            same (t.barIndex, (int64_t) 3, "bar index");
            t = clock.advance (playingAt (10.5, 120.0, 7, 8), 512);
            same (t.barLengthPpq, 3.5, "7/8 bar");
            same (t.beatLengthPpq, 0.5, "7/8 beat");
            same (t.barIndex, (int64_t) 3, "bar index");
            clock.advance (jung::HostInfo {}, 512);
            check (clock.didTransportStop(), "stop");
            check (! clock.getBlockTime().running, "no internal clock after a transport stop");
        }
    }
};

//==============================================================================
// M4 through the engine, with a host transport. Note 72 (C4) is a pattern key.
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

struct SequencerProcessorSuite final : Suite
{
    SequencerProcessorSuite() : Suite ("Sequencer in the plugin", "M4") {}

    void run() override
    {
        section ("A pattern key while Logic plays starts the pattern; Stop ends it");
        {
            Transport head;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            const auto playing = render (p, { { 0.1, patternKeyVoice } }, 2.0);
            check (rmsOf (playing, 0, 1.0, 2.0) > 0.01, "pattern plays");
            head.playing = false;
            const auto stopped = render (p, {}, 2.0, 512, false);
            same (peak (stopped, 0, 2, 1.2, 2.0), 0.0f, "silent after the tails");
        }

        section ("A pattern key while Logic is stopped plays at once (internal clock)");
        {
            Transport head;
            head.playing = false;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            const auto out = render (p, { { 0.2, patternKeyVoice } }, 1.5);
            same (peak (out, 0, 2, 0.0, 0.2), 0.0f, "nothing before the key");
            check (peak (out, 0, 2, 0.2, 0.2 + 100.0 / sr) > 0.0f, "bar 1 beat 1 at the key's sample");
            check (rmsOf (out, 0, 1.0, 1.5) > 0.01, "keeps playing while the key is held");
        }

        section ("Logic stopped: after more than 600 ms with no key down, a key starts again at bar 1, beat 1");
        {
            // 120 bpm (a beat = 0.5 s). Key at 0, released at 0.6 s (the pattern stops at 1.0 s).
            auto firstHitAfter = [] (double pressAgain, double after, std::vector<Hit> extra = {})
            {
                Transport head;
                head.playing = false;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::endOnOne, 0.0f);   // 0.61.0: the stop on the next beat this test is about
                std::vector<jung::JungEngine::TriggerRecord> log;
                p.engine.testTriggerLog = &log;
                std::vector<Hit> hits { { 0.0, patternKeyVoice }, { 0.6, patternKeyVoice, 0.0f }, { pressAgain, patternKeyVoice } };
                hits.insert (hits.end(), extra.begin(), extra.end());
                render (p, hits, pressAgain + 1.0);
                p.engine.testTriggerLog = nullptr;
                for (const auto& r : log)
                    if (r.sample >= (int64_t) (after * sr))
                        return (double) r.sample / sr;
                return -1.0;
            };
            near (firstHitAfter (1.3, 1.2), 1.3, 1.0 / sr, "0.7 s quiet: starts on the key's sample");
            near (firstHitAfter (1.1, 1.05), 1.5, 1.0 / sr, "0.5 s quiet: joins the running clock's next beat");
            // A direct-play note held in between counts as a key down: no restart.
            near (firstHitAfter (1.3, 1.2, { { 0.7, 7, 0.8f }, { 1.0, 7, 0.0f } }), 1.5, 1.0 / sr, "only 0.3 s quiet");
        }

        section ("Direct-play notes still work while a pattern runs");
        {
            TestJung p;
            p.setLayout (false);
            p.setVoice (7, jung::id::level, 6.0f);
            p.engine.selectFactoryGroove ("classic-jungle");   // pattern 1 has no voice-8 hit in its first bar
            const auto with = render (p, { { 0.0, patternKeyVoice }, { 0.5, 7 } }, 1.0);
            TestJung q;
            q.setLayout (false);
            q.setVoice (7, jung::id::level, 6.0f);
            q.engine.selectFactoryGroove ("classic-jungle");   // pattern 1 has no voice-8 hit in its first bar
            const auto without = render (q, { { 0.0, patternKeyVoice } }, 1.0);
            check (rmsOf (with, 0, 0.5, 0.9) > 1.2 * rmsOf (without, 0, 0.5, 0.9), "the sub kick adds to the pattern");
        }

        section ("Pattern playback is identical whatever the block sizes");
        {
            Transport headA, headB;
            TestJung a, b;
            a.transport = &headA;
            b.transport = &headB;
            a.setLayout (false);
            b.setLayout (false);
            b.loadState (a.saveState());   // share the variation seed, as a reloaded song does
            const auto x = render (a, { { 0.05, patternKeyVoice } }, 3.0, 512);
            const auto y = render (b, { { 0.05, patternKeyVoice } }, 3.0, 0);
            bool identical = true;
            for (int ch = 0; ch < 2 && identical; ++ch)
                for (int n = 0; n < x.frames() && identical; ++n)
                    identical = x.at (ch, n) == y.at (ch, n);
            check (identical, "identical");
            writeWav (x, "m4_test_pattern_174bpm.wav");
        }
    }
};

//==============================================================================
// M5: Grooves, the parser and the launcher.
struct GrooveSuite final : Suite
{
    GrooveSuite() : Suite ("Grooves", "M5") {}

    void run() override
    {
        section ("Grid format: velocities, positions, accents, layers, slices");
        {
            std::string error;
            const auto g = jung::parseGroove (R"({ "id": "t", "name": "T", "resolution": 8, "patterns": [
                { "name": "One", "bars": 1, "lanes": { "1": "X.x.|o.g.", "3+": ".x......", "8": "....x...", "8s": "....a..." } } ] })", error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                const auto& steps = g->patterns[0].steps;
                same ((int) steps.size(), 6, "steps");
                same (steps[0].pos, 0.0, "first position");
                check (steps[0].accent && steps[0].velocity == 1.0f && steps[0].voice == 0, "X = accent");
                check (steps[1].layer == 1 && steps[1].voice == 2 && steps[1].pos == 0.5, "3+ = layer 1 of voice 3");
                check (steps[2].pos == 1.0 && steps[2].velocity == 0.8f && ! steps[2].accent, "x");
                check (steps[3].pos == 2.0 && steps[3].velocity == 0.6f, "o");
                check (steps[4].voice == 7 && steps[4].slice == 10, "slice 'a' = 10");
                check (steps[5].pos == 3.0 && steps[5].velocity == 0.35f, "g");
                same (g->patterns[1].name, std::string ("(empty)"), "an absent pattern");
                check (g->patterns[11].steps.empty(), "pattern 12 empty");
            }
        }

        section ("Parser errors are reported, not crashed on");
        {
            auto fails = [&] (const std::string& json, const std::string& expectedPart)
            {
                std::string error;
                const bool failed = jung::parseGroove (json, error) == nullptr;
                check (failed && jung::text::contains (error, expectedPart), "expected an error with \"" + expectedPart + "\", got: " + error);
            };
            fails ("{ nope", "JSON");
            fails (R"({ "name": "N", "patterns": [] })", "id");
            fails (R"({ "id": "i", "name": "N", "patterns": [ { "lanes": { "1": "X..." } } ] })", "expected 16");
            fails (R"({ "id": "i", "name": "N", "patterns": [ { "lanes": { "1": "X..Y............" } } ] })", "unknown character");
            fails (R"({ "id": "i", "name": "N", "patterns": [ { "lanes": { "9": "X..............." } } ] })", "bad lane");
            fails (R"({ "id": "i", "name": "N", "meter": [4, 3], "patterns": [ { "lanes": {} } ] })", "meter");
        }

        section ("The 8 factory Grooves parse, with 12 non-empty patterns each");
        {
            const auto& factory = jung::factoryGrooves();
            same ((int) factory.size(), JUNG_LOCAL_PRESETS ? 17 : 15, "factory Grooves");   // 1.7.1: the Jungle OG Grooves come with their add-on pack   // 0.107.0 / 0.108.0: the Jungle OG Grooves; 0.105.0: Specta Funk; 0.100.0: Pushy II; 0.97.0: Produce II; 0.85.0: Cool Cat; 0.66.0: Brand New Bag, Meter Maid; 0.25.0 removed P34 and P54; 0.33.0 added the two dubstep Grooves; 0.53.0 Produce; 0.55.0 Big Apple, Tower of Shower
            std::vector<std::string> ids;
            for (const auto& f : factory)
            {
                std::string error;
                const auto g = jung::parseGroove (f.json, error);
                check (g != nullptr, f.id + ": " + error);
                if (g == nullptr)
                    continue;
                if (f.id.rfind ("og-", 0) != 0)   // (the private pack's Grooves: its own tests)
                    ids.push_back (f.id);
                int layered = 0;
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    const auto& p = g->patterns[(size_t) i];
                    check (! p.steps.empty(), f.id + " pattern " + std::to_string (i + 1) + " is empty");
                    for (const auto& s : p.steps)
                    {
                        check (s.voice >= 0 && s.voice < 8, "voice in range");
                        layered += s.layer > 0 ? 1 : 0;
                    }
                }
                check (layered > 0, f.id + " has density layers for aftertouch");
            }
            same (jung::text::join (ids, ","), std::string (JUNG_LOCAL_PRESETS
                      ? "classic-jungle,twostep,jungle,halftime,rollers,pushy,dubstep,riddim,produce,produce2,bigapple,tower,brandnewbag,metermaid,coolcat,pushy2,spector"
                      : "classic-jungle,twostep,jungle,halftime,rollers,pushy,dubstep,riddim,produce,bigapple,tower,brandnewbag,metermaid,coolcat,spector"), "ids");
            check (jung::findFactoryGroove ("jungle") != nullptr && jung::findFactoryGroove ("nope") == nullptr, "findFactoryGroove");
        }
    }
};

struct LauncherSuite final : Suite
{
    LauncherSuite() : Suite ("Pattern launch", "M5") {}

    void run() override
    {
        const auto groove = testGroove();
        auto host120 = [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 4, 4, true); };   // 1 beat = 24000
        auto noop = [] (int64_t) {};
        auto fresh = [&] (jung::Clock& clock, jung::Launcher& launcher)
        {
            clock.prepare (sr);
            launcher.setGroove (groove.get());
        };

        section ("Pitch classes: every C from the lowest key up is pattern 1, ... B is 12");
        {
            jung::Launcher l;
            same (jung::Launcher::patternForNote (60), 0, "C3");
            same (jung::Launcher::patternForNote (61), 1, "C#3");
            same (jung::Launcher::patternForNote (71), 11, "B3");
            same (jung::Launcher::patternForNote (72), 0, "C4");
            same (jung::Launcher::patternForNote (120), 0, "C8");
            check (l.isPatternKey (60) && ! l.isPatternKey (59), "default lowest key 60 (C3)");
            l.setLowestKey (48);
            check (l.isPatternKey (48) && jung::Launcher::patternForNote (50) == 2, "D2 = pattern 3");
        }

        section ("The spec's example: a note on beat 3 plays beats 3-4, then bar 1 from beat 1");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            const auto played = runLauncher (clock, launcher, 2 * 96000, 0, host120, { { 48000, 60 } }, noop);
            const auto seq = patternSteps (played);
            same (played.empty() ? (int64_t) -1 : played[0].sample, (int64_t) 48000, "starts on beat 3");
            same (joined (seq, 0, 8), std::string ("1.9 1.10 1.11 1.12 1.13 1.14 1.15 1.16"), "beats 3-4");
            same (partAt (seq, 8), std::string ("1.1"), "next bar from beat 1");
            same (played.size() > 8 ? played[8].sample : 0, (int64_t) 96000, "at the bar");
            same ((int) seq.size(), 24, "steps");
        }

        section ("A note just after a beat waits for the next beat (no late tolerance)");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            const auto played = runLauncher (clock, launcher, 96000, 512, host120, { { 48000 + 240, 60 } }, noop);
            check (! played.empty() && played[0].sample == 72000 && patternSteps (played)[0] == "1.13", "beat 4");
        }

        section ("Switching: the old pattern plays until the next beat, then the new one joins in phase");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            // pattern 1 from 0; D (pattern 3) at ppq 5.3 -> switch at ppq 6 = bar 2, beat 3
            const auto played = runLauncher (clock, launcher, 2 * 96000, 0, host120,
                                             { { 0, 60 }, { (int64_t) (5.3 * 24000), 62 } }, noop);
            const auto seq = patternSteps (played);
            same (partAt (seq, 23), std::string ("1.8"), "pattern 1 until beat 3");
            same (partAt (seq, 24), std::string ("3.9"), "pattern 3 from its step 9");
            same (played.size() > 24 ? played[24].sample : 0, (int64_t) 6 * 24000, "at the beat");
            same ((int) seq.size(), 32, "steps");
        }

        section ("Host playing: a release stops on the next beat; the same key again while held changes nothing");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            const auto released = runLauncher (clock, launcher, 2 * 96000, 512, host120, { { 0, 64 }, { 1000, 64, false } }, noop);
            same (joined (patternSteps (released)), std::string ("5.1 5.2 5.3 5.4"), "one beat, then silence");

            jung::Clock clock2;
            jung::Launcher launcher2;
            fresh (clock2, launcher2);
            const auto held = runLauncher (clock2, launcher2, 2 * 96000, 512, host120, { { 0, 64 }, { 30000, 64 } }, noop);
            same ((int) held.size(), 32, "two full bars of pattern 5");
        }

        section ("Gate: release returns to a still-held key, then stops on the next beat");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            // hold C (1); press E (5) at 0.5 beat; release E at 1.5 beats; release C at 2.5 beats
            const auto played = runLauncher (clock, launcher, 96000, 0, host120,
                                             { { 0, 60 }, { 12000, 64 }, { 36000, 64, false }, { 60000, 60, false } }, noop);
            same (joined (patternSteps (played)), std::string ("1.1 1.2 1.3 1.4 5.5 5.6 5.7 5.8 1.9 1.10 1.11 1.12"), "steps");
        }

        section ("Transport stop silences at once and forgets held keys");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            auto host = [] (int64_t s)
            {
                if (s >= 48000) return jung::HostInfo {};   // stopped at beat 3
                return playingAt ((double) s / 24000.0);
            };
            const auto played = runLauncher (clock, launcher, 96000, 480, host, { { 0, 60 } }, noop);
            same ((int) played.size(), 8, "steps");
            check (! launcher.getPlayer().isPlaying(), "stopped");
        }

        section ("Changing the Groove keeps the pattern number and its position");
        {
            const auto other = testGroove (100);
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            const auto played = runLauncher (clock, launcher, 96000, 480, host120, { { 0, 63 } },
                                             [&] (int64_t s) { if (s == 48000) launcher.setGroove (other.get()); });
            same ((int) played.size(), 16, "steps");
            if (played.size() == 16)
                check (played[7].slice == 3 && played[8].slice == 103, "pattern 4 of the old Groove, then of the new");
        }

        section ("Host stopped: a key starts the pattern at once, on its sample");
        {
            jung::Clock clock;
            jung::Launcher launcher;
            fresh (clock, launcher);
            const auto played = runLauncher (clock, launcher, 96000, 512, [] (int64_t) { return jung::HostInfo {}; },
                                             { { 1000, 66 } }, noop);
            check (! played.empty() && played[0].sample == 1000 && patternSteps (played)[0] == "7.1", "at once");
            same ((int) played.size(), 16, "steps");
        }

        section ("Density layers are skipped until the level allows them (for M7)");
        {
            std::string error;
            const auto g = jung::parseGroove (R"({ "id": "d", "name": "D", "patterns": [ { "lanes": {
                "3": "x.x.x.x.x.x.x.x.", "3+": ".x.x.x.x.x.x.x.x" } } ] })", error);
            for (int level : { 0, 1 })
            {
                jung::Clock clock;
                jung::Launcher launcher;
                clock.prepare (sr);
                launcher.setGroove (g.get());
                launcher.getPlayer().setDensityLevel (level);
                const auto played = runLauncher (clock, launcher, 96000, 512, host120, { { 0, 60 } }, noop);
                same ((int) played.size(), level == 0 ? 8 : 16, "level " + std::to_string (level));
            }
        }
    }
};

struct GroovePluginSuite final : Suite
{
    GroovePluginSuite() : Suite ("Grooves in the plugin", "M5") {}

    void run() override
    {
        section ("The state saves the Groove with a full copy, which wins over the factory one");
        {
            using jung::text::replaced;
            TestJung a;
            check (a.engine.selectFactoryGroove ("halftime"), "halftime");
            const auto blob = a.saveState();
            auto parsed = jung::xml::fromBinary (blob.data(), blob.size());
            check (parsed.has_value(), "the state reads back");
            if (! parsed)
                return;
            auto& tree = *parsed;
            auto* groove = tree.child (jung::state::grooveTag);
            check (groove != nullptr, "GROOVE");
            if (groove == nullptr)
                return;
            same (groove->get (jung::state::idAttr), std::string ("halftime"), "id");
            const auto copy = jung::state::unpackText (groove->get (jung::state::jsonGzAttr));
            check (jung::text::contains (copy, "\"Halftime\""), "the copy");
            check (! groove->has (jung::state::jsonAttr), "0.25.0: only the packed copy is written");
            check (blob.size() < 28 * 1024, "packed: " + std::to_string (blob.size()) + " bytes");   // 0.29.0: + the bass lines

            // A song saved with an older, edited copy: that copy is what plays.
            // 0.106.0: the copy differs in content (its tempo), not only its name: a name-only difference is a rename (below)
            groove->set (jung::state::jsonGzAttr,
                         jung::state::packText (replaced (replaced (copy, "\"Halftime\"", "\"Halftime (old)\""), "\"bpm\": 170", "\"bpm\": 171")));
            TestJung b;
            b.loadState (jung::xml::toBinary (tree));
            same (b.engine.getGrooves().getName(), std::string ("Halftime (old)"), "the song's copy");

            // A song from before 0.25.0: the copy as plain JSON.
            {
                auto old = tree;
                auto* og = old.child (jung::state::grooveTag);
                removeAttribute (*og, jung::state::jsonGzAttr);
                og->set (jung::state::jsonAttr, replaced (replaced (copy, "\"Halftime\"", "\"Halftime (plain)\""), "\"bpm\": 170", "\"bpm\": 171"));
                TestJung o;
                o.loadState (jung::xml::toBinary (old));
                same (o.engine.getGrooves().getName(), std::string ("Halftime (plain)"), "a plain copy");
            }

            // 0.106.0: a copy that differs only in its name (saved before a factory rename): the factory Groove, not edited
            {
                auto renamed = tree;
                renamed.child (jung::state::grooveTag)->set (jung::state::jsonGzAttr,
                    jung::state::packText (replaced (copy, "\"Halftime\"", "\"Halftime Before\"")));
                TestJung r;
                r.loadState (jung::xml::toBinary (renamed));
                same (r.engine.getGrooves().getName(), std::string ("Halftime"), "the factory's (new) name");
                check (! r.engine.grooveEdited.load(), "a rename is not an edit");
            }

            // No copy and an unknown ID: the default Groove.
            groove->set (jung::state::jsonGzAttr, "");
            groove->set (jung::state::idAttr, "gone");
            TestJung c;
            check (c.engine.selectFactoryGroove ("rollers"), "rollers");
            c.loadState (jung::xml::toBinary (tree));
            same (c.engine.getGrooves().getId(), jung::factoryGrooves().front().id, "the default Groove");
        }

        section ("Releasing the key stops the pattern on the next beat: Logic playing or stopped, even a song saved with Latch");
        {
            for (bool playing : { true, false })
                for (float savedKeyMode : { 1.0f, 0.0f })   // 0 = Latch, as songs saved before 0.13.0 have it
                {
                    Transport head;
                    head.playing = playing;
                    TestJung p;
                    p.transport = &head;
                    p.setLayout (false);
                    p.set (jung::id::keyMode, savedKeyMode);
                    // note 72 on at 0.1 s, off at 1.0 s (Hit with velocity 0 = note-off)
                    const auto out = render (p, { { 0.1, patternKeyVoice }, { 1.0, patternKeyVoice, 0.0f } }, 3.5);
                    const std::string what = std::string (playing ? "playing" : "stopped") + (savedKeyMode < 0.5f ? ", Latch" : "");
                    check (peak (out, 0, 2, 0.4, 0.9) > 0.02, "plays while held: " + what);
                    same (peak (out, 0, 2, 2.6, 3.5), 0.0f, "silent after the next beat and the tails: " + what);
                    check (p.engine.playingPattern.load() == -1, what);
                }
        }

        section ("Every pattern of every factory Groove plays cleanly, in 4/4, 3/4, 5/4 and 7/4 (WAVs per Groove)");
        for (const auto& f : jung::factoryGrooves())
        for (auto [num, den] : { std::pair { 4, 4 }, std::pair { 3, 4 }, std::pair { 5, 4 }, std::pair { 7, 4 }, std::pair { 7, 8 }, std::pair { 5, 8 } })
        {
            Transport head;
            head.bpm = 174.0;
            head.numerator = num;
            head.denominator = den;
            const std::string id = f.id + (num == 4 && den == 4 ? std::string() : "_" + std::to_string (num) + "-" + std::to_string (den));
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.set (jung::id::varAmount, 0.0f);   // as written: a random seed could thin a sparse pattern below the check
            p.set (jung::id::masterVolume, 0.0f);   // 0.60.0: the Groove at unity (Pushy's preset master is +4 dB)
            check (p.engine.selectFactoryGroove (f.id), id);
            const double bar = num * 4.0 / den * 60.0 / 174.0;
            std::vector<Hit> keys;
            for (int i = 0; i < jung::numPatterns; ++i)
                keys.push_back ({ i * 2 * bar, patternKeyVoice + i });   // each pattern for 2 bars
            const auto out = render (p, keys, jung::numPatterns * 2 * bar + 1.0);
            const float pk = peak (out, 0, 2);
            check (allFinite (out) && pk < 1.0f, id + " peak " + jung::text::fixed (pk, 3));
            for (int i = 0; i < jung::numPatterns; ++i)
                check (rmsOf (out, 0, i * 2 * bar + 0.05, (i + 1) * 2 * bar) > 0.003,   // Rollers "Hats Only" on the Pushy kit: 0.0049
                       id + " pattern " + std::to_string (i + 1) + " is audible: rms " + jung::text::fixed (rmsOf (out, 0, i * 2 * bar + 0.05, (i + 1) * 2 * bar), 4));
            note (id + ": peak " + jung::text::fixed (pk, 3));
            writeWav (out, "grooves/" + id + "_patterns_1-12.wav");
        }
    }
};

SequencerSuite sequencerSuite;
SequencerProcessorSuite sequencerProcessorSuite;
GrooveSuite grooveSuite;
LauncherSuite launcherSuite;
GroovePluginSuite groovePluginSuite;
} // namespace
