// 1.7.6: a click on a voice's name in its strip plays that voice (the bass: a short note in the bass keys' key); a click
// elsewhere on the strip plays nothing.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"

using namespace jungtest;

namespace
{
struct NameClickSuite final : Suite
{
    NameClickSuite() : Suite ("A click on a voice's name plays it", "R24") {}

    void run() override
    {
        jung::kit::setDesignScale (1.0f);
        TestJung p;
        p.setLayout (true);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        eacp::UI::ComponentHost host;
        host.setRootComponent (w);
        host.setBounds ({ 0.0f, 0.0f, 1280.0f, 728.0f });
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        p.prepare();

        auto sounded = [&p] { return peak (render (p, {}, 0.3, 512, false), 0, 18) > 1.0e-3f; };
        auto counts = [&p]
        {
            std::vector<uint32_t> c;
            for (int v = 0; v < 8; ++v) c.push_back (p.engine.voiceTriggers[(size_t) v].load());
            c.push_back (p.engine.bassTriggers.load());
            return c;
        };
        check (! sounded(), "silent to begin with");

        for (int v = 0; v < 9; ++v)
        {
            const std::string name = v == 8 ? "the bass" : "voice " + std::to_string (v + 1);
            auto click = [&] (jung::kit::Point at)
            {
                jung::kit::Mouse m;
                m.position = at;
                if (v == 8) w.getBassStrip().mouseDown (m);
                else w.getStrip (v).mouseDown (m);
            };
            const auto box = v == 8 ? w.getBassStrip().nameBox() : w.getStrip (v).nameBox();
            const auto before = counts();
            click (box.getCentre());
            check (sounded(), name + " is heard");
            auto after = counts();
            for (int k = 0; k < 9; ++k)
                same ((int) (after[(size_t) k] - before[(size_t) k]), k == v ? 1 : 0, name + ": strip " + std::to_string (k + 1) + "'s hits");
            render (p, {}, 2.0, 512, false);   // let it ring out
            click ({ box.x + 5.0f, box.getBottom() + 4.0f });
            render (p, {}, 0.1, 512, false);
            check (counts() == after, name + ": a click under the name plays nothing");
        }
        check (! p.engine.drumsPlaying.load(), "no pattern started");
    }
};

NameClickSuite nameClickSuite;
} // namespace
