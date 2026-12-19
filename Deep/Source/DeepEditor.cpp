#include "DeepEditor.h"
#include "DeepPlugin.h"
#include "Affected.h"
#include "Help.h"
#include "UserPresets.h"

#include <HostKeys/HostKeys.h>
#include <MeterViews/Meters.h>
#include <MeterViews/Scale.h>
#include <PresetViews/PresetViews.h>
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>

namespace deep
{
namespace ui = eacp::UI;
namespace mv = meterviews;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look (Eeq's, Ox's)
constexpr float titleH = 24, pad = 10, gap = 10, cheekW = 22, margin = 10;
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // 7 to 5 o'clock
constexpr float twoPi = 6.28318531f;
constexpr float innerW = 946, panelW = innerW + 2 * (cheekW + margin);
constexpr float topRow = 56, topH = 232, bottomRow = topRow + topH + gap, bottomH = 252, panelH = bottomRow + bottomH + margin;
constexpr float bassW = 470, toneW = 250, levelW = innerW - bassW - toneW - 2 * gap;
constexpr float bigR = 27, smallR = 17;                // the knobs' radii
constexpr float bigY = bottomRow + titleH + 42, smallY = bottomRow + 182;   // and their centres' lines
constexpr int partials = 12;

namespace colour
{
    const Color panel = Color::fromARGB (0xff212226);
    const Color cheek = Color::fromARGB (0xff17181b);
    const Color moduleEdge = Color::fromARGB (0xff4f5257);
    const Color plateTop = Color::fromARGB (0xff36383d), plateBottom = Color::fromARGB (0xff27292d);
    const Color stripTop = Color::fromARGB (0xffd6d8d6), stripBottom = Color::fromARGB (0xffa2a5a4);
    const Color stripInk = Color::fromARGB (0xff22252a);
    const Color amberLight = Color::fromARGB (0xfff8c36c), amberDark = Color::fromARGB (0xffcf7f22);
    const Color beigeTop = Color::fromARGB (0xffdfe0dc), beigeBottom = Color::fromARGB (0xffa3a5a2);
    const Color inkTop = Color::fromARGB (0xff2a2c30), inkBottom = Color::fromARGB (0xff111214);
    const Color cream = Color::fromARGB (0xffe8e6dc);
    const Color dimCream = Color::fromARGB (0xff989a98);
    const Color amber = Color::fromARGB (0xfff2a33a);
}

const Color teal = Color::fromARGB (0xff57c8d8);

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
void fillInk (ui::Graphics& g, const Rect& r, float radius)
{
    vGradient (g, r, colour::inkBottom, colour::inkTop); g.fillRoundedRect (r, radius); g.clearGradient();
    g.setColour (Color::fromARGB (0xff060708)); g.drawRoundedRect (r, radius, 1);
}
Rect centred (Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }
Point onCircle (Point c, float angle, float radius) { return { c.x + std::sin (angle) * radius, c.y - std::cos (angle) * radius }; }
void fillCircle (ui::Graphics& g, const Rect& r) { g.fillRoundedRect (r, std::min (r.w, r.h) * 0.5f); }

// ------------------------------------------------------------------------------------------------ parameter link
// One parameter as a control sees it: its value, and edits with the host's gestures (automation records them)
struct Link
{
    DeepPlugin* plugin = nullptr;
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
    std::function<bool()> idle;     // its setting does nothing now: drawn dim
    bool held = false;              // the knob SPECTRUM is showing, while it is in hand
    std::function<void (bool held)> onTurn;   // pressed (true) and let go (false; also a wheel step, a double-click)

    static constexpr float top = 11.0f;                  // over the ring (the ticks)
    static float heightFor (float r) { return top + 2 * r + 46; }

