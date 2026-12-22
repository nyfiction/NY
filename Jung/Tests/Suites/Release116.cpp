// 0.116.0: the bass tone check (ToneCore): JungTool tone and SUGGEST EQ (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Presets.h"
#include "../../Source/ToneCheck.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

#include <cstdlib>

using namespace jungtest;

namespace
{
struct Release116Suite final : Suite
{
    Release116Suite() : Suite ("0.116.0: the bass tone check and SUGGEST EQ", "R19") {}

    void run() override
    {
        const auto lib = tempFolder ("JungToneLibrary");
        std::string log;
        check (jung::writeFactoryLibrary (lib, log, JUNG_IMPORTED_DIR) > 30, log);
        const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);

        section ("The approved basses (the targets' references) and the other played basses: nothing to change; each kind guessed");
        for (const auto& [name, kind] : { std::pair { "Meter Maid", tonecore::Instrument::electricBass },
                                          std::pair { "Specta Funk", tonecore::Instrument::electricBass },
                                          std::pair { "Tower of Shower", tonecore::Instrument::electricBass },
                                          std::pair { "Brand New Bag", tonecore::Instrument::electricBass },
                                          std::pair { "Flats Push", tonecore::Instrument::fretlessBass },
#if JUNG_LOCAL_PRESETS
                                          std::pair { "Produce", tonecore::Instrument::fretlessBass },
#endif
                                          std::pair { "Big Apple", tonecore::Instrument::uprightBass } })
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex (name));
            const auto rep = jung::tone::check (p.engine, false);
            check (rep.instrument == kind && ! rep.synth, name);
            check (! rep.suggestion.changed, std::string (name) + ": " + jung::text::join (jung::tone::describe (rep), " | "));
            note ("  " + std::string (name) + ": " + jung::text::fixed (rep.bassVsDrumsLu, 1) + " LU, nothing to change");
        }

        section ("A synth bass: measured, nothing suggested");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Two-Step (Classic Kit)"));
            const auto rep = jung::tone::check (p.engine, false);
            check (rep.synth && ! rep.suggestion.changed && ! rep.profile.empty());
        }

        // 1.2.0: the old flatwound "Electric Funk" bass (this test's muddy example) is gone: the P-Bass made dull and muddy
        // by hand (LoMID +12 dB at 300 Hz, the filter at 300 Hz) stands in.
        auto muddy = [this] (TestJung& p)
        {
            p.engine.selectProgram (jung::presetIndex ("Tower of Shower"));
            check (p.engine.applyBassKit ("bass-precision-fingers"));
            p.set (jung::id::bass::midGain, 12.0f);
            p.set (jung::id::bass::midFreq, 300.0f);
            p.set (jung::id::bass::cutoff, 300.0f);
        };
        section ("Tower of Shower with a dull, muddy bass: a proposal; the processor itself untouched; the same twice");
        {
            TestJung p;
            muddy (p);
            const auto before = jung::tone::currentSettings (p.engine);
            const auto rep = jung::tone::check (p.engine, false);
            for (const auto& line : jung::tone::describe (rep))
                note ("  " + line);
            check (rep.suggestion.changed && (rep.suggestion.after.eq.loMidGainDb < before.eq.loMidGainDb
                                              || rep.suggestion.after.cutoffHz > before.cutoffHz), "a LoMID cut or the filter opened");
            const auto after = jung::tone::currentSettings (p.engine);
            check (after.eq.loMidGainDb == before.eq.loMidGainDb && after.eq.hiMidGainDb == before.eq.hiMidGainDb
                   && after.eq.lowGainDb == before.eq.lowGainDb && after.cutoffHz == before.cutoffHz, "check puts the settings back");
            const auto again = jung::tone::check (p.engine, false);
            // 1.2.0: within 0.001 dB (the FFT's rounding can differ by a millionth of a dB between two runs); 1.3.0: 0.01 dB
            // (on Windows two runs measured 0.003 dB apart, the suggestion identical)
            bool sameBands = again.profile.bandDb.size() == rep.profile.bandDb.size();
            for (size_t i = 0; sameBands && i < rep.profile.bandDb.size(); ++i)
                sameBands = std::abs (again.profile.bandDb[i] - rep.profile.bandDb[i]) < 0.01;
            double worst = 0;
            for (size_t i = 0; i < std::min (rep.profile.bandDb.size(), again.profile.bandDb.size()); ++i)
                worst = std::max (worst, std::abs (again.profile.bandDb[i] - rep.profile.bandDb[i]));
            check (sameBands && again.suggestion.after.eq.loMidGainDb == rep.suggestion.after.eq.loMidGainDb
                   && again.suggestion.after.cutoffHz == rep.suggestion.after.cutoffHz,
                   "deterministic (bands differ by up to " + jung::text::fixed (worst, 6) + " dB; LoMID "
                       + jung::text::fixed (rep.suggestion.after.eq.loMidGainDb, 4) + " / " + jung::text::fixed (again.suggestion.after.eq.loMidGainDb, 4)
                       + " dB, cutoff " + jung::text::fixed (rep.suggestion.after.cutoffHz, 2) + " / " + jung::text::fixed (again.suggestion.after.cutoffHz, 2) + " Hz)");
        }

        section ("SUGGEST EQ: the button opens the panel; the panel's report; Apply sets the proposal, Cancel nothing");
        {
            TestJung p;
            p.setLayout (false);
            muddy (p);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            w.selectVoice (jung::numVoices);
            auto& bassPanel = w.getBassPanel();
            auto& button = bassPanel.getSuggestButton();
            // the button inside the bass panel (a child of it: its box is in the panel's coordinates)
            check (button.getParentComponent() == &bassPanel, "a child of the bass panel");
            const auto inPanel = button.getBox();
            const auto panelBox = bassPanel.getLocalBox();
            check (button.isVisible() && inPanel.x >= panelBox.x && inPanel.y >= panelBox.y
                   && inPanel.getRight() <= panelBox.getRight() && inPanel.getBottom() <= panelBox.getBottom(), "the button in the bass panel");
            auto& panel = w.getTonePanel();
            button.click();
            check (panel.isVisible(), "the button opens it");
            panel.close();
            const auto before = jung::tone::currentSettings (p.engine);
            panel.runNow();
            check (panel.hasReport() && panel.getApplyButton().isEnabled());
            check (jung::text::contains (panel.getDetailText(), "CUTOFF"), panel.getDetailText());
            check (panel.getVerdictText() == "Needs work", panel.getVerdictText());   // 0.117.0 (1.2.0: the filter more than an octave)
            if (! outputFolder().empty())
                check (jung::kit::snapshot (w, outputFolder() / "tone_panel.png", 2.0f), "tone_panel.png");
            panel.close();
            const auto untouched = jung::tone::currentSettings (p.engine);
            check (untouched.eq.loMidGainDb == before.eq.loMidGainDb, "Cancel: nothing");
            panel.runNow();
            const auto proposal = panel.getReport()->suggestion.after;
            panel.apply();
            const auto applied = jung::tone::currentSettings (p.engine);
            near (applied.eq.loMidGainDb, proposal.eq.loMidGainDb, 0.05f);
            near (applied.eq.loMidFreqHz, proposal.eq.loMidFreqHz, 1.0f);
            near (applied.eq.hiMidGainDb, proposal.eq.hiMidGainDb, 0.05f);
            near (applied.eq.lowGainDb, proposal.eq.lowGainDb, 0.05f);
            check (! panel.isVisible() && p.engine.isBassKitEdited(), "applied: the bass kit reads (edited)");
        }
        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
        std::error_code ec;
        std::filesystem::remove_all (lib, ec);
    }
};

Release116Suite release116Suite;
} // namespace
