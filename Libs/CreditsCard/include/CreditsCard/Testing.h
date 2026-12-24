// The credits window's checks, for each plug-in's own offline tests (the mouse and keys go through the panel's real
// ComponentHost). Returns what went wrong, a line each; empty = all right.
//     for (const auto& problem : ny::creditsCardProblems (page, page.credits, { 90, 24 }, "Eeq", EEQ_VERSION_STRING)) ...
#pragma once

#include <CreditsCard/CreditsCard.h>

namespace ny
{
inline std::vector<std::string> creditsCardProblems (eacp::UI::ComponentHost& host, CreditsCard& card, eacp::UI::Point mark,
                                                     const std::string& name, const std::string& version)
{
    namespace gr = eacp::Graphics;
    std::vector<std::string> wrong, opened;
    const auto expect = [&] (bool ok, const std::string& what) { if (! ok) wrong.push_back (what); };
    const auto click = [&] (eacp::UI::Point at)
    {
        gr::MouseEvent e;
        e.pos = e.downPos = { at.x, at.y };
        e.type = gr::MouseEventType::Down;
        host.mouseDown (e);
        e.type = gr::MouseEventType::Up;
        host.mouseUp (e);
    };
    const auto middle = [] (const eacp::UI::Rect& r) { return eacp::UI::Point { r.x + r.w / 2, r.y + r.h / 2 }; };
    const auto key = [&] (uint16_t code)   // both halves; true = the card used it
    {
        gr::KeyEvent k;
        k.keyCode = code;
        const bool down = card.keyDown (k);
        k.type = gr::KeyEventType::Up;
        const bool up = card.keyUp (k);
        return down && up;
    };
    auto old = CreditsCard::opener;
    CreditsCard::opener = [&] (const std::string& address) { opened.push_back (address); };
    card.close();
    expect (! key (gr::KeyCode::Escape), "Esc isn't the host's while the card is closed");
    click (mark);
    expect (card.isOpen(), "a click on NY | " + name + " doesn't open the credits");
    const auto window = card.getLocalBounds(), at = card.cardBounds();
    expect (at.x >= 0 && at.y >= 0 && at.right() <= window.w && at.bottom() <= window.h && at.h >= 300, "the card doesn't fit the window");
    for (const auto& r : { card.linkBounds(), card.hereBounds(), card.closeBounds(), card.textBounds() })
        expect (r.w > 0 && r.h > 0 && r.x >= at.x && r.y >= at.y && r.right() <= at.right() && r.bottom() <= at.bottom(), "a part lies outside the card");
    const auto shown = card.shownText();
    expect (shown.find ("Built with") != std::string::npos && shown.find ("Licences") != std::string::npos, "a section is missing");
    expect (shown.find ("Permission is hereby granted") != std::string::npos, "the licence texts are missing");
    expect (! name.empty() && ! version.empty(), "no name or version");
    click (middle (card.linkBounds()));
    expect (opened == std::vector<std::string> { "https://niryaniv.com/" }, "Nir Yaniv's link");
    click (middle (card.hereBounds()));
    expect (opened.size() == 2 && opened.back() == "https://niryaniv.com/apps/", "the 'here' button");
    expect (card.isOpen(), "a link closes the card");
    gr::MouseEvent wheel;
    const auto text = middle (card.textBounds());
    wheel.pos = { text.x, text.y };
    wheel.type = gr::MouseEventType::Wheel;
    wheel.delta = { 0, -60 };
    host.mouseWheel (wheel);
    expect (card.scrolled() > 0, "the licences don't scroll");
    expect (! key (gr::KeyCode::Space) && card.isOpen(), "the space bar isn't the host's while the card is open");
    click ({ at.x + 8, at.y + 60 });
    expect (card.isOpen(), "a click on the card closes it");
    expect (key (gr::KeyCode::Escape) && ! card.isOpen(), "Esc doesn't close it");
    click (mark);
    click (middle (card.closeBounds()));
    expect (! card.isOpen(), "the x doesn't close it");
    click (mark);
    expect (card.isOpen() && card.scrolled() == 0, "it doesn't open again from the top");
    click ({ 3, window.h - 3 });
    expect (! card.isOpen(), "a click outside doesn't close it");
    CreditsCard::opener = old;
    return wrong;
}
} // namespace ny