    void sync() override
    {
        const float n = link.norm();
        const bool i = idle && idle();
        if (n != shown || i != shownIdle) { shown = n; shownIdle = i; repaint(); }
    }
    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        shownIdle = idle && idle();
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
        if (shownIdle)
        {
            g.setColour (colour::plateBottom.withAlpha (0.6f));
            fillCircle (g, centred (c, radius * 2 + 18, radius * 2 + 18));
        }
        if (held)   // the knob in hand: ringed in the colour its frequencies have in SPECTRUM
        {
            g.setColour (colour::amber);
            g.drawRoundedRect (centred (c, radius * 2 + 20, radius * 2 + 20), radius + 10, 1.6f);
        }
        g.setColour (shownIdle ? colour::dimCream : colour::cream);
        g.setFont (uiFont (10.5f, true));
        g.drawText (label, { -6, c.y + radius + 14, w + 12, 13 }, ui::Justification::Centred);
        g.setColour (dragging ? colour::cream : shownIdle ? colour::dimCream : colour::amber);
        g.setFont (uiFont (10.5f));
        g.drawText (link.text(), { -8, c.y + radius + 29, w + 16, 14 }, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent& e) override { if (onHover) onHover (false); dragStart = link.norm(); downPos = e.position; dragging = true; link.begin(); if (onTurn) onTurn (true); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging) return;
        const float span = e.modifiers.shift ? 800.0f : 200.0f;
        link.set (dragStart + ((e.position.x - downPos.x) - (e.position.y - downPos.y)) / span);
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); if (onTurn) onTurn (false); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); if (onTurn) onTurn (false); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f));
        if (onTurn) onTurn (false);
        sync();
        return true;
    }
private:
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    bool dragging = false, shownIdle = false;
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

// ------------------------------------------------------------------------------------------------ THE NOTE
class NoteView final : public Synced
{
public:
    NoteView() { setInterceptsMouseClicks (true); }
    std::string name;                                  // "" = no note now (the last one's partials stay, dim)
    float hz = 0.0f, octaveDb = -120.0f;               // octaveDb: the octave's level, over -100 while it sounds
    bool octaveShown = false, any = false;             // any: a note has been heard
    std::array<float, partials> before {}, after {};   // dB against the strongest of the first three before

    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);

        const float nameW = 96;
        const bool now = ! name.empty();
        g.setColour (now ? colour::amber : colour::dimCream.withAlpha (0.5f));
        g.setFont (uiFont (34.0f, true));
        g.drawText (now ? name : "-", { 4, b.h * 0.5f - 32, nameW, 42 }, ui::Justification::Centred);
        g.setFont (uiFont (10.5f));
        g.setColour (now ? colour::cream : colour::dimCream);
        char buf[48];
        if (now) std::snprintf (buf, sizeof (buf), "%.1f Hz", hz);
        else std::snprintf (buf, sizeof (buf), "%s", any ? "no clear note" : "play the part");
        g.drawText (buf, { 4, b.h * 0.5f + 12, nameW, 16 }, ui::Justification::Centred);

        const Rect plot { nameW + 28, 20, b.w - nameW - 38, b.h - 42 };
        constexpr float topDb = 4.0f, floorDb = -36.0f;
        auto y = [&] (float db) { return plot.y + plot.h * (topDb - std::clamp (db, floorDb, topDb)) / (topDb - floorDb); };
        g.setFont (uiFont (9.0f));
        for (const int d : { 0, -12, -24, -36 })
        {
            g.setColour (Color::fromARGB (0xff33383a));
            g.fillRect ({ plot.x, y ((float) d), plot.w, 1 });
            g.setColour (colour::dimCream);
            g.drawText (std::to_string (d), { plot.x - 32, y ((float) d) - 7, 26, 14 }, ui::Justification::Right);
        }
        const int extra = octaveShown ? 1 : 0;
        const float slot = plot.w / (float) (partials + extra);
        auto bar = [&] (int at, float db, Color c, const std::string& label)
        {
            const Rect r { plot.x + slot * ((float) at + 0.18f), y (db), slot * 0.64f, std::max (0.0f, y (floorDb) - y (db)) };
            g.setColour (c.withAlpha (now ? 0.92f : 0.3f));
            if (any && r.h > 0.5f) g.fillRoundedRect (r, std::min (2.0f, r.h * 0.5f));
            g.setColour (colour::dimCream);
            g.drawText (label, { r.x - 8, plot.bottom() + 4, r.w + 16, 13 }, ui::Justification::Centred);
        };
        if (octaveShown) bar (0, octaveDb, colour::cream, "oct");
        for (int k = 0; k < partials; ++k)
        {
            bar (k + extra, after[(size_t) k], k == 0 ? colour::amber : teal, std::to_string (k + 1));
            if (any && before[(size_t) k] > floorDb)
            {
                g.setColour (Color::white (now ? 1.0f : 0.35f));
                g.fillRect ({ plot.x + slot * ((float) (k + extra) + 0.14f), y (before[(size_t) k]) - 1.25f, slot * 0.72f, 2.5f });
            }
        }
        // the even fall Smooth aims at (12 dB an octave from 150 Hz), dashed
        if (any && hz > 0)
        {
            g.setColour (colour::cream.withAlpha (now ? 0.75f : 0.3f));
            auto at = [&] (float k) { return Point { plot.x + slot * (k - 0.5f + (float) extra), y (-12.0f * std::max (0.0f, std::log2 (hz * k / 150.0f))) }; };
            for (float k = 1.0f; k < (float) partials; k += 0.2f) g.drawLine (at (k), at (std::min (k + 0.1f, (float) partials)), 1.2f);
        }
        // the key, top right (the bars there are low)
        g.setFont (uiFont (9.0f));
        g.setColour (colour::dimCream);
        g.drawText ("line = before    bar = after    dashed = even fall", { plot.right() - 300, 5, 300, 12 }, ui::Justification::Right);
    }
};

