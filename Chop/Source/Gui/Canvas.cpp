#include "Canvas.h"
#include "Widgets.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace sc::gui
{
namespace
{
    namespace UI = eacp::UI;
    namespace GW = eacp::GPUWidgets;
    constexpr float pi = 3.14159265358979f;

    UI::Rect rectOf (Box b) { return { b.x, b.y, b.w, b.h }; }

    UI::ComponentHost& measuring()   // draws nothing: answers how big text is, with no window
    {
        static UI::ComponentHost host;
        return host;
    }

    // Chop's type was designed with CoreText, which draws the system font's "Text" cut, with its own spacing, below
    // ~20 points; eacp draws one cut for every size. The extra space between letters (in points, by design size)
    // that brings eacp's widths to CoreText's, measured with Chop --text-metrics against CoreText (2.1.0)
    float systemSpacing (float size, bool bold)
    {
        static const float sizes[] { 10, 10.5f, 11, 11.5f, 12, 12.5f, 13, 14, 15, 17, 22, 26, 31 };
        static const float plain[] { 0.418f, 0.414f, 0.406f, 0.396f, 0.384f, 0.375f, 0.363f, 0.333f, 0.301f, 0.223f, -0.005f, -0.268f, -0.36f };
        static const float strong[] { 0.479f, 0.477f, 0.473f, 0.466f, 0.456f, 0.450f, 0.441f, 0.418f, 0.392f, 0.326f, 0.133f, -0.071f, -0.087f };
        const float* v = bold ? strong : plain;
        constexpr int n = (int) std::size (sizes);
        if (size <= sizes[0])
            return v[0];
        for (int i = 1; i < n; ++i)
            if (size <= sizes[i])
                return v[i - 1] + (v[i] - v[i - 1]) * (size - sizes[i - 1]) / (sizes[i] - sizes[i - 1]);
        return v[n - 1];
    }

    // the end of the UTF-8 character that starts at i
    size_t nextChar (const std::string& s, size_t i)
    {
        ++i;
        while (i < s.size() && ((unsigned char) s[i] & 0xc0) == 0x80)
            ++i;
        return i;
    }

    GW::StrokeStyle strokeStyle (float width, bool round)
    {
        GW::StrokeStyle st;
        st.width = width;
        st.cap = round ? GW::LineCap::Round : GW::LineCap::Butt;
        st.join = round ? GW::LineJoin::Round : GW::LineJoin::Miter;
        return st;
    }
} // namespace

Rgb Rgb::lighter (float k) const { return { r + (1 - r) * k, g + (1 - g) * k, b + (1 - b) * k, a }; }
Rgb Rgb::darker (float k) const { return { r * (1 - k), g * (1 - k), b * (1 - k), a }; }
Rgb Rgb::greyer (float k) const
{
    const float grey = 0.299f * r + 0.587f * g + 0.114f * b;
    return { grey + (r - grey) * k, grey + (g - grey) * k, grey + (b - grey) * k, a };
}

Box Box::rounded() const
{
    const float l = std::round (x), t = std::round (y);
    return { l, t, std::round (x + w) - l, std::round (y + h) - t };
}

// --- Shape ---
Shape& Shape::moveTo (float x, float y) { path.moveTo ({ x, y }); started = true; return *this; }
Shape& Shape::lineTo (float x, float y)
{
    if (! started)
        return moveTo (x, y);
    path.lineTo ({ x, y });
    return *this;
}
Shape& Shape::curveTo (float c1x, float c1y, float c2x, float c2y, float x, float y)
{
    if (! started)
        moveTo (c1x, c1y);
    path.cubicTo (c1x, c1y, c2x, c2y, x, y);
    return *this;
}
Shape& Shape::close() { path.close(); return *this; }
Shape& Shape::arc (float cx, float cy, float radius, float from, float to)
{
    path.addCentredArc (cx, cy, radius, radius, 0.0f, from, to, ! started);
    started = true;
    return *this;
}
Shape& Shape::roundedBox (Box b, float r, bool tl, bool tr, bool bl, bool br)
{
    r = std::max (0.0f, std::min (r, std::min (b.w, b.h) * 0.5f));
    const float x0 = b.x, y0 = b.y, x1 = b.right(), y1 = b.bottom(), d = 2 * r;
    path.moveTo ({ x0 + (tl ? r : 0), y0 });
    if (tr) path.addArc ({ x1 - d, y0, d, d }, 0.0f, pi * 0.5f); else path.lineTo ({ x1, y0 });
    if (br) path.addArc ({ x1 - d, y1 - d, d, d }, pi * 0.5f, pi); else path.lineTo ({ x1, y1 });
    if (bl) path.addArc ({ x0, y1 - d, d, d }, pi, pi * 1.5f); else path.lineTo ({ x0, y1 });
    if (tl) path.addArc ({ x0, y0, d, d }, pi * 1.5f, pi * 2.0f); else path.lineTo ({ x0, y0 });
    path.close();
    started = true;
    return *this;
}
Shape& Shape::ellipse (Box b)
{
    path.addEllipse (rectOf (b));
    started = true;
    return *this;
}

// --- Canvas ---
Canvas::Canvas (UI::Graphics& gr, Widget& o, float a) : g (gr), owner (o), fade (a) {}

UI::PathShape& Canvas::slot()
{
    auto& shapes = owner.shapes;
    if (owner.nextShape >= shapes.size())
        shapes.push_back (std::make_unique<UI::PathShape> (owner));
    return *shapes[owner.nextShape++];
}

void Canvas::colour (Rgb c)
{
    current = c;
    g.clearGradient();
    g.setColour (colourOf (c));
}
void Canvas::fillAll (Rgb c, Box b) { colour (c); fill (b); }
void Canvas::fill (Box b) { if (! b.empty()) g.fillRect (rectOf (b)); }
void Canvas::fillRound (Box b, float r)
{
    if (! b.empty())
        g.fillRoundedRect (rectOf (b), std::min (r, std::min (b.w, b.h) * 0.5f));
}
void Canvas::outlineRound (Box b, float r, float w)
{
    // the line centred on the box's edge (half of it outside), as Chop's drawing was designed
    if (b.empty())
        return;
    Shape s;
    s.roundedBox (b, r);
    stroke (s, w);
}
void Canvas::outline (Box b, float w)
{
    if (! b.empty())
        g.drawRect (rectOf (b), w);
}
void Canvas::fillEllipse (Box b)
{
    if (b.empty())
        return;
    Shape s;
    s.ellipse (b);
    fill (s);
}
void Canvas::outlineEllipse (Box b, float w)
{
    if (b.empty())
        return;
    Shape s;
    s.ellipse (b.inset (w * 0.5f));
    stroke (s, w);
}
void Canvas::line (float x1, float y1, float x2, float y2, float w, bool roundEnds)
{
    if (! roundEnds)
    {
        g.drawLine ({ x1, y1 }, { x2, y2 }, w);
        return;
    }
    Shape s;
    s.moveTo (x1, y1).lineTo (x2, y2);
    stroke (s, w, true);
}
void Canvas::dashedLine (float x1, float y1, float x2, float y2, float w, float dash, float gap)
{
    Shape s;
    s.moveTo (x1, y1).lineTo (x2, y2);
    strokeDashed (s, w, dash, gap);
}
void Canvas::fill (const Shape& s)
{
    if (s.empty())
        return;
    auto& shape = slot();
    shape.setPath (s.handle());
    g.fillPath (shape);
}
void Canvas::stroke (const Shape& s, float w, bool roundEnds)
{
    if (s.empty())
        return;
    auto& shape = slot();
    shape.setStroke (s.handle(), strokeStyle (w, roundEnds));
    g.fillPath (shape);
}
void Canvas::strokeDashed (const Shape& s, float w, float dash, float gap)
{
    if (s.empty())
        return;
    GW::DashPattern pattern;
    pattern.lengths = { dash, gap };
    auto& shape = slot();
    shape.setPath (GW::strokeToFill (GW::dashPath (s.handle(), pattern), strokeStyle (w, false)));
    g.fillPath (shape);
}

UI::ImageRef Canvas::texture (const eacp::Graphics::Image& image)
{
    auto* host = owner.getHost();
    return host != nullptr && image.isValid() ? host->getImageCache().get (image) : UI::ImageRef();
}

// --- text ---
UI::Font Canvas::fontOf (Type t)
{
    // a design size is the cap-to-descender height as CoreText reported it: the fonts Chop uses come to ~1.19 x the
    // point size (eacp's own metrics say ~1.165, which would draw everything 2 % bigger than designed)
    UI::Font f;
    f.family = t.family != nullptr ? t.family : UI::defaultUIFontFamily();
    f.style = t.bold ? UI::FontStyle::Bold : UI::FontStyle::Regular;
    f.pointSize = t.size / 1.19f;
    if (t.family == nullptr)
        f.letterSpacing = systemSpacing (t.size, t.bold);
    return f;
}

float Canvas::lineHeight (Type t)
{
    const auto m = measuring().getFontMetrics (fontOf (t));
    return m.ascent + m.descent;
}

float Canvas::width (const std::string& s, Type t)
{
    return s.empty() ? 0.0f : measuring().measureText (s, fontOf (t));
}

void Canvas::text (const std::string& s, Box b, Type t, Align align, float squeeze)
{
    if (s.empty() || b.w <= 0)
        return;
    auto font = fontOf (t);
    float w = measuring().measureText (s, font);
    // too wide: smaller first (down to `squeeze` of the size), then cut with an ellipsis
    if (w > b.w && squeeze < 1.0f)
    {
        const float k = std::max (squeeze, b.w / w);
        font.pointSize *= k;
        w = measuring().measureText (s, font);
    }
    std::string shown = s;
    if (w > b.w + 0.5f)
    {
        const std::string dots = "\xe2\x80\xa6";
        std::vector<size_t> ends;   // where each character ends: the longest start that fits with the dots
        for (size_t i = 0; i < s.size(); i = nextChar (s, i))
            ends.push_back (i);
        ends.push_back (s.size());
        size_t a = 0, z = ends.size() - 1;
        while (a < z)
        {
            const size_t m = (a + z + 1) / 2;
            if (measuring().measureText (s.substr (0, ends[m]) + dots, font) <= b.w)
                a = m;
            else
                z = m - 1;
        }
        shown = s.substr (0, ends[a]);
        while (! shown.empty() && shown.back() == ' ')
            shown.pop_back();
        shown += dots;
        w = measuring().measureText (shown, font);
    }
    const auto m = measuring().getFontMetrics (font);
    const float x = align == Align::left ? b.x : align == Align::right ? b.right() - w : b.cx() - w * 0.5f;
    const float baseline = std::round (b.cy() + (m.ascent - m.descent) * 0.5f);
    g.setFont (font);
    g.drawText (shown, UI::Point { x, baseline });
}

std::vector<std::string> Canvas::lines (const std::string& s, float w, Type t)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= s.size())
    {
        const auto nl = s.find ('\n', start);
        const std::string para = s.substr (start, nl == std::string::npos ? std::string::npos : nl - start);
        // words into lines
        std::string line;
        size_t i = 0;
        while (i <= para.size())
        {
            const auto sp = para.find (' ', i);
            const std::string word = para.substr (i, sp == std::string::npos ? std::string::npos : sp - i);
            const std::string tryLine = line.empty() ? word : line + " " + word;
            if (! line.empty() && width (tryLine, t) > w)
            {
                lines.push_back (line);
                line = word;
            }
            else
                line = tryLine;
            if (sp == std::string::npos)
                break;
            i = sp + 1;
        }
        lines.push_back (line);
        if (nl == std::string::npos)
            break;
        start = nl + 1;
    }
    return lines;
}

