#include "MeterViews/DynamicsGraph.h"
#include "MeterViews/Scale.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace meterviews
{
namespace ui = eacp::UI;
namespace gw = eacp::GPUWidgets;

namespace
{
gw::Path strokePath() { gw::Path p; p.setFlatness (0.02f); return p; }
constexpr float inset = 3.0f, gapW = 6.0f, labelW = 18.0f;
}

DynamicsGraph::DynamicsGraph (Theme t) : theme (std::move (t)) { history.assign ((size_t) historyLength, 0.0f); }

ui::Rect DynamicsGraph::curveArea() const
{
    const auto b = getLocalBounds();
    const float side = std::min (b.h - 2 * inset, b.w - 2 * inset);
    if (minHistoryWidth > 0.0f)   // the history's room first; the curve as wide as is left, up to square
    {
        const float w = std::min (side, b.w - inset - labelW - gapW - minHistoryWidth - inset);
        if (w >= 40.0f && w < side) return { inset, inset, w, b.h - 2 * inset };
    }
    return { inset, inset, side, side };
}

ui::Rect DynamicsGraph::historyArea() const
{
    const auto b = getLocalBounds();
    const auto c = curveArea();
    const float x = c.right() + gapW;
    const float w = b.w - inset - labelW - x;
    return w < 20.0f ? ui::Rect { 0, 0, 0, 0 } : ui::Rect { x, inset, w, c.h };
}

void DynamicsGraph::resized()
{
    curveChanged();
    rebuildHistory();
}

void DynamicsGraph::curveChanged()
{
    const auto r = curveArea();
    if (r.w <= 4) return;
    auto toX = [&] (float db) { return r.x + r.w * (db - lowDb) / -lowDb; };
    auto toY = [&] (float db) { return r.bottom() - r.h * (std::clamp (db, lowDb, 0.0f) - lowDb) / -lowDb; };
    auto unity = strokePath();
    unity.moveTo ({ toX (lowDb), toY (lowDb) });
    unity.lineTo ({ toX (0), toY (0) });
    unityLine.setStroke (unity, { .width = 1.0f });
    if (curveDb)
    {
        auto line = strokePath();
        const int steps = std::max (2, (int) (r.w / 2.0f));
        for (int i = 0; i <= steps; ++i)
        {
            const float in = lowDb + -lowDb * (float) i / (float) steps;
            const ui::Point p { toX (in), toY (curveDb (in)) };
            if (i == 0) line.moveTo (p); else line.lineTo (p);
        }
        curveLine.setStroke (line, { .width = 2.0f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    }
    repaint();
}

void DynamicsGraph::setThreshold (float db, bool shown)
{
    if (db == threshold && shown == thresholdShown) return;
    threshold = db;
    thresholdShown = shown;
    repaint();
}

void DynamicsGraph::setLive (float inputDb, float outputDb, bool active)
{
    if (inputDb == liveIn && outputDb == liveOut && active == live) return;
    liveIn = inputDb;
    liveOut = outputDb;
    live = active;
    repaint();
}

void DynamicsGraph::pushReduction (float reductionDb)
{
    if ((int) history.size() != historyLength) { history.assign ((size_t) historyLength, 0.0f); newest = 0; }
    newest = (newest + 1) % historyLength;
    history[(size_t) newest] = std::max (0.0f, reductionDb);
    rebuildHistory();
}

void DynamicsGraph::clearHistory()
{
    std::fill (history.begin(), history.end(), 0.0f);
    rebuildHistory();
}

void DynamicsGraph::rebuildHistory()
{
    const auto r = historyArea();
    if (r.w <= 0 || history.empty()) { historyFill.clear(); return; }
    bool any = false;
    for (float v : history) any = any || v > 0.01f;
    if (! any) { historyFill.clear(); repaint(); return; }
    auto fill = strokePath();
    const int n = historyLength;
    fill.moveTo ({ r.x, r.y });
    for (int i = 0; i < n; ++i)   // oldest on the left
    {
        const float v = history[(size_t) ((newest + 1 + i) % n)];
        const float x = r.x + r.w * (float) i / (float) (n - 1);
        fill.lineTo ({ x, r.y + r.h * std::min (1.0f, v / reductionRangeDb) });
    }
    fill.lineTo ({ r.right(), r.y });
    fill.close();
    historyFill.setPath (fill);
    repaint();
}

void DynamicsGraph::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const auto c = curveArea();
    g.setColour (theme.background);
    g.fillRoundedRect (b, 4.0f);
    auto toX = [&] (float db) { return c.x + c.w * (db - lowDb) / -lowDb; };
    auto toY = [&] (float db) { return c.bottom() - c.h * (std::clamp (db, lowDb, 0.0f) - lowDb) / -lowDb; };

    // the curve's grid: every 12 dB
    g.setFont (theme.font (7.5f));
    for (float db = lowDb; db <= 0.01f; db += 12.0f)
    {
        g.setColour (theme.grid);
        g.drawLine ({ toX (db), c.y }, { toX (db), c.bottom() }, 1.0f);
        g.drawLine ({ c.x, toY (db) }, { c.right(), toY (db) }, 1.0f);
    }
    g.setColour (theme.gridStrong);
    g.fillPath (unityLine);
    if (thresholdShown && threshold > lowDb)
    {
        g.setColour (theme.curve.withAlpha (0.35f));
        g.drawLine ({ toX (threshold), c.y }, { toX (threshold), c.bottom() }, 1.0f);
    }
    g.setColour (live ? theme.curve : theme.curve.withAlpha (0.4f));
    g.fillPath (curveLine);
    if (! title.empty())
    {
        g.setColour (theme.label);
        g.drawText (title, { c.x + 4, c.y + 2, c.w - 8, 10 }, ui::Justification::Left);
    }
    // the dot: where the sound is now
    if (live && liveIn > lowDb)
    {
        const ui::Point p { toX (std::min (liveIn, 0.0f)), toY (liveOut) };
        g.setColour (ui::Color::black (0.6f));
        g.fillRoundedRect ({ p.x - 5, p.y - 5, 10, 10 }, 5);
        g.setColour (theme.text);
        g.fillRoundedRect ({ p.x - 4, p.y - 4, 8, 8 }, 4);
    }
    g.setColour (theme.frame);
    g.drawRect (c, 1.0f);

    // the history of gain reduction, with its scale
    const auto h = historyArea();
    if (h.w > 0)
    {
        for (float db = 0.0f; db <= reductionRangeDb + 0.01f; db += 6.0f)
        {
            const float y = h.y + h.h * db / reductionRangeDb;
            g.setColour (theme.grid);
            g.drawLine ({ h.x, y }, { h.right(), y }, 1.0f);
            g.setColour (theme.label);
            g.drawText (db == 0.0f ? "0" : "-" + std::to_string ((int) db), { h.right() + 2, y - 6, labelW - 2, 12 }, ui::Justification::Left);
        }
        g.setColour (theme.reduction.withAlpha (live ? 0.85f : 0.35f));
        g.fillPath (historyFill);
        const float now = history.empty() ? 0.0f : history[(size_t) newest];
        char buf[24];
        std::snprintf (buf, sizeof (buf), now > 0.05f ? "-%.1f dB" : "0.0 dB", (double) now);
        g.setColour (theme.text);
        g.setFont (theme.font (8.5f, true));
        g.drawText (buf, { h.x, h.bottom() - 13, h.w - 3, 12 }, ui::Justification::Right);
        g.setColour (theme.frame);
        g.drawRect (h, 1.0f);
    }
}
} // namespace meterviews
