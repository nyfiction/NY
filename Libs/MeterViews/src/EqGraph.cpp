#include "MeterViews/EqGraph.h"
#include <algorithm>
#include <cmath>

namespace meterviews
{
namespace ui = eacp::UI;
namespace gw = eacp::GPUWidgets;

namespace
{
gw::Path strokePath() { gw::Path p; p.setFlatness (0.02f); return p; }
constexpr float labelRight = 24.0f, labelBottom = 13.0f, inset = 3.0f, insetTop = 8.0f;
}

EqGraph::EqGraph (Theme t) : theme (std::move (t)) { setInterceptsMouseClicks (true); }

ui::Rect EqGraph::plotArea() const
{
    const auto b = getLocalBounds();
    return { inset, insetTop, b.w - inset - labelRight, b.h - insetTop - labelBottom };
}

void EqGraph::resized()
{
    responseChanged();
    hasSpectrum = false;
    beforeFill.clear();
    afterLine.clear();
}

void EqGraph::responseChanged()
{
    const auto r = plotArea();
    if (r.w <= 4 || r.h <= 4) return;
    const int steps = std::max (2, (int) (r.w / 2.0f));
    auto y = [&] (float db) { return std::clamp (eqScale.toY (db, r.y, r.h), r.y - 2.0f, r.bottom() + 2.0f); };
    if (totalDb)
    {
        auto line = strokePath(), fill = strokePath();
        const float zero = eqScale.toY (0.0f, r.y, r.h);
        fill.moveTo ({ r.x, zero });
        for (int i = 0; i <= steps; ++i)
        {
            const float x = r.x + r.w * (float) i / (float) steps;
            const ui::Point p { x, y (totalDb (frequency.toHz (x, r.x, r.w))) };
            if (i == 0) line.moveTo (p); else line.lineTo (p);
            fill.lineTo (p);
        }
        fill.lineTo ({ r.right(), zero });
        fill.close();
        totalLine.setStroke (line, { .width = 2.0f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
        totalFill.setPath (fill);
    }
    while (bandLines.size() < bandDb.size()) bandLines.push_back (std::make_unique<ui::PathShape> (*this));
    for (size_t b = 0; b < bandDb.size(); ++b)
    {
        if (! bandDb[b] || (b < handles.size() && ! handles[b].active)) { bandLines[b]->clear(); continue; }
        auto line = strokePath();
        for (int i = 0; i <= steps; ++i)
        {
            const float x = r.x + r.w * (float) i / (float) steps;
            const ui::Point p { x, y (bandDb[b] (frequency.toHz (x, r.x, r.w))) };
            if (i == 0) line.moveTo (p); else line.lineTo (p);
        }
        bandLines[b]->setStroke (line, { .width = 1.0f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    }
    repaint();
}

void EqGraph::setHandles (std::vector<Handle> h)
{
    handles = std::move (h);
    repaint();
}

void EqGraph::clearSpectrum()
{
    hasSpectrum = false;
    beforeFill.clear();
    afterLine.clear();
    repaint();
}

void EqGraph::setSpectrum (const std::vector<float>& freqs, const std::vector<float>& before, const std::vector<float>& after)
{
    const auto r = plotArea();
    if (r.w <= 4 || freqs.size() < 2) return;
    auto y = [&] (float db) { return std::clamp (spectrumScale.toY (db, r.y, r.h), r.y, r.bottom()); };
    if (before.size() == freqs.size())
    {
        auto fill = strokePath();
        fill.moveTo ({ frequency.toX (freqs.front(), r.x, r.w), r.bottom() });
        for (size_t i = 0; i < freqs.size(); ++i) fill.lineTo ({ frequency.toX (freqs[i], r.x, r.w), y (before[i]) });
        fill.lineTo ({ frequency.toX (freqs.back(), r.x, r.w), r.bottom() });
        fill.close();
        beforeFill.setPath (fill);
    }
    if (after.size() == freqs.size())
    {
        auto line = strokePath();
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const ui::Point p { frequency.toX (freqs[i], r.x, r.w), y (after[i]) };
            if (i == 0) line.moveTo (p); else line.lineTo (p);
        }
        afterLine.setStroke (line, { .width = 1.2f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    }
    hasSpectrum = true;
    repaint();
}

void EqGraph::clearHint()
{
    if (! hasHint) return;
    hasHint = false;
    hintLine.clear();
    repaint();
}

void EqGraph::setHint (float lowHz, float highHz, const std::vector<float>& freqs, const std::vector<float>& db)
{
    const auto r = plotArea();
    if (r.w <= 4 || freqs.size() < 2 || db.size() != freqs.size()) { clearHint(); return; }
    // the line in dashes (5 on, 4 off, measured along it)
    auto line = strokePath();
    constexpr float on = 5.0f, period = 9.0f;
    float walked = 0.0f;
    ui::Point last {};
    for (size_t i = 0; i < freqs.size(); ++i)
    {
        const ui::Point p { frequency.toX (freqs[i], r.x, r.w), std::clamp (spectrumScale.toY (db[i], r.y, r.h), r.y, r.bottom()) };
        if (i > 0)
        {
            const float len = std::hypot (p.x - last.x, p.y - last.y);
            for (float t = 0.0f; t < len;)
            {
                const float phase = std::fmod (walked + t, period);
                const float step = std::min (len - t, phase < on ? on - phase : period - phase);
                if (phase < on)
                {
                    const float a = t / len, b = (t + step) / len;
                    line.moveTo ({ last.x + (p.x - last.x) * a, last.y + (p.y - last.y) * a });
                    line.lineTo ({ last.x + (p.x - last.x) * b, last.y + (p.y - last.y) * b });
                }
                t += std::max (step, 0.01f);
            }
            walked += len;
        }
        last = p;
    }
    hintLine.setStroke (line, { .width = 1.6f, .cap = gw::LineCap::Butt, .join = gw::LineJoin::Round });
    hintLowHz = lowHz;
    hintHighHz = highHz;
    hasHint = true;
    repaint();
}

ui::Point EqGraph::handlePoint (const Handle& h) const
{
    const auto r = plotArea();
    const float db = h.gainFixed ? 0.0f : std::clamp (h.db, eqScale.bottomDb, eqScale.topDb);
    return { frequency.toX (std::clamp (h.hz, frequency.lowHz, frequency.highHz), r.x, r.w), eqScale.toY (db, r.y, r.h) };
}

int EqGraph::handleAt (ui::Point p) const
{
    int best = -1;
    float bestDist = 11.0f;   // pixels
    for (int i = 0; i < (int) handles.size(); ++i)
    {
        const auto c = handlePoint (handles[(size_t) i]);
        const float d = std::hypot (c.x - p.x, c.y - p.y);
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

void EqGraph::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const auto r = plotArea();
    g.setColour (theme.background);
    g.fillRoundedRect (b, 4.0f);

    // grid: decades strong, the rest faint; dB lines every 6
    g.setFont (theme.font());
    for (float decade : { 10.0f, 100.0f, 1000.0f, 10000.0f })
        for (int m = 1; m <= 9; ++m)
        {
            const float hz = decade * (float) m;
            if (hz < frequency.lowHz || hz > frequency.highHz) continue;
            const float x = frequency.toX (hz, r.x, r.w);
            g.setColour (m == 1 ? theme.gridStrong : theme.grid);
            g.drawLine ({ x, r.y }, { x, r.bottom() }, 1.0f);
            if (m == 1 || m == 2 || m == 5)
            {
                g.setColour (theme.label);
                g.drawText (frequencyLabel (hz), { x - 15.0f, r.bottom() + 1.0f, 30.0f, 11.0f }, ui::Justification::Centred);
            }
        }
    if (spectrumLabels)
        for (float db = spectrumScale.topDb - 24.0f; db > spectrumScale.bottomDb + 0.01f; db -= 24.0f)
        {
            const float yy = spectrumScale.toY (db, r.y, r.h);
            g.setColour (theme.grid);
            g.drawLine ({ r.x, yy }, { r.right(), yy }, 1.0f);
            g.setColour (theme.label);
            g.drawText (dbLabel (db, false), { r.right() + 2.0f, yy - 6.0f, labelRight - 3.0f, 12.0f }, ui::Justification::Left);
        }
    else
    for (float db = eqScale.bottomDb; db <= eqScale.topDb + 0.01f; db += 6.0f)
    {
        const float yy = eqScale.toY (db, r.y, r.h);
        g.setColour (db == 0.0f ? theme.gridStrong : theme.grid);
        g.drawLine ({ r.x, yy }, { r.right(), yy }, db == 0.0f ? 1.2f : 1.0f);
        g.setColour (theme.label);
        g.drawText (dbLabel (db, true), { r.right() + 2.0f, yy - 6.0f, labelRight - 3.0f, 12.0f }, ui::Justification::Left);
    }

    // the spectrum: before (a dim fill), after (a line)
    g.saveState();
    g.reduceClipRegion (r);
    if (hasSpectrum)
    {
        g.setColour (theme.spectrumBefore);
        g.fillPath (beforeFill);
        g.setColour (theme.spectrumAfter);
        g.fillPath (afterLine);
    }
    if (hasHint)   // (1.6.0) the band, then the dashed line
    {
        if (hintLowHz < hintHighHz)
        {
            const float x0 = frequency.toX (std::max (hintLowHz, frequency.lowHz), r.x, r.w);
            const float x1 = frequency.toX (std::min (hintHighHz, frequency.highHz), r.x, r.w);
            g.setColour (hintColour.withAlpha (0.10f));
            g.fillRect ({ x0, r.y, x1 - x0, r.h });
            g.setColour (hintColour.withAlpha (0.45f));
            for (float x : { x0, x1 })
                for (float y = r.y; y < r.bottom(); y += 5.0f) g.drawLine ({ x, y }, { x, std::min (y + 2.0f, r.bottom()) }, 1.0f);
        }
        g.setColour (hintColour);
        g.fillPath (hintLine);
    }
    // the bands' own curves, then the whole response over a soft fill
    for (size_t i = 0; i < bandLines.size(); ++i)
    {
        const auto colour = i < handles.size() ? handles[i].colour : theme.bands[i % theme.bands.size()];
        g.setColour (colour.withAlpha (0.55f));
        g.fillPath (*bandLines[i]);
    }
    g.setColour (theme.curve.withAlpha (0.13f));
    g.fillPath (totalFill);
    g.setColour (theme.curve);
    g.fillPath (totalLine);
    g.restoreState();

    // handles
    for (size_t i = 0; i < handles.size(); ++i)
    {
        const auto& h = handles[i];
        const auto c = handlePoint (h);
        const float rad = (int) i == dragging ? 7.0f : 6.0f;
        g.setColour (ui::Color::black (0.6f));
        g.fillRoundedRect ({ c.x - rad - 1, c.y - rad - 1, 2 * rad + 2, 2 * rad + 2 }, rad + 1);
        g.setColour (h.active ? h.colour : h.colour.withAlpha (0.25f));
        g.fillRoundedRect ({ c.x - rad, c.y - rad, 2 * rad, 2 * rad }, rad);
        g.setColour (h.active ? ui::Color::black (0.85f) : h.colour);
        g.setFont (theme.font (7.5f, true));
        g.drawText (h.label, { c.x - rad, c.y - rad, 2 * rad, 2 * rad }, ui::Justification::Centred);
    }
    g.setColour (theme.frame);
    g.drawRoundedRect (b, 4.0f, 1.0f);
}

void EqGraph::mouseDown (const ui::MouseEvent& e)
{
    dragging = handleAt (e.position);
    if (dragging < 0) return;
    dragStart = e.position;
    startHz = handles[(size_t) dragging].hz;
    startDb = handles[(size_t) dragging].db;
    if (onHandleBegin) onHandleBegin (dragging);
    repaint();
}

void EqGraph::mouseDrag (const ui::MouseEvent& e)
{
    if (dragging < 0) return;
    const auto r = plotArea();
    const float fine = e.modifiers.shift ? 0.25f : 1.0f;   // Shift: finer moves
    const float x = frequency.toX (startHz, r.x, r.w) + (e.position.x - dragStart.x) * fine;
    const float y = eqScale.toY (startDb, r.y, r.h) + (e.position.y - dragStart.y) * fine;
    auto& h = handles[(size_t) dragging];
    h.hz = frequency.toHz (x, r.x, r.w);
    if (! h.gainFixed) h.db = std::clamp (eqScale.toDb (y, r.y, r.h), eqScale.bottomDb, eqScale.topDb);
    if (onHandleDrag) onHandleDrag (dragging, h.hz, h.db);
    repaint();
}

void EqGraph::mouseUp (const ui::MouseEvent&)
{
    if (dragging >= 0 && onHandleEnd) onHandleEnd (dragging);
    dragging = -1;
    repaint();
}

void EqGraph::mouseDoubleClick (const ui::MouseEvent& e)
{
    const int h = handleAt (e.position);
    if (h >= 0 && onHandleReset) onHandleReset (h);
}

bool EqGraph::mouseWheelMove (const ui::MouseEvent& e)
{
    const int h = handleAt (e.position);
    if (h < 0 || ! onHandleWheel) return false;
    onHandleWheel (h, e.wheelDelta.y > 0 ? 1.0f : -1.0f);
    return true;
}
} // namespace meterviews