int Canvas::wrapped (const std::string& s, Box b, Type t, Align align, float lineGap, int maxLines)
{
    if (s.empty())
        return 0;
    const auto lines = Canvas::lines (s, b.w, t);
    const float h = lineHeight (t), step = h * lineGap;
    int drawn = 0;
    for (size_t k = 0; k < lines.size() && drawn < maxLines; ++k)
    {
        const float top = b.y + step * (float) k;
        if (top + h > b.bottom() + 0.5f)
            break;
        const bool last = drawn == maxLines - 1 && k + 1 < lines.size();
        text (last ? lines[k] + " \xe2\x80\xa6" : lines[k], { b.x, top, b.w, h }, t, align);
        ++drawn;
    }
    return drawn;
}

// --- state ---
void Canvas::save()
{
    stack.push_back ({ current, fade });
    g.saveState();
}
void Canvas::restore()
{
    g.restoreState();
    if (! stack.empty())
    {
        current = stack.back().colour;
        fade = stack.back().fade;
        stack.pop_back();
    }
    colour (current);
}
void Canvas::clip (Box b) { g.reduceClipRegion (rectOf (b)); }
void Canvas::translate (float dx, float dy) { g.translate (dx, dy); }
void Canvas::alpha (float a)
{
    fade *= a;
    colour (current);
}
} // namespace sc::gui
