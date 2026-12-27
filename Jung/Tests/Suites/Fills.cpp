// 1.10.0 (the owner): FILLS, its own chance of a fill in every 4th bar (100 % = always), two beats in every 8th; every
// pattern alike; written 4th bars stay; bars the host cuts short get their fill at the end that is heard. KEYED BY and CYCLE are one menu.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Seq/VariationStore.h"
#include "../../Source/Window/JungWindow.h"

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // C4: pattern 1

struct FillsSuite final : Suite
{
    FillsSuite() : Suite ("Fills", "R30") {}

    using Log = std::vector<jung::JungEngine::TriggerRecord>;

    struct Rig
    {
        jung::VariationStore store;
        jung::Variations v;
        Rig (const jung::Groove* g, float amount, float fills, uint64_t seed = 77) : store (seed)
        {
            v.setStore (&store);
            v.setGroove (g);
            v.setAmount (amount);
            v.setFills (fills);
        }
    };

    // A fill ends with an accented snare on the bar's last 16th, and no Groove writes one there in its base layer.
    static bool filled (const jung::VarBar* b, const jung::Pattern& p, double hostBar)
    {
        if (b == nullptr)
            return false;
        const float last = (float) (std::min (p.barLength(), hostBar) - p.pulse() / 4.0);
        for (int i = 0; i < b->count; ++i)
        {
            const auto& h = b->hits[(size_t) i];
            if (h.voice == 1 && h.accent && h.layer == 0 && h.velocity > 0.9f && std::abs (h.pos - last) < 1.0e-3f)
                return true;
        }
        return false;
    }

    static bool ownEnding (const jung::Pattern& p)   // bar 4 of the pattern unlike its other bars
    {
        if (p.bars < 4)
            return false;
        auto text = [&] (int bar)
        {
            std::string s;
            for (const auto& h : p.steps)
                if (h.layer == 0 && h.pos >= bar * p.barLength() - 1.0e-9 && h.pos < (bar + 1) * p.barLength() - 1.0e-9)
                    s += jung::text::fixed (h.pos - bar * p.barLength(), 4) + ":" + std::to_string (h.voice) + ":" + jung::text::fixed (h.velocity, 2)
                         + ":" + std::to_string (h.slice) + " ";
            return s;
        };
        for (int bar = 0; bar < p.bars; ++bar)
            if (bar != 3 && text (bar) == text (3))
                return false;
        return true;
    }

    void everyPattern()
    {
        section ("100 %: every 4th bar of every pattern, Groove and meter; the written endings stay; 0 %: none");
        int fills = 0, own = 0, missing = 0, extra = 0, most = 0;
        for (const auto& f : jung::factoryGrooves())
        {
            std::string error;
            const auto g = jung::parseGroove (f.json, error);
            for (int set = -1; set < (int) g->otherMeters.size(); ++set)
            {
                Rig all (g.get(), 0.0f, 1.0f), none (g.get(), 0.0f, 0.0f);
                for (const auto& p : g->patternSet (set))
                {
                    if (p.steps.empty())
                        continue;
                    const bool keeps = ownEnding (p);
                    for (int bar = 0; bar < p.bars; ++bar)
                        most = std::max (most, (int) std::count_if (p.steps.begin(), p.steps.end(), [&] (const auto& h)
                                                                     { return h.pos >= bar * p.barLength() - 1.0e-9 && h.pos < (bar + 1) * p.barLength() - 1.0e-9; }));
                    own += keeps ? 1 : 0;
                    for (int64_t bar = 0; bar < 8; ++bar)
                    {
                        const auto* b = all.v.forBar (&p, bar);
                        const bool should = bar % 4 == 3 && ! keeps;
                        const bool is = b != nullptr && filled (b, p, p.barLength());
                        fills += is ? 1 : 0;
                        missing += should && ! is ? 1 : 0;
                        if (should && ! is)
                            note ("    none: " + std::string (f.id) + ", " + std::to_string (p.numerator) + "/" + std::to_string (p.denominator) + ", " + p.name
                                  + ", hits " + std::to_string (b != nullptr ? b->count : -1));
                        extra += ! should && b != nullptr ? 1 : 0;   // AMOUNT 0: any other bar plays as written
                        check (none.v.forBar (&p, bar) == nullptr);
                    }
                }
                same (all.store.counts()[0], 0, "AMOUNT 0 stores nothing");
            }
        }
        note ("  " + std::to_string (fills) + " fills, " + std::to_string (own) + " patterns keep their own 4th bar");
        check (most + 24 <= jung::VarBar::maxHits, "a stored bar holds the busiest written one and what a variation adds: " + std::to_string (most));
        same (missing, 0, "4th bars without a fill");
        same (extra, 0, "changed bars elsewhere");
        check (fills > 500 && own > 50);
    }

