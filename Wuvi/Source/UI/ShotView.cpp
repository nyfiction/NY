#include "ShotView.h"
#include "Core/Arrange.h"
#include <cmath>

namespace wuvi
{
ShotView::ShotView (App& a) : app (a), dialog (a)
{
    dialog.setVisible (false);
    dialog.onClose = [this] { repaint(); };
}

VideoSource* ShotView::find (const std::string& id)
{
    auto* s = app.currentShot();
    return s != nullptr && ! id.empty() ? s->findVideo (id) : nullptr;
}

ui::Box ShotView::pictureBox() const
{
    auto* s = const_cast<App&> (app).currentShot();
    if (s == nullptr) return {};
    const auto area = getLocalBox().withTrimmedRight (atRight).reduced (14);
    const float aspect = (float) s->width / (float) s->height;
    float w = area.w, h = w / aspect;
    if (h > area.h) { h = area.h; w = h * aspect; }
    // (with the chat beside it: at the left)
    return { std::round (atRight > 0 ? area.x : area.getCentreX() - w / 2), std::round (area.getCentreY() - h / 2), std::round (w), std::round (h) };
}

double ShotView::scale() const
{
    auto* s = const_cast<App&> (app).currentShot();
    return s != nullptr && s->width > 0 ? pictureBox().w / s->width : 1.0;
}

geometry::Point ShotView::toShot (ui::Point p) const
{
    const auto b = pictureBox();
    const double k = scale();
    return { (p.x - b.x) / k, (p.y - b.y) / k };
}

ui::Box ShotView::toView (const Layer& l) const
{
    const auto b = pictureBox();
    const double k = scale();
    return { (float) (b.x + l.x * k), (float) (b.y + l.y * k), (float) (l.w * k), (float) (l.h * k) };
}

ui::Box ShotView::iconBox (const Layer& l) const
{
    const auto v = toView (l).getIntersection (pictureBox());
    const float size = v.w < 60 || v.h < 40 ? 20 : 26;
    return { v.x + 8, v.y + 8, size, size };
}

void ShotView::refresh()
{
    if (! selected.empty() && find (selected) == nullptr) selected.clear();
    if (dialog.isVisible()) dialog.refresh();
    repaint();
}

void ShotView::openLayer (const std::string& id)
{
    selected = id;
    dialog.show (id);
    if (onPlaceDialog) onPlaceDialog();
    repaint();
}

void ShotView::resized()
{
    if (dialog.isVisible() && onPlaceDialog) onPlaceDialog();
}

void ShotView::paint (ui::Painter& g)
{
    ui::drawWell (g, getLocalBox(), 8, colours::lane, colours::line);
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    const auto pic = pictureBox();
    const auto& img = app.preview (shot->id);
    g.setColour (ui::Color::black());
    g.fillRect (pic);
    if (img.isValid()) g.drawImage (img, pic);
    g.setColour (colours::border);
    g.drawRect (pic.expanded (1), 1.0f);

    if (shot->video.empty())
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (15));
        g.drawText ("This shot has no picture yet: add a video source (+ Video, below)", pic, ui::Align::centred);
        return;
    }
    g.save();
    g.clipTo (pic);
    for (const auto& v : shot->video)
    {
        const auto box = toView (v.layer);
        const auto problem = app.engine().problem (v.id);
        if (! problem.empty() && v.layer.visible)
        {
            const auto inner = box.getIntersection (pic).reduced (10);
            g.setColour (ui::argb (0xd0141619));
            g.fillRoundedRect (inner.withHeight (std::min (inner.h, 84.f)), 6);
            g.setColour (colours::danger);
            g.setFont (uiFont (12.5f, true));
            g.drawText (v.name, inner.reduced (10, 8).withHeight (16));
            g.setColour (colours::textSoft);
            g.setFont (uiFont (12));
            g.drawWrapped (problem, inner.reduced (10, 8).withTrimmedTop (20).withHeight (std::min (inner.h, 84.f) - 34));
        }
        const bool isSel = v.id == selected, isHover = v.id == hovered;
        // a window / app that sent no new picture for a while (the owner, 2026-12-13: a music app's window froze in the
        // picture: an app may stop drawing a window another one covers): an amber note on its layer
        if ((v.kind == VideoKind::window || v.kind == VideoKind::app) && v.layer.visible && problem.empty())
            if (const double s = app.engine().secondsWithoutPicture (v.id); s >= 5)
            {
                const auto inner = box.getIntersection (pic);
                const ui::Box note { inner.x + 6, inner.getBottom() - 30, std::min (inner.w - 12, 300.f), 24 };
                g.setColour (ui::argb (0xe0141619));
                g.fillRoundedRect (note, 5);
                g.setColour (colours::amber);
                g.setFont (uiFont (11.5f, true));
                g.drawText ("No new picture for " + std::to_string ((int) s) + " s (covered or hidden?)", note.reduced (8, 0));
            }
        // an empty text (no letters: nothing in the picture): a bold frame and a grey hint, so it can't be lost
        if (v.kind == VideoKind::text && v.layer.visible && app.textIsEmpty (v))
        {
            g.setColour (colours::textSource.withAlpha (0.85f));
            g.drawRoundedRect (box.reduced (1), 6, 2.5f);
            const float size = std::clamp (box.h * 0.38f, 9.f, 40.f);
            g.setColour (ui::Color::white().withAlpha (0.45f));
            g.setFont (uiFont (size, true));
            g.drawText ("Insert text here", box.reduced (6, 2), ui::Align::centred);
        }
        if (isSel || isHover)
        {
            g.setColour (isSel ? colours::accentLight : ui::Color::white().withAlpha (0.35f));
            g.drawRect (box, isSel ? 2.0f : 1.0f);
        }
        if (isSel)
        {
            g.setColour (colours::accentLight);
            for (auto c : { ui::Point { box.x, box.y }, { box.getRight(), box.y }, { box.x, box.getBottom() }, { box.getRight(), box.getBottom() } })
                g.fillRect (c.x - 5, c.y - 5, 10, 10);
        }
        if (! v.layer.visible) continue;
        // (a text: its icon only when pointed at or selected, so it doesn't cover the letters)
        if (v.kind == VideoKind::text && ! isSel && ! isHover) continue;
        // the layer's settings icon
        const auto ib = iconBox (v.layer);
        g.setColour (ui::argb (0xd8141619));
        g.fillRoundedRect (ib, 5);
        g.setColour (isSel ? colours::accentLight : colours::textSoft);
        g.drawRoundedRect (ib.reduced (0.5f), 5, 1.0f);
        drawSlidersIcon (g, ib.reduced (ib.w * 0.22f), isSel ? colours::accentLight : colours::textSoft);
    }
    // while dragging: the lines the layer is snapped to
    if (drag != Drag::none)
    {
        const double k = scale();
        g.setColour (colours::accentLight.withAlpha (0.9f));
        if (guideX >= 0) g.fillRect ((float) (pic.x + guideX * k) - 0.5f, pic.y, 1, pic.h);
        if (guideY >= 0) g.fillRect (pic.x, (float) (pic.y + guideY * k) - 0.5f, pic.w, 1);
    }
    g.restore();
}

