// 1.5.0: 7/8 and 5/8. Every factory Groove has versions written for them (time taken out of the middle of the bar, so its
// last beat, with the fills and pickups, stays whole); polyrhythm, random fills and bass pressure count in 2 + 3 + 2 and
// 3 + 2 eighths; a Groove without them gets them made from its 4/4 in the Groove editor.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Presets.h"
#include "../../Source/Seq/GrooveModel.h"
#include "../../Source/Seq/GrooveParser.h"
#include "../../Source/Window/JungWindow.h"
#include <algorithm>
#include <map>
#include <set>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4)

struct EighthMeterSuite final : Suite
{
    EighthMeterSuite() : Suite ("Eighth-note meters (7/8, 5/8)", "R25") {}

    using Log = std::vector<jung::JungEngine::TriggerRecord>;
    static Log play (const char* preset, int num, int pattern, int bars, float variation, int pressure, int block)
    {
        TestJung p;
        p.engine.selectProgram (jung::presetIndex (preset));
        p.set (jung::id::varAmount, variation);
        p.set (jung::id::swing, 0.5f);
        Transport head;
        head.bpm = 120.0;
        head.numerator = num;
        head.denominator = 8;
        p.transport = &head;
        Log log;
        p.engine.testTriggerLog = &log;
        std::vector<Hit> keys { { 0.0, 40 - jung::JungEngine::firstTestNote }, { 0.0, patternKeyVoice + pattern } };
        if (pressure > 0)
            keys.push_back ({ 0.0, 0, 1.0f, pressure });
        render (p, keys, bars * num * 0.25 - 0.001, block);
        p.engine.testTriggerLog = nullptr;
        return log;
    }

    void run() override
    {
        std::string error;
        section ("The bar's beats: 7/8 = 2 + 3 + 2 eighths, 5/8 = 3 + 2; x/4 one per quarter");
        {
            auto grid = [] (int num, int den) { jung::Pattern p; p.numerator = num; p.denominator = den; return jung::BeatGrid (p); };
            auto is = [&] (const jung::BeatGrid& g, std::vector<double> starts)
            {
                bool ok = g.count + 1 == (int) starts.size();
                for (size_t i = 0; ok && i < starts.size(); ++i) ok = std::abs (g.start[i] - starts[i]) < 1.0e-9;
                return ok;
            };
            check (is (grid (7, 8), { 0, 1, 2.5, 3.5 }), "7/8");
            check (is (grid (5, 8), { 0, 1.5, 2.5 }), "5/8");
            check (is (grid (6, 8), { 0, 1, 2, 3 }), "6/8");
            check (is (grid (5, 4), { 0, 1, 2, 3, 4, 5 }), "5/4");
        }

        section ("Every Groove, 7/8 and 5/8: each bar starts and ends as the 4/4 bar does, drums and bass");
        for (const auto& f : jung::factoryGrooves())
        {
            const auto g = jung::parseGroove (f.json, error);
            check (g != nullptr, error);
            if (g == nullptr) continue;
            for (int num : { 7, 5 })
            {
                const int set = g->meterSetFor (num, 8);
                check (set >= 0, f.id + " has " + std::to_string (num) + "/8");
                if (set < 0) continue;
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    const auto& a = g->patterns[(size_t) i];
                    const auto& b = g->patternSet (set)[(size_t) i];
                    const auto what = f.id + " " + std::to_string (num) + "/8 " + b.name;
                    same (b.bars, a.bars, what);
                    // the first beat and the last, as written (voice, place, velocity, slice)
                    auto part = [] (const jung::Pattern& p, bool last)
                    {
                        std::set<std::tuple<int, int, int, int, int>> s;
                        for (const auto& st : p.steps)
                        {
                            if (st.layer != 0) continue;
                            const int bar = (int) std::floor (st.pos / p.barLength() + 1.0e-9);
                            const double q = st.pos - bar * p.barLength(), from = last ? p.barLength() - 1.0 : 0.0;
                            if (q >= from - 1.0e-9 && q < from + 1.0 - 1.0e-9)
                                s.insert ({ bar, (int) std::lround ((q - from) * 32), st.voice, (int) std::lround (st.velocity * 100), st.slice });
                        }
                        return s;
                    };
                    check (part (a, false) == part (b, false), what + ": beat 1");
                    auto ending = part (b, true);
                    if (i == 11 && (f.id == "twostep" || f.id == "jungle"))
                    {
                        // 1.10.3: only here the last beat starts with the break's ghost piece (slice 7) where 4/4 has its snare
                        // (6): the kit's snare is an 8th before it in the shorter bar. Same place, same strength.
                        const std::tuple<int, int, int, int, int> ghost { 0, 0, 7, 60, 7 };
                        check (ending.erase (ghost) == 1, what + ": the ghost piece");
                        ending.insert ({ 0, 0, 7, 60, 6 });
                    }
                    check (part (a, true) == ending, what + ": the last beat whole");
                    check (a.bass.empty() || ! b.bass.empty(), what + ": a bass line");
                    for (const auto& n : b.bass)
                        check (n.pos + n.length <= b.bars * b.barLength() + 1.0e-6, what + ": a bass note past the end");
                }
            }
        }

