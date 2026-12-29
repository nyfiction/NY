// 1.10.0 (the owner): what aftertouch adds, any of three together: Triplets (the zones, as before), Velocity (on MASTER
// VELOCITY, so the drums and the bass) and Intensity (as the mod wheel). With one of the others on, the triplets wait for
// the second zone. A new Jung has Triplets and Intensity.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/Velocity.h"
#include "../../Source/Window/JungWindow.h"

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // C4: pattern 1
constexpr int a1 = 45 - jung::JungEngine::firstTestNote;                // a bass key
constexpr const char* names[] { jung::id::pressTriplets, jung::id::pressVelocity, jung::id::pressIntensity };

struct PressureAddsSuite final : Suite
{
    PressureAddsSuite() : Suite ("What pressure adds", "R28") {}

    using Log = std::vector<jung::JungEngine::TriggerRecord>;
    struct Take { Log drums, bass; int level = 0, bassLevel = 0; float bassDb = 0.0f; };

    static void choose (TestJung& p, int adds) { for (int i = 0; i < 3; ++i) p.set (names[i], (adds >> i) & 1 ? 1.0f : 0.0f); }

    // A verse with a bass line, 4 s at 120, Multi-Output; `adds` = Triplets 1 + Velocity 2 + Intensity 4
    static Take play (int adds, std::vector<Hit> extra, int blockSize = 512, float level2 = 0.0f)
    {
        Transport head;
        head.bpm = 120.0;
        head.playing = true;
        TestJung p;
        p.transport = &head;
        p.setLayout (true);
        p.engine.selectFactoryGroove ("twostep");
        p.set (jung::id::varAmount, 0.0f);
        choose (p, adds);
        if (level2 > 0.0f) p.set (jung::id::patPolyThreshold, level2);
        Log log;
        p.engine.testTriggerLog = &log;
        std::vector<Hit> hits { { 0.0, patternKeyVoice }, { 0.0, a1 } };
        hits.insert (hits.end(), extra.begin(), extra.end());
        const auto out = render (p, hits, 4.0, blockSize);
        p.engine.testTriggerLog = nullptr;
        Take t;
        for (const auto& h : log) (h.voice == 8 ? t.bass : t.drums).push_back (h);
        t.level = p.engine.densityLevel.load();
        t.bassLevel = p.engine.bassPressureLevel.load();
        t.bassDb = decibels (peak (out, 16, 2));
        return t;
    }
    static bool equal (const Log& a, const Log& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].sample != b[i].sample || a[i].voice != b[i].voice || a[i].note != b[i].note || std::abs (a[i].velocity - b[i].velocity) > 1.0e-6f)
                return false;
        return true;
    }
    static Hit pattern (double t, int v) { return { t, patternKeyVoice, 1.0f, v, true }; }
    static Hit bass (double t, int v) { return { t, a1, 1.0f, v, true }; }

    void engine()
    {
        section ("A new Jung: Triplets and Intensity");
        {
            TestJung p;
            same (p.get (names[0]), 1.0f); same (p.get (names[1]), 0.0f); same (p.get (names[2]), 1.0f);
        }
        const auto plain = play (0, {});
        check (plain.drums.size() > 10 && plain.bass.size() > 2, "drums and a bass line");
        {
            const auto t = play (0, { pattern (0.1, 127), bass (0.1, 127) });
            check (equal (t.drums, plain.drums) && equal (t.bass, plain.bass) && t.bassDb == plain.bassDb, "all three off: pressure does nothing");
        }

        section ("Triplets: both zones alone, only the second with another option");
        for (int adds = 0; adds < 8; ++adds)
            for (int pressure : { 30, 76, 127 })   // under LEVEL 1, between (0.6), over LEVEL 2
            {
                const auto t = play (adds, { pattern (0.1, pressure), bass (0.1, pressure) });
                const int zone = pressure == 30 ? 0 : pressure == 76 ? 1 : 2;
                const int want = (adds & 1) == 0 ? 0 : adds == 1 ? zone : zone == 2 ? 2 : 0;
                same (t.level, want, "drums, options " + std::to_string (adds) + " at " + std::to_string (pressure));
                same (t.bassLevel, want, "bass, options " + std::to_string (adds) + " at " + std::to_string (pressure));
            }

        section ("Intensity: a key's pressure is the mod wheel, for its own part");
        for (int v : { 20, 64, 105, 127 })
        {
            const auto wheel = play (0, { modWheelAt (0.3, v) });
            const auto onPattern = play (4, { pattern (0.3, v) }), onBass = play (4, { bass (0.3, v) });
            check (equal (onPattern.drums, wheel.drums), "a pattern key at " + std::to_string (v) + ": the drums as with the wheel");
            check (equal (onPattern.bass, plain.bass), "the bass as written");
            check (equal (onBass.bass, wheel.bass), "a bass key: the bass line as with the wheel");
            check (equal (onBass.drums, plain.drums), "the drums as written");
        }
        check (play (4, { pattern (0.3, 127) }).drums.size() > plain.drums.size(), "busier");
        check (equal (play (4, { modWheelAt (0.3, 100), pattern (0.4, 40) }).drums, play (0, { modWheelAt (0.3, 100) }).drums), "the higher of the two counts");
        {
            const auto let = play (4, { pattern (0.3, 127), pattern (2.0, 0) });
            Log after, want;
            for (const auto& h : let.drums) if (h.sample > (int64_t) (2.5 * sr)) after.push_back (h);
            for (const auto& h : plain.drums) if (h.sample > (int64_t) (2.5 * sr)) want.push_back (h);
            check (! want.empty() && equal (after, want), "easing off: as written again");
        }

        section ("With Triplets on too, Intensity and Velocity are complete at LEVEL 2 (1.10.4)");
        for (int v : { 10, 32, 50, 63 })   // LEVEL 2 at 50 %: a pressure does what twice as much did, the triplets not yet in
        {
            const auto wheel = play (0, { modWheelAt (0.3, 2 * v) });
            const auto onPattern = play (5, { pattern (0.3, v) }, 512, 0.5f), onBass = play (5, { bass (0.3, v) }, 512, 0.5f);
            same (onPattern.level, 0, "still straight");
            check (equal (onPattern.drums, wheel.drums), "a pattern key at " + std::to_string (v) + ": the drums as with the wheel at " + std::to_string (2 * v));
            check (equal (onBass.bass, wheel.bass), "a bass key: the bass line too");
            check (equal (play (4, { pattern (0.3, v) }, 512, 0.5f).drums, play (0, { modWheelAt (0.3, v) }).drums), "without Triplets: the whole range, as before");
            const auto both = play (3, { pattern (0.0, v) }, 512, 0.5f), alone = play (2, { pattern (0.0, 2 * v) });
            bool right = both.drums.size() == alone.drums.size();
            for (size_t i = 0; right && i < both.drums.size(); ++i)
                right = both.drums[i].sample < (int64_t) (0.6 * sr) || std::abs (both.drums[i].velocity - alone.drums[i].velocity) < 0.002f;
            check (right, "Velocity too");
        }
        same (jung::velocity::pressureAmount (0.8f, true, 0.8f), 1.0f, "all of it at LEVEL 2");
        same (jung::velocity::pressureAmount (1.0f, true, 0.8f), 1.0f, "and above");
        same (jung::velocity::pressureAmount (0.005f, true, 0.2f), 0.0f, "a resting hand: nothing");

        section ("Velocity: on MASTER VELOCITY, so the drums and the bass, whichever key is pressed");
        for (const auto& press : { pattern (0.0, 64), bass (0.0, 64) })
        {
            const auto t = play (2, { press });
            same (t.drums.size(), plain.drums.size(), "no hit added");
            int compared = 0;
            bool right = true;
            for (size_t i = 0; i < t.drums.size(); ++i)
                if (t.drums[i].sample > (int64_t) (0.6 * sr))   // the pressure's smoothing has settled
                {
                    ++compared;
                    right = right && std::abs (t.drums[i].velocity - jung::velocity::pushed (plain.drums[i].velocity, 100.0f * 64.0f / 127.0f)) < 0.002f;
                }
            check (right && compared > 8, "every drum harder by the pressure");
        }
        near (jung::velocity::master (-30.0f, 0, 0.0f, 0.0f, 0.5f), 20.0f, 1.0e-4f, "added to the knob");
        near (jung::velocity::master (60.0f, 1, 0.5f, 0.0f, 0.5f), 100.0f, 1.0e-4f, "and to its wheel, up to 100");
        {   // The bass line: heard, on Out 9, with its soft and loud notes
            auto soft = [] (std::vector<Hit> extra)
            {
                TestJung p;
                p.setLayout (false);
                choose (p, 2);
                p.engine.auditionSlot.store (jung::SampleManager::bassSlot);
                extra.push_back ({ 0.6, a1, 0.4f });
                const auto out = render (p, extra, 1.0);
                p.engine.auditionSlot.store (-1);
                return decibels (peak (out, 0, out.channels()));
            };
            const float gain = soft ({ { 0.0, 0, 1.0f, 127 } }) - soft ({ { 0.0, 0, 1.0f, 0 } });
            check (gain > 2.0f, "a soft bass note under full pressure is louder: +" + jung::text::fixed (gain, 1) + " dB");
        }

        section ("All together, the same at any block size");
        const std::vector<Hit> moves { pattern (0.2, 40), bass (0.33, 90), pattern (0.71, 80), pattern (1.2, 120), bass (1.4, 127), modWheelAt (1.9, 60),
                                       pattern (2.3, 30), bass (2.7, 0), pattern (3.1, 0) };
        const auto a = play (7, moves, 512), b = play (7, moves, -1), c = play (7, moves, 64);
        check (equal (a.drums, b.drums) && equal (a.drums, c.drums), "drums");
        check (equal (a.bass, b.bass) && equal (a.bass, c.bass), "bass");

        section ("A playing choice: presets leave it, a song keeps it");
        TestJung p;
        choose (p, 2);
        p.engine.applyPreset (2);
        same (p.get (names[0]), 0.0f, "a preset leaves it"); same (p.get (names[1]), 1.0f); same (p.get (names[2]), 0.0f);
        const auto song = p.engine.saveState();
        TestJung q;
        q.engine.loadState (song.data(), song.size());
        same (q.get (names[0]), 0.0f, "saved with the song"); same (q.get (names[1]), 1.0f); same (q.get (names[2]), 0.0f);
    }

    void window()
    {
        section ("The buttons and the meters");
        TestJung p;
        p.setLayout (false);
        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        auto& s = w.getSequencer();
        auto live = jung::window::Live::read (p.engine);
        auto show = [&] { w.showReading (live, 0.0); w.showReading (live, 0.0); };
        for (int i = 0; i < 3; ++i)
            same (s.getAdds (i).button.getToggleState(), i != 1, "lit at the start: Triplets and Intensity");
        same (s.zoneMarks(), 1, "with Intensity on, only the second zone is marked");
        s.getAdds (2).button.onClick();
        show();
        same (p.get (names[2]), 0.0f, "a click switches it off");
        same (s.zoneMarks(), 2, "Triplets alone: both zones");
        live.patternPressure = 0.6f; live.densityLevel = 1; live.bassPressure = 0.9f; live.bassPressureLevel = 2;
        show();
        same (s.pressureText (0), std::string ("polyrhythm 3s")); same (s.pressureText (1), std::string ("rolling"));
        same (s.getMasterVelocity().captionText(), std::string ("VELOCITY"), "the knob untouched");
        s.getAdds (1).button.onClick();
        show();
        same (s.getMasterVelocity().captionText(), std::string ("+100"), "Velocity with Triplets: all of it from LEVEL 2");
        live.bassPressure = 0.4f; live.patternPressure = 0.2f;
        show();
        same (s.getMasterVelocity().captionText(), std::string ("+50"), "half way there, the harder pressed key");
        s.getAdds (0).button.onClick();
        show();
        same (s.getMasterVelocity().captionText(), std::string ("+40"), "without Triplets: the pressure itself");
        same (s.zoneMarks(), 0, "no Triplets: no zones"); same (s.pressureText (0), std::string());
        for (const char* pid : names)
            check (w.getBindings().count (pid) == 1, std::string (pid) + " has its button");

        const auto first = s.getAdds (0).getBox(), last = s.getAdds (2).getBox(), drums = s.meterBounds (0), line = s.meterBounds (1);
        near (last.x, drums.x, 0.01f, "the meters begin under Intensity"); near (last.getRight(), drums.getRight(), 0.01f, "and end there");
        same (line.x, drums.x); same (line.w, drums.w);
        check (line.y >= drums.getBottom() + 1.0f && line.getBottom() <= s.getLevel (0).getBox().getBottom(), "one above the other, inside the row");
        near (s.getLevel (1).getBox().x, first.x + 1.0f, 0.01f, "LEVEL 2 begins under Triplets");
        same (s.getLevel (0).getBox().w, s.getLevel (1).getBox().w, "the sliders alike");
        check (s.getLevel (1).getBox().getRight() < drums.x - 40.0f, "clear of the meters' names");
    }

    void run() override
    {
        engine();
        window();
    }
};

PressureAddsSuite pressureAddsSuite;
} // namespace
