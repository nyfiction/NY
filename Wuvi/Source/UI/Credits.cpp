#include "Credits.h"
#include "MacWindow.h"
#include "Metal.h"
#include <ResEmbed/ResEmbed.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wuvi
{
namespace
{
constexpr float pad = 32, lineH = 13, textSize = 10;
constexpr float createdY = 82, builtY = 126, licencesY = 224;   // (from the card's top)
const char* const builtWith =
    "MakeASound, eacp, Miro, EADataStructures, ESIMD and ResEmbed by Eyal Amir; miniaudio by David Reid; Signalsmith "
    "Stretch and Signalsmith Linear; the VST 3 SDK by Steinberg; miniz and fmt.\n"
    "EffectsCore and AudioInputsMS, NY's own libraries.";
const std::string created = "Created by ", maker = "Nir Yaniv", more = "For more of Nir's apps and plugins, click", here = "here";

void openPage (const char* address)
{
    if (Credits::onlySay) { std::printf ("to the browser: %s\n", address); std::fflush (stdout); return; }
    openWebPage (address);
}
} // namespace

TitleKey::TitleKey()
{
    setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
    setTooltip ("About Wuvi: credits and licences");
}

Credits::Credits() { setVisible (false); }

void Credits::open()
{
    scroll = 0;
    over = pressed = Hit::none;
    setVisible (true);
    resized();
    repaint();
}

// ------------------------------------------------------------------------------------------ places
ui::Box Credits::card() const
{
    const float w = std::min (680.f, getWidth() - 40), h = std::min (620.f, getHeight() - 40);
    return { std::round ((getWidth() - w) / 2), std::round ((getHeight() - h) / 2), w, h };
}
ui::Box Credits::closeBox() const { const auto c = card(); return { c.getRight() - 38, c.y + 12, 26, 26 }; }
ui::Box Credits::nameBox() const
{
    const auto c = card();
    const auto f = uiFont (14, true);
    return { c.x + pad + ui::textWidth (created, f), c.y + createdY, ui::textWidth (maker, f), 20 };
}
ui::Box Credits::hereBox() const
{
    // (the sentence and its button, centred together)
    const auto c = card();
    const float tw = ui::textWidth (more, uiFont (13)), bw = 46;
    return { std::round (c.getCentreX() - (tw + 8 + bw) / 2 + tw + 8), c.getBottom() - 42, bw, 24 };
}
ui::Box Credits::licenceBox() const
{
    const auto c = card();
    return { c.x + pad, c.y + licencesY + 20, c.w - 2 * pad, std::max (40.f, c.h - licencesY - 20 - 58) };
}
float Credits::overflow() const { return std::max (0.f, (float) lines.size() * lineH + 16 - licenceBox().h); }
ui::Box Credits::barBox() const
{
    const auto b = licenceBox();
    const float track = b.h - 8, h = std::max (28.f, track * b.h / (b.h + overflow()));
    return { b.getRight() - 11, b.y + 4 + (overflow() > 0 ? (track - h) * scroll / overflow() : 0), 7, h };
}

void Credits::resized()
{
    const int columns = std::max (20, (int) ((licenceBox().w - 30) / ui::textWidth ("0", ui::monoFont (textSize))));
    if (columns != foldedAt)
    {
        foldedAt = columns;
        lines.clear();
        const auto data = ResEmbed::get ("Licences.txt", "WuviTexts");
        std::string rest;
        const std::string all ((const char*) data.data(), (size_t) data.size());
        for (size_t at = 0; at < all.size();)
        {
            const auto end = std::min (all.find ('\n', at), all.size());
            auto line = all.substr (at, end - at);
            at = end + 1;
            // (what was left of a folded line goes on into the next one)
            if (! rest.empty())
            {
                if (line.empty() || line[0] == ' ' || line[0] == '-' || line[0] == '=') lines.push_back (rest);
                else line = rest + " " + line;
                rest.clear();
            }
            bool folded = false;
            // a rule is cut to the width, a long line goes on under itself
            if (! line.empty() && line.find_first_not_of ("-=") == std::string::npos) line.resize (std::min (line.size(), (size_t) columns));
            while ((int) line.size() > columns)
            {
                auto cut = line.rfind (' ', (size_t) columns);
                if (cut == std::string::npos || cut == 0) cut = (size_t) columns;
                lines.push_back (line.substr (0, cut));
                line.erase (0, line[cut] == ' ' ? cut + 1 : cut);
                folded = true;
            }
            if (folded) rest = std::move (line);
            else lines.push_back (std::move (line));
        }
        if (! rest.empty()) lines.push_back (rest);
    }
    scroll = std::clamp (scroll, 0.f, overflow());
}

void Credits::scrollTo (float y)
{
    y = std::clamp (y, 0.f, overflow());
    if (y != scroll) { scroll = y; repaint(); }
}

// ------------------------------------------------------------------------------------------ drawing
void Credits::paint (ui::Painter& g)
{
    g.fillAll (ui::Color::black().withAlpha (0.55f));
    const auto c = card();
    metal::drawPlate (g, c, 8);
    const float x = c.x + pad, w = c.w - 2 * pad;

    g.setColour (colours::text);
    g.setFont (uiFont (30, true));
    g.drawText ("Wuvi", { x, c.y + 20, 90, 36 }, ui::Align::left, false);
    const float nameW = g.textWidth ("Wuvi");
    g.setColour (colours::accentLight);
    g.setFont (uiFont (12, true));
    g.drawText (std::string ("Version ") + WUVI_VERSION, { x + nameW + 14, c.y + 31, 160, 18 });
    g.setColour (colours::textSoft);
    g.setFont (uiFont (13));
    g.drawText ("A video and sound recorder made of shots.", { x, c.y + 57, w, 18 });

    g.setColour (over == Hit::close ? colours::text : colours::textSoft);
    g.setFont (uiFont (19));
    g.drawText ("\xC3\x97", closeBox(), ui::Align::centred, false);

    g.setColour (colours::text);
    g.setFont (uiFont (14, true));
    const auto n = nameBox();
    g.drawText (created, { x, n.y, n.x - x + 4, n.h }, ui::Align::left, false);
    g.setColour (over == Hit::name ? colours::text : colours::accentLight);
    g.drawText (maker, n.withWidth (n.w + 4), ui::Align::left, false);
    g.fillRect (n.x, n.getBottom() - 2, n.w, 1);

    drawHeading (g, "BUILT WITH", { x, c.y + builtY, w, 14 }, colours::textSoft);
    g.setColour (colours::text);
    g.setFont (uiFont (12.5f));
    g.drawWrapped (builtWith, { x, c.y + builtY + 19, w, 70 }, ui::Align::topLeft, 1.12f);

    drawHeading (g, "LICENCES", { x, c.y + licencesY, w, 14 }, colours::textSoft);
    const auto b = licenceBox();
    ui::drawWell (g, b, 5, colours::lane, colours::line);
    g.save();
    g.clipTo (b.reduced (1, 4));
    g.setColour (colours::textSoft);
    g.setFont (ui::monoFont (textSize));
    const int first = std::max (0, (int) ((scroll - 8) / lineH));
    for (int i = first; i < (int) lines.size(); ++i)
    {
        const float y = b.y + 8 + (float) i * lineH - scroll;
        if (y > b.getBottom()) break;
        if (! lines[(size_t) i].empty()) g.drawText (lines[(size_t) i], { b.x + 10, y, b.w - 24, lineH }, ui::Align::left, false);
    }
    g.restore();
    if (overflow() > 0)
    {
        g.setColour (over == Hit::bar || pressed == Hit::bar ? colours::textSoft : colours::faint);
        g.fillRoundedRect (barBox(), 3.5f);
    }

    const auto h = hereBox();
    g.setColour (colours::text);
    g.setFont (uiFont (13));
    const float tw = g.textWidth (more);
    g.drawText (more, { h.x - 8 - tw, h.y, tw + 4, h.h }, ui::Align::left, false);
    ui::drawRaised (g, h, 5, colours::button, colours::border, over == Hit::here, pressed == Hit::here);
    g.setColour (colours::text);
    g.setFont (uiFont (13, true));
    g.drawText (here, h, ui::Align::centred, false);
}

// ------------------------------------------------------------------------------------------ mouse and keys
Credits::Hit Credits::hitAt (ui::Point p) const
{
    if (! card().contains (p)) return Hit::outside;
    if (closeBox().contains (p)) return Hit::close;
    if (nameBox().expanded (3).contains (p)) return Hit::name;
    if (hereBox().expanded (2).contains (p)) return Hit::here;
    if (overflow() > 0 && barBox().expanded (4, 0).contains (p)) return Hit::bar;
    return Hit::none;
}

void Credits::mouseMove (const ui::Mouse& m)
{
    const auto h = hitAt (m.position);
    if (h == over) return;
    over = h;
    setMouseCursor (h == Hit::name || h == Hit::here || h == Hit::close ? eacp::Graphics::MouseCursor::PointingHand
                                                                        : eacp::Graphics::MouseCursor::Default);
    repaint();
}

void Credits::mouseExit (const ui::Mouse&)
{
    over = Hit::none;
    setMouseCursor (eacp::Graphics::MouseCursor::Default);
    repaint();
}

void Credits::mouseDown (const ui::Mouse& m)
{
    pressed = hitAt (m.position);
    grabbedScroll = scroll;
    repaint();
}

void Credits::mouseDrag (const ui::Mouse& m)
{
    if (pressed != Hit::bar) return;
    const float room = licenceBox().h - 8 - barBox().h;
    if (room > 0) scrollTo (grabbedScroll + m.distanceFromDragStartY() * overflow() / room);
}

void Credits::mouseUp (const ui::Mouse& m)
{
    const auto was = pressed;
    pressed = Hit::none;
    repaint();
    if (hitAt (m.position) != was) return;   // (let go elsewhere: nothing)
    if (was == Hit::outside || was == Hit::close) close();
    else if (was == Hit::name) openPage ("https://niryaniv.com/");
    else if (was == Hit::here) openPage ("https://niryaniv.com/apps/");
}

void Credits::mouseWheelMove (const ui::Mouse& m) { scrollTo (scroll - m.wheelY); }

bool Credits::keyPressed (const ui::Key& k)
{
    if (k.key != ui::Key::escape) return false;
    close();
    return true;
}

bool Credits::tryIt (const std::function<bool()>& openAgain)
{
    const bool said = onlySay;
    onlySay = true;   // (never the browser in a check)
    auto click = [this] (ui::Point p)
    {
        ui::Mouse m;
        m.position = m.downPosition = p;
        mouseMove (m);
        mouseDown (m);
        mouseUp (m);
    };
    bool ok = isVisible() && overflow() > 0;
    click (nameBox().getCentre());
    click (hereBox().getCentre());
    click ({ card().x + 8, card().getBottom() - 8 });   // (on the card's plain part: nothing)
    ok = ok && isVisible();
    ui::Mouse wheel;
    wheel.position = wheel.downPosition = licenceBox().getCentre();
    wheel.wheelY = -1.0e6f;
    mouseWheelMove (wheel);
    ok = ok && scroll == overflow();
    click (closeBox().getCentre());
    ok = ok && ! isVisible() && openAgain() && scroll == 0;
    click ({ 4, 4 });
    ok = ok && ! isVisible();
    onlySay = said;
    return ok;
}
} // namespace wuvi
