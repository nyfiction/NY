// Polyrhythm (0.8.0 / 0.9.0 / 0.11.0) and meters (0.25.0) (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Seq/GrooveModel.h"
#include "../../Source/Seq/VariationStore.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

// (The old LogicFeedbackTests' helpers.) Two voices: snare (voice 2, 0.8) on 4 off-beat 16ths, hats (voice 3, 0.6) on 8ths.
jung::Groove styleGroove (jung::PressureStyle style)
{
    jung::Groove g;
    g.id = "styles";
    g.name = "Styles";
    auto& p = g.patterns[0];
    p.pressure = style;
    for (int i = 0; i < 4; ++i)
        p.steps.push_back ({ i * 1.0 + 0.25, 1, 0.8f, -1, 0, false });
    for (int i = 0; i < 8; ++i)
        p.steps.push_back ({ i * 0.5, 2, 0.6f, -1, 0, false });
    std::stable_sort (p.steps.begin(), p.steps.end(), [] (const auto& a, const auto& b) { return a.pos < b.pos; });
    return g;
}

// At 120 bpm, 48 kHz (24000 samples per beat), from song bar 1, in `numerator`/4.
std::vector<Played> playOneBar (const jung::Groove& g, int level, int poly = 0, int bars = 1, int numerator = 4, int key = 60)
{
    jung::Clock clock;
    clock.prepare (48000.0);
    jung::Launcher launcher;
    launcher.setGroove (&g);
    launcher.getPlayer().setDensityLevel (level);
    launcher.getPlayer().setPolyLevel (poly);
    return runLauncher (clock, launcher, (int64_t) bars * numerator * 24000, 0,
                        [numerator] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, numerator, 4, true); },
                        { { 0, key } }, [] (int64_t) {});
}

struct PolyrhythmSuite final : Suite
{
    PolyrhythmSuite() : Suite ("Pressure: polyrhythm levels", "R6") {}

