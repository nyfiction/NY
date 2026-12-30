#include "LayoutPanel.h"
#include "Metal.h"
#include "Core/Geometry.h"
#include <algorithm>
#include <cmath>

namespace wuvi
{
namespace
{
constexpr float headH = 32, side = 13, gap = 6, labelH = 12, wideH = 44, tallH = 76;

// The part of the picture its layer shows, filling `b`
void drawPart (ui::Painter& g, const eacp::Graphics::Image& img, const geometry::Rect& part, ui::Box b)
{
    if (part.w <= 0 || part.h <= 0) return;
    const float w = b.w / (float) part.w, h = b.h / (float) part.h;
    g.save();
    g.clipTo (b);
    g.drawImage (img, { b.x - (float) part.x * w, b.y - (float) part.y * h, w, h });
    g.restore();
}

// A picture's frame, so the layout's structure is seen (the owner, 2026-12-29): a light line on the edge of what shows
// of it, a dark one inside, so it stands out on bright and dark pictures alike
void drawFrame (ui::Painter& g, ui::Box b, ui::Box shot)
{
    const auto part = b.getIntersection (shot);
    const float l = std::round (part.x), t = std::round (part.y);
    const ui::Box seen { l, t, std::round (part.getRight()) - l, std::round (part.getBottom()) - t };
    if (seen.w < 4 || seen.h < 4) return;
    g.setColour (ui::argb (0xb0000000));
    g.drawRect (seen.reduced (1), 1);
    g.setColour (ui::argb (0xfff2f4f6));
    g.drawRect (seen, 1);
}

// Two arrows, one each way, on a dark tag
void drawSwap (ui::Painter& g, ui::Box b)
{
    g.setColour (ui::argb (0xf00c3b34));
    g.fillRoundedRect (b, 4);
    g.setColour (colours::accentLight);
    g.drawRoundedRect (b.reduced (0.5f), 4, 1);
    const float l = b.x + 4, r = b.getRight() - 4, up = b.y + 4.7f, down = b.getBottom() - 4.7f, a = 2.2f;
    g.drawLine (l, up, r, up, 1.2f);
    g.drawLine (r - a, up - a, r, up, 1.2f);
    g.drawLine (r - a, up + a, r, up, 1.2f);
    g.drawLine (l, down, r, down, 1.2f);
    g.drawLine (l + a, down - a, l, down, 1.2f);
    g.drawLine (l + a, down + a, l, down, 1.2f);
}
} // namespace

LayoutPanel::LayoutPanel (App& a) : app (a)
{
    fit.setTooltip ("Screens stay whole; empty space is black");
    fill.setTooltip ("Pictures are cropped to cover the whole shot; small ones are all one size");
    fit.setConnectedEdges (ui::TextButton::right);
    fill.setConnectedEdges (ui::TextButton::left);
    // the same colours as Separate / Mix in the top bar (the owner, 2026-12-29)
    for (auto* b : { &fit, &fill })
    {
        b->setFont (uiFont (11.5f, true));
        b->setColours ({}, colours::record, {}, ui::argb (0xffffffff));
        addAndMakeVisible (*b);
    }
    fit.onClick = [this] { setFill (false); };
    fill.onClick = [this] { setFill (true); };
}

void LayoutPanel::resized()
{
    fit.setBounds (getWidth() - 7 - 84, 6, 42, 21);
    fill.setBounds (getWidth() - 7 - 42, 6, 42, 21);
}

int LayoutPanel::columns() const { return tall() ? 5 : 3; }

float LayoutPanel::cellHeight() const { return tall() ? tallH : wideH; }

float LayoutPanel::wantedHeight() const
{
    const int rows = std::max (1, ((int) items.size() + columns() - 1) / columns());
    // (a vertical shot's names take two lines)
    return headH + 5 + rows * (cellHeight() + 3 + (tall() ? 2 * labelH : labelH) + 5) + 9;
}

ui::Box LayoutPanel::cell (int i) const
{
    const float w = (getWidth() - 2 * side - gap * (columns() - 1)) / columns(), h = cellHeight();
    const float x = side + (i % columns()) * (w + gap);
    const float y = headH + 5 + (i / columns()) * (h + 3 + (tall() ? 2 * labelH : labelH) + 5);
    // the shot's own shape, in the middle
    const float k = std::min (w / shotW, h / shotH), pw = std::round (shotW * k), ph = std::round (shotH * k);
    return { std::round (x + (w - pw) / 2), std::round (y + (h - ph) / 2), pw, ph };
}

void LayoutPanel::refresh()
{
    items.clear();
    chosen.clear();
    if (const auto* shot = app.currentShot())
    {
        shotW = std::max (1, shot->width);
        shotH = std::max (1, shot->height);
        fit.setToggleState (! shot->fill);
        fill.setToggleState (shot->fill);
        chosen = arrange::currentOption (*shot);
        for (const auto& o : arrange::options (*shot))
        {
            Shot s = *shot;
            if (o.id != chosen) arrange::use (s, o.id);
            std::erase_if (s.video, [] (const VideoSource& v) { return ! v.layer.visible || v.kind == VideoKind::text; });
            items.push_back ({ o.id, o.name, s.video, o.id == chosen ? arrange::nextSwap (*shot, o.id) : arrange::Swap::none });
        }
    }
    hover = -1;
    repaint();
}

void LayoutPanel::takePictures()
{
    const auto* shot = app.currentShot();
    if (shot == nullptr) return;
    bool any = false;
    for (const auto& v : shot->video)
        any = app.engine().takeSourcePicture (v.id, pictures[v.id], sequences[v.id]) || any;
    if (any) repaint();
}

void LayoutPanel::press (const std::string& id)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    app.endTextEditing();   // (its editor is over the picture, at the text's old place)
    if (id != chosen) arrange::use (*shot, id);
    else if (arrange::swap (*shot, id) == arrange::Swap::none)
    {
        app.message ("Nothing to swap in this layout: there is only one of each kind");
        return;
    }
    app.changed (true);   // (the drawing order may change)
}

