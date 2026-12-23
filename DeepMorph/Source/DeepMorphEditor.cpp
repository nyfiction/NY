#include "ResultShape.h"
#include "DeepMorphEditor.h"
#include "DeepMorphPlugin.h"
#include "Help.h"
#include "UserPresets.h"

#include <HostKeys/HostKeys.h>
#include <MeterViews/Meters.h>
#include <MeterViews/Scale.h>
#include <PresetViews/PresetViews.h>
#include <GuideButton/GuideButton.h>
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>

// the panel's background, compiled in (cmake/EmbedFile.cmake)
namespace deepmorph::files
{
extern const unsigned char panelBackground[];
extern const std::size_t panelBackgroundSize;
}

namespace deepmorph
{
namespace ui = eacp::UI;
namespace mv = meterviews;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look (Eeq's, Ox's)
constexpr float titleH = 24, cheekW = 22;
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // 7 to 5 o'clock
constexpr float twoPi = 6.28318531f;
constexpr float panelW = 980, panelH = 620;                       // (the approved mockup's places, point for point)
constexpr int shownCycles = 8;

namespace colour
{
    const Color panel = Color::fromARGB (0xff212226);
    const Color moduleEdge = Color::fromARGB (0xff4f5257);
    const Color plateBottom = Color::fromARGB (0xff27292d);
    const Color stripInk = Color::fromARGB (0xff22252a);
    const Color amberLight = Color::fromARGB (0xfff8c36c), amberDark = Color::fromARGB (0xffcf7f22);
    const Color beigeTop = Color::fromARGB (0xffdfe0dc), beigeBottom = Color::fromARGB (0xffa3a5a2);
    const Color inkTop = Color::fromARGB (0xff2a2c30), inkBottom = Color::fromARGB (0xff111214);
    const Color cream = Color::fromARGB (0xffe8e6dc);
    const Color dimCream = Color::fromARGB (0xff989a98);
    const Color amber = Color::fromARGB (0xfff2a33a);
}

mv::Theme meterTheme()
{
    mv::Theme t;
    t.background = Color::fromARGB (0xff14181a);
    t.frame = Color::fromARGB (0xff4f5257);
    t.label = colour::dimCream;
    return t;
}

ui::Font uiFont (float size, bool bold = false)
{
    ui::Font f;
    f.family = ui::defaultUIFontFamily();
    f.pointSize = size;
    f.style = bold ? ui::FontStyle::Bold : ui::FontStyle::Regular;
    return f;
}
ui::Font serifFont (float size, bool italic)
{
    ui::Font f;
    f.family = "Georgia";
    f.pointSize = size;
    f.style = italic ? ui::FontStyle::BoldItalic : ui::FontStyle::Bold;
    return f;
}

// Worn Enamel (the look of the Deep family): frame, plates and title strips in one picture, 2 pixels
// a point, for exactly this layout (a moved section needs a new one: Resources/deepmorph-background.json). Read once for every open panel.
const eacp::Graphics::Image& wornMetal()
{
    static const eacp::Graphics::Image image = []
    {
        eacp::Graphics::ImageData bytes;
        bytes.resize ((int) files::panelBackgroundSize);
        std::copy_n (files::panelBackground, files::panelBackgroundSize, bytes.begin());
        return eacp::Graphics::Image::decode (bytes);
    }();
    return image;
}

void vGradient (ui::Graphics& g, const Rect& r, Color top, Color bottom)
{
    g.setGradient (ui::Gradient::linear ({ r.x, r.y }, top, { r.x, r.bottom() }, bottom));
}
void fillAmber (ui::Graphics& g, const Rect& r, float radius)
{
    vGradient (g, r, colour::amberLight, colour::amberDark); g.fillRoundedRect (r, radius); g.clearGradient();
    g.setColour (Color::fromARGB (0xff6a3d0c)); g.drawRoundedRect (r, radius, 1);
}
void fillBeige (ui::Graphics& g, const Rect& r, float radius)
{
    vGradient (g, r, colour::beigeTop, colour::beigeBottom); g.fillRoundedRect (r, radius); g.clearGradient();
    g.setColour (Color::fromARGB (0xff131417)); g.drawRoundedRect (r, radius, 1);
}
Rect centred (Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }
Point onCircle (Point c, float angle, float radius) { return { c.x + std::sin (angle) * radius, c.y - std::cos (angle) * radius }; }
void fillCircle (ui::Graphics& g, const Rect& r) { g.fillRoundedRect (r, std::min (r.w, r.h) * 0.5f); }

// ------------------------------------------------------------------------------------------------ parameter link
// One parameter as a control sees it: its value, and edits with the host's gestures (automation records them)
struct Link
{
    DeepMorphPlugin* plugin = nullptr;
    MakeASound::Parameter* param = nullptr;

    float plain() const { return param->getValue(); }
    float norm() const { return param->getNormalized(); }
    std::string text() const { return param->valueToText (plain()); }
    float defaultNorm() const { return param->toNormalized (param->defaultValue()); }
    int steps() const { return param->numSteps(); }
    void begin() { if (auto* l = plugin->hostEditListener()) l->beginParameterEdit (param->index()); }
    void end() { if (auto* l = plugin->hostEditListener()) l->endParameterEdit (param->index()); }
    void set (float normalized)
    {
        param->setNormalized (std::clamp (normalized, 0.0f, 1.0f));
        if (auto* l = plugin->hostEditListener()) l->performParameterEdit (param->index(), param->getNormalized());
    }
    void setPlain (float v) { set (param->toNormalized (std::clamp (v, param->minValue(), param->maxValue()))); }
    void setOnce (float normalized) { begin(); set (normalized); end(); }
    void setPlainOnce (float v) { begin(); setPlain (v); end(); }
};

struct Synced : ui::Component
{
    virtual void sync() {}
    std::function<void (bool over)> onHover;   // for the balloons: the pointer comes and goes; false too on a press
    void mouseEnter (const ui::MouseEvent&) override { if (onHover) onHover (true); }
    void mouseExit (const ui::MouseEvent&) override { if (onHover) onHover (false); }
};
presetviews::Theme presetTheme()
{
    presetviews::Theme t;
    t.panel = Color::fromARGB (0xff1b1c20);
    t.edge = colour::moduleEdge;
    t.accent = colour::amber;
    t.ink = colour::inkBottom;
    t.text = colour::cream;
    t.dimText = colour::dimCream;
    return t;
}
struct HoverPresetBar final : presetviews::PresetBar
{
    using PresetBar::PresetBar;
    std::function<void (bool over)> onHover;
    void mouseEnter (const ui::MouseEvent&) override { if (onHover) onHover (true); }
    void mouseExit (const ui::MouseEvent&) override { if (onHover) onHover (false); }
};
UserPresets& userPresets() { static UserPresets presets; return presets; }
// something to rest the pointer on where nothing else takes it (the meters)
struct HoverArea final : Synced { HoverArea() { setInterceptsMouseClicks (true); } };

// ------------------------------------------------------------------------------------------------ knob (Eeq's, two sizes)
class Knob final : public Synced
{
public:
    Knob (Link l, std::string labelText, float r) : link (l), label (std::move (labelText)), radius (r) { setInterceptsMouseClicks (true); }
    Link link;
    std::string label;
    float radius;
    std::function<bool()> usable;                        // none: always. Unusable: faded into the metal, and the mouse does nothing
    bool enabled() const { return ! usable || usable(); }

    static constexpr float top = 11.0f;                  // over the ring (the ticks)
    static float heightFor (float r) { return top + 2 * r + 46; }

