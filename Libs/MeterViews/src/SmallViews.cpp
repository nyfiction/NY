#include "MeterViews/SmallViews.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace meterviews
{
namespace ui = eacp::UI;
namespace gw = eacp::GPUWidgets;

// ------------------------------------------------------------------------------------------------ SaturationView
SaturationView::SaturationView (Theme t) : theme (std::move (t)) {}

ui::Rect SaturationView::curveArea() const
{
    const auto b = getLocalBounds();
    return { 4, 4, b.h - 8, b.h - 8 };   // a square on the left
}

void SaturationView::curveChanged()
{
    const auto c = curveArea();
    if (! curve || c.w <= 4) return;
    gw::Path p;
    p.setFlatness (0.02f);
    for (int i = 0; i <= 48; ++i)
    {
        const float x = -1.0f + 2.0f * (float) i / 48.0f;
        const float y = std::clamp (curve (x), -1.05f, 1.05f);
        const ui::Point pt { c.x + (x + 1.0f) * 0.5f * c.w, c.center().y - y * 0.5f * c.h };
        if (i == 0) p.moveTo (pt); else p.lineTo (pt);
    }
    line.setStroke (p, { .width = 1.8f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    repaint();
}

void SaturationView::setLive (float inputPeak, float secondDb, float thirdDb, bool active)
{
    if (inputPeak == level && secondDb == second && thirdDb == third && active == live) return;
    level = inputPeak; second = secondDb; third = thirdDb; live = active;
    repaint();
}

void SaturationView::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const auto c = curveArea();
    g.setColour (theme.background);
    g.fillRoundedRect (b, 4.0f);
    g.setColour (theme.grid);
    g.drawLine ({ c.x, c.center().y }, { c.right(), c.center().y }, 1.0f);
    g.drawLine ({ c.center().x, c.y }, { c.center().x, c.bottom() }, 1.0f);
    g.drawLine ({ c.x, c.bottom() }, { c.right(), c.y }, 1.0f);   // a clean line, for comparison
    g.setColour (live ? theme.curve : theme.curve.withAlpha (0.4f));
    g.fillPath (line);
    if (live && curve && level > 0.001f)
    {
        const float x = std::min (level, 1.0f), y = std::clamp (curve (x), -1.05f, 1.05f);
        const ui::Point p { c.x + (x + 1.0f) * 0.5f * c.w, c.center().y - y * 0.5f * c.h };
        g.setColour (ui::Color::black (0.6f));
        g.fillRoundedRect ({ p.x - 4.5f, p.y - 4.5f, 9, 9 }, 4.5f);
        g.setColour (theme.text);
        g.fillRoundedRect ({ p.x - 3.5f, p.y - 3.5f, 7, 7 }, 3.5f);
    }
    // the harmonics it adds: 2nd (even: warmth), 3rd (odd: edge)
    const ui::Rect h { c.right() + 10, 6, b.w - c.right() - 16, b.h - 20 };
    const float values[] { second, third };
    const char* names[] { "2nd", "3rd" };
    for (int k = 0; k < 2; ++k)
    {
        const float w = (h.w - 8) * 0.5f, x = h.x + (float) k * (w + 8);
        const float f = live ? std::clamp ((values[k] - floorDb) / (topDb - floorDb), 0.0f, 1.0f) : 0.0f;
        g.setColour (theme.grid);
        g.fillRoundedRect ({ x, h.y, w, h.h }, 2);
        g.setColour (theme.curve.withAlpha (0.85f));
        if (f > 0.0f) g.fillRect ({ x + 1, h.bottom() - h.h * f, w - 2, h.h * f });
        g.setColour (theme.label);
        g.setFont (theme.font (8.0f, true));
        g.drawText (names[k], { x - 4, h.bottom() + 1, w + 8, 12 }, ui::Justification::Centred);
    }
    g.setColour (theme.frame);
    g.drawRoundedRect (b, 4.0f, 1.0f);
}

// ------------------------------------------------------------------------------------------------ LoudnessView
LoudnessView::LoudnessView (Theme t) : theme (std::move (t)) {}

void LoudnessView::setValues (float shortTermLufs, float truePeakDb, bool active)
{
    const float l = std::round (shortTermLufs * 10.0f) / 10.0f, p = std::round (truePeakDb * 10.0f) / 10.0f;
    if (l == lufs && p == peak && active == live) return;
    lufs = l; peak = p; live = active;
    repaint();
}

void LoudnessView::setDelta (float lu, bool shown)
{
    const float d = std::round (lu * 10.0f) / 10.0f;
    if (d == delta && shown == deltaShown) return;
    delta = d; deltaShown = shown;
    repaint();
}

void LoudnessView::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    g.setColour (theme.background);
    g.fillRoundedRect (b, 4.0f);
    char buf[32];
    g.setColour (theme.label);
    g.setFont (theme.font (8.0f, true));
    g.drawText ("LOUDNESS", { 0, 5, b.w, 11 }, ui::Justification::Centred);
    if (lufs > -70.0f) std::snprintf (buf, sizeof (buf), "%.1f", (double) lufs); else std::snprintf (buf, sizeof (buf), "-inf");
    g.setColour (live ? theme.text : theme.label);
    g.setFont (theme.font (15.0f, true));
    g.drawText (buf, { 0, b.h * 0.5f - 18, b.w, 19 }, ui::Justification::Centred);
    g.setColour (theme.label);
    g.setFont (theme.font (8.0f));
    if (deltaShown && lufs > -70.0f)
    {
        std::snprintf (buf, sizeof (buf), "LUFS  %+.1f vs in", (double) (delta == 0.0f ? 0.0f : delta));
        g.drawText (buf, { 0, b.h * 0.5f + 1, b.w, 11 }, ui::Justification::Centred);
    }
    else
        g.drawText ("LUFS (3 s)", { 0, b.h * 0.5f + 1, b.w, 11 }, ui::Justification::Centred);
    if (peak > -70.0f) std::snprintf (buf, sizeof (buf), "TP  %.1f dB", (double) peak); else std::snprintf (buf, sizeof (buf), "TP  -inf");
    g.setColour (peak > -0.05f ? theme.clip : theme.curve);
    g.setFont (theme.font (9.0f, true));
    g.drawText (buf, { 0, b.h - 17, b.w, 12 }, ui::Justification::Centred);
    g.setColour (theme.frame);
    g.drawRoundedRect (b, 4.0f, 1.0f);
}

// ------------------------------------------------------------------------------------------------ GateView
GateView::GateView (Theme t) : theme (std::move (t)) {}

ui::Rect GateView::plot() const
{
    const auto b = getLocalBounds();
    return { 3, 3, b.w - 6, b.h - 6 };
}

void GateView::clearHistory()
{
    levels.assign ((size_t) historyLength, bottomDb);
    shut.assign ((size_t) historyLength, false);
    newest = 0;
    rebuild();
}

void GateView::push (float levelDb, bool closed)
{
    if ((int) levels.size() != historyLength) clearHistory();
    newest = (newest + 1) % historyLength;
    levels[(size_t) newest] = std::clamp (levelDb, bottomDb, topDb);
    shut[(size_t) newest] = closed;
    rebuild();
}

void GateView::setThreshold (float db, bool active)
{
    if (db == threshold && active == live) return;
    threshold = db; live = active;
    repaint();
}

void GateView::rebuild()
{
    const auto p = plot();
    if ((int) levels.size() != historyLength || p.w <= 4) { levelLine.clear(); repaint(); return; }
    gw::Path path;
    path.setFlatness (0.02f);
    for (int i = 0; i < historyLength; ++i)
    {
        const float db = levels[(size_t) ((newest + 1 + i) % historyLength)];   // oldest on the left
        const ui::Point pt { p.x + p.w * (float) i / (float) (historyLength - 1), p.y + p.h * (topDb - db) / (topDb - bottomDb) };
        if (i == 0) path.moveTo (pt); else path.lineTo (pt);
    }
    levelLine.setStroke (path, { .width = 1.1f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    repaint();
}

void GateView::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const auto p = plot();
    g.setColour (theme.background);
    g.fillRoundedRect (b, 4.0f);
    // where it turned the sound down
    if (live && (int) shut.size() == historyLength)
    {
        g.setColour (theme.reduction.withAlpha (0.18f));
        const float step = p.w / (float) (historyLength - 1);
        for (int i = 0; i < historyLength; ++i)
            if (shut[(size_t) ((newest + 1 + i) % historyLength)])
                g.fillRect ({ p.x + step * ((float) i - 0.5f), p.y, step + 0.5f, p.h });
    }
    g.setColour (live ? theme.text.withAlpha (0.8f) : theme.label.withAlpha (0.5f));
    g.fillPath (levelLine);
    // the threshold, dashed
    const float ty = p.y + p.h * (topDb - std::clamp (threshold, bottomDb, topDb)) / (topDb - bottomDb);
    g.setColour (live ? theme.curve : theme.curve.withAlpha (0.35f));
    for (float x = p.x; x < p.right(); x += 5.0f) g.drawLine ({ x, ty }, { std::min (x + 3.0f, p.right()), ty }, 1.0f);
    // OPEN / CLOSED
    if (live)
    {
        const bool closed = (int) shut.size() == historyLength && shut[(size_t) newest];
        const auto c = closed ? theme.reduction : theme.level;
        g.setColour (c);
        g.fillRoundedRect ({ p.right() - 9, p.y + 3, 6, 6 }, 3);
        g.setFont (theme.font (7.5f, true));
        g.drawText (closed ? "CLOSED" : "OPEN", { p.right() - 70, p.y + 1, 58, 10 }, ui::Justification::Right);
    }
    g.setColour (theme.frame);
    g.drawRoundedRect (b, 4.0f, 1.0f);
}

// ------------------------------------------------------------------------------------------------ CorrelationView
CorrelationView::CorrelationView (Theme t) : theme (std::move (t)) {}

void CorrelationView::setValue (float correlation, bool isStereo)
{
    const float v = std::round (std::clamp (correlation, -1.0f, 1.0f) * 50.0f) / 50.0f;
    if (v == value && isStereo == stereo) return;
    value = v; stereo = isStereo;
    repaint();
}

void CorrelationView::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    g.setColour (theme.text);
    g.setFont (theme.font (9.0f, true));
    g.drawText (caption, { 0, 0, b.w, 12 }, ui::Justification::Centred);
    const ui::Rect bar { 2, 16, b.w - 4, 10 };
    g.setColour (theme.background);
    g.fillRoundedRect (bar, 3);
    g.setColour (theme.gridStrong);
    g.drawLine ({ bar.center().x, bar.y - 2 }, { bar.center().x, bar.bottom() + 2 }, 1);
    // green to the right (mono-safe), red to the left (cancels in mono)
    const float w = bar.w * 0.5f * std::abs (value);
    g.setColour ((value >= 0 ? theme.level : theme.clip).withAlpha (stereo ? 1.0f : 0.3f));
    if (w > 0.5f) g.fillRoundedRect ({ value >= 0 ? bar.center().x : bar.center().x - w, bar.y + 1, w, bar.h - 2 }, 2);
    g.setColour (theme.label);
    g.setFont (theme.font (7.5f));
    g.drawText ("-1", { 0, 28, 20, 10 }, ui::Justification::Left);
    g.drawText ("0", { bar.center().x - 6, 28, 12, 10 }, ui::Justification::Centred);
    g.drawText ("+1", { b.w - 20, 28, 20, 10 }, ui::Justification::Right);
}
} // namespace meterviews
