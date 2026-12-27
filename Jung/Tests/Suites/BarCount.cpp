// 1.10.0 (the owner): while the host plays, a pattern's bars are counted from the first beat closest to its key press;
// with the host stopped, from Jung's own bar 1 as before.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"

using namespace jungtest;

namespace
{
constexpr int firstPatternVoice = 72 - jung::JungEngine::firstTestNote;   // C4

struct BarCountSuite final : Suite
{
    BarCountSuite() : Suite ("Bars counted from the key", "R29") {}

    using Log = std::vector<jung::JungEngine::TriggerRecord>;

    static jung::BlockTime at (double ppq, int num = 4, bool host = true)
    {
        jung::BlockTime t;
        t.running = true;
        t.fromHost = host;
        t.ppqStart = ppq;
        t.numerator = num;
        t.barLengthPpq = num;
        t.ppqPerSample = 1.0 / 24000.0;
        t.barStartPpq = std::floor (ppq / num + 1.0e-9) * num;
        t.barIndex = (int64_t) std::llround (t.barStartPpq / num);
        return t;
    }

    static jung::Groove fourBars()
    {
        jung::Groove g;
        for (auto& p : g.patterns)
        {
            p.bars = 4;
            for (int bar = 0; bar < 4; ++bar)
                for (int beat = 0; beat < 4; ++beat)
                    p.steps.push_back ({ bar * 4.0 + beat, bar, 1.0f, -1 });   // the voice names the pattern's bar
        }
        return g;
    }

    struct Key { double ppq; int note; bool on; };

    // The pattern bar heard on each quarter from `from` (-1 = nothing), the song in 4/4.
    std::vector<int> bars (const std::vector<Key>& keys, double from, int quarters, int block = 512)
    {
        const auto g = fourBars();
        jung::Launcher l;
        l.setGroove (&g);
        l.setLowestKey (60);
        std::vector<int> out ((size_t) quarters, -1);
        std::array<jung::SeqEvent, jung::PatternPlayer::maxEventsPerBlock> ev;
        for (int64_t s = 0; s < (int64_t) quarters * 24000; s += block)
        {
            const auto t = at (from + (double) s / 24000.0);
            l.followBars (t);
            l.setMeter (4, 4);
            for (const auto& k : keys)
                if (k.ppq >= t.ppqStart - 1.0e-9 && k.ppq < t.ppqAt (block) - 1.0e-9)
                    k.on ? l.noteOn (k.note, k.ppq, t) : l.noteOff (k.note, k.ppq, t);
            const int n = l.getPlayer().process (t, block, ev.data(), (int) ev.size());
            for (int i = 0; i < n; ++i)
                if (ev[(size_t) i].kind == jung::SeqEvent::drum && ev[(size_t) i].ppq < from + quarters - 0.5)
                {
                    out[(size_t) std::lround (ev[(size_t) i].ppq - from)] = ev[(size_t) i].voice;
                    l.getPlayer().markPlayed (ev[(size_t) i].ppq, ev[(size_t) i].voice);
                }
        }
        return out;
    }

    void origin()
    {
        section ("The closest first beat");
        const auto t = at (20.0);   // bar 6
        for (const auto& [press, want] : std::vector<std::pair<double, double>> { { 20.0, 20.0 }, { 20.05, 20.0 }, { 21.9, 20.0 }, { 22.0, 20.0 }, { 22.1, 24.0 },
                                           { 23.95, 24.0 }, { 24.0, 24.0 }, { 25.0, 24.0 } })
            near (jung::Launcher::originFor (t, press), want, 1.0e-9, "pressed at " + std::to_string (press));
        same (jung::Launcher::originFor (at (20.0, 4, false), 23.0), 0.0, "Jung's own clock: its bar 1");
    }

    void playing()
    {
        section ("A 4-bar phrase starts where its key was played");
        for (int block : { 64, 512, 4800 })
        {
            const auto b = bars ({ { 20.0, 60, true } }, 20.0, 20, block);   // bar 6 of the song
            bool ok = true;
            for (int i = 0; i < 20; ++i)
                ok = ok && b[(size_t) i] == (i / 4) % 4;
            check (ok, "bars 1 2 3 4 1, blocks of " + std::to_string (block));
        }
        section ("Pressed early: a pickup from the last bar; pressed late: bar 1 joined");
        {
            const auto early = bars ({ { 22.5, 60, true } }, 20.0, 12);
            check (early == std::vector<int> { -1, -1, -1, 3, 0, 0, 0, 0, 1, 1, 1, 1 }, "early");
            const auto late = bars ({ { 21.5, 60, true } }, 20.0, 12);
            check (late == std::vector<int> { -1, -1, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2 }, "late");
        }
        section ("Another key, the same key again, and back to a held key");
        {
            const auto other = bars ({ { 20.0, 60, true }, { 27.8, 62, true } }, 20.0, 16);
            check (other == std::vector<int> { 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1 }, "another key counts anew");
            const auto again = bars ({ { 20.0, 60, true }, { 27.7, 60, false }, { 27.8, 60, true } }, 20.0, 16);
            check (again == std::vector<int> { 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1 }, "the same key again counts anew");
            const auto back = bars ({ { 20.0, 60, true }, { 24.0, 62, true }, { 27.8, 62, false } }, 20.0, 12);
            check (back == std::vector<int> { 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2 }, "a key still held keeps its own count");
        }
    }

