// The sample voices' pitch and low-pass (0.3.0), and the Getting Started guide's pictures with the release screenshot
// (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Presets.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/BassWindow.h"
#include "../../Source/Window/Kit/Kit.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)
constexpr int firstTestNote = jung::JungEngine::firstTestNote;

struct SampleToneSuite final : Suite
{
    SampleToneSuite() : Suite ("Sample pitch and low-pass", "R2") {}

    static double rms (const Audio& b) { return std::sqrt (energy (b, 0, 0.05, 0.45) / (0.4 * sr)); }

    void run() override
    {
        section ("Pitch +12 doubles the speed; it adds to Tune");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.setVoice (0, jung::id::samplePitch, 12.0f);
            auto out = render (p, { { 0.0, 0 } }, 0.8);
            near (crossingRate (out, 0.02, 0.2), 1760.0, 20.0);
            near (lastSound (out), 0.25, 0.005);
            p.setVoice (0, jung::id::tune, -12.0f);
            out = render (p, { { 0.0, 0 } }, 0.8);
            near (crossingRate (out, 0.05, 0.45), 880.0, 10.0);
        }

        section ("Low-pass: open = bit-identical to no filter; closed lowers a 440 Hz sine smoothly");
        {
            TestJung a, b;
            setupSampleVoice (a, "factory:Test/Sine_48k");
            setupSampleVoice (b, "factory:Test/Sine_48k");
            b.setVoice (0, jung::id::sampleLp, 20000.0f);
            b.setVoice (0, jung::id::sampleLpRes, 0.0f);
            const auto ref = render (a, { { 0.0, 0 } }, 0.6);
            const auto open = render (b, { { 0.0, 0 } }, 0.6);
            float diff = 0.0f;
            for (int i = 0; i < ref.frames(); ++i)
                diff = std::max (diff, std::abs (ref.at (0, i) - open.at (0, i)));
            same (diff, 0.0f, "open filter is bypassed");

            double last = rms (ref);
            for (float hz : { 4000.0f, 1000.0f, 440.0f, 200.0f })
            {
                b.setVoice (0, jung::id::sampleLp, hz);
                const double r = rms (render (b, { { 0.0, 0 } }, 0.6));
                note ("  cutoff " + jung::text::fixed (hz, 0) + " Hz: rms " + jung::text::fixed (r, 4));
                check (r < last + 1.0e-3, "darker as the cutoff falls");
                last = r;
            }
            check (last < 0.05, "4-pole: a 200 Hz cutoff takes most of 440 Hz away");
        }

        section ("Resonance: a peak near the cutoff, stable at full resonance, follows the cutoff mod");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.setVoice (0, jung::id::sampleLp, 450.0f);
            const double flat = rms (render (p, { { 0.0, 0 } }, 0.6));
            p.setVoice (0, jung::id::sampleLpRes, 0.8f);
            const double resonant = rms (render (p, { { 0.0, 0 } }, 0.6));
            note ("  440 Hz at a 450 Hz cutoff: rms " + jung::text::fixed (flat, 4) + " -> " + jung::text::fixed (resonant, 4) + " with resonance");
            check (resonant > flat, "resonance lifts the cutoff region");
            p.setVoice (0, jung::id::sampleLpRes, 1.0f);
            const auto full = render (p, { { 0.0, 0 } }, 0.6);
            check (allFinite (full) && peak (full, 0, 2) < 2.0f, "stable");

            // Mod slot 1: cutoff, -1 (down 5 octaves) from velocity -> much darker.
            p.setVoice (0, jung::id::sampleLpRes, 0.0f);
            p.set (jung::modParamKey (0, 0, jung::id::modSource), 3.0f);   // velocity
            p.set (jung::modParamKey (0, 0, jung::id::modDest), 1.0f);     // cutoff
            p.set (jung::modParamKey (0, 0, jung::id::modAmount), -1.0f);
            const double modded = rms (render (p, { { 0.0, 0 } }, 0.6));
            check (modded < 0.3 * flat, "cutoff modulation reaches the ladder: " + jung::text::fixed (modded, 4));
        }
    }
};

// The Getting Started guide's pictures (docs/guide): the real window with the factory library,
// written to <test output>/guide/. Tools/make_installer.sh prints the guide to PDF from them.
struct GuideScreenshotSuite final : Suite
{
    GuideScreenshotSuite() : Suite ("Guide screenshots", "Docs") {}

    // Draws the window at the current design scale x `scale` into <test output>/<relative> (the image is checked
    // even when nothing is written); returns its size.
    std::pair<int, int> write (auto& w, const std::string& relative, float scale = 2.0f)
    {
        w.refreshNow();
        auto image = jung::kit::renderImage (w, scale);
        check (image.isValid(), relative);
        if (! image.isValid())
            return { 0, 0 };
        if (! outputFolder().empty())
        {
            const auto file = outputFolder() / relative;
            std::error_code ec;
            fs::create_directories (file.parent_path(), ec);
            fs::remove (file, ec);
            image.save (eacp::FilePath (file.string()));
            check (fs::is_regular_file (file), "written: " + relative);
        }
        return { image.width(), image.height() };
    }

