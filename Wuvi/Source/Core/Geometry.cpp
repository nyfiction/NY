#include "Geometry.h"
#include <algorithm>
#include <cmath>

namespace wuvi::geometry
{
namespace
{
int normalisedRotation (int degrees)
{
    int r = ((degrees % 360) + 360) % 360;
    return (r / 90) * 90;
}
bool sideways (int rotation) { return normalisedRotation (rotation) == 90 || normalisedRotation (rotation) == 270; }
} // namespace

Size nativeSize (const VideoSource& s)
{
    if (s.nativeW > 0 && s.nativeH > 0) return { (double) s.nativeW, (double) s.nativeH };
    // unknown: the layer box, turned back, with the crop added back
    double w = std::max (2.0, s.layer.w), h = std::max (2.0, s.layer.h);
    if (sideways (s.layer.rotation)) std::swap (w, h);
    return { w + s.layer.crop.left + s.layer.crop.right, h + s.layer.crop.top + s.layer.crop.bottom };
}

Size croppedSize (const VideoSource& s)
{
    const auto n = nativeSize (s);
    const auto& c = s.layer.crop;
    return { std::max (2.0, n.w - c.left - c.right), std::max (2.0, n.h - c.top - c.bottom) };
}

Size shownSize (const VideoSource& s)
{
    auto c = croppedSize (s);
    if (sideways (s.layer.rotation)) std::swap (c.w, c.h);
    return c;
}

double aspect (const VideoSource& s)
{
    const auto z = shownSize (s);
    return z.w / z.h;
}

double scaleOf (const VideoSource& s)
{
    const auto z = shownSize (s);
    return s.layer.w > 0 ? s.layer.w / z.w : 1.0;
}

Rect boxOf (const Layer& l) { return { l.x, l.y, l.w, l.h }; }

void conformAspect (VideoSource& s)
{
    const double a = aspect (s);
    auto& l = s.layer;
    const auto c = boxOf (l).centre();
    if (l.w <= 0 || l.h <= 0)
    {
        const auto z = shownSize (s);
        l.w = z.w; l.h = z.h;
    }
    // keep the side that changes least
    const double hFromW = l.w / a, wFromH = l.h * a;
    if (std::abs (hFromW - l.h) <= std::abs (wFromH - l.w)) l.h = hFromW;
    else l.w = wFromH;
    l.x = c.x - l.w / 2;
    l.y = c.y - l.h / 2;
}

void fit (VideoSource& s, int shotW, int shotH)
{
    const double a = aspect (s);
    double w = shotW, h = w / a;
    if (h > shotH) { h = shotH; w = h * a; }
    s.layer.w = w; s.layer.h = h;
    s.layer.x = (shotW - w) / 2;
    s.layer.y = (shotH - h) / 2;
}

void fill (VideoSource& s, int shotW, int shotH)
{
    const double a = aspect (s);
    double w = shotW, h = w / a;
    if (h < shotH) { h = shotH; w = h * a; }
    s.layer.w = w; s.layer.h = h;
    s.layer.x = (shotW - w) / 2;
    s.layer.y = (shotH - h) / 2;
}

void centre (VideoSource& s, int shotW, int shotH)
{
    s.layer.x = (shotW - s.layer.w) / 2;
    s.layer.y = (shotH - s.layer.h) / 2;
}

void reset (VideoSource& s, int shotW, int shotH)
{
    s.layer.rotation = 0;
    s.layer.crop = {};
    s.layer.zoom = 1;
    fit (s, shotW, shotH);
}

void place (VideoSource& s, const Shot& shot, bool first)
{
    if (first)
    {
        fit (s, shot.width, shot.height);
        return;
    }
    const double a = aspect (s);
    double w = shot.width * 0.25, h = w / a;
    if (h > shot.height * 0.4) { h = shot.height * 0.4; w = h * a; }
    const double margin = std::round (std::min (shot.width, shot.height) * 0.03);
    s.layer.w = w; s.layer.h = h;
    s.layer.x = shot.width - w - margin;
    s.layer.y = shot.height - h - margin;
}

void moveTo (VideoSource& s, double x, double y)
{
    s.layer.x = x;
    s.layer.y = y;
}

void setWidth (VideoSource& s, double w)
{
    w = std::max (2.0, w);
    s.layer.w = w;
    s.layer.h = w / aspect (s);
}

void setHeight (VideoSource& s, double h)
{
    h = std::max (2.0, h);
    s.layer.h = h;
    s.layer.w = h * aspect (s);
}

void dragCorner (VideoSource& s, Corner corner, Point to, double minSize)
{
    if (corner == Corner::none) return;
    auto& l = s.layer;
    const double a = aspect (s);
    // the corner that stays
    const bool left = corner == Corner::topLeft || corner == Corner::bottomLeft;
    const bool top = corner == Corner::topLeft || corner == Corner::topRight;
    const Point anchor { left ? l.x + l.w : l.x, top ? l.y + l.h : l.y };
    double w = std::abs (to.x - anchor.x), h = std::abs (to.y - anchor.y);
    // follow whichever the pointer went further along, at the aspect
    if (w / a >= h) h = w / a;
    else w = h * a;
    if (w < minSize) { w = minSize; h = w / a; }
    if (h < minSize) { h = minSize; w = h * a; }
    l.w = w; l.h = h;
    l.x = left ? anchor.x - w : anchor.x;
    l.y = top ? anchor.y - h : anchor.y;
}

void setRotation (VideoSource& s, int degrees)
{
    const double scale = scaleOf (s);
    const auto c = boxOf (s.layer).centre();
    s.layer.rotation = normalisedRotation (degrees);
    const auto z = shownSize (s);
    s.layer.w = z.w * scale;
    s.layer.h = z.h * scale;
    s.layer.x = c.x - s.layer.w / 2;
    s.layer.y = c.y - s.layer.h / 2;
}

void setCrop (VideoSource& s, Crop crop)
{
    const double scale = scaleOf (s);
    const auto c = boxOf (s.layer).centre();
    const auto n = nativeSize (s);
    auto clampPair = [] (int& a, int& b, double total)
    {
        a = std::max (0, a);
        b = std::max (0, b);
        const int most = std::max (0, (int) total - 2);
        if (a + b > most)
        {
            const int over = a + b - most;
            if (b >= over) b -= over;
            else { a -= over - b; b = 0; }
        }
    };
    clampPair (crop.left, crop.right, n.w);
    clampPair (crop.top, crop.bottom, n.h);
    if (s.nativeW <= 0 || s.nativeH <= 0)
    {
        // freeze the native size first, so the crop doesn't feed back into it
        s.nativeW = (int) std::lround (n.w);
        s.nativeH = (int) std::lround (n.h);
    }
    s.layer.crop = crop;
    const auto z = shownSize (s);
    s.layer.w = z.w * scale;
    s.layer.h = z.h * scale;
    s.layer.x = c.x - s.layer.w / 2;
    s.layer.y = c.y - s.layer.h / 2;
}

void setNativeSize (VideoSource& s, int w, int h)
{
    if (w <= 0 || h <= 0 || (w == s.nativeW && h == s.nativeH)) return;
    s.nativeW = w;
    s.nativeH = h;
    setCrop (s, s.layer.crop);   // re-clamps the crop
    conformAspect (s);
}

int layerAt (const Shot& shot, Point p)
{
    for (int i = (int) shot.video.size() - 1; i >= 0; --i)
        if (shot.video[(size_t) i].layer.visible && boxOf (shot.video[(size_t) i].layer).contains (p)) return i;
    return -1;
}

Corner cornerAt (const Rect& b, Point p, double t)
{
    auto near = [&] (double x, double y) { return std::abs (p.x - x) <= t && std::abs (p.y - y) <= t; };
    if (near (b.x, b.y)) return Corner::topLeft;
    if (near (b.x + b.w, b.y)) return Corner::topRight;
    if (near (b.x, b.y + b.h)) return Corner::bottomLeft;
    if (near (b.x + b.w, b.y + b.h)) return Corner::bottomRight;
    return Corner::none;
}

FrameCrop cropInFrame (const VideoSource& s, int frameW, int frameH)
{
    const auto n = nativeSize (s);
    const double sx = frameW / n.w, sy = frameH / n.h;
    const auto& c = s.layer.crop;
    FrameCrop r;
    r.x = c.left * sx;
    r.y = c.top * sy;
    r.w = std::max (1.0, frameW - (c.left + c.right) * sx);
    r.h = std::max (1.0, frameH - (c.top + c.bottom) * sy);
    // the zoom: the crop's middle 1/zoom (same shape, so the layer's aspect stays)
    const double z = std::clamp (s.layer.zoom, 1.0, 2.0);
    if (z > 1)
    {
        const double w = r.w / z, h = r.h / z;
        r.x += (r.w - w) / 2;
        r.y += (r.h - h) / 2;
        r.w = w;
        r.h = h;
    }
    return r;
}

Rect shownPart (const VideoSource& s)
{
    const auto n = nativeSize (s);
    if (n.w < 1 || n.h < 1) return { 0, 0, 1, 1 };
    const auto c = cropInFrame (s, (int) std::lround (n.w), (int) std::lround (n.h));
    const double x = c.x / n.w, y = c.y / n.h, w = c.w / n.w, h = c.h / n.h;
    switch (s.layer.rotation)   // (clockwise)
    {
        case 90: return { 1 - y - h, x, h, w };
        case 180: return { 1 - x - w, 1 - y - h, w, h };
        case 270: return { y, 1 - x - w, h, w };
        default: return { x, y, w, h };
    }
}
} // namespace wuvi::geometry