    void run() override
    {
        section ("Defaults: level 1 at 40 %, level 2 at 80 % (0.37.0); the mod wheel defaults to Up = busier");
        {
            TestJung p;
            near (p.get (jung::id::patThreshold), 0.40f, 0.002f);
            near (p.get (jung::id::patPolyThreshold), 0.80f, 0.002f);
            same ((int) p.get (jung::id::modWheelMode), 1);
        }

        // Two voices (see styleGroove): snare (voice 2, 0.8) on 4 off-beat 16ths,
        // hats (voice 3, 0.6) on 8ths; plus an accented kick on beats 1 and 3.
        auto groove = [] (jung::PressureStyle style, jung::PolyKind poly)
        {
            auto g = styleGroove (style);
            auto& p = g.patterns[0];
            p.poly = poly;
            p.steps.push_back ({ 0.0, 0, 1.0f, -1, 0, true });
            p.steps.push_back ({ 2.0, 0, 1.0f, -1, 0, true });
            std::stable_sort (p.steps.begin(), p.steps.end(), [] (const auto& a, const auto& b) { return a.pos < b.pos; });
            return g;
        };
        auto positions = [] (const std::vector<Played>& played, int voice)
        {
            std::vector<double> beats;   // in beats from the bar start (120 bpm, 48 kHz: 24000 samples)
            for (const auto& e : played)
                if (e.voice == voice && e.sample < 96000)
                    beats.push_back ((double) e.sample / 24000.0);
            return beats;
        };
        auto onGrid = [] (const std::vector<double>& beats, double d)
        {
            for (double b : beats)
                if (std::abs (b * d - std::round (b * d)) > 1.0e-3)
                    return false;
            return true;
        };

        section ("Level 1, triplets: the accented backbone stays; hats become 3 per beat; other hits snap to triplets");
        {
            const auto g = groove (jung::PressureStyle::busy, jung::PolyKind::triplets);
            const auto played = playOneBar (g, 0, 1);
            const auto kicks = positions (played, 0), snares = positions (played, 1), hats = positions (played, 2);
            same ((int) kicks.size(), 2);
            if (kicks.size() == 2)
            {
                near (kicks[0], 0.0, 1.0e-6);
                near (kicks[1], 2.0, 1.0e-6);
            }
            same ((int) hats.size(), 12, "3 per beat");
            check (onGrid (hats, 3) && onGrid (snares, 3), "on the triplet grid");
            same ((int) snares.size(), 4);
            if (! snares.empty())
                near (snares[0], 1.0 / 3.0, 1.0e-3);   // 16th 2 of beat 1 -> 2nd triplet
            check (! onGrid (positions (playOneBar (g, 0, 0), 1), 3), "level 0 is straight");
        }

        section ("Level 1, quintuplets: 5 hats per beat; a rolls pattern does not also roll");
        {
            const auto g = groove (jung::PressureStyle::rolls, jung::PolyKind::quintuplets);
            const auto played = playOneBar (g, 2, 1);
            const auto hats = positions (played, 2), snares = positions (played, 1);
            same ((int) hats.size(), 20, "5 per beat");
            check (onGrid (hats, 5) && onGrid (snares, 5));
            same ((int) snares.size(), 4, "no x4 rolls on top");
        }

        // Positions in beats from the start of song bar `bar` (0-based), `beatsPerBar` per bar.
        auto inBar = [] (const std::vector<Played>& played, int voice, int bar, int beatsPerBar)
        {
            std::vector<double> beats;
            for (const auto& e : played)
            {
                const double b = (double) e.sample / 24000.0 - bar * beatsPerBar;
                if (e.voice == voice && b >= -1.0e-9 && b < beatsPerBar - 1.0e-9)
                    beats.push_back (b);
            }
            return beats;
        };

        section ("Level 2, triplets: kicks and snares on big triplets (3 per 2 beats), hats as level 1");
        {
            const auto g = groove (jung::PressureStyle::busy, jung::PolyKind::triplets);
            const auto played = playOneBar (g, 0, 2, 4);
            const auto kicks = inBar (played, 0, 0, 4), snares = inBar (played, 1, 0, 4), hats = inBar (played, 2, 0, 4);
            same ((int) hats.size(), 12);
            check (onGrid (kicks, 1.5) && onGrid (snares, 1.5), "every 2/3 beat");
            same ((int) snares.size(), 4);
            if (snares.size() == 4)   // 0.25 -> 0, 1.25 -> 1 1/3, 2.25 -> 2, 3.25 -> 3 1/3
                check (std::abs (snares[1] - 4.0 / 3.0) < 1.0e-3 && std::abs (snares[3] - 10.0 / 3.0) < 1.0e-3);
            // The 4th bar: across the whole bar (half-note triplets); one hit per voice and slot.
            const auto kicks4 = inBar (played, 0, 3, 4), snares4 = inBar (played, 1, 3, 4);
            check (onGrid (kicks4, 0.75) && onGrid (snares4, 0.75), "every 4/3 beat");
            same ((int) snares4.size(), 3);
            same ((int) inBar (played, 2, 3, 4).size(), 12, "hats unchanged");
        }

        section ("Level 2, quintuplets: big 5s (5 per 2 beats); in 3/4 the 4th bar is a hemiola (2 over 3)");
        {
            const auto g = groove (jung::PressureStyle::busy, jung::PolyKind::quintuplets);
            const auto played = playOneBar (g, 0, 2, 1);
            check (onGrid (inBar (played, 1, 0, 4), 2.5), "every 2/5 beat");
            same ((int) inBar (played, 2, 0, 4).size(), 20);

            auto g3 = groove (jung::PressureStyle::busy, jung::PolyKind::triplets);   // the same hits, in 3/4
            auto& p3 = g3.patterns[0];
            p3.numerator = 3;
            p3.steps.erase (std::remove_if (p3.steps.begin(), p3.steps.end(), [] (const auto& st) { return st.pos >= 3.0 - 1.0e-9; }),
                            p3.steps.end());
            const auto played3 = playOneBar (g3, 0, 2, 4, 3);
            const auto k1 = inBar (played3, 0, 0, 3), k4 = inBar (played3, 0, 3, 3);
            same ((int) k4.size(), 2);
            if (k4.size() == 2)   // kicks on 1 and 3 -> 1 and the dotted-quarter "and of 2"
                check (std::abs (k4[0]) < 1.0e-6 && std::abs (k4[1] - 1.5) < 1.0e-3, shown (k4[1]));
            check (containsPosition (k1, 2.0), "a regular 3/4 bar keeps beat 3 (spans of 2 + 1 beats)");
        }

        section ("Through the plugin: level 1 (pressure 0.6) bends a break's hats; level 2 (full) also the kicks and snares");
        {
            auto run = [&] (int pressure, int pattern)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.set (jung::id::pressIntensity, 0.0f);   // Triplets alone (1.10.0)
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.engine.selectFactoryGroove ("twostep");
                std::vector<jung::JungEngine::TriggerRecord> log;
                p.engine.testTriggerLog = &log;
                render (p, { { 0.0, patternKeyVoice + pattern - 1 }, { 0.0, 0, 1.0f, pressure } }, 6.0);
                p.engine.testTriggerLog = nullptr;
                // in bars 2-3 (s 2..6): closed hats off the 16th grid; kicks/snares off the big-triplet grid
                std::pair<int, int> off { 0, 0 };
                for (const auto& r : log)
                {
                    const double beat = (double) r.sample / 24000.0;
                    if (r.sample < 96000 || r.sample >= 288000)
                        continue;
                    if (r.voice == 2 && std::abs (beat * 4.0 - std::round (beat * 4.0)) > 1.0e-3)
                        ++off.first;
                    if ((r.voice == 0 || r.voice == 1) && std::abs (beat * 1.5 - std::round (beat * 1.5)) > 1.0e-3)
                        ++off.second;
                }
                return off;
            };
            // Verse 1: kicks and snares; Break 4 (the same 8th hats): the hats pulse in triplets.
            const auto none = run (0, 1), one = run (76, 1), two = run (127, 1);
            const int breakHats = run (76, 12).first, verseHats = one.first;
            note ("  off-grid hats / kicks+snares off big triplets: 0 -> " + std::to_string (none.first) + "/" + std::to_string (none.second)
                  + ", 0.6 -> " + std::to_string (one.first) + "/" + std::to_string (one.second)
                  + ", 1.0 -> " + std::to_string (two.first) + "/" + std::to_string (two.second));
            same (none.first, 0);
            check (breakHats >= 8, "a break's hats pulse in triplets");
            same (verseHats, 0, "Verse 1's 8th-note hats stay as written");
            same (two.first, 0);
            check (one.second > 0, "level 1: the backbone is still straight");
            same (two.second, 0, "level 2: every kick and snare on big triplets");
        }