void ShotView::mouseMove (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    const int i = geometry::layerAt (*shot, toShot (m.position));
    const auto h = i >= 0 ? shot->video[(size_t) i].id : std::string();
    if (h != hovered) { hovered = h; repaint(); }
}

void ShotView::mouseDown (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    app.endTextEditing();   // (a click in the picture ends writing a text)
    grabKeyboardFocus();
    drag = Drag::none;
    // a layer's icon (topmost first)
    for (int i = (int) shot->video.size() - 1; i >= 0; --i)
    {
        const auto& v = shot->video[(size_t) i];
        const bool iconShown = v.kind != VideoKind::text || v.id == selected || v.id == hovered;
        if (v.layer.visible && iconShown && iconBox (v.layer).contains (m.position))
        {
            openLayer (v.id);
            return;
        }
    }
    // the selected layer's corners
    if (auto* sel = find (selected))
    {
        const auto box = toView (sel->layer);
        const auto c = geometry::cornerAt ({ box.x, box.y, box.w, box.h }, { m.x(), m.y() }, 7);
        if (c != geometry::Corner::none)
        {
            drag = Drag::corner;
            corner = c;
            startLayer = sel->layer;
            return;
        }
    }
    const int i = geometry::layerAt (*shot, toShot (m.position));
    if (i < 0)
    {
        selected.clear();
        dialog.hide();
        repaint();
        return;
    }
    selected = shot->video[(size_t) i].id;
    if (dialog.isVisible() && dialog.sourceId() != selected) dialog.show (selected);
    drag = Drag::move;
    startLayer = shot->video[(size_t) i].layer;
    startPoint = toShot (m.position);
    repaint();
}