    void sync() override
    {
        const float n = link.norm();
        const bool on = enabled();
        if (n != shown || on != wasOn) { shown = n; wasOn = on; repaint(); }
    }
    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        wasOn = enabled();
        const float w = getLocalBounds().w;
        const Point c { w * 0.5f, top + radius };
        g.setColour (colour::cream.withAlpha (0.7f));
        for (int i = 0; i < 11; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
            g.drawLine (onCircle (c, a, radius + 4.0f), onCircle (c, a, radius + 8.0f), 1.0f);
        }
        const Rect knob = centred (c, radius * 2, radius * 2);
        g.setColour (Color::black (0.6f));
        fillCircle (g, { knob.x - 1, knob.y + 1, knob.w + 2, knob.h + 2 });
        g.setGradient (ui::Gradient::linear ({ knob.x, knob.y }, Color::fromARGB (0xff383a3e), { knob.right(), knob.bottom() }, Color::fromARGB (0xff060708)));
        fillCircle (g, knob);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff474a4e));
        const int ribs = radius > 20 ? 36 : 24;
        for (int i = 0; i < ribs; ++i)
        {
            const float a = twoPi * (float) i / (float) ribs;
            g.drawLine (onCircle (c, a, radius * 0.88f), onCircle (c, a, radius * 0.99f), 0.8f);
        }
        const Rect cap = centred (c, radius * 1.28f, radius * 1.28f);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe4e6e8), { cap.right(), cap.bottom() }, Color::fromARGB (0xff7b7e82)));
        fillCircle (g, cap);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff28292c));
        g.drawRoundedRect (cap, cap.w * 0.5f, 0.8f);
        const float angle = startAngle + pos * (endAngle - startAngle);
        g.setColour (Color::white());
        g.drawLine (onCircle (c, angle, radius * 0.66f), onCircle (c, angle, radius * 0.97f), 2.6f);
        g.setColour (colour::cream);   // (never dimmed at off: a dim control looks disabled, the owner's rule)
        g.setFont (uiFont (10.5f, true));
        g.drawText (label, { -6, c.y + radius + 14, w + 12, 13 }, ui::Justification::Centred);
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (10.5f));
        g.drawText (link.text(), { -8, c.y + radius + 29, w + 16, 14 }, ui::Justification::Centred);
        if (! wasOn && wornMetal().isValid() && getHost() != nullptr)   // the background's own piece over it, so no patch shows
        {
            const auto at = getBounds();
            g.drawImage (getHost()->getImageCache().get (wornMetal()), { at.x * 2, at.y * 2, at.w * 2, at.h * 2 }, getLocalBounds(), 0.68f);
        }
    }
    void mouseDown (const ui::MouseEvent& e) override { if (! enabled()) return; if (onHover) onHover (false); dragStart = link.norm(); downPos = e.position; dragging = true; link.begin(); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging || ! enabled()) return;
        const float span = e.modifiers.shift ? 800.0f : 200.0f;
        link.set (dragStart + ((e.position.x - downPos.x) - (e.position.y - downPos.y)) / span);
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { if (! enabled()) return; link.setOnce (link.defaultNorm()); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        if (! enabled()) return true;
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f));
        sync();
        return true;
    }
private:
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    bool dragging = false, wasOn = true;
};

class Button final : public Synced
{
public:
    Button() { setInterceptsMouseClicks (true); }
    std::string text;
    std::function<void()> onClick;
    bool lit = false;
    float progress = -1.0f;             // 0..1: a bar along its foot; < 0: none
    float size = 10.0f;
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const Rect r { 1, 1, b.w - 2, b.h - 2 };
        if (lit) fillAmber (g, r, 4); else fillBeige (g, r, 4);
        if (over) { g.setColour (Color::white (0.22f)); g.fillRoundedRect (r, 4); }
        g.setColour (lit ? Color::black() : colour::stripInk);
        g.setFont (uiFont (size, true));
        g.setLetterSpacing (1.0f);
        g.drawText (text, r, ui::Justification::Centred);
        g.setLetterSpacing (0.0f);
        if (progress >= 0.0f)
        {
            const Rect track { r.x + 5, r.bottom() - 4, r.w - 10, 2 };
            g.setColour (Color::black (0.25f));
            g.fillRect (track);
            g.setColour (Color::black (0.85f));
            g.fillRect ({ track.x, track.y, track.w * std::min (1.0f, progress), track.h });
        }
    }
    void mouseEnter (const ui::MouseEvent& e) override { over = true; repaint(); Synced::mouseEnter (e); }
    void mouseExit (const ui::MouseEvent& e) override { over = false; repaint(); Synced::mouseExit (e); }
    void mouseUp (const ui::MouseEvent& e) override { if (getLocalBounds().contains (e.position) && onClick) onClick(); }
private:
    bool over = false;
};

// ------------------------------------------------------------------------------------------------ the balloon
// Light, with a small arrow at its control; over everything, and never in the mouse's way
class Balloon final : public ui::Component
{
public:
    Balloon() { setInterceptsMouseClicks (false); setVisible (false); }
    HelpText text;
    float arrowX = 0.0f;
    bool arrowDown = true, fits = true;       // arrowDown: the balloon is over its control
    static constexpr float w = 252, arrow = 8;
    static float heightFor (const HelpText& t) { return 34.0f + 15.0f * (float) t.lines.size() + arrow; }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const Rect face { 1, arrowDown ? 1 : arrow, b.w - 2, b.h - arrow - 1 };
        const Color fill = Color::fromARGB (0xfff4f1e6);
        g.setColour (fill);
        for (float i = 0; i < arrow; i += 0.5f)   // (the arrow, in thin rows)
            g.fillRect ({ arrowX - (arrow - i), arrowDown ? face.bottom() - 0.5f + i : face.y - i, 2 * (arrow - i), 1.0f });
        g.fillRoundedRect (face, 6);
        g.setColour (colour::amberDark);
        g.setFont (uiFont (10.5f, true));
        fits = g.measureText (text.title) <= face.w - 24;
        g.drawText (text.title, { face.x + 12, face.y + 7, face.w - 24, 14 }, ui::Justification::Left);
        g.setColour (colour::stripInk);
        g.setFont (uiFont (11.0f));
        float y = face.y + 24;
        for (const auto& l : text.lines)
        {
            fits = fits && g.measureText (l) <= face.w - 24;
            g.drawText (l, { face.x + 12, y, face.w - 20, 15 }, ui::Justification::Left);
            y += 15;
        }
    }
};