        section ("Verses and choruses keep their hats and ride, swung; breaks pulse in tuplets");
        {
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("twostep")->json, error);
            auto hats = [&] (const std::vector<Played>& v, int voice)
            {
                std::vector<double> out;
                for (const auto& e : v)
                    if (e.voice == voice)
                        out.push_back ((double) e.sample / 24000.0);
                return out;
            };
            auto sameTimes = [] (const std::vector<double>& a, const std::vector<double>& b)
            {
                if (a.size() != b.size())
                    return false;
                for (size_t i = 0; i < a.size(); ++i)
                    if (std::abs (a[i] - b[i]) > 1.0e-3)
                        return false;
                return true;
            };
            // Verse 1: hats on 8ths -> unchanged at both levels.
            const auto v0 = hats (playOneBar (*g, 0, 0), 2);
            same ((int) v0.size(), 8);
            for (int poly : { 1, 2 })
                check (sameTimes (hats (playOneBar (*g, 0, poly), 2), v0), "Verse 1 level " + std::to_string (poly));
            // Chorus 1: 16th hats -> the 8ths stay, the 16th between them swings to 1/3 of the beat.
            const auto c0 = hats (playOneBar (*g, 0, 0, 1, 4, 64), 2);
            const auto c1 = hats (playOneBar (*g, 0, 1, 1, 4, 64), 2);
            same ((int) c1.size(), (int) c0.size(), "every hat still plays");
            int swung = 0, eighths = 0;
            for (double b : c1)
            {
                const double inEighth = std::fmod (b, 0.5);
                eighths += inEighth < 1.0e-3 ? 1 : 0;
                swung += std::abs (inEighth - 1.0 / 3.0) < 1.0e-3 ? 1 : 0;
            }
            same (eighths, 7, "8 less the one where the open hi-hat plays (1.12.0: one hi-hat at a time)");
            same (swung, 8, "triplet swing: the 16ths land 2/3 into each 8th");
            // Quintuplet patterns swing 3:2.
            auto g5 = *g;
            g5.patterns[4].poly = jung::PolyKind::quintuplets;
            const auto q1 = hats (playOneBar (g5, 0, 1, 1, 4, 64), 2);
            check (std::any_of (q1.begin(), q1.end(), [] (double b) { return std::abs (b - 0.3) < 1.0e-3; }));
            // Break 4 (8th hats, like Verse 1): a pulse of 3 per beat.
            same ((int) hats (playOneBar (*g, 0, 1, 1, 4, 71), 2).size(), 12);
            check (g->patterns[0].role == jung::PatternRole::verse && g->patterns[7].role == jung::PatternRole::chorus
                   && g->patterns[8].role == jung::PatternRole::breakdown);
        }

        section ("Funk bass range (0.56.0): Big Apple and Tower of Shower stay in 4-string territory, for every root and meter");
        {
            // The user: some Tower lines sounded high. A 4-string's E1 is the floor (bassNoteFor folds lower notes up), and
            // no note goes above the root's octave: at most D#3 (the highest root, D#2, plus its octave).
            for (const char* id : { "bigapple", "tower", "brandnewbag", "metermaid", "spector" })   // 0.66.0: the new funk Grooves too; 0.105.0: Specta Funk
            {
                std::string error;
                const auto g = jung::parseGroove (jung::findFactoryGroove (id)->json, error);
                check (g != nullptr, error);
                int highest = 0, lowest = 127;
                for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
                    for (const auto& pat : g->patternSet (set))
                        for (const auto& b : pat.bass)
                            for (int root = 0; root < 12; ++root)
                                for (auto scale : { pat.bassScale, jung::Scale::major })
                                {
                                    const int n = jung::bassNoteFor (b, root, scale, pat.bassLow);
                                    const int r = jung::bassNoteFor (jung::BassStep {}, root, scale, pat.bassLow);
                                    highest = std::max (highest, n);
                                    lowest = std::min (lowest, n);
                                    check (n <= r + 12, std::string (id) + " " + pat.name + ": above the root's octave");
                                }
                check (lowest >= 28 && highest <= 51, std::string (id) + ": " + std::to_string (lowest) + ".." + std::to_string (highest));
                note ("  " + std::string (id) + " bass notes " + std::to_string (lowest) + ".." + std::to_string (highest) + " (MIDI)");
            }
        }

        section ("Produce (0.54.0): as written, nothing in groups of three; every bar of verses 1-2 and choruses 1-2 starts with a held bass note; choruses busy");
        {
            // The user: polyrhythm only from aftertouch. A "group of three" = two gaps in a row of 3 or 6 16ths between
            // onsets of one lane (kick, snare, hats, toms, ride, floor tom, bass; as written, base layer), the loop included.
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("produce")->json, error);
            check (g != nullptr, error);
            for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    const auto& pat = g->patternSet (set)[(size_t) i];
                    const double total = pat.bars * pat.barLength();
                    auto checkLane = [&] (std::vector<double> on, const std::string& lane)
                    {
                        std::sort (on.begin(), on.end());
                        on.erase (std::unique (on.begin(), on.end(), [] (double x, double y) { return std::abs (x - y) < 1.0e-6; }), on.end());
                        if (on.size() < 3)
                            return;
                        const auto n = on.size();
                        on.push_back (on[0] + total);
                        on.push_back (on[1] + total);
                        for (size_t j = 1; j <= n; ++j)
                        {
                            const auto g1 = std::lround ((on[j] - on[j - 1]) * 4.0), g2 = std::lround ((on[j + 1] - on[j]) * 4.0);
                            const bool three = (g1 == 3 || g1 == 6) && (g2 == 3 || g2 == 6);
                            check (! three, std::to_string (pat.numerator) + "/" + std::to_string (pat.denominator) + " " + pat.name + " lane " + lane + " at " + jung::text::fixed (on[j - 1], 2));
                            if (three)
                                return;
                        }
                    };
                    for (int v : { 0, 1, 2, 3, 5, 6, 7 })
                    {
                        std::vector<double> on;
                        for (const auto& st : pat.steps)
                            if (st.voice == v && st.layer == 0)
                                on.push_back (st.pos);
                        checkLane (on, std::to_string (v + 1));
                    }
                    std::vector<double> bassOn;
                    int bassNotes = 0;
                    for (const auto& b : pat.bass)
                        if (b.layer == 0)
                        {
                            bassOn.push_back (b.pos);
                            ++bassNotes;
                        }
                    checkLane (bassOn, "B");
                    if (i == 0 || i == 1 || i == 4 || i == 5)
                        for (int bar = 0; bar < pat.bars; ++bar)
                        {
                            bool held = false;
                            for (const auto& b : pat.bass)
                                held = held || (b.layer == 0 && std::abs (b.pos - bar * pat.barLength()) < 1.0e-6 && b.length >= 0.99 && b.velocity >= 0.95f);
                            check (held, pat.name + " bar " + std::to_string (bar + 1) + ": an accented bass note held a beat on beat 1");
                        }
                    if (set == -1 && i >= 4 && i < 8)
                        check (bassNotes >= 9 * pat.bars, pat.name + ": a busy chorus line (" + std::to_string (bassNotes) + " notes)");
                }
        }

        section ("Every factory Groove has a ride (voice 7, as written) in at least one chorus (patterns 5-8)");
        {
            for (const auto& f : jung::factoryGrooves())
            {
                std::string error;
                const auto g = jung::parseGroove (f.json, error);
                bool ride = false;
                for (int i = 4; i < 8; ++i)
                    for (const auto& st : g->patterns[(size_t) i].steps)
                        ride = ride || (st.voice == 6 && st.layer == 0);
                check (ride, f.id);
            }
        }

        section ("Every factory pattern has a tuplet; the Pushy Grooves use quintuplets on their edits; the format round-trips");
        {
            int quint = 0;
            for (const auto& f : jung::factoryGrooves())
            {
                std::string error;
                const auto g = jung::parseGroove (f.json, error);
                check (g != nullptr, error);
                auto model = jung::GrooveModel::fromJson (f.json, error);
                const auto again = jung::parseGroove (model->toJson(), error);
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                    for (int i = 0; i < jung::numPatterns; ++i)
                    {
                        quint += g->patternSet (set)[(size_t) i].poly == jung::PolyKind::quintuplets ? 1 : 0;
                        check (again->patternSet (set)[(size_t) i].poly == g->patternSet (set)[(size_t) i].poly, f.id);
                    }
            }
            same (quint, 24);   // 4 per meter (6 since 1.5.0) of the Pushy Groove (0.18.0 removed Glitch Cascade)
            std::string error;
            const auto bad = jung::text::replaced (jung::findFactoryGroove ("pushy")->json, "\"poly\": \"quintuplets\"", "\"poly\": \"sevens\"");
            check (jung::parseGroove (bad, error) == nullptr && jung::text::contains (error, "poly"), error);
        }
    }
};

