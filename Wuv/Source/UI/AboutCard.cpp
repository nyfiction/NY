#include "AboutCard.h"
#include "Core/Platform.h"
#include "Kit/Widgets.h"
#include <eacp/Core/Core.h>
#include <cmath>
#include <filesystem>

namespace wuv
{
namespace
{
// The app's icon, as a 256-pixel PNG the build puts next to the other resources (Contents/Resources/AboutIcon.png)
eacp::Graphics::Image loadIcon()
{
    const auto f = platform::resourceFolder() / "AboutIcon.png";   // (Windows: next to Wuv.exe)
    if (! std::filesystem::exists (f)) return {};
    return eacp::Graphics::Image::load (eacp::FilePath (f.string()));
}
const char* createdBy = "Created by ";
const char* moreApps = "For more of Nir's apps and plugins, click";
ui::Font byFont() { return uiFont (13.5f, true); }
ui::Font moreFont() { return uiFont (12); }
constexpr float hereWidth = 46, hereHeight = 22, hereGap = 8;
} // namespace

std::function<void (const std::string&)> AboutCard::opener;

AboutCard::AboutCard() : icon (loadIcon())
{
    setVisible (false);
}

void AboutCard::show()
{
    over = pressed = Link::none;
    setVisible (true);
    toFront();
    repaint();
}

void AboutCard::hide() { setVisible (false); }

ui::Box AboutCard::card() const
{
    const float w = 480, h = 368;
    return { std::round ((getWidth() - w) / 2), std::round ((getHeight() - h) / 2), w, h };
}

ui::Box AboutCard::closeBox() const
{
    const auto c = card();
    return { c.getRight() - 36, c.getY() + 10, 26, 26 };
}

ui::Box AboutCard::nameBox() const
{
    const auto c = card();
    return { c.getX() + 32 + ui::textWidth (createdBy, byFont()), c.getY() + 110, std::ceil (ui::textWidth ("Nir Yaniv", byFont())), 18 };
}

ui::Box AboutCard::hereBox() const   // the line and its key, centred together
{
    const auto c = card();
    const float text = std::ceil (ui::textWidth (moreApps, moreFont()));
    const float x = c.getX() + (c.getWidth() - text - hereGap - hereWidth) / 2;
    return { std::round (x + text + hereGap), c.getBottom() - 56, hereWidth, hereHeight };
}

ui::Box AboutCard::linkBox (Link l) const
{
    if (l == Link::site) { const auto b = nameBox(); return { b.getX() - 3, b.getY() - 3, b.getWidth() + 6, b.getHeight() + 6 }; }
    if (l == Link::apps) return hereBox();
    return {};
}

AboutCard::Link AboutCard::linkAt (ui::Point p) const
{
    for (auto l : { Link::site, Link::apps }) if (linkBox (l).contains (p)) return l;
    return Link::none;
}

void AboutCard::setOver (Link l)
{
    setMouseCursor (l == Link::none ? eacp::Graphics::MouseCursor::Default : eacp::Graphics::MouseCursor::PointingHand);
    if (over != l) { over = l; repaint(); }
}

void AboutCard::paint (ui::Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto c = card();

    ui::paintPlate (g, c, 8, { 40, 160 });   // the card: a steel plate

    const float x = c.getX() + 32, w = c.getWidth() - 64;
    float y = c.getY() + 28;

    // the icon and the name
    const float iconSize = 76;
    if (icon.isValid()) g.drawImage (icon, { x - 6, y - 6, iconSize, iconSize });
    const float tx = x + iconSize + 10, tw = w - iconSize - 10;
    g.setColour (colours::text);
    g.setFont (uiFont (32, true));
    g.drawText ("Wuv", { tx, y, tw, 38 });
    g.setColour (colours::accent);
    g.setFont (uiFont (10.5f, true));
    g.drawText (std::string ("VERSION ") + WUV_VERSION, { tx + 1, y + 40, tw, 14 });
    g.setColour (colours::textSoft);
    g.setFont (uiFont (12.5f));
    g.drawText ("An audio file editor for voice and music.", { tx + 1, y + 56, tw, 16 });

    g.setColour (colours::muted);
    g.setFont (uiFont (17));
    g.drawText ("\xc3\x97", closeBox(), ui::Align::centred, false);

    y += iconSize + 6;
    g.setColour (colours::text);
    g.setFont (byFont());
    g.drawText (createdBy, { x, y, w, 18 });
    const auto name = nameBox();
    if (over == Link::site) g.setColour (colours::accentLight);
    g.drawText ("Nir Yaniv", { name.getX(), y, name.getWidth() + 4, 18 }, ui::Align::left, false);
    g.fillRect (name.getX(), name.getBottom(), name.getWidth(), 1);   // underlined: a link

    y += 30;
    g.setColour (ui::argb (0xff3a3f47));   // a divider a step lighter than the rims
    g.fillRect (x, y, w, 1);

    y += 14;
    g.setColour (colours::accent);
    g.setFont (uiFont (10.5f, true));
    g.drawText ("BUILT WITH", { x, y, w, 14 });
    y += 20;
    g.setColour (colours::textSoft);
    g.setFont (uiFont (12));
    g.drawWrapped ("makeasound, the audio library by Eyal Amir, and his libraries eacp, Miro, EADataStructures and ESIMD "
                   "(MIT licence): sound output and input, Audio Unit hosting and the window.\n"
                   "libFLAC (BSD), LAME (MP3, LGPL, https://lame.sourceforge.io) and Signalsmith Stretch (MIT).\n"
                   "EffectsCore and AudioInputsMS, NY's own libraries.",
                   { x, y, w, 92 }, ui::Align::topLeft, 1.15f);

    g.setColour (colours::muted);
    g.setFont (uiFont (10));
    g.drawText ("The licence texts are in Licences.txt, inside the app and in the installer.", { x, c.getBottom() - 80, w, 14 });

    const auto here = hereBox();
    g.setColour (colours::textSoft);
    g.setFont (moreFont());
    g.drawText (moreApps, { c.getX(), here.getY(), here.getX() - hereGap - c.getX(), hereHeight }, ui::Align::right, false);
    ui::paintRaised (g, here, colours::cream, 4, over == Link::apps, pressed == Link::apps, true);
    g.setColour (colours::creamText);
    g.setFont (uiFont (12, true));
    g.drawText ("here", here.withHeight (hereHeight - 1), ui::Align::centred, false);
    g.setColour (colours::muted);
    g.setFont (uiFont (9.5f));
    g.drawText ("click outside or press Esc to close", { c.getX(), c.getBottom() - 26, c.getWidth(), 18 }, ui::Align::centred, false);
}

void AboutCard::mouseDown (const ui::Mouse& e)
{
    if (! card().contains (e.position) || closeBox().contains (e.position)) { hide(); return; }
    pressed = linkAt (e.position);
    if (pressed != Link::none) repaint();
}

void AboutCard::mouseUp (const ui::Mouse& e)
{
    const auto link = pressed;
    pressed = Link::none;
    if (link == Link::none) return;
    repaint();
    if (linkAt (e.position) != link) return;   // let go elsewhere: changed their mind
    const std::string address = link == Link::site ? "https://niryaniv.com/" : "https://niryaniv.com/apps/";
    if (opener) opener (address); else eacp::Apps::openExternalURL (address);
}

void AboutCard::mouseMove (const ui::Mouse& e) { setOver (linkAt (e.position)); }
void AboutCard::mouseExit (const ui::Mouse&) { setOver (Link::none); }

bool AboutCard::keyPressed (const ui::Key& k)
{
    if (k.key == ui::Key::escape || k.key == ui::Key::returnKey) { hide(); return true; }
    return false;
}
} // namespace wuv
