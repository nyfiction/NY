#include "AboutCard.h"
#include <GuideButton/GuideButton.h>
#include <cmath>

namespace jung::window
{
namespace
{
    kit::Font georgia (float size)
    {
        kit::Font f;
        f.family = "Georgia";
        f.pointSize = size / 1.19f;
        f.style = eacp::UI::FontStyle::Bold;
        return f;
    }

    // Each voice's colour, then the bass's, as the strips show them
    Color stripeColour (int i) { return i < 8 ? colours::voice (i) : colours::bass; }
}

AboutCard::AboutCard()
{
    setWantsKeyboardFocus (true);
    setVisible (false);
}

void AboutCard::show()
{
    setVisible (true);
    toFront();
    repaint();
}

void AboutCard::hide() { setVisible (false); }

Box AboutCard::card() const
{
    const float w = 560, h = 346;
    return { std::round ((getWidth() - w) / 2), std::round ((getHeight() - h) / 2), w, h };
}

Box AboutCard::closeBox() const
{
    const auto c = card();
    return { c.getRight() - 40, c.y + 16, 26, 26 };
}

void AboutCard::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.6f));
    const auto c = card();

    // The card: the panels' colour, a little lighter at the top, and the panels' rim
    g.setGradient ({ c.x, c.y }, colours::argb (0xff22262a), { c.x, c.getBottom() }, colours::background);
    g.fillRoundedRect (c, 12.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (c.reduced (0.5f), 12.0f, 1.0f);

    // Jung's signature: a hairline of the nine strips' colours along the top, as each strip carries its own
    {
        const float x0 = c.x + 28, w = c.w - 56, seg = w / 9.0f;
        for (int i = 0; i < 9; ++i)
        {
            g.setColour (stripeColour (i));
            g.fillRoundedRect (Box { x0 + seg * (float) i + 1.0f, c.y + 1.0f, seg - 2.0f, 4.0f }, 2.0f);
        }
    }

    const float x = c.x + 40, w = c.w - 80;
    float y = c.y + 34;

    // The mark, as in the top bar but larger: NY (Georgia), a divider, JUNG in amber
    g.setColour (colours::text);
    g.setFont (georgia (34.0f));
    g.drawText ("NY", Box { x, y, 60, 44 }, kit::Align::left, false);
    const float nyW = g.textWidth ("NY");
    g.setColour (colours::dimText.withAlpha (0.6f));
    g.fillRect (Box { x + nyW + 12, y + 6, 1, 34 });
    g.setColour (colours::accent);
    g.setFont (font (44.0f, true));
    g.drawText ("JUNG", Box { x + nyW + 25, y - 2, 200, 50 }, kit::Align::left, false);

    g.setColour (colours::dimText);
    g.setFont (font (18.0f));
    g.drawText ("\xc3\x97", closeBox(), kit::Align::centred, false);

    y += 56;
    g.setColour (colours::accent);
    g.setFont (font (11.5f, true));
    g.drawText ("VERSION " JUNG_VERSION, Box { x, y, w, 16 }, kit::Align::left, false);
    y += 22;
    g.setColour (colours::text);
    g.setFont (font (14.0f));
    g.drawText ("A drum machine and bass for jungle and drum & bass, played from the keyboard.", Box { x, y, w, 18 },
                kit::Align::left);
    y += 24;
    g.setFont (font (15.0f, true));
    g.drawText ("Created by Nir Yaniv", Box { x, y, w, 20 }, kit::Align::left, false);

    y += 36;
    g.setColour (colours::panelEdge);
    g.fillRect (Box { x, y, w, 1 });

    y += 16;
    g.setColour (colours::accent);
    g.setFont (font (11.5f, true));
    g.drawText ("BUILT WITH", Box { x, y, w, 16 }, kit::Align::left, false);
    y += 22;
    g.setColour (colours::text);
    g.setFont (font (13.0f));
#if defined (_WIN32)
    g.drawWrapped ("makeasound, the audio plug-in library by Eyal Amir, and his libraries eacp, Miro, EADataStructures, "
                   "ESIMD and ResEmbed (MIT licence): the VST3 and the window.\n"
                   "Steinberg's VST 3 SDK (MIT), {fmt} (MIT), miniaudio (public domain) and zlib. "
                   "VST is a trademark of Steinberg Media Technologies GmbH.\n"
                   "SampleCore, SamplePlay, ToneCore and PerKeyPressure, NY's own libraries.",
#else
    g.drawWrapped ("makeasound, the audio plug-in library by Eyal Amir, and his libraries eacp, Miro, EADataStructures, "
                   "ESIMD and ResEmbed (MIT licence): the Audio Unit and the window.\n"
                   "Apple's AudioUnitSDK (Apache License 2.0), {fmt} (MIT) and miniaudio (public domain).\n"
                   "SampleCore, SamplePlay, ToneCore and PerKeyPressure, NY's own libraries.",
#endif
                   Box { x, y, w, 90 }, kit::Align::topLeft, 1.15f);

    g.setColour (colours::dimText);
    g.setFont (font (11.5f));
    g.drawText ("The licence texts are in Licenses.txt, in the installer's folder.", Box { x, c.getBottom() - 50, w, 16 },
                kit::Align::left, false);
    g.setColour (colours::argb (0xff6f6a61));
    g.setFont (font (10.5f));
    g.drawText ("click outside or press Esc to close", Box { c.x, c.getBottom() - 28, c.w, 18 }, kit::Align::centred, false);
}

void AboutCard::mouseDown (const kit::Mouse& m)
{
    if (! card().contains (m.position) || closeBox().contains (m.position))
        hide();
}

bool AboutCard::keyPressed (const kit::Key& k)
{
    if (k.key == kit::Key::escape || k.key == kit::Key::returnKey)
    {
        hide();
        return true;
    }
    return false;
}
} // namespace jung::window

namespace jung::window
{
void GuideHelpButton::paint (Painter& g)
{
    const Box r = getLocalBox().reduced (1.0f);
    g.setColour (over ? colours::text : colours::dimText);
    g.drawEllipse (r, 1.2f);
    g.setFont (font (12.5f, true));
    g.setColour (colours::text);
    g.drawText ("?", getLocalBox(), kit::Align::centred, false);
}

void GuideHelpButton::mouseUp (const kit::Mouse& m)
{
    if (! getLocalBox().contains (m.position))
        return;
    if (onClick)
        onClick();
    else
        ny::openGuide ("Jung", "jung-releases");
}
} // namespace jung::window