//==============================================================================
// 0.25.0: every Groove has 4/4, 3/4, 5/4 and 7/4 versions of its patterns; the host's meter picks.
struct MeterSuite final : Suite
{
    MeterSuite() : Suite ("Meters", "0.25.0") {}

    // The pattern hits (voice, ppq) played at 120 bpm with pattern key `pattern` held from 0.
    static std::vector<std::pair<int, double>> hitsPlayed (int numerator, double seconds, int pattern = 0,
                                                            double changeAt = -1.0, int numeratorAfter = 4,
                                                            const char* groove = "twostep")
    {
        Transport head;
        head.bpm = 120.0;
        head.numerator = numerator;
        head.changeAt = changeAt;
        head.numeratorAfter = numeratorAfter;
        TestJung p;
        p.transport = &head;
        p.setLayout (false);
        p.engine.selectFactoryGroove (groove);
        p.set (jung::id::varAmount, 0.0f);
        std::vector<jung::JungEngine::TriggerRecord> log;
        p.engine.testTriggerLog = &log;
        render (p, { { 0.0, patternKeyVoice + pattern } }, seconds, 0);   // random block sizes
        p.engine.testTriggerLog = nullptr;
        std::vector<std::pair<int, double>> out;
        for (const auto& r : log)
            out.push_back ({ r.voice, std::round ((double) r.sample / sr * 2.0 * 1000.0) / 1000.0 });   // 0.5 s per beat
        return out;
    }