// ------------------------------------------------------------------------------------------------ SPECTRUM
// Before (a white line) and after (filled), live. While a knob is turned, the frequencies it changes are drawn again in
// amber over the rest, which goes dim: lighter as well as another colour (the owner's colour vision).
class SpectrumView final : public Synced
{
public:
    SpectrumView() { setInterceptsMouseClicks (true); }
    Affected lit;
    float strength = 0.0f;      // 1: a knob is held; 0: nothing is lit

    void setLevels (const std::vector<float>& hz, const std::vector<float>& before, const std::vector<float>& after)
    {
        const auto r = plot();
        auto at = [&] (size_t i, const std::vector<float>& db)
        { return Point { axis.toX (hz[i], r.x, r.w), std::clamp (scale.toY (db[i], r.y, r.h), r.y, r.bottom()) }; };
        auto a = path(), b = path(), fill = path();
        fill.moveTo ({ r.x, r.bottom() });
        for (size_t i = 0; i < hz.size(); ++i)
        {
            if (i == 0) { a.moveTo (at (i, after)); b.moveTo (at (i, before)); }
            else { a.lineTo (at (i, after)); b.lineTo (at (i, before)); }
            fill.lineTo (at (i, after));
        }
        fill.lineTo ({ r.right(), r.bottom() });
        fill.close();
        const auto stroke = [] (float w) { return eacp::GPUWidgets::StrokeStyle { .width = w, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round }; };
        afterLine.setStroke (a, stroke (1.3f));
        beforeLine.setStroke (b, stroke (1.0f));
        afterFill.setPath (fill);
        drawn = true;
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const auto r = plot();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
        g.setFont (uiFont (9.0f));
        for (const float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = axis.toX (hz, r.x, r.w);
            g.setColour (Color::fromARGB (0xff2b3032));
            g.fillRect ({ x, r.y, 1, r.h });
            g.setColour (colour::dimCream);
            g.drawText (mv::frequencyLabel (hz), { x - 16, r.bottom() + 4, 32, 13 }, ui::Justification::Centred);
        }
        for (const int db : { -40, -60, -80 })
        {
            const float y = scale.toY ((float) db, r.y, r.h);
            g.setColour (Color::fromARGB (0xff2b3032));
            g.fillRect ({ r.x, y, r.w, 1 });
            g.setColour (colour::dimCream);
            g.drawText (std::to_string (db), { r.x - 28, y - 7, 24, 14 }, ui::Justification::Right);
        }
        const float s = lit.ranges.empty() ? 0.0f : strength;   // (nothing to light: the rest stays as it is)
        if (drawn)
        {
            g.saveState();
            g.reduceClipRegion (r);
            g.setColour (teal.withAlpha (0.5f - 0.3f * s));
            g.fillPath (afterFill);
            g.setColour (teal.withAlpha (1.0f - 0.55f * s));
            g.fillPath (afterLine);
            g.restoreState();
            if (s > 0.0f)
                for (const auto& [low, high] : lit.ranges)
                {
                    const float x0 = axis.toX (std::max (low, axis.lowHz), r.x, r.w), x1 = axis.toX (std::min (high, axis.highHz), r.x, r.w);
                    if (x1 <= x0) continue;
                    g.saveState();
                    g.reduceClipRegion ({ x0, r.y, x1 - x0, r.h });
                    g.setColour (colour::amber.withAlpha (0.12f * s));
                    g.fillRect (r);
                    g.setColour (colour::amber.withAlpha (0.88f * s));
                    g.fillPath (afterFill);
                    g.setColour (Color::fromARGB (0xffffe2b0).withAlpha (s));
                    g.fillPath (afterLine);
                    g.restoreState();
                }
            g.saveState();
            g.reduceClipRegion (r);
            g.setColour (Color::white (0.85f - 0.3f * s));
            g.fillPath (beforeLine);
            g.restoreState();
        }
        if (strength > 0.0f && ! lit.text.empty())
        {
            g.setColour (colour::amber.withAlpha (strength));
            g.setFont (uiFont (10.5f, true));
            g.drawText (lit.text, { r.x, 4, r.w, 14 }, ui::Justification::Left);
        }
        g.setColour (colour::dimCream.withAlpha (lit.text.size() > 34 ? 1.0f - strength : 1.0f));   // (a long text needs the room)
        g.setFont (uiFont (9.0f));
        g.drawText ("line = before    filled = after", { r.right() - 200, 5, 200, 12 }, ui::Justification::Right);
    }
private:
    static eacp::GPUWidgets::Path path() { eacp::GPUWidgets::Path p; p.setFlatness (0.02f); return p; }
    Rect plot() const { const auto b = getLocalBounds(); return { 32, 22, b.w - 42, b.h - 42 }; }
    mv::FrequencyAxis axis;
    mv::DbAxis scale { -20.0f, -92.0f };   // (tilted 3 dB an octave: a bass track's strongest partials read about -30 to -45)
    ui::PathShape afterFill { *this }, afterLine { *this }, beforeLine { *this };
    bool drawn = false;
};
} // namespace

