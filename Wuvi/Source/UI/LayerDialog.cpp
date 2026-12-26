#include "LayerDialog.h"
#include "Metal.h"
#include "Core/Arrange.h"
#include "Core/Geometry.h"
#include <algorithm>
#include <cmath>

namespace wuvi
{
namespace
{
int number (const std::string& s, int fallback)
{
    try { return (int) std::lround (std::stod (s)); }
    catch (...) { return fallback; }
}
std::string whole (double v) { return std::to_string ((long long) std::lround (v)); }
} // namespace

LayerDialog::LayerDialog (App& a) : app (a)
{
    setVisible (false);
    setTooltip ("Drag it by its background to move it");
    close.onClick = [this] { hide(); if (onClose) onClose(); };
    close.setTooltip ("Close");
    addAndMakeVisible (close);
    for (auto* f : { &x, &y, &w, &h, &top, &bottom, &left, &right })
    {
        addAndMakeVisible (*f);
        f->onReturnKey = [this, f] { apply (*f); };
        f->onFocusLost = [this, f] { apply (*f); };
    }
    for (auto* l : { &xl, &yl, &wl, &hl, &tl, &bl, &ll, &rl })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (11));
        addAndMakeVisible (*l);
    }
    int deg = 0;
    for (auto* b : { &r0, &r90, &r180, &r270 })
    {
        addAndMakeVisible (*b);
        b->onClick = [this, deg]
        {
            if (auto* s = source()) { geometry::setRotation (*s, deg); edited(); }
        };
        deg += 90;
    }
    fit.onClick = [this] { if (auto* s = source()) { geometry::fit (*s, shot()->width, shot()->height); edited(); } };
    fill.onClick = [this] { if (auto* s = source()) { geometry::fill (*s, shot()->width, shot()->height); edited(); } };
    centre.onClick = [this] { if (auto* s = source()) { geometry::centre (*s, shot()->width, shot()->height); edited(); } };
    reset.onClick = [this] { if (auto* s = source()) { geometry::reset (*s, shot()->width, shot()->height); edited(); } };
    fit.setTooltip ("As large as fits inside the shot");
    fill.setTooltip ("Covers the whole shot (the edges may be cut)");
    centre.setTooltip ("In the middle, same size");
    reset.setTooltip ("No crop, no rotation, fitted");
    forward.onClick = [this]
    {
        auto* s = shot();
        if (s == nullptr) return;
        for (size_t i = 0; i + 1 < s->video.size(); ++i)
            if (s->video[i].id == id) { std::swap (s->video[i], s->video[i + 1]); app.changed (true); break; }
    };
    back.onClick = [this]
    {
        auto* s = shot();
        if (s == nullptr) return;
        for (size_t i = 1; i < s->video.size(); ++i)
            if (s->video[i].id == id) { std::swap (s->video[i], s->video[i - 1]); app.changed (true); break; }
    };
    forward.setTooltip ("In front of the layer above it");
    back.setTooltip ("Behind the layer below it");
    hidden.setClickingTogglesState (true);
    hidden.setTooltip ("Leaves this layer out of the picture (its source keeps running)");
    hidden.onClick = [this] { if (auto* s = source()) { s->layer.visible = ! hidden.getToggleState(); edited(); } };
    for (auto* b : { &fit, &fill, &centre, &reset, &forward, &back, &hidden }) addAndMakeVisible (*b);
    autoArrange.setTooltip ("Lays out this shot's pictures (not the muted ones); click again for another layout");
    autoArrange.onClick = [this]
    {
        auto* s = shot();
        if (s == nullptr || s->video.size() < 2 || arrange::count (*s) == 0) return;
        const int k = arrange::next (*s);
        const auto name = arrange::name (*s, k);   // (before: the order may change)
        arrange::apply (*s, k);
        app.changed (true);   // (the drawing order may change)
        app.message ("Layout " + std::to_string (k + 1) + " of " + std::to_string (arrange::count (*s)) + ": "
                     + name);
        refresh();
    };
    addAndMakeVisible (autoArrange);
    zoom.setRange (100, 200, 1);
    zoom.setDefault (100);
    zoom.setValue (100);
    zoom.setTextBoxWidth (52);
    zoom.textFromValue = [] (double v) { return whole (v) + " %"; };
    zoom.valueFromText = [] (const std::string& t) { return (double) number (t, 100); };
    zoom.setTooltip ("Closer into the middle of the picture; the layer keeps its size (double-click: 100 %)");
    zoom.onValueChange = [this]
    {
        if (auto* s = source()) { s->layer.zoom = std::clamp (zoom.getValue() / 100.0, 1.0, 2.0); app.changed (false); }
    };
    addAndMakeVisible (zoom);
    // a click anywhere outside the dialog closes it (the owner, 2026-12-15)
    clickListener = ui::addMouseDownListener ([this] (ui::Component& c)
    {
        if (isVisible() && ! ui::isWithin (c, *this)) { hide(); if (onClose) onClose(); }
    });
}

