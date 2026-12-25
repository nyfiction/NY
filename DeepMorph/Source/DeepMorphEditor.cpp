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
#include <CreditsCard/CreditsCard.h>
#include <CreditsCard/Testing.h>
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <tuple>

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
constexpr float panelW = 1190, panelH = 726;                       // (the approved mockup's places, point for point)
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
    const Color blue = Color::fromARGB (0xff3f93e0);       // the second voice (darker than the amber too: told apart without the hue)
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

// a control that does nothing now fades into the metal: the background's own piece over it, so no patch shows
void fadeOut (ui::Component& c, ui::Graphics& g)
{
    if (! wornMetal().isValid() || c.getHost() == nullptr) return;
    const auto at = c.getBounds();
    g.drawImage (c.getHost()->getImageCache().get (wornMetal()), { at.x * 2, at.y * 2, at.w * 2, at.h * 2 }, c.getLocalBounds(), 0.68f);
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
    std::function<std::array<float, 3>()> reach;         // what the LFO moves it through: from, to, and where it is now (0..1); from > to: it doesn't
    std::array<float, 3> reached { 1, 0, 0 };            // as it is drawn

    static constexpr float top = 11.0f;                  // over the ring (the ticks)
    static float heightFor (float r) { return top + 2 * r + 46; }

    void sync() override
    {
        const float n = link.norm();
        const bool on = enabled();
        if (n != shown || on != wasOn) { shown = n; wasOn = on; repaint(); }
        if (! reach) return;
        const auto r = reach();
        if (r == reached) return;
        if ((r[0] != reached[0] || r[1] != reached[1]) && r[0] <= r[1])
        {
            const Point c { getLocalBounds().w * 0.5f, top + radius };
            eacp::GPUWidgets::Path p;
            p.setFlatness (0.02f);
            for (int i = 0; i <= 40; ++i)
            {
                const Point at = onCircle (c, startAngle + (r[0] + (r[1] - r[0]) * (float) i / 40) * (endAngle - startAngle), radius + 6);
                if (i == 0) p.moveTo (at); else p.lineTo (at);
            }
            arc.setStroke (p, { .width = 3, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
        }
        reached = r;
        repaint();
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
        if (reach && reached[0] <= reached[1])
        {
            g.setColour (colour::amber);
            g.fillPath (arc);
            const Point at = onCircle (c, startAngle + reached[2] * (endAngle - startAngle), radius + 6);
            g.setColour (Color::black());
            fillCircle (g, centred (at, 8.6f, 8.6f));
            g.setColour (Color::white());
            fillCircle (g, centred (at, 7.2f, 7.2f));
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
        if (! wasOn) fadeOut (*this, g);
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
    ui::PathShape arc { *this };
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    bool dragging = false, wasOn = true;
};

// BALANCE: a fader lying under the two voices, voice 1 at its left end, voice 2 at its right
class Fader final : public Synced
{
public:
    explicit Fader (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;
    static constexpr float w = 884, h = 38, y = 19, left = 126, right = 746;    // (the handle's middle, from only 1 to only 2)
    void sync() override { if (link.norm() != shown) { shown = link.norm(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = link.norm();
        const bool one = link.plain() < 99.5f, two = link.plain() >= 0.5f;       // (a voice that is silent: its number is grey)
        g.setFont (uiFont (15.0f, true));
        g.setColour (one ? colour::amber : colour::dimCream);
        g.drawText ("1", { left - 50, y - 9, 30, 18 }, ui::Justification::Centred);
        g.setColour (two ? colour::blue : colour::dimCream);
        g.drawText ("2", { right + 20, y - 9, 30, 18 }, ui::Justification::Centred);
        const Rect slot { left - 7, y - 3, right - left + 14, 6 };
        g.setColour (Color::fromARGB (0xff0c0d0f)); g.fillRoundedRect (slot, 3);
        g.setColour (colour::moduleEdge); g.drawRoundedRect (slot, 3, 1);
        g.setColour (colour::dimCream);
        for (int i = 0; i <= 20; ++i)
        {
            const float x = left + (right - left) * (float) i / 20, l = i % 10 == 0 ? 8.0f : 4.0f;
            g.fillRect ({ x - 0.5f, y - 9 - l, 1, l });
            g.fillRect ({ x - 0.5f, y + 9, 1, l });
        }
        const float x = left + shown * (right - left);
        const Rect cap { x - 9, y - 16, 18, 32 };
        g.setColour (Color::black (0.6f)); g.fillRoundedRect ({ cap.x - 1, cap.y + 1, cap.w + 2, cap.h + 2 }, 4);
        fillBeige (g, cap, 3);
        g.setColour (colour::stripInk); g.fillRect ({ x - 1, y - 12, 2, 24 });
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (10.5f));
        g.drawText (link.text(), { right + 56, y - 7, 70, 14 }, ui::Justification::Left);
    }
    void mouseDown (const ui::MouseEvent& e) override { if (onHover) onHover (false); dragStart = link.norm(); downX = e.position.x; dragging = true; link.begin(); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging) return;
        link.set (dragStart + (e.position.x - downX) / ((right - left) * (e.modifiers.shift ? 4.0f : 1.0f)));
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (0.5f); sync(); }   // the middle (Init's "only 1" is the left end)
    bool mouseWheelMove (const ui::MouseEvent& e) override { link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f)); sync(); return true; }
private:
    float shown = -1, dragStart = 0, downX = 0;
    bool dragging = false;
};

// How loud one voice is heard (BALANCE counted), in its own colour: -48 dB at the foot, 0 at the top
class VoiceMeter final : public Synced
{
public:
    explicit VoiceMeter (Color c) : ink (c) { setInterceptsMouseClicks (true); }
    float level = 0;                                     // 0..1 of its height
    void show (float db)
    {
        const float now = std::clamp ((db + 48) / 48, 0.0f, 1.0f);
        if (std::abs (now - level) > 0.004f || (now == 0) != (level == 0)) { level = now; repaint(); }
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour (Color::fromARGB (0xff14181a)); g.fillRoundedRect (b, 2);
        const float h = (b.h - 2) * level;
        if (h > 0.5f) { g.setColour (ink); g.fillRect ({ 1, b.h - 1 - h, b.w - 2, h }); }
        g.setColour (colour::moduleEdge); g.drawRoundedRect (b, 2, 1);
    }
private:
    Color ink;
};

// The key in a voice's title: lit while the voice is heard. It moves BALANCE, nothing else (the panel does that)
class OnKey final : public Synced
{
public:
    explicit OnKey (Color c) : ink (c) { setInterceptsMouseClicks (true); }
    std::function<bool()> on;
    std::function<void()> onClick;
    void sync() override { if (on() != shown) repaint(); }
    void paint (ui::Graphics& g) override
    {
        shown = on();
        const auto b = getLocalBounds();
        const float wide = shown ? 40 : 66;
        const Rect r { b.w - wide - 1, 1, wide, b.h - 2 };
        g.setColour (Color::fromARGB (0xff17181b)); g.fillRoundedRect (r, 3);
        g.setColour (over ? colour::cream : Color::black()); g.drawRoundedRect (r, 3, 1);
        const Rect lamp = centred ({ r.x + 10, r.y + r.h * 0.5f }, 7, 7);
        g.setColour (shown ? ink : Color::fromARGB (0xff3a3d41)); fillCircle (g, lamp);
        g.setColour (shown ? ink : colour::cream);
        g.setFont (uiFont (9.0f, true));
        g.drawText (shown ? "ON" : "TURN ON", { r.x + 17, r.y, r.w - 17, r.h }, ui::Justification::Left);
    }
    void mouseDown (const ui::MouseEvent&) override { if (onHover) onHover (false); onClick(); }
    void mouseEnter (const ui::MouseEvent& e) override { over = true; repaint(); Synced::mouseEnter (e); }
    void mouseExit (const ui::MouseEvent& e) override { over = false; repaint(); Synced::mouseExit (e); }
private:
    Color ink;
    bool shown = true, over = false;
};

// The filter's envelope (DeepFuzz's screen): A D S R as a shape from CUTOFF (its foot) up by DEPTH (its top), a dot where a note is on it;
// with TOUCH up, a trace of how far the filter really opened in the last 3 s
class EnvelopeView final : public Synced
{
public:
    EnvelopeView (Link a, Link d, Link s, Link r, Link cut, Link dep, Link feel)
        : attack (a), decay (d), sustain (s), release (r), cutoff (cut), depth (dep), touch (feel) { setInterceptsMouseClicks (true); }
    Link attack, decay, sustain, release, cutoff, depth, touch;
    static constexpr int traceLength = 90;              // ticks of 33 ms: 3 s
    // a tick's reading for the trace: the highest the envelope reached in it (so a short opening still shows)
    void push (float high)
    {
        trace[(size_t) traceAt] = std::clamp (high, 0.0f, 1.0f);
        traceAt = (traceAt + 1) % traceLength;
        if (tracing()) { buildTrace(); repaint(); }
    }
    float env = 0, shape = 0, stageTime = 0;        // the envelope (TOUCH in it); A D S R's alone
    int stage = 0;
    Point dot { 0, 0 }, shapeDot { 0, 0 };
    void show (float e, int st, float t, float sh)
    {
        const std::array<float, 7> now { attack.plain(), decay.plain(), sustain.plain(), release.plain(), cutoff.plain(), depth.plain(), tracing() ? 1.0f : 0.0f };
        const bool changed = now != drawnFor;
        if (changed) { drawnFor = now; build(); if (tracing()) buildTrace(); }
        env = e; stage = st; stageTime = t; shape = sh;
        const Point d = dotAt(), sd = shapeDotAt();
        auto moved = [] (Point a, Point b) { return std::abs (a.x - b.x) > 0.2f || std::abs (a.y - b.y) > 0.2f; };
        if (changed || moved (d, dot) || moved (sd, shapeDot)) { dot = d; shapeDot = sd; repaint(); }
    }
    void sync() override { show (env, stage, stageTime, shape); }
    void paint (ui::Graphics& g) override
    {
        if (drawnFor[0] < 0) show (env, stage, stageTime, shape);
        const auto b = getLocalBounds(), r = plot();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
        g.setColour (Color::fromARGB (0xff2a2f31));
        for (int i = 1; i < 3; ++i) g.fillRect ({ r.x, r.y + r.h * (float) i / 3.0f, r.w, 1 });
        g.setColour (colour::amber.withAlpha (0.18f));   // the A D S R shape, always (ATTACK and RELEASE shape it even at TOUCH 100 %)
        g.fillPath (fill);
        g.setColour (colour::amber);
        g.fillPath (line);
        if (tracing())   // TOUCH up: what the filter did, a thin white line over the shape
        {
            g.setColour (Color::white());
            g.fillPath (traceLine);
        }
        if (tracing())   // (the trace runs under the labels: they keep a patch of the screen's own dark)
        {
            g.setColour (Color::fromARGB (0xff14181a).withAlpha (0.85f));
            g.fillRoundedRect ({ r.x - 1, r.y - 1, 36, 10 }, 2);
            g.fillRoundedRect ({ r.x - 1, r.bottom() - 11, 36, 10 }, 2);
        }
        g.setColour (colour::dimCream);
        g.setFont (uiFont (7.0f, true));
        g.drawText (hzText (cutoff.plain() * std::exp2 (depth.plain())), { r.x + 1, r.y - 1, 60, 10 }, ui::Justification::Left);
        g.drawText (hzText (cutoff.plain()), { r.x + 1, r.bottom() - 11, 60, 10 }, ui::Justification::Left);
        static const char* letters[4] { "A", "D", "S", "R" };
        for (int i = 0; i < 4; ++i) g.drawText (letters[i], { (xs[(size_t) i] + xs[(size_t) i + 1]) * 0.5f - 6, r.bottom() - 9, 12, 9 }, ui::Justification::Centred);
        g.setColour (Color::white());
        fillCircle (g, centred (dot, 6, 6));
        if (tracing()) fillCircle (g, centred (shapeDot, 6, 6));   // (a dot on the shape too, where A D S R alone have it)
    }
private:
    using Path = eacp::GPUWidgets::Path;
    ui::PathShape line { *this }, fill { *this }, traceLine { *this };
    std::array<float, 7> drawnFor { -1, -1, -1, -1, -1, -1, -1 };
    std::array<float, traceLength> trace {};
    int traceAt = 0;                                // where the next reading goes (the oldest is there now)
    bool tracing() const { return touch.plain() > 0.0f; }
    void buildTrace()
    {
        const auto r = plot();
        auto p = path();
        for (int i = 0; i < traceLength; ++i)
        {
            const Point q { r.x + r.w * (float) i / (traceLength - 1), yOf (trace[(size_t) ((traceAt + i) % traceLength)]) };
            if (i == 0) p.moveTo (q); else p.lineTo (q);
        }
        traceLine.setStroke (p, { .width = 1.3f, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
    }
    std::array<float, 5> xs {};                     // where the rest ends, A, D, S and R end
    Rect plot() const { const auto b = getLocalBounds(); return { 6, 7, b.w - 12, b.h - 14 }; }
    float yOf (float e) const { const auto r = plot(); return r.bottom() - std::clamp (e, 0.0f, 1.0f) * r.h; }
    static std::string hzText (float hz)
    {
        char buf[24];
        if (hz >= 1000) std::snprintf (buf, sizeof (buf), "%.1f kHz", hz / 1000); else std::snprintf (buf, sizeof (buf), "%.0f Hz", hz);
        return buf;
    }
    float held() const { return std::clamp (sustain.plain(), 0.0f, 100.0f) / 100; }
    void build()
    {
        const auto r = plot();
        const float lead = 32, hold = 30, room = r.w - lead - hold;
        auto share = [] (float ms) { return 0.4f + std::log1p (std::max (0.0f, ms) / 5.0f); };   // (longer takes more room, but a 3 s release does not crowd the rest out)
        const float a = share (attack.plain()), d = share (decay.plain()), rel = share (release.plain()), sum = a + d + rel;
        xs = { r.x + lead, 0, 0, 0, r.right() };
        xs[1] = xs[0] + room * a / sum;
        xs[2] = xs[1] + room * d / sum;
        xs[3] = xs[2] + hold;
        const float s = held();
        auto p = path();
        auto f = path();
        p.moveTo ({ r.x, yOf (0) });
        p.lineTo ({ xs[0], yOf (0) });
        p.lineTo ({ xs[1], yOf (1) });
        f.moveTo ({ xs[0], yOf (0) });
        f.lineTo ({ xs[1], yOf (1) });
        constexpr int steps = 24;
        for (int i = 1; i <= steps; ++i)     // decay: most of the way to S in the time set (as the engine: a third of it a step)
        {
            const float t = (float) i / steps, e = s + (1 - s) * std::exp (-3.0f * t);
            const Point q { xs[1] + t * (xs[2] - xs[1]), yOf (e) };
            p.lineTo (q); f.lineTo (q);
        }
        const float sEnd = s + (1 - s) * std::exp (-3.0f);
        p.lineTo ({ xs[3], yOf (sEnd) }); f.lineTo ({ xs[3], yOf (sEnd) });
        for (int i = 1; i <= steps; ++i)
        {
            const float t = (float) i / steps, e = sEnd * std::exp (-3.0f * t) * (1 - t * t * t);
            const Point q { xs[3] + t * (xs[4] - xs[3]), yOf (e) };
            p.lineTo (q); f.lineTo (q);
        }
        f.lineTo ({ xs[4], yOf (0) });
        f.close();
        line.setStroke (p, { .width = 1.8f, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
        fill.setPath (f);
    }
    Point dotAt() const
    {
        if (tracing()) return { plot().right(), yOf (trace[(size_t) ((traceAt + traceLength - 1) % traceLength)]) };
        return along (env);
    }
    Point shapeDotAt() const { return along (shape); }
    Point along (float e) const   // where an envelope at this height is on the A D S R shape, in the stage it is in
    {
        auto part = [] (float t, float ms) { return std::clamp (t * 1000.0f / std::max (0.5f, ms), 0.0f, 1.0f); };
        switch (stage)
        {
            case 1: return { xs[0] + std::clamp (e, 0.0f, 1.0f) * (xs[1] - xs[0]), yOf (e) };
            case 2: return { xs[1] + part (stageTime, decay.plain()) * (xs[2] - xs[1]), yOf (e) };
            case 3: return { xs[2] + std::clamp (stageTime, 0.0f, 1.0f) * (xs[3] - xs[2]), yOf (e) };
            case 4: return { xs[3] + part (stageTime, release.plain()) * (xs[4] - xs[3]), yOf (e) };
            default: return { xs[0], yOf (e) };
        }
    }
    static Path path() { Path p; p.setFlatness (0.05f); return p; }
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
    std::function<bool()> usable;                       // none: always (as a knob's)
    bool enabled() const { return ! usable || usable(); }
    std::function<bool()> renew;                        // draws the curves again if what they show has changed
    int chosen() const { return (int) std::lround (link.plain()); }
    void sync() override { if (renew && renew()) repaint(); if (chosen() != shown || enabled() != wasOn) { shown = chosen(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        wasOn = enabled();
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
        if (! wasOn) fadeOut (*this, g);
    }
    void mouseDown (const ui::MouseEvent& e) override
    {
        if (onHover) onHover (false);
        if (! enabled()) return;
        if (const int k = keyAt (e.position); k >= 0 && k != chosen()) { link.setPlainOnce ((float) k); repaint(); }
    }
    void mouseMove (const ui::MouseEvent& e) override { if (const int k = enabled() ? keyAt (e.position) : -1; k != over) { over = k; repaint(); } }
    void mouseExit (const ui::MouseEvent& e) override { over = -1; repaint(); Synced::mouseExit (e); }
private:
    int keyAt (Point p) const { for (int i = 0; i < (int) keys.size(); ++i) if (keys[(size_t) i].contains (p)) return i; return -1; }
    int shown = -1, over = -1;
    bool wasOn = true;
};

// One key that is on or off by itself: what the LFO moves
class Switch final : public Synced
{
public:
    Switch (Link l, std::string text) : link (l), label (std::move (text)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string label;
    bool on() const { return link.plain() > 0.5f; }
    void sync() override { if (on() != shown) { shown = on(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = on();
        const auto b = getLocalBounds();
        const Rect r { 1, 1, b.w - 2, b.h - 2 };
        if (shown) fillAmber (g, r, 3);
        else
        {
            g.setColour (Color::fromARGB (0xff17181b)); g.fillRoundedRect (r, 3);
            g.setColour (over ? colour::dimCream : colour::moduleEdge); g.drawRoundedRect (r, 3, 1);
        }
        g.setColour (shown ? Color::black() : colour::cream);
        g.setFont (uiFont (8.0f, true));
        g.drawText (label, { r.x - 4, r.y, r.w + 8, r.h }, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent&) override { if (onHover) onHover (false); link.setPlainOnce (on() ? 0.0f : 1.0f); sync(); }
    void mouseEnter (const ui::MouseEvent& e) override { over = true; repaint(); Synced::mouseEnter (e); }
    void mouseExit (const ui::MouseEvent& e) override { over = false; repaint(); Synced::mouseExit (e); }
private:
    bool shown = false, over = false;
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
void roundIcon (ui::PathShape& shape, bool isSine, const Rect& r, float w = 2)
{
    eacp::GPUWidgets::Path p;
    p.setFlatness (0.02f);
    for (int i = 0; i <= 48; ++i)
    {
        const float x = (float) i / 48, y = isSine ? std::sin (twoPi * x) : 0.75f * std::sin (2 * twoPi * x) * (1 - 0.35f * x) + 0.35f * std::sin (twoPi * x + 0.4f) - 0.12f;
        const Point at { r.x + r.w * x, r.y + r.h * 0.5f * (1 - y) };
        if (i == 0) p.moveTo (at); else p.lineTo (at);
    }
    shape.setStroke (p, { .width = w, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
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
// The last eight cycles, held still by starting every picture where a cycle starts: IN as it came, the two shapes by themselves
// (before BALANCE and the filter; one that isn't heard isn't drawn), OUT as it goes out, on
// one time line (what little the shape is late shows as it is). No cycles (an s, a breath, silence): the sound as it runs.
struct Picture
{
    std::vector<Point> in, out, one, two;     // x 0..1 across, y the sample's value; all have the same x's
    struct Line { float x; bool second; };
    std::vector<Line> lines;           // where cycles start
    bool steady = false;               // it starts at a cycle's start
};

class CyclesView final : public Synced
{
public:
    CyclesView() { setInterceptsMouseClicks (true); }
    bool removed = false;              // EVERY 2ND CYCLE removes all of it (only one shape heard)
    bool showOne = true, showTwo = false;
    float shapesZoom = 1.0f;
    float zoom = 1.0f;                 // the picture's height: the louder of the two fills it
    void show (const Picture& p, float seconds)
    {
        lines = p.lines;
        steady = p.steady;
        float top = 0;
        for (auto* v : { &p.in, &p.out }) for (const auto& q : *v) top = std::max (top, std::abs (q.y));
        const float wanted = 1.0f / std::max (top, 0.02f);
        zoom = wanted < zoom ? wanted : wanted + std::exp (-seconds / 0.25f) * (zoom - wanted);   // (shrinks at once: nothing runs out of the picture)
        top = 0;
        if (showOne) for (const auto& q : p.one) top = std::max (top, std::abs (q.y));
        if (showTwo) for (const auto& q : p.two) top = std::max (top, std::abs (q.y));
        const float high = 1.0f / std::max (top, 0.02f);
        shapesZoom = high < shapesZoom ? high : high + std::exp (-seconds / 0.25f) * (shapesZoom - high);
        const auto b = getLocalBounds();
        for (auto [w, from] : { std::pair { &first, &p.one }, { &second, &p.two } })
        {
            std::vector<Point> curve;
            for (const auto& q : *from) curve.push_back ({ 8 + (b.w - 16) * q.x, shapesMid - q.y * shapesZoom * shapesH });
            w->setStroke (line (curve), stroke (2.0f));
        }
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
            w->line.setStroke (line (curve), stroke (isIn ? 1.6f : 2.4f));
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
                    g.drawText ("removed", { x, shapesMid - 14, next - x, 12 }, ui::Justification::Centred);
                }
            }
            g.setColour (Color::fromARGB (0xff5a6164));
            for (float y = 6; y < b.h - 6; y += 6) g.fillRect ({ x - 0.5f, y, 1, 3 });
        }
        g.setColour (Color::fromARGB (0xff3a4043));
        g.fillRect ({ 8, inMid - 0.5f, w, 1 });
        g.fillRect ({ 8, shapesMid - 0.5f, w, 1 });
        g.fillRect ({ 8, outMid - 0.5f, w, 1 });
        g.setColour (Color::fromARGB (0xff23292b));
        g.fillRect ({ 1, 63, b.w - 2, 1 });
        g.fillRect ({ 1, 123, b.w - 2, 1 });
        g.saveState();
        g.reduceClipRegion ({ 1, 1, b.w - 2, b.h - 2 });
        for (auto* s : { &input, &output })
        {
            const Color c = s == &input ? colour::cream : Color::white();
            g.setColour (c.withAlpha (s == &input ? 0.08f : 0.16f));
            g.fillPath (s->up);
            g.fillPath (s->down);
            g.setColour (c);
            g.fillPath (s->line);
        }
        if (showOne) { g.setColour (colour::amber); g.fillPath (first); }
        if (showTwo) { g.setColour (colour::blue); g.fillPath (second); }
        g.restoreState();
        g.setFont (uiFont (9.5f, true));
        auto tag = [&g] (const char* text, float y, float wide, Color c)      // (on a patch of the screen's own dark: the lines run under it)
        {
            g.setColour (Color::fromARGB (0xff14181a).withAlpha (0.85f)); g.fillRoundedRect ({ 5, y, wide, 13 }, 2);
            g.setColour (c); g.drawText (text, { 9, y, wide, 13 }, ui::Justification::Left);
        };
        tag ("IN", 5, 18, colour::cream);
        if (showOne) tag ("1", 66, 12, colour::amber); else tag ("1: OFF", 66, 38, colour::dimCream);
        if (showTwo) tag ("2", 108, 12, colour::blue); else tag ("2: OFF", 108, 38, colour::dimCream);
        tag (showOne && showTwo ? "OUT: 1 + 2" : showTwo ? "OUT: 2" : "OUT: 1", b.h - 17, showOne && showTwo ? 60 : 40, Color::white());
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
    }
    std::vector<Picture::Line> lines;
    bool steady = false;
private:
    using Path = eacp::GPUWidgets::Path;
    static constexpr float inMid = 33, inH = 26, shapesMid = 93, shapesH = 25, outMid = 152, outH = 26;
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
    ui::PathShape first { *this }, second { *this };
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
    std::unique_ptr<Choice> listenFor;
    std::array<std::unique_ptr<Choice>, 2> shapes, everySecond;   // for voice 1 and voice 2
    std::array<std::unique_ptr<OnKey>, 2> onKeys;
    std::array<std::unique_ptr<VoiceMeter>, 2> voiceMeters;
    std::array<fx::PeakMeter, 2> voicePeaks;
    std::uint64_t voicesRead = 0;                               // how much of the voices' taps was measured
    float bothAt = 50;                                          // where BALANCE last let both be heard: a voice turned on comes back there
    std::array<bool, 2> captioned { true, true };               // the voices' captions, as drawn: not faded
    std::unique_ptr<Fader> balance;
    std::unique_ptr<Choice> lfoShape;
    std::array<std::unique_ptr<Switch>, 3> lfoMoves;            // WIDTH 1, WIDTH 2, PHASE 2
    std::array<Knob*, 3> swung {};                              //   and those knobs
    std::array<std::vector<float>, 2> keyShown;                 // OCTAVE DOWN's pictures: their heights (tests)
    std::map<std::string, Synced*> controlFor;
    std::vector<Module> modules;
    CyclesView cycles;
    std::unique_ptr<EnvelopeView> envelope;
    // everything live, read once a tick; the panel draws the reading whose sound is being heard now (HeardTime). MATCH's own
    // measuring doesn't wait: it is no display.
    struct Live
    {
        double played = 0.0;                 // the plug-in's seconds
        Picture picture;
        float cycleMs = 0.0f;                // 0: no cycles now
        float inPeak = 0.0f, outPeak = 0.0f; // the highest since the last tick
        std::array<float, 2> voicePeak {};   //   and each voice's, as BALANCE lets it through
        float opened = 0, filterShape = 0, filterStageTime = 0;   // the filter: how far it opened (the highest too); A D S R alone
        int filterStage = 0;
        float lfo = 0;                       // -1..1
        void absorb (const Live& before)     // (the one before this was passed over: its extremes still count)
        {
            inPeak = std::max (inPeak, before.inPeak);
            outPeak = std::max (outPeak, before.outPeak);
            opened = std::max (opened, before.opened);
            for (size_t i = 0; i < 2; ++i) voicePeak[i] = std::max (voicePeak[i], before.voicePeak[i]);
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
    // the credits window (the owner, 2026-12-24: in every app and plug-in): a click on NY | DeepMorph opens it
    ny::CreditsMark creditsMark;
    ny::CreditsCard credits { creditsText() };
    static ny::CreditsText creditsText()   // (as docs/licenses.txt, which it shows too)
    {
        return { "DeepMorph", DEEPMORPH_VERSION_STRING,
                 { { "MakeASound", "by Eyal Amir: the plug-in" },
                   { "eacp", "by Eyal Amir: the window and its graphics (with miniz and {fmt} inside)" },
                   { "Miro, EADataStructures, ESIMD, ResEmbed", "by Eyal Amir: what MakeASound and eacp build on" },
#if defined (_WIN32)
                   { "VST 3 SDK", "by Steinberg Media Technologies GmbH: the VST3 format" },
#else
                   { "AudioUnitSDK", "by Apple: the Audio Unit format" },
#endif
                   { "Signalsmith Stretch, Signalsmith Linear", "by Geraint Luff / Signalsmith Audio: part of EffectsCore" },
                   { "EffectsCore, MeterViews, PresetViews, HostKeys", "NY's own: the sound, the meters, the presets, the keys" } },
#if defined (_WIN32)
                 "VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries."
#else
                 {}
#endif
               };
    }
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
    // every key the panel doesn't type is the music app's (the owner's rule for every NY plug-in)
    MakeASound::Editor* editor = nullptr;
    ny::HostKeys hostKeys { *this };
    // (only SAVE's name field types; Escape closes what is open)
    void keyDown (const eacp::Graphics::KeyEvent& key) override
    {
        if (credits.keyDown (key)) return;   // (Escape, while the credits are open)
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
        if (credits.keyUp (key)) return;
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
        root.addChildComponent (credits);   // (the last one: in front of everything)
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
    Knob& knob (const std::string& path, const std::string& label, float cx, float cy, float r, float w = 92.0f)
    {
        auto k = std::make_unique<Knob> (link (path), label, r);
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
        modules.push_back ({ "THE CYCLES", { 32, 56, 1126, 218 } });
        listenFor = choice ("Cycles/Listen for", { { 44, 100, 31, 20 }, { 78, 100, 31, 20 }, { 112, 100, 31, 20 } }, 0);
        listenFor->face = [] (ui::Graphics& g, int i, const Rect& r, bool on)
        {
            static const char* names[] = { "LOW", "MID", "HIGH" };
            g.setColour (on ? Color::black() : colour::cream);
            g.setFont (uiFont (10.0f, true));
            g.drawText (names[i], { r.x - 4, r.y, r.w + 8, r.h }, ui::Justification::Centred);
        };
        knob ("Cycles/Gate", "GATE", 94, 154, 17);
        root.addAndMakeVisible (cycles);
        cycles.setBounds ({ 160, 84, 986, 182 });

        layoutVoice (0, 32, "Shape/", "Every 2nd cycle/");
        layoutVoice (1, 486, "Shape 2/", "Every 2nd cycle, shape 2/");
        {
            using namespace fx::cycleshaper;
            const std::tuple<const char*, const char*, const char*, float> places[3] { { "LFO/Width 1", "Shape/Width", "WIDTH 1", lfoWidthSwing }, { "LFO/Width 2", "Shape 2/Width", "WIDTH 2", lfoWidthSwing },
                                                                                       { "LFO/Phase 2", "Shape 2/Phase", "PHASE 2", lfoPhaseSwing } };
            for (int i = 0; i < 3; ++i)
            {
                const auto& [path, moves, label, swing] = places[(size_t) i];
                auto& s = lfoMoves[(size_t) i] = std::make_unique<Switch> (link (path), label);
                root.addAndMakeVisible (*s);
                s->setBounds ({ 805.0f + 40.0f * (float) i, 599, 40, 22 });
                controlFor[path] = s.get();
                auto* k = swung[(size_t) i] = static_cast<Knob*> (controlFor.at (moves));
                k->reach = [this, on = link (path), amount = link ("LFO/Amount"), it = link (moves), most = swing]
                {
                    const float far = most * amount.plain() / 100;
                    if (on.plain() < 0.5f || far <= 0) return std::array<float, 3> { 1, 0, 0 };
                    auto at = [&it, far] (float x) { return it.param->toNormalized (std::clamp (it.plain() + far * x, it.param->minValue(), it.param->maxValue())); };
                    return std::array<float, 3> { at (-1), at (1), at (live.lfo) };
                };
            }
        }

        modules.push_back ({ "BALANCE", { 32, 498, 900, 64 } });
        balance = std::make_unique<Fader> (link ("Shapes/Balance"));
        root.addAndMakeVisible (*balance);
        balance->setBounds ({ 40, 521, Fader::w, Fader::h });
        controlFor["Shapes/Balance"] = balance.get();
        modules.push_back ({ "BOTH VOICES", { 940, 282, 218, 280 } });
        knob ("Shape/Dynamics", "DYNAMICS", 1049, 354, 20);
        knob ("Shape/Consonants", "CONSONANTS", 1049, 478, 20);

        modules.push_back ({ "FILTER", { 32, 570, 651, 136 } });
        const std::pair<const char*, const char*> filterKnobs[] { { "Filter/Cutoff", "CUTOFF" }, { "Filter/Emphasis", "EMPHASIS" }, { "Filter/Follow", "FOLLOW" },
                                                                  { "Filter/Open", "DEPTH" } /* (the id songs keep: OPEN until 0.5.0) */, { "Filter/Touch", "TOUCH" } };
        const std::pair<float, float> filterPlaces[] { { 66, 56 }, { 126, 64 }, { 187, 58 }, { 244, 54 }, { 297, 52 } };   // (middle, width)
        for (int i = 0; i < 5; ++i) knob (filterKnobs[i].first, filterKnobs[i].second, filterPlaces[i].first, 630, 16, filterPlaces[i].second);
        envelope = std::make_unique<EnvelopeView> (link ("Filter/Attack"), link ("Filter/Decay"), link ("Filter/Sustain"), link ("Filter/Release"),
                                                   link ("Filter/Cutoff"), link ("Filter/Open"), link ("Filter/Touch"));
        root.addAndMakeVisible (*envelope);
        envelope->setBounds ({ 336, 602, 142, 94 });
        knob ("Filter/Attack", "A", 507, 630, 16, 49);
        knob ("Filter/Decay", "D", 556, 630, 16, 49);
        knob ("Filter/Sustain", "S", 605, 630, 16, 49);
        knob ("Filter/Release", "R", 654, 630, 16, 49);

        modules.push_back ({ "LFO", { 691, 570, 241, 136 } });
        lfoShape = choice ("LFO/Shape", { { 699, 600, 23, 20 }, { 724, 600, 23, 20 }, { 749, 600, 23, 20 }, { 774, 600, 23, 20 } }, 0);
        { const auto& k = lfoShape->keys[0]; roundIcon (lfoShape->curve0, true, { k.x + 4.5f, k.y + 5.5f, 14, 9 }, 1.6f); }
        lfoShape->face = [s = lfoShape.get()] (ui::Graphics& g, int i, const Rect& r, bool on)
        {
            const auto c = on ? Color::black() : colour::cream;
            const Rect at { r.x + 5, r.y + 5, 13, 10 };
            if (i == 0) { g.setColour (c); g.fillPath (s->curve0); }
            else if (i == 1) polyline (g, at, { { 0, 0.5f }, { 0, 0 }, { 1, 1 }, { 1, 0.5f } }, c, 1.6f);
            else if (i == 2) polyline (g, at, { { 0, 0.5f }, { 0, 1 }, { 1, 0 }, { 1, 0.5f } }, c, 1.6f);
            else polyline (g, at, { { 0, 1 }, { 0, 0 }, { 0.5f, 0 }, { 0.5f, 1 }, { 1, 1 } }, c, 1.6f);
        };
        knob ("LFO/Rate", "RATE", 735, 647, 14, 72);
        knob ("LFO/Delay", "DELAY", 812, 647, 14, 72);
        knob ("LFO/Amount", "AMOUNT", 889, 647, 14, 72);

        modules.push_back ({ "OUTPUT", { 940, 570, 218, 136 } });
        knob ("Output/Mix", "MIX", 1045, 621, 14, 58);
        knob ("Output/Output", "OUTPUT", 1116, 621, 14, 58);
        inMeter.showScale = outMeter.showScale = false;
        inMeter.caption = "IN"; outMeter.caption = "OUT";
        root.addAndMakeVisible (inMeter);
        root.addAndMakeVisible (outMeter);
        inMeter.setBounds ({ 950, 602, 20, 94 });
        outMeter.setBounds ({ 974, 602, 20, 94 });
        root.addAndMakeVisible (meterArea);
        meterArea.setBounds ({ 947, 602, 50, 94 });
        root.addAndMakeVisible (match);
        match.setBounds ({ 1066, 681, 84, 19 });
        match.text = "MATCH";
        match.onClick = [this] { pressMatch(); };

        root.addAndMakeVisible (helpKey);
        helpKey.setBounds ({ 982, 14, 48, 20 });
        helpKey.text = "HELP";
        helpKey.size = 9.0f;
        helpKey.onClick = [this] { pressHelp(); };
        root.addAndMakeVisible (guideButton);   // the "?" at the header's right end: opens the guide
        guideButton.setBounds ({ 1138, 14, 18, 18 });
        root.addAndMakeVisible (creditsMark);   // over NY | DeepMorph
        creditsMark.setBounds ({ 32, 4, 242, 40 });
        creditsMark.onClick = [this] { credits.open(); };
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
        addHelp ("Filter envelope", *envelope);
        addHelp ("Meters", meterArea);
        for (size_t i = 0; i < 2; ++i) { addHelp (i == 0 ? "Voice 1 on" : "Voice 2 on", *onKeys[i]); addHelp (i == 0 ? "Voice 1 level" : "Voice 2 level", *voiceMeters[i]); }
        addHelp ("Match", match);
        addHelp ("Help", helpKey);
        root.addChildComponent (balloon);

        setBounds ({ 0, 0, width, height });
        root.setBounds ({ 0, 0, width, height });
    }

    // which voices are heard: BALANCE says it
    static bool heardAt (float balance, int which) { return which == 0 ? balance < 99.5f : balance >= 0.5f; }
    bool voiceOn (int which) { return heardAt (link ("Shapes/Balance").plain(), which); }
    // Its on key. Off -> on: BALANCE goes where it last let both be heard. On -> off: all the way to the other (one of them is always heard)
    void pressVoice (int which)
    {
        auto b = link ("Shapes/Balance");
        b.setPlainOnce (! voiceOn (which) ? bothAt : which == 0 ? 100.0f : 0.0f);
        refresh (0.0f);
    }

    // a voice's plate, from x on: SHAPE with WIDTH (and PHASE), under it EVERY 2ND CYCLE; its level at the right, its on key in the title.
    // A voice that isn't heard fades, and the mouse does nothing there: only its on key and BALANCE bring it back
    static constexpr float voiceY = 282, voiceW = 446;
    void layoutVoice (int which, float x, const std::string& shapeGroup, const std::string& secondGroup)
    {
        constexpr float y = voiceY, r = 17, knob1 = 296, knob2 = 374;
        modules.push_back ({ which == 0 ? "VOICE 1" : "VOICE 2", { x, y, voiceW, 208 } });
        const Color ink = which == 0 ? colour::amber : colour::blue;
        auto on = [b = link ("Shapes/Balance"), which] { return heardAt (b.plain(), which); };

        auto& key = onKeys[(size_t) which] = std::make_unique<OnKey> (ink);
        root.addAndMakeVisible (*key);
        key->setBounds ({ x + voiceW - 76, y + 3, 70, 18 });
        key->on = on;
        key->onClick = [this, which] { pressVoice (which); };
        auto& level = voiceMeters[(size_t) which] = std::make_unique<VoiceMeter> (ink);
        root.addAndMakeVisible (*level);
        level->setBounds ({ x + 424, y + 30, 10, 166 });

        std::vector<Rect> at;
        for (int i = 0; i < 5; ++i) at.push_back ({ x + 12 + 48 * (float) i, y + 44, 43, 32 });
        auto& keys = shapes[(size_t) which] = choice (shapeGroup + "Shape", at, 16);
        keys->usable = on;
        auto iconAt = [] (const Rect& k) { return Rect { k.x + 10, k.y + 8, 23, 16 }; };
        for (int i = 0; i < 2; ++i) roundIcon (i == 0 ? keys->curve0 : keys->curve1, i == 1, iconAt (keys->keys[(size_t) i]), 1.7f);
        keys->face = [s = keys.get(), iconAt] (ui::Graphics& g, int i, const Rect& k, bool lit)
        {
            static const char* names[] = { "VOICE", "SINE", "TRI", "SAW", "PULSE" };
            const Color c = lit ? Color::black() : colour::cream;
            g.setColour (c);
            if (i < 2) g.fillPath (i == 0 ? s->curve0 : s->curve1);
            else shapeIcon (g, i, iconAt (k), c);
            g.setColour (lit ? colour::amber : colour::dimCream);
            g.setFont (uiFont (8.5f, true));
            g.drawText (names[i], { k.x - 2, k.bottom() + 3, k.w + 4, 12 }, ui::Justification::Centred);
        };
        knob (shapeGroup + "Width", "WIDTH", x + knob1, y + 54, r, 76).usable = [on, s = keys.get()] { return on() && s->chosen() != fx::cycleshaper::voice; };   // (as BLEND with KEEP)
        if (which == 1) knob (shapeGroup + "Phase", "PHASE", x + knob2, y + 54, r, 76).usable = on;

        auto& every = everySecond[(size_t) which] = choice (secondGroup + "Octave", { { x + 12, y + 137, 115, 32 }, { x + 132, y + 137, 115, 32 } }, 0);
        every->usable = on;
        // on the keys, what SHAPE and BLEND make: no matter what is played
        every->renew = [this, which, k = every.get(), shape = link (shapeGroup + "Shape"), blend = link (secondGroup + "Blend"), drawnShape = -1, drawnBlend = -1.0f]() mutable
        {
            const int s = (int) std::lround (shape.plain());
            const float b = blend.plain();
            if (s == drawnShape && b == drawnBlend) return false;
            drawnShape = s; drawnBlend = b;
            auto place = [k] (int i) { const auto& q = k->keys[(size_t) i]; return Rect { q.x + 8, q.y + 9, 26, 14 }; };
            ResultShape kept (s, 0);
            kept.keep = true;
            auto& shown = keyShown[(size_t) which];
            resultIcon (k->curve0, kept, place (0), shown);
            resultIcon (k->curve1, ResultShape (s, b), place (1), shown);
            return true;
        };
        every->renew();
        every->face = [k = every.get()] (ui::Graphics& g, int i, const Rect& q, bool lit)
        {
            g.setColour (lit ? Color::black() : colour::cream);
            g.fillPath (i == 0 ? k->curve0 : k->curve1);
            g.setFont (uiFont (9.0f, true));
            g.drawText (i == 0 ? "KEEP" : "OCTAVE DOWN", { q.x + 40, q.y, q.w - 40, q.h }, ui::Justification::Left);
        };
        // (the owner, 2026-12-23: these two do nothing with KEEP, so there they are disabled)
        auto octaveIsDown = [on, k = every.get()] { return on() && k->chosen() == fx::cycleshaper::octaveDown; };
        knob (secondGroup + "Blend", "BLEND", x + knob1, y + 142, r, 76).usable = octaveIsDown;
        knob (secondGroup + "How much", "HOW MUCH", x + knob2, y + 142, r, 76).usable = octaveIsDown;
    }
    // how loud each voice was since the last tick, as BALANCE lets it through (the taps are before it)
    void readVoices (Live& now)
    {
        const auto written = plugin.shape1.written();
        const int fresh = written >= voicesRead ? (int) std::min<std::uint64_t> (written - voicesRead, (std::uint64_t) DeepMorphPlugin::tapSize / 4) : 0;
        voicesRead = written;
        const float b = plugin.settings().balance / 100, all = std::sqrt ((1 - b) * (1 - b) + b * b);
        for (int i = 0; i < 2 && fresh > 0; ++i)
        {
            tapped.assign ((size_t) fresh, 0.0f);
            const int got = (i == 0 ? plugin.shape1 : plugin.shape2).readLatest (tapped.data(), fresh);
            float top = 0;
            for (int k = 0; k < got; ++k) top = std::max (top, std::abs (tapped[(size_t) k]));
            now.voicePeak[(size_t) i] = heardAt (100 * b, i) ? top * (i == 0 ? 1 - b : b) / all : 0;
        }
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
        bothAt = 50;                      // (where the last preset had it says nothing here)
        plugin.choosePreset (p.settings, { false, p.name });
        refresh (0.0f);
    }
    void chooseUser (const std::string& name)
    {
        const auto values = UserPresets::load (userPresets().fileFor (name));
        if (values.empty()) { listUserPresets(); browser->rebuild(); return; }   // (gone since it was listed)
        userLoaded = name;
        userSettings = DeepMorphPlugin::settingsOf (values);
        bothAt = 50;                      // (where the last preset had it says nothing here)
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
        trace (plugin.shape1, from, p.one);
        trace (plugin.shape2, from, p.two);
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
        now.filterShape = plugin.shaper().shownEnvelope();
        now.filterStage = plugin.shaper().shownStage();
        now.lfo = plugin.shaper().shownLfo();
        now.filterStageTime = plugin.shaper().shownStageTime();
        if (seconds > 0)   // (reading these clears them)
        {
            now.inPeak = plugin.takeInputPeak();
            now.outPeak = plugin.takeOutputPeak();
            readVoices (now);
            now.opened = plugin.shaper().takeOpened();
        }
        return now;
    }

    // ---------------------------------------------------------------- the timer
    void refresh (float seconds)
    {
        for (auto& [path, c] : controlFor) c->sync();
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
        const bool one = heardAt (s.balance, 0), two = heardAt (s.balance, 1);
        if (one && two) bothAt = s.balance;
        for (auto& k : onKeys) k->sync();
        if (captioned != std::array<bool, 2> { one, two }) { captioned = { one, two }; root.repaint(); }
        const bool removed = ! two && s.every == fx::cycleshaper::octaveDown && s.stretch < 0.5f && s.howMuch > 99.5f;
        if (removed != cycles.removed || one != cycles.showOne || two != cycles.showTwo) { cycles.removed = removed; cycles.showOne = one; cycles.showTwo = two; cycles.repaint(); }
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

        for (auto* k : swung) k->sync();     // (the LFO, round the knobs it moves)

        // the filter's envelope: like THE CYCLES it stands still while nothing plays
        if (moved && seconds > 0) envelope->push (live.opened);
        envelope->show (live.opened, live.filterStage, live.filterStageTime, live.filterShape);

        // the meters
        if (seconds > 0)
        {
            inPeak.update (live.inPeak, seconds);
            outPeak.update (live.outPeak, seconds);
            for (size_t i = 0; i < 2; ++i) voicePeaks[i].update (live.voicePeak[i], seconds);
        }
        for (size_t i = 0; i < 2; ++i) voiceMeters[i]->show ((i == 0 ? one : two) ? voicePeaks[i].levelDb() : -120.0f);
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
        g.drawText ("LATENCY 0.0 ms", { 1028, 16, 100, 14 }, ui::Justification::Right);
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
        g.setColour (colour::moduleEdge);
        g.fillRect ({ 327, 602, 1, 96 });
        caption (g, "LISTEN FOR", 94, 85, 9, colour::dimCream);
        caption (g, "CYCLE", 94, 217, 9, colour::dimCream);
        caption (g, cycleText, 94, 229, 16, colour::amber);
        caption (g, cycleNote, 94, 250, 9, colour::cream);
        for (int i = 0; i < 2; ++i)
        {
            const float x = i == 0 ? 44.0f : 498.0f;
            g.setColour (colour::dimCream.withAlpha (captioned[(size_t) i] ? 1.0f : 0.32f));
            g.setFont (uiFont (9.0f, true));
            g.drawText ("SHAPE", { x, voiceY + 28, 200, 12 }, ui::Justification::Left);
            g.drawText ("EVERY 2ND CYCLE", { x, voiceY + 121, 200, 12 }, ui::Justification::Left);
        }
        caption (g, loudness, 1032, 685, 10, colour::cream);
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
std::vector<float> DeepMorphEditor::keyPicture() const { auto keys = ensurePage().keyShown[0]; for (float v : ensurePage().keyShown[1]) keys.push_back (v); return keys; }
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
std::vector<std::string> DeepMorphEditor::creditsProblems()
{
    auto& p = ensurePage();
    std::vector<std::string> wrong;
    for (float x : { 40.0f, 100.0f, 268.0f })   // (on NY, and at both ends of the name)
        for (const auto& w : ny::creditsCardProblems (p, p.credits, { x, 24 }, "DeepMorph", DEEPMORPH_VERSION_STRING)) wrong.push_back (w);
    return wrong;
}
void DeepMorphEditor::showCredits (bool show) { if (show) ensurePage().credits.open(); else ensurePage().credits.close(); }
std::string DeepMorphEditor::creditsShown() const { return ensurePage().credits.shownText(); }
std::string DeepMorphEditor::balloonTitle() const { return ensurePage().balloon.isVisible() ? ensurePage().balloon.text.title : ""; }
bool DeepMorphEditor::balloonFits() const { return ensurePage().balloon.fits; }
bool DeepMorphEditor::showsParameter (const std::string& path) const { return ensurePage().controlFor.count (path) > 0; }

void DeepMorphEditor::clickAt (float x, float y)   // (a control's own mouseDown, where it lies on the panel)
{
    auto& p = ensurePage();
    for (auto* c : { p.listenFor.get(), p.shapes[0].get(), p.shapes[1].get(), p.everySecond[0].get(), p.everySecond[1].get(), p.lfoShape.get() })
        if (const auto b = c->getBounds(); b.contains (Point { x, y }))
        {
            ui::MouseEvent e;
            e.position = { x - b.x, y - b.y };
            c->mouseDown (e);
        }
}
std::array<float, 3> DeepMorphEditor::lfoReach (int which) const { return ensurePage().swung[(size_t) which]->reached; }
void DeepMorphEditor::pressLfoSwitch (int which) { ensurePage().lfoMoves[(size_t) which]->mouseDown ({}); }
void DeepMorphEditor::doubleClickBalance()   // (as the window sends it: press, release, press, double-click, release)
{
    auto& f = *ensurePage().balance;
    ui::MouseEvent e;
    e.position = { Fader::left + f.link.norm() * (Fader::right - Fader::left), Fader::y };
    f.mouseDown (e); f.mouseUp (e); f.mouseDown (e); f.mouseDoubleClick (e); f.mouseUp (e);
}
void DeepMorphEditor::pressVoice (int which) { ensurePage().onKeys[(size_t) which]->mouseDown ({}); }
float DeepMorphEditor::voiceLevel (int which) const { return ensurePage().voiceMeters[(size_t) which]->level; }
bool DeepMorphEditor::keysEnabled (int which) const { auto& p = ensurePage(); return p.shapes[(size_t) which]->enabled() && p.everySecond[(size_t) which]->enabled(); }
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
