// 1.12.0 (the owner): a pattern key on the first beat of a loop always plays from there, however the host turns round at the
// loop's end (at a block's edge, or in the middle of a block), and a key held through the loop goes on playing.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"

using namespace jungtest;

namespace
{
struct LoopSuite final : Suite
{
    LoopSuite() : Suite ("Loops", "R37") {}

    struct Key { double ppq; int note; bool on; };
    enum class Turn { split, inside, early };   // the block ends at the loop's end; runs past it; or the key comes a sample before the end

    void run() override
    {
        const int num = 7, den = 8;
        const double loop = 28.0, bpm = 130.0;   // 8 bars of 7/8, as in the owner's song
        const double perSample = bpm / (60.0 * sr);
        section ("Each pass of a looped region plays like the one before, from its first beat");
        for (const Turn turn : { Turn::split, Turn::inside, Turn::early })
            for (const int block : { 128, 512, 1024, 777 })
                for (const bool first : { true, false })        // "1st" on / off
                    for (const int keys : { 0, 1, 2 })          // C C# E F# | one key all along | one key held through the loop
                    {
                        TestJung p;
                        p.setLayout (false);
                        p.set (jung::id::varAmount, 0.0f);
                        p.set (jung::id::varFills, 0.0f);
                        p.set (jung::id::endOnOne, first ? 1.0f : 0.0f);
                        p.prepare (sr, 1024);
                        std::vector<Key> events;
                        if (keys == 0)
                            events = { { 0, 72, true }, { 6.9, 72, false }, { 7, 73, true }, { 13.9, 73, false }, { 14, 76, true }, { 17.5, 76, false }, { 17.5, 78, true }, { 28, 78, false } };
                        else if (keys == 1)
                            events = { { 0, 72, true }, { 28, 72, false } };
                        std::vector<jung::JungEngine::TriggerRecord> log;
                        p.engine.testTriggerLog = &log;
                        std::array<std::vector<std::pair<int, int>>, 4> passes;   // (16ths of a sample-free position, voice)
                        double at = 0.0;
                        int pass = 0;
                        bool pressed = keys != 2;
                        Audio audio (2, block);
                        while (pass < 4)
                        {
                            int n = block;
                            const double left = (loop - at) / perSample;
                            if (turn == Turn::split && left < n)
                                n = std::max (1, (int) std::ceil (left - 1.0e-6));
                            audio.resize (2, n);
                            Midi midi;
                            if (! pressed) { midi.noteOn (1, 72, 0.8f, 0); pressed = true; }
                            auto put = [&] (double from, bool off)
                            {
                                for (const auto& e : events)
                                    if (e.on != off)
                                    {
                                        double offset = (from + e.ppq - at) / perSample;
                                        if (std::abs (from + e.ppq - loop) < 1.0e-9 && turn == Turn::early) offset -= e.on ? 1.0 : 2.0;
                                        const int o = (int) std::ceil (offset - 1.0e-6);
                                        if (o < 0 || o >= n) { if (! (turn == Turn::split && o == n && off)) continue; }
                                        if (e.on) midi.noteOn (1, e.note, 0.63f, o); else midi.noteOff (1, e.note, std::min (o, n - 1));
                                    }
                            };
                            put (-loop, true);
                            put (0.0, true);
                            put (0.0, false);
                            if (turn != Turn::split) put (loop, false);
                            Transport head;
                            head.bpm = bpm; head.numerator = num; head.denominator = den;
                            head.sample = (std::int64_t) std::llround (at / perSample);
                            p.transport = &head;
                            const size_t before = log.size();
                            p.process (audio, midi);
                            for (size_t i = before; i < log.size(); ++i)
                            {
                                double ppq = (double) log[i].sample * perSample;
                                const bool next = ppq >= loop - 0.01;
                                const int into = next ? pass + 1 : pass;
                                if (next) ppq -= loop;
                                if (into < 4) passes[(size_t) into].push_back ({ (int) std::lround (ppq * 96.0), log[i].voice });
                            }
                            at = (double) (head.sample + n) * perSample;   // (the host's samples are whole: up to half a one off at each turn)
                            if (at >= loop - 1.0e-7) { at = std::max (0.0, at - loop); if (at < 1.0e-6) at = 0.0; ++pass; }
                        }
                        const std::string what = std::string (turn == Turn::split ? "turning at a block's edge" : turn == Turn::inside ? "turning inside a block" : "the key a sample early")
                                               + ", blocks " + std::to_string (block) + (first ? ", 1st" : "") + ", keys " + std::to_string (keys);
                        for (auto& x : passes) std::sort (x.begin(), x.end());
                        for (size_t k = 1; k < 4; ++k)
                        {
                            const bool starts = ! passes[k].empty() && passes[k].front().first <= 1;
                            check (starts, what + ": pass " + std::to_string (k + 1) + " plays on its first beat");
                            check (passes[k] == passes[0], what + ": pass " + std::to_string (k + 1) + " as the first (" + std::to_string (passes[k].size()) + " / " + std::to_string (passes[0].size()) + " hits)");
                        }
                        check (passes[0].size() >= 40, what + ": a full pass (" + std::to_string (passes[0].size()) + " hits)");
                    }
    }
};
LoopSuite loopSuite;
} // namespace
