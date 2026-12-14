#include "ColourPicker.h"
#include "TextEditor.h"
#include <algorithm>
#include <cmath>

namespace wuvi
{
namespace
{
Rgba fromHsv (double h, double s, double v)
{
    h = std::fmod (std::max (0.0, h), 1.0) * 6;
    const int i = (int) std::floor (h);
    const double f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6)
    {
        case 0: return { v, t, p, 1 };
        case 1: return { q, v, p, 1 };
        case 2: return { p, v, t, 1 };
        case 3: return { p, q, v, 1 };
        case 4: return { t, p, v, 1 };
        default: return { v, p, q, 1 };
    }
}
void toHsv (const Rgba& c, double& h, double& s, double& v)
{
    const double mx = std::max ({ c.r, c.g, c.b }), mn = std::min ({ c.r, c.g, c.b }), d = mx - mn;
    v = mx;
    s = mx > 0 ? d / mx : 0;
    if (d <= 0) return;   // (grey: the hue stays as it was)
    if (mx == c.r) h = std::fmod ((c.g - c.b) / d + 6, 6) / 6;
    else if (mx == c.g) h = ((c.b - c.r) / d + 2) / 6;
    else h = ((c.r - c.g) / d + 4) / 6;
}
std::uint8_t byte (double v) { return (std::uint8_t) std::clamp ((int) std::lround (v * 255), 0, 255); }
} // namespace

ColourPicker::ColourPicker()
{
    setVisible (false);
    hex.onReturnKey = [this]
    {
        if (const auto c = parseColour (hex.getText())) { setColour (*c); changed(); }
    };
    hex.onFocusLost = hex.onReturnKey;
    pick.setTooltip ("A loupe: click anywhere on the screen (the picture too) to take that colour");
    pick.onClick = [this]
    {
        TextEditor::pickColourOnScreen ([this] (bool ok, double r, double g, double b)
        {
            if (! ok) return;
            setColour ({ r, g, b, 1 });
            changed();
        });
    };
    noneButton.setTooltip ("No background (transparent)");
    noneButton.onClick = [this]
    {
        none = true;
        hex.setText ("None");
        if (onChange) onChange (std::nullopt);
        repaint();
    };
    close.onClick = [this] { setVisible (false); if (onClose) onClose(); };
    for (auto* c : std::initializer_list<ui::Component*> { &hex, &pick, &noneButton, &close }) addAndMakeVisible (*c);
}

void ColourPicker::show (std::optional<Rgba> c, bool allowNone)
{
    noneButton.setVisible (allowNone);
    if (c) setColour (*c);
    else { none = true; hex.setText ("None"); }
    drawImages();
    setVisible (true);
    toFront();
    resized();
}

ui::Box ColourPicker::squareBox() const { return { 12, 36, width - 24, 120 }; }
ui::Box ColourPicker::barBox() const { return { 12, 164, width - 24, 12 }; }

Rgba ColourPicker::colour() const { return fromHsv (hue, sat, val); }

void ColourPicker::setColour (const Rgba& c)
{
    none = false;
    toHsv (c, hue, sat, val);
    hex.setText (toHex ({ c.r, c.g, c.b, 1 }));
    drawImages();
    repaint();
}

void ColourPicker::changed()
{
    none = false;
    const auto c = colour();
    hex.setText (toHex (c));
    if (onChange) onChange (c);
    repaint();
}

// the square (this hue, saturation across, brightness up) and the hue bar, as pictures
void ColourPicker::drawImages()
{
    const auto sb = squareBox(), bb = barBox();
    if (squareHue != hue)
    {
        const int w = (int) sb.w, h = (int) sb.h;
        if (auto* p = square.prepareForOverwrite (w, h))
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto c = fromHsv (hue, (double) x / (w - 1), 1.0 - (double) y / (h - 1));
                    auto* px = p + ((size_t) y * w + x) * 4;
                    px[0] = byte (c.r); px[1] = byte (c.g); px[2] = byte (c.b); px[3] = 255;
                }
        squareHue = hue;
    }
    if (! bar.isValid())
    {
        const int w = (int) bb.w, h = (int) bb.h;
        if (auto* p = bar.prepareForOverwrite (w, h))
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto c = fromHsv ((double) x / (w - 1), 1, 1);
                    auto* px = p + ((size_t) y * w + x) * 4;
                    px[0] = byte (c.r); px[1] = byte (c.g); px[2] = byte (c.b); px[3] = 255;
                }
    }
}

