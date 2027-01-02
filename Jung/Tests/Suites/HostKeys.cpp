// 1.3.2: keys Jung's window does not use go on to the music app (the space bar: the transport). window::offerKey decides
// which keys the window keeps; the plug-in hands the rest on (Source/MS/HostKeys, which needs a host to test).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/KeyRoute.h"

using namespace jungtest;

namespace
{
struct HostKeysSuite final : Suite
{
    HostKeysSuite() : Suite ("Keys go on to the host", "R23") {}

    static eacp::Graphics::KeyEvent keyOf (uint16_t code, const char* text)
    {
        eacp::Graphics::KeyEvent e;
        e.keyCode = code;
        e.characters = text;
        e.charactersIgnoringModifiers = text;
        return e;
    }

    void run() override
    {
        namespace kc = eacp::Graphics::KeyCode;
        jung::kit::setDesignScale (1.0f);
        TestJung p;
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        eacp::UI::ComponentHost host;
        host.setRootComponent (w);
        host.setBounds ({ 0.0f, 0.0f, 1280.0f, 728.0f });
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        const auto space = keyOf (kc::Space, " "), esc = keyOf (kc::Escape, "\x1b"), letter = keyOf (0x00, "a");

        section ("Nothing open: the window keeps no key");
        check (! jung::window::offerKey (host, space, true) && ! jung::window::offerKey (host, space, false), "space down / up go on");
        check (! jung::window::offerKey (host, letter, true), "a letter goes on");
        check (! jung::window::offerKey (host, esc, true), "Esc goes on");

        section ("A panel with the keyboard keeps its keys, the rest go on");
        w.getLogoButton().onClick();
        auto& about = w.getAboutCard();
        check (about.isVisible(), "About open");
        check (! jung::window::offerKey (host, space, true), "space goes on with About open");
        check (jung::window::offerKey (host, esc, true) && ! about.isVisible(), "Esc closes About (kept)");

        section ("A closed panel keeps nothing");
        check (! jung::window::offerKey (host, esc, true) && ! jung::window::offerKey (host, space, true),
               "Esc and space go on once About is closed");

        section ("An open menu has the arrows, Return and Esc; the space bar and the rest go on, and it stays open");
        auto& box = w.getPresetBox();
        const int preset = p.engine.currentProgram();
        box.showPopup();
        check (box.isPopupOpen() && jung::kit::isOpenMenu (host.getFocusedComponent()), "the preset menu is open");
        check (jung::window::offerKey (host, keyOf (kc::DownArrow, ""), true), "an arrow is the menu's");
        for (const auto& [code, name] : { std::pair<uint16_t, const char*> { kc::Space, "space" }, { kc::Back, "Delete" }, { kc::Home, "Home" },
                                          { kc::End, "End" }, { kc::KeypadEnter, "Enter" }, { (uint16_t) 0x00, "a letter" } })
            check (! jung::window::offerKey (host, keyOf (code, " "), true) && ! jung::window::offerKey (host, keyOf (code, " "), false), std::string (name) + " goes on");
        auto save = keyOf (kc::Return, "\r");
        save.modifiers.command = true;
        check (! jung::window::offerKey (host, save, true), "Cmd-Return goes on");
        check (box.isPopupOpen() && p.engine.currentProgram() == preset, "still open, nothing chosen");
        check (jung::window::offerKey (host, esc, true) && ! box.isPopupOpen(), "Esc closes it");
        check (! jung::window::offerKey (host, esc, true) && ! jung::window::offerKey (host, space, true), "then both go on");
    }
};

HostKeysSuite hostKeysSuite;
} // namespace
