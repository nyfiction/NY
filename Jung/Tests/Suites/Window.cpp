// M0 / M9: the window (ported from the old test file's EditorTests, 1.1.0: the eacp window, JungWindow).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;

namespace
{
// A window on `p`'s engine, laid out at its design size (the design scale must be set before it is built)
struct TestWindow
{
    jung::window::Edits edits;
    jung::window::JungWindow w;
    explicit TestWindow (TestJung& p) : w (p.engine, edits)
    {
        w.setBounds (jung::kit::Box { 0, 0, jung::window::JungWindow::width, jung::window::JungWindow::height });
        w.refreshNow();
    }
};

struct EditorSuite final : Suite
{
    EditorSuite() : Suite ("Editor", "M0") {}

    void snapshot (jung::kit::Component& c, const std::string& name)
    {
        if (outputFolder().empty())
            return;
        std::error_code ec;
        std::filesystem::create_directories (outputFolder(), ec);
        const auto file = outputFolder() / name;
        std::filesystem::remove (file, ec);
        check (jung::kit::snapshot (c, file, 2.0f), "snapshot " + name);
    }

    void run() override
    {
        jung::kit::setDesignScale (1.0f);

        section ("Editor opens at its fixed size and paints");
        {
            TestJung p;
            TestWindow t (p);
            same (t.w.getWidth(), 1280.0f, "width");
            same (t.w.getHeight(), 728.0f, "height");
        }

        section ("Every parameter has a control in the window (M9)");
        {
            TestJung p;
            TestWindow t (p);
            std::vector<std::string> missing;
            const auto& table = jung::params::table();
            int own = 0;   // (JungBass's own parameters are in its window: Suites/JungBass.cpp)
            for (const auto& param : table)
                own += jung::params::isForHost (param, false) ? 1 : 0;
            for (const auto& param : table)
                if (jung::params::isForHost (param, false) && t.w.getBindings().count (param.id) == 0)
                    missing.push_back (param.id);
            check (missing.empty(), "not in the window: " + jung::text::join (missing, ", "));
            same ((int) t.w.getBindings().size(), own, "bindings");
        }

        section ("Strips name the sounds; the panel follows the selected voice's mode; missing samples show");
        {
            Transport head;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.setVoice (2, jung::id::mode, 1.0f);
            p.engine.getSamples().setSampleSync (2, "factory:Test/Clicks");
            p.setVoice (5, jung::id::mode, 1.0f);
            p.engine.getSamples().setSampleSync (5, "factory:Breaks/NotThere");
            p.engine.selectedVoice = 0;

            auto t = std::make_unique<TestWindow> (p);
            auto& w = t->w;
            same (w.getStripName (0), std::string ("Kick"), "strip 1");
            same (w.getStripName (2), std::string ("Clicks"), "strip 3");
            check (! w.isShowingSampleControls(), "voice 1 is a synth");
            check (w.stripHasWarning (5) && ! w.stripHasWarning (2), "warnings");

            render (p, { { 0.0, 72 + 3 - jung::JungEngine::firstTestNote } }, 1.0);   // pattern 4 playing: its pad turns green
            w.refreshNow();
            snapshot (w, "jung_gui.png");

            w.selectVoice (5);
            w.refreshNow();
            check (w.isShowingSampleControls(), "voice 6 shows its sample controls");
            same (p.engine.selectedVoice.load(), 5, "remembered while the window is closed");
            snapshot (w, "jung_gui_sample_voice.png");

            p.setVoice (5, jung::id::mode, 0.0f);
            w.refreshNow();
            check (! w.isShowingSampleControls(), "switching the mode switches the panel");

            t.reset();
            TestWindow reopened (p);
            same (reopened.w.getSelectedVoice(), 5, "reopened");
        }

        section ("OUTPUT menus only with OUTPUTS = Multi; Stereo plays every voice on Main");
        {
            // 0.24.0: on screen (what the host gets) the window is 12.5 % smaller each way: shown at JungWindow::shownScale.
            {
                jung::kit::setDesignScale (jung::window::JungWindow::shownScale);
                TestJung p;
                TestWindow t (p);
                const auto& shown = static_cast<const eacp::UI::Component&> (t.w);
                near (shown.getWidth(), 1120.0, 0.5, "shown width");
                near (shown.getHeight(), 637.0, 0.5, "shown height");   // 714 until 0.28.0
                check (shown.getWidth() <= 1280 * 0.88 && shown.getHeight() <= 816 * 0.88, "at least 12 % smaller");
                jung::kit::setDesignScale (1.0f);
            }

            TestJung p;
            p.setLayout (false);
            TestWindow t (p);
            auto& w = t.w;
            for (int v = 0; v < jung::numVoices; ++v)
                check (! w.stripShowsOutput (v), "stereo: no OUTPUT on voice " + std::to_string (v + 1));
            snapshot (w, "jung_gui_stereo.png");

            p.setVoice (1, jung::id::output, 4.0f);   // an Out chosen anyway (e.g. by automation)
            check (peak (render (p, { { 0.0, 1 } }, 0.3), 0, 2) > 0.1f, "still heard on Main");

            p.setLayout (true);   // OUTPUTS switched to Multi while the window is open
            w.refreshNow();
            for (int v = 0; v < jung::numVoices; ++v)
                check (w.stripShowsOutput (v), "multi-output: OUTPUT on voice " + std::to_string (v + 1));
            snapshot (w, "jung_gui_multi.png");
            const auto out = render (p, { { 0.0, 1 } }, 0.3);
            same (peak (out, 0, 2), 0.0f, "multi-output: the snare is not on Main");
            check (peak (out, 2, 2) > 0.1f, "OUTPUTS = Multi routed the snare to Out 2");
        }
    }
};

EditorSuite editorSuite;
} // namespace
