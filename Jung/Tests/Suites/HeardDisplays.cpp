// 1.5.1: the window's moving displays (lights, pads, playhead) wait until their sound is heard (Window/Live.h, HeardTime):
// all of them together, by the same time; what follows the hand or a click does not wait.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"
#include <vector>

using namespace jungtest;

namespace
{
struct HeardDisplaySuite final : Suite
{
    HeardDisplaySuite() : Suite ("Displays move with the heard sound", "R26") {}

    void run() override
    {
        TestJung p;
        p.setLayout (false);
        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        w.showGrooveEditor (true);
        w.getGrooveEditor().selectPattern (2);

        auto quiet = jung::window::Live::read (p.engine);
        auto hit = quiet;
        hit.playingPattern = hit.playheadPattern = 2;
        hit.drumsPlaying = true;
        hit.playheadPosition = 1.5f;
        ++hit.voiceTriggers[0];
        ++hit.bassTriggers;
        auto lit = [&]
        {
            return (w.getStrip (0).getLight() > 0.9f ? 1 : 0) + (w.getBassStrip().getLight() > 0.9f ? 1 : 0)
                 + (w.getSequencer().getShownPattern() == 2 ? 1 : 0) + (w.getGrooveEditor().getShownPlayhead() == 1.5f ? 1 : 0);
        };

        section ("A hit, its pad and the playhead show together, as long after it as the sound takes");
        auto at = std::chrono::steady_clock::now();
        auto tick = [&] (const jung::window::Live& now, double wait, int ms)
        {
            at += std::chrono::milliseconds (ms);
            w.showReading (now, wait, at);
        };
        for (double wait : { 0.0, 0.054, 0.352 })   // no wait; a light song; delay compensation
            for (bool uneven : { false, true })      // the wait is in real time: a late timer doesn't shift it
            {
                for (int i = 0; i < 60; ++i) tick (quiet, wait, 33);   // everything dark again
                same (lit(), 0);
                int shownAfter = -1, since = 0;
                for (int i = 0; i < 24; ++i)
                {
                    const int ms = uneven && i % 3 == 1 ? 70 : 33;
                    if (i > 0) since += ms;
                    tick (hit, wait, ms);
                    if (const int n = lit(); n > 0 && shownAfter < 0)
                    {
                        shownAfter = since;
                        same (n, 4, "all four in the same tick");
                    }
                }
                check (shownAfter >= (int) (wait * 1000.0) - 2 && shownAfter <= (int) (wait * 1000.0) + 70,
                       "waits " + std::to_string (wait) + " s: shown after " + std::to_string (shownAfter) + " ms");
            }

        section ("A pattern waiting for its beat is outlined at once and until it is heard");
        {
            for (int i = 0; i < 60; ++i) tick (quiet, 0.35, 33);
            auto waiting = quiet;
            waiting.pendingPattern = 2;
            auto& live = w.getContext().live;
            tick (waiting, 0.35, 33);
            same (live.pendingPattern, 2, "at once");
            for (int i = 0; i < 20; ++i)
            {
                tick (hit, 0.35, 33);   // the switch is processed, not yet heard
                check ((live.pendingPattern == 2) != (live.playingPattern == 2), "outlined or lit, never neither");
            }
            same (live.playingPattern, 2);
        }

        section ("Driven by hand, the newest reading at once");
        ++p.engine.voiceTriggers[1];
        w.refreshNow();
        check (w.getStrip (1).getLight() > 0.9f);

        section ("The engine tells the clock the host's whole block, and passes on the host's figure");
        {
            TestJung q;
            render (q, {}, 0.5, 8192);
            const double own = q.engine.heardClock.secondsToWait (48000.0, 0.033);
            atLeast (own, 0.1);
            q.engine.heardClock.hostSays (2.0);   // the host's own figure (delay compensation) counts at once
            atLeast (q.engine.heardClock.secondsToWait (48000.0, 0.033), 2.0);
            q.engine.heardClock.hostSays (-1.0);   // (1.2.0) a VST3 host's figure, in samples, counts the same way
            q.engine.heardClock.hostSaysSamples (96000.0);
            atLeast (q.engine.heardClock.secondsToWait (48000.0, 0.033), 2.0);
        }
    }
};

HeardDisplaySuite heardDisplaySuite;
} // namespace
