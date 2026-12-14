#include "MeterViews/Meters.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace meterviews
{
namespace ui = eacp::UI;

namespace
{
constexpr float captionH = 12.0f, scaleW = 18.0f;
}

LevelMeter::LevelMeter (Theme t) : theme (std::move (t)) {}

void LevelMeter::setLevels (float levelDb, float heldDb, bool clipped)
{
    if (levelDb == level && heldDb == held && clipped == clip) return;
    level = levelDb;
    held = heldDb;
    clip = clipped;
    repaint();
}

void LevelMeter::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const float left = showScale ? scaleW : 0.0f;
    const float top = 7.0f, bottom = b.h - (caption.empty() ? 2.0f : captionH + 2.0f);
    const ui::Rect bar { left, top, b.w - left, bottom - top };
    auto toY = [&] (float db) { return bar.y + bar.h * (topDb - std::clamp (db, bottomDb, topDb)) / (topDb - bottomDb); };

    g.setColour (theme.background);
    g.fillRoundedRect (bar, 2.0f);
    // the body: green up to -12, yellow to 0, red above
    if (level > bottomDb)
    {
        const float y = toY (level), yYellow = toY (-12.0f), yRed = toY (0.0f);
        g.setColour (theme.level);
        g.fillRect ({ bar.x + 1, std::max (y, yYellow), bar.w - 2, bar.bottom() - std::max (y, yYellow) });
        if (y < yYellow) { g.setColour (theme.levelHot); g.fillRect ({ bar.x + 1, std::max (y, yRed), bar.w - 2, yYellow - std::max (y, yRed) }); }
        if (y < yRed) { g.setColour (theme.clip); g.fillRect ({ bar.x + 1, y, bar.w - 2, yRed - y }); }
    }
    if (held > bottomDb)
    {
        g.setColour (held > 0.0f ? theme.clip : theme.text);
        g.drawLine ({ bar.x + 1, toY (held) }, { bar.right() - 1, toY (held) }, 1.5f);
    }
    // the clip light above the bar
    g.setColour (clip ? theme.clip : theme.grid);
    g.fillRoundedRect ({ bar.x, 0, bar.w, 5 }, 1.5f);
    if (showScale)
    {
        g.setFont (theme.font (7.0f));
        g.setColour (theme.label);
        for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f, -60.0f })
            if (db <= topDb && db >= bottomDb)
                g.drawText (db > 0 ? "+" + std::to_string ((int) db) : std::to_string ((int) db), { 0, toY (db) - 5, scaleW - 2, 10 }, ui::Justification::Right);
    }
    g.setColour (theme.frame);
    g.drawRoundedRect (bar, 2.0f, 1.0f);
    if (! caption.empty())
    {
        g.setColour (theme.label);
        g.setFont (theme.font (7.5f, true));
        // centred under the bar, but kept inside the meter ("OUT" is wider than a thin bar)
        const float w = std::max (bar.w + 12.0f, g.measureText (caption) + 4.0f);
        // (1.3.0: a meter narrower than the box centres it on the bar: clamped, "R" under a 12 px bar drew half cut off)
        const float x = w > b.w ? bar.center().x - w * 0.5f : std::clamp (bar.center().x - w * 0.5f, 0.0f, b.w - w);
        g.drawText (caption, { x, b.h - captionH, w, captionH }, ui::Justification::Centred);
    }
}

GainReductionMeter::GainReductionMeter (Theme t) : theme (std::move (t)) {}

void GainReductionMeter::setReduction (float reductionDb, float heldDb, bool isActive)
{
    if (reductionDb == reduction && heldDb == held && isActive == active) return;
    reduction = reductionDb;
    held = heldDb;
    active = isActive;
    repaint();
}

void GainReductionMeter::setSecond (float reductionDb, float heldDb, bool shown)
{
    if (reductionDb == second && heldDb == secondHeld && shown == secondShown) return;
    second = reductionDb;
    secondHeld = heldDb;
    secondShown = shown;
    repaint();
}

