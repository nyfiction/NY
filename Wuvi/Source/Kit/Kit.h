#pragma once
// Wuvi's UI kit (a copy of Wuv's, 2026-12-13; Wuv 0.45.0 made it): the window's building blocks on eacp's component UI (makeasound's graphics library), so
// the window no longer needs JUCE. eacp draws on the GPU and renders headless too, which keeps --snapshot working.
// Here: rectangles, colours, fonts, the painter, the base component (mouse, keys, enabled state, tooltips),
// timers and calls on the message thread. Widgets.h, Window.h, Menus.h and Settings.h build on it.
#include <eacp/UI/UI.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wuvi::ui
{
using Color = eacp::UI::Color;
using Point = eacp::UI::Point;
using Font = eacp::UI::Font;

// ------------------------------------------------------------------------------------------ geometry
// A rectangle in points (float), with the layout operations Wuv's screens use
struct Box
{
    float x = 0, y = 0, w = 0, h = 0;
    constexpr Box() = default;
    constexpr Box (float x_, float y_, float w_, float h_) : x (x_), y (y_), w (w_), h (h_) {}
    Box (const eacp::UI::Rect& r) : x (r.x), y (r.y), w (r.w), h (r.h) {}
    operator eacp::UI::Rect() const { return { x, y, w, h }; }

    float getX() const { return x; }
    float getY() const { return y; }
    float getWidth() const { return w; }
    float getHeight() const { return h; }
    float getRight() const { return x + w; }
    float getBottom() const { return y + h; }
    float getCentreX() const { return x + w * 0.5f; }
    float getCentreY() const { return y + h * 0.5f; }
    Point getCentre() const { return { getCentreX(), getCentreY() }; }
    Point getTopLeft() const { return { x, y }; }
    bool isEmpty() const { return w <= 0 || h <= 0; }
    bool contains (Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    bool contains (float px, float py) const { return contains (Point { px, py }); }
    bool intersects (const Box& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
    Box getIntersection (const Box& o) const;
    Box getUnion (const Box& o) const;

    Box reduced (float d) const { return reduced (d, d); }
    Box reduced (float dx, float dy) const { return { x + dx, y + dy, std::max (0.f, w - 2 * dx), std::max (0.f, h - 2 * dy) }; }
    Box expanded (float d) const { return expanded (d, d); }
    Box expanded (float dx, float dy) const { return { x - dx, y - dy, w + 2 * dx, h + 2 * dy }; }
    Box translated (float dx, float dy) const { return { x + dx, y + dy, w, h }; }
    Box withX (float v) const { return { v, y, w, h }; }
    Box withY (float v) const { return { x, v, w, h }; }
    Box withWidth (float v) const { return { x, y, v, h }; }
    Box withHeight (float v) const { return { x, y, w, v }; }
    Box withSize (float nw, float nh) const { return { x, y, nw, nh }; }
    Box withPosition (float nx, float ny) const { return { nx, ny, w, h }; }
    Box withLeft (float v) const { return { v, y, std::max (0.f, x + w - v), h }; }     // keeps the right edge
    Box withRight (float v) const { return { x, y, std::max (0.f, v - x), h }; }
    Box withTop (float v) const { return { x, v, w, std::max (0.f, y + h - v) }; }      // keeps the bottom
    Box withBottom (float v) const { return { x, y, w, std::max (0.f, v - y) }; }
    Box withTrimmedLeft (float d) const { return withLeft (x + d); }
    Box withTrimmedRight (float d) const { return withWidth (std::max (0.f, w - d)); }
    Box withTrimmedTop (float d) const { return withTop (y + d); }
    Box withTrimmedBottom (float d) const { return withHeight (std::max (0.f, h - d)); }
    Box withSizeKeepingCentre (float nw, float nh) const { return { x + (w - nw) * 0.5f, y + (h - nh) * 0.5f, nw, nh }; }
    Box removeFromTop (float d);
    Box removeFromBottom (float d);
    Box removeFromLeft (float d);
    Box removeFromRight (float d);
    Box rounded() const;   // to whole points (crisp lines)
    bool operator== (const Box&) const = default;
};

// ------------------------------------------------------------------------------------------ colours and fonts
// 0xAARRGGBB, as Wuv's theme writes its colours
inline Color argb (std::uint32_t c) { return Color::fromARGB (c); }
inline Color withMultipliedAlpha (Color c, float m) { return c.withAlpha (c.a * m); }

// The interface font (the system's) and a fixed-width one (Menlo), in points
Font uiFont (float size, bool bold = false);
Font monoFont (float size);
// The width of a string in a font, in points (needs no window)
float textWidth (std::string_view text, const Font& font);

// ------------------------------------------------------------------------------------------ drawing
enum class Align
{
    left, centred, right,              // horizontally, vertically centred
    topLeft, centredTop, topRight,
    bottomLeft, centredBottom, bottomRight
};

class Component;

// A path being built (lines, curves, shapes), then filled or stroked by a Painter
using PathBuilder = eacp::GPUWidgets::Path;

class Painter
{
public:
    Painter (eacp::UI::Graphics&, Component& owner);
    eacp::UI::Graphics& raw() { return g; }

    void setColour (Color c) { g.clearGradient(); g.setColour (c); }   // (ends a gradient: eacp keeps it otherwise; 0.46.0)
    void setGradient (Point from, Color a, Point to, Color b);   // a straight two-colour fill, until setColour
    void setFont (const Font& f) { g.setFont (f); }
    void fillAll (Color c) { g.fillAll (c); }
    void fillAll() { g.fillAll(); }
    void fillRect (const Box& r) { g.fillRect (r); }
    void fillRect (float x, float y, float w, float h) { g.fillRect ({ x, y, w, h }); }
    void fillRoundedRect (const Box& r, float radius) { g.fillRoundedRect (r, radius); }
    void drawRect (const Box& r, float thickness = 1.f) { g.drawRect (r, thickness); }
    void drawRoundedRect (const Box& r, float radius, float thickness = 1.f) { g.drawRoundedRect (r, radius, thickness); }
    void drawLine (float x1, float y1, float x2, float y2, float thickness = 1.f) { g.drawLine ({ x1, y1 }, { x2, y2 }, thickness); }
    void drawHorizontalLine (float y, float left, float right) { g.fillRect ({ left, y, right - left, 1.f }); }
    void drawVerticalLine (float x, float top, float bottom) { g.fillRect ({ x, top, 1.f, bottom - top }); }
    void fillEllipse (const Box& r);
    void drawEllipse (const Box& r, float thickness);
    // Text in a box: one line, cut with "..." when too long (or left as it is, ellipsis = false)
    void drawText (std::string_view text, const Box& area, Align align = Align::left, bool ellipsis = true);
    // Several lines (wrapped at spaces to the width); returns the height used
    float drawWrapped (std::string_view text, const Box& area, Align align = Align::topLeft, float lineSpacing = 1.0f);
    float textWidth (std::string_view text) const { return g.measureText (text); }
    void fillPath (const PathBuilder&);
    void strokePath (const PathBuilder&, float thickness, bool rounded = true);
    // dashes along the path: `on` points drawn, `off` left out, flat ends (eacp's dashPath; 1.0.1)
    void strokeDashed (const PathBuilder&, float thickness, float on, float off);
    void drawDashedLine (float x0, float y0, float x1, float y1, float on, float off, float thickness = 1.f);
    void drawPolyline (const std::vector<Point>&, float thickness);   // (a stroked path through the points)
    void drawImage (const eacp::Graphics::Image&, const Box& dest, float opacity = 1.f);
    // A seamless picture repeated over a box (never stretched): `start` = the place in it (points) the box begins at;
    // the box's corners rounded; `tint` multiplies its colours
    void drawTiled (const eacp::Graphics::Image&, const Box& area, float radius, Point start, float pixelsPerPoint, Color tint);
    void clipTo (const Box& r) { g.reduceClipRegion (r); }
    void save() { g.saveState(); }
    void restore() { g.restoreState(); }
    void translate (float dx, float dy) { g.translate (dx, dy); }

private:
    eacp::UI::Graphics& g;
    Component& owner;
};

// ------------------------------------------------------------------------------------------ input
struct Modifiers
{
    bool shift = false, command = false, alt = false, control = false, rightButton = false;
    bool isShiftDown() const { return shift; }
    bool isCommandDown() const { return command; }
    bool isAltDown() const { return alt; }
    bool isCtrlDown() const { return control; }
    bool isPopupMenu() const { return rightButton || control; }   // a right click or a Control-click
    bool isAnyModifierKeyDown() const { return shift || command || alt || control; }
};

struct Mouse
{
    Point position, downPosition;
    Modifiers mods;
    int clicks = 1;
    float wheelX = 0, wheelY = 0;   // the wheel's movement (points; precise for trackpads)
    bool preciseWheel = false;
    float magnify = 1.f;            // a trackpad pinch: the scale this event asks for
    float x() const { return position.x; }
    float y() const { return position.y; }
    float distanceFromDragStartX() const { return position.x - downPosition.x; }
    float distanceFromDragStartY() const { return position.y - downPosition.y; }
    float distanceFromDragStart() const;
    bool mouseWasDragged() const { return distanceFromDragStart() > 3.f; }
};

// A key press: `key` is a character in lower case ('a', ' ', '-') or one of the codes below
struct Key
{
    enum Code : int { none = 0, returnKey = 0x110000, escape, backspace, del, tab, left, right, up, down, home, end, pageUp, pageDown,
                      f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12 };
    int key = none;
    Modifiers mods;
    std::string text;   // what it types (for text fields)
    bool is (int k, bool command = false, bool shift = false, bool alt = false) const
    {
        return key == k && mods.command == command && mods.shift == shift && mods.alt == alt;
    }
};

// ------------------------------------------------------------------------------------------ the component
class Window;

class Component : public eacp::UI::Component
{
public:
    Component();
    ~Component() override;

    // --- size and place (points) ---
    void setBounds (const Box& r) { eacp::UI::Component::setBounds (r); }
    void setBounds (float x, float y, float w, float h) { setBounds (Box { x, y, w, h }); }
    void setSize (float w, float h);
    void setTopLeftPosition (float x, float y);
    void centreWithSize (float w, float h);
    Box getBox() const { return eacp::UI::Component::getBounds(); }
    Box getLocalBox() const { return { 0, 0, getWidth(), getHeight() }; }
    float getX() const { return getBox().x; }
    float getY() const { return getBox().y; }
    float getRight() const { return getBox().getRight(); }
    float getBottom() const { return getBox().getBottom(); }
    // a size change of a child (a plug-in's window, say) - the parent may follow
    std::function<void()> onSizeChanged;

    // --- state ---
    void setEnabled (bool);
    bool isEnabled() const;   // false if it or a parent is disabled (then it ignores the mouse and draws dimmed)
    void setTooltip (std::string text) { tooltipText = std::move (text); }
    const std::string& getTooltip() const { return tooltipText; }
    void setAlpha (float a);
    // 1.0.7: redraws this component AND the ones inside it, as Wuv's window code (ported from JUCE, where a repaint
    // covered the children's area) expects. eacp's own repaint() redraws only the one component: a tab told about an
    // edit redrew itself but not its waveform, which stayed stale until something else redrew it.
    void repaint();
    float getAlpha() const { return alpha; }
    void setOpaque (bool) {}   // (eacp composites everything: kept for readability where it was)

    // The window it's in (null when off screen or in a snapshot)
    Window* getWindow() const;

    // --- for subclasses ---
    virtual void paint (Painter&) {}
    virtual void paintOverChildren (Painter&) {}
    virtual void mouseDown (const Mouse&) {}
    virtual void mouseDrag (const Mouse&) {}
    virtual void mouseUp (const Mouse&) {}
    virtual void mouseMove (const Mouse&) {}
    virtual void mouseEnter (const Mouse&) {}
    virtual void mouseExit (const Mouse&) {}
    virtual void mouseDoubleClick (const Mouse&) {}
    virtual void mouseWheelMove (const Mouse&) {}   // (unhandled: passed to the parent)
    virtual bool wantsWheel() const { return false; }
    virtual void mouseMagnify (const Mouse&) {}
    virtual bool keyPressed (const Key&) { return false; }

    // a polyline or shape drawn during paint keeps its rasterized form between frames (see Painter)
    eacp::UI::PathShape& pathSlot (int index);
    void beginPaths() { pathsUsed = 0; }
    int takePathSlot() { return pathsUsed++; }

private:
    void paint (eacp::UI::Graphics&) final;
    void paintOverChildren (eacp::UI::Graphics&) final;
    void mouseDown (const eacp::UI::MouseEvent&) final;
    void mouseDrag (const eacp::UI::MouseEvent&) final;
    void mouseUp (const eacp::UI::MouseEvent&) final;
    void mouseMove (const eacp::UI::MouseEvent&) final;
    void mouseEnter (const eacp::UI::MouseEvent&) final;
    void mouseExit (const eacp::UI::MouseEvent&) final;
    void mouseDoubleClick (const eacp::UI::MouseEvent&) final;
    bool mouseWheelMove (const eacp::UI::MouseEvent&) final;
    bool mouseMagnify (const eacp::UI::MouseEvent&) final;
    bool keyDown (const eacp::UI::KeyEvent&) final;

    std::vector<std::unique_ptr<eacp::UI::PathShape>> paths;
    int pathsUsed = 0;
    bool enabled = true;
    float alpha = 1.f;
    std::string tooltipText;
};

Mouse toMouse (const eacp::UI::MouseEvent&);
// Told of every mouse press on any component, before the component itself (a floating panel closes on a click
// outside it). Several may listen; each returns its id for removeMouseDownListener.
int addMouseDownListener (std::function<void (Component&)>);
void removeMouseDownListener (int id);
bool isWithin (const eacp::UI::Component& c, const eacp::UI::Component& ancestor);   // c is ancestor or inside it
Key toKey (const eacp::UI::KeyEvent&);
Modifiers currentModifiers();

// ------------------------------------------------------------------------------------------ time
// Calls timerCallback (on the message thread) every interval until stopped
class Timer
{
public:
    virtual ~Timer();
    void startTimer (int milliseconds);
    void startTimerHz (int perSecond) { startTimer (std::max (1, 1000 / std::max (1, perSecond))); }
    void stopTimer();
    bool isTimerRunning() const { return running != nullptr; }
    virtual void timerCallback() = 0;

private:
    std::unique_ptr<eacp::Threads::Timer> running;
};

// A callback on the message thread soon (after the current event), or after a delay. `alive` (optional) is checked
// first: a component that may be gone by then passes its own Watch.
void callAsync (std::function<void()>);
void callAfter (int milliseconds, std::function<void()>);
// Milliseconds since an arbitrary start (for timing)
double milliseconds();

// Is the object still there? A Watch hands out tokens that turn false when it is destroyed.
class Watch
{
public:
    Watch() : token (std::make_shared<bool> (true)) {}
    ~Watch() { *token = false; }
    Watch (const Watch&) = delete;
    Watch& operator= (const Watch&) = delete;
    std::weak_ptr<bool> handle() const { return token; }
private:
    std::shared_ptr<bool> token;
};
// fn, run only if the watched object still exists
std::function<void()> ifAlive (const Watch&, std::function<void()> fn);
} // namespace wuvi::ui
