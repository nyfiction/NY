#include "Overview.h"
#include "Theme.h"
#include <algorithm>

namespace wuv
{
Overview::Overview (DocView& o) : owner (o)
{
    // the whole-file overview (no accessibility title: the kit has none)
    setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
}

double Overview::xToSample (float x) const
{
    return (double) x / std::max (1.f, getWidth()) * (double) owner.document().numSamples();
}

void Overview::paint (ui::Painter& g)
{
    auto r = getLocalBox();
    g.setColour (colours::field);
    g.fillRoundedRect (r, 5.0f);
    auto& doc = owner.document();
    const auto& audio = doc.audio();
    const int64 n = doc.numSamples();
    const int w = (int) getWidth();   // whole pixel columns
    const float h = getHeight();
    if (n > 0 && w > 0)
    {
        const double perPx = (double) n / w;
        // selection
        for (const auto& r : doc.selectedRanges())   // (several with Cmd-drag)
        {
            const float x0 = (float) (r.start / perPx), x1 = (float) (r.end / perPx);
            g.setColour (colours::accentLight.withAlpha (0.12f));
            g.fillRect (x0, 0.0f, std::max (1.0f, x1 - x0), h);
        }
        g.setColour (colours::accent.withAlpha (0.75f));   // 1.1.0: the waveform's teal, a little dimmer
        const float mid = h * 0.5f, half = h * 0.5f - 2.0f;
        for (int x = 0; x < w; ++x)
        {
            const auto s0 = (int64) (x * perPx), s1 = std::max (s0 + 1, (int64) ((x + 1) * perPx));
            float lo = 0.0f, hi = 0.0f;
            for (int c = 0; c < doc.numChannels(); ++c)
            {
                const auto m = owner.peaks().get (audio, c, s0, s1);
                lo = std::min (lo, m.min);
                hi = std::max (hi, m.max);
            }
            const float top = mid - std::clamp (hi, 0.0f, 1.0f) * half, bottom = mid - std::clamp (lo, -1.0f, 0.0f) * half;
            g.fillRect ((float) x, top, 1.0f, std::max (1.0f, bottom - top));
        }
        // markers (thin purple ticks) and regions (a purple band along the bottom)
        for (const auto& m : doc.markers())
        {
            const float mx = (float) (m.position / perPx);
            g.setColour (colours::marker.withAlpha (0.9f));
            g.fillRect (mx, 0.0f, 1.0f, h);
            if (m.isRegion())
            {
                g.setColour (colours::marker.withAlpha (0.45f));
                g.fillRect (mx, h - 4.0f, std::max (1.0f, (float) (m.length / perPx)), 3.0f);
            }
        }
        // the part shown
        const float vx = (float) (owner.viewStart() / perPx);
        const float vw = std::max (3.0f, (float) (owner.samplesPerPixel() * owner.waveWidth() / perPx));
        g.setColour (colours::accentLight.withAlpha (0.12f));
        g.fillRect (vx, 0.0f, vw, h);
        g.setColour (colours::accentLight);
        g.drawRect (ui::Box (vx, 0.5f, vw, h - 1.0f), 1.0f);
        // playhead
        const float px = (float) (owner.playhead() / perPx);
        g.setColour (colours::amber);
        g.fillRect (px, 0.0f, 1.5f, h);
    }
    g.setColour (colours::line);
    g.drawRoundedRect (r.reduced (0.5f), 5.0f, 1.0f);
}

void Overview::mouseDown (const ui::Mouse& e)
{
    const double s = xToSample (e.position.x);
    const double visible = owner.samplesPerPixel() * owner.waveWidth();
    grabOffset = (s >= owner.viewStart() && s <= owner.viewStart() + visible) ? s - owner.viewStart() : visible / 2.0;
    owner.setView (s - grabOffset, owner.samplesPerPixel());
}

void Overview::mouseDrag (const ui::Mouse& e)
{
    owner.setView (xToSample (e.position.x) - grabOffset, owner.samplesPerPixel());
}
} // namespace wuv
