// 1.9.0 (the owner): MASTER VELOCITY moves every drum and the bass at once, on top of each voice's own VELOCITY; a wheel can
// add to it while the knob stays. And its row in the window: sliders, one grid, the wheels moved up from the footer.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/Velocity.h"
#include "../../Source/Presets.h"
#include "../../Source/Seq/GrooveParser.h"
#include "../../Source/Window/JungWindow.h"

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // C4: pattern 1

struct MasterVelocitySuite final : Suite
{
    MasterVelocitySuite() : Suite ("MASTER VELOCITY", "R27") {}

    using Log = std::vector<jung::JungEngine::TriggerRecord>;

    // The strengths of voices 1-8 played by keys at 0.6, after `before`
    static std::vector<float> strengths (TestJung& p, std::vector<Hit> before = {})
    {
        for (int v = 0; v < 8; ++v) before.push_back ({ 0.1 + v * 0.02, v, 0.6f });
        render (p, before, 0.4);
        std::vector<float> out;
        for (int v = 0; v < 8; ++v) out.push_back (p.engine.voiceVelocity[(size_t) v].load());
        return out;
    }

    static float bassDb (TestJung& p, std::vector<Hit> before = {})
    {
        p.engine.auditionSlot.store (jung::SampleManager::bassSlot);
        before.push_back ({ 0.1, 45 - jung::JungEngine::firstTestNote, 0.6f });
        const auto out = render (p, before, 0.5);
        p.engine.auditionSlot.store (-1);
        return decibels (peak (out, 0, out.channels()));
    }