LayerDialog::~LayerDialog() { ui::removeMouseDownListener (clickListener); }

Shot* LayerDialog::shot() { return app.currentShot(); }

VideoSource* LayerDialog::source()
{
    auto* s = shot();
    return s != nullptr ? s->findVideo (id) : nullptr;
}

void LayerDialog::show (const std::string& sourceId)
{
    if (! isVisible()) dragged = false;   // (a new opening starts at its usual place)
    id = sourceId;
    setVisible (true);
    toFront();
    refresh();
    if (onMoved) onMoved();
}

void LayerDialog::hide()
{
    id.clear();
    grabbing = false;
    const bool was = isVisible();
    setVisible (false);
    if (was && onMoved) onMoved();
}

// dragged by its background (the fields and buttons keep their own clicks)
void LayerDialog::mouseDown (const ui::Mouse& m)
{
    grabbing = true;
    grab = m.position;   // (the point held, inside the dialog)
}

void LayerDialog::mouseDrag (const ui::Mouse& m)
{
    if (! grabbing) return;
    // the pointer in the parent's coordinates, less the point held
    float nx = m.x() + getX() - grab.x, ny = m.y() + getY() - grab.y;
    if (limits.w > 0)
    {
        nx = std::clamp (nx, limits.x, std::max (limits.x, limits.getRight() - getWidth()));
        ny = std::clamp (ny, limits.y, std::max (limits.y, limits.getBottom() - getHeight()));
    }
    if (std::abs (nx - getX()) < 0.5f && std::abs (ny - getY()) < 0.5f) return;
    dragged = true;
    setTopLeftPosition (std::round (nx), std::round (ny));
    if (onMoved) onMoved();
}

void LayerDialog::mouseUp (const ui::Mouse&)
{
    grabbing = false;
}

void LayerDialog::refresh()
{
    auto* s = source();
    if (s == nullptr) { if (isVisible()) hide(); return; }
    auto set = [] (ui::TextField& f, double v) { if (! f.hasFocus()) f.setText (whole (v)); };
    set (x, s->layer.x); set (y, s->layer.y); set (w, s->layer.w); set (h, s->layer.h);
    set (top, s->layer.crop.top); set (bottom, s->layer.crop.bottom); set (left, s->layer.crop.left); set (right, s->layer.crop.right);
    r0.setToggleState (s->layer.rotation == 0);
    r90.setToggleState (s->layer.rotation == 90);
    r180.setToggleState (s->layer.rotation == 180);
    r270.setToggleState (s->layer.rotation == 270);
    hidden.setToggleState (! s->layer.visible);
    zoom.setValue (std::round (s->layer.zoom * 100));
    // (two or more layers, at least one a picture: texts alone are only placed with pictures)
    autoArrange.setEnabled (shot() != nullptr && shot()->video.size() > 1 && arrange::count (*shot()) > 0);
    repaint();
}