        section ("Played: exactly the written hits, bar after bar, at any block size (Big Apple's verses)");
        {
            const auto g = jung::parseGroove (jung::findFactoryGroove ("bigapple")->json, error);
            for (int num : { 7, 5 })
                for (int pattern : { 0, 1, 2, 3 })
                {
                    const auto& pat = g->patternSet (g->meterSetFor (num, 8))[(size_t) pattern];
                    const int bars = 4;
                    std::multiset<std::pair<long, int>> written, played;
                    for (int rep = 0; rep < bars / pat.bars; ++rep)
                        for (const auto& st : pat.steps)
                            if (st.layer == 0)
                                written.insert ({ std::lround ((st.pos + rep * pat.bars * pat.barLength()) * 24000.0), st.voice });
                    for (const auto& r : play ("Big Apple", num, pattern, bars, 0.0f, 0, 512))
                        if (r.voice < 8)
                            played.insert ({ (long) r.sample, r.voice });
                    check (written == played, std::to_string (num) + "/8 verse " + std::to_string (pattern + 1) + ": "
                                                  + std::to_string (played.size()) + " of " + std::to_string (written.size()));
                }
            auto same2 = [&] (const Log& a, const Log& b)
            {
                bool ok = a.size() == b.size() && ! a.empty();
                for (size_t i = 0; ok && i < a.size(); ++i)
                    ok = a[i].sample == b[i].sample && a[i].voice == b[i].voice && a[i].velocity == b[i].velocity && a[i].note == b[i].note;
                return ok;
            };
            for (int pressure : { 0, 60, 127 })
                for (int pattern : { 0, 9 })
                    check (same2 (play ("Big Apple", 7, pattern, 4, 0.0f, pressure, 512), play ("Big Apple", 7, pattern, 4, 0.0f, pressure, 0)),
                           "pressure " + std::to_string (pressure) + " pattern " + std::to_string (pattern + 1) + ": block sizes");
        }

        section ("Random fills fill the whole last beat; no 32nd ghosts");
        {
            const auto g = jung::parseGroove (jung::findFactoryGroove ("bigapple")->json, error);
            for (int num : { 7, 5 })
            {
                const auto& pat = g->patternSet (g->meterSetFor (num, 8))[0];
                const int steps = num * 2;
                int fills = 0, whole = 0, offGrid = 0;
                for (std::uint64_t seed = 1; seed <= 400; ++seed)
                {
                    jung::VarBar bar;
                    jung::variation::generate (pat, 0, 1, 1.0f, seed * 7919, bar, seed % 2 == 0 ? 1 : 0);
                    std::map<int, std::set<int>> at;
                    for (int i = 0; i < bar.count; ++i)
                    {
                        const auto& h = bar.hits[(size_t) i];
                        const double s = h.pos * 4.0;
                        offGrid += std::abs (s - std::round (s)) > 1.0e-4;
                        if (h.layer == 0 && (h.voice == 1 || h.voice == 5 || h.voice == 0)) at[(int) std::lround (s)].insert (h.voice);
                    }
                    // a fill: an accented snare on the bar's last 16th (no pattern writes one there)
                    if (at.count (steps - 1) && at[steps - 1].count (1))
                    {
                        ++fills;
                        whole += at.count (steps - 4) > 0;
                    }
                }
                note ("  " + std::to_string (num) + "/8: " + std::to_string (fills) + " fills in 400 phrase ends");
                check (fills > 100 && whole == fills && offGrid == 0, std::to_string (num) + "/8: whole " + std::to_string (whole)
                                                                          + " of " + std::to_string (fills) + ", off the grid " + std::to_string (offGrid));
            }
        }

        section ("Polyrhythm (aftertouch) stays in the bar and keeps a sane density");
        for (int num : { 7, 5 })
            for (int pressure : { 60, 127 })
                for (int pattern : { 0, 4, 8 })
                {
                    const auto straight = play ("Two-Step (Classic Kit)", num, pattern, 8, 0.0f, 0, 512);
                    const auto bent = play ("Two-Step (Classic Kit)", num, pattern, 8, 0.0f, pressure, 512);
                    check (bent.size() > straight.size() / 3 && bent.size() < straight.size() * 2 + 16,
                           std::to_string (num) + "/8 pressure " + std::to_string (pressure) + " pattern " + std::to_string (pattern + 1) + ": "
                               + std::to_string (straight.size()) + " -> " + std::to_string (bent.size()));
                }

        section ("The Groove editor: 7/8 and 5/8 tabs; a Groove without them gets the factory's own conversion");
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
            p.engine.hostMeter = 708;
            ge.refresh();
            check (ge.getModel().numerator == 7 && ge.getModel().denominator == 8, "follows Logic's 7/8");
            auto m = *jung::GrooveModel::fromJson (jung::findFactoryGroove ("bigapple")->json, error);
            m.meterSets.resize (1);
            check (p.engine.applyGrooveEdit (m.toJson(), -1, error), error);
            ge.refresh();
            const auto factory = jung::parseGroove (jung::findFactoryGroove ("bigapple")->json, error);
            for (int num : { 7, 5 })
            {
                ge.selectMeter (num, 8);
                const auto g = jung::parseGroove (p.engine.getGrooves().getJson(), error);
                check (g != nullptr && g->meterSetFor (num, 8) >= 0, error);
                if (g == nullptr || g->meterSetFor (num, 8) < 0) continue;
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    auto base = [] (const jung::Pattern& q)
                    {
                        std::set<std::pair<int, int>> s;
                        for (const auto& st : q.steps)
                            if (st.layer == 0) s.insert ({ (int) std::lround (st.pos * 32), st.voice });
                        return s;
                    };
                    check (base (g->patternSet (g->meterSetFor (num, 8))[(size_t) i])
                               == base (factory->patternSet (factory->meterSetFor (num, 8))[(size_t) i]),
                           std::to_string (num) + "/8 pattern " + std::to_string (i + 1));
                }
            }
            w.showGrooveEditor (false);
        }
    }
};

EighthMeterSuite eighthMeterSuite;
} // namespace
