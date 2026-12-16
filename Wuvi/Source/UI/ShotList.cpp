#include "ShotList.h"
#include <cmath>

namespace wuvi
{
namespace
{
constexpr float rowH = 52, pad = 10, headingH = 22;

void drawPower (ui::Painter& g, ui::Box b, bool on, bool hover)
{
    if (on)
    {
        // lit: a soft glow around it
        g.setColour (colours::power.withAlpha (0.10f));
        g.fillEllipse (b.expanded (4));
        g.setColour (colours::power.withAlpha (0.20f));
        g.fillEllipse (b.expanded (2));
    }
    const auto face = hover ? ui::shade (colours::button, 1.1f) : colours::button;
    g.setGradient ({ b.x, b.y }, ui::shade (face, 1.12f), { b.x, b.getBottom() }, ui::shade (face, 0.85f));
    g.fillEllipse (b);
    g.setColour (on ? colours::power : colours::border);
    g.drawEllipse (b.reduced (0.5f), on ? 1.5f : 1.0f);
    // the power symbol: an open circle and a bar
    const auto c = b.getCentre();
    const float r = b.w * 0.22f;
    ui::PathBuilder arc;
    const float start = -M_PI / 2 + 0.75f, end = 3 * M_PI / 2 - 0.75f;
    for (int i = 0; i <= 24; ++i)
    {
        const float a = start + (end - start) * i / 24.f;
        const ui::Point p { c.x + r * std::cos (a), c.y + r * std::sin (a) };
        if (i == 0) arc.moveTo (p); else arc.lineTo (p);
    }
    g.setColour (on ? ui::shade (colours::power, 1.15f) : colours::muted);
    g.strokePath (arc, 1.8f);
    g.drawLine (c.x, c.y - r - 1.5f, c.x, c.y - 0.5f, 1.8f);
}
} // namespace

void drawShotThumbnail (ui::Painter& g, const eacp::Graphics::Image& img, const Shot& shot, ui::Box area, float opacity)
{
    const float aspect = (float) shot.width / (float) shot.height;
    float w = area.w, h = w / aspect;
    if (h > area.h) { h = area.h; w = h * aspect; }
    const ui::Box b { std::round (area.getCentreX() - w / 2), std::round (area.getCentreY() - h / 2), std::round (w), std::round (h) };
    if (img.isValid()) g.drawImage (img, b, opacity);
    else
    {
        g.setColour (colours::lane);
        g.fillRect (b);
    }
    g.setColour (colours::border);
    g.drawRect (b, 1.0f);
}

ShotList::ShotList (App& a) : app (a)
{
    add.onClick = [this] { app.shotDialog ({}); };
    add.setTooltip ("A new shot: its own size, sources and file");
    addAndMakeVisible (add);
}

std::vector<ShotList::Row> ShotList::layout() const
{
    std::vector<Row> rows;
    auto& p = const_cast<App&> (app).project();
    float y = 14 + headingH - scroll;
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1) y += 21 + headingH;
        for (const auto& s : p.shots)
        {
            if (s.active != (pass == 0)) continue;
            Row r;
            r.id = s.id;
            r.active = s.active;
            r.box = { pad, y, width - 2 * pad, rowH };
            r.power = { r.box.getRight() - 40, y + (rowH - 32) / 2, 32, 32 };
            rows.push_back (r);
            y += rowH + 4;
        }
    }
    return rows;
}

void ShotList::paint (ui::Painter& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::line);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());
    const auto rows = layout();
    auto* current = app.currentShot();
    const bool gallery = app.galleryShown();

    float y = 14 - scroll;
    drawHeading (g, "ACTIVE", { pad + 6, y, 200, 14 });
    bool inactiveDrawn = false;
    if (std::none_of (rows.begin(), rows.end(), [] (const Row& r) { return r.active; }))
    {
        g.setColour (colours::faint);
        g.setFont (uiFont (12));
        g.drawText ("No shot will record", { pad + 6, y + headingH, 220, 20 });
    }
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& r = rows[i];
        const Shot* s = app.project().findShot (r.id);
        if (s == nullptr) continue;
        if (! r.active && ! inactiveDrawn)
        {
            inactiveDrawn = true;
            const float hy = r.box.y - headingH - 11;
            g.setColour (colours::line);
            g.fillRect (pad + 6, hy, width - 2 * pad - 12, 1);
            drawHeading (g, "INACTIVE", { pad + 6, hy + 10, 200, 14 });
        }
        const bool selected = current != nullptr && current->id == r.id && ! gallery;
        ui::drawCard (g, r.box.withTrimmedBottom (2), 8, selected ? ui::shade (colours::cardTop, 1.10f) : (hover == (int) i ? ui::shade (colours::cardTop, 1.12f) : colours::cardTop),
                      selected ? ui::shade (colours::cardBottom, 1.10f) : colours::cardBottom, selected ? colours::accent.withAlpha (0.7f) : colours::cardBorder);
        const ui::Box thumb { r.box.x + 8, r.box.y + 7, 64, 36 };
        ui::drawWell (g, thumb.expanded (1), 3, colours::lane, colours::line);
        drawShotThumbnail (g, app.preview (s->id), *s, thumb.reduced (1), s->active ? 1.0f : 0.5f);
        const float tx = thumb.getRight() + 10, tw = r.power.x - tx - 6;
        g.setColour (s->active ? colours::text : colours::textSoft);
        g.setFont (uiFont (13, true));
        std::string name = s->name;
        const bool rec = s->active && app.recording();
        g.drawText (name, { tx, r.box.y + 9, rec ? tw - 34 : tw, 18 });
        if (rec)
        {
            const float nw = std::min (tw - 34, g.textWidth (name));
            g.setColour (colours::danger);
            g.setFont (uiFont (10, true));
            g.drawText ("REC", { tx + nw + 6, r.box.y + 10, 30, 16 });
        }
        g.setColour (colours::muted);
        g.setFont (uiFont (11));
        g.drawText (sizeText (s->width, s->height), { tx, r.box.y + 27, tw, 16 });
        drawPower (g, r.power, s->active, false);
    }
    if (! inactiveDrawn)
    {
        const float hy = (rows.empty() ? 14 + headingH - scroll : rows.back().box.getBottom()) + 14;
        g.setColour (colours::line);
        g.fillRect (pad + 6, hy, width - 2 * pad - 12, 1);
        drawHeading (g, "INACTIVE", { pad + 6, hy + 10, 200, 14 });
    }
}

