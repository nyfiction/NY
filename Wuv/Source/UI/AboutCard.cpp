#include "AboutCard.h"
#include <mach-o/dyld.h>
#include <cmath>
#include <filesystem>

namespace wuv
{
namespace
{
// The app's icon, as a 256-pixel PNG the build puts next to the other resources (Contents/Resources/AboutIcon.png)
eacp::Graphics::Image loadIcon()
{
    char path[4096];
    uint32_t size = sizeof (path);
    if (_NSGetExecutablePath (path, &size) != 0) return {};
    const auto f = std::filesystem::weakly_canonical (path).parent_path().parent_path() / "Resources" / "AboutIcon.png";
    if (! std::filesystem::exists (f)) return {};
    return eacp::Graphics::Image::load (eacp::FilePath (f.string()));
}

const ui::Color cardTop = ui::argb (0xff23262c);   // a little lighter than the panels, fading into them
} // namespace

AboutCard::AboutCard() : icon (loadIcon())
{
    setVisible (false);
}

void AboutCard::show()
{
    setVisible (true);
    toFront();
    repaint();
}

void AboutCard::hide() { setVisible (false); }

ui::Box AboutCard::card() const
{
    const float w = 480, h = 318;
    return { std::round ((getWidth() - w) / 2), std::round ((getHeight() - h) / 2), w, h };
}

ui::Box AboutCard::closeBox() const
{
    const auto c = card();
    return { c.getRight() - 36, c.getY() + 10, 26, 26 };
}

void AboutCard::paint (ui::Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto c = card();

    // the card: Wuv's panel colours and a soft rim
    g.setGradient ({ c.getX(), c.getY() }, cardTop, { c.getX(), c.getBottom() }, colours::panel);
    g.fillRoundedRect (c, 12);
    g.setColour (colours::border);
    g.drawRoundedRect (c, 12, 1.0f);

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
    g.setFont (uiFont (13.5f, true));
    g.drawText ("Created by Nir Yaniv", { x, y, w, 18 });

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
                   "libFLAC (BSD), LAME (MP3, LGPL) and Signalsmith Stretch (MIT).\n"
                   "EffectsCore and AudioInputsMS, NY's own libraries.",
                   { x, y, w, 76 }, ui::Align::topLeft, 1.15f);

    g.setColour (colours::faint);
    g.setFont (uiFont (10));
    g.drawText ("The licence texts are in Licences.txt, inside the app and in the installer.", { x, c.getBottom() - 46, w, 14 });
    g.setFont (uiFont (9.5f));
    g.drawText ("click outside or press Esc to close", { c.getX(), c.getBottom() - 26, c.getWidth(), 18 }, ui::Align::centred, false);
}

void AboutCard::mouseDown (const ui::Mouse& e)
{
    if (! card().contains (e.position) || closeBox().contains (e.position)) hide();
}

bool AboutCard::keyPressed (const ui::Key& k)
{
    if (k.key == ui::Key::escape || k.key == ui::Key::returnKey) { hide(); return true; }
    return false;
}
} // namespace wuv