    void chance()
    {
        section ("Between: the chance, half as much again in every 8th bar, two beats there");
        std::string error;
        const auto g = jung::parseGroove (jung::findFactoryGroove ("bigapple")->json, error);
        const auto& p = g->patterns[1];
        for (float f : { 0.2f, 0.5f })
        {
            int four = 0, eight = 0;
            Rig r (g.get(), 0.0f, f);
            for (int64_t bar = 3; bar < 8000; bar += 4)
                (bar % 8 == 7 ? eight : four) += filled (r.v.forBar (&p, bar), p, 4.0) ? 1 : 0;
            near (four / 1000.0, f, 0.05, "4th bars at " + std::to_string (f));
            near (eight / 1000.0, f * 1.5, 0.05, "8th bars at " + std::to_string (f));
        }
        for (int bars : { 3, 7 })
        {
            Rig r (g.get(), 0.0f, 1.0f);
            const auto fill = *r.v.forBar (&p, bars);
            const float from = bars == 7 ? 2.0f : 3.0f;
            bool written = true;   // before the fill: as written
            int n = 0;
            for (const auto& s : p.steps)
            {
                const double q = s.pos - 4.0;   // the pattern's 2nd bar
                if (q < -1.0e-9 || q >= from - 1.0e-9)
                    continue;
                ++n;
                bool found = false;
                for (int i = 0; i < fill.count; ++i)
                    found = found || (fill.hits[(size_t) i].voice == s.voice && std::abs (fill.hits[(size_t) i].pos - q) < 1.0e-4
                                      && std::abs (fill.hits[(size_t) i].velocity - s.velocity) < 1.0e-6f);
                written = written && found;
            }
            check (written && n > 3, "bar " + std::to_string (bars + 1) + " as written up to its fill");
        }
    }

    void stored()
    {
        section ("FILLS works at once, also on bars stored before, and comes back the same");
        std::string error;
        const auto g = jung::parseGroove (jung::findFactoryGroove ("bigapple")->json, error);
        const auto& p = g->patterns[1];
        Rig r (g.get(), 0.6f, 0.0f);
        auto bar = [&] { return *r.v.forBar (&p, 3); };
        auto equal = [] (const jung::VarBar& a, const jung::VarBar& b)
        {
            bool ok = a.count == b.count;
            for (int i = 0; ok && i < a.count; ++i)
                ok = a.hits[(size_t) i].pos == b.hits[(size_t) i].pos && a.hits[(size_t) i].voice == b.hits[(size_t) i].voice
                     && a.hits[(size_t) i].velocity == b.hits[(size_t) i].velocity;
            return ok;
        };
        const auto plain = bar();
        r.v.setFills (1.0f);
        const auto with = bar();
        check (! filled (&plain, p, 4.0) && filled (&with, p, 4.0), "up: a fill in the stored bar");
        r.v.setFills (0.0f);
        check (equal (bar(), plain), "down: the bar as it was");
        r.v.setFills (1.0f);
        check (equal (bar(), with), "up again: the same fill");

        r.v.setMode (jung::Variations::Mode::patternOnly);
        r.v.setCycle (8);
        const auto one = *r.v.forBar (&p, 7), two = *r.v.forBar (&p, 15);
        check (equal (one, two) && filled (&one, p, 4.0), "Pattern, 8 bars: the cycle repeats its fill");
    }

    void otherMeters()
    {
        section ("Meters without patterns of their own: the fill ends the bar that is heard");
        std::string error;
        const auto g = jung::parseGroove (jung::findFactoryGroove ("twostep")->json, error);
        for (const auto& [name, length] : { std::pair { "6/8", 3.0 }, { "2/4", 2.0 }, { "9/8", 4.5 }, { "6/4", 6.0 } })
        {
            Rig r (g.get(), 0.3f, 1.0f);
            int n = 0;
            for (const auto& p : g->patterns)
                n += filled (r.v.forBar (&p, 3, 3, length), p, length) ? 1 : 0;
            check (n >= (length < 4.0 ? 12 : 9), std::string (name) + ": " + std::to_string (n) + " of 12 patterns (a cut one loses its own ending)");
        }
    }

