#include "DocTabs.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
// A rectangle with only its top corners rounded (a tab)
ui::PathBuilder topRoundedRect (const ui::Box& r, float radius)
{
    const float c = std::min (radius, std::min (r.w, r.h) * 0.5f);
    ui::PathBuilder p;
    p.moveTo ({ r.x, r.getBottom() });
    p.lineTo ({ r.x, r.y + c });
    p.quadTo (r.x, r.y, r.x + c, r.y);
    p.lineTo ({ r.getRight() - c, r.y });
    p.quadTo (r.getRight(), r.y, r.getRight(), r.y + c);
    p.lineTo ({ r.getRight(), r.getBottom() });
    p.close();
    return p;
}
}
}

namespace wuv
{
void DocTabs::setTabs (std::vector<Tab> t, int a)
{
    tabs = std::move (t);
    active = a;
    repaint();
}

std::vector<DocTabs::Geometry> DocTabs::layout() const
{
    std::vector<Geometry> out;
    const auto font = uiFont (12.5f, true);
    const int height = (int) getHeight();
    int x = 10;
    const int available = (int) getWidth() - 60;
    auto titleWidth = [&font] (const std::string& t) { return (int) std::lround (ui::textWidth (t, font)); };
    int natural = 0;
    for (const auto& t : tabs) natural += titleWidth (t.title) + 56;
    const float squeeze = natural > available && natural > 0 ? (float) available / (float) natural : 1.0f;
    for (const auto& t : tabs)
    {
        const int w = std::max (90, (int) ((float) (titleWidth (t.title) + 56) * squeeze));
        Geometry g;
        g.tab = { (float) x, 6, (float) w, (float) (height - 6) };
        g.close = { (float) (x + w - 24), (float) (6 + (height - 6) / 2 - 8), 16, 16 };
        out.push_back (g);
        x += w + 2;
    }
    return out;
}

ui::Box DocTabs::addButton() const
{
    const auto l = layout();
    const float x = l.empty() ? 10.0f : l.back().tab.getRight() + 4.0f;
    return { x, (float) (6 + ((int) getHeight() - 6) / 2 - 14), 28, 28 };
}

void DocTabs::paint (ui::Painter& g)
{
    ui::paintFrameMetal (g, getLocalBox(), { 300, 900 });
    const auto l = layout();
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        const auto& t = tabs[i];
        auto r = l[i].tab;
        const bool on = (int) i == active;
        // (1.3.0: every tab has a plain background, so no name lies on the metal)
        g.setColour (on ? colours::window : (int) i == hover ? ui::argb (0xff1d2025) : colours::chrome);
        g.fillPath (topRoundedRect (r.withHeight (r.getHeight() + 8.0f), 8.0f));
        auto text = r.reduced (14, 0).withTrimmedRight (20);
        if (t.dirty)
        {
            g.setColour (colours::amber);
            g.fillEllipse ({ text.getX(), text.getCentreY() - 3.0f, 6.0f, 6.0f });
            text.removeFromLeft (12);
        }
        g.setColour (on ? ui::argb (0xfff1f3f5) : colours::muted);
        g.setFont (uiFont (12.5f, true));
        g.drawText (t.title, text, ui::Align::left, true);
        g.setColour ((int) i == hover || on ? colours::muted : colours::faint);
        const auto c = l[i].close.reduced (4.0f);
        g.drawLine (c.getX(), c.getY(), c.getRight(), c.getBottom(), 1.4f);
        g.drawLine (c.getRight(), c.getY(), c.getX(), c.getBottom(), 1.4f);
    }
    auto add = addButton();
    g.setColour (colours::muted);
    g.drawLine (add.getCentreX() - 6, add.getCentreY(), add.getCentreX() + 6, add.getCentreY(), 1.6f);
    g.drawLine (add.getCentreX(), add.getCentreY() - 6, add.getCentreX(), add.getCentreY() + 6, 1.6f);
    if (tabs.empty())
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (12.5f));
        g.drawText ("Open a file (Cmd-O) or drop one here", add.withWidth (300).translated (36, 0), ui::Align::left);
    }
}

void DocTabs::mouseDown (const ui::Mouse& e)
{
    const auto p = e.position;
    if (addButton().contains (p)) { if (onAdd) onAdd(); return; }
    const auto l = layout();
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (l[i].close.expanded (3).contains (p)) { if (onClose) onClose ((int) i); return; }
        if (l[i].tab.contains (p)) { if (onSelect) onSelect ((int) i); return; }
    }
}

void DocTabs::mouseMove (const ui::Mouse& e)
{
    const auto l = layout();
    int h = -1;
    for (size_t i = 0; i < l.size(); ++i) if (l[i].tab.contains (e.position)) h = (int) i;
    setTooltip (h >= 0 ? tabs[(size_t) h].tooltip : std::string());
    if (h != hover) { hover = h; repaint(); }
}

void DocTabs::mouseExit (const ui::Mouse&) { if (hover != -1) { hover = -1; repaint(); } }
} // namespace wuv