    void engine()
    {
        section ("The sum: the knob, its wheel, the voice's own VELOCITY, always within -100..+100");
        using jung::velocity::master;
        same (master (10.0f, 0, 1.0f, 1.0f), 10.0f, "None: the wheels do nothing");
        same (master (10.0f, 1, 0.5f, -1.0f), 60.0f, "Mod: half way up adds 50");
        same (master (10.0f, 1, 1.0f, 0.0f), 100.0f, "no further than 100");
        same (master (0.0f, 1, 0.008f, 0.0f), 0.0f, "a wheel resting a hair above 0 adds nothing");
        same (master (20.0f, 2, 1.0f, -0.5f), -30.0f, "Pitch: half way down takes 50");
        same (jung::velocity::together (-80.0f, -50.0f), -100.0f, "with the voice's own");

        TestJung p;
        p.setLayout (false);
        section ("At 0 nothing changes; the knob moves all eight drums and the bass");
        same (p.get (jung::id::masterPush), 0.0f, "0 to begin with");
        same (p.get (jung::id::masterPushBy), 0.0f, "moved by nothing");
        for (float v : strengths (p)) near (v, 0.6f, 0.01f, "as played");
        const float bassAt0 = bassDb (p);
        for (float knob : { -60.0f, 60.0f })
        {
            p.set (jung::id::masterPush, knob);
            for (float v : strengths (p)) near (v, jung::velocity::pushed (0.6f, knob), 0.01f, "every drum");
            const float moved = bassDb (p) - bassAt0;
            check (knob < 0 ? moved < -2.0f : moved > 1.0f, "the bass too: " + jung::text::fixed (moved, 1) + " dB");
        }
        p.set (jung::id::masterPush, 30.0f);
        p.set ("v2_push", -50.0f);
        auto s = strengths (p);
        near (s[1], jung::velocity::pushed (0.6f, -20.0f), 0.01f, "added to the voice's own VELOCITY");
        near (s[2], jung::velocity::pushed (0.6f, 30.0f), 0.01f, "the others by the knob alone");
        p.set ("v2_push", 0.0f);
        p.set (jung::id::masterPush, 0.0f);

        section ("The wheels: only the chosen one moves it, the knob stays, and it can come back");
        p.set (jung::id::masterPushBy, 1.0f);
        near (strengths (p, { modWheelAt (0.05, 127) })[0], jung::velocity::pushed (0.6f, 100.0f), 0.01f, "mod wheel up");
        near (bassDb (p, { modWheelAt (0.05, 127) }) - bassAt0, 20.0f * std::log10 (jung::velocity::bassGain (0.6f, 100.0f)), 1.5f, "the bass follows the wheel");
        near (strengths (p, { modWheelAt (0.05, 0) })[0], 0.6f, 0.01f, "and down again");
        near (strengths (p, { pitchWheelAt (0.05, 0) })[0], 0.6f, 0.01f, "the pitch wheel does nothing here");
        p.set (jung::id::masterPushBy, 2.0f);
        near (strengths (p, { pitchWheelAt (0.05, 0) })[0], jung::velocity::pushed (0.6f, -100.0f), 0.01f, "pitch wheel down");
        near (strengths (p, { pitchWheelAt (0.05, 16383) })[0], jung::velocity::pushed (0.6f, 100.0f), 0.01f, "pitch wheel up");
        near (strengths (p, { pitchWheelAt (0.05, 8192) })[0], 0.6f, 0.01f, "let go");
        same (p.get (jung::id::masterPush), 0.0f, "the knob never moved");

        section ("Patterns too, from the wheel's own sample, the same at any block size");
        auto pattern = [] (int blockSize)
        {
            TestJung q;
            q.setLayout (false);
            q.set (jung::id::varAmount, 0.0f);
            q.set (jung::id::masterPushBy, 2.0f);
            Log log;
            q.engine.testTriggerLog = &log;
            render (q, { { 0.0, patternKeyVoice }, pitchWheelAt (1.03, 0), pitchWheelAt (2.51, 8192) }, 4.0, blockSize);
            q.engine.testTriggerLog = nullptr;
            return log;
        };
        const auto a = pattern (512), b = pattern (-1), c = pattern (64);
        check (a.size() > 20 && a.size() == b.size() && a.size() == c.size(), std::to_string (a.size()) + " hits");
        bool equal = a.size() == b.size() && a.size() == c.size(), softer = true;
        for (size_t i = 0; equal && i < a.size(); ++i)
        {
            equal = a[i].velocity == b[i].velocity && a[i].velocity == c[i].velocity && a[i].sample == b[i].sample && a[i].sample == c[i].sample;
            const double t = (double) a[i].sample / sr;
            if (t > 1.04 && t < 2.5) softer = softer && a[i].velocity < 0.31f;
        }
        check (equal, "the same hits at every block size");
        check (softer, "every hit soft while the wheel is down");

        section ("A playing choice: presets leave it, a song keeps it");
        p.set (jung::id::masterPush, -35.0f);
        p.engine.applyPreset (1);
        same (p.get (jung::id::masterPush), -35.0f, "a preset leaves the knob");
        same (p.get (jung::id::masterPushBy), 2.0f, "and its wheel");
        check (! p.engine.isKitEdited(), "the kit isn't edited by it");
        const auto song = p.engine.saveState();
        TestJung q;
        q.engine.loadState (song.data(), song.size());
        same (q.get (jung::id::masterPush), -35.0f, "saved with the song");
        same (q.get (jung::id::masterPushBy), 2.0f, "its wheel too");
    }