    void plugin()
    {
        section ("Through the plug-in: 4th bars counted from the key");
        TestJung first;
        const auto song = first.saveState();   // one seed for every take
        auto play = [&] (float fills, int block)
        {
            Transport head;
            head.bpm = 240.0;                  // a bar = 1 s
            head.sample = 2 * 48000;           // the song's bar 3
            TestJung p;
            p.transport = &head;
            p.loadState (song);
            p.engine.selectFactoryGroove ("bigapple");
            p.set (jung::id::varAmount, 0.0f);
            p.set (jung::id::varFills, fills);
            Log log;
            p.engine.testTriggerLog = &log;
            render (p, { { 0.0, patternKeyVoice + 1 } }, 8.0, block);
            p.engine.testTriggerLog = nullptr;
            Log heard;                         // from the key on, 8 bars
            for (auto h : log)
                if ((h.sample -= 96000) < 8 * 48000)
                    heard.push_back (h);
            return heard;
        };
        auto endings = [] (const Log& log)   // bars whose last 16th has a full snare
        {
            std::string s;
            for (int bar = 0; bar < 8; ++bar)
                for (const auto& h : log)
                    if (h.voice == 1 && h.velocity > 0.9f && std::llabs (h.sample - (int64_t) ((bar + 0.9375) * 48000.0)) < 4)
                        s += std::to_string (bar + 1) + " ";
            return s;
        };
        same (endings (play (1.0f, 512)), std::string ("4 8 "), "100 %");
        same (endings (play (0.0f, 512)), std::string(), "0 %");
        const auto a = play (1.0f, 512), b = play (1.0f, 0);
        bool ok = a.size() == b.size();
        for (size_t i = 0; ok && i < a.size(); ++i)
            ok = a[i].sample == b[i].sample && a[i].voice == b[i].voice && a[i].velocity == b[i].velocity;
        check (ok, "the same at any block size: " + std::to_string (a.size()) + " / " + std::to_string (b.size()));
    }

    void window()
    {
        section ("A new Jung has 50 %, a preset leaves it; the window");
        same (jung::params::table()[(size_t) jung::params::indexOf (jung::id::varFills)].id, std::string (jung::id::varFills));
        jung::ParamStore fresh;
        near (fresh.real (jung::params::indexOf (jung::id::varFills)), 0.5f, 0.001f, "the default");
        TestJung p;
        p.set (jung::id::varFills, 0.8f);
        p.engine.selectProgram (3);
        near (p.get (jung::id::varFills), 0.8f, 0.001f, "a preset leaves it");

        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        auto& s = w.getSequencer();
        check (w.getBindings().count (jung::id::varFills) == 1 && w.getBindings().count (jung::id::varMode) == 1 && w.getBindings().count (jung::id::varCycle) == 1);
        const auto menu = s.getKeyedBy().getBox(), clear = s.getClearAll().getBox(), amount = s.getAmount().getBox(), fills = s.getFills().getBox();
        same (menu.x + 1.0f, amount.x, "the menu over AMOUNT"); same (menu.getRight() - 1.0f, amount.getRight() - 1.0f);
        same (clear.x + 1.0f, fills.x, "Clear all over FILLS"); same (clear.getRight(), fills.getRight());
        same (menu.y, clear.y); same (amount.y, fills.y);
        near (s.getAmount().trackArea().w, s.getFills().trackArea().w, 3.0f, "the sliders about alike");
        same (s.getKeyedBy().getSelectedId(), 1);
        for (int item = 4; item >= 1; --item)
        {
            s.getKeyedBy().setSelectedId (item, true);
            s.refresh (true);
            same (s.getKeyedBy().getSelectedId(), item);
            same (p.get (jung::id::varMode), item > 1 ? 1.0f : 0.0f);
            if (item > 1)
                same (p.get (jung::id::varCycle), (float) (item - 2));
        }
    }

    void run() override
    {
        everyPattern();
        chance();
        stored();
        otherMeters();
        plugin();
        window();
    }
};
FillsSuite fillsSuite;
}