void GainReductionMeter::paint (ui::Graphics& g)
{
    // below the bar: the number (12 high, from 1 under it), then the caption (14 high, from 16 under it): a panel
    // lines them up with its label and value lines
    const auto b = getLocalBounds();
    const float bottom = b.h - (caption.empty() ? 14.0f : 30.0f);
    const ui::Rect bar { 0, 0, b.w, bottom };
    g.setColour (theme.background);
    g.fillRoundedRect (bar, 2.0f);
    auto toY = [&] (float db) { return bar.y + bar.h * std::clamp (db, 0.0f, rangeDb) / rangeDb; };
    const bool split = secondShown && sideBySide, stacked = secondShown && ! sideBySide;
    const float half = std::floor ((bar.w - 2) * 0.5f);
    // the first's column: all of the bar, or its left half; stacked: under the second's reading
    const float x1 = bar.x + 1, w1 = split ? half - 0.5f : bar.w - 2, top1 = stacked ? second : 0.0f;
    if (reduction > 0.01f)
    {
        g.setColour (theme.reduction.withAlpha (active ? 1.0f : 0.35f));
        g.fillRect ({ x1, toY (top1) + (stacked ? 0.0f : 1.0f), w1, toY (top1 + reduction) - toY (top1) - (stacked ? 0.0f : 1.0f) });
    }
    if (secondShown && second > 0.01f)
    {
        g.setColour (secondColour);
        const float x2 = split ? bar.x + 1 + half + 0.5f : x1, w2 = split ? bar.w - 2 - half - 0.5f : w1;
        g.fillRect ({ x2, bar.y + 1, w2, toY (second) - bar.y - 1 });
    }
    const float shownHeld = stacked ? held + secondHeld : held;
    if (shownHeld > 0.05f)
    {
        g.setColour (theme.text);
        g.drawLine ({ bar.x + 1, toY (shownHeld) }, { split ? x1 + w1 : bar.right() - 1, toY (shownHeld) }, 1.5f);
    }
    if (split && secondHeld > 0.05f)
    {
        g.setColour (theme.text);
        g.drawLine ({ bar.x + 1 + half + 0.5f, toY (secondHeld) }, { bar.right() - 1, toY (secondHeld) }, 1.5f);
    }
    if (split) { g.setColour (theme.frame); g.drawLine ({ bar.x + 1 + half, bar.y + 1 }, { bar.x + 1 + half, bar.bottom() - 1 }, 1.0f); }
    g.setColour (theme.grid);
    for (float db = 6.0f; db < rangeDb; db += 6.0f) g.drawLine ({ bar.x, toY (db) }, { bar.x + 3, toY (db) }, 1.0f);
    g.setColour (theme.frame);
    g.drawRoundedRect (bar, 2.0f, 1.0f);
    char buf[16];
    std::snprintf (buf, sizeof (buf), shownHeld > 0.05f ? "-%.1f" : "0.0", (double) shownHeld);
    g.setColour (theme.text);
    g.setFont (theme.font (8.0f, true));
    g.drawText (buf, { -6, bottom + 1, b.w + 12, 12 }, ui::Justification::Centred);
    if (split)
    {
        std::snprintf (buf, sizeof (buf), secondHeld > 0.05f ? "-%.1f" : "0.0", (double) secondHeld);
        g.setColour (secondColour);
        g.setFont (theme.font (8.0f, true));
        g.drawText (buf, { -6, bottom + 16, b.w + 12, 14 }, ui::Justification::Centred);
    }
    else if (! caption.empty())
    {
        g.setColour (theme.label);
        g.setFont (theme.font (7.5f, true));
        // (1.5.0) smaller in a narrow meter, so it isn't cut at the meter's edges
        for (float size = 7.0f; size >= 5.5f && g.measureText (caption) > b.w + 1.0f; size -= 0.5f) g.setFont (theme.font (size, true));
        g.drawText (caption, { -6, bottom + 16, b.w + 12, 14 }, ui::Justification::Centred);
    }
}
} // namespace meterviews