void LayerDialog::apply (ui::TextField& f)
{
    auto* s = source();
    if (s == nullptr) return;
    const int v = number (f.getText(), 0);
    if (&f == &x) geometry::moveTo (*s, v, s->layer.y);
    else if (&f == &y) geometry::moveTo (*s, s->layer.x, v);
    else if (&f == &w) geometry::setWidth (*s, std::max (8, v));
    else if (&f == &h) geometry::setHeight (*s, std::max (8, v));
    else
    {
        auto c = s->layer.crop;
        if (&f == &top) c.top = v;
        else if (&f == &bottom) c.bottom = v;
        else if (&f == &left) c.left = v;
        else if (&f == &right) c.right = v;
        geometry::setCrop (*s, c);
    }
    edited();
}

void LayerDialog::edited()
{
    app.changed (false);
    // the fields show what was really set (the aspect, the crop's limits)
    auto* s = source();
    if (s == nullptr) return;
    auto set = [] (ui::TextField& f, double v) { f.setText (whole (v)); };
    set (x, s->layer.x); set (y, s->layer.y); set (w, s->layer.w); set (h, s->layer.h);
    set (top, s->layer.crop.top); set (bottom, s->layer.crop.bottom); set (left, s->layer.crop.left); set (right, s->layer.crop.right);
    refresh();
}

void LayerDialog::paint (ui::Painter& g)
{
    const auto b = getLocalBox();
    g.setColour (ui::Color::black().withAlpha (0.35f));
    g.fillRoundedRect (b.translated (0, 6).reduced (2), 12);
    metal::drawPlate (g, b.withHeight (b.h - 6), 8);
    drawHeading (g, "LAYER", { 14, 16, 60, 14 });
    if (auto* s = source())
    {
        g.setColour (colours::text);
        g.setFont (uiFont (13, true));
        g.drawText (s->name, { 66, 13, width - 66 - 44, 20 });
        g.setColour (colours::muted);
        g.setFont (uiFont (11));
        const auto c = geometry::croppedSize (*s);
        g.drawText ("Aspect ratio always kept (" + sizeText ((int) c.w, (int) c.h) + " after the crop)", { 14, 156, width - 28, 16 });
    }
    drawHeading (g, "CROP (SOURCE PIXELS)", { 14, 184, 200, 14 });
    g.setColour (colours::muted);
    g.setFont (uiFont (11));
    g.drawText ("Rotation", { 14, 262, 100, 14 });
    g.drawText ("Zoom", { 14, 322, 100, 14 });
}

void LayerDialog::resized()
{
    const float m = 14, inner = width - 2 * m;
    close.setBounds (width - m - 26, 10, 26, 26);
    const float half = (inner - 8) / 2;
    auto pair = [&] (ui::Label& la, ui::TextField& fa, ui::Label& lb, ui::TextField& fb, float yy)
    {
        la.setBounds (m, yy, half, 14);
        fa.setBounds (m, yy + 16, half, 28);
        lb.setBounds (m + half + 8, yy, half, 14);
        fb.setBounds (m + half + 8, yy + 16, half, 28);
    };
    pair (xl, x, yl, y, 44);
    pair (wl, w, hl, h, 96);
    const float quarter = (inner - 18) / 4;
    float cx = m;
    for (auto [l, f] : { std::pair { &tl, &top }, { &bl, &bottom }, { &ll, &left }, { &rl, &right } })
    {
        l->setBounds (cx, 206, quarter, 14);
        f->setBounds (cx, 222, quarter, 28);
        cx += quarter + 6;
    }
    cx = m;
    for (auto* b : { &r0, &r90, &r180, &r270 })
    {
        b->setBounds (cx, 280, quarter, 28);
        cx += quarter + 6;
    }
    cx = m;
    for (auto* b : { &fit, &fill, &centre, &reset })
    {
        b->setBounds (cx, 372, quarter, 28);
        cx += quarter + 6;
    }
    const float third = (inner - 12) / 3;
    cx = m;
    for (auto* b : { &forward, &back, &hidden })
    {
        b->setBounds (cx, 414, third, 28);
        cx += third + 6;
    }
    autoArrange.setBounds (m, 456, inner, 28);
    zoom.setBounds (m, 338, inner, 20);
}
} // namespace wuvi
