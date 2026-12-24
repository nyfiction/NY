// 1.1.1: the About card (the JUNG name in the top bar opens it).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;

namespace
{
struct AboutSuite final : Suite
{
    AboutSuite() : Suite ("About card", "R22") {}

    void run() override
    {
        jung::kit::setDesignScale (1.0f);
        TestJung p;
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        auto& about = w.getAboutCard();

        section ("Closed at first; the JUNG name opens it");
        check (! about.isVisible(), "closed");
        const auto logo = w.getLogoButton().getBox();
        check (logo.contains (60.0f, 30.0f) && logo.contains (170.0f, 30.0f), "the logo button covers NY | JUNG and the version");
        same (w.getLogoButton().getTooltip(), std::string ("About Jung"), "tooltip");
        w.getLogoButton().onClick();
        check (about.isVisible(), "open");
        const auto c = about.card();
        check (c.x >= 0 && c.getRight() <= 1280 && c.y >= 0 && c.getBottom() <= 728, "the card fits the window");
        if (! outputFolder().empty())
            check (jung::kit::snapshot (w, outputFolder() / "about.png", 2.0f), "picture written");
        else
            jung::kit::snapshot (w, std::filesystem::temp_directory_path() / "jung-about-check.png", 1.0f);   // paints: the links get their measured areas

        section ("Credits links (2026-12-24): the name opens niryaniv.com, \"here\" the apps page; neither closes the card");
        {
            std::vector<std::string> opened;
            jung::window::AboutCard::opener = [&opened] (const std::string& url) { opened.push_back (url); };
            const auto nb = about.nameBox(), hb = about.hereBox();
            check (nb.w > 30 && hb.w > 20, "both links have an area once painted");
            check (c.contains (nb.getCentre()) && c.contains (hb.getCentre()), "both inside the card");
            check (hb.y > nb.y + 100, "\"here\" is on the last line, below the name");
            jung::kit::Mouse onName;
            onName.position = nb.getCentre();
            about.mouseDown (onName);
            jung::kit::Mouse onHere;
            onHere.position = hb.getCentre();
            about.mouseDown (onHere);
            same ((int) opened.size(), 2, "two addresses opened");
            if (opened.size() == 2)
            {
                same (opened[0], std::string ("https://niryaniv.com/"), "the name");
                same (opened[1], std::string ("https://niryaniv.com/apps/"), "here");
            }
            check (about.isVisible(), "the card stays open");
            about.mouseMove (onHere);
            check (about.getMouseCursor() == eacp::Graphics::MouseCursor::PointingHand, "a hand over the link");
            jung::kit::Mouse plain;
            plain.position = { c.getCentreX(), c.y + 250 };
            about.mouseMove (plain);
            check (about.getMouseCursor() == eacp::Graphics::MouseCursor::Default, "an arrow elsewhere");
            check (w.getLogoButton().getMouseCursor() == eacp::Graphics::MouseCursor::PointingHand, "a hand over NY | JUNG");
            jung::kit::Key space;
            space.key = ' ';
            check (! about.keyPressed (space), "other keys are not kept (they go on to the music app)");
            jung::window::AboutCard::opener = nullptr;
        }

        section ("1.7.1: the guide's \"?\" at the bottom left, clear of the footer's text and controls");
        {
            auto& guide = w.getGuideButton();
            const auto r = guide.getBox();
            check (r.x >= 16 && r.getBottom() <= 728 - 4 && r.w >= 18 && r.w <= 24 && r.h >= 18 && r.h <= 24, "small, in the bottom-left corner");
            same (guide.getTooltip(), std::string ("Getting Started guide"), "tooltip");
            int opened = 0;
            guide.onClick = [&opened] { ++opened; };
            jung::kit::Mouse m;
            m.position = { r.w / 2, r.h / 2 };
            guide.mouseUp (m);
            same (opened, 1, "a click opens the guide");
        }

        section ("Esc closes it; a click inside the card doesn't, outside does");
        jung::kit::Key esc;
        esc.key = jung::kit::Key::escape;
        check (about.keyPressed (esc) && ! about.isVisible(), "Esc");
        about.show();
        jung::kit::Mouse inside;
        inside.position = { c.getCentreX(), c.getCentreY() };
        about.mouseDown (inside);
        check (about.isVisible(), "a click inside keeps it");
        jung::kit::Mouse onClose;
        onClose.position = about.closeBox().getCentre();
        about.mouseDown (onClose);
        check (! about.isVisible(), "the x closes it");
        about.show();
        jung::kit::Mouse outside;
        outside.position = { 5.0f, 5.0f };
        about.mouseDown (outside);
        check (! about.isVisible(), "a click outside closes it");
    }
};

AboutSuite aboutSuite;
} // namespace