void LayoutPanel::setFill (bool on)
{
    auto* shot = app.currentShot();
    if (shot == nullptr || shot->fill == on) return;
    app.endTextEditing();
    const bool moved = chosen.empty() && ! items.empty();
    arrange::setFill (*shot, on);
    app.changed (true);
    if (moved) app.message (std::string ("The next layout you click will use ") + (on ? "Fill" : "Fit"));
}

void LayoutPanel::paint (ui::Painter& g)
{
    metal::drawPlate (g, getLocalBox().withTrimmedBottom (2), 6, colours::accent.withAlpha (0.7f));   // (the shot's own)
    drawHeading (g, "LAYOUT", { 14, 11, 60, 14 });
    g.setColour (colours::accentLight);
    g.setFont (uiFont (11.5f));
    g.drawText ("This shot only", { 78, 10, getWidth() - 78 - 95, 16 });
    metal::drawBed (g, { 7, headH - 1, getWidth() - 14, getHeight() - headH - 8 });
    if (items.empty())
    {
        g.setColour (colours::faint);
        g.setFont (uiFont (12));
        g.drawText ("No pictures to lay out", { 14, headH + 6, 220, 20 });
        return;
    }
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto& item = items[(size_t) i];
        const auto c = cell (i);
        const bool on = item.id == chosen;
        ui::drawWell (g, c.expanded (1), 3, colours::lane, i == hover ? colours::muted : colours::line);
        g.setColour (ui::Color::black());
        g.fillRect (c);
        const float k = c.w / (float) shotW;
        g.save();
        g.clipTo (c);
        for (const auto& v : item.video)
        {
            const ui::Box b { c.x + (float) v.layer.x * k, c.y + (float) v.layer.y * k, (float) v.layer.w * k, (float) v.layer.h * k };
            const auto it = pictures.find (v.id);
            if (it != pictures.end() && it->second.image.isValid() && it->second.rotation == v.layer.rotation)
                drawPart (g, it->second.image, geometry::shownPart (v), b);
            else
            {
                // (no picture yet: its place)
                g.setColour (colours::button);
                g.fillRect (b);
            }
            drawFrame (g, b, c);
        }
        g.restore();
        if (on)
        {
            g.setColour (colours::accentLight);
            g.drawRoundedRect (c.expanded (2), 4, 2);
            if (item.swap != arrange::Swap::none) drawSwap (g, { c.getRight() - 21, c.y + 3, 18, 15 });
        }
        g.setColour (on ? colours::accentLight : i == hover ? colours::text : colours::muted);
        g.setFont (uiFont (10, on));
        // under the row (not under a narrower picture's own bottom); a vertical shot's on two lines: "Camera / only"
        const float ly = headH + 5 + (i / columns()) * (cellHeight() + 3 + (tall() ? 2 * labelH : labelH) + 5) + cellHeight() + 3;
        const ui::Box line { c.getCentreX() - 42, ly, 84, labelH };
        const auto space = item.name.find (' ');
        if (tall() && space != std::string::npos)
        {
            g.drawText (item.name.substr (0, space), line, ui::Align::centred);
            g.drawText (item.name.substr (space + 1), line.translated (0, labelH - 1), ui::Align::centred);
        }
        else g.drawText (item.name, line, ui::Align::centred);
    }
}

void LayoutPanel::mouseMove (const ui::Mouse& m)
{
    int h = -1;
    for (int i = 0; i < (int) items.size(); ++i)
        if (cell (i).expanded (3, 3).withHeight (cell (i).h + 3 + labelH + 4).contains (m.position)) h = i;
    if (h == hover) return;
    hover = h;
    if (h >= 0)
    {
        const auto& item = items[(size_t) h];
        setTooltip (item.id != chosen ? "Lays this shot's pictures out like this"
                    : item.swap == arrange::Swap::cameras ? "Click to swap the cameras"
                    : item.swap == arrange::Swap::screens ? "Click to swap the screens" : "This shot's layout");
    }
    else setTooltip ({});
    setMouseCursor (h >= 0 ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
    repaint();
}

void LayoutPanel::mouseExit (const ui::Mouse&) { hover = -1; repaint(); }

void LayoutPanel::mouseUp (const ui::Mouse& m)
{
    for (int i = 0; i < (int) items.size(); ++i)
        if (cell (i).expanded (3, 3).withHeight (cell (i).h + 3 + labelH + 4).contains (m.position))
        {
            const auto id = items[(size_t) i].id;   // (a copy: the press rebuilds the list)
            press (id);
            return;
        }
}
} // namespace wuvi