// ================================================================================================================
struct DeepEditor::Page final : ui::ComponentHost
{
    struct Module { std::string title; Rect bounds; };
    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
    };

    DeepPlugin& plugin;
    Root root { *this };
    std::map<std::string, MakeASound::Parameter*> params;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::map<std::string, Synced*> controlFor;
    std::vector<Module> modules;
    NoteView noteView;
    SpectrumView spectrum;
    std::unique_ptr<fx::SpectrumAnalyzer> inSpectrum, outSpectrum;
    double spectrumRate = 0.0;
    // the knob being turned ("" = none lately), and since when it has been let go
    std::string turning;
    bool held = false;
    float letGoFor = 0.0f, toneWas = 0.0f;
    int toneDirection = 0;
    static constexpr float litStays = 1.0f, litFades = 0.4f;
    mv::Theme theme = meterTheme();
    mv::LevelMeter inMeter { theme }, outMeter { theme };
    mv::GainReductionMeter evenMeter { theme };
    fx::PeakMeter inPeak, outPeak;
    float even = 0.0f, evenHeld = 0.0f, evenHoldLeft = 0.0f, limiting = 0.0f;
    Button match, helpKey;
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
    Rect loudnessAt;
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

    explicit Page (DeepPlugin& p) : plugin (p)
    {
        setBackgroundColour (colour::panel);
        plugin.parameters().forEach ([this] (MakeASound::Parameter& param, std::string_view id, std::string_view, bool, bool, auto)
                                     { params[std::string (id)] = &param; });
        layout();
        setRootComponent (root);
        refresh (0.0f);
    }
    ~Page() override { timer.reset(); }
    void startTimer() { timer.emplace ([this] { refresh (1.0f / 30.0f); }, 33); }
    void stopTimer() { timer.reset(); }

    Link link (const std::string& path)
    {
        auto it = params.find (path);
        return { &plugin, it == params.end() ? nullptr : it->second };
    }
    Knob& knob (const std::string& path, const std::string& label, float cx, float cy, float r)
    {
        auto k = std::make_unique<Knob> (link (path), label, r);
        const float w = r > 20 ? 92.0f : 68.0f;
        root.addAndMakeVisible (*k);
        k->setBounds ({ cx - w * 0.5f, cy - r - Knob::top, w, Knob::heightFor (r) });
        controlFor[path] = k.get();
        k->onTurn = [this, path] (bool down) { knobTurned (path, down); };
        knobs.push_back (std::move (k));
        return *knobs.back();
    }

    void layout()
    {
        const float L = cheekW + margin;
        // (the owner: the two top sections line up with the bottom ones: THE NOTE over BASS, SPECTRUM over TONE and LEVEL)
        modules.push_back ({ "THE NOTE", { L, topRow, bassW, topH } });
        root.addAndMakeVisible (noteView);
        noteView.setBounds ({ L + pad, topRow + titleH + 6, bassW - 2 * pad, topH - titleH - 6 - pad });
        const float spectrumX = L + bassW + gap, spectrumW = innerW - bassW - gap;
        root.addAndMakeVisible (spectrum);
        spectrum.setBounds ({ spectrumX + pad, topRow + titleH + 6, spectrumW - 2 * pad, topH - titleH - 6 - pad });

        modules.push_back ({ "BASS", { L, bottomRow, bassW, bottomH } });
        const float step = bassW / 4.0f;
        knob ("Bass/Sub", "SUB", L + step * 0.5f, bigY, bigR);
        knob ("Bass/Boom", "BOOM", L + step * 1.5f, bigY, bigR);
        knob ("Bass/Harmonics", "HARMONICS", L + step * 2.5f, bigY, bigR);
        knob ("Bass/Smooth", "SMOOTH", L + step * 3.5f, bigY, bigR);
        const auto octaveOff = [this] { return link ("Bass/Octave").plain() < 0.5f; };
        knob ("Bass/Octave", "OCTAVE", L + step * 1.5f, smallY, smallR).idle = octaveOff;
        knob ("Bass/Octave from", "FROM", L + step * 2.5f, smallY, smallR).idle = octaveOff;

        const float T = L + bassW + gap, tc = T + toneW * 0.5f;
        modules.push_back ({ "TONE", { T, bottomRow, toneW, bottomH } });
        knob ("Tone/Tone", "TONE", tc, bigY, bigR);
        knob ("Tone/Low cut", "LOW CUT", tc - 76, smallY, smallR);
        knob ("Tone/Mud", "MUD", tc, smallY, smallR);
        knob ("Tone/Highs", "HIGHS", tc + 76, smallY, smallR);

        const float V = T + toneW + gap;
        modules.push_back ({ "LEVEL", { V, bottomRow, levelW, bottomH } });
        knob ("Level/Even notes", "EVEN NOTES", V + 54, bigY, bigR);
        knob ("Level/Output", "OUTPUT", V + 54, smallY, smallR);
        const float my = bottomRow + titleH + 10, mh = 158;
        inMeter.showScale = outMeter.showScale = false;
        inMeter.caption = "IN"; outMeter.caption = "OUT"; evenMeter.caption = "GR";
        evenMeter.rangeDb = 12.0f;
        root.addAndMakeVisible (inMeter);
        root.addAndMakeVisible (outMeter);
        root.addAndMakeVisible (evenMeter);
        inMeter.setBounds ({ V + 106, my, 22, mh });
        outMeter.setBounds ({ V + 132, my, 22, mh });
        evenMeter.setBounds ({ V + 160, my, 34, mh });
        loudnessAt = { V + 100, my + mh + 4, levelW - 104, 14 };
        root.addAndMakeVisible (match);
        match.setBounds ({ V + 106, bottomRow + bottomH - 34, levelW - 106 - pad, 22 });
        match.text = "MATCH";
        match.onClick = [this] { pressMatch(); };
        root.addAndMakeVisible (meterArea);
        meterArea.setBounds ({ V + 104, my, 94, mh });
        root.addAndMakeVisible (helpKey);
        helpKey.setBounds ({ panelW - cheekW - margin - 132, 14, 52, 20 });
        helpKey.text = "HELP";
        helpKey.size = 9.0f;
        helpKey.onClick = [this] { pressHelp(); };

        // the presets: the bar in the header, the browser under it, the two questions over everything
        root.addAndMakeVisible (presetBar);
        presetBar.setBounds ({ 420, 12, 390, 24 });
        presetBar.onStep = [this] (int d) { stepPreset (d); };
        presetBar.onName = [this] { openPresets (! browser->isVisible()); };
        presetBar.onSave = [this] { openSave(); };
        const auto& names = presetCategoryNames();
        presetviews::Axis axis;
        axis.tabs.push_back ({ "ALL", presetviews::Tab::Kind::all });
        for (int c = 0; c < (int) names.size(); ++c) axis.tabs.push_back ({ names[(size_t) c], presetviews::Tab::Kind::category, c });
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
        browser->setBounds ({ 420, 40, 394, browser->maxHeight });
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
        modules.push_back ({ "SPECTRUM", { spectrumX, topRow, spectrumW, topH } });   // (last: paintPanel counts on the others' places)

        // the balloons: every control, and over them all the balloon itself
        addHelp ("Presets", presetBar);
        for (auto& [path, c] : controlFor) addHelp (path, *c);
        addHelp ("The note", noteView);
        addHelp ("Spectrum", spectrum);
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
            userSettings = values.empty() ? std::optional<Settings>() : DeepPlugin::settingsOf (values);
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
        userSettings = DeepPlugin::settingsOf (values);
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
        savePrompt.open (from.user ? from.name : "My Deep");
    }
    bool savePreset (const std::string& wanted)
    {
        const auto name = UserPresets::cleanName (wanted);
        const auto now = plugin.settings();
        if (! userPresets().save (name, DeepPlugin::valuesOf (now))) return false;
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
        auto out = link ("Level/Output");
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

    // ---------------------------------------------------------------- SPECTRUM
    void knobTurned (const std::string& path, bool down)
    {
        if (turning != path || (down && ! held)) toneDirection = 0;
        turning = path;
        held = down;
        for (auto& k : knobs)
            if (const bool mine = down && controlFor[path] == k.get(); mine != k->held) { k->held = mine; k->repaint(); }
        letGoFor = 0.0f;
    }
    void updateSpectrum (float seconds)
    {
        const double rate = plugin.sampleRate();
        if (rate != spectrumRate || inSpectrum == nullptr)
        {
            spectrumRate = rate;
            const int order = std::clamp (13 + (int) std::lround (std::log2 (rate / 48000.0)), 12, 15);   // (~6 Hz apart at any rate)
            inSpectrum = std::make_unique<fx::SpectrumAnalyzer> (order, 300);
            outSpectrum = std::make_unique<fx::SpectrumAnalyzer> (order, 300);
            for (auto* a : { inSpectrum.get(), outSpectrum.get() }) { a->setTilt (3.0f); a->setFallRate (36.0f); }
        }
        if (seconds > 0)
        {
            inSpectrum->update (plugin.before, rate, seconds);
            outSpectrum->update (plugin.after, rate, seconds);
            spectrum.setLevels (inSpectrum->frequencies(), inSpectrum->levelsDb(), outSpectrum->levelsDb());
        }
        // what the turned knob changes, following the note; lit while it is held and a moment after
        const float tone = link ("Tone/Tone").plain();
        if (std::abs (tone - toneWas) > 0.04f) { toneDirection = tone > toneWas ? 1 : -1; toneWas = tone; }
        if (! held && ! turning.empty() && (letGoFor += seconds) > litStays + litFades) turning.clear();
        spectrum.strength = turning.empty() ? 0.0f : held ? 1.0f : std::clamp (1.0f - (letGoFor - litStays) / litFades, 0.0f, 1.0f);
        spectrum.lit = turning.empty() ? Affected {} : affectedBy (turning, plugin.settings(), noteView.any ? noteView.hz : 0.0f, toneDirection);
        spectrum.repaint();
    }

    // ---------------------------------------------------------------- the timer
    static std::string nameOf (float hz)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
        return names[((midi % 12) + 12) % 12] + std::to_string (midi / 12 - 1);
    }
    void refresh (float seconds)
    {
        for (auto& k : knobs) k->sync();
        updatePresetBar();
        if (! over.empty() && ! balloon.isVisible() && seconds > 0 && overFor < restSeconds
            && (overFor += seconds) >= restSeconds && Help::shared().wants (over)) showBalloon (over);
        if (helpKey.lit != Help::shared().always()) { helpKey.lit = Help::shared().always(); helpKey.repaint(); }   // (another Deep's)
        // how much sound came since the last look (none while the music app is stopped)
        const double now = plugin.secondsPlayed(), fresh = std::clamp (now - played, 0.0, 1.0);
        played = now;
        silentFor = fresh > 0 ? 0.0f : silentFor + seconds;
        // THE NOTE
        auto& v = plugin.sound().view();
        const float hz = silentFor > 0.2f ? 0.0f : v.noteHz(), octave = link ("Bass/Octave").plain();
        noteView.name = hz > 0 ? nameOf (hz) : std::string();
        noteView.octaveShown = octave >= 0.5f;
        if (hz > 0)
        {
            const float keep = noteView.any && seconds > 0 ? std::exp (-seconds / 0.05f) : 0.0f;
            const float top = std::max ({ v.partialDb (1), v.partialDb (2), v.partialDb (3) });
            for (int k = 0; k < partials; ++k)
            {
                const float b = std::max (-60.0f, v.partialDb (k + 1) - top), a = std::max (-60.0f, b + v.liftDb (k + 1));
                auto& sb = noteView.before[(size_t) k];
                auto& sa = noteView.after[(size_t) k];
                sb = b + keep * (sb - b);
                sa = a + keep * (sa - a);
            }
            noteView.hz = hz;
            noteView.any = true;
            const float o = v.octaveNow() * octave / 100.0f;
            noteView.octaveDb = o > 1e-4f ? noteView.before[0] + 20.0f * std::log10 (o) : -120.0f;
        }
        noteView.repaint();
        updateSpectrum (seconds);

        // the meters
        if (seconds > 0)
        {
            inPeak.update (plugin.takeInputPeak(), seconds);
            outPeak.update (plugin.takeOutputPeak(), seconds);
            const float down = -20.0f * std::log10 (std::max (1e-4f, plugin.sound().takeLowestLevelGain()));
            even = std::max (down, even - 24.0f * seconds);
            if (even >= evenHeld) { evenHeld = even; evenHoldLeft = 1.5f; }
            else if ((evenHoldLeft -= seconds) <= 0) evenHeld = std::max (even, evenHeld - 12.0f * seconds);
            const float limited = -20.0f * std::log10 (std::max (1e-4f, plugin.sound().takeLowestLimiterGain()));
            limiting = std::max (limited, limiting - 6.0f * seconds);
        }
        inMeter.setLevels (inPeak.levelDb(), inPeak.heldDb(), inPeak.clipped());
        outMeter.setLevels (outPeak.levelDb(), outPeak.heldDb(), outPeak.clipped());
        evenMeter.setReduction (even, evenHeld, link ("Level/Even notes").plain() >= 0.5f);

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
        if (limiting > 0.5f) text = "LIMITING";
        else if (heard >= needed) { std::snprintf (buf, sizeof (buf), "%+.1f LU", std::abs (louderBy()) < 0.05 ? 0.0 : louderBy()); text = buf; }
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
    void paintPanel (ui::Graphics& g)
    {
        const auto b = root.getLocalBounds();
        g.setColour (colour::panel);
        g.fillRect (b);
        for (const float x : { 0.0f, b.w - cheekW })
        {
            const Rect r { x, 0, cheekW, b.h };
            vGradient (g, r, Color::fromARGB (0xff1d1e22), colour::cheek);
            g.fillRect (r);
            g.clearGradient();
            g.setColour (Color::white (0.03f));
            for (float y = 3; y < b.h; y += 7) g.fillRect ({ x + 3, y, cheekW - 6, 0.7f });
        }
        const float L = cheekW + margin + 4;
        g.setColour (colour::cream);
        g.setFont (serifFont (22, false));
        g.drawText ("NY", { L, 9.0f + lockupNyDy, 36, 30 }, ui::Justification::Left);
        g.setColour (colour::dimCream.withAlpha (0.6f));
        g.fillRect ({ lockupLineX, lockupInkTop, 1, lockupInkBottom - lockupInkTop });
        g.setColour (colour::amber);
        g.setFont (serifFont (30, true));
        g.drawText ("Deep", { L + 49, 4, 110, 40 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.setFont (uiFont (9.5f, true));
        g.setLetterSpacing (2.0f);
        g.drawText ("BASS SHAPER", { lockupSubX, 17 + lockupSubDy, 200, 14 }, ui::Justification::Left);
        g.setLetterSpacing (0.0f);
        g.setFont (uiFont (8.0f));
        g.drawText ("LATENCY 0.0 ms", { b.w - cheekW - margin - 200, 16, 200, 14 }, ui::Justification::Right);
        for (const auto& m : modules)
        {
            const auto& mb = m.bounds;
            g.setColour (Color::black (0.55f));
            g.drawShadow (ui::ShadowShape (mb, 6, { 0, 2 }, 7));
            vGradient (g, mb, colour::plateTop, colour::plateBottom);
            g.fillRoundedRect (mb, 6);
            g.clearGradient();
            g.setColour (Color::fromARGB (0xff0d0e10));
            g.drawRoundedRect (mb, 6, 1);
            const Rect strip { mb.x + 3, mb.y + 3, mb.w - 6, titleH - 6 };
            vGradient (g, strip, colour::stripTop, colour::stripBottom);
            g.fillRoundedRect (strip, 3);
            g.clearGradient();
            g.setColour (colour::stripInk);
            g.setFont (uiFont (9.5f, true));
            g.setLetterSpacing (1.5f);
            g.drawText (m.title, strip, ui::Justification::Centred);
            g.setLetterSpacing (0.0f);
        }
        // a line between each module's main knobs and its small ones; Tone's two ends
        g.setColour (colour::moduleEdge);
        for (size_t i = 1; i < 3; ++i) g.fillRect ({ modules[i].bounds.x + 14, smallY - 36, modules[i].bounds.w - 28, 1 });
        const float tc = modules[2].bounds.x + toneW * 0.5f;
        g.setColour (colour::dimCream);
        g.setFont (uiFont (9.0f, true));
        g.drawText ("BASS", { tc - 100, bigY - 7, 50, 14 }, ui::Justification::Centred);
        g.drawText ("MIDS", { tc + 50, bigY - 7, 50, 14 }, ui::Justification::Centred);
        g.setColour (loudness == "LIMITING" ? colour::amber : colour::cream);
        g.setFont (uiFont (9.5f, true));
        g.drawText (loudness, loudnessAt, ui::Justification::Centred);
    }
    // the lockup (NY's rule), measured on the drawn letters (2026-12-18, the panel picture at 2x): the D 13.5 .. 34.5, centre 24;
    // NY 16 .. 32, centre 24; the subtitle 20.5 .. 28, centre 24.25; the line midway between NY's last ink (71.5) and the
    // D's first (84); the subtitle 10 points after the p's last ink (162.5)
    static constexpr float lockupNyDy = 0.0f, lockupSubDy = 0.0f, lockupSubX = 172.5f;
    static constexpr float lockupLineX = 77.25f, lockupInkTop = 13.5f, lockupInkBottom = 34.5f;
};

// ================================================================================================================
DeepEditor::DeepEditor (DeepPlugin& p) : plugin (p) {}
DeepEditor::~DeepEditor() = default;

DeepEditor::Page& DeepEditor::ensurePage() const
{
    auto& self = const_cast<DeepEditor&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds ({ 0, 0, self.page->width, self.page->height });
        self.page->resized();
    }
    return *self.page;
}

eacp::Graphics::View& DeepEditor::view() { return ensurePage(); }
MakeASound::EditorSize DeepEditor::initialSize() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void DeepEditor::onAttached() { ensurePage().refresh (0.0f); ensurePage().startTimer(); }
void DeepEditor::onRemoved() { if (page != nullptr) page->stopTimer(); }
void DeepEditor::tick (float seconds) { ensurePage().refresh (seconds); }
void DeepEditor::pressMatch() { ensurePage().pressMatch(); }
std::string DeepEditor::noteName() const { return ensurePage().noteView.name; }
std::string DeepEditor::loudnessText() const { return ensurePage().loudness; }
std::string DeepEditor::matchLabel() const { return ensurePage().match.text; }
void DeepEditor::hover (const std::string& control) { ensurePage().hover (control); }
void DeepEditor::turnKnob (const std::string& path, float plain)
{
    auto& p = ensurePage();
    if (! p.held || p.turning != path) p.knobTurned (path, true);
    p.link (path).setPlain (plain);
}
void DeepEditor::letGo (const std::string& path) { ensurePage().knobTurned (path, false); }
std::string DeepEditor::litText() const { return ensurePage().spectrum.lit.text; }
float DeepEditor::litStrength() const { return ensurePage().spectrum.strength; }
void DeepEditor::pressHelp() { ensurePage().pressHelp(); }
void DeepEditor::openPresets (bool open) { ensurePage().openPresets (open); }
void DeepEditor::chooseFactory (int index) { ensurePage().chooseFactory (index); }
void DeepEditor::chooseUser (const std::string& name) { ensurePage().chooseUser (name); }
void DeepEditor::stepPreset (int direction) { ensurePage().stepPreset (direction); }
bool DeepEditor::savePreset (const std::string& name) { return ensurePage().savePreset (name); }
void DeepEditor::deletePreset (const std::string& name) { ensurePage().deletePreset (name); }
void DeepEditor::openSave() { ensurePage().openSave(); }
std::string DeepEditor::presetTitle() const
{
    auto& p = ensurePage();
    p.updatePresetBar();
    return (p.presetBar.category.empty() ? "" : p.presetBar.category + ": ") + p.presetBar.title + (p.presetBar.edited ? " *" : "");
}
void DeepEditor::useUserFolder (const std::string& folder, const std::string& trash)
{
    userPresets() = UserPresets (folder);
    userPresets().trash = trash;
}
std::string DeepEditor::balloonTitle() const { return ensurePage().balloon.isVisible() ? ensurePage().balloon.text.title : ""; }
bool DeepEditor::balloonFits() const { return ensurePage().balloon.fits; }
bool DeepEditor::showsParameter (const std::string& path) const { return ensurePage().controlFor.count (path) > 0; }

std::vector<unsigned char> DeepEditor::snapshotPNG (float scale)
{
    const auto image = ensurePage().renderToImage (scale);
    if (! image.isValid()) return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}
} // namespace deep