float ShotList::contentHeight() const
{
    const auto rows = layout();
    const bool anyInactive = std::any_of (rows.begin(), rows.end(), [] (const Row& r) { return ! r.active; });
    float end = rows.empty() ? 14 + headingH - scroll + 20 : rows.back().box.getBottom();
    if (! anyInactive) end += 14 + 10 + headingH;   // (the INACTIVE heading, with nothing under it)
    return end + scroll + 10 + 36 + 12;
}

void ShotList::mouseWheelMove (const ui::Mouse& m)
{
    scroll = std::clamp (scroll - m.wheelY, 0.f, std::max (0.f, contentHeight() - getHeight()));
    resized();
    repaint();
}

void ShotList::resized()
{
    scroll = std::clamp (scroll, 0.f, std::max (0.f, contentHeight() - getHeight()));
    add.setBounds (pad, contentHeight() - scroll - 48, width - 2 * pad, 36);
}

void ShotList::mouseMove (const ui::Mouse& m)
{
    int h = -1;
    const auto rows = layout();
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].box.contains (m.position)) h = (int) i;
    if (h != hover) { hover = h; repaint(); }
}

void ShotList::mouseDown (const ui::Mouse& m)
{
    for (const auto& r : layout())
    {
        if (! r.box.contains (m.position)) continue;
        if (m.mods.isPopupMenu()) { showMenu (r.id, m); return; }
        if (r.power.expanded (2).contains (m.position))
        {
            if (app.recording()) { app.message ("Shots can't be switched on or off while recording"); return; }
            if (auto* s = app.project().findShot (r.id)) s->active = ! s->active;
            app.changed (true);
            return;
        }
        app.selectShot (r.id);
        return;
    }
}

void ShotList::showMenu (const std::string& id, const ui::Mouse& mouse)
{
    ui::PopupMenu m;
    auto* s = app.project().findShot (id);
    if (s == nullptr) return;
    const bool rec = app.recording();
    m.addItem ("Name and size\xE2\x80\xA6", [this, id] { app.shotDialog (id); }, ! rec);
    ui::PopupMenu sizes;
    const std::pair<int, int> presets[] = { { 1920, 1080 }, { 1280, 720 }, { 2560, 1440 }, { 3840, 2160 },
                                            { 1080, 1920 }, { 1080, 1350 }, { 1080, 1080 } };
    for (const auto& [w, h] : presets)
        sizes.addItem (sizeText (w, h), [this, id, w = w, h = h]
        {
            if (auto* shot = app.project().findShot (id))
            {
                // the layers keep their place in proportion
                const double kx = (double) w / shot->width, ky = (double) h / shot->height;
                for (auto& v : shot->video)
                {
                    const double k = std::min (kx, ky);
                    const double cx = (v.layer.x + v.layer.w / 2) * kx, cy = (v.layer.y + v.layer.h / 2) * ky;
                    v.layer.w *= k; v.layer.h *= k;
                    v.layer.x = cx - v.layer.w / 2; v.layer.y = cy - v.layer.h / 2;
                }
                shot->width = w; shot->height = h;
                app.changed (true);
            }
        }, ! rec, s->width == w && s->height == h);
    m.addSubMenu ("Size", sizes, ! rec);
    m.addItem ("Duplicate", [this, id]
    {
        auto& p = app.project();
        const auto* src = p.findShot (id);
        if (src == nullptr) return;
        Shot copy = *src;
        copy.id = p.newId ('s');
        copy.name = src->name + " copy";
        copy.active = false;
        for (auto& v : copy.video) v.id = p.newId ('v');
        p.shots.push_back (copy);
        app.changed (true);
    }, ! rec);
    m.addSeparator();
    m.addItem ("Delete", [this, id]
    {
        auto& p = app.project();
        if (p.shots.size() <= 1) { app.message ("A project keeps at least one shot"); return; }
        p.removeShot (id);
        app.changed (true);
    }, ! rec && app.project().shots.size() > 1);
    m.showAtMouse (*this, mouse);
}
} // namespace wuvi