    void run() override
    {
        // Published pictures never show this machine's temporary folder (the footer's library path).
        jung::window::JungWindow::shownLibraryPath = "/Library/Application Support/NY/Jung/Samples";
        struct Reset { ~Reset() { jung::window::JungWindow::shownLibraryPath = {}; jung::kit::setDesignScale (1.0f); } } resetPath;

        section ("The window with the factory library, a pattern playing, and the Groove editor");
        const auto lib = tempRoot() / "JungTestsPlain" / "JungGuideLibrary";
        {
            std::error_code ec;
            fs::create_directories (lib, ec);
        }
        std::string log;
        jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR));
        const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);

        {   // 0.110.1: the release screenshot (GitHub, Tools/publish_release.sh): the main window at its normal size
            // (1120 x 637 points, at 2x = 2240 x 1274 pixels), demo content only: a factory preset made of Jung's own
            // generated drums and a synth bass (no recording's name on screen), the installed library path in the
            // footer (never this machine's temporary folder). (1.1.0: drawn first, at the window's shown scale 0.875,
            // then the scale goes back to 1 for the guide's pictures.)
            jung::kit::setDesignScale (jung::window::JungWindow::shownScale);
            Transport h2;
            h2.bpm = 174.0;
            TestJung r;
            r.set (jung::id::varFills, 0.5f);   // as a new Jung shows it
            r.transport = &h2;
            r.setLayout (false);
            r.engine.selectProgram (jung::presetIndex ("Two-Step (Classic Kit)"));
            r.engine.selectedVoice = 7;   // the break (Jung's own, rendered from its generated drums)
            jung::window::Edits edits;
            jung::window::JungWindow ed (r.engine, edits);
            ed.setBounds (jung::kit::Box { 0, 0, jung::window::JungWindow::width, jung::window::JungWindow::height });
            render (r, { { 0.0, patternKeyVoice + 4 }, { 0.0, 40 - firstTestNote },
                         { 0.3, 0, 1.0f, 76 }, modWheelAt (0.3, 70) }, 2.0);
            ed.refreshNow();
            for (int v = 0; v < jung::numVoices; ++v)   // demo content: the Classic kit's generated sounds
            {
                const auto id = sampleInVoice (r, v);
                check (id.empty() || jung::text::startsWith (id, "factory:Classic/") || jung::text::startsWith (id, "factory:Breaks/"), id);
            }
            for (const auto& s : r.engine.getSounds())
                check (jung::text::startsWith (s.sample, "factory:Classic/"), s.sample);
            same ((int) r.get (jung::id::bass::mode), 0, "a synth bass");
            const auto size = write (ed, "release/screenshot.png", 2.0f);
            check (size.first == 2240 && size.second == 1274, "2240 x 1274: " + std::to_string (size.first) + " x " + std::to_string (size.second));
        }
        jung::kit::setDesignScale (1.0f);

        {
            Transport head;
            head.bpm = 98.0;
            TestJung p;   // 1.7.0: Big Apple (the downloads' first preset; a new Jung's there)
            p.set (jung::id::varFills, 0.5f);   // as a new Jung shows it
            p.transport = &head;
            p.setLayout (false);
            p.engine.selectProgram (jung::presetIndex ("Big Apple"));
            p.engine.selectedVoice = 0;   // the kick, a sample of its own: sample controls
            jung::window::Edits edits;
            jung::window::JungWindow editor (p.engine, edits);
            editor.setBounds (jung::kit::Box { 0, 0, jung::window::JungWindow::width, jung::window::JungWindow::height });
            // Pattern 4 held, light pressure (level 1), the mod wheel half way up.
            render (p, { { 0.0, patternKeyVoice + 4 }, { 0.0, 40 - firstTestNote }, { 0.0, 43 - firstTestNote },
                         { 0.3, 0, 1.0f, 76 }, modWheelAt (0.3, 70) }, 2.0);   // 0.37.0: 0.6 = level 1 (LEVEL 1 at 40 %)   // 0.29.0: the bass on E G (E minor)
            editor.refreshNow();
            same (p.engine.getSamples().getSampleId (0), std::string ("factory:BigApple/Drum Kick Bold"));
            const auto mainSize = write (editor, "guide/main.png");
            check (mainSize.first == 2560 && mainSize.second == 1456, "2560 x 1456");

            editor.showGrooveEditor (true);
            editor.getGrooveEditor().selectPattern (3);
            render (p, { { 0.0, patternKeyVoice + 4 } }, 1.0, 512, false);
            write (editor, "guide/groove_editor.png");

            editor.showGrooveEditor (false);   // 0.29.0: the bass selected
            p.engine.applyBassKit ("bass-fretless-flats-steady");   // 1.7.0: the owner's fretless (held / short takes)
            editor.refreshNow();
            editor.selectVoice (jung::numVoices);
            write (editor, "guide/bass.png");

            // 0.75.0: the sample zone viewer, from the bass panel's ZONES button (Pushy: the fretless multi-sample)
            {
                auto& viewer = editor.getSampleViewer();
                check (editor.getBassPanel().getZonesButton().isEnabled());
                editor.getBassPanel().getZonesButton().click();
                check (viewer.isVisible() && viewer.isBass());
                const auto info = p.engine.getLibrary().find (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot));
                check (info.has_value());
                if (info.has_value())
                {
                    same ((int) viewer.getZones().size(), (int) info->markers.size(), "one zone per marker");
                    for (size_t z = 0; z < viewer.getZones().size() && z < info->roots.size(); ++z)
                        same (viewer.getZones()[z].root, info->roots[z]);
                    // The map is the engine's own choice: a held E1 plays a held-note (vibrato) take, a short C2 a short-note take.
                    for (bool held : { false, true })
                        for (int n = jung::window::SampleViewer::mapLow; n <= jung::window::SampleViewer::mapHigh; ++n)
                        {
                            const auto e = viewer.mapFor (n, held);
                            check (e.zone >= 0 && e.zone < (int) viewer.getZones().size());
                            if (e.zone >= 0 && e.zone < (int) viewer.getZones().size())
                                same (e.shift, n - viewer.getZones()[(size_t) e.zone].root);
                        }
                    const int shortC2 = viewer.mapFor (36, false).zone, heldC2 = viewer.mapFor (36, true).zone;
                    if (shortC2 >= 0 && heldC2 >= 0)
                    {
                        same (viewer.getZones()[(size_t) shortC2].tag, 0);
                        same (viewer.getZones()[(size_t) heldC2].tag, 1);
                    }
                }
                viewer.selectZone (viewer.mapFor (36, true).zone);
                write (editor, "guide/sample_zones_bass.png");
                viewer.close();
                check (! viewer.isVisible());
            }
            p.engine.selectProgram (jung::presetIndex ("Two-Step (Classic Kit)"));   // 1.7.0: a break of Jung's own
            editor.refreshNow();
            editor.selectVoice (7);
            {
                auto& viewer = editor.getSampleViewer();
                editor.getVoicePanel (7).getZonesButton().click();
                check (viewer.isVisible() && ! viewer.isBass());
                same ((int) viewer.getZones().size(), 16, "the break: 16 markers");
                viewer.selectZone (4);
                write (editor, "guide/sample_zones_drum.png");
                viewer.close();
            }

            {   // 1.12.0: the SOUNDS page: a snare's voice with its ghosts and a few more
                p.engine.selectProgram (jung::presetIndex ("Big Apple"));
                editor.refreshNow();
                editor.openSounds (1);
                auto& page = editor.getSoundsPanel();
                check (page.isVisible() && p.engine.soundsOfVoice (1).size() == 2, "the snare and its ghosts");
                check (page.addSound ("factory:Snares/Drum Rimshot Synth") && page.addSound ("factory:Snares/Drum Clap Synth"), "two more");
                page.select (p.engine.soundsOfVoice (1).front());
                write (editor, "guide/sounds.png");
                page.close();
                p.engine.selectProgram (jung::presetIndex ("Two-Step (Classic Kit)"));
                editor.refreshNow();
            }

            // 0.27.0: the preset key editor
            p.set (jung::id::presetKeys, 1.0f);
            editor.getPresetKeysPanel().open();
            write (editor, "guide/preset_keys.png");

            // 1.11.0: NOTES mode, two keys held and the hi-hat half open
            editor.getPresetKeysPanel().close();
            p.engine.selectProgram (jung::presetIndex ("Big Apple"));
            p.set (jung::id::playMode, 1.0f);
            p.engine.updateNoteMap();
            editor.refreshNow();
            editor.selectVoice (1);
            render (p, { modWheelAt (0.0, 64), { 0.05, 42 - firstTestNote }, { 0.05, 38 - firstTestNote } }, 0.1, 512, false);
            editor.getNotesPanel().selectKey (49);
            editor.refreshNow();
            check (editor.isShowingNotes());
            write (editor, "guide/notes.png");

            // 1.11.0: JungBass, an A held
            TestJung b (true);
            b.prepare();
            b.engine.applyPreset (jung::presetIndex ("Big Apple"));
            jung::window::Edits bassEdits;
            jung::window::BassWindow bassWindow (b.engine, bassEdits);
            bassWindow.setBounds (jung::kit::Box { 0, 0, jung::window::BassWindow::width, jung::window::BassWindow::height });
            bassWindow.refreshNow();
            render (b, { { 0.02, 33 - firstTestNote } }, 0.1, 512, false);
            bassWindow.refreshNow();
            write (bassWindow, "guide/jungbass.png");
        }
        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
    }
};

SampleToneSuite sampleToneSuite;
GuideScreenshotSuite guideScreenshotSuite;
} // namespace