    // The base-layer hits of a set's pattern in its first bar.
    static std::vector<std::pair<int, double>> written (const jung::Pattern& p)
    {
        std::vector<std::pair<int, double>> out;
        for (const auto& st : p.steps)
            if (st.layer == 0 && st.pos < p.barLength() - 1.0e-9)
                out.push_back ({ st.voice, std::round (st.pos * 1000.0) / 1000.0 });
        return out;
    }

    static std::vector<double> positionsOf (const std::vector<std::pair<int, double>>& hits, int voice, double from, double to)
    {
        std::vector<double> out;
        for (const auto& [v, pos] : hits)
            if (v == voice && pos >= from - 1.0e-6 && pos < to - 1.0e-6)
                out.push_back (pos);
        return out;
    }

    void run() override
    {
        std::string error;
        const auto twostep = jung::parseGroove (jung::findFactoryGroove ("twostep")->json, error);
        check (twostep != nullptr, error);

        section ("The host's meter picks the patterns written for it (3/4, 5/4, 7/4), the main set in 4/4");
        {
            for (int num : { 4, 3, 5, 7 })
            {
                const auto& pattern = twostep->patternSet (twostep->meterSetFor (num, 4))[0];
                same (pattern.numerator, num);
                auto played = hitsPlayed (num, num * 0.5 - 0.01);   // one bar
                auto expected = written (pattern);
                std::sort (played.begin(), played.end());
                std::sort (expected.begin(), expected.end());
                check (played == expected, std::to_string (num) + "/4: Verse 1 as written for it");
            }
            // 7/4 Verse 1 (4 + 3): snares on beats 2, 4 and 6.
            const auto seven = hitsPlayed (7, 3.49);
            check (positionsOf (seven, 1, 0.0, 7.0) == std::vector<double> { 1.0, 3.0, 5.0 }, "7/4 snares on 2, 4, 6");
        }

        section ("A meter with no version plays the main set fitted to the bar (decision 5)");
        {
            // 6/4: beats 1-4 as written, beats 5 and 6 repeat beat 4 (Verse 1: a snare on its 1st 16th).
            const auto six = hitsPlayed (6, 2.99);
            check (positionsOf (six, 1, 0.0, 6.0) == std::vector<double> { 1.0, 3.0, 4.0, 5.0 });
        }

        section ("A meter change in the song switches to that meter's version at the bar, in phase");
        {
            // 2 bars of 4/4, then 5/4 from ppq 8: the 5/4 version (3 + 2: snares on 2 and 4, beat 5 a
            // pickup), not the 4/4 one fitted (which would repeat beat 4's snare on beat 5).
            const auto hits = hitsPlayed (4, 6.5 - 0.01, 0, 8.0, 5);
            check (positionsOf (hits, 1, 0.0, 8.0) == std::vector<double> { 1.0, 3.0, 5.0, 7.0 }, "4/4 bars");
            check (positionsOf (hits, 1, 8.0, 13.0) == std::vector<double> { 9.0, 11.0 }, "the 5/4 bar");
            const auto kicks = positionsOf (hits, 0, 8.0, 13.0);
            check (! kicks.empty() && std::abs (kicks.front() - 8.0) < 1.0e-6, "the 5/4 bar starts with its kick");
        }

        section ("Each meter's version keeps its own stored variations");
        {
            jung::VariationStore store (1234);
            jung::Variations vars;
            vars.setStore (&store);
            vars.setGroove (twostep.get());
            vars.setAmount (1.0f);
            const auto* four = vars.forBar (&twostep->patterns[0], 3);
            const int fourCount = four != nullptr ? four->count : -1;
            const auto* seven = vars.forBar (&twostep->patternSet (twostep->meterSetFor (7, 4))[0], 3);
            check (four != nullptr && seven != nullptr);
            same (store.counts()[0], 2, "two entries for pattern 1, bar 3");
            const auto* fourAgain = vars.forBar (&twostep->patterns[0], 3);
            check (fourAgain != nullptr && fourAgain->count == fourCount, "the 4/4 bar is still its own");
        }

        section ("Every factory Groove: the editor model round-trips every meter");
        {
            for (const auto& f : jung::factoryGrooves())
            {
                const auto g = jung::parseGroove (f.json, error);
                auto m = jung::GrooveModel::fromJson (f.json, error);
                check (g != nullptr && m.has_value(), error);
                if (g == nullptr || ! m)
                    continue;
                same (m->numMeterSets(), 6, f.id);   // 1.5.0: + 7/8, 5/8
                m->selectMeter (2);   // edit another meter, then write it all out
                const auto again = jung::parseGroove (m->toJson(), error);
                check (again != nullptr, error);
                if (again == nullptr)
                    continue;
                same ((int) again->otherMeters.size(), (int) g->otherMeters.size());
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                    for (int i = 0; i < jung::numPatterns; ++i)
                    {
                        const auto& a = g->patternSet (set)[(size_t) i];
                        const auto& b = again->patternSet (set)[(size_t) i];
                        bool alike = a.steps.size() == b.steps.size() && a.numerator == b.numerator && a.bars == b.bars;
                        for (size_t k = 0; alike && k < a.steps.size(); ++k)
                            alike = std::abs (a.steps[k].pos - b.steps[k].pos) < 1.0e-9 && a.steps[k].voice == b.steps[k].voice
                                    && a.steps[k].layer == b.steps[k].layer && a.steps[k].slice == b.steps[k].slice;
                        check (alike, f.id + " " + std::to_string (a.numerator) + "/4 pattern " + std::to_string (i + 1));
                    }
            }
        }

        section ("The parser: meters given twice or bad are errors");
        {
            const std::string json = jung::findFactoryGroove ("twostep")->json;
            check (jung::parseGroove (jung::text::replaced (json, "\"meter\": [5, 4]", "\"meter\": [3, 4]"), error) == nullptr);
            check (jung::text::contains (error, "given twice"), error);
            check (jung::parseGroove (jung::text::replaced (json, "\"meter\": [5, 4]", "\"meter\": [5, 3]"), error) == nullptr);
            check (jung::text::contains (error, "bad meter"), error);
            check (jung::parseGroove (jung::text::replaced (json, "\"meter\": [7, 4], \"resolution\": 28", "\"meter\": [7, 4], \"resolution\": 16"), error) == nullptr);
            check (jung::text::contains (error, "meter 7/4"), "the error names the meter: " + error);
        }

        section ("The Groove editor follows the host's meter; a tab adds a missing meter from the main set");
        {
            TestJung p;
            p.setLayout (false);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            w.showGrooveEditor (true);
            auto& ge = w.getGrooveEditor();
            p.engine.hostMeter = 704;
            ge.refresh();
            same (ge.getMeterNumerator(), 7, "follows Logic's 7/4");
            ge.selectMeter (3);
            ge.refresh();
            same (ge.getMeterNumerator(), 3, "a tab picks by hand");
            p.engine.hostMeter = 604;   // no 6/4 version: the main set
            ge.refresh();
            same (ge.getMeterNumerator(), 4);

            // A Groove with only 4/4 (a user Groove or a song from before 0.25.0).
            auto m = *jung::GrooveModel::fromJson (jung::findFactoryGroove ("twostep")->json, error);
            m.meterSets.resize (1);
            check (p.engine.applyGrooveEdit (m.toJson(), -1, error), error);
            ge.refresh();
            same (ge.getModel().numMeterSets(), 1);
            ge.selectMeter (7);
            same (ge.getModel().numMeterSets(), 2);
            same (ge.getMeterNumerator(), 7);
            const auto g = jung::parseGroove (p.engine.getGrooves().getJson(), error);
            check (g != nullptr && g->meterSetFor (7, 4) == 0, "the processor plays the new 7/4 version");
            // It is the 4/4 Verse 1 fitted: beats 5-7 repeat beat 4 (a snare on each).
            if (g != nullptr)
            {
                std::vector<double> snares;
                for (const auto& st : g->otherMeters[0].patterns[0].steps)
                    if (st.layer == 0 && st.voice == 1 && st.pos < 7.0)   // its first bar (4 bars since 0.52.0)
                        snares.push_back (st.pos);
                check (snares == std::vector<double> { 1.0, 3.0, 4.0, 5.0, 6.0 });
            }
            ge.undo();
            same (ge.getModel().numMeterSets(), 1, "undo removes it");
            w.showGrooveEditor (false);
        }
    }
};

PolyrhythmSuite polyrhythmSuite;
MeterSuite meterSuite;
} // namespace