    void meterChange()
    {
        section ("A meter change goes on counting");
        const auto g = fourBars();
        jung::Launcher l;
        l.setGroove (&g);
        l.setLowestKey (60);
        auto t = at (20.0);
        l.followBars (t);
        l.noteOn (60, 20.0, t);
        std::array<jung::SeqEvent, 64> ev;
        l.getPlayer().process (t, 512, ev.data(), 64);
        t = at (24.0);            // bar 2 of the count
        l.followBars (t);
        t = at (28.0);            // then 3/4 from 28: bar 3
        t.numerator = 3;
        t.barLengthPpq = 3.0;
        l.followBars (t);
        same (jung::PatternPlayer::countFrom (l.getPlayer().getOrigin(), 28.0, 3.0), (int64_t) 2, "the 3rd bar");
        t.barStartPpq = t.ppqStart = 31.0;
        l.followBars (t);
        same (jung::PatternPlayer::countFrom (l.getPlayer().getOrigin(), 31.0, 3.0), (int64_t) 3, "the 4th bar");
    }

    void fills()
    {
        section ("Random fills: the 4th and 8th bar from the key, also in a bar stored before with another count");
        auto g = fourBars();
        for (auto& p : g.patterns)   // a 4-bar pattern whose bars are alike: no ending of its own to keep
            for (auto& s : p.steps)
                s.voice = 2;
        jung::VariationStore store (12345);
        jung::Variations v;
        v.setStore (&store);
        v.setGroove (&g);
        v.setAmount (1.0f);
        v.setFills (1.0f);
        const auto* p = &g.patterns[0];
        auto filled = [] (const jung::VarBar* b)   // the fill replaces the last beat with several drums
        {
            int n = 0;
            for (int i = 0; i < b->count; ++i)
            {
                const auto& h = b->hits[(size_t) i];
                n += h.pos >= 3.0f - 1.0e-4f && (h.voice == 0 || h.voice == 1 || h.voice == 5) ? 1 : 0;
            }
            return n >= 3;
        };
        int atEnds = 0, elsewhere = 0;
        for (int origin : { 0, 1, 2, 3, 5 })
            for (int64_t n = 0; n < 64; ++n)
                (n % 4 == 3 ? atEnds : elsewhere) += filled (v.forBar (p, n + origin, n, 4.0)) ? 1 : 0;
        check (atEnds > 30, std::to_string (atEnds) + " of 80 phrase ends filled");
        same (elsewhere, 0, "fills in other bars");
        const auto first = *v.forBar (p, 9, 3, 4.0);
        const auto second = *v.forBar (p, 9, 3, 4.0);
        check (first.count == second.count, "the same bar, the same count: the same variation");
    }

    void plugin()
    {
        section ("Through the plug-in: the same phrase from bar 1 and from bar 6; stopped, unchanged");
        auto play = [] (bool hostPlaying, double from)
        {
            Transport head;
            head.bpm = 120.0;
            head.playing = hostPlaying;
            head.sample = (int64_t) std::llround (from * 24000.0);
            TestJung p;
            p.transport = &head;
            p.engine.selectFactoryGroove ("twostep");
            p.set (jung::id::varAmount, 0.0f);
            Log log;
            p.engine.testTriggerLog = &log;
            render (p, { { 0.0, firstPatternVoice + 6 } }, 9.0);   // F#4: the 4-bar phrase
            p.engine.testTriggerLog = nullptr;
            return log;
        };
        const auto one = play (true, 0.0), six = play (true, 20.0), stopped = play (false, 0.0);
        auto alike = [] (const Log& a, const Log& b)
        {
            if (a.size() != b.size() || a.empty())
                return false;
            const auto a0 = a.front().sample, b0 = b.front().sample;
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i].voice != b[i].voice || std::llabs ((a[i].sample - a0) - (b[i].sample - b0)) > 1)
                    return false;
            return true;
        };
        check (alike (one, six), std::to_string (one.size()) + " / " + std::to_string (six.size()) + " hits from bar 6");
        check (alike (one, stopped), std::to_string (stopped.size()) + " hits with the host stopped");
    }

    void run() override
    {
        origin();
        playing();
        meterChange();
        fills();
        plugin();
    }
};
BarCountSuite barCountSuite;
}
