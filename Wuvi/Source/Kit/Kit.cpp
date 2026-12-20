#include "Kit.h"
#include "Window.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace wuvi::ui
{
// ------------------------------------------------------------------------------------------ Box
Box Box::getIntersection (const Box& o) const
{
    const float l = std::max (x, o.x), t = std::max (y, o.y), r = std::min (getRight(), o.getRight()), b = std::min (getBottom(), o.getBottom());
    return r > l && b > t ? Box { l, t, r - l, b - t } : Box {};
}

Box Box::getUnion (const Box& o) const
{
    if (isEmpty()) return o;
    if (o.isEmpty()) return *this;
    const float l = std::min (x, o.x), t = std::min (y, o.y), r = std::max (getRight(), o.getRight()), b = std::max (getBottom(), o.getBottom());
    return { l, t, r - l, b - t };
}

Box Box::removeFromTop (float d)
{
    d = std::clamp (d, 0.f, h);
    const Box taken { x, y, w, d };
    y += d; h -= d;
    return taken;
}

Box Box::removeFromBottom (float d)
{
    d = std::clamp (d, 0.f, h);
    h -= d;
    return { x, y + h, w, d };
}

Box Box::removeFromLeft (float d)
{
    d = std::clamp (d, 0.f, w);
    const Box taken { x, y, d, h };
    x += d; w -= d;
    return taken;
}

Box Box::removeFromRight (float d)
{
    d = std::clamp (d, 0.f, w);
    w -= d;
    return { x + w, y, d, h };
}

Box Box::rounded() const
{
    const float l = std::round (x), t = std::round (y);
    return { l, t, std::round (x + w) - l, std::round (y + h) - t };
}

// ------------------------------------------------------------------------------------------ fonts
Font uiFont (float size, bool bold)
{
    Font f;
    f.family = eacp::UI::defaultUIFontFamily();
    f.pointSize = size;
    f.style = bold ? eacp::UI::FontStyle::Bold : eacp::UI::FontStyle::Regular;
    return f;
}

Font monoFont (float size)
{
    Font f;
    f.family = "Menlo";
    f.pointSize = size;
    return f;
}

namespace
{
eacp::UI::ComponentHost& measuringHost()   // draws nothing: only answers how wide text is
{
    static eacp::UI::ComponentHost host;
    return host;
}
} // namespace

float textWidth (std::string_view text, const Font& font) { return measuringHost().measureText (text, font); }

// ------------------------------------------------------------------------------------------ Painter
Painter::Painter (eacp::UI::Graphics& gr, Component& o) : g (gr), owner (o) {}

void Painter::setGradient (Point from, Color a, Point to, Color b)
{
    g.setGradient (eacp::UI::Gradient::linear (from, a, to, b));
}

void Painter::fillEllipse (const Box& r)
{
    PathBuilder p;
    p.addEllipse (r);
    fillPath (p);
}

void Painter::drawEllipse (const Box& r, float thickness)
{
    PathBuilder p;
    p.addEllipse (r);
    strokePath (p, thickness);
}

void Painter::drawText (std::string_view text, const Box& area, Align align, bool ellipsis)
{
    if (text.empty() || area.w <= 0) return;
    std::string shown (text);
    if (ellipsis && g.measureText (shown) > area.w)
    {
        // cut whole characters (UTF-8) until "text..." fits
        while (! shown.empty() && g.measureText (shown + "\xe2\x80\xa6") > area.w)
        {
            shown.pop_back();
            while (! shown.empty() && ((unsigned char) shown.back() & 0xc0) == 0x80) shown.pop_back();
        }
        shown += "\xe2\x80\xa6";
    }
    const auto m = g.fontMetrics();
    const float lineH = m.ascent + m.descent;
    float baseline;
    switch (align)
    {
        case Align::topLeft: case Align::centredTop: case Align::topRight: baseline = area.y + m.ascent; break;
        case Align::bottomLeft: case Align::centredBottom: case Align::bottomRight: baseline = area.getBottom() - m.descent; break;
        default: baseline = area.y + (area.h - lineH) * 0.5f + m.ascent; break;
    }
    const float width = g.measureText (shown);
    float left;
    switch (align)
    {
        case Align::centred: case Align::centredTop: case Align::centredBottom: left = area.x + (area.w - width) * 0.5f; break;
        case Align::right: case Align::topRight: case Align::bottomRight: left = area.getRight() - width; break;
        default: left = area.x; break;
    }
    g.drawText (shown, { left, baseline });
}

float Painter::drawWrapped (std::string_view text, const Box& area, Align align, float lineSpacing)
{
    const auto m = g.fontMetrics();
    const float lineH = (m.ascent + m.descent + m.leading) * lineSpacing;
    std::vector<std::string> lines;
    std::string para;
    auto flush = [&] (const std::string& p)
    {
        std::string line, word;
        auto put = [&]
        {
            if (word.empty()) return;
            const auto tried = line.empty() ? word : line + " " + word;
            if (! line.empty() && g.measureText (tried) > area.w) { lines.push_back (line); line = word; }
            else line = tried;
            word.clear();
        };
        for (const char c : p) { if (c == ' ') put(); else word += c; }
        put();
        lines.push_back (line);
    };
    for (const char c : text) { if (c == '\n') { flush (para); para.clear(); } else para += c; }
    flush (para);
    float y = area.y;
    for (const auto& l : lines)
    {
        const Align one = align == Align::centredTop || align == Align::centred ? Align::centredTop
                         : align == Align::topRight || align == Align::right ? Align::topRight : Align::topLeft;
        drawText (l, { area.x, y, area.w, lineH }, one, false);
        y += lineH;
    }
    return y - area.y;
}

void Painter::fillPath (const PathBuilder& p)
{
    if (p.isEmpty()) return;
    auto& shape = owner.pathSlot (owner.takePathSlot());
    shape.setPath (p);
    g.fillPath (shape);
}

void Painter::strokePath (const PathBuilder& p, float thickness, bool rounded)
{
    if (p.isEmpty()) return;
    auto& shape = owner.pathSlot (owner.takePathSlot());
    eacp::GPUWidgets::StrokeStyle style;
    style.width = thickness;
    if (rounded)
    {
        style.cap = eacp::GPUWidgets::LineCap::Round;
        style.join = eacp::GPUWidgets::LineJoin::Round;
    }
    shape.setStroke (p, style);
    g.fillPath (shape);
}

void Painter::strokeDashed (const PathBuilder& p, float thickness, float on, float off)
{
    if (p.isEmpty()) return;
    eacp::GPUWidgets::DashPattern dash;
    dash.lengths = { on, off };
    eacp::GPUWidgets::StrokeStyle style;
    style.width = thickness;
    auto& shape = owner.pathSlot (owner.takePathSlot());
    shape.setPath (eacp::GPUWidgets::strokeToFill (eacp::GPUWidgets::dashPath (p, dash), style));
    g.fillPath (shape);
}

void Painter::drawDashedLine (float x0, float y0, float x1, float y1, float on, float off, float thickness)
{
    PathBuilder p;
    p.moveTo ({ x0, y0 });
    p.lineTo ({ x1, y1 });
    strokeDashed (p, thickness, on, off);
}

void Painter::drawPolyline (const std::vector<Point>& points, float thickness)
{
    if (points.size() < 2) return;
    PathBuilder p;
    p.moveTo (points[0]);
    for (size_t i = 1; i < points.size(); ++i) p.lineTo (points[i]);
    strokePath (p, thickness);
}

void Painter::drawImage (const eacp::Graphics::Image& image, const Box& dest, float opacity)
{
    if (! image.isValid()) return;
    if (auto* host = owner.getHost())
        g.drawImage (host->getImageCache().get (image), dest, opacity);
}

void Painter::drawTiled (const eacp::Graphics::Image& image, const Box& area, float radius, Point start, float pixelsPerPoint, Color tint)
{
    auto* host = owner.getHost();
    if (! image.isValid() || host == nullptr || area.w <= 0 || area.h <= 0) return;
    const auto ref = host->getImageCache().get (image);
    const float tw = (float) image.width() / pixelsPerPoint, th = (float) image.height() / pixelsPerPoint;
    auto wrap = [] (float v, float size) { v = std::fmod (v, size); return v < 0 ? v + size : v; };
    const eacp::UI::ImageStyle style { tint };
    float sy = wrap (start.y, th);
    for (float y = area.y; y < area.getBottom(); sy = 0)
    {
        const float h = std::min (th - sy, area.getBottom() - y);
        float sx = wrap (start.x, tw);
        for (float x = area.x; x < area.getRight(); sx = 0)
        {
            const float w = std::min (tw - sx, area.getRight() - x);
            const Box source { sx * pixelsPerPoint, sy * pixelsPerPoint, w * pixelsPerPoint, h * pixelsPerPoint };
            if (radius > 0) g.drawImage (ref, source, { x, y, w, h }, eacp::UI::RoundedRect { area, radius }, style);
            else g.drawImage (ref, source, { x, y, w, h }, style);
            x += w;
        }
        y += h;
    }
}

// ------------------------------------------------------------------------------------------ input
float Mouse::distanceFromDragStart() const
{
    return std::hypot (position.x - downPosition.x, position.y - downPosition.y);
}

Mouse toMouse (const eacp::UI::MouseEvent& e)
{
    Mouse m;
    m.position = e.position;
    m.downPosition = e.downPosition;
    m.mods.shift = e.modifiers.shift;
    m.mods.command = e.modifiers.command;
    m.mods.alt = e.modifiers.alt;
    m.mods.control = e.modifiers.control;
    m.mods.rightButton = e.button == eacp::Graphics::MouseButton::Right;
    m.clicks = e.clickCount;
    m.wheelX = e.wheelDelta.x;
    m.wheelY = e.wheelDelta.y;
    m.preciseWheel = e.preciseWheel;
    m.magnify = e.magnifyScale;
    return m;
}

Key toKey (const eacp::UI::KeyEvent& e)
{
    namespace kc = eacp::Graphics::KeyCode;
    Key k;
    k.mods.shift = e.modifiers.shift;
    k.mods.command = e.modifiers.command;
    k.mods.alt = e.modifiers.alt;
    k.mods.control = e.modifiers.control;
    k.text = e.characters;
    switch (e.keyCode)
    {
        case kc::Return: k.key = Key::returnKey; return k;
        case kc::Escape: k.key = Key::escape; return k;
        case kc::Delete: k.key = Key::backspace; return k;
        case 0x75: k.key = Key::del; return k;   // forward delete
        case kc::Tab: k.key = Key::tab; return k;
        case kc::LeftArrow: k.key = Key::left; return k;
        case kc::RightArrow: k.key = Key::right; return k;
        case kc::UpArrow: k.key = Key::up; return k;
        case kc::DownArrow: k.key = Key::down; return k;
        case kc::Home: k.key = Key::home; return k;
        case kc::End: k.key = Key::end; return k;
        case kc::PageUp: k.key = Key::pageUp; return k;
        case kc::PageDown: k.key = Key::pageDown; return k;
        case kc::F1: k.key = Key::f1; return k;
        default: break;
    }
    const auto& c = e.charactersIgnoringModifiers.empty() ? e.characters : e.charactersIgnoringModifiers;
    if (! c.empty())
    {
        const unsigned char first = (unsigned char) c[0];
        k.key = first < 0x80 ? std::tolower (first) : first;   // (non-ASCII: its first byte, enough for "is it a letter")
    }
    return k;
}

Modifiers currentModifiers()
{
    const auto m = eacp::Graphics::Keyboard::getModifiers();   // (the whole app's, not one window's)
    Modifiers out;
    out.shift = m.shift; out.command = m.command; out.alt = m.alt; out.control = m.control;
    return out;
}

// ------------------------------------------------------------------------------------------ Component
Component::Component() { setInterceptsMouseClicks (true); }
Component::~Component() = default;

void Component::setSize (float w, float h)
{
    const auto b = getBox();
    if (b.w == w && b.h == h) return;
    setBounds (Box { b.x, b.y, w, h });
    if (onSizeChanged) onSizeChanged();
}

void Component::setTopLeftPosition (float x, float y)
{
    const auto b = getBox();
    setBounds (Box { x, y, b.w, b.h });
}

void Component::centreWithSize (float w, float h)
{
    if (auto* p = getParentComponent()) setBounds (Box { (p->getWidth() - w) * 0.5f, (p->getHeight() - h) * 0.5f, w, h });
    else setSize (w, h);
}

void Component::setEnabled (bool e)
{
    if (enabled == e) return;
    enabled = e;
    repaint();
    for (auto* c : getChildren()) c->repaint();
}

bool Component::isEnabled() const
{
    for (const eacp::UI::Component* c = this; c != nullptr; c = c->getParentComponent())
        if (auto* k = dynamic_cast<const Component*> (c); k != nullptr && ! k->enabled) return false;
    return true;
}

void Component::repaint()
{
    eacp::UI::Component::repaint();
    for (auto* c : getChildren())
    {
        if (auto* k = dynamic_cast<Component*> (c)) k->repaint();
        else c->repaint();
    }
}

void Component::setAlpha (float a)
{
    alpha = a;
    repaint();
}

Window* Component::getWindow() const { return Window::of (getHost()); }

eacp::UI::PathShape& Component::pathSlot (int index)
{
    while ((int) paths.size() <= index) paths.push_back (std::make_unique<eacp::UI::PathShape> (*this));
    return *paths[(size_t) index];
}

void Component::paint (eacp::UI::Graphics& g)
{
    beginPaths();
    Painter p (g, *this);
    paint (p);
}

void Component::paintOverChildren (eacp::UI::Graphics& g)
{
    Painter p (g, *this);
    paintOverChildren (p);
}

namespace
{
std::vector<std::pair<int, std::function<void (Component&)>>>& mouseDownListeners()
{
    static std::vector<std::pair<int, std::function<void (Component&)>>> l;
    return l;
}
} // namespace

int addMouseDownListener (std::function<void (Component&)> f)
{
    static int next = 1;
    mouseDownListeners().emplace_back (next, std::move (f));
    return next++;
}

void removeMouseDownListener (int id)
{
    auto& l = mouseDownListeners();
    l.erase (std::remove_if (l.begin(), l.end(), [id] (const auto& p) { return p.first == id; }), l.end());
}

bool isWithin (const eacp::UI::Component& c, const eacp::UI::Component& ancestor)
{
    for (const eacp::UI::Component* p = &c; p != nullptr; p = p->getParentComponent())
        if (p == &ancestor) return true;
    return false;
}

void Component::mouseDown (const eacp::UI::MouseEvent& e)
{
    const auto listeners = mouseDownListeners();   // (a copy: a listener may remove itself)
    for (const auto& [id, f] : listeners) f (*this);
    if (isEnabled()) mouseDown (toMouse (e));
}
void Component::mouseDrag (const eacp::UI::MouseEvent& e) { if (isEnabled()) mouseDrag (toMouse (e)); }
void Component::mouseUp (const eacp::UI::MouseEvent& e) { if (isEnabled()) mouseUp (toMouse (e)); }
void Component::mouseMove (const eacp::UI::MouseEvent& e) { if (isEnabled()) mouseMove (toMouse (e)); }
void Component::mouseEnter (const eacp::UI::MouseEvent& e)
{
    if (auto* w = getWindow()) w->hovered (this);
    if (isEnabled()) mouseEnter (toMouse (e));
}
void Component::mouseExit (const eacp::UI::MouseEvent& e)
{
    if (auto* w = getWindow()) w->unhovered (this);
    if (isEnabled()) mouseExit (toMouse (e));
}
void Component::mouseDoubleClick (const eacp::UI::MouseEvent& e) { if (isEnabled()) mouseDoubleClick (toMouse (e)); }
bool Component::mouseWheelMove (const eacp::UI::MouseEvent& e)
{
    if (! wantsWheel() || ! isEnabled()) return false;
    mouseWheelMove (toMouse (e));
    return true;
}
bool Component::mouseMagnify (const eacp::UI::MouseEvent& e)
{
    if (! isEnabled()) return false;
    mouseMagnify (toMouse (e));
    return true;
}
bool Component::keyDown (const eacp::UI::KeyEvent& e) { return keyPressed (toKey (e)); }

// ------------------------------------------------------------------------------------------ time
Timer::~Timer() { stopTimer(); }

void Timer::startTimer (int ms)
{
    running = std::make_unique<eacp::Threads::Timer> ([this] { timerCallback(); }, eacp::Time::MS { (std::int64_t) std::max (1, ms) });
}

void Timer::stopTimer() { running.reset(); }

void callAsync (std::function<void()> fn) { eacp::Threads::callAsync (std::move (fn)); }
void callAfter (int ms, std::function<void()> fn) { eacp::Threads::callAfter (eacp::Time::MS { (std::int64_t) std::max (0, ms) }, std::move (fn)); }

double milliseconds()
{
    using namespace std::chrono;
    return (double) duration_cast<microseconds> (steady_clock::now().time_since_epoch()).count() / 1000.0;
}

std::function<void()> ifAlive (const Watch& w, std::function<void()> fn)
{
    return [h = w.handle(), fn = std::move (fn)] { if (auto t = h.lock(); t && *t) fn(); };
}
} // namespace wuvi::ui