// ------------------------------------------------------------------------------------------------ choices
// One parameter with a few choices, all of them there to click; the page draws the keys' faces
class Choice final : public Synced
{
public:
    Choice (Link l, std::vector<Rect> at) : link (l), keys (std::move (at)) { setInterceptsMouseClicks (true); }
    Link link;
    std::vector<Rect> keys;
    std::function<void (ui::Graphics&, int index, const Rect&, bool on)> face;   // over the key's plate
    ui::PathShape curve0 { *this }, curve1 { *this };   // (SHAPE's two round icons; the results on EVERY 2ND CYCLE's keys)
    std::function<bool()> renew;                        // draws the curves again if what they show has changed
    int chosen() const { return (int) std::lround (link.plain()); }
    void sync() override { if (renew && renew()) repaint(); if (chosen() != shown) { shown = chosen(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        for (int i = 0; i < (int) keys.size(); ++i)
        {
            const auto& r = keys[(size_t) i];
            if (i == shown) fillAmber (g, r, 3);
            else
            {
                g.setColour (Color::fromARGB (0xff17181b)); g.fillRoundedRect (r, 3);
                g.setColour (i == over ? colour::dimCream : colour::moduleEdge); g.drawRoundedRect (r, 3, 1);
            }
            face (g, i, r, i == shown);
        }
    }
    void mouseDown (const ui::MouseEvent& e) override
    {
        if (onHover) onHover (false);
        if (const int k = keyAt (e.position); k >= 0 && k != chosen()) { link.setPlainOnce ((float) k); repaint(); }
    }
    void mouseMove (const ui::MouseEvent& e) override { if (const int k = keyAt (e.position); k != over) { over = k; repaint(); } }
    void mouseExit (const ui::MouseEvent& e) override { over = -1; repaint(); Synced::mouseExit (e); }
private:
    int keyAt (Point p) const { for (int i = 0; i < (int) keys.size(); ++i) if (keys[(size_t) i].contains (p)) return i; return -1; }
    int shown = -1, over = -1;
};

// the shapes' little pictures: corners at (x, y), 0..1 across and down
void polyline (ui::Graphics& g, const Rect& r, std::initializer_list<Point> at, Color c, float w)
{
    g.setColour (c);
    const Point* before = nullptr;
    for (const auto& p : at)
    {
        if (before != nullptr) g.drawLine ({ r.x + r.w * before->x, r.y + r.h * before->y }, { r.x + r.w * p.x, r.y + r.h * p.y }, w);
        before = &p;
    }
}
void shapeIcon (ui::Graphics& g, int shape, const Rect& r, Color c)
{
    using namespace fx::cycleshaper;
    if (shape == triangle) polyline (g, r, { { 0, 0.5f }, { 0.25f, 0 }, { 0.75f, 1 }, { 1, 0.5f } }, c, 2);
    else if (shape == saw) polyline (g, r, { { 0, 0.5f }, { 0, 0 }, { 1, 1 }, { 1, 0.5f } }, c, 2);
    else if (shape == pulse) polyline (g, r, { { 0, 1 }, { 0, 0 }, { 0.45f, 0 }, { 0.45f, 1 }, { 1, 1 }, { 1, 0 } }, c, 2);
}
// (the two round ones: one stroked line, smooth at any size)
void roundIcon (ui::PathShape& shape, bool isSine, const Rect& r)
{
    eacp::GPUWidgets::Path p;
    p.setFlatness (0.02f);
    for (int i = 0; i <= 48; ++i)
    {
        const float x = (float) i / 48, y = isSine ? std::sin (twoPi * x) : 0.75f * std::sin (2 * twoPi * x) * (1 - 0.35f * x) + 0.35f * std::sin (twoPi * x + 0.4f) - 0.12f;
        const Point at { r.x + r.w * x, r.y + r.h * 0.5f * (1 - y) };
        if (i == 0) p.moveTo (at); else p.lineTo (at);
    }
    shape.setStroke (p, { .width = 2, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
}

// (what comes out, over four cycles, as high as its place)
void resultIcon (ui::PathShape& shape, const ResultShape& result, const Rect& r, std::vector<float>& shown)
{
    constexpr int points = 192;                 // (a multiple of 8: every corner falls on one)
    std::vector<Point> at;
    float top = 1e-6f;
    auto value = [&] (int i, float side) { return result.at (std::fmod (std::clamp ((float) i * 4 / points + side, 0.0f, 4.0f - 1e-4f), 2.0f)); };
    auto add = [&] (int i, float y) { top = std::max (top, std::abs (y)); at.push_back ({ (float) i / points, y }); };
    for (int i = 0; i <= points; ++i)
    {
        const float before = value (i, -1e-4f), after = value (i, 1e-4f);
        if (i > 0) add (i, before);
        if (i == 0 || (i < points && std::abs (after - before) > 0.01f)) add (i, after);   // (a jump: both ends of its line)
    }
    eacp::GPUWidgets::Path p;
    p.setFlatness (0.02f);
    bool begun = false;
    shown.clear();
    for (const auto& q : at)
    {
        const Point to { r.x + r.w * q.x, r.y + r.h * 0.5f * (1 - q.y / top) };
        if (begun) p.lineTo (to); else p.moveTo (to);
        begun = true;
        shown.push_back (to.y);
    }
    shape.setStroke (p, { .width = 1.6f, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
}

// ------------------------------------------------------------------------------------------------ THE CYCLES
// The last eight cycles, held still by starting every picture where a cycle starts: IN as it came, OUT as it goes out, on
// one time line (what little the shape is late shows as it is). No cycles (an s, a breath, silence): the sound as it runs.
struct Picture
{
    std::vector<Point> in, out;        // x 0..1 across, y the sample's value; both have the same x's
    struct Line { float x; bool second; };
    std::vector<Line> lines;           // where cycles start
    bool steady = false;               // it starts at a cycle's start
};

class CyclesView final : public Synced
{
public:
    CyclesView() { setInterceptsMouseClicks (true); }
    bool removed = false;              // EVERY 2ND CYCLE removes all of it
    float zoom = 1.0f;                 // the picture's height: the louder of the two fills it
    void show (const Picture& p, float seconds)
    {
        lines = p.lines;
        steady = p.steady;
        float top = 0;
        for (auto* v : { &p.in, &p.out }) for (const auto& q : *v) top = std::max (top, std::abs (q.y));
        const float wanted = 1.0f / std::max (top, 0.02f);
        zoom = wanted < zoom ? wanted : wanted + std::exp (-seconds / 0.25f) * (zoom - wanted);   // (shrinks at once: nothing runs out of the picture)
        const auto b = getLocalBounds();
        for (auto* w : { &input, &output })
        {
            const bool isIn = w == &input;
            const auto& from = isIn ? p.in : p.out;
            std::vector<Point> curve, zero;
            const float mid = isIn ? inMid : outMid, h = isIn ? inH : outH;
            for (const auto& q : from)
            {
                const float x = 8 + (b.w - 16) * q.x;
                curve.push_back ({ x, mid - q.y * zoom * h });
                zero.push_back ({ x, mid });
            }
            w->line.setStroke (line (curve), stroke (isIn ? 1.8f : 2.4f));
            w->up.setPath (between (curve, zero));
            w->down.setPath (between (zero, curve));
        }
        repaint();
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        const float w = b.w - 16;
        g.setFont (uiFont (9.0f));
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const float x = 8 + w * lines[i].x;
            if (lines[i].second && i + 1 < lines.size())
            {
                const float next = 8 + w * lines[i + 1].x;
                g.setColour (Color::white (0.05f));
                g.fillRect ({ x, 1, next - x, b.h - 2 });
                if (removed && next - x > 44)
                {
                    g.setColour (colour::dimCream);
                    g.drawText ("removed", { x, outMid - 20, next - x, 12 }, ui::Justification::Centred);
                }
            }
            g.setColour (Color::fromARGB (0xff5a6164));
            for (float y = 6; y < b.h - 6; y += 6) g.fillRect ({ x - 0.5f, y, 1, 3 });
        }
        g.setColour (Color::fromARGB (0xff3a4043));
        g.fillRect ({ 8, inMid - 0.5f, w, 1 });
        g.fillRect ({ 8, outMid - 0.5f, w, 1 });
        g.saveState();
        g.reduceClipRegion ({ 1, 1, b.w - 2, b.h - 2 });
        for (auto* s : { &input, &output })
        {
            const Color c = s == &input ? colour::cream : colour::amber;
            g.setColour (c.withAlpha (s == &input ? 0.1f : 0.2f));
            g.fillPath (s->up);
            g.fillPath (s->down);
            g.setColour (c);
            g.fillPath (s->line);
        }
        g.restoreState();
        g.setFont (uiFont (9.0f, true));
        g.setColour (colour::cream);
        g.drawText ("IN", { 14, 5, 30, 12 }, ui::Justification::Left);
        g.setColour (colour::amber);
        g.drawText ("OUT", { 14, b.h - 18, 30, 12 }, ui::Justification::Left);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
    }
    std::vector<Picture::Line> lines;
    bool steady = false;
private:
    using Path = eacp::GPUWidgets::Path;
    static constexpr float inMid = 58, inH = 40, outMid = 160, outH = 47;
    static Path path() { Path p; p.setFlatness (0.02f); return p; }
    static eacp::GPUWidgets::StrokeStyle stroke (float w) { return { .width = w, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round }; }
    static Path line (const std::vector<Point>& at)
    {
        auto p = path();
        for (size_t i = 0; i < at.size(); ++i) { if (i == 0) p.moveTo (at[i]); else p.lineTo (at[i]); }
        return p;
    }
    // where upper lies over lower: the area, piece by piece (both have the same x's)
    static Path between (const std::vector<Point>& upper, const std::vector<Point>& lower)
    {
        auto p = path();
        for (size_t i = 0; i < upper.size();)
        {
            if (lower[i].y - upper[i].y < 0.25f) { ++i; continue; }
            size_t end = i;
            while (end < upper.size() && lower[end].y - upper[end].y >= 0.25f) ++end;
            const size_t from = i > 0 ? i - 1 : i, to = std::min (end, upper.size() - 1);   // (to the points where they meet)
            p.moveTo (lower[from]);
            for (size_t k = from; k <= to; ++k) p.lineTo ({ upper[k].x, std::min (upper[k].y, lower[k].y) });
            for (size_t k = to + 1; k-- > from;) p.lineTo (lower[k]);
            p.close();
            i = end;
        }
        return p;
    }
    struct Wave
    {
        explicit Wave (ui::Component& c) : up (c), down (c), line (c) {}
        ui::PathShape up, down, line;
    };
    Wave input { *this }, output { *this };
};
} // namespace

// ================================================================================================================
struct DeepMorphEditor::Page final : ui::ComponentHost
{
    struct Module { std::string title; Rect bounds; };
    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
    };

    DeepMorphPlugin& plugin;
    Root root { *this };
    std::map<std::string, MakeASound::Parameter*> params;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<Choice> listenFor, shapes, everySecond;
    std::vector<float> keyShown;                                // OCTAVE DOWN's picture: its heights (tests)
    std::map<std::string, Synced*> controlFor;
    std::vector<Module> modules;
    CyclesView cycles;
    // everything live, read once a tick; the panel draws the reading whose sound is being heard now (HeardTime). MATCH's own
    // measuring doesn't wait: it is no display.
    struct Live
    {
        double played = 0.0;                 // the plug-in's seconds
        Picture picture;
        float cycleMs = 0.0f;                // 0: no cycles now
        float inPeak = 0.0f, outPeak = 0.0f; // the highest since the last tick
        void absorb (const Live& before)     // (the one before this was passed over: its extremes still count)
        {
            inPeak = std::max (inPeak, before.inPeak);
            outPeak = std::max (outPeak, before.outPeak);
        }
    };
    ny::HeardDelay<Live> heardDelay;
    Live live;
    std::vector<float> tapped;                                  // a tap's newest samples
    std::vector<CycleMarks::Mark> marks;
    double span = 0.0;                                          // the last picture's length (samples)
    double testWait = 0.0, testTime = 0.0;   // while no timer runs (tests): how long to wait, on a clock of the ticks' own (s)
    std::string cycleText = "-", cycleNote = "PLAY";
    float cycleShown = 0.0f, lostFor = 0.0f;
    mv::Theme theme = meterTheme();
    mv::LevelMeter inMeter { theme }, outMeter { theme };
    fx::PeakMeter inPeak, outPeak;
    Button match, helpKey;
    ny::GuideButton guideButton { "DeepMorph", "deepmorph-releases" };
    HoverArea meterArea;
    Balloon balloon;
    std::map<std::string, ui::Component*> helped;      // the controls that have a balloon
    std::string over;                                  // the one the pointer rests on ("" = none)
    float overFor = 0.0f;                              //   and for how long (s)
    static constexpr float restSeconds = 0.35f;
    bool armed = false;                                // MATCH was pressed before enough was heard: it listens first
    float matchedFor = 0.0f;                           // "MATCHED" shows this much longer (s)
    double played = 0.0, settle = 0.0;                 // the plug-in's seconds at the last look; left to wait after a change
    float silentFor = 0.0f;                            // how long the music app has sent nothing (s)
    // how loud the part is before and after, over the last ~10 s that sounded (power, K-weighted); MATCH needs 3 s
    double inPower = 0.0, outPower = 0.0, heard = 0.0, settings = 0.0;
    static constexpr double needed = 3.0, memory = 10.0;
    std::string loudness;
    std::optional<eacp::Threads::Timer> timer;
    float width = panelW, height = panelH;
    int captionsFor = -1;
    // every key the panel doesn't type is the music app's (the owner's rule for every NY plug-in)
    MakeASound::Editor* editor = nullptr;
    ny::HostKeys hostKeys { *this };
    // (only SAVE's name field types; Escape closes what is open)
    void keyDown (const eacp::Graphics::KeyEvent& key) override
    {
        if (savePrompt.isVisible()) { ui::ComponentHost::keyDown (key); return; }
        if (key.keyCode == ui::KeyCode::Escape && (deletePrompt.isVisible() || browser->isVisible()))
        {
            if (deletePrompt.isVisible()) deletePrompt.setVisible (false); else openPresets (false);
            return;
        }
        hostKeys.handOn (key, editor, *this);
    }
    void keyUp (const eacp::Graphics::KeyEvent& key) override
    {
        if (savePrompt.isVisible()) ui::ComponentHost::keyUp (key); else hostKeys.handOn (key, editor, *this);
    }
    // the presets
    presetviews::Library library;
    HoverPresetBar presetBar { presetTheme() };
    std::unique_ptr<presetviews::Browser> browser;
    presetviews::SavePrompt savePrompt { presetTheme() };
    presetviews::DeletePrompt deletePrompt { presetTheme() };
    std::string userLoaded;                            // the user preset whose settings userSettings are
    std::optional<Settings> userSettings;

    explicit Page (DeepMorphPlugin& p) : plugin (p)
    {
        setBackgroundColour (colour::panel);
        plugin.parameters().forEach ([this] (MakeASound::Parameter& param, std::string_view id, std::string_view, bool, bool, auto)
                                     { params[std::string (id)] = &param; });
        layout();
        setRootComponent (root);
        refresh (0.0f);
    }
    ~Page() override { timer.reset(); }
    void startTimer() { heardDelay = {}; timer.emplace ([this] { refresh (1.0f / 30.0f); }, 33); }
    void stopTimer() { timer.reset(); heardDelay = {}; }

    Link link (const std::string& path)
    {
        auto it = params.find (path);
        return { &plugin, it == params.end() ? nullptr : it->second };
    }
    Knob& knob (const std::string& path, const std::string& label, float cx, float cy, float r)
    {
        auto k = std::make_unique<Knob> (link (path), label, r);
        const float w = 92.0f;
        root.addAndMakeVisible (*k);
        k->setBounds ({ cx - w * 0.5f, cy - r - Knob::top, w, Knob::heightFor (r) });
        controlFor[path] = k.get();
        knobs.push_back (std::move (k));
        return *knobs.back();
    }
    // a row or column of keys: `at` on the panel; `extra` under them for captions
    std::unique_ptr<Choice> choice (const std::string& path, std::vector<Rect> at, float extra)
    {
        Rect all = at.front();
        for (const auto& r : at) { const float right = std::max (all.right(), r.right()), bottom = std::max (all.bottom(), r.bottom()); all.w = right - all.x; all.h = bottom - all.y; }
        all = { all.x - 1, all.y - 1, all.w + 2, all.h + 2 + extra };
        for (auto& r : at) { r.x -= all.x; r.y -= all.y; }
        auto c = std::make_unique<Choice> (link (path), std::move (at));
        root.addAndMakeVisible (*c);
        c->setBounds (all);
        controlFor[path] = c.get();
        return c;
    }

    void layout()
    {
        // THE CYCLES: how to listen on the left, the picture on the right
        modules.push_back ({ "THE CYCLES", { 32, 56, 916, 258 } });
        listenFor = choice ("Cycles/Listen for", { { 44, 102, 31, 20 }, { 78, 102, 31, 20 }, { 112, 102, 31, 20 } }, 0);
        listenFor->face = [] (ui::Graphics& g, int i, const Rect& r, bool on)
        {
            static const char* names[] = { "LOW", "MID", "HIGH" };
            g.setColour (on ? Color::black() : colour::cream);
            g.setFont (uiFont (10.0f, true));
            g.drawText (names[i], { r.x - 4, r.y, r.w + 8, r.h }, ui::Justification::Centred);
        };
        knob ("Cycles/Gate", "GATE", 94, 164, 20);
        root.addAndMakeVisible (cycles);
        cycles.setBounds ({ 160, 84, 776, 220 });

        modules.push_back ({ "SHAPE", { 32, 322, 322, 278 } });
        std::vector<Rect> at;
        for (int i = 0; i < 5; ++i) at.push_back ({ 44.0f + 61.0f * (float) i, 354, 54, 44 });
        shapes = choice ("Shape/Shape", at, 18);
        for (int i = 0; i < 2; ++i) { const auto& k = shapes->keys[(size_t) i]; roundIcon (i == 0 ? shapes->curve0 : shapes->curve1, i == 1, { k.x + k.w * 0.2f, k.y + k.h * 0.26f, k.w * 0.6f, k.h * 0.48f }); }
        shapes->face = [s = shapes.get()] (ui::Graphics& g, int i, const Rect& r, bool on)
        {
            static const char* names[] = { "VOICE", "SINE", "TRI", "SAW", "PULSE" };
            g.setColour (on ? Color::black() : colour::cream);
            if (i < 2) g.fillPath (i == 0 ? s->curve0 : s->curve1);
            else shapeIcon (g, i, { r.x + r.w * 0.2f, r.y + r.h * 0.26f, r.w * 0.6f, r.h * 0.48f }, on ? Color::black() : colour::cream);
            g.setColour (on ? colour::amber : colour::dimCream);
            g.setFont (uiFont (9.0f, true));
            g.drawText (names[i], { r.x - 3, r.bottom() + 4, r.w + 6, 12 }, ui::Justification::Centred);
        };
        knob ("Shape/Width", "WIDTH", 84, 472, 24).usable = [s = shapes.get()] { return s->chosen() != fx::cycleshaper::voice; };   // (as BLEND with KEEP)
        knob ("Shape/Dynamics", "DYNAMICS", 193, 472, 24);
        knob ("Shape/Consonants", "CONSONANTS", 302, 472, 24);

        modules.push_back ({ "EVERY 2ND CYCLE", { 362, 322, 180, 278 } });
        everySecond = choice ("Every 2nd cycle/Octave", { { 374, 354, 156, 32 }, { 374, 392, 156, 32 } }, 0);
        // on the keys, what SHAPE and BLEND make: no matter what is played
        everySecond->renew = [this, k = everySecond.get(), shape = link ("Shape/Shape"), blend = link ("Every 2nd cycle/Blend"), drawnShape = -1, drawnBlend = -1.0f]() mutable
        {
            const int s = (int) std::lround (shape.plain());
            const float b = blend.plain();
            if (s == drawnShape && b == drawnBlend) return false;
            drawnShape = s; drawnBlend = b;
            auto place = [k] (int i) { const auto& r = k->keys[(size_t) i]; return Rect { r.x + 10, r.y + 7, 46, 18 }; };
            ResultShape kept (s, 0);
            kept.keep = true;
            resultIcon (k->curve0, kept, place (0), keyShown);
            resultIcon (k->curve1, ResultShape (s, b), place (1), keyShown);
            return true;
        };
        everySecond->renew();
        everySecond->face = [k = everySecond.get()] (ui::Graphics& g, int i, const Rect& r, bool on)
        {
            static const char* names[][2] = { { "KEEP", "as it is" }, { "OCTAVE DOWN", "two cycles as one" } };
            g.setColour (on ? Color::black() : colour::cream);
            g.fillPath (i == 0 ? k->curve0 : k->curve1);
            g.setFont (uiFont (10.5f, true));
            g.drawText (names[i][0], { r.x + 64, r.y + 3, 88, 14 }, ui::Justification::Left);
            g.setColour (on ? Color::black() : colour::dimCream);
            g.setFont (uiFont (9.0f));
            g.drawText (names[i][1], { r.x + 64, r.y + 16, 88, 12 }, ui::Justification::Left);
        };
        // (the owner, 2026-12-23: these two do nothing with KEEP, so there they are disabled)
        auto octaveIsDown = [k = everySecond.get()] { return k->chosen() == fx::cycleshaper::octaveDown; };
        knob ("Every 2nd cycle/Blend", "BLEND", 408, 472, 24).usable = octaveIsDown;
        knob ("Every 2nd cycle/How much", "HOW MUCH", 496, 472, 24).usable = octaveIsDown;

        modules.push_back ({ "FILTER", { 550, 322, 200, 278 } });
        knob ("Filter/Cutoff", "CUTOFF", 602, 394, 27);
        knob ("Filter/Emphasis", "EMPHASIS", 698, 394, 27);
        knob ("Filter/Follow", "FOLLOW", 602, 508, 22);
        knob ("Filter/Open", "OPEN", 698, 508, 22);

        modules.push_back ({ "OUTPUT", { 758, 322, 190, 278 } });
        knob ("Output/Mix", "MIX", 890, 378, 22);
        knob ("Output/Output", "OUTPUT", 890, 490, 22);
        inMeter.showScale = outMeter.showScale = false;
        inMeter.caption = "IN"; outMeter.caption = "OUT";
        root.addAndMakeVisible (inMeter);
        root.addAndMakeVisible (outMeter);
        inMeter.setBounds ({ 772, 354, 22, 200 });
        outMeter.setBounds ({ 802, 354, 22, 200 });
        root.addAndMakeVisible (meterArea);
        meterArea.setBounds ({ 768, 354, 60, 200 });
        root.addAndMakeVisible (match);
        match.setBounds ({ 841, 569, 98, 22 });
        match.text = "MATCH";
        match.onClick = [this] { pressMatch(); };

        root.addAndMakeVisible (helpKey);
        helpKey.setBounds ({ 772, 14, 48, 20 });
        helpKey.text = "HELP";
        helpKey.size = 9.0f;
        helpKey.onClick = [this] { pressHelp(); };
        root.addAndMakeVisible (guideButton);   // the "?" at the header's right end: opens the guide
        guideButton.setBounds ({ 928, 14, 18, 18 });
        guideButton.font = [] (float size) { return uiFont (size, true); };

        // the presets: the bar in the header, the browser under it, the two questions over everything
        root.addAndMakeVisible (presetBar);
        presetBar.setBounds ({ 390, 12, 370, 24 });
        presetBar.onStep = [this] (int d) { stepPreset (d); };
        presetBar.onName = [this] { openPresets (! browser->isVisible()); };
        presetBar.onSave = [this] { openSave(); };
        const auto& names = presetCategoryNames();
        presetviews::Axis axis;
        axis.tabs.push_back ({ "ALL", presetviews::Tab::Kind::all, 0, {} });
        for (int c = 0; c < (int) names.size(); ++c) axis.tabs.push_back ({ names[(size_t) c], presetviews::Tab::Kind::category, c, {} });
        library.axes = { axis };
        for (const auto& p : factoryPresets())
        {
            presetviews::Entry e;
            e.title = p.name;
            if (const auto dash = p.name.find (" - "); dash != std::string::npos) e.shortTitle = p.name.substr (dash + 3);
            e.category = { (int) p.category };
            e.line = p.description;
            library.factory.push_back (e);
        }
        browser = std::make_unique<presetviews::Browser> (library, presetviews::Actions {
            .chooseFactory = [this] (int i) { openPresets (false); chooseFactory (i); },
            .chooseUser = [this] (int u) { openPresets (false); if (u >= 0 && u < (int) library.user.size()) chooseUser (std::string (library.user[(size_t) u])); },
            .askDelete = [this] (int u) { if (u >= 0 && u < (int) library.user.size()) deletePrompt.ask (library.user[(size_t) u]); },
            .close = [this] { openPresets (false); },
            .axisChanged = {} }, presetTheme());
        browser->maxHeight = panelH - 48;
        browser->setBounds ({ 390, 40, 394, browser->maxHeight });
        root.addChildComponent (*browser);
        browser->setVisible (false);
        savePrompt.valid = [] (const std::string& n) { return ! UserPresets::cleanName (n).empty(); };
        savePrompt.exists = [] (const std::string& n) { return userPresets().exists (n); };
        savePrompt.save = [this] (const std::string& n) { savePreset (n); };
        savePrompt.folderText = UserPresets::folderText();
        deletePrompt.trashName = onWindows ? "Recycle Bin" : "Trash";
        deletePrompt.confirm = [this] { deletePreset (std::string (deletePrompt.name)); };
        for (ui::Component* c : { (ui::Component*) &savePrompt, (ui::Component*) &deletePrompt })
        {
            root.addChildComponent (*c);
            c->setBounds ({ 0, 0, width, height });
            c->setVisible (false);
        }
        listUserPresets();

        // the balloons: every control, and over them all the balloon itself
        addHelp ("Presets", presetBar);
        for (auto& [path, c] : controlFor) addHelp (path, *c);
        addHelp ("The cycles", cycles);
        addHelp ("Meters", meterArea);
        addHelp ("Match", match);
        addHelp ("Help", helpKey);
        root.addChildComponent (balloon);

        setBounds ({ 0, 0, width, height });
        root.setBounds ({ 0, 0, width, height });
    }

    // ---------------------------------------------------------------- the presets
   #if defined (_WIN32)
    static constexpr bool onWindows = true;
   #else
    static constexpr bool onWindows = false;
   #endif
    void listUserPresets()
    {
        library.user.clear();
        for (const auto& p : userPresets().list()) library.user.push_back (p.name);
    }
    // what the settings came from: its settings, if it can be found (a user preset may be gone, or from another Mac)
    std::optional<Settings> sourceSettings()
    {
        const auto from = plugin.presetSource();
        if (! from.user)
        {
            for (const auto& p : factoryPresets()) if (p.name == from.name) return p.settings;
            return {};
        }
        if (userLoaded != from.name)
        {
            userLoaded = from.name;
            const auto values = UserPresets::load (userPresets().fileFor (from.name));
            userSettings = values.empty() ? std::optional<Settings>() : DeepMorphPlugin::settingsOf (values);
        }
        return userSettings;
    }
    void updatePresetBar()
    {
        const auto from = plugin.presetSource();
        const auto was = sourceSettings();
        library.currentFactory = library.currentUser = -1;
        if (from.user) { for (int i = 0; i < (int) library.user.size(); ++i) if (library.user[(size_t) i] == from.name) library.currentUser = i; }
        else for (int i = 0; i < library.count(); ++i) if (library.factory[(size_t) i].title == from.name) library.currentFactory = i;
        std::string category = from.user ? "USER" : "", title = from.name.empty() ? "Custom settings" : from.name;
        if (const int c = library.categoryOf (library.currentFactory, 0); c >= 0)
        {
            category = presetCategoryNames()[(size_t) c];
            title = library.factory[(size_t) library.currentFactory].shortTitle;
        }
        presetBar.setPreset (category, title, was.has_value() && ! plugin.equals (*was), browser->isVisible());
    }
    void openPresets (bool open)
    {
        hover ("");
        if (open)
        {
            listUserPresets();
            updatePresetBar();
            browser->openOnCurrent();
            browser->setVisible (true);
            browser->toFront();
        }
        else browser->setVisible (false);
        updatePresetBar();
        root.repaint();
    }
    void chooseFactory (int i)
    {
        if (i < 0 || i >= (int) factoryPresets().size()) return;
        const auto& p = factoryPresets()[(size_t) i];
        plugin.choosePreset (p.settings, { false, p.name });
        refresh (0.0f);
    }
    void chooseUser (const std::string& name)
    {
        const auto values = UserPresets::load (userPresets().fileFor (name));
        if (values.empty()) { listUserPresets(); browser->rebuild(); return; }   // (gone since it was listed)
        userLoaded = name;
        userSettings = DeepMorphPlugin::settingsOf (values);
        plugin.choosePreset (*userSettings, { true, name });
        refresh (0.0f);
    }
    void stepPreset (int direction)
    {
        updatePresetBar();
        const int n = library.count(), at = library.currentFactory;
        chooseFactory (at < 0 ? (direction > 0 ? 0 : n - 1) : (at + direction + n) % n);
    }
    void openSave()
    {
        openPresets (false);
        const auto from = plugin.presetSource();
        savePrompt.open (from.user ? from.name : "My Shape");
    }
    bool savePreset (const std::string& wanted)
    {
        const auto name = UserPresets::cleanName (wanted);
        const auto now = plugin.settings();
        if (! userPresets().save (name, DeepMorphPlugin::valuesOf (now))) return false;
        listUserPresets();
        userLoaded.clear();                               // (read again: a replaced one has new settings)
        plugin.choosePreset (now, { true, name });
        refresh (0.0f);
        return true;
    }
    void deletePreset (const std::string& name)
    {
        userPresets().remove (name);
        if (userLoaded == name) { userLoaded.clear(); userSettings.reset(); }
        listUserPresets();
        updatePresetBar();
        browser->rebuild();
    }

    // ---------------------------------------------------------------- the balloons
    template <typename C> void addHelp (const std::string& name, C& c)
    {
        helped[name] = &c;
        c.onHover = [this, name] (bool on)
        {
            if (on) hover (name);
            else if (over == name) hover ("");
        };
    }
    void hover (const std::string& name)
    {
        over = browser->isVisible() || savePrompt.isVisible() || deletePrompt.isVisible() ? "" : name;   // (none over a list)
        overFor = 0.0f;
        hideBalloon();
    }
    void hideBalloon() { if (balloon.isVisible()) { balloon.setVisible (false); root.repaint(); } }
    void showBalloon (const std::string& name)
    {
        const auto it = helped.find (name);
        const auto* text = Help::find (name);
        if (it == helped.end() || text == nullptr) return;
        const Rect c = it->second->getBounds();
        const float h = Balloon::heightFor (*text), cx = c.x + c.w * 0.5f;
        balloon.text = *text;
        balloon.arrowDown = c.y - h - 2 >= 4;         // over its control if there is room, else under it
        float y = balloon.arrowDown ? c.y - h - 2 : c.bottom() + 2;
        if (! balloon.arrowDown && y + h > height - 4) y = c.y + c.h * 0.5f;   // (a tall one: in it)
        const float x = std::clamp (cx - Balloon::w * 0.5f, cheekW + 2.0f, width - cheekW - 2.0f - Balloon::w);
        balloon.arrowX = std::clamp (cx - x, 18.0f, Balloon::w - 18.0f);
        balloon.setBounds ({ x, y, Balloon::w, h });
        balloon.setVisible (true);
        balloon.repaint();
        Help::shared().saw (name);
    }
    void pressHelp()
    {
        auto& help = Help::shared();
        help.setAlways (! help.always());
        helpKey.lit = help.always();
        helpKey.repaint();
    }

    // ---------------------------------------------------------------- MATCH
    double louderBy() const { return heard >= needed && inPower > 0 && outPower > 0 ? 10.0 * std::log10 (outPower / inPower) : 0.0; }
    void pressMatch()
    {
        if (heard < needed) { armed = ! armed; refresh (0.0f); return; }   // (listens, then matches by itself; again: no)
        armed = false;
        matchedFor = 1.5f;
        auto out = link ("Output/Output");
        const float was = out.plain();
        out.setPlainOnce (std::round ((was - (float) louderBy()) * 10.0f) / 10.0f);
        outPower *= std::pow (10.0, (out.plain() - was) / 10.0);
        settings = fingerprint();     // (what was heard still counts, moved by the change)
        refresh (0.0f);
    }
    double fingerprint() const
    {
        double f = 0.0;
        int i = 1;
        for (auto& [path, p] : params) f += (double) p->getValue() * (double) (i++) * 1.000003;
        return f;
    }

    // ---------------------------------------------------------------- THE CYCLES
    // The picture of what the taps and marks hold now
    void takePicture (Picture& p)
    {
        const double rate = plugin.sampleRate();
        plugin.marks.newest (marks, 256);   // (0.2 s of the shortest cycles and more)
        const double end = (double) plugin.after.written();        // (both taps have this much)
        while (! marks.empty() && marks.back().at > end) marks.pop_back();   // (a block being worked on)
        // the newest run of whole cycles, each right after the other, that starts on one that is kept (so nothing changes
        // places); in speech it may be a moment old
        double from = -1, to = -1;
        for (int last = (int) marks.size() - 1; last >= shownCycles && from < 0 && end - marks[(size_t) last].at < 0.2 * rate; --last)
        {
            const int first = last - shownCycles;
            bool all = ! marks[(size_t) first].second;
            for (int i = first; all && i <= last; ++i)
                all = marks[(size_t) i].found && (i == first || marks[(size_t) i].at - marks[(size_t) i - 1].at < rate / 28);
            if (all) { from = marks[(size_t) first].at; to = marks[(size_t) last].at; }
        }
        p.steady = from >= 0;
        if (p.steady) span = to - from;
        else
        {
            if (span <= 0) span = 0.05 * rate;
            to = end;
            from = end - span;
        }
        for (const auto& m : marks)
            if (m.found && m.at >= from - 0.5 && m.at <= to + 0.5) p.lines.push_back ({ (float) ((m.at - from) / span), m.second });
        trace (plugin.before, from, p.in);
        trace (plugin.after, from, p.out);
    }
    // a tap's samples from `from` on, `span` long: every sample while there is room, else each column's lowest and highest
    void trace (const fx::SampleTap& tap, double from, std::vector<Point>& to)
    {
        const double end = (double) tap.written();
        const int wanted = std::clamp ((int) (end - from) + 4, 8, DeepMorphPlugin::tapSize / 2);
        tapped.assign ((size_t) wanted, 0.0f);
        const int got = tap.readLatest (tapped.data(), wanted);
        const double begins = end - got;                           // tapped[0]'s place
        auto value = [&] (long long i) { const auto k = i - (long long) begins; return k >= 0 && k < got ? tapped[(size_t) k] : 0.0f; };
        const auto first = (long long) std::ceil (from), last = (long long) std::floor (from + span);
        constexpr int columns = 720;
        if (last - first <= columns)
        {
            for (auto i = first; i <= last; ++i) to.push_back ({ (float) ((double) (i - first) / std::max (1.0, (double) (last - first))), value (i) });
            return;
        }
        for (int c = 0; c < columns; ++c)
        {
            const auto a = first + (last - first) * c / columns, b = first + (last - first) * (c + 1) / columns;
            auto low = a, high = a;
            for (auto i = a; i < b; ++i) { if (value (i) < value (low)) low = i; if (value (i) > value (high)) high = i; }
            const float x = (float) c / columns, half = 0.5f / columns;
            to.push_back ({ x, value (std::min (low, high)) });
            to.push_back ({ x + half, value (std::max (low, high)) });
        }
    }
    Live readLive (float seconds)
    {
        Live now;
        now.played = plugin.secondsPlayed();
        takePicture (now.picture);
        now.cycleMs = (float) (1000.0 * plugin.cycleSamples() / plugin.sampleRate());
        if (seconds > 0)   // (reading these clears them)
        {
            now.inPeak = plugin.takeInputPeak();
            now.outPeak = plugin.takeOutputPeak();
        }
        return now;
    }

    // ---------------------------------------------------------------- the timer
    void refresh (float seconds)
    {
        for (auto& [path, c] : controlFor) c->sync();
        if (const int now = everySecond->chosen() * 10 + shapes->chosen(); now != captionsFor) { captionsFor = now; root.repaint(); }   // (the lines under the knobs)
        updatePresetBar();
        if (! over.empty() && ! balloon.isVisible() && seconds > 0 && overFor < restSeconds
            && (overFor += seconds) >= restSeconds && Help::shared().wants (over)) showBalloon (over);
        if (helpKey.lit != Help::shared().always()) { helpKey.lit = Help::shared().always(); helpKey.repaint(); }   // (another window's)
        // how much sound came since the last look (none while the music app is stopped)
        const double now = plugin.secondsPlayed(), fresh = std::clamp (now - played, 0.0, 1.0);
        played = now;
        // the reading whose sound is heard now. (Between the timer's ticks, after a click, the same one stays; driven by
        // hand, as the tests do: the newest)
        const double shownPlayed = live.played;
        if (timer && seconds > 0)
            live = heardDelay.push (readLive (seconds), plugin.heardClock.secondsToWait (plugin.sampleRate(), seconds));
        else if (! timer)
        {
            testTime += seconds;
            using Clock = std::chrono::steady_clock;
            live = heardDelay.push (readLive (seconds), testWait, Clock::time_point (std::chrono::duration_cast<Clock::duration> (std::chrono::duration<double> (testTime))));
        }
        const bool moved = live.played != shownPlayed;
        silentFor = moved ? 0.0f : silentFor + seconds;

        // THE CYCLES: stopped, the last picture stays to be looked at
        const auto s = plugin.settings();
        const bool removed = s.every == fx::cycleshaper::octaveDown && s.stretch < 0.5f && s.howMuch > 99.5f;
        if (removed != cycles.removed) { cycles.removed = removed; cycles.repaint(); }
        if (moved || cycles.lines.empty()) cycles.show (live.picture, seconds);
        if (moved)
        {
            std::string text = cycleText, note;
            if (live.cycleMs > 0)
            {
                lostFor = 0;
                cycleShown = cycleShown > 0 && std::abs (live.cycleMs / cycleShown - 1) < 0.1f ? cycleShown + 0.3f * (live.cycleMs - cycleShown) : live.cycleMs;
                char buf[24];
                std::snprintf (buf, sizeof (buf), cycleShown < 9.95f ? "%.2f ms" : "%.1f ms", cycleShown);
                text = buf;
                note = "FOUND";
            }
            else if ((lostFor += seconds) > 0.25f) { text = "-"; note = "NONE NOW"; }
            else note = cycleNote;
            if (text != cycleText || note != cycleNote) { cycleText = text; cycleNote = note; root.repaint(); }
        }

        // the meters
        if (seconds > 0)
        {
            inPeak.update (live.inPeak, seconds);
            outPeak.update (live.outPeak, seconds);
        }
        inMeter.setLevels (inPeak.levelDb(), inPeak.heldDb(), inPeak.clipped());
        outMeter.setLevels (outPeak.levelDb(), outPeak.heldDb(), outPeak.clipped());

        // the loudness in and out; a changed setting starts it afresh
        if (const double f = fingerprint(); f != settings) { settings = f; inPower = outPower = heard = 0.0; settle = 0.5; }   // (the meters look 0.4 s back)
        const float in = plugin.inputLoudness().momentaryLufs(), out = plugin.outputLoudness().momentaryLufs();
        if (settle > 0) settle -= fresh;
        else if (fresh > 0 && in > -50.0f && out > -70.0f)
        {
            heard += fresh;
            const double part = std::max (fresh / memory, fresh / heard);
            inPower += part * (std::pow (10.0, in / 10.0) - inPower);
            outPower += part * (std::pow (10.0, out / 10.0) - outPower);
        }
        std::string text;
        char buf[32];
        if (heard >= needed) { std::snprintf (buf, sizeof (buf), "%+.1f LU", std::abs (louderBy()) < 0.05 ? 0.0 : louderBy()); text = buf; }
        else text = "- LU";
        if (text != loudness) { loudness = text; root.repaint(); }
        if (armed && heard >= needed) { pressMatch(); return; }
        matchedFor = std::max (0.0f, matchedFor - seconds);
        const std::string label = armed ? "LISTENING" : matchedFor > 0 ? "MATCHED" : "MATCH";
        const float progress = armed ? (float) (heard / needed) : -1.0f;
        if (label != match.text || progress != match.progress)
        {
            match.text = label;
            match.lit = armed || matchedFor > 0;
            match.progress = progress;
            match.repaint();
        }
    }

    // ---------------------------------------------------------------- the panel
    void caption (ui::Graphics& g, const std::string& text, float cx, float y, float size, Color c, bool bold = true)
    {
        g.setColour (c);
        g.setFont (uiFont (size, bold));
        g.drawText (text, { cx - 150, y, 300, size + 4 }, ui::Justification::Centred);
    }
    void paintPanel (ui::Graphics& g)
    {
        const auto b = root.getLocalBounds();
        if (wornMetal().isValid()) g.drawImage (getImageCache().get (wornMetal()), b);
        g.setColour (colour::cream);
        g.setFont (serifFont (22, false));
        g.drawText ("NY", { 36, 9.0f + lockupNyDy, 40, 30 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.fillRect ({ lockupLineX, lockupInkTop, 1, lockupInkBottom - lockupInkTop });
        g.setColour (colour::amber);
        g.setFont (serifFont (30, true));
        g.drawText ("DeepMorph", { lockupNameX, 4.0f + lockupNameDy, 220, 40 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.setFont (uiFont (10.0f, true));
        g.setLetterSpacing (2.0f);
        g.drawText ("CYCLE SHAPER", { lockupSubX, 17 + lockupSubDy, 130, 14 }, ui::Justification::Left);
        g.setLetterSpacing (0.0f);
        g.setFont (uiFont (9.0f));
        g.drawText ("LATENCY 0.0 ms", { 818, 16, 100, 14 }, ui::Justification::Right);
        for (const auto& m : modules)
        {
            const auto& mb = m.bounds;
            const Rect strip { mb.x + 3, mb.y + 3, mb.w - 6, titleH - 6 };
            g.setColour (colour::stripInk);
            g.setFont (uiFont (11.0f, true));
            g.setLetterSpacing (2.0f);
            g.drawText (m.title, strip, ui::Justification::Centred);
            g.setLetterSpacing (0.0f);
        }
        caption (g, "LISTEN FOR", 94, 86, 9, colour::dimCream);
        caption (g, "CYCLE", 94, 238, 9, colour::dimCream);
        caption (g, cycleText, 94, 251, 17, colour::amber);
        caption (g, cycleNote, 94, 274, 9, colour::cream);
        const bool own = shapes->chosen() == fx::cycleshaper::voice;
        caption (g, own ? "every cycle keeps its own shape," : "every cycle is redrawn in this shape,", 193, 552, 10, colour::dimCream, false);
        caption (g, "as long and as loud as it was", 193, 566, 10, colour::dimCream, false);
        const bool down = everySecond->chosen() == fx::cycleshaper::octaveDown;
        caption (g, down ? "BLEND left: removed, gritty" : "BLEND and HOW MUCH", 452, 552, 10, colour::dimCream, false);
        caption (g, down ? "right: stretched, full and low" : "work with OCTAVE DOWN", 452, 566, 10, colour::dimCream, false);
        caption (g, loudness, 798, 573, 10, colour::cream);
    }
    // the lockup (NY's rule), measured on the drawn letters (the panel picture at 2x): the D 13.5 .. 34.5, NY 16.5 .. 32; the line
    // midway between NY's last ink (71.5) and the D's first (85); the name ends at 270
    static constexpr float lockupNyDy = 0.5f, lockupNameDy = 0.0f, lockupSubDy = 0.5f, lockupNameX = 86.0f, lockupSubX = 279.0f;
    static constexpr float lockupLineX = 77.75f, lockupInkTop = 13.5f, lockupInkBottom = 34.5f;
};

// ================================================================================================================
DeepMorphEditor::DeepMorphEditor (DeepMorphPlugin& p) : plugin (p) {}
DeepMorphEditor::~DeepMorphEditor() = default;

DeepMorphEditor::Page& DeepMorphEditor::ensurePage() const
{
    auto& self = const_cast<DeepMorphEditor&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds ({ 0, 0, self.page->width, self.page->height });
        self.page->resized();
    }
    return *self.page;
}

eacp::Graphics::View& DeepMorphEditor::view() { return ensurePage(); }
MakeASound::EditorSize DeepMorphEditor::initialSize() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void DeepMorphEditor::onAttached() { ensurePage().refresh (0.0f); ensurePage().startTimer(); }
void DeepMorphEditor::onRemoved() { if (page != nullptr) page->stopTimer(); }
void DeepMorphEditor::tick (float seconds) { ensurePage().refresh (seconds); }
void DeepMorphEditor::pressMatch() { ensurePage().pressMatch(); }
std::string DeepMorphEditor::loudnessText() const { return ensurePage().loudness; }
std::string DeepMorphEditor::matchLabel() const { return ensurePage().match.text; }
void DeepMorphEditor::hover (const std::string& control) { ensurePage().hover (control); }
void DeepMorphEditor::holdBack (double seconds) { ensurePage().testWait = seconds; }
std::vector<float> DeepMorphEditor::liveReadings() const
{
    auto& p = ensurePage();
    std::vector<float> r { p.inPeak.levelDb(), p.outPeak.levelDb(), p.live.cycleMs, p.cycles.zoom };
    for (auto* v : { &p.live.picture.in, &p.live.picture.out }) for (const auto& q : *v) r.push_back (q.y);
    return r;
}
std::vector<float> DeepMorphEditor::keyPicture() const { return ensurePage().keyShown; }
std::string DeepMorphEditor::cycleText() const { return ensurePage().cycleText + " " + ensurePage().cycleNote; }
int DeepMorphEditor::cyclesShown() const { auto& c = ensurePage().cycles; return c.steady ? (int) c.lines.size() - 1 : 0; }
int DeepMorphEditor::secondsMarked() const { int n = 0; for (const auto& l : ensurePage().cycles.lines) n += l.second ? 1 : 0; return n; }
void DeepMorphEditor::pressHelp() { ensurePage().pressHelp(); }
void DeepMorphEditor::openPresets (bool open) { ensurePage().openPresets (open); }
void DeepMorphEditor::chooseFactory (int index) { ensurePage().chooseFactory (index); }
void DeepMorphEditor::chooseUser (const std::string& name) { ensurePage().chooseUser (name); }
void DeepMorphEditor::stepPreset (int direction) { ensurePage().stepPreset (direction); }
bool DeepMorphEditor::savePreset (const std::string& name) { return ensurePage().savePreset (name); }
void DeepMorphEditor::deletePreset (const std::string& name) { ensurePage().deletePreset (name); }
void DeepMorphEditor::openSave() { ensurePage().openSave(); }
std::string DeepMorphEditor::presetTitle() const
{
    auto& p = ensurePage();
    p.updatePresetBar();
    return (p.presetBar.category.empty() ? "" : p.presetBar.category + ": ") + p.presetBar.title + (p.presetBar.edited ? " *" : "");
}
void DeepMorphEditor::useUserFolder (const std::string& folder, const std::string& trash)
{
    userPresets() = UserPresets (folder);
    userPresets().trash = trash;
}
std::string DeepMorphEditor::balloonTitle() const { return ensurePage().balloon.isVisible() ? ensurePage().balloon.text.title : ""; }
bool DeepMorphEditor::balloonFits() const { return ensurePage().balloon.fits; }
bool DeepMorphEditor::showsParameter (const std::string& path) const { return ensurePage().controlFor.count (path) > 0; }

void DeepMorphEditor::clickAt (float x, float y)   // (a control's own mouseDown, where it lies on the panel)
{
    auto& p = ensurePage();
    for (auto* c : { p.listenFor.get(), p.shapes.get(), p.everySecond.get() })
        if (const auto b = c->getBounds(); b.contains (Point { x, y }))
        {
            ui::MouseEvent e;
            e.position = { x - b.x, y - b.y };
            c->mouseDown (e);
        }
}
bool DeepMorphEditor::knobEnabled (const std::string& path) const
{
    for (auto& k : ensurePage().knobs) if (ensurePage().controlFor.at (path) == k.get()) return k->enabled();
    return false;
}
void DeepMorphEditor::moveKnob (const std::string& path, float up)
{
    for (auto& k : ensurePage().knobs)
        if (ensurePage().controlFor.at (path) == k.get())
        {
            ui::MouseEvent e;
            e.position = { 40, 40 };
            k->mouseDown (e);
            e.position.y -= up;
            k->mouseDrag (e);
            k->mouseUp (e);
        }
}
bool DeepMorphEditor::backgroundFits()
{
    return wornMetal().width() == (int) (panelW * 2) && wornMetal().height() == (int) (panelH * 2);
}
std::vector<unsigned char> DeepMorphEditor::snapshotPNG (float scale)
{
    const auto image = ensurePage().renderToImage (scale);
    if (! image.isValid()) return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}
} // namespace deepmorph
