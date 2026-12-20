// Chop's drawing (1.3.0; 2.1.0 on eacp's component UI): colours, boxes, type, and a Canvas that draws through
// eacp::UI::Graphics in the component being painted. Everything Chop's window draws goes through here.
//
// Sizes of type are the cap-to-descender height Chop's screens were designed with (a "13" reads as before), not
// points: Type converts (and spaces the system font's letters as CoreText did: see Canvas.cpp).

#pragma once

#include <eacp/UI/UI.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sc::gui
{
struct Rgb
{
    float r = 0, g = 0, b = 0, a = 1;
    static constexpr Rgb hex (std::uint32_t argb)
    {
        return { (float) ((argb >> 16) & 255) / 255.0f, (float) ((argb >> 8) & 255) / 255.0f, (float) (argb & 255) / 255.0f,
                 (float) ((argb >> 24) & 255) / 255.0f };
    }
    constexpr Rgb withAlpha (float alpha) const { return { r, g, b, alpha }; }
    constexpr Rgb fade (float k) const { return { r, g, b, a * k }; }     // the alpha multiplied
    Rgb lighter (float amount) const;                                     // towards white (0..1)
    Rgb darker (float amount) const;                                      // towards black (0..1)
    Rgb greyer (float k) const;                                           // saturation x k
};

struct Box
{
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    bool empty() const { return w <= 0 || h <= 0; }
    bool contains (float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    Box inset (float dx, float dy) const { return { x + dx, y + dy, w - 2 * dx, h - 2 * dy }; }
    Box inset (float d) const { return inset (d, d); }
    Box at (float nx, float ny) const { return { nx, ny, w, h }; }
    Box sized (float nw, float nh) const { return { x, y, nw, nh }; }
    Box centred (float nw, float nh) const { return { cx() - nw * 0.5f, cy() - nh * 0.5f, nw, nh }; }
    Box top (float nh) const { return { x, y, w, nh }; }   // a part, the box unchanged
    Box bottomPart (float nh) const { return { x, y + h - nh, w, nh }; }
    Box leftPart (float nw) const { return { x, y, nw, h }; }
    Box rightPart (float nw) const { return { x + w - nw, y, nw, h }; }
    Box fromTop (float top) const { return { x, top, w, y + h - top }; }          // a new top edge
    Box toBottom (float bottomEdge) const { return { x, y, w, bottomEdge - y }; } // a new bottom edge
    Box fromLeft (float left) const { return { left, y, x + w - left, h }; }
    Box toRight (float rightEdge) const { return { x, y, rightEdge - x, h }; }
    // cut a strip off one side: returned, and the box made smaller by it
    Box cutTop (float n) { const Box s { x, y, w, n }; y += n; h -= n; return s; }
    Box cutBottom (float n) { h -= n; return { x, y + h, w, n }; }
    Box cutLeft (float n) { const Box s { x, y, n, h }; x += n; w -= n; return s; }
    Box cutRight (float n) { w -= n; return { x + w, y, n, h }; }
    Box rounded() const;   // whole pixels
};

struct Type
{
    float size = 13;          // Chop's design size (see the header)
    bool bold = false;
    const char* family = nullptr;   // nullptr: the system font; "Menlo", "Georgia"...
    static Type plain (float s) { return { s, false, nullptr }; }
    static Type strong (float s) { return { s, true, nullptr }; }
    static Type mono (float s) { return { s, false, "Menlo" }; }
};

enum class Align { left, centre, right };

// A path: lines, curves, arcs (angles in radians clockwise from twelve o'clock)
class Shape
{
public:
    Shape& moveTo (float x, float y);
    Shape& lineTo (float x, float y);
    Shape& curveTo (float c1x, float c1y, float c2x, float c2y, float x, float y);   // a cubic Bezier
    Shape& close();
    Shape& arc (float cx, float cy, float radius, float from, float to);   // from the current point or a new one
    Shape& roundedBox (Box, float radius, bool topLeft = true, bool topRight = true, bool bottomLeft = true, bool bottomRight = true);
    Shape& ellipse (Box);
    bool empty() const { return path.isEmpty(); }
    const eacp::GPUWidgets::Path& handle() const { return path; }

private:
    eacp::GPUWidgets::Path path;
    bool started = false;
};

class Widget;

// Draws into the component being painted. Filled and stroked shapes go through that component's own PathShapes,
// reused slot by slot from one paint to the next (eacp rasterizes a shape only when its geometry changes).
class Canvas
{
public:
    Canvas (eacp::UI::Graphics&, Widget& owner, float alpha = 1.0f);

    void colour (Rgb);
    void fillAll (Rgb, Box);
    void fill (Box);
    void fillRound (Box, float radius);
    void outlineRound (Box, float radius, float width);
    void outline (Box, float width);
    void fillEllipse (Box);
    void outlineEllipse (Box, float width);
    void line (float x1, float y1, float x2, float y2, float width, bool roundEnds = false);
    void fill (const Shape&);
    void stroke (const Shape&, float width, bool roundEnds = false);
    void strokeDashed (const Shape&, float width, float dash, float gap);
    void dashedLine (float x1, float y1, float x2, float y2, float width, float dash, float gap);

    // one line, in the box (vertically centred), cut with an ellipsis if it doesn't fit (or made smaller, down to
    // `squeeze` of its size, first)
    void text (const std::string&, Box, Type, Align = Align::left, float squeeze = 1.0f);
    // wrapped at word boundaries and at "\n", from the box's top; the lines that fit; returns how many it drew
    int wrapped (const std::string&, Box, Type, Align = Align::left, float lineGap = 1.0f, int maxLines = 1000);
    static std::vector<std::string> lines (const std::string&, float width, Type);   // as wrapped would break it
    static float width (const std::string&, Type);
    static float lineHeight (Type);
    static eacp::UI::Font fontOf (Type);   // the font a Type is drawn in

    void save();
    void restore();
    void clip (Box);
    void translate (float dx, float dy);
    void alpha (float a);   // every later drawing faded (until restore)

    eacp::UI::Graphics& raw() { return g; }
    eacp::UI::ImageRef texture (const eacp::Graphics::Image&);   // the picture as the window's host holds it (Metal.cpp)
    float faded() const { return fade; }

private:
    eacp::UI::PathShape& slot();
    eacp::UI::Color colourOf (Rgb c) const { return { c.r, c.g, c.b, c.a * fade }; }

    eacp::UI::Graphics& g;
    Widget& owner;
    Rgb current;
    float fade = 1.0f;
    struct Saved { Rgb colour; float fade; };
    std::vector<Saved> stack;
};
} // namespace sc::gui