void ShotView::mouseDrag (const ui::Mouse& m)
{
    auto* v = find (selected);
    if (v == nullptr || drag == Drag::none) return;
    const auto p = toShot (m.position);
    // Snap (within 8 view points; Command held: none), moving AND resizing (the owner, 2026-12-13 / 15): to the shot's
    // edges, middle lines and Auto Arrange's margins, and to the other pictures' edges and middles. The line it's held
    // to shows.
    guideX = guideY = -1;
    auto* shot = app.currentShot();
    const bool snapping = ! m.mods.isCommandDown() && shot != nullptr;
    const double tol = 8 / scale();
    std::vector<double> linesX, linesY;
    if (snapping)
    {
        const double mg = arrange::margin (*shot), W = shot->width, H = shot->height;
        linesX = { 0, mg, W / 2, W - mg, W };
        linesY = { 0, mg, H / 2, H - mg, H };
        for (const auto& o : shot->video)
        {
            if (o.id == v->id || ! o.layer.visible) continue;
            linesX.insert (linesX.end(), { o.layer.x, o.layer.x + o.layer.w / 2, o.layer.x + o.layer.w });
            linesY.insert (linesY.end(), { o.layer.y, o.layer.y + o.layer.h / 2, o.layer.y + o.layer.h });
        }
    }
    // the closest line to a position (within tol): its distance, or tol if none
    auto nearest = [&] (double pos, const std::vector<double>& lines, double& line)
    {
        double best = tol;
        for (double l : lines)
            if (const double d = std::abs (pos - l); d < best) { best = d; line = l; }
        return best;
    };
    if (drag == Drag::move)
    {
        double nx = startLayer.x + (p.x - startPoint.x), ny = startLayer.y + (p.y - startPoint.y);
        if (snapping)
        {
            // the closest of: its start, middle or end on a line
            auto snap = [&] (double pos, double size, const std::vector<double>& lines, double& guide)
            {
                double best = tol, out = pos;
                for (double part : { 0.0, size / 2, size })
                {
                    double line = 0;
                    if (const double d = nearest (pos + part, lines, line); d < best) { best = d; out = line - part; guide = line; }
                }
                return out;
            };
            nx = snap (nx, v->layer.w, linesX, guideX);
            ny = snap (ny, v->layer.h, linesY, guideY);
        }
        geometry::moveTo (*v, std::round (nx), std::round (ny));
    }
    else
    {
        v->layer = startLayer;
        geometry::dragCorner (*v, corner, p, 16);
        if (snapping)
        {
            // the moving corner's side or end onto the nearest line; the other follows at the picture's shape
            const bool left = corner == geometry::Corner::topLeft || corner == geometry::Corner::bottomLeft;
            const bool top = corner == geometry::Corner::topLeft || corner == geometry::Corner::topRight;
            const double ax = left ? startLayer.x + startLayer.w : startLayer.x, ay = top ? startLayer.y + startLayer.h : startLayer.y;
            const double mx = left ? v->layer.x : v->layer.x + v->layer.w, my = top ? v->layer.y : v->layer.y + v->layer.h;
            const double a = v->layer.w / std::max (1e-9, v->layer.h);
            double lx = 0, ly = 0;
            const double dx = nearest (mx, linesX, lx), dy = nearest (my, linesY, ly);
            if (dx < tol || dy < tol)
            {
                double w, h;
                if (dx <= dy) { w = std::abs (lx - ax); h = w / a; guideX = lx; }
                else { h = std::abs (ly - ay); w = h * a; guideY = ly; }
                if (w >= 16 && h >= 16)
                {
                    v->layer = startLayer;
                    geometry::dragCorner (*v, corner, { left ? ax - w : ax + w, top ? ay - h : ay + h }, 16);
                }
                else guideX = guideY = -1;
            }
        }
    }
    app.changed (false);
    if (dialog.isVisible()) dialog.refresh();
    repaint();
}

void ShotView::mouseUp (const ui::Mouse&)
{
    if (drag != Drag::none) app.changed (true);   // (saved once the drag ends)
    drag = Drag::none;
    guideX = guideY = -1;
    repaint();
}

void ShotView::mouseDoubleClick (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    const int i = geometry::layerAt (*shot, toShot (m.position));
    if (i < 0) return;
    const auto& v = shot->video[(size_t) i];
    if (v.kind == VideoKind::text) app.editText (v.id);   // (a text: written in place)
    else openLayer (v.id);
}

bool ShotView::keyPressed (const ui::Key& k)
{
    auto* v = find (selected);
    if (v == nullptr) return false;
    const double step = k.mods.shift ? 10 : 1;
    if (k.key == ui::Key::left) geometry::moveTo (*v, v->layer.x - step, v->layer.y);
    else if (k.key == ui::Key::right) geometry::moveTo (*v, v->layer.x + step, v->layer.y);
    else if (k.key == ui::Key::up) geometry::moveTo (*v, v->layer.x, v->layer.y - step);
    else if (k.key == ui::Key::down) geometry::moveTo (*v, v->layer.x, v->layer.y + step);
    else if (k.key == ui::Key::escape) { selected.clear(); dialog.hide(); repaint(); return true; }
    else return false;
    app.changed (true);
    if (dialog.isVisible()) dialog.refresh();
    repaint();
    return true;
}
} // namespace wuvi