void ColourPicker::paint (ui::Painter& g)
{
    const auto b = getLocalBox();
    g.setColour (ui::Color::black().withAlpha (0.35f));
    g.fillRoundedRect (b.translated (0, 4).reduced (2), 10);
    g.setColour (colours::window);
    g.fillRoundedRect (b.withHeight (b.h - 4), 9);
    g.setColour (colours::border);
    g.drawRoundedRect (b.withHeight (b.h - 4).reduced (0.5f), 9, 1.0f);
    drawHeading (g, "COLOUR", { 14, 12, 100, 14 });
    const auto sb = squareBox(), bb = barBox();
    if (square.isValid()) g.drawImage (square, sb);
    if (bar.isValid()) g.drawImage (bar, bb);
    // where the colour is
    const float mx = sb.x + (float) sat * sb.w, my = sb.y + (float) (1 - val) * sb.h;
    g.setColour (val > 0.5 ? ui::Color::black() : ui::Color::white());
    g.drawEllipse ({ mx - 6, my - 6, 12, 12 }, 2);
    const float hx = bb.x + (float) hue * bb.w;
    g.setColour (ui::Color::white());
    g.fillRoundedRect ({ hx - 3, bb.y - 3, 6, bb.h + 6 }, 2);
    // the colour itself (or "none": a crossed box)
    const ui::Box swatch { 12, 188, 34, 30 };
    if (none)
    {
        g.setColour (colours::border);
        g.drawRoundedRect (swatch, 5, 1);
        g.setColour (colours::danger);
        g.drawLine (swatch.x + 4, swatch.getBottom() - 4, swatch.getRight() - 4, swatch.y + 4, 1.5f);
    }
    else
    {
        const auto c = colour();
        g.setColour (ui::Color { (float) c.r, (float) c.g, (float) c.b, 1.f });
        g.fillRoundedRect (swatch, 5);
        g.setColour (colours::border);
        g.drawRoundedRect (swatch.reduced (0.5f), 5, 1);
    }
}

void ColourPicker::resized()
{
    close.setBounds (width - 12 - 24, 8, 24, 24);
    const float y = 188;
    float x = 12 + 34 + 8;
    const bool n = noneButton.isVisible();
    const float rest = width - 12 - x - 56 - 8 - (n ? 56 + 6 : 0);
    hex.setBounds (x, y, rest, 30);
    x += rest + 8;
    pick.setBounds (x, y, 56, 30);
    x += 56 + 6;
    if (n) noneButton.setBounds (x, y, 56, 30);
}

void ColourPicker::at (ui::Point p)
{
    const auto sb = squareBox(), bb = barBox();
    if (grab == Grab::square)
    {
        sat = std::clamp ((p.x - sb.x) / sb.w, 0.f, 1.f);
        val = 1.0 - std::clamp ((p.y - sb.y) / sb.h, 0.f, 1.f);
    }
    else if (grab == Grab::bar)
    {
        hue = std::clamp ((p.x - bb.x) / bb.w, 0.f, 0.999f);
        drawImages();
    }
    else return;
    changed();
}

void ColourPicker::mouseDown (const ui::Mouse& m)
{
    grab = squareBox().expanded (4).contains (m.position) ? Grab::square
         : barBox().expanded (0, 6).contains (m.position) ? Grab::bar : Grab::nothing;
    at (m.position);
}

void ColourPicker::mouseDrag (const ui::Mouse& m) { at (m.position); }
} // namespace wuvi
