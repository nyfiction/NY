#include "Look.h"
#include <algorithm>
#include <cmath>

namespace jung::window
{
kit::Font font (float size, bool bold)
{
    // The layout's sizes are line heights (ascent + descent); the system font's line is about 1.19 of its point size.
    return kit::uiFont (size / 1.19f, bold);
}

void drawSectionTitle (Painter& g, const Box& area, std::string_view title, Color titleColour)
{
    g.setColour (titleColour);
    g.setFont (font (12.0f, true));
    g.drawText (title, Box { area.x + 10.0f, area.y + 4.0f, area.w - 20.0f, 16.0f }, kit::Align::left, false);
}

void drawSection (Painter& g, const Box& area, std::string_view title, Color titleColour)
{
    g.setColour (colours::panel);
    g.fillRoundedRect (area, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (area.reduced (0.5f), 8.0f, 1.0f);
    if (! title.empty())
        drawSectionTitle (g, area, title, titleColour);
}

void drawKnob (Painter& g, const Box& area, float position, bool bipolar, bool enabled, float played)
{
    constexpr float pi = 3.14159265358979f;
    const float start = -0.8f * pi, end = 0.8f * pi;
    const float cx = area.x + area.w * 0.5f, cy = area.y + area.h * 0.5f;
    const float radius = std::max (4.0f, std::min (area.w, area.h) * 0.5f - 5.5f);
    const float angle = start + std::clamp (position, 0.0f, 1.0f) * (end - start);
    auto at = [&] (float a, float r) { return kit::Point { cx + std::sin (a) * r, cy - std::cos (a) * r }; };
    auto line = [&] (kit::Point p, kit::Point q, float w) { g.drawLine (p.x, p.y, q.x, q.y, w); };

    // Ticks, dim: the value ring reads on top of them. (1.1.2: one path, one draw.)
    {
        kit::PathBuilder ticks;
        for (int i = 0; i < 11; ++i)
        {
            const float a = start + (end - start) * (float) i / 10.0f;
            ticks.moveTo (at (a, radius + 1.5f));
            ticks.lineTo (at (a, radius + 4.5f));
        }
        g.setColour (colours::text.withAlpha (enabled ? 0.35f : 0.2f));
        g.strokePath (ticks, 1.0f, false);
    }
    // Value ring: eacp's arc (clockwise from 12 o'clock, as the knob's angles are).
    const float from = bipolar ? 0.0f : start;
    if (std::abs (angle - from) > 0.01f)
    {
        kit::PathBuilder ring;
        ring.addCentredArc (cx, cy, radius + 3.0f, radius + 3.0f, 0.0f, std::min (from, angle), std::max (from, angle), true);
        g.setColour (enabled ? colours::accent : colours::dimText);
        g.strokePath (ring, 2.2f, true);
    }
    if (played >= 0.0f)
        if (const float to = start + std::min (played, 1.0f) * (end - start); std::abs (to - angle) > 0.01f)
        {
            kit::PathBuilder ring;
            ring.addCentredArc (cx, cy, radius + 3.0f, radius + 3.0f, 0.0f, std::min (angle, to), std::max (angle, to), true);
            g.setColour (colours::text);
            g.strokePath (ring, 2.2f, true);
        }

    // Skirt: a black knurled ring with a soft shadow under it.
    const Box knob { cx - radius, cy - radius, radius * 2.0f, radius * 2.0f };
    g.setColour (colours::black.withAlpha (0.6f));
    g.fillEllipse (Box { knob.x - 0.5f, knob.y + 1.0f, knob.w + 1.0f, knob.h + 1.0f });
    g.setGradient ({ knob.x, knob.y }, colours::argb (0xff3a3a3a), { knob.getRight(), knob.getBottom() }, colours::argb (0xff070707));
    g.fillEllipse (knob);
    {   // the knurl: 28 short marks, one path
        kit::PathBuilder knurl;
        for (int i = 0; i < 28; ++i)
        {
            const float a = 2.0f * pi * (float) i / 28.0f;
            knurl.moveTo (at (a, radius * 0.86f));
            knurl.lineTo (at (a, radius * 0.99f));
        }
        g.setColour (colours::argb (0xff4a4a4a));
        g.strokePath (knurl, 0.8f, false);
    }
    // Cap: brushed silver.
    const Box cap = knob.reduced (radius * 0.36f);
    g.setGradient ({ cap.x, cap.y }, colours::argb (enabled ? 0xffe6e6e6 : 0xff9a9a9a), { cap.getRight(), cap.getBottom() },
                   colours::argb (0xff7e7e7e));
    g.fillEllipse (cap);
    g.setColour (colours::argb (0x30000000));
    g.drawEllipse (cap.reduced (cap.w * 0.2f), 0.8f);
    g.setColour (colours::argb (0xff2a2a2a));
    g.drawEllipse (cap, 0.8f);
    // Pointer on the skirt (thicker on small knobs, so the value reads at a glance).
    g.setColour (enabled ? colours::white : colours::dimText);
    line (at (angle, radius * 0.62f), at (angle, radius * 0.97f), std::max (2.0f, radius * 0.14f));
}

void drawMeterBed (Painter& g, const Box& area)
{
    const auto r = area.reduced (0.5f);
    g.setColour (colours::control);
    g.fillRoundedRect (r, 3.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r, 3.0f, 1.0f);
}

void drawSlider (Painter& g, const Box& area, float position)
{
    constexpr float capW = 12.0f, capH = 16.0f;
    const float cy = area.y + area.h * 0.5f;
    const float x = area.x + capW * 0.5f + std::clamp (position, 0.0f, 1.0f) * (area.w - capW);
    const Box track { area.x, cy - 3.5f, area.w, 7.0f };
    g.setColour (colours::control);
    g.fillRoundedRect (track.reduced (0.5f), 3.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (track.reduced (0.5f), 3.0f, 1.0f);
    g.setColour (colours::accent);
    g.fillRoundedRect (Box { track.x + 1.0f, cy - 2.5f, x - track.x - 1.0f, 5.0f }, 2.5f);
    const Box cap { x - capW * 0.5f, cy - capH * 0.5f, capW, capH };
    g.setColour (colours::black.withAlpha (0.7f));
    g.fillRoundedRect (Box { cap.x - 0.5f, cap.y, cap.w + 1.0f, cap.h + 1.0f }, 3.0f);
    g.setGradient ({ cap.x, cap.y }, colours::argb (0xffe0e0e0), { cap.x, cap.getBottom() }, colours::argb (0xff7e7e7e));
    g.fillRoundedRect (cap, 2.5f);
    g.setColour (colours::argb (0xff2a2a2a));
    g.drawRoundedRect (cap, 2.5f, 0.8f);
    g.fillRect (Box { x - 0.8f, cy - 5.0f, 1.6f, 10.0f });
}
} // namespace jung::window
