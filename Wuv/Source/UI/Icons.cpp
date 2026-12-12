#include "Icons.h"
#include "Theme.h"
#include <eacp/SVG/SVGPathParser.h>

namespace wuv
{
namespace
{
ui::PathBuilder svg (const char* d) { return eacp::SVG::parseSVGPath<ui::PathBuilder> (d); }

void triangle (ui::PathBuilder& p, float x1, float y1, float x2, float y2, float x3, float y3)
{
    p.moveTo ({ x1, y1 }); p.lineTo ({ x2, y2 }); p.lineTo ({ x3, y3 }); p.close();
}

ui::PathBuilder pathFor (Icon i, bool& filled)
{
    filled = false;
    ui::PathBuilder p;
    switch (i)
    {
        case Icon::open:    return svg ("M3 7h6l2 2h10v10H3z");
        case Icon::save:    p = svg ("M5 3h11l3 3v15H5z"); p.append (svg ("M8 3v5h7V3M8 21v-6h8v6")); return p;
        case Icon::undo:    return svg ("M9 14 4 9l5-5M4 9h11a5 5 0 0 1 0 10h-3");
        case Icon::redo:    return svg ("M15 14l5-5-5-5M20 9H9a5 5 0 0 0 0 10h3");
        case Icon::cut:     p.addEllipse ({ 3, 15, 6, 6 }); p.addEllipse ({ 15, 15, 6, 6 }); p.append (svg ("M8 16 19 4M16 16 5 4")); return p;
        case Icon::copy:    p.addRoundedRect ({ 8, 8, 12, 12 }, 2); p.append (svg ("M16 8V4H4v12h4")); return p;
        case Icon::paste:   p.addRoundedRect ({ 5, 4, 14, 17 }, 2); p.append (svg ("M9 4h6v3H9z")); return p;
        case Icon::del:     return svg ("M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13");
        case Icon::crop:    return svg ("M6 2v16h16M2 6h16v16");
        case Icon::silence: return svg ("M3 12h18M7 9v6M17 9v6");
        case Icon::zoomIn:  p.addEllipse ({ 4, 4, 14, 14 }); p.append (svg ("M21 21l-5-5M11 8v6M8 11h6")); return p;
        case Icon::zoomOut: p.addEllipse ({ 4, 4, 14, 14 }); p.append (svg ("M21 21l-5-5M8 11h6")); return p;
        case Icon::zoomSel: return svg ("M3 12h4M17 12h4M7 6v12M17 6v12");
        case Icon::zoomFit: return svg ("M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5");
        case Icon::marker:  return svg ("M6 3v18M6 4h11l-3 4 3 4H6");
        case Icon::chainEdit: p = svg ("M4 6h8M16 6h4M4 12h2M10 12h10M4 18h10M18 18h2"); p.addEllipse ({ 12, 4, 4, 4 }); p.addEllipse ({ 6, 10, 4, 4 }); p.addEllipse ({ 14, 16, 4, 4 }); return p;
        case Icon::snapZero: p = svg ("M2 12h3M19 12h3M5 12c1.6-7 5.4-7 7 0s5.4 7 7 0"); p.addEllipse ({ 10, 10, 4, 4 }); return p;
        // (1.0.13) breath: three lines of air, two ending in a curl
        case Icon::breath:  return svg ("M3 8h9a3 3 0 1 0-3-3M3 12h14a3 3 0 1 1-3 3M3 16h6");
        case Icon::viewWave:  return svg ("M2 12h3l2-5 3 10 3-13 3 15 2-7h4");
        case Icon::viewSpectro: return svg ("M5 19v-4M5 11V9M9 19v-8M9 7V5M13 19V7M17 19v-6M17 9V5M21 19v-2");
        case Icon::viewSplit: p.addRoundedRect ({ 3, 4, 18, 16 }, 2); p.append (svg ("M3 12h18M6 8l2-2 2 3 2-3 2 2 2-1M7 18v-3M11 18v-4M15 18v-2")); return p;
        case Icon::loop:    return svg ("M4 11a5 5 0 0 1 5-5h10l-3-3M20 13a5 5 0 0 1-5 5H5l3 3");
        case Icon::toStart: filled = true; p.addRect ({ 6, 5, 2, 14 }); triangle (p, 20, 5, 20, 19, 9, 12); return p;
        case Icon::play:    filled = true; triangle (p, 7, 4, 7, 20, 20, 12); return p;
        case Icon::pause:   filled = true; p.addRect ({ 6, 5, 4, 14 }); p.addRect ({ 14, 5, 4, 14 }); return p;
        case Icon::stop:    filled = true; p.addRoundedRect ({ 6, 6, 12, 12 }, 1); return p;
        case Icon::record:  filled = true; p.addEllipse ({ 6, 6, 12, 12 }); return p;
    }
    return p;
}
} // namespace

void drawIcon (ui::Painter& g, Icon i, ui::Box area)
{
    bool filled = false;
    const auto p = pathFor (i, filled);
    const float s = std::min (area.getWidth(), area.getHeight()) / 24.0f;
    using T = eacp::GPUWidgets::AffineTransform;
    const auto placed = p.transformed (T::scaling (s, s).then (T::translation (area.getCentreX() - 12.0f * s, area.getCentreY() - 12.0f * s)));
    if (filled) g.fillPath (placed);
    else g.strokePath (placed, 1.8f * s, true);
}

IconButton::IconButton (Icon i, const std::string& tip, bool r, bool p) : icon (i), round (r), primary (p)
{
    setTooltip (tip);
}

void IconButton::mouseUp (const ui::Mouse& m)
{
    down = false;
    repaint();
    if (! getLocalBox().contains (m.position)) return;
    if (clickToggles) setToggleState (! toggled);
    if (onClick) onClick();
}

void IconButton::paint (ui::Painter& g)
{
    auto r = getLocalBox().reduced (0.5f);
    const bool on = toggled, enabled = isEnabled();
    if (on && onLooksPrimary && ! round)   // as the Apply button: the accent, a plain border, a dark icon
    {
        auto c = colours::accent;
        if (! enabled) c = ui::withMultipliedAlpha (c, 0.5f);
        else if (down) c = c.brighter (0.2f);
        else if (over) c = c.brighter (0.1f);
        g.setColour (c);
        g.fillRoundedRect (r, 6.0f);
        g.setColour (colours::border);
        g.drawRoundedRect (r, 6.0f, 1.0f);
        g.setColour (enabled ? ui::argb (0xff0d1013) : ui::argb (0xff0d1013).withAlpha (0.5f));
        drawIcon (g, icon, r.withSizeKeepingCentre (16.0f, 16.0f));
        return;
    }
    ui::Color bg = primary ? (enabled ? colours::accent : colours::button) : on ? colours::buttonOn : (round || framed ? colours::button : colours::transparent);
    if (enabled && (over || down)) bg = (bg.a == 0.f ? colours::button : bg.brighter (down ? 0.2f : 0.1f));
    if (framed && ! round)   // as a TextButton (Normalize): its fill, a 1 px border
    {
        g.setColour (enabled ? bg : ui::withMultipliedAlpha (bg, 0.5f));
        g.fillRoundedRect (r, 6.0f);
        g.setColour (on ? ui::withMultipliedAlpha (colours::accent, 0.6f) : colours::border);
        g.drawRoundedRect (r, 6.0f, 1.0f);
        bg = colours::transparent;   // (drawn)
    }
    if (round)
    {
        const float d = std::min (r.getWidth(), r.getHeight());
        auto c = r.withSizeKeepingCentre (d, d);
        g.setColour (bg);
        g.fillEllipse (c);
        g.setColour (primary && enabled ? colours::accent : on ? colours::accent.withAlpha (0.6f) : colours::border);
        g.drawEllipse (c, 1.0f);
    }
    else if (bg.a > 0.f)
    {
        g.setColour (bg);
        g.fillRoundedRect (r, 6.0f);
    }
    ui::Color fg = primary && enabled ? ui::argb (0xff0d1013) : on ? colours::accentLight : colours::textSoft;
    if (icon == Icon::record) fg = colours::danger;
    if (! enabled) fg = fg.withAlpha (0.3f);
    g.setColour (fg);
    const float iconSize = round ? r.getHeight() * 0.42f : 16.0f;
    drawIcon (g, icon, r.withSizeKeepingCentre (iconSize, iconSize));
}
} // namespace wuv