    void window()
    {
        section ("The row: one grid");
        TestJung p;
        p.setLayout (false);
        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        auto& s = w.getSequencer();
        const auto menu = s.getPitchWheel().getBox(), meter = s.wheelMeter(), three = s.getMovedBy().getBox(), mod = s.getModWheelButton().getBox();
        same (menu.x, meter.x, "the pitch wheel menu and the mod wheel meter: left edges");
        same (menu.getRight(), meter.getRight(), "right edges");
        same (three.x, mod.x, "None / Mod / Pitch and the mod wheel button: left edges");
        same (three.getRight(), mod.getRight(), "right edges");
        same (menu.getBottom(), three.getBottom(), "row 1's bottom");
        near (meter.y + meter.h * 0.5f, mod.y + mod.h * 0.5f, 0.01f, "the meter centred on row 2");
        same (s.getSwing().getBox().y, mod.y, "SWING in row 2");
        same (s.getAmount().getBox().y, mod.y, "AMOUNT in row 2");
        same (s.getLevel (0).getBox().w, s.getLevel (1).getBox().w, "LEVEL 1 and 2 alike");
        check (s.padBounds (11).getBottom() + 23.0f <= jung::window::SequencerPanel::panelHeight, "the pads and their clear buttons fit");

        section ("Every pattern's name fits its pad in one line");
        const float room = s.padBounds (0).w - 2.0f * jung::window::SequencerPanel::padInset;
        int cut = 0;
        for (const auto& g : jung::factoryGrooves())
        {
            std::string e;
            const auto groove = jung::parseGroove (g.json, e);
            for (const auto& pattern : groove->patterns)
                if (const auto shown = jung::window::SequencerPanel::padName (pattern.name, room);
                    jung::kit::textWidth (shown, jung::window::font (12.0f)) * jung::window::SequencerPanel::smallestName > room)
                {
                    ++cut;
                    note ("    cut: " + std::string (g.name) + ": " + shown);
                }
        }
        same (cut, 0, "none cut off");

        section ("The sliders");
        auto& amount = s.getAmount();
        const auto t = amount.trackArea();
        auto press = [&] (jung::window::Slider& slider, float x, float to)
        {
            jung::kit::Mouse m;
            m.position = m.downPosition = { x, 13.0f };
            slider.mouseDown (m);
            m.position.x = to;
            slider.mouseDrag (m);
            const auto shown = slider.captionText();
            slider.mouseUp (m);
            return shown;
        };
        press (amount, t.getRight() - 6.0f, t.getRight() - 6.0f);
        near (p.get (jung::id::varAmount), 1.0f, 0.001f, "a press at the end: 100 %");
        const auto shown = press (amount, t.getRight() - 6.0f, t.x + t.w * 0.5f);
        near (p.get (jung::id::varAmount), 0.5f, 0.01f, "dragged to the middle");
        same (shown, std::string ("50 %"), "its value in its name's place meanwhile");
        same (amount.captionText(), std::string ("AMOUNT"), "then its name again");
        press (amount, 3.0f, 3.0f);
        near (p.get (jung::id::varAmount), 0.5f, 0.01f, "a click on its name changes nothing");
        amount.mouseDoubleClick ({});
        near (p.get (jung::id::varAmount), 0.3f, 0.01f, "double-click: the default");
        press (s.getSwing(), s.getSwing().trackArea().x + 6.0f, s.getSwing().getWidth() + 50.0f);
        near (p.get (jung::id::swing), 0.75f, 0.001f, "no further than its end");

        section ("The knob shows what is played and stays where it is");
        auto live = jung::window::Live::read (p.engine);
        same (s.getMasterVelocity().captionText(), std::string ("VELOCITY"), "0: its name");
        p.set (jung::id::masterPush, 10.0f);
        s.getMovedBy().getButton (1).onClick();
        same (p.get (jung::id::masterPushBy), 1.0f, "Mod chosen");
        live.modWheel = 0.5f;
        w.showReading (live, 0.0);
        w.showReading (live, 0.0);
        same (s.getMasterVelocity().captionText(), std::string ("+60"), "the knob's 10 and the wheel's 50");
        near (s.getMasterVelocity().shownPlayed(), 0.8f, 0.001f, "its arc");
        near (s.getMasterVelocity().shownPosition(), 0.55f, 0.001f, "the knob at +10");
        s.getModWheelButton().onClick();
        same (p.get (jung::id::modWheelMode), 0.0f, "the mod wheel button still works");
        same (s.getModWheelButton().getButtonText(), std::string ("Mod wheel: Off"), "and says so");
        for (const char* pid : { jung::id::masterPush, jung::id::masterPushBy, jung::id::pitchBendRange, jung::id::modWheelMode })
            check (w.getBindings().count (pid) == 1, std::string (pid) + " has its control");
    }

    void run() override
    {
        engine();
        window();
    }
};

MasterVelocitySuite masterVelocitySuite;
} // namespace
