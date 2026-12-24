#include "OxEditor.h"
#include "OxPlugin.h"
#include "UserPresets.h"
#include "HostKeys.h"

#include <EffectsCore/EffectsCore.h>
#include <MeterViews/DynamicsGraph.h>
#include <MeterViews/EqGraph.h>
#include <MeterViews/Meters.h>
#include <MeterViews/SmallViews.h>
#include <GuideButton/GuideButton.h>
#include <CreditsCard/CreditsCard.h>
#include <CreditsCard/Testing.h>
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>
#include <ResEmbed/ResEmbed.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <optional>
#include <tuple>

namespace ox::plugin
{
namespace ui = eacp::UI;
namespace gw = eacp::GPUWidgets;
namespace mv = meterviews;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look (Mug's)
constexpr float kW = 62, kH = 88;                      // a knob's cell
constexpr float titleH = 24, pad = 8, gap = 8, cheekW = 22, margin = 10, headerH = 48;
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // 7 to 5 o'clock
constexpr float twoPi = 6.28318531f;

// where a deleted user preset goes (0.11.0: Windows too)
#if defined (_WIN32)
constexpr const char* trashName = "Recycle Bin";
#else
constexpr const char* trashName = "Trash";
#endif

// a file's name as UTF-8 text (0.11.0: on Windows a plain string() would use the ANSI code page)
std::string utf8Name (const std::filesystem::path& p) { const auto u = p.stem().u8string(); return std::string (u.begin(), u.end()); }

namespace colour
{
    // 0.13.0 (the owner's picture of a hardware-styled Ox): raised plates with light title strips, amber lit buttons, cream-grey unlit ones, olive displays (Ox's own drawing; same controls)
    // 0.16.0: the chassis and the plates are a picture (metalPicture); these are for what opens over it, and thin lines
    const Color panel = Color::fromARGB (0xff1b1d1f);
    const Color module = Color::fromARGB (0xff2a2c2e);
    const Color moduleEdge = Color::fromARGB (0xff55585a);
    const Color stripInk = Color::fromARGB (0xff27231d);
    const Color amberLight = Color::fromARGB (0xfff8c36c), amberDark = Color::fromARGB (0xffcf7f22);
    const Color beigeTop = Color::fromARGB (0xffe3dfd4), beigeBottom = Color::fromARGB (0xffa8a294);
    const Color inkTop = Color::fromARGB (0xff2c2a27), inkBottom = Color::fromARGB (0xff121110);
    const Color cream = Color::fromARGB (0xffece5d3);
    const Color dimCream = Color::fromARGB (0xff9d968a);
    const Color amber = Color::fromARGB (0xfff2a33a);
    const Color ink = Color::fromARGB (0xff0e0e0d);
    const Color led = Color::fromARGB (0xff7fd36b);
    const Color hot = Color::fromARGB (0xffff5a2a);   // Quick: the controls a fader is moving (Mug's pressure red)
    const Color unsure = Color::fromARGB (0xffe0402f);   // (0.15.0) auto polarity wasn't sure: the ring round its key
}

ui::Font uiFont (float size, bool bold = false)
{
    ui::Font f;
    f.family = ui::defaultUIFontFamily();
    f.pointSize = size;
    f.style = bold ? ui::FontStyle::Bold : ui::FontStyle::Regular;
    return f;
}

// NY's mark (upright bold Georgia, as Chop's and Mug Synth's)
ui::Font nyFont (float size)
{
    ui::Font f;
    f.family = "Georgia";
    f.pointSize = size;
    f.style = ui::FontStyle::Bold;
    return f;
}

ui::Font serifFont (float size)
{
    ui::Font f;
    f.family = "Georgia";
    f.pointSize = size;
    f.style = ui::FontStyle::BoldItalic;
    return f;
}

// the fills of the hardware look (0.13.0): a lit (amber) key, an unlit (cream-grey) key, a dark well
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
    g.setColour (Color::fromARGB (0xff15130f)); g.drawRoundedRect (r, radius, 1);
}
void fillInk (ui::Graphics& g, const Rect& r, float radius)
{
    vGradient (g, r, colour::inkBottom, colour::inkTop); g.fillRoundedRect (r, radius); g.clearGradient();
    g.setColour (Color::fromARGB (0xff070706)); g.drawRoundedRect (r, radius, 1);
}
// a slotted screw head
void drawScrew (ui::Graphics& g, Point c)
{
    const Rect head { c.x - 4.5f, c.y - 4.5f, 9, 9 };
    g.setColour (Color::black (0.5f));
    g.fillRoundedRect ({ head.x - 0.5f, head.y + 0.5f, head.w + 1, head.h + 1 }, 5);
    g.setGradient (ui::Gradient::linear ({ head.x, head.y }, Color::fromARGB (0xffcfcfcc), { head.right(), head.bottom() }, Color::fromARGB (0xff55534f)));
    g.fillRoundedRect (head, 4.5f);
    g.clearGradient();
    g.setColour (Color::fromARGB (0xff2a2826));
    g.drawLine ({ c.x - 3.0f, c.y + 1.6f }, { c.x + 3.0f, c.y - 1.6f }, 1.4f);
}

Rect centred (Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }
Point onCircle (Point c, float angle, float radius) { return { c.x + std::sin (angle) * radius, c.y - std::cos (angle) * radius }; }
void fillCircle (ui::Graphics& g, const Rect& r) { g.fillRoundedRect (r, std::min (r.w, r.h) * 0.5f); }

float toDb (float gain) { return gain > 1.0e-6f ? 20.0f * std::log10 (gain) : -120.0f; }

// ------------------------------------------------------------------------------------------------ parameter link
// One parameter as a control sees it: its value, and edits with the host's gestures (automation records them)
// (Quick mode: a parameter Quick sets shows Quick's value and is locked while it is on)
struct Link
{
    OxPlugin* plugin = nullptr;
    MakeASound::Parameter* param = nullptr;
    int quickSlot = -1;

    bool locked() const { return quickSlot >= 0 && plugin->quickActive(); }
    float plain() const { return plugin->effectiveValue (*param, quickSlot); }
    float norm() const { return locked() ? param->toNormalized (plain()) : param->getNormalized(); }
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
    void setPlain (float v) { set (param->toNormalized (v)); }
    void setOnce (float normalized) { begin(); set (normalized); end(); }
};

// A control: repaints itself when its parameter moved (the timer asks)
struct Synced : ui::Component
{
    virtual void sync() {}
};

// ------------------------------------------------------------------------------------------------ knob
class Knob final : public Synced
{
public:
    Knob (Link l, std::string labelText) : link (l), label (std::move (labelText)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string label;

    void sync() override
    {
        const float n = link.norm();
        const bool l = link.locked();
        if (n != shown || l != wasLocked) { shown = n; wasLocked = l; repaint(); }
    }

    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        wasLocked = link.locked();
        const Point c { kW * 0.5f, 30.0f };
        const float radius = 17.0f;
        const int steps = link.steps();
        // the scale: ticks around the knob (one per choice for a stepped knob)
        g.setColour (colour::cream.withAlpha (0.7f));
        const int ticks = steps > 0 && steps < 12 ? steps + 1 : 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / (float) (ticks - 1);
            g.drawLine (onCircle (c, a, radius + 2.0f), onCircle (c, a, radius + 5.0f), 1.0f);
        }
        // skirt: black knurled ring; cap: brushed silver
        const Rect knob = centred (c, radius * 2, radius * 2);
        g.setColour (Color::black (0.6f));
        fillCircle (g, { knob.x - 1, knob.y + 1, knob.w + 2, knob.h + 2 });
        g.setGradient (ui::Gradient::linear ({ knob.x, knob.y }, Color::fromARGB (0xff3a3a3a), { knob.right(), knob.bottom() }, Color::fromARGB (0xff070707)));
        fillCircle (g, knob);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff4a4a4a));
        for (int i = 0; i < 24; ++i)
        {
            const float a = twoPi * (float) i / 24.0f;
            g.drawLine (onCircle (c, a, radius * 0.86f), onCircle (c, a, radius * 0.99f), 0.8f);
        }
        const Rect cap = centred (c, radius * 1.28f, radius * 1.28f);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe6e6e6), { cap.right(), cap.bottom() }, Color::fromARGB (0xff7e7e7e)));
        fillCircle (g, cap);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff2a2a2a));
        g.drawRoundedRect (cap, cap.w * 0.5f, 0.8f);
        const float angle = startAngle + pos * (endAngle - startAngle);
        g.setColour (Color::white());
        g.drawLine (onCircle (c, angle, radius * 0.62f), onCircle (c, angle, radius * 0.97f), 2.4f);
        // label and value
        g.setColour (colour::cream);
        g.setFont (uiFont (8.5f, true));
        g.drawText (label, { -4, 54, kW + 8, 12 }, ui::Justification::Centred);
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (8.5f));
        std::string value = link.text();
        if (g.measureText (value) > kW + 8)
            if (const auto cut = value.find (" ("); cut != std::string::npos) value = value.substr (0, cut);
        g.drawText (value, { -6, 69, kW + 12, 14 }, ui::Justification::Centred);
    }

    void mouseDown (const ui::MouseEvent& e) override
    {
        if (link.locked()) return;
        dragStart = link.norm(); downPos = e.position; dragging = true; link.begin(); repaint();
    }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging) return;
        // up / right turns it up: 200 px for the whole travel, Shift 4x finer
        const float span = e.modifiers.shift ? 800.0f : 200.0f;
        const float moved = (e.position.x - downPos.x) - (e.position.y - downPos.y);
        float v = dragStart + moved / span;
        if (const int s = link.steps(); s > 0 && s < 12) v = std::round (v * (float) s) / (float) s;
        link.set (v);
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { if (! link.locked()) { link.setOnce (link.defaultNorm()); sync(); } }
    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        if (link.locked()) return true;
        const int s = link.steps();
        const float step = s > 0 && s < 100 ? 1.0f / (float) s : 0.01f;
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? step : -step));
        sync();
        return true;
    }

private:
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    bool dragging = false, wasLocked = false;
};

// ------------------------------------------------------------------------------------------------ switch
// A pill that shows the setting's value and steps to the next on a click (On / Off lights it); a caption above
class Toggle final : public Synced
{
public:
    Toggle (Link l, std::string captionText) : link (l), caption (std::move (captionText)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string caption;
    std::string onText;   // a switch (On / Off) shows this, lit when on (else its value)
    std::string offText;  // ... and this when off, if given
    bool big = false;     // a larger label (Quick's ON)
    bool neverLit = false; // an outline either way (the header's SHOW / HIDE)
    std::function<std::string()> note;   // a small line under the pill (0.14.0: the limiter's MODE, the latency)

    void sync() override
    {
        const float v = link.plain();
        if (v != shown) { shown = v; repaint(); }
    }
    bool isSwitch() const { return link.steps() == 1 && ! onText.empty(); }

    void paint (ui::Graphics& g) override
    {
        shown = link.plain();
        const auto b = getLocalBounds();
        float top = 0;
        if (! caption.empty())
        {
            g.setColour (colour::cream);
            g.setFont (uiFont (9.0f, true));
            if (g.measureText (caption) > b.w) g.setFont (uiFont (8.0f, true));   // ("AUTO GAIN" over a narrow pill)
            if (g.measureText (caption) > b.w) g.setFont (uiFont (7.5f, true));
            g.drawText (caption, { -4, 0, b.w + 8, 12 }, ui::Justification::Centred);
            top = 12;
        }
        const Rect pill { 1, top, b.w - 2, std::min (20.0f, b.h - top) };
        const bool lit = isSwitch() && shown >= 0.5f && ! neverLit;
        // lit: an amber key; a switch that is off: a dark key; a choice (its value shown) or a plain button: cream-grey
        const bool dark = isSwitch() && ! lit && ! neverLit;
        if (lit) fillAmber (g, pill, 4); else if (dark) fillInk (g, pill, 4); else fillBeige (g, pill, 4);
        // (0.16.6, the owner's rule: nothing at zero or off may look disabled) an off switch is a dark key in full-bright
        // letters saying OFF, not dim letters still saying ON
        g.setColour (lit ? Color::black() : dark ? colour::cream : colour::stripInk);
        // the value as it fits: whole, else without its note in brackets ("Clean (feed-forward)" -> "Clean"), else smaller
        std::string text = isSwitch() ? (shown < 0.5f ? (! offText.empty() ? offText : onText == "ON" ? std::string ("OFF") : onText) : onText) : link.text();
        g.setFont (uiFont (big ? 11.5f : 9.5f, true));
        if (g.measureText (text) > pill.w - 6)
            if (const auto cut = text.find (" ("); cut != std::string::npos) text = text.substr (0, cut);
        if (g.measureText (text) > pill.w - 6)   // a long word in short ("EQ > Compressor" -> "EQ > Comp")
            if (const auto at = text.find ("Compressor"); at != std::string::npos) text.replace (at, 10, "Comp");
        if (g.measureText (text) > pill.w - 6) g.setFont (uiFont (8.5f, true));
        g.drawText (text, pill, ui::Justification::Centred);
        if (note)
        {
            // (the owner: centred between the pill and what is under it; measured on the drawn letters)
            g.setColour (colour::dimCream);
            g.setFont (uiFont (8.0f, true));
            g.drawText (note(), { -6, pill.bottom(), b.w + 12, 11 }, ui::Justification::Centred);
        }
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.position) || link.locked()) return;
        const int s = std::max (1, link.steps());
        const float next = std::fmod (std::round (link.norm() * (float) s) + 1.0f, (float) s + 1.0f) / (float) s;
        link.setOnce (next);
        sync();
    }

private:
    float shown = -1.0f;
};

// A choice as side-by-side segments, the chosen one lit (0.10.0: the header's LEVEL, Quick's SPEED); a caption on its
// left (captionW > 0) or above it
class Segments final : public Synced
{
public:
    Segments (Link l, std::string captionText, std::vector<std::string> segmentLabels, float captionWidth)
        : link (l), caption (std::move (captionText)), labels (std::move (segmentLabels)), captionW (captionWidth)
    { setInterceptsMouseClicks (true); }
    Link link;
    std::string caption;
    std::vector<std::string> labels;   // one per choice, in the parameter's order
    float captionW = 0;
    float fontSize = 9.5f;
    float noteW = 0;                       // (0.12.0) a live note right of the pill, this wide: OxLite's latency
    std::function<std::string()> note;

    void sync() override
    {
        const int v = chosen();
        if (v != shown) { shown = v; repaint(); }
    }
    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        const auto b = getLocalBounds();
        Rect pill { 1, 1, b.w - 2, b.h - 2 };
        if (! caption.empty())
        {
            g.setColour (colour::cream);
            g.setFont (uiFont (9.0f, true));
            if (captionW > 0) { g.drawText (caption, { 0, 0, captionW, b.h }, ui::Justification::Left); pill = { captionW, 1, b.w - captionW - 1, b.h - 2 }; }
            else { g.drawText (caption, { 0, 0, b.w, 12 }, ui::Justification::Centred); pill = { 1, 13, b.w - 2, b.h - 14 }; }
        }
        if (noteW > 0 && note)
        {
            pill.w -= noteW;
            g.setColour (colour::dimCream);
            g.setFont (uiFont (9.0f, true));
            g.drawText (note(), { pill.x + pill.w, 0, noteW, b.h }, ui::Justification::Right);
        }
        const int n = std::max (1, (int) labels.size());
        const float w = pill.w / (float) n;
        fillInk (g, pill, 4);
        for (int i = 0; i < n; ++i)
        {
            const Rect seg { pill.x + (float) i * w, pill.y, w, pill.h };
            if (i == shown) fillAmber (g, seg, 4);
            g.setColour (i == shown ? Color::black() : colour::cream);   // (0.16.6: the other choices in full-bright letters)
            g.setFont (uiFont (fontSize, true));
            if (g.measureText (labels[(size_t) i]) > w - 4) g.setFont (uiFont (fontSize - 1.0f, true));
            g.drawText (labels[(size_t) i], seg, ui::Justification::Centred);
        }
        g.setColour (colour::moduleEdge);
        for (int i = 1; i < n; ++i) if (i != shown && i != shown + 1) g.fillRect ({ pill.x + (float) i * w, pill.y + 3, 1, pill.h - 6 });
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.position) || link.locked()) return;
        const float left = captionW > 0 ? captionW : 1.0f, w = (getLocalBounds().w - left - 1 - noteW) / (float) std::max<size_t> (1, labels.size());
        const int i = std::clamp ((int) ((e.position.x - left) / w), 0, (int) labels.size() - 1);
        if (e.position.x < left) return;
        link.setOnce ((float) i / (float) std::max (1, link.steps()));
        sync();
    }

private:
    int shown = -1;
    int chosen() const { return (int) std::lround (link.norm() * (float) std::max (1, link.steps())); }
};

// A section's ON light in its title bar
class SectionLight final : public Synced
{
public:
    explicit SectionLight (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;
    void sync() override { const bool on = link.plain() >= 0.5f; if (on != shown) { shown = on; repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = link.plain() >= 0.5f;
        const auto b = getLocalBounds();
        fillInk (g, b, b.h * 0.5f);
        const Rect dot { 4, (b.h - 8) * 0.5f, 8, 8 };
        if (shown) { g.setColour (colour::amber.withAlpha (0.35f)); fillCircle (g, { dot.x - 2, dot.y - 2, dot.w + 4, dot.h + 4 }); }
        g.setColour (shown ? colour::amberLight : Color::fromARGB (0xff4a3b22));
        fillCircle (g, dot);
        g.setColour (colour::cream);   // (0.16.6: OFF as bright as ON)
        g.setFont (uiFont (9.0f, true));
        g.drawText (shown ? "ON" : "OFF", { 14, 0, b.w - 16, b.h }, ui::Justification::Centred);
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.position) && ! link.locked()) { link.setOnce (shown ? 0.0f : 1.0f); sync(); }
    }
private:
    bool shown = false;
};

// ------------------------------------------------------------------------------------------------ Voice's fader
// Quick's long-throw fader: its name above, the value below; drag (Shift finer), the wheel, a double-click for its default
class Fader final : public Synced
{
public:
    Fader (Link l, std::string labelText) : link (l), label (std::move (labelText)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string label;
    std::function<void (bool)> onTouch;   // held (true) or let go (false): the page shows what it moves

    void sync() override { const float n = link.norm(); if (n != shown) { shown = n; repaint(); } }
    Rect slot() const { const auto b = getLocalBounds(); return { b.w * 0.5f - 4, 22, 8, b.h - 22 - 24 }; }

    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        const auto b = getLocalBounds();
        const Rect s = slot();
        g.setColour (colour::cream);
        g.setFont (uiFont (8.5f, true));
        g.drawText (label, { -6, 0, b.w + 12, 12 }, ui::Justification::Centred);
        g.setColour (colour::dimCream);   // a scale on the left: ten steps
        for (int i = 0; i <= 10; ++i)
        {
            const float y = s.bottom() - s.h * (float) i / 10.0f;
            g.drawLine ({ s.x - (i % 5 == 0 ? 11.0f : 7.0f), y }, { s.x - 3, y }, 1.0f);
        }
        g.setColour (Color::black());
        g.fillRoundedRect (s, 4);
        const float y = s.bottom() - s.h * pos;
        g.setColour (colour::amber.withAlpha (0.55f));
        if (s.bottom() - y > 4) g.fillRoundedRect ({ s.x + 2, y, s.w - 4, s.bottom() - y - 2 }, 2);
        const Rect cap { b.w * 0.5f - 14, y - 11, 28, 22 };
        g.setColour (Color::black (0.6f));
        g.fillRoundedRect ({ cap.x - 1, cap.y + 2, cap.w + 2, cap.h + 1 }, 3);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe8e8e6), { cap.x, cap.bottom() }, Color::fromARGB (0xff7c7b78)));
        g.fillRoundedRect (cap, 3);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff3a3936).withAlpha (0.55f));   // ribs
        for (int i = -4; i <= 4; ++i) if (i != 0) g.fillRect ({ cap.x + 3, cap.center().y + (float) i * 2.2f - 0.4f, cap.w - 6, 0.8f });
        g.setColour (Color::fromARGB (0xff1a1917));
        g.fillRect ({ cap.x + 2, cap.center().y - 1, cap.w - 4, 2 });   // the line it reads at
        g.setColour (Color::fromARGB (0xff2a2826));
        g.drawRoundedRect (cap, 3, 1);
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (8.5f));
        g.drawText (link.text(), { -8, b.h - 14, b.w + 16, 14 }, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent& e) override
    {
        dragStart = link.norm(); downY = e.position.y; dragging = true; link.begin(); repaint();
        if (onTouch) onTouch (true);
    }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        const float span = slot().h * (e.modifiers.shift ? 4.0f : 1.0f);
        link.set (dragStart + (downY - e.position.y) / span);
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { dragging = false; link.end(); repaint(); if (onTouch) onTouch (false); }
    void mouseDoubleClick (const ui::MouseEvent&) override { touched(); link.setOnce (link.defaultNorm()); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override { touched(); link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f)); sync(); return true; }

private:
    float shown = -1.0f, dragStart = 0.0f, downY = 0.0f;
    bool dragging = false;
    void touched() { if (onTouch && ! dragging) { onTouch (true); onTouch (false); } }   // (a wheel step: a short glow)
};

// A horizontal slider (OxLite's DRIVE, 0.12.0): caption on the left, a slot with an amber fill, the value on the right.
// Drag (shift: finer), wheel, double-click for the default. onSet: after each change (DRIVE switches Drive on or off).
class HSlider final : public Synced
{
public:
    HSlider (Link l, std::string captionText, float captionWidth, float valueWidth)
        : link (l), caption (std::move (captionText)), captionW (captionWidth), valueW (valueWidth) { setInterceptsMouseClicks (true); }
    Link link;
    std::string caption;
    float captionW, valueW;
    std::function<void()> onSet;
    std::function<bool()> active;   // false: shown at the left as "OFF" (DRIVE while Drive is off); moving it starts at 0

    float pos() const { return active && ! active() ? 0.0f : link.norm(); }
    void sync() override { const float n = pos(); if (n != shown) { shown = n; repaint(); } }
    Rect slot() const { const auto b = getLocalBounds(); return { captionW + 8, b.h * 0.5f - 4, b.w - captionW - valueW - 16, 8 }; }

    void paint (ui::Graphics& g) override
    {
        const float p = shown = pos();
        const auto b = getLocalBounds();
        const Rect s = slot();
        g.setColour (colour::cream);
        g.setFont (uiFont (9.0f, true));
        g.drawText (caption, { 0, 0, captionW, b.h }, ui::Justification::Left);
        g.setColour (Color::black());
        g.fillRoundedRect (s, 4);
        const float x = s.x + s.w * p;
        g.setColour (colour::amber.withAlpha (0.55f));
        if (x - s.x > 4) g.fillRoundedRect ({ s.x + 2, s.y + 2, x - s.x - 2, s.h - 4 }, 2);
        const Rect cap { x - 7, b.h * 0.5f - 9, 14, 18 };
        g.setColour (Color::black (0.6f));
        g.fillRoundedRect ({ cap.x - 1, cap.y + 1, cap.w + 2, cap.h + 2 }, 3);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe8e8e6), { cap.x, cap.bottom() }, Color::fromARGB (0xff7c7b78)));
        g.fillRoundedRect (cap, 3);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff3a3936).withAlpha (0.55f));
        for (int i = -2; i <= 2; ++i) if (i != 0) g.fillRect ({ cap.center().x + (float) i * 2.2f - 0.4f, cap.y + 3, 0.8f, cap.h - 6 });
        g.setColour (Color::fromARGB (0xff1a1917));
        g.fillRect ({ cap.center().x - 1, cap.y + 2, 2, cap.h - 4 });
        g.setColour (Color::fromARGB (0xff2a2826));
        g.drawRoundedRect (cap, 3, 1);
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (9.0f));
        g.drawText (active && ! active() ? std::string ("OFF") : link.text(), { b.w - valueW, 0, valueW, b.h }, ui::Justification::Right);
    }
    void mouseDown (const ui::MouseEvent& e) override { dragStart = pos(); downX = e.position.x; dragging = true; link.begin(); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        link.set (dragStart + (e.position.x - downX) / (slot().w * (e.modifiers.shift ? 4.0f : 1.0f)));
        changed();
    }
    void mouseUp (const ui::MouseEvent&) override { dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (active ? 0.0f : link.defaultNorm()); changed(); }   // (DRIVE: off)
    bool mouseWheelMove (const ui::MouseEvent& e) override { link.setOnce (pos() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f)); changed(); return true; }

private:
    float shown = -1.0f, dragStart = 0.0f, downX = 0.0f;
    bool dragging = false;
    void changed() { sync(); if (onSet) onSet(); }
};

// ------------------------------------------------------------------------------------------------ Quick's mode buttons
// One of Quick's modes: a small icon over its name, lit when it is the mode (a click chooses it). Four side by side
// in two rows; the icons are drawn here (simple shapes, Ox's own)
class ModeButton final : public Synced
{
public:
    enum class Icon { voice, guitar, bass, drums, mix };
    ModeButton (Link l, int choiceIndex, std::string labelText, Icon iconKind)
        : link (l), choice (choiceIndex), label (std::move (labelText)), icon (iconKind) { setInterceptsMouseClicks (true); }
    Link link;
    int choice;
    std::string label;
    Icon icon;

    bool chosen() const { return (int) std::lround (link.plain()) == choice; }
    void sync() override { const bool c = chosen(); if (c != shown) { shown = c; repaint(); } }

    void resized() override
    {
        const float cx = getLocalBounds().w * 0.5f;
        gw::Path fill, detail, lines;
        fill.setFlatness (0.01f); detail.setFlatness (0.01f); lines.setFlatness (0.01f);
        bool detailIsStroke = false;
        switch (icon)
        {
            case Icon::voice:   // a microphone: capsule, holder, stand
                fill.addRoundedRect ({ cx - 3.2f, 2, 6.4f, 10 }, 3.2f);
                lines.moveTo ({ cx - 5.5f, 8 }); lines.quadTo (cx - 5.5f, 14.5f, cx, 14.5f); lines.quadTo (cx + 5.5f, 14.5f, cx + 5.5f, 8);
                lines.moveTo ({ cx, 14.5f }); lines.lineTo ({ cx, 18 });
                lines.moveTo ({ cx - 3.5f, 18 }); lines.lineTo ({ cx + 3.5f, 18 });
                break;
            case Icon::guitar:  // an acoustic guitar: two bouts, a sound hole, a short neck
                fill.addRoundedRect ({ cx - 1.8f, 1, 3.6f, 3 }, 0.8f);
                fill.addRect ({ cx - 0.9f, 3.5f, 1.8f, 5 });
                fill.addEllipse ({ cx - 3.6f, 7, 7.2f, 7.2f });
                fill.addEllipse ({ cx - 4.8f, 10.2f, 9.6f, 8.8f });
                detail.addEllipse ({ cx - 1.5f, 11.2f, 3, 3 });
                break;
            case Icon::bass:    // a bass guitar: a long neck, a small solid body with a pickup
                fill.addRoundedRect ({ cx - 1.8f, 0.5f, 3.6f, 3 }, 0.8f);
                fill.addRect ({ cx - 0.9f, 3, 1.8f, 9.5f });
                fill.addRoundedRect ({ cx - 4.2f, 11.5f, 8.4f, 7.5f }, 3.5f);
                fill.addEllipse ({ cx - 5.2f, 9.8f, 4, 5 });
                detail.addRoundedRect ({ cx - 2.6f, 14.2f, 5.2f, 1.5f }, 0.7f);
                break;
            case Icon::drums:   // a drum and two sticks
                fill.addEllipse ({ cx - 6.5f, 8, 13, 5 });
                fill.addRect ({ cx - 6.5f, 10.5f, 13, 6 });
                fill.addEllipse ({ cx - 6.5f, 14, 13, 5 });
                detail.addEllipse ({ cx - 6.5f, 8, 13, 5 });
                detailIsStroke = true;
                lines.moveTo ({ cx - 6.5f, 1.5f }); lines.lineTo ({ cx - 1, 9 });
                lines.moveTo ({ cx + 6.5f, 1.5f }); lines.lineTo ({ cx + 1, 9 });
                break;
            case Icon::mix:     // a mixer: three fader slots, their caps at different heights
                for (int i = 0; i < 3; ++i)
                {
                    const float x = cx - 5.5f + 5.5f * (float) i, capY = i == 0 ? 10.5f : i == 1 ? 4.5f : 8.0f;
                    lines.moveTo ({ x, 1.5f }); lines.lineTo ({ x, 18 });
                    fill.addRoundedRect ({ x - 2.4f, capY, 4.8f, 3.2f }, 0.8f);
                }
                break;
        }
        const gw::StrokeStyle stroke { .width = 1.4f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round };
        fillShape.setPath (fill);
        if (detailIsStroke) detailShape.setStroke (detail, { .width = 1.0f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
        else detailShape.setPath (detail);
        lineShape.setStroke (lines, stroke);
    }

    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        const auto b = getLocalBounds();
        // chosen: an amber key; the others cream-grey keys with dark icons
        const Color back = shown ? Color::fromARGB (0xffe9a23f) : Color::fromARGB (0xffc9c3b5), front = shown ? Color::black() : colour::stripInk;
        if (shown) fillAmber (g, b, 4); else fillBeige (g, b, 4);
        g.saveState();
        g.translate (0, 3);
        g.setColour (front);
        g.fillPath (fillShape);
        g.fillPath (lineShape);
        g.setColour (back);
        g.fillPath (detailShape);
        g.restoreState();
        g.setColour (front);
        g.setFont (uiFont (8.0f, true));
        g.drawText (label, { 0, b.h - 13, b.w, 11 }, ui::Justification::Centred);
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.position) && ! chosen()) { link.setOnce (link.param->toNormalized ((float) choice)); sync(); }
    }

private:
    bool shown = false;
    ui::PathShape fillShape { *this }, detailShape { *this }, lineShape { *this };
};

// A plain button (a pill; dim when it can't be used)
class Button final : public ui::Component
{
public:
    std::string text;
    std::function<void()> onClick;
    std::function<bool()> usable = [] { return true; };
    Button() { setInterceptsMouseClicks (true); }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const bool ok = usable();
        fillInk (g, b, 4);
        g.setColour (ok ? colour::cream : colour::dimCream.withAlpha (0.5f));
        g.setFont (uiFont (9.0f, true));
        g.drawText (text, b, ui::Justification::Centred);
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.position) && usable() && onClick) onClick();
    }
};

// (0.15.0, the owner: layout 1 of five, no menu) The polarity key. Mono: one Ø key. Stereo: two halves, Ø L | Ø R;
// a lit half flips its side, both lit flip the whole track (onHalf does the click: Page::flipHalf). The live sides
// check makes the half whose click fixes it glow (glow: 1 L, 2 R). A red ring: auto polarity wasn't sure about this
// track. The component is `pad` larger than the key all round, for the glow and the ring.
class PolarityKey final : public Synced
{
public:
    static constexpr float pad = 6;
    PolarityKey (Link invertLink, Link sideLink) : invert (invertLink), side (sideLink) { setInterceptsMouseClicks (true); }
    Link invert, side;
    std::function<bool()> stereo = [] { return false; };
    std::function<bool()> unsure = [] { return false; };
    std::function<int()> glow = [] { return 0; };
    std::function<void()> onManual;
    std::function<void (int)> onHalf;

    void sync() override
    {
        const int now = (invert.plain() >= 0.5f ? 1 : 0) | (int) side.plain() << 1 | (stereo() ? 8 : 0) | (unsure() ? 16 : 0)
                        | glow() << 5;
        if (now != shown) { shown = now; repaint(); }
    }
    Rect key() const { const auto b = getLocalBounds(); return { pad, pad, b.w - 2 * pad, std::min (20.0f, b.h - 2 * pad) }; }
    Rect half (int h) const { const auto k = key(); const float w = (k.w - 1) * 0.5f; return { h == 1 ? k.x : k.x + w + 1, k.y, w, k.h }; }
    static void drawGlow (ui::Graphics& g, Rect r)
    {
        for (int i = 4; i >= 1; --i)
        {
            const float d = 1.4f * (float) i;
            g.setColour (colour::amberLight.withAlpha (0.09f + 0.05f * (float) (4 - i)));
            g.fillRoundedRect ({ r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d }, 4 + d);
        }
        g.setColour (Color::fromARGB (0xffffe2a0));
        g.drawRoundedRect ({ r.x - 1, r.y - 1, r.w + 2, r.h + 2 }, 5, 1.3f);
    }
    void paint (ui::Graphics& g) override
    {
        const auto k = key();
        const bool on = invert.plain() >= 0.5f, st = stereo();
        if (unsure())
        {
            g.setColour (colour::unsure.withAlpha (0.35f));
            g.fillRoundedRect ({ k.x - 2.5f, k.y - 2.5f, k.w + 5, k.h + 5 }, 6);
            g.setColour (colour::unsure);
            g.drawRoundedRect ({ k.x - 1.5f, k.y - 1.5f, k.w + 3, k.h + 3 }, 5, 1.5f);
        }
        if (! st)
        {
            if (on) fillAmber (g, k, 4); else fillInk (g, k, 4);
            g.setColour (on ? Color::black() : colour::cream);
            g.setFont (uiFont (10.0f, true));
            g.drawText ("\xC3\x98", k, ui::Justification::Centred);
            return;
        }
        const int s = (int) side.plain(), lit[3] { 0, on && s != 2, on && s != 1 }, gl = glow();
        for (int h = 1; h <= 2; ++h)
        {
            const auto r = half (h);
            if (gl == h) drawGlow (g, r);
            if (lit[h]) fillAmber (g, r, 4); else fillInk (g, r, 4);
            g.setColour (lit[h] ? Color::black() : colour::cream);
            g.setFont (uiFont (9.0f, true));
            g.drawText (h == 1 ? "\xC3\x98 L" : "\xC3\x98 R", r, ui::Justification::Centred);
        }
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (! key().contains (e.position)) return;
        if (stereo()) { if (onHalf) onHalf (e.position.x < key().x + key().w * 0.5f ? 1 : 2); }
        else
        {
            invert.setOnce (invert.plain() >= 0.5f ? 0.0f : 1.0f);
            if (onManual) onManual();
        }
        sync();
    }

private:
    int shown = -1;
};

// (0.15.0) AUTO: opens auto polarity's dialog. Dim (and does nothing) where auto polarity can't run (Windows, the
// owner); a small amber light while this track's polarity is the one auto polarity set.
class AutoKey final : public ui::Component
{
public:
    std::function<bool()> usable = [] { return true; };
    std::function<bool()> marked = [] { return false; };
    std::function<void()> onClick;
    float textSize = 8.5f;
    AutoKey() { setInterceptsMouseClicks (true); }
    void sync() { const int now = (usable() ? 1 : 0) | (marked() ? 2 : 0); if (now != shown) { shown = now; repaint(); } }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const Rect pill { 1, 0, b.w - 2, std::min (20.0f, b.h) };
        const bool ok = usable();
        fillInk (g, pill, 4);
        g.setColour (ok ? colour::cream : colour::dimCream.withAlpha (0.45f));
        g.setFont (uiFont (textSize, true));
        g.drawText ("AUTO", { pill.x, pill.y, pill.w - (marked() && ok ? 5 : 0), pill.h }, ui::Justification::Centred);
        if (ok && marked())
        {
            const Rect dot { pill.right() - 5, pill.y + 2.5f, 3, 3 };
            g.setColour (colour::amberLight.withAlpha (0.45f)); fillCircle (g, { dot.x - 1, dot.y - 1, dot.w + 2, dot.h + 2 });
            g.setColour (colour::amberLight); fillCircle (g, dot);
        }
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.position) && usable() && onClick) onClick();
    }

private:
    int shown = -1;
};

// (0.15.0, the owner: option D) While the sides check hears a stereo track's L and R upside down against each other,
// the EQ display shades where they cancel and draws (dashed) what they would add up to with the glowing half flipped;
// this sits on it: "L + R CANCEL HERE" and a key that makes that flip ("Ø R FIXES IT"; on a one-side flip that turned
// them, "Ø R OFF FIXES IT").
class SidesHint final : public ui::Component
{
public:
    int side = 2;            // the half whose click fixes it: 1 L, 2 R
    bool undo = false;       // that half is lit (the click turns it off)
    std::function<void()> onFix;
    static constexpr float labelW = 92, gap = 4, h = 16;
    SidesHint() { setInterceptsMouseClicks (true); }
    std::string keyText() const { return std::string ("\xC3\x98 ") + (side == 1 ? "L" : "R") + (undo ? " OFF" : "") + " FIXES IT"; }
    float keyW() const { return undo ? 92.0f : 74.0f; }
    float width() const { return labelW + gap + keyW() + 6; }
    Rect keyArea() const { return { labelW + gap, 3, keyW(), h }; }
    void paint (ui::Graphics& g) override
    {
        const Rect label { 0, 3, labelW, h };
        g.setColour (Color::fromARGB (0xe01b1a17)); g.fillRoundedRect (label, 3);
        g.setColour (Color::fromARGB (0xff8a7a5a)); g.drawRoundedRect (label, 3, 1.0f);
        g.setColour (Color::fromARGB (0xffffd98f)); g.setFont (uiFont (8.0f, true));
        g.drawText ("L + R CANCEL HERE", label, ui::Justification::Centred);
        const auto k = keyArea();
        PolarityKey::drawGlow (g, k);
        fillInk (g, k, 3);
        g.setColour (colour::cream); g.setFont (uiFont (8.0f, true));
        g.drawText (keyText(), k, ui::Justification::Centred);
    }
    void mouseUp (const ui::MouseEvent& e) override { if (keyArea().contains (e.position) && onFix) onFix(); }
};

// The panel's background (0.16.0, the owner: Tarnished Steel, no wood sides): one picture of the chassis, its dark
// metal sides with their screws, the plates and the title strips, at 2 pixels a point, built into the plug-in
// (Resources/metal; made once from the .json beside it). Decoded on the first use and kept.
const eacp::Graphics::Image& metalPicture (bool lite)
{
    auto decode = [] (const char* name)
    {
        const auto file = ResEmbed::get (name, "Metal");
        return file ? eacp::Graphics::Image::decode (file.data(), (int) file.size()) : eacp::Graphics::Image();
    };
    if (lite) { static const auto image = decode ("oxlite-background.jpg"); return image; }
    static const auto image = decode ("ox-background.jpg");
    return image;
}

mv::Theme oxTheme()
{
    mv::Theme t;
    // 0.13.0: olive glass with amber grid and amber handles; amber level meters
    t.background = Color::fromARGB (0xff1f1c13);
    t.frame = Color::fromARGB (0xff57503f);
    t.grid = Color::fromARGB (0xff38321f);
    t.gridStrong = Color::fromARGB (0xff56492b);
    t.label = Color::fromARGB (0xffa79d84);
    t.spectrumBefore = Color::fromARGB (0x38e8a33a);
    t.spectrumAfter = Color::fromARGB (0xb0f5d08e);
    t.level = Color::fromARGB (0xffe39a35);
    t.levelHot = Color::fromARGB (0xfff7d58a);
    const Color handle = Color::fromARGB (0xffeaa443), end = Color::fromARGB (0xffd8d0bd);
    t.bands = { end, handle, handle, handle, handle, end };
    return t;
}

// OxLite's: the spectrum out in amber (in: the faint teal fill), as its mockup
mv::Theme liteTheme()
{
    auto t = oxTheme();
    t.spectrumBefore = Color::fromARGB (0x50c9b48a);
    t.spectrumAfter = Color::fromARGB (0xfff2a33a);
    return t;
}
} // namespace

// ================================================================================================================
struct OxEditor::Page final : ui::ComponentHost
{
    struct Module { std::string title; Rect bounds; SectionLight* light = nullptr; bool quickColumn = false; bool bare = false; };

    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
    };

    // Quick's greyed controls and badges: a layer over the controls, under the browser and the questions
    struct LockLayer final : ui::Component
    {
        Page& page;
        explicit LockLayer (Page& p) : page (p) { setInterceptsMouseClicks (false); }
        void paint (ui::Graphics& g) override { page.paintQuickLocks (g); }
    };

    // ---------------------------------------------------------------- presets: the header bar
    // < > step through the factory presets; the name opens the browser (a * when changed since); SAVE stores a
    // user preset
    struct PresetBar final : ui::Component
    {
        Page& page;
        Rect prev, next, name, save;
        explicit PresetBar (Page& p) : page (p) { setInterceptsMouseClicks (true); }
        void resized() override
        {
            const auto b = getLocalBounds();
            prev = { 0, 0, 24, 22 };
            next = { 28, 0, 24, 22 };
            name = { 58, 0, b.w - 58 - 52, 22 };
            save = { b.w - 46, 0, 46, 22 };
        }
        void paint (ui::Graphics& g) override
        {
            auto pill = [&g] (Rect r, const char* t)
            {
                g.setColour (colour::ink); g.fillRoundedRect (r, 4);
                g.setColour (colour::amber.withAlpha (0.8f)); g.drawRoundedRect (r, 4, 1);
                g.setColour (colour::amber); g.setFont (uiFont (10.0f, true)); g.drawText (t, r, ui::Justification::Centred);
            };
            pill (prev, "<");
            pill (next, ">");
            pill (save, "SAVE");
            g.setColour (colour::ink); g.fillRoundedRect (name, 4);
            g.setColour (colour::amber.withAlpha (page.browserOpen() ? 1.0f : 0.8f)); g.drawRoundedRect (name, 4, 1);
            float x = name.x + 8;
            if (! page.presetCategory.empty())
            {
                g.setColour (colour::dimCream); g.setFont (uiFont (8.5f, true));
                g.drawText (page.presetCategory, { x, name.y, 60, name.h }, ui::Justification::Left);
                x += std::max (46.0f, g.measureText (page.presetCategory) + 10);
            }
            g.setColour (colour::cream); g.setFont (uiFont (11.0f, true));
            std::string text = page.presetTitle + (page.presetEdited ? " *" : "");
            while (text.size() > 4 && g.measureText (text) > name.right() - 22 - x) text = text.substr (0, text.size() - 5) + "...";
            g.drawText (text, { x, name.y, name.right() - 22 - x, name.h }, ui::Justification::Left);
            g.setColour (colour::amber); g.setFont (uiFont (9.0f, true));
            g.drawText (page.browserOpen() ? "^" : "v", { name.right() - 20, name.y, 16, name.h }, ui::Justification::Centred);
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (prev.contains (e.position)) page.stepPreset (-1);
            else if (next.contains (e.position)) page.stepPreset (1);
            else if (name.contains (e.position)) page.toggleBrowser();
            else if (save.contains (e.position)) page.openSavePrompt();
        }
    };

    // ---------------------------------------------------------------- presets: the browser
    // Tabs by category, the factory presets with a line each, the user's presets at the foot (x: to the Trash)
    struct Browser final : ui::Component
    {
        Page& page;
        int tab = 0, scroll = 0;
        static constexpr float rowH = 34, tabsH = 40, footH = 74;
        struct Row { int factory = -1; int user = -1; std::string title, line; };
        std::vector<Row> rows;
        std::vector<std::pair<Rect, int>> tabRects, chipRects, chipCloses;
        // Ox's tabs; OxLite's are its modes (its presets' categories: vocal, guitar, bass, drums)
        const std::vector<std::string>& tabs() const
        {
            static const std::vector<std::string> ox { "ALL", "VOCAL", "GUITAR", "BASS", "DRUMS", "KEYS", "MIX", "QUICK" },
                                                  lite { "ALL", "VOICE", "GUITARS", "BASS", "DRUMS", "MIX" };
            return page.lite ? lite : ox;
        }
        explicit Browser (Page& p) : page (p) { setInterceptsMouseClicks (true); }

        int visibleRows() const { return std::max (1, (int) ((getLocalBounds().h - tabsH - footH - 6) / rowH)); }
        void rebuild()
        {
            rows.clear();
            const auto& list = page.plugin.presetList();
            for (int i = 0; i < (int) list.size(); ++i)
            {
                const auto& pr = list[(size_t) i];
                // (OxLite's MIX tab, 0.12.0, is its sixth: the category after drums it has)
                const int catTab = page.lite && pr.category == PresetCategory::mix ? 5 : (int) pr.category + 1;
                const bool show = tab == 0 || (tab == 7 && ! page.lite ? pr.usesQuick() : (i > 0 && catTab == tab));
                if (! show) continue;
                // under its own tab, "Vocal - Clean Lead" reads "Clean Lead" (as in the bar)
                std::string title (pr.name);
                if (tab >= 1 && tab <= 6 && tab < (int) tabs().size())
                    if (const auto dash = title.find (" - "); dash != std::string::npos)
                    {
                        std::string first = title.substr (0, dash);
                        for (auto& c : first) c = (char) std::toupper ((unsigned char) c);
                        if (tabs()[(size_t) tab].rfind (first, 0) == 0) title = title.substr (dash + 3);
                    }
                rows.push_back ({ i, -1, title, std::string (pr.description) });
            }
            if (tab == 0)
                for (int u = 0; u < (int) page.userList.size(); ++u)
                    rows.push_back ({ -1, u, page.userList[(size_t) u].name, "your preset" });
            // as tall as its list (at most the panel allows: then it scrolls)
            const auto b = getBounds();
            const float wanted = tabsH + 6 + (float) std::max<size_t> (rows.size(), 4) * rowH + footH;
            setBounds ({ b.x, b.y, b.w, std::min (wanted, maxHeight) });
            scroll = std::clamp (scroll, 0, std::max (0, (int) rows.size() - visibleRows()));
            repaint();
        }
        float maxHeight = 560;
        void paint (ui::Graphics& g) override
        {
            const auto b = getLocalBounds();
            g.setColour (Color::black (0.5f)); g.fillRoundedRect ({ 2, 4, b.w - 4, b.h - 4 }, 8);
            g.setColour (colour::module); g.fillRoundedRect ({ 0, 0, b.w - 4, b.h - 4 }, 8);
            g.setColour (colour::amber); g.drawRoundedRect ({ 0, 0, b.w - 4, b.h - 4 }, 8, 1);
            // tabs
            tabRects.clear();
            float x = 10;
            g.setFont (uiFont (8.5f, true));
            for (int i = 0; i < (int) tabs().size(); ++i)
            {
                const float w = g.measureText (tabs()[(size_t) i]) + 14;
                const Rect r { x, 10, w, 20 };
                tabRects.push_back ({ r, i });
                g.setColour (i == tab ? colour::amber : colour::ink); g.fillRoundedRect (r, 4);
                g.setColour (colour::amber.withAlpha (0.7f)); g.drawRoundedRect (r, 4, 1);
                g.setColour (i == tab ? Color::black() : colour::amber); g.drawText (tabs()[(size_t) i], r, ui::Justification::Centred);
                x += w + 5;
            }
            g.setColour (colour::moduleEdge); g.drawLine ({ 10, tabsH - 2 }, { b.w - 14, tabsH - 2 }, 1);
            // the list
            const int n = visibleRows();
            for (int i = 0; i < n && scroll + i < (int) rows.size(); ++i)
            {
                const auto& row = rows[(size_t) (scroll + i)];
                const float y = tabsH + 4 + (float) i * rowH;
                const bool current = page.isCurrent (row.factory, row.user);
                if (current) { g.setColour (colour::amber.withAlpha (0.18f)); g.fillRoundedRect ({ 8, y, b.w - 24, rowH - 4 }, 4); }
                g.setColour (current ? colour::amber : colour::cream); g.setFont (uiFont (11.0f, true));
                g.drawText (row.title, { 18, y + 2, b.w - 50, 16 }, ui::Justification::Left);
                g.setColour (colour::dimCream); g.setFont (uiFont (8.5f));
                g.drawText (row.line, { 18, y + 17, b.w - 50, 12 }, ui::Justification::Left);
            }
            if ((int) rows.size() > n)   // a scroll bar
            {
                const float top = tabsH + 4, h = (float) n * rowH, frac = (float) n / (float) rows.size();
                const float y = top + h * (float) scroll / (float) rows.size();
                g.setColour (colour::moduleEdge); g.fillRoundedRect ({ b.w - 14, top, 4, h }, 2);
                g.setColour (colour::amber.withAlpha (0.6f)); g.fillRoundedRect ({ b.w - 14, y, 4, h * frac }, 2);
            }
            // the user's presets
            const float fy = b.h - footH;
            g.setColour (colour::moduleEdge); g.drawLine ({ 10, fy }, { b.w - 14, fy }, 1);
            g.setColour (colour::dimCream); g.setFont (uiFont (8.5f, true));
            g.drawText ("USER PRESETS", { 18, fy + 6, 200, 14 }, ui::Justification::Left);
            chipRects.clear(); chipCloses.clear();
            if (page.userList.empty())
            {
                g.setColour (colour::dimCream); g.setFont (uiFont (9.5f));
                g.drawText ("None yet: SAVE keeps the settings you have now.", { 18, fy + 26, b.w - 36, 16 }, ui::Justification::Left);
                return;
            }
            float cx = 18, cy = fy + 24;
            g.setFont (uiFont (9.5f, true));
            for (int u = 0; u < (int) page.userList.size(); ++u)
            {
                const float w = std::min (g.measureText (page.userList[(size_t) u].name) + 30, b.w - 40);
                if (cx + w > b.w - 18) { cx = 18; cy += 24; }
                if (cy > b.h - 26) break;   // the rest: in the ALL list
                const Rect r { cx, cy, w, 20 }, close { cx + w - 18, cy, 18, 20 };
                const bool current = page.isCurrent (-1, u);
                g.setColour (current ? colour::amber : colour::ink); g.fillRoundedRect (r, 4);
                g.setColour (colour::amber.withAlpha (0.7f)); g.drawRoundedRect (r, 4, 1);
                g.setColour (current ? Color::black() : colour::cream);
                g.drawText (page.userList[(size_t) u].name, { r.x + 8, r.y, w - 26, 20 }, ui::Justification::Left);
                g.setColour (current ? Color::black (0.6f) : colour::dimCream);
                g.drawText ("x", close, ui::Justification::Centred);
                chipRects.push_back ({ r, u });
                chipCloses.push_back ({ close, u });
                cx += w + 6;
            }
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            const auto b = getLocalBounds();
            if (! Rect { 0, 0, b.w - 4, b.h - 4 }.contains (e.position)) { page.toggleBrowser(); return; }
            for (const auto& [r, i] : tabRects) if (r.contains (e.position)) { tab = i; scroll = 0; rebuild(); return; }
            for (const auto& [r, u] : chipCloses) if (r.contains (e.position)) { page.askDelete (u); return; }
            for (const auto& [r, u] : chipRects) if (r.contains (e.position)) { page.chooseUser (u); return; }
            const float y = e.position.y - (tabsH + 4);
            if (y >= 0 && y < (float) visibleRows() * rowH)
                if (const int i = scroll + (int) (y / rowH); i < (int) rows.size())
                {
                    const auto& row = rows[(size_t) i];
                    if (row.factory >= 0) page.chooseFactory (row.factory); else page.chooseUser (row.user);
                }
        }
        bool mouseWheelMove (const ui::MouseEvent& e) override
        {
            scroll = std::clamp (scroll + (e.wheelDelta.y > 0 ? -1 : 1), 0, std::max (0, (int) rows.size() - visibleRows()));
            repaint();
            return true;
        }
    };

    // ---------------------------------------------------------------- presets: save, and delete, as questions
    struct SavePrompt final : ui::Component
    {
        Page& page;
        ui::TextEditor field;
        Rect box, yes, no;
        explicit SavePrompt (Page& p) : page (p)
        {
            setInterceptsMouseClicks (true);
            addAndMakeVisible (field);
            field.setFont (uiFont (12.0f));
            field.setColour (colour::cream);
            field.setAccentColour (colour::amber);
            field.setPlaceholder ("Preset name");
            field.onReturnKey = [this] (const std::string&) { commit(); };
            field.onEscapeKey = [this] { setVisible (false); };
            field.onTextChange = [this] (const std::string&) { repaint(); };
        }
        void open (const std::string& suggested)
        {
            field.setText (suggested);
            field.selectAll();
            setVisible (true);
            toFront();
            field.grabKeyboardFocus();
            repaint();
        }
        void commit()
        {
            if (UserPresets::cleanName (field.getText()).empty()) return;
            page.saveUserPreset (field.getText());
            setVisible (false);
        }
        void resized() override
        {
            const auto b = getLocalBounds();
            box = centred (b.center(), 420, 160);
            field.setBounds ({ box.x + 20, box.y + 42, box.w - 40, 26 });
            yes = { box.right() - 40 - 110 - 10 - 110, box.bottom() - 46, 110, 26 };
            no = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
        }
        void paint (ui::Graphics& g) override
        {
            g.setColour (Color::black (0.55f)); g.fillRect (getLocalBounds());
            g.setColour (colour::module); g.fillRoundedRect (box, 8);
            g.setColour (colour::amber); g.drawRoundedRect (box, 8, 1);
            g.setFont (uiFont (10.5f, true)); g.setLetterSpacing (1.5f);
            g.drawText ("SAVE PRESET", { box.x + 20, box.y + 14, box.w - 40, 16 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::dimCream); g.setFont (uiFont (9.0f));
            const bool replaces = page.userPresets.exists (field.getText());
            g.drawText (replaces ? "A preset of this name exists: saving replaces it." : "Kept in " + UserPresets::folderText() + ".",
                        { box.x + 20, box.y + 74, box.w - 40, 14 }, ui::Justification::Left);
            const bool ok = ! UserPresets::cleanName (field.getText()).empty();
            for (const auto& [r, label, lit] : { std::tuple { yes, "SAVE", ok }, std::tuple { no, "CANCEL", false } })
            {
                g.setColour (lit ? colour::amber : colour::ink); g.fillRoundedRect (r, 4);
                g.setColour (colour::amber.withAlpha (lit || label[0] == 'C' ? 1.0f : 0.4f)); g.drawRoundedRect (r, 4, 1);
                g.setColour (lit ? Color::black() : colour::amber.withAlpha (label[0] == 'C' ? 1.0f : 0.4f));
                g.setFont (uiFont (9.5f, true)); g.drawText (label, r, ui::Justification::Centred);
            }
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (yes.contains (e.position)) commit();
            else if (no.contains (e.position) || ! box.contains (e.position)) setVisible (false);
        }
    };

    struct DeletePrompt final : ui::Component
    {
        Page& page;
        int user = -1;
        Rect box, yes, no;
        explicit DeletePrompt (Page& p) : page (p) { setInterceptsMouseClicks (true); }
        void resized() override
        {
            const auto b = getLocalBounds();
            box = centred (b.center(), 420, 130);
            yes = { box.x + 40, box.bottom() - 46, 170, 26 };
            no = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
        }
        void paint (ui::Graphics& g) override
        {
            g.setColour (Color::black (0.55f)); g.fillRect (getLocalBounds());
            g.setColour (colour::module); g.fillRoundedRect (box, 8);
            g.setColour (colour::amber); g.drawRoundedRect (box, 8, 1);
            g.setFont (uiFont (10.5f, true)); g.setLetterSpacing (1.5f);
            g.drawText ("DELETE PRESET", { box.x + 20, box.y + 14, box.w - 40, 16 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::cream); g.setFont (uiFont (10.0f));
            const std::string name = user >= 0 && user < (int) page.userList.size() ? page.userList[(size_t) user].name : "";
            g.drawText ("\"" + name + "\" goes to the " + std::string (trashName) + " (you can take it back from there).", { box.x + 20, box.y + 40, box.w - 40, 16 }, ui::Justification::Left);
            for (const auto& [r, label, lit] : { std::tuple { yes, "MOVE TO TRASH", true }, std::tuple { no, "CANCEL", false } })
            {
                g.setColour (lit ? colour::amber : colour::ink); g.fillRoundedRect (r, 4);
                g.setColour (colour::amber); g.drawRoundedRect (r, 4, 1);
                g.setColour (lit ? Color::black() : colour::amber);
                g.setFont (uiFont (9.5f, true)); g.drawText (label, r, ui::Justification::Centred);
            }
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (yes.contains (e.position)) page.deleteUserPreset (user);
            if (yes.contains (e.position) || no.contains (e.position) || ! box.contains (e.position)) setVisible (false);
        }
    };

    // "Edit in full": asks before Quick's settings replace the sections' own
    struct Confirm final : ui::Component
    {
        Page& page;
        Rect box, yes, no;
        explicit Confirm (Page& p) : page (p) { setInterceptsMouseClicks (true); }
        void resized() override
        {
            const auto b = getLocalBounds();
            box = centred (b.center(), 420, 150);
            yes = { box.x + 40, box.bottom() - 46, 190, 26 };
            no = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
        }
        void paint (ui::Graphics& g) override
        {
            g.setColour (Color::black (0.55f));
            g.fillRect (getLocalBounds());
            g.setColour (colour::module);
            g.fillRoundedRect (box, 8);
            g.setColour (colour::amber);
            g.drawRoundedRect (box, 8, 1);
            g.setFont (uiFont (10.5f, true));
            g.setLetterSpacing (1.5f);
            g.drawText ("EDIT IN FULL", { box.x + 20, box.y + 14, box.w - 40, 16 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::cream);
            g.setFont (uiFont (10.0f));
            g.drawText ("Quick's settings go into the Gate, Compressor, Limiter and Output", { box.x + 20, box.y + 40, box.w - 40, 16 }, ui::Justification::Left);
            g.drawText ("controls, replacing your own there, and Quick turns off.", { box.x + 20, box.y + 56, box.w - 40, 16 }, ui::Justification::Left);
            for (const auto& [r, label, lit] : { std::tuple { yes, "COPY AND EDIT", true }, std::tuple { no, "CANCEL", false } })
            {
                g.setColour (lit ? colour::amber : colour::ink);
                g.fillRoundedRect (r, 4);
                g.setColour (colour::amber);
                g.drawRoundedRect (r, 4, 1);
                g.setColour (lit ? Color::black() : colour::amber);
                g.setFont (uiFont (9.5f, true));
                g.drawText (label, r, ui::Justification::Centred);
            }
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (yes.contains (e.position)) page.editQuickInFull();
            if (yes.contains (e.position) || no.contains (e.position) || ! box.contains (e.position)) setVisible (false);
        }
    };

    // (0.17.0, the owner: "maybe show a warning to the user for first time use") the first time TUBE is chosen: it adds
    // 1.5 ms of latency, and the music app is told. Once per user (a mark beside the user presets)
    struct TubeNotice final : ui::Component
    {
        Rect box, ok;
        TubeNotice() { setInterceptsMouseClicks (true); }
        void resized() override
        {
            const auto b = getLocalBounds();
            box = centred (b.center(), 420, 150);
            ok = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
        }
        void paint (ui::Graphics& g) override
        {
            g.setColour (Color::black (0.55f));
            g.fillRect (getLocalBounds());
            g.setColour (colour::module);
            g.fillRoundedRect (box, 8);
            g.setColour (colour::amber);
            g.drawRoundedRect (box, 8, 1);
            g.setFont (uiFont (10.5f, true));
            g.setLetterSpacing (1.5f);
            g.drawText ("TUBE", { box.x + 20, box.y + 14, box.w - 40, 16 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::cream);
            g.setFont (uiFont (10.0f));
            g.drawText ("Tube catches peaks 1.5 ms ahead, so Ox now adds 1.5 ms of latency.", { box.x + 20, box.y + 40, box.w - 40, 16 }, ui::Justification::Left);
            g.drawText ("Your music app is told and keeps every track in time.", { box.x + 20, box.y + 56, box.w - 40, 16 }, ui::Justification::Left);
            g.setColour (colour::amber);
            g.fillRoundedRect (ok, 4);
            g.setColour (Color::black());
            g.setFont (uiFont (9.5f, true));
            g.drawText ("OK", ok, ui::Justification::Centred);
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (ok.contains (e.position) || ! box.contains (e.position)) setVisible (false);
        }
    };

    // (0.15.0, the owner's design) Auto polarity's dialog: every Ox (OxLite: every OxLite) in the session by its track's
    // name, ticks for who takes part, the reference (the user's choice), then START: play; the proposals show and settle;
    // APPLY (after 10 s of playing) or CANCEL. Nothing changes the sound before APPLY.
    struct PolarityDialog final : ui::Component
    {
        Page& page;
        Rect box, start, cancel;
        std::set<int> unticked;
        int reference = -1, scroll = 0;
        std::vector<PeerRow> rows;
        static constexpr float rowH = 22, tableTop = 96, boxH = 458;
        static constexpr int visibleRows = 11;
        explicit PolarityDialog (Page& p) : page (p) { setInterceptsMouseClicks (true); }
        AutoPolarity& engine() const { return page.plugin.autoPolarity(); }
        bool listening() const { return engine().leading(); }
        void open() { rows = engine().rows(); setVisible (true); toFront(); repaint(); }
        void update() { rows = engine().rows(); repaint(); }
        // (the owner) dragged by its title strip; kept inside the panel; where it was left stays while the panel is open
        Point offset { 0, 0 }, grab { 0, 0 };
        bool moving = false;
        Rect titleStrip() const { return { box.x, box.y, box.w, 26 }; }
        void resized() override
        {
            const auto b = getLocalBounds();
            box = centred (b.center(), 400, boxH);
            offset.x = std::clamp (offset.x, b.x - box.x, std::max (0.0f, b.right() - box.right()));
            offset.y = std::clamp (offset.y, b.y - box.y, std::max (0.0f, b.bottom() - box.bottom()));
            box.x += offset.x; box.y += offset.y;
            start = { box.right() - 24 - 100, box.bottom() - 38, 100, 24 };
            cancel = { start.x - 12 - 100, start.y, 100, 24 };
        }
        std::string nameOf (const PeerRow& r) const
        {
            std::string n = r.name.empty() ? std::string (page.lite ? "OxLite " : "Ox ") + std::to_string (r.slot + 1) : r.name;
            if (r.channels >= 2) n += " (stereo)";
            return n;
        }
        bool startable() const
        {
            if (engine().otherSessionRunning() || reference < 0) return false;
            bool refTicked = false; int ticked = 0;
            for (const auto& r : rows) if (! unticked.count (r.slot)) { ++ticked; refTicked = refTicked || r.slot == reference; }
            return refTicked && ticked >= 2;
        }
        bool appliable() const { return listening() && engine().listenedSeconds() >= 10.0f; }
        void paint (ui::Graphics& g) override
        {
            g.setColour (Color::black (0.55f)); g.fillRect (getLocalBounds());
            g.setColour (colour::module); g.fillRoundedRect (box, 8);
            const Rect strip { box.x, box.y, box.w, 26 };
            vGradient (g, strip, Color::fromARGB (0xffc2c3bd), Color::fromARGB (0xff9a9b95)); g.fillRoundedRect (strip, 8); g.clearGradient();   // (as the plates' strips)
            g.setColour (Color::fromARGB (0xff15130f)); g.drawRoundedRect (strip, 8, 1);
            g.setColour (colour::stripInk); g.setFont (uiFont (10.5f, true)); g.setLetterSpacing (2.0f);
            g.drawText ("AUTO POLARITY", { box.x + 16, box.y, box.w - 32, 26 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::cream); g.setFont (uiFont (9.0f));
            const bool on = listening();
            const char* l1 = on ? "Play the drums. The proposals settle as it listens; nothing changes the" : "Tick the tracks to check and choose the reference (it stays as it is).";
            const char* l2 = on ? "sound until APPLY (after 10 seconds of sound). OFFSET: ms from the reference." : "Press START and play the drums for about 10 seconds.";
            g.drawText (l1, { box.x + 16, box.y + 36, box.w - 32, 13 }, ui::Justification::Left);
            g.drawText (l2, { box.x + 16, box.y + 50, box.w - 32, 13 }, ui::Justification::Left);
            // the table
            // (the OFFSET column, the owner: a readout of how far each track sits in time from the reference)
            const float cCheck = box.x + 20, cName = box.x + 50, cRef = box.x + 160, cSig = box.x + 188, cProp = box.x + 242,
                        cOff = box.x + 306, cBar = box.x + 356;
            g.setColour (colour::amber); g.setFont (uiFont (7.5f, true)); g.setLetterSpacing (0.8f);
            const float hy = box.y + tableTop - 16;
            for (const auto& [x, t] : { std::pair { cCheck - 8, "CHECK" }, std::pair { cName, "TRACK" }, std::pair { cRef - 2, "REF" },
                                        std::pair { cSig, "SIGNAL" }, std::pair { cProp, "PROPOSAL" }, std::pair { cOff, "OFFSET" } })
                g.drawText (t, { x, hy, 70, 12 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            g.setColour (colour::dimCream.withAlpha (0.4f)); g.fillRect ({ box.x + 12, box.y + tableTop - 3, box.w - 24, 1 });
            scroll = std::clamp (scroll, 0, std::max (0, (int) rows.size() - visibleRows));
            for (int i = 0; i < visibleRows && i + scroll < (int) rows.size(); ++i)
            {
                const auto& r = rows[(size_t) (i + scroll)];
                const float y = box.y + tableTop + (float) i * rowH;
                const bool taking = on ? r.taking : ! unticked.count (r.slot);
                const bool isRef = on ? r.reference : r.slot == reference;
                g.setColour (colour::dimCream.withAlpha (0.18f)); g.fillRect ({ box.x + 12, y + rowH - 1, box.w - 24, 1 });
                // check
                const Rect tick { cCheck, y + 5, 11, 11 };
                if (taking) { g.setColour (colour::amber); g.fillRoundedRect (tick, 2.5f); g.setColour (Color::black()); g.drawLine ({ tick.x + 2.5f, tick.y + 5.5f }, { tick.x + 4.8f, tick.y + 8 }, 1.4f); g.drawLine ({ tick.x + 4.8f, tick.y + 8 }, { tick.x + 8.8f, tick.y + 3 }, 1.4f); }
                else { g.setColour (colour::cream.withAlpha (on ? 0.3f : 0.9f)); g.drawRoundedRect (tick, 2.5f, 1); }
                // name
                g.setColour (taking ? colour::cream : colour::dimCream); g.setFont (uiFont (9.5f, r.self));
                std::string n = nameOf (r);
                while (n.size() > 4 && g.measureText (n) > cRef - cName - 8) n = n.substr (0, n.size() - 4) + "...";
                g.drawText (n, { cName, y, cRef - cName - 6, rowH }, ui::Justification::Left);
                // reference
                const Rect radio { cRef, y + 5, 11, 11 };
                g.setColour (isRef ? colour::amber : colour::cream.withAlpha (on ? 0.3f : 0.9f));
                if (isRef) { fillCircle (g, radio); g.setColour (colour::module); fillCircle (g, { radio.x + 3.5f, radio.y + 3.5f, 4, 4 }); }
                else g.drawRoundedRect (radio, 5.5f, 1);
                if (! on) continue;
                if (! r.taking) { g.setColour (colour::dimCream); g.setFont (uiFont (8.5f)); g.drawText ("not checked", { cSig, y, 100, rowH }, ui::Justification::Left); continue; }
                // signal
                const bool quiet = r.proposal.valid && r.proposal.quiet;   // (decided at a matched level)
                g.setColour (! r.signalNow ? colour::dimCream.withAlpha (0.4f) : quiet ? colour::amberLight : colour::led);
                fillCircle (g, { cSig, y + 7.5f, 6, 6 });
                g.setColour (quiet ? colour::amberLight : colour::cream); g.setFont (uiFont (9.0f));
                char sec[16]; std::snprintf (sec, sizeof (sec), "%.1f s", r.seconds);
                g.drawText (quiet ? std::string ("quiet") : std::string (sec), { cSig + 10, y, 50, rowH }, ui::Justification::Left);
                // proposal
                const auto& p = r.proposal;
                const bool stereoRow = r.channels >= 2;
                if (r.reference && (! stereoRow || ! p.valid))
                { g.setColour (colour::dimCream); g.drawText ("reference", { cProp, y, 70, rowH }, ui::Justification::Left); continue; }
                if (! p.valid) { g.setColour (colour::dimCream); g.drawText ("listening...", { cProp, y, 70, rowH }, ui::Justification::Left); continue; }
                const Rect pill { cProp, y + 4, 58, 14 };
                const bool split = stereoRow && p.side != 0 && p.invert;
                if (stereoRow && p.hasSignal && (p.sure || split || r.reference))
                {   // (the owner, option A) a stereo track: two halves, L and R; a lit half with Ø is a side that flips
                    const bool flipL = p.invert && p.side != 2, flipR = p.invert && p.side != 1;
                    for (int h = 0; h < 2; ++h)
                    {
                        const bool f = h == 0 ? flipL : flipR;
                        const Rect half { pill.x + (float) h * 29.5f, pill.y, 28.5f, pill.h };
                        g.setColour (f ? colour::amber : colour::dimCream.withAlpha (0.35f)); g.fillRoundedRect (half, 3);
                        g.setColour (f ? Color::black() : colour::cream); g.setFont (uiFont (7.5f, true));
                        g.drawText (std::string (f ? "\xC3\x98 " : "") + (h == 0 ? "L" : "R"), half, ui::Justification::Centred);
                    }
                }
                else
                {
                    std::string label = "NORMAL"; Color fill = colour::dimCream.withAlpha (0.35f), text = colour::cream;
                    if (! p.hasSignal) { label = "NO SIGNAL"; fill = colour::unsure; text = Color::white(); }
                    else if (! p.sure && ! split) { label = "NOT SURE"; fill = colour::unsure; text = Color::white(); }
                    else if (p.invert) { label = "INVERT"; fill = colour::amber; text = Color::black(); }
                    g.setColour (fill); g.fillRoundedRect (pill, 3);
                    g.setColour (text); g.setFont (uiFont (7.5f, true)); g.drawText (label, pill, ui::Justification::Centred);
                }
                if (r.reference)
                {
                    g.setColour (colour::dimCream); g.setFont (uiFont (8.5f));
                    g.drawText ("reference", { cOff, y, cBar - cOff - 2, rowH }, ui::Justification::Left);
                    continue;
                }
                // the offset: "in time", "3.1 early" / "3.1 late" (ms), or "?" when nothing lines up clearly
                {
                    // (not sure: why, in place of "?": mostly spill, or the attacks and the low end disagree)
                    std::string off = ! p.sure && p.reason == 2 ? "mostly spill" : ! p.sure && p.reason == 3 ? "unclear" : "?";
                    if (p.offsetKnown && p.reason != 2)
                    {
                        char t[24];
                        if (std::abs (p.offsetMs) < 0.15f) std::snprintf (t, sizeof (t), "in time");
                        else std::snprintf (t, sizeof (t), "%.1f %s", std::abs (p.offsetMs), p.offsetMs < 0.0f ? "early" : "late");
                        off = t;
                    }
                    const bool far = p.offsetKnown && std::abs (p.offsetMs) >= 1.0f;   // (enough to turn the low end around)
                    g.setColour (far ? colour::amberLight : colour::cream.withAlpha (p.offsetKnown ? 0.9f : 0.4f));
                    g.setFont (uiFont (8.5f, far));
                    g.drawText (off, { cOff, y, cBar - cOff - 2, rowH }, ui::Justification::Left);
                }
                const Rect bar { cBar, y + 8, 28, 6 };
                g.setColour (Color::black (0.5f)); g.fillRoundedRect (bar, 2);
                g.setColour (colour::amber); g.fillRoundedRect ({ bar.x, bar.y, bar.w * std::clamp (p.confidence, 0.0f, 1.0f), bar.h }, 2);
            }
            if ((int) rows.size() > visibleRows)
            {
                g.setColour (colour::dimCream); g.setFont (uiFont (8.0f));
                g.drawText ("scroll for more (" + std::to_string (rows.size()) + " tracks)", { box.x + 16, box.y + tableTop + visibleRows * rowH, 200, 12 }, ui::Justification::Left);
            }
            // the state line
            std::string state;
            if (on)
            {
                char t[64]; std::snprintf (t, sizeof (t), "Listening: %.1f s.", engine().listenedSeconds()); state = t;
                bool unsure = false, quietOnes = false;
                for (const auto& r : rows)
                {
                    unsure = unsure || (r.taking && ! r.reference && r.proposal.valid && (! r.proposal.hasSignal || ! r.proposal.sure));
                    quietOnes = quietOnes || (r.taking && r.proposal.valid && r.proposal.quiet);
                }
                if (unsure) state += " NOT SURE: left as it is, its \xC3\x98 gets a red ring.";
                else if (quietOnes) state += " Quiet tracks are compared at a matched level.";
            }
            else if (engine().otherSessionRunning()) state = std::string ("Another ") + (page.lite ? "OxLite" : "Ox") + " is listening now: wait for it to finish.";
            else if (reference < 0) state = "Choose the reference: the track the others turn to match.";
            g.setColour (colour::dimCream); g.setFont (uiFont (8.5f));
            g.drawText (state, { box.x + 16, box.bottom() - 62, box.w - 32, 14 }, ui::Justification::Left);
            if (on)   // (the owner) the stereo tracks whose two sides are upside down against each other, in words
            {
                std::vector<std::string> notes;
                for (const auto& r : rows)
                {
                    const auto& p = r.proposal;
                    if (! r.taking || r.channels < 2 || ! p.valid || ! p.hasSignal || ! p.invert || p.side == 0) continue;
                    std::string n = r.name.empty() ? std::string (page.lite ? "OxLite " : "Ox ") + std::to_string (r.slot + 1) : r.name;
                    if (n.size() > 18) n = n.substr (0, 16) + "...";
                    const char* side = p.side == 1 ? "L" : "R";
                    const char* other = p.side == 1 ? "R" : "L";
                    notes.push_back (n + ": its " + side + " side is upside down against its " + other + ". APPLY flips " + side + " only.");
                }
                if (notes.size() > 2) { notes.resize (1); notes.push_back ("... and more stereo tracks: their lit L / R halves flip."); }
                // (the owner: a tom that is mostly other drums' spill) a few hits of its own heard, not enough to decide by
                for (const auto& r : rows)
                {
                    const auto& p = r.proposal;
                    if (notes.size() >= 2 || ! r.taking || r.reference || ! p.valid || ! p.hasSignal || p.fromOwnHits) continue;
                    if (p.ownHits < 1 || p.ownHits > 3) continue;
                    std::string n = r.name.empty() ? std::string (page.lite ? "OxLite " : "Ox ") + std::to_string (r.slot + 1) : r.name;
                    if (n.size() > 18) n = n.substr (0, 16) + "...";
                    notes.push_back (n + ": " + std::to_string (p.ownHits) + (p.ownHits == 1 ? " hit" : " hits")
                                     + " of its own so far, judged by spill. Play a fill on it.");
                }
                g.setColour (colour::amberLight); g.setFont (uiFont (8.5f));
                for (size_t i = 0; i < notes.size(); ++i)
                    g.drawText (notes[i], { box.x + 16, box.bottom() - 90 + (float) i * 14, box.w - 32, 14 }, ui::Justification::Left);
            }
            // the buttons
            const bool usable = on ? appliable() : startable();
            for (const auto& [r, label, lit, ok] : { std::tuple { start, on ? "APPLY" : "START", true, usable }, std::tuple { cancel, "CANCEL", false, true } })
            {
                if (lit && ok) fillAmber (g, r, 5); else fillInk (g, r, 5);
                g.setColour (lit && ok ? Color::black() : ok ? colour::cream : colour::dimCream.withAlpha (0.45f));
                g.setFont (uiFont (9.5f, true)); g.drawText (label, r, ui::Justification::Centred);
            }
        }
        bool mouseWheelMove (const ui::MouseEvent& e) override { scroll += e.wheelDelta.y > 0 ? -1 : 1; repaint(); return true; }
        void mouseDown (const ui::MouseEvent& e) override
        {
            moving = titleStrip().contains (e.position);
            grab = { e.position.x - offset.x, e.position.y - offset.y };
        }
        void mouseDrag (const ui::MouseEvent& e) override
        {
            if (! moving) return;
            offset = { e.position.x - grab.x, e.position.y - grab.y };
            resized();
            repaint();
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (moving) { moving = false; return; }   // (a drag of the title: no click)
            const bool on = listening();
            if (cancel.contains (e.position)) { if (on) engine().cancel(); close(); return; }
            if (start.contains (e.position))
            {
                if (on && appliable()) { engine().apply(); close(); }
                else if (! on && startable())
                {
                    std::vector<int> slots;
                    for (const auto& r : rows) if (! unticked.count (r.slot)) slots.push_back (r.slot);
                    engine().start (slots, reference);
                    update();
                }
                return;
            }
            if (! box.contains (e.position)) return;
            const int i = (int) std::floor ((e.position.y - box.y - tableTop) / rowH) + scroll;
            if (i < scroll || i >= (int) rows.size() || e.position.y < box.y + tableTop) return;
            const int slot = rows[(size_t) i].slot;
            const bool refColumn = e.position.x >= box.x + 152 && e.position.x < box.x + 180;
            if (on)   // while it listens: only another reference, among the tracks taking part: listening starts again
            {
                if (refColumn && rows[(size_t) i].taking && ! rows[(size_t) i].reference) restartWith (slot);
                return;
            }
            if (e.position.x < box.x + 44) { if (unticked.count (slot)) unticked.erase (slot); else unticked.insert (slot); }
            else if (refColumn) reference = slot;
            repaint();
        }
        void close() { setVisible (false); page.root.repaint(); }
        // (the owner) a new reference while it listens: the same tracks, listening from the start again
        void restartWith (int slot)
        {
            std::vector<int> slots;
            for (const auto& r : rows) if (r.taking) slots.push_back (r.slot);
            reference = slot;
            engine().start (slots, slot);
            update();
        }
    };

    OxPlugin& plugin;
    ny::GuideButton guideButton { plugin.isLite() ? "OxLite" : "Ox", "ox-releases" };   // (0.17.3) opens the guide
    // the credits window (2026-12-24, the owner: in every app and plug-in): a click on NY | Ox opens it
    ny::CreditsMark creditsMark;
    ny::CreditsCard credits { creditsText (plugin.isLite()), creditsLook() };
    static ny::CreditsText creditsText (bool liteOne)   // (as docs/licenses.txt, which it shows too)
    {
        return { liteOne ? "OxLite" : "Ox", OX_VERSION_STRING,
                 { { "MakeASound", "by Eyal Amir: the plug-in" },
                   { "eacp", "by Eyal Amir: the window and its graphics (with miniz and {fmt} inside)" },
                   { "Miro, EADataStructures, ESIMD, ResEmbed", "by Eyal Amir: what MakeASound and eacp build on" },
#if defined (_WIN32)
                   { "VST 3 SDK", "by Steinberg Media Technologies GmbH: the VST3 format" },
#else
                   { "AudioUnitSDK", "by Apple: the Audio Unit format" },
#endif
                   { "Signalsmith Stretch, Signalsmith Linear", "by Geraint Luff / Signalsmith Audio: part of EffectsCore" },
                   { "EffectsCore, MeterViews", "NY's own: the sound and the displays" } },
#if defined (_WIN32)
                 "VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries."
#else
                 {}
#endif
               };
    }
    static ny::CreditsLook creditsLook() { ny::CreditsLook l; l.font = [] (float size, bool bold) { return uiFont (size, bold); }; return l; }
    const bool lite = plugin.isLite();   // OxLite's panel (layoutLite): Quick only, with live displays
    mv::Theme theme = lite ? liteTheme() : oxTheme();
    std::map<std::string, MakeASound::Parameter*> params;
    std::map<std::string, Synced*> controlFor;
    std::vector<std::unique_ptr<Synced>> controls;
    std::vector<Module> modules;
    Root root { *this };
    LockLayer lockLayer { *this };
    Confirm confirm { *this };
    TubeNotice tubeNotice;
    float shownCharacter = -1.0f;   // (0.17.0) the compressor's character last seen, for TUBE's first-time notice
    PresetBar presetBar { *this };
    Browser browser { *this };
    SavePrompt savePrompt { *this };
    DeletePrompt deletePrompt { *this };
    PolarityDialog polarityDialog { *this };
    AutoKey autoKey;
    SidesHint sidesHint;
    fx::SpectrumAnalyzer sidesSum { 12 };   // (the hint's dashed line)
    std::vector<float> sidesL, sidesR, sidesMix;
    PolarityKey* polarityKey = nullptr;
    // the preset in use: a factory one (index), a user one (its file), or none known; what it set everything to
    UserPresets userPresets;
    std::vector<UserPreset> userList;
    int chosenFactory = -1, seenProgram = -1, seenLoads = -1;
    std::filesystem::path chosenUser;
    std::map<std::string, float> chosenTargets;
    std::string presetCategory, presetTitle = "Custom settings";
    bool presetEdited = false;
    float width = 0, height = 0;
    float narrowWidth = 0, wideWidth = 0;   // without and with the VOICE column
    bool quickShown = true;
    std::function<void()> onResize;         // the window should take width x height
    std::vector<ui::Component*> quickColumn;
    std::unique_ptr<Toggle> quickPanelSwitch;
    Button editInFull;
    bool quickWasOn = false;

    mv::EqGraph eqGraph { theme };
    mv::DynamicsGraph compGraph { theme };
    mv::GateView gateView { theme };                       // (OxLite)
    mv::GainReductionMeter compMeter { theme };            // (OxLite)
    fx::PeakMeter compPeak;
    mv::LevelMeter inMeter { theme }, outMeter { theme }, inMeterR { theme }, outMeterR { theme };
    mv::SaturationView driveView { theme };
    mv::LoudnessView loudnessView { theme };
    Segments* levelSwitch = nullptr;   // the header's LEVEL (0.10.0)
    mv::CorrelationView phaseView { theme };
    fx::PeakMeter inPeakR, outPeakR, truePeak;
    std::unique_ptr<fx::Effect> driveCopy = fx::createEffect ("Console Drive");
    float drivePeak = 0.0f;
    mv::GainReductionMeter gateMeter { theme }, limitMeter { theme };
    // OxLite's DUCK column: in DUCK's blue, as in Ox's limiter meter
    mv::GainReductionMeter duckMeter { [] (mv::Theme t) { t.reduction = mv::GainReductionMeter {}.secondColour; return t; } (theme) };
    // (0.16.3, the owner: the displays showed sounds a bit before they were heard) everything live, read once a tick;
    // the panel draws the reading whose sound is being heard now (HeardTime)
    struct Live
    {
        std::vector<float> before, after;   // the spectra; moved: one of them has something to show
        bool moved = false, stereo = false, phaseStereo = false;
        float compDb = -120.0f, gateDb = -120.0f;   // the detectors
        float compGain = 1.0f, gateGain = 1.0f, limitGain = 1.0f, duckGain = 1.0f;   // the lowest since the last tick
        std::array<float, 2> in {}, out {};
        float driveIn = 0.0f, truePeak = 0.0f, lufsIn = -120.0f, lufsOut = -120.0f, phase = 1.0f;
        void absorb (const Live& b)   // a late timer passes over the reading before this one: its peaks still show
        {
            for (auto [mine, its] : { std::pair { &compGain, b.compGain }, { &gateGain, b.gateGain }, { &limitGain, b.limitGain }, { &duckGain, b.duckGain } })
                *mine = std::min (*mine, its);
            for (auto [mine, its] : { std::pair { &in[0], b.in[0] }, { &in[1], b.in[1] }, { &out[0], b.out[0] }, { &out[1], b.out[1] },
                                      { &driveIn, b.driveIn }, { &truePeak, b.truePeak } })
                *mine = std::max (*mine, its);
        }
    };
    ny::HeardDelay<Live> heardDelay;
    Live readLive (float seconds)
    {
        auto& strip = plugin.strip();
        Live now;
        const bool b1 = before.update (strip.beforeEq, rate(), seconds), b2 = after.update (strip.afterEq, rate(), seconds);
        now.before = before.levelsDb();
        now.after = after.levelsDb();
        now.moved = b1 || b2 || now.before.front() > fx::SpectrumAnalyzer::floorDb || now.after.front() > fx::SpectrumAnalyzer::floorDb;
        auto detector = [&] (Section section)
        {
            auto* view = dynamic_cast<fx::DynamicsView*> (&strip.effect (section));
            return view != nullptr ? view->detectorDb() : -120.0f;
        };
        now.compDb = detector (compressor);
        now.gateDb = detector (gate);
        now.compGain = strip.effect (compressor).takeLowestGain();
        now.gateGain = strip.effect (gate).takeLowestGain();
        now.limitGain = strip.effect (limiter).takeLowestGain();
        now.duckGain = strip.effect (duck).takeLowestGain();
        now.stereo = strip.channelCount() > 1;
        for (int c = 0; c < 2; ++c)
        {
            now.in[(size_t) c] = strip.takeInputPeak (c);
            now.out[(size_t) c] = strip.takeOutputPeak (c);
        }
        now.driveIn = dynamic_cast<fx::DriveView*> (&strip.effect (drive))->takeInputPeak();
        now.truePeak = strip.loudness.takeTruePeak();
        now.lufsOut = strip.loudness.shortTermLufs();
        now.lufsIn = strip.inputLoudness.shortTermLufs();
        now.phase = strip.correlation.correlation();
        now.phaseStereo = strip.correlation.isStereo();
        return now;
    }
    fx::SpectrumAnalyzer before { 12 }, after { 12 };
    fx::PeakMeter inPeak, outPeak, gatePeak, limitPeak, duckPeak;
    // copies of the effects the displays draw from (their settings copied from the parameters; never processed)
    std::unique_ptr<fx::Effect> filtersCopy = fx::createEffect ("Channel EQ"), eqCopy = fx::createEffect ("Channel EQ"),
                                compCopy = fx::createEffect ("Channel Compressor");
    double drawnFrom = -1.0;   // the parameters' fingerprint the curves were last built from
    std::string latencyText;
    // OxLite's REDUCTION meters: GATE, COMP, LIM, and (0.14.0, the owner) DUCK beside them while it is on
    float reductionTop = 0, reductionBottom = 0;
    bool duckColumn = true;
    void placeReductions (bool withDuck)
    {
        if (withDuck == duckColumn) return;
        duckColumn = withDuck;
        const float L = cheekW + margin;
        mv::GainReductionMeter* reductions[] { &gateMeter, &compMeter, &limitMeter, &duckMeter };
        const int count = withDuck ? 4 : 3;
        // (four: from closer to the level meters, to the separator)
        const float x0 = withDuck ? 60.0f : 70.0f, step = withDuck ? 26.0f : 30.0f, w = withDuck ? 22.0f : 24.0f;
        for (int i = 0; i < count; ++i)
            reductions[i]->setBounds ({ L + x0 + (float) i * step, reductionTop, w, reductionBottom - reductionTop });
        duckMeter.setVisible (withDuck);
    }
    std::string latencyNote = "0 ms";   // OxLite's LIMITER row: the latency now
    std::optional<eacp::Threads::Timer> timer;
    // keys the panel does not use (the space bar) go on to the music app (2026-12-14, the owner)
    MakeASound::Editor* editor = nullptr;
    HostKeys hostKeys { *this };

    // Only SAVE's name field types; every other key is the host's (its transport, its shortcuts)
    void keyDown (const eacp::Graphics::KeyEvent& key) override { handKey (key, true); }
    void keyUp (const eacp::Graphics::KeyEvent& key) override { handKey (key, false); }
    void handKey (const eacp::Graphics::KeyEvent& key, bool down)
    {
        if (down ? credits.keyDown (key) : credits.keyUp (key)) return;   // (Esc while the credits window is open)
        if (savePrompt.isVisible())
        {
            if (down) ui::ComponentHost::keyDown (key); else ui::ComponentHost::keyUp (key);
            return;
        }
        if (! ((editor != nullptr && editor->forwardUnhandledKey (key)) || hostKeys.pass (key)))
            passKeyOn();
    }

    explicit Page (OxPlugin& p) : plugin (p)
    {
        setBackgroundColour (colour::panel);
        plugin.params.forEach ([this] (MakeASound::Parameter& param, std::string_view id, std::string_view, bool, bool, auto)
                               { params[std::string (id)] = &param; });
        before.setTilt (3.0f); after.setTilt (3.0f);   // pink noise reads flat
        before.setFallRate (36.0f); after.setFallRate (36.0f);
        sidesSum.setTilt (3.0f); sidesSum.setFallRate (36.0f);
        gatePeak.setFallRate (40.0f); limitPeak.setFallRate (40.0f); duckPeak.setFallRate (40.0f);
        if (lite) layoutLite(); else layout();
        setRootComponent (root);
        root.addAndMakeVisible (lockLayer);
        root.addAndMakeVisible (presetBar);
        root.addAndMakeVisible (guideButton);
        guideButton.font = [] (float size) { return uiFont (size, true); };
        for (ui::Component* c : { (ui::Component*) &confirm, (ui::Component*) &tubeNotice, (ui::Component*) &browser, (ui::Component*) &savePrompt,
                                  (ui::Component*) &deletePrompt, (ui::Component*) &polarityDialog })
        {
            root.addChildComponent (*c);
            c->setVisible (false);
        }
        root.addAndMakeVisible (creditsMark);
        creditsMark.setBounds ({ cheekW + margin, 4, 112, 40 });   // over NY | OX
        creditsMark.onClick = [this] { credits.open(); };
        root.addChildComponent (credits);   // last: in front of everything
        userList = userPresets.list();
        quickShown = ! on ("Panel/Quick panel");
        if (lite) { quickShown = false; showQuickColumn (true); }   // (OxLite: its one size; places the overlays)
        else showQuickColumn (! quickShown);
        refresh (true, 0.0f);
    }
    ~Page() override { timer.reset(); }

    void startTimer() { timer.emplace ([this] { refresh (false, 1.0f / 30.0f); }, 33); }
    void stopTimer() { timer.reset(); }

    Link link (const std::string& path)
    {
        auto it = params.find (path);
        return { &plugin, it == params.end() ? nullptr : it->second, quickSlotOf (path) };
    }
    template <typename T, typename... A>
    T& add (const std::string& path, Rect r, A&&... args)
    {
        auto c = std::make_unique<T> (link (path), std::forward<A> (args)...);
        auto& ref = *c;
        root.addAndMakeVisible (ref);
        ref.setBounds (r);
        controlFor[path] = &ref;
        controls.push_back (std::move (c));
        return ref;
    }
    Knob& knob (const std::string& path, const std::string& label, float x, float y) { return add<Knob> (path, { x, y, kW, kH }, label); }
    Toggle& toggle (const std::string& path, const std::string& caption, Rect r, const std::string& onText = {})
    {
        auto& t = add<Toggle> (path, r, caption);
        t.onText = onText;
        return t;
    }
    // (0.15.0) Ø (two halves on a stereo track) and AUTO
    void polarityKeys (Rect keyArea, Rect autoArea)
    {
        auto c = std::make_unique<PolarityKey> (link ("Input/Polarity invert"), link ("Input/Polarity side"));
        polarityKey = c.get();
        root.addAndMakeVisible (*c);
        constexpr float p = PolarityKey::pad;
        c->setBounds ({ keyArea.x - p, keyArea.y - p, keyArea.w + 2 * p, keyArea.h + 2 * p });
        c->stereo = [this] { return plugin.channels() >= 2; };
        c->unsure = [this] { return plugin.polarityMark().unsure; };
        c->glow = [this] { return fixingHalf(); };
        c->onManual = [this] { plugin.notePolarityManual(); };
        c->onHalf = [this] (int h) { flipHalf (h); };
        controlFor["Input/Polarity invert"] = c.get();
        controlFor["Input/Polarity side"] = c.get();
        controls.push_back (std::move (c));
        root.addAndMakeVisible (autoKey);
        autoKey.setBounds (autoArea);
        autoKey.textSize = autoArea.w < 28 ? 7.5f : 8.5f;
        autoKey.usable = [this] { return plugin.autoPolarity().available(); };
        autoKey.marked = [this] { return plugin.polarityMark().automatic; };
        autoKey.onClick = [this] { openPolarityDialog(); };
        sidesHint.onFix = [this] { if (const int h = fixingHalf()) flipHalf (h); };
    }
    // the half that would fix the sides check's mark: 0 none; a one-side flip that turned the sides: that half (off);
    // sides upside down: R (either half fixes the track itself; AUTO's dialog picks against the other mics)
    int fixingHalf()
    {
        const int mark = plugin.channels() >= 2 ? plugin.sidesMark() : 0;
        if (mark == 0) return 0;
        const int s = (int) link ("Input/Polarity side").plain();
        return mark == 2 && link ("Input/Polarity invert").plain() >= 0.5f && s == 1 ? 1 : 2;
    }
    // a click on a half: that side's flip on or off (both on = the whole track; none = off, side back to Both)
    void flipHalf (int h)
    {
        auto inv = link ("Input/Polarity invert"), side = link ("Input/Polarity side");
        const bool on = inv.plain() >= 0.5f;
        const int s = (int) side.plain();
        bool l = on && s != 2, r = on && s != 1;
        if (h == 1) l = ! l; else r = ! r;
        const int next = l && r ? 0 : l ? 1 : r ? 2 : 0;
        side.setOnce (side.param->toNormalized ((float) next));
        inv.setOnce (l || r ? 1.0f : 0.0f);
        plugin.notePolarityManual();
        for (auto& c : controls) c->sync();
    }
    // the EQ display's hint (option D): only while the sides check marks this stereo track
    void updateSidesHint (float seconds)
    {
        constexpr int n = 4096;   // (sidesSum's FFT size)
        const int half = fixingHalf();
        if ((int) sidesL.size() != n) { sidesL.assign (n, 0.0f); sidesR.assign (n, 0.0f); sidesMix.assign (n, 0.0f); }
        if (half == 0 || plugin.readSides (sidesL.data(), sidesR.data(), n) != n)
        {
            if (eqGraph.hintShown()) { eqGraph.clearHint(); sidesSum.reset(); }
            if (sidesHint.isVisible()) { sidesHint.setVisible (false); root.repaint(); }
            return;
        }
        // the display's spectrum is (L + R) / 2 after the trim and the flips; with one side more flipped it would be
        // (L - R) / 2 of the same
        const float trim = fx::dbToGain (link ("Input/Trim").plain());
        const bool on = link ("Input/Polarity invert").plain() >= 0.5f;
        const int s = (int) link ("Input/Polarity side").plain();
        const float sl = on && s != 2 ? -1.0f : 1.0f, sr = on && s != 1 ? -1.0f : 1.0f;
        for (int i = 0; i < n; ++i) sidesMix[(size_t) i] = 0.5f * trim * (sl * sidesL[(size_t) i] - sr * sidesR[(size_t) i]);
        sidesSum.analyse (sidesMix.data(), rate(), seconds);
        // the band: up to 2 kHz, where that is 4 dB or more above what the track adds up to now
        const auto& f = before.frequencies();
        const auto& now = before.levelsDb();
        const auto& fixed = sidesSum.levelsDb();
        float lo = 0.0f, hi = 0.0f;
        for (size_t i = 0; i < f.size() && i < now.size() && i < fixed.size() && f[i] <= 2000.0f; ++i)
            if (fixed[i] > fx::SpectrumAnalyzer::floorDb + 6.0f && fixed[i] - now[i] >= 4.0f) { if (lo == 0.0f) lo = f[i]; hi = f[i]; }
        eqGraph.setHint (lo, hi, f, fixed);
        const bool undo = on && s == half;
        if (! sidesHint.isVisible() || sidesHint.side != half || sidesHint.undo != undo)
        {
            sidesHint.side = half;
            sidesHint.undo = undo;
            const auto g = eqGraph.getBounds();
            const auto r = eqGraph.plotArea();
            const float w = sidesHint.width();
            const float x0 = lo > 0.0f ? eqGraph.frequency.toX (lo, r.x, r.w) + 4.0f : r.x + 4.0f;
            sidesHint.setBounds ({ g.x + std::clamp (x0, r.x + 2.0f, r.right() - w - 2.0f), g.y + r.y + 2.0f, w, SidesHint::h + 6 });
            sidesHint.setVisible (true);
            sidesHint.toFront();   // (above the display; the overlays stay above it)
            for (ui::Component* c : { (ui::Component*) &lockLayer, (ui::Component*) &presetBar, (ui::Component*) &confirm, (ui::Component*) &tubeNotice,
                                      (ui::Component*) &browser, (ui::Component*) &savePrompt, (ui::Component*) &deletePrompt, (ui::Component*) &polarityDialog })
                if (c->isVisible()) c->toFront();
            sidesHint.repaint();
            root.repaint();
        }
    }
    void openPolarityDialog()
    {
        browser.setVisible (false);
        polarityDialog.open();
    }
    Module& module (const std::string& title, Rect r, const std::string& section = {})
    {
        modules.push_back ({ title, r, nullptr });
        if (! section.empty())
            modules.back().light = &add<SectionLight> (section + "/On", { r.right() - 52, r.y + 4, 44, 16 });
        return modules.back();
    }

    // ---------------------------------------------------------------- layout: two rows in signal order
    void layout()
    {
        const float rowA = headerH, hA = titleH + 4 + 190 + 8 + 16 + kH + 8;
        const float rowB = rowA + hA + gap, hB = titleH + 6 + 3 * kH + 8;
        // bottom row widths set the window's
        // (the window, VOICE column shown, must fit a 14" MacBook's 1512 x 982 points with room to spare: <= 1490 wide)
        constexpr float compW = 240;   // the compressor's display
        const float wGate = pad + 4 * kW + 10 + 28 + pad, wComp = pad + compW + 10 + 3 * kW + pad, wDrive = pad + 2 * kW + pad;
        const float wLimit = pad + 3 * kW + 10 + 28 + pad, wOut = pad + kW + 8 + 46 + pad;
        narrowWidth = cheekW + margin + wGate + wComp + wDrive + wLimit + wOut + 4 * gap + margin + cheekW;
        constexpr float faderW = 34, wQuick = pad + 3 * faderW + pad;
        wideWidth = narrowWidth + wQuick + gap;
        width = narrowWidth;
        height = rowB + hB + margin;
        const float contentRight = narrowWidth - cheekW - margin;

        // The grid. A knob cell (kH) is: ring 13..47 (centre 30), label line 54..66, value line 69..83 (centre 76).
        // A switch (32 high: caption 12, pill 20 centred 22 below its top) sits LOWER (caption on the label line, pill
        // on the value line: top = cell + 54) or UPPER (pill on the ring's centre: top = cell + 8). A small display
        // fills a cell from 10 to 83; a meter runs from the first row's 10 to the last row's value line.
        auto lower = [] (float cell) { return cell + 54.0f; };
        auto upper = [] (float cell) { return cell + 8.0f; };
        constexpr float sw = 32, dispTop = 10, dispBottom = 86;   // (86: a lower switch's pill bottom)

        // ---- row A: INPUT | FILTERS | EQUALISER
        const float cyA = rowA + titleH + 6;     // the caption line
        const float knobsA = cyA + 36;           // the first knob row (FILTERS: 3 rows to the row's foot)
        float x = cheekW + margin;
        const float wIn = 86;
        module ("INPUT", { x, rowA, wIn, hA });
        captions.push_back ({ "POLARITY", { x + pad, cyA, wIn - 2 * pad, 14 } });
        polarityKeys ({ x + 6, cyA + 16, 46, 20 }, { x + 55, cyA + 16, 25, 20 });   // (0.15.0: Ø L | Ø R and AUTO)
        knob ("Input/Trim", "TRIM", x + (wIn - kW) * 0.5f, knobsA);
        root.addAndMakeVisible (inMeter);
        root.addAndMakeVisible (inMeterR);
        inMeter.caption = "L"; inMeterR.caption = "R"; inMeterR.showScale = false;
        {
            const float top = knobsA + kH + dispTop, bottom = knobsA + 2 * kH + dispBottom - 1;
            inMeter.setBounds ({ x + 14, top, 30, bottom - top });
            inMeterR.setBounds ({ x + 14 + 32, top, 12, bottom - top });
        }
        x += wIn + gap;

        const float wF = pad + 2 * kW + 12 + pad;
        module ("FILTERS", { x, rowA, wF, hA }, "Filters");
        for (int col = 0; col < 2; ++col)
        {
            const std::string f = col == 0 ? "HPF" : "LPF";
            const float cx = x + pad + (float) col * (kW + 12);
            captions.push_back ({ col == 0 ? "HIGH-PASS" : "LOW-PASS", { cx, cyA, kW + 4, 14 } });
            toggle ("Filters/" + f, "", { cx + 8, cyA + 16, kW - 16, 20 }, "ON");
            knob ("Filters/" + f + " frequency", "FREQ", cx, knobsA);
            knob ("Filters/" + f + " type", "SLOPE", cx, knobsA + kH);
            knob ("Filters/" + f + " resonance", "RESO", cx, knobsA + 2 * kH);
        }
        separators.push_back ({ x + pad + kW + 6, cyA, 1, knobsA + 3 * kH - cyA });
        x += wF + gap;

        const float wEq = contentRight - x;
        module ("EQUALISER", { x, rowA, wEq, hA }, "EQ");
        const float eqKnobs = knobsA + 2 * kH;          // its knobs: the filters' last row
        const float bandCaption = eqKnobs - 18;
        root.addAndMakeVisible (eqGraph);
        eqGraph.setBounds ({ x + pad, cyA, wEq - 2 * pad, bandCaption - 6 - cyA });
        root.addChildComponent (sidesHint);
        sidesHint.setVisible (false);   // (shown by updateSidesHint)
        const char* bandNames[] = { "LOW", "LOW-MID", "HIGH-MID", "HIGH" };
        const char* bandIds[] = { "Low", "Low-mid", "High-mid", "High" };
        float bx = x + pad;
        for (int b = 0; b < 4; ++b)
        {
            const std::string id = bandIds[b];
            captions.push_back ({ bandNames[b], { bx, bandCaption, 3 * kW - 54, 14 } });
            if (b == 0 || b == 3) toggle ("EQ/" + id + " shape", "", { bx + 3 * kW - 50, bandCaption - 2, 50, 18 });
            knob ("EQ/" + id, "GAIN", bx, eqKnobs);
            knob ("EQ/" + id + " frequency", "FREQ", bx + kW, eqKnobs);
            knob ("EQ/" + id + " Q", "Q", bx + 2 * kW, eqKnobs);
            separators.push_back ({ bx + 3 * kW + 6, bandCaption, 1, eqKnobs + kH - bandCaption });
            bx += 3 * kW + 12;
        }
        captions.push_back ({ "OPTIONS", { bx, bandCaption, 3 * kW, 14 } });
        knob ("EQ/Channels", "CHANNELS", bx, eqKnobs);
        knob ("EQ/Q style", "Q STYLE", bx + kW, eqKnobs);
        {
            knob ("Panel/Analyser", "ANALYSER", bx + 2 * kW, eqKnobs);   // (a panel setting, not automatable)
        }
        knob ("EQ/Output", "OUTPUT", bx + 3 * kW, eqKnobs);

        // ---- row B: GATE | COMPRESSOR | DRIVE | LIMITER | OUTPUT (three knob rows)
        x = cheekW + margin;
        const float r1 = rowB + titleH + 6, r2 = r1 + kH, r3 = r2 + kH;
        auto grMeter = [&] (mv::GainReductionMeter& m, float mx)
        {
            // its number on the last row's label line, "GR" on its value line
            root.addAndMakeVisible (m);
            m.caption = "GR";
            m.setBounds ({ mx, r1 + dispTop, 28, (lower (r3) - 1) - (r1 + dispTop) + 30 });
        };

        module ("GATE", { x, rowB, wGate, hB }, "Gate");
        const std::array<std::pair<const char*, const char*>, 9> gateKnobs { { { "Threshold", "THRESH" }, { "Range", "RANGE" },
            { "Ratio", "RATIO" }, { "Hysteresis", "HYST" }, { "Attack", "ATTACK" }, { "Hold", "HOLD" }, { "Release", "RELEASE" },
            { "Key high-pass", "KEY HPF" }, { "Key low-pass", "KEY LPF" } } };
        for (int i = 0; i < 9; ++i)
            knob (std::string ("Gate/") + gateKnobs[(size_t) i].first, gateKnobs[(size_t) i].second, x + pad + (float) (i % 4) * kW, r1 + (float) (i / 4) * kH);
        toggle ("Gate/Mode", "MODE", { x + pad + kW + 3, lower (r3), kW - 6, sw });
        toggle ("Gate/Key", "KEY", { x + pad + 2 * kW + 3, lower (r3), kW - 6, sw });
        toggle ("Gate/Listen", "LISTEN", { x + pad + 3 * kW + 3, lower (r3), kW - 6, sw });
        grMeter (gateMeter, x + pad + 4 * kW + 10);
        x += wGate + gap;

        module ("COMPRESSOR", { x, rowB, wComp, hB }, "Compressor");
        root.addAndMakeVisible (compGraph);
        compGraph.minHistoryWidth = 62;
        compGraph.setBounds ({ x + pad, r1 + dispTop, compW, lower (r3) - 8 - (r1 + dispTop) });
        const std::array<std::pair<const char*, const char*>, 5> compSwitches { { { "Auto release", "AUTO REL" },
            { "Detector", "DETECT" }, { "Character", "CHAR" }, { "Sidechain", "KEY" }, { "Auto makeup", "AUTO GAIN" } } };
        for (int i = 0; i < 5; ++i)
        {
            auto& t = toggle (std::string ("Compressor/") + compSwitches[(size_t) i].first, compSwitches[(size_t) i].second,
                              { x + pad + (float) i * compW / 5.0f, lower (r3), compW / 5.0f - 2, sw });
            if (i == 0 || i == 4) t.onText = "ON";
        }
        const std::array<std::pair<const char*, const char*>, 9> compKnobs { { { "Threshold", "THRESH" }, { "Ratio", "RATIO" },
            { "Knee", "KNEE" }, { "Attack", "ATTACK" }, { "Release", "RELEASE" }, { "Makeup", "MAKEUP" }, { "Mix", "MIX" },
            { "Sidechain high-pass", "SC HPF" }, { "Stereo link", "LINK" } } };
        for (int i = 0; i < 9; ++i)
            knob (std::string ("Compressor/") + compKnobs[(size_t) i].first, compKnobs[(size_t) i].second,
                  x + pad + compW + 10 + (float) (i % 3) * kW, r1 + (float) (i / 3) * kH);
        x += wComp + gap;

        module ("DRIVE", { x, rowB, wDrive, hB }, "Drive");
        knob ("Drive/Drive", "DRIVE", x + pad, r1);
        knob ("Drive/Character", "COLOUR", x + pad + kW, r1);
        knob ("Drive/Output", "OUTPUT", x + pad, r2);
        knob ("Drive/Mix", "MIX", x + pad + kW, r2);
        root.addAndMakeVisible (driveView);
        driveView.setBounds ({ x + pad, r3 + dispTop, 2 * kW, dispBottom - dispTop });
        x += wDrive + gap;

        module ("LIMITER", { x, rowB, wLimit, hB }, "Limiter");
        knob ("Limiter/Gain", "GAIN", x + pad, r1);
        knob ("Limiter/Ceiling", "CEILING", x + pad + kW, r1);
        knob ("Limiter/Release", "RELEASE", x + pad + 2 * kW, r1);
        knob ("Limiter/Look-ahead", "LOOK-AHEAD", x + pad, r2);
        // DUCK (0.14.0, the owner's choice of option A): in the limiter's middle row, just before it in the chain (Duck:
        // after the drive, before the limiter); MODE one cell wide with the latency it adds under it
        toggle ("Duck/On", "DUCK", { x + pad + kW + 3, upper (r2), kW - 6, sw }, "ON");
        auto& limiterMode = toggle ("Limiter/Mode", "MODE", { x + pad + kW + 3, lower (r2), kW - 6, sw + 12 });
        limiterMode.note = [this] { return latencyNote == "0 ms" ? std::string ("no delay") : latencyNote + " delay"; };
        knob ("Duck/Depth", "DUCK DEPTH", x + pad + 2 * kW, r2);
        toggle ("Limiter/Auto release", "AUTO REL", { x + pad + 3, upper (r3), kW - 6, sw }, "ON");
        toggle ("Limiter/Style", "STYLE", { x + pad + 3, lower (r3), kW - 6, sw });
        root.addAndMakeVisible (loudnessView);
        loudnessView.setBounds ({ x + pad + kW + 4, r3 + dispTop, 2 * kW - 8, dispBottom - dispTop });
        grMeter (limitMeter, x + pad + 3 * kW + 10);
        limitMeter.rangeDb = 12.0f;
        x += wLimit + gap;

        module ("OUTPUT", { x, rowB, wOut, hB });
        knob ("Output/Width", "WIDTH", x + pad, r1);
        knob ("Output/Level", "LEVEL", x + pad, r2);
        root.addAndMakeVisible (phaseView);
        phaseView.setBounds ({ x + pad - 2, r3 + dispTop, kW + 4, 38 });
        toggle ("Routing/Order", "ORDER", { x + pad - 2, lower (r3), kW + 4, sw });
        root.addAndMakeVisible (outMeter);
        root.addAndMakeVisible (outMeterR);
        outMeter.caption = "L"; outMeterR.caption = "R"; outMeterR.showScale = false;
        {
            // the caption ("L") on the last row's value line
            const float top = r1 + dispTop, bottom = r3 + 76 + 6;
            outMeter.setBounds ({ x + pad + kW + 6, top, 30, bottom - top });
            outMeterR.setBounds ({ x + pad + kW + 6 + 32, top, 12, bottom - top });
        }

        // ---- VOICE: a column on the right of both rows (shown or hidden: Panel/Voice panel)
        {
            const float vx = contentRight + gap, top = rowA, bottom = rowB + hB;
            modules.push_back ({ "QUICK", { vx, top, wQuick, bottom - top }, nullptr, true });
            auto& onSwitch = toggle ("Quick/On", "", { vx + pad + 4, cyA + 16, wQuick - 2 * pad - 8, 20 }, "ON");
            onSwitch.offText = "OFF";
            onSwitch.big = true;
            quickColumn.push_back (&onSwitch);
            // the mode: four buttons in two rows from the first knob row's ring (Bass, added last, shown before Drums)
            {
                using I = ModeButton::Icon;
                struct M { int choice; const char* label; I icon; };
                const M modes[] { { 0, "VOICE", I::voice }, { 1, "GUITARS", I::guitar }, { 3, "BASS", I::bass }, { 2, "DRUMS", I::drums },
                                  { 4, "MIX", I::mix } };
                const float bw = (wQuick - 2 * pad - 4) * 0.5f, bh = 36;
                for (int i = 0; i < 5; ++i)   // (0.12.0: MIX alone on a third row, full width)
                {
                    const Rect r { vx + pad + (float) (i % 2) * (bw + 4), upper (knobsA) + (float) (i / 2) * (bh + 4), i == 4 ? 2 * bw + 4 : bw, bh };
                    quickColumn.push_back (&add<ModeButton> ("Quick/Mode", r, modes[i].choice, modes[i].label, modes[i].icon));
                }
            }
            const char* names[] = { "Gate", "Comp", "Gain" };
            const char* labels[] = { "GATE", "COMP", "GAIN" };
            // names under the mode buttons, values on the last row's label line
            // (0.10.0: 36 shorter, SPEED under them; 0.12.0: a third row of modes above, LIMITER under SPEED; 0.12.1:
            // COMP KEY under LIMITER; 0.14.0: DUCK under COMP KEY)
            const float fTop = upper (knobsA) + 3 * 36 + 2 * 4 + 12, fBottom = r3 + 66 - 4 * 36 - 6;
            for (int i = 0; i < 3; ++i)
            {
                auto& fader = add<Fader> (std::string ("Quick/") + names[i], { vx + pad + (float) i * faderW, fTop, faderW, fBottom - fTop }, labels[i]);
                fader.onTouch = [this, i] (bool held) { touchQuickFader (i, held); };
                quickColumn.push_back (&fader);
            }
            {
                auto& speed = add<Segments> ("Quick/Speed", { vx + pad, fBottom + 4, wQuick - 2 * pad, 32 }, "SPEED",
                                             std::vector<std::string> { "FAST", "NORM", "SLOW" }, 0.0f);
                speed.fontSize = 8.5f;
                quickColumn.push_back (&speed);
                auto& lim = add<Segments> ("Quick/Limiter", { vx + pad, fBottom + 40, wQuick - 2 * pad, 32 }, "LIMITER",
                                           std::vector<std::string> { "ZERO", "FAST", "BRICK" }, 0.0f);
                lim.fontSize = 8.5f;
                quickColumn.push_back (&lim);
                auto& key = add<Segments> ("Quick/Comp key", { vx + pad, fBottom + 76, wQuick - 2 * pad, 32 }, "COMP KEY (Hz)",
                                           std::vector<std::string> { "AUTO", "125", "250", "500" }, 0.0f);
                key.fontSize = 8.5f;
                quickColumn.push_back (&key);
                // DUCK (0.14.0, the owner): the Duck section while Quick is on
                auto& duck = add<Segments> ("Quick/Duck", { vx + pad, fBottom + 112, wQuick - 2 * pad, 32 }, "DUCK (dB)",
                                            std::vector<std::string> { "OFF", "3", "6", "9" }, 0.0f);
                duck.fontSize = 8.5f;
                quickColumn.push_back (&duck);
            }
            editInFull.text = "EDIT IN FULL";
            editInFull.usable = [this] { return plugin.quickActive(); };
            editInFull.onClick = [this] { confirm.setVisible (true); confirm.toFront(); };
            root.addAndMakeVisible (editInFull);
            editInFull.setBounds ({ vx + pad, lower (r3) + 12, wQuick - 2 * pad, 20 });
            quickColumn.push_back (&editInFull);
        }
        // the header's LEVEL switch (0.10.0), placed with the preset bar (showQuickColumn)
        levelSwitch = &add<Segments> ("Output/Level mode", { 0, 0, 10, 10 }, "LEVEL", std::vector<std::string> { "MATCH", "LIFT" }, 40.0f);
        // the header's switch that shows or hides it
        quickPanelSwitch = std::make_unique<Toggle> (link ("Panel/Quick panel"), "");
        quickPanelSwitch->onText = "HIDE QUICK";
        quickPanelSwitch->offText = "SHOW QUICK";
        quickPanelSwitch->neverLit = true;
        root.addAndMakeVisible (*quickPanelSwitch);
        controlFor["Panel/Quick panel"] = quickPanelSwitch.get();

        connectGraphs();
    }

    // ---------------------------------------------------------------- OxLite's layout (0.9.0, the owner's approved
    // mockup): presets | the four modes | level and reduction meters beside the three faders | the spectrum, full
    // width | the gate's view, the compressor's curve, loudness and phase. 424 x 780, one size (0.10.0: SPEED under the
    // faders, LEVEL in the header).
    void layoutLite()
    {
        constexpr float W = 424, H = 850;
        narrowWidth = wideWidth = width = W;
        height = H;
        const float L = cheekW + margin, R = W - cheekW - margin, cw = R - L;
        // the modes: one row of four
        modules.push_back ({ "", { L, 78, cw, 52 }, nullptr, false, true });
        {
            using I = ModeButton::Icon;
            struct M { int choice; const char* label; I icon; };
            const M modes[] { { 0, "VOICE", I::voice }, { 1, "GUITARS", I::guitar }, { 3, "BASS", I::bass }, { 2, "DRUMS", I::drums },
                              { 4, "MIX", I::mix } };
            const float bw = (cw - 16 - 4 * 6) / 5;
            for (int i = 0; i < 5; ++i)
                add<ModeButton> ("Quick/Mode", { L + 8 + (float) i * (bw + 6), 84, bw, 40 }, modes[i].choice, modes[i].label, modes[i].icon);
        }
        // meters and faders
        const float mTop = 138, mH = 374, fH = 234, top = mTop + 34, bottom = mTop + fH + 6;
        modules.push_back ({ "", { L, mTop, cw, mH }, nullptr, false, true });
        captions.push_back ({ "LEVEL", { L + 10, mTop + 10, 60, 12 } });
        captions.push_back ({ "REDUCTION", { L + 72, mTop + 10, 90, 12 } });
        for (auto* m : { &outMeter, &outMeterR }) root.addAndMakeVisible (*m);
        outMeter.caption = "L"; outMeterR.caption = "R"; outMeterR.showScale = false;
        outMeter.setBounds ({ L + 6, top, 30, bottom - top + 3 });
        outMeterR.setBounds ({ L + 6 + 32, top, 12, bottom - top + 3 });   // (+3: room for the R's leg)
        mv::GainReductionMeter* reductions[] { &gateMeter, &compMeter, &limitMeter, &duckMeter };
        const char* names[] { "GATE", "COMP", "LIM", "DUCK" };
        for (int i = 0; i < 4; ++i)
        {
            root.addAndMakeVisible (*reductions[i]);
            reductions[i]->caption = names[i];
        }
        duckMeter.rangeDb = 12.0f;
        reductionTop = top;
        reductionBottom = bottom;
        placeReductions (false);
        separators.push_back ({ L + 164, mTop + 10, 1, fH });
        // (0.15.0) LEVEL 22 points narrower, so Ø and AUTO fit between it and the title
        levelSwitch = &add<Segments> ("Output/Level mode", { R - 130, 13, 130, 22 }, "LEVEL", std::vector<std::string> { "MATCH", "LIFT" }, 38.0f);
        polarityKeys ({ R - 130 - 78, 14, 44, 20 }, { R - 130 - 31, 14, 25, 20 });
        {
            const char* params[] { "Gate", "Comp", "Gain" };
            const char* labels[] { "GATE", "COMP", "GAIN" };
            const float fx0 = L + 170, fw = (R - 6 - fx0) / 3;
            for (int i = 0; i < 3; ++i)
            {
                auto& fader = add<Fader> (std::string ("Quick/") + params[i], { fx0 + (float) i * fw, mTop + 10, fw, fH }, labels[i]);
                fader.onTouch = [this, i] (bool held) { touchQuickFader (i, held); };
            }
            // SPEED and (0.12.0) LIMITER, full width under the meters and faders; LIMITER says the latency it adds
            add<Segments> ("Quick/Speed", { L + 10, mTop + mH - 122, R - L - 18 - 64, 22 }, "SPEED",
                           std::vector<std::string> { "FAST", "NORMAL", "SLOW" }, 64.0f);
            auto& lim = add<Segments> ("Quick/Limiter", { L + 10, mTop + mH - 92, R - L - 18, 22 }, "LIMITER",
                                       std::vector<std::string> { "ZERO", "FAST", "BRICKWALL" }, 64.0f);
            lim.noteW = 64;
            lim.note = [this] { return latencyNote; };
            // COMP KEY (0.12.1, the owner): what COMP listens to (AUTO: the mode's own)
            add<Segments> ("Quick/Comp key", { L + 10, mTop + mH - 62, R - L - 18 - 64, 22 }, "COMP KEY",
                           std::vector<std::string> { "AUTO", "125 Hz", "250 Hz", "500 Hz" }, 64.0f);
            // DUCK (0.14.0, the owner): turned down while the sidechain plays (a bass under the kick)
            add<Segments> ("Quick/Duck", { L + 10, mTop + mH - 32, R - L - 18 - 64, 22 }, "DUCK",
                           std::vector<std::string> { "OFF", "3 dB", "6 dB", "9 dB" }, 64.0f);
        }
        // TONE (0.12.0, the owner): the spectrum with the filters' and EQ's curve and their points (H, 1-4, L: drag a
        // point; the wheel: its width; double-click: back), and DRIVE (amount, character) under it. Every setting the
        // presets make is in sight and can be changed
        const float tTop = 520, tH = 172;
        modules.push_back ({ "TONE", { L, tTop, cw, tH } });
        root.addAndMakeVisible (eqGraph);
        eqGraph.setBounds ({ L + 4, tTop + titleH + 4, cw - 8, tH - titleH - 8 - 34 });
        root.addChildComponent (sidesHint);
        sidesHint.setVisible (false);   // (shown by updateSidesHint)
        {
            const float y = tTop + tH - 32;
            auto& amount = add<HSlider> ("Drive/Drive", { L + 10, y, 164, 22 }, "DRIVE", 46.0f, 30.0f);
            amount.active = [this] { return on ("Drive/On"); };
            amount.onSet = [this]
            {
                const bool wanted = link ("Drive/Drive").plain() > 0.05f;
                if (on ("Drive/On") != wanted) link ("Drive/On").setOnce (wanted ? 1.0f : 0.0f);
            };
            auto& character = add<Segments> ("Drive/Character", { L + 182, y, R - L - 190, 22 }, "",
                                             std::vector<std::string> { "CONSOLE", "TUBE", "TAPE", "IRON" }, 0.0f);
            character.fontSize = 8.5f;
        }
        // gate, compressor, loudness and phase
        const float dTop = 700, dH = 140, dw = (cw - 16) / 3;
        modules.push_back ({ "GATE", { L, dTop, dw, dH } });
        modules.push_back ({ "COMP", { L + dw + 8, dTop, dw, dH } });
        modules.push_back ({ "OUTPUT", { L + 2 * (dw + 8), dTop, dw, dH } });
        root.addAndMakeVisible (gateView);
        gateView.setBounds ({ L + 6, dTop + titleH + 6, dw - 12, dH - titleH - 12 });
        root.addAndMakeVisible (compGraph);
        compGraph.minHistoryWidth = 24;
        compGraph.setBounds ({ L + dw + 14, dTop + titleH + 6, dw - 12, dH - titleH - 12 });
        root.addAndMakeVisible (loudnessView);
        loudnessView.setBounds ({ L + 2 * (dw + 8) + 6, dTop + titleH + 4, dw - 12, 68 });   // (68: its number clears its title)
        root.addAndMakeVisible (phaseView);
        phaseView.setBounds ({ L + 2 * (dw + 8) + 8, dTop + titleH + 76, dw - 16, 36 });
        connectGraphs();
    }

    // the window with or without the VOICE column (the host is asked to resize it)
    void showQuickColumn (bool shown)
    {
        if (shown == quickShown) return;
        quickShown = shown;
        width = shown ? wideWidth : narrowWidth;
        for (auto* c : quickColumn) c->setVisible (shown);
        if (lite)   // OxLite: the preset bar on a line of its own, the browser under it
        {
            presetBar.setBounds ({ cheekW + margin, 48, width - 2 * (cheekW + margin) - 25, 22 });
            guideButton.setBounds ({ width - cheekW - margin - 18, 50, 18, 18 });   // (0.17.3)
            browser.maxHeight = height - 84;
            browser.setBounds ({ cheekW + margin, 74, width - 2 * (cheekW + margin) + 4, browser.maxHeight });
        }
        else
        {
        // its right edge on the EQUALISER's, the QUICK column shown or not
        const float switchRight = narrowWidth - cheekW - margin;
        // (0.14.0, the owner: everything in the header centred on the title's height, headerMid; the latency moved
        // from under the preset bar into the row, between LEVEL and SHOW QUICK)
        guideButton.setBounds ({ switchRight - 18, headerMid - 9, 18, 18 });   // (0.17.3: the "?" at the right end)
        quickPanelSwitch->setBounds ({ switchRight - 88 - 26, headerMid - 10, 88, 20 });
        presetBar.setBounds ({ presetBarX(), headerMid - 11, 380, 22 });
        levelSwitch->setBounds ({ presetBarX() + 380 + 18, headerMid - 11, 150, 22 });
        browser.maxHeight = std::min (560.0f, height - 46);
        browser.setBounds ({ presetBarX() + 58, headerMid + 15, 420, browser.maxHeight });
        }
        if (browser.isVisible()) browser.rebuild();
        // the host first: its view's new size carries this one along (resizing this one first, the host's change
        // was then applied to it again: hidden in Logic, the panel ended 126 points short)
        if (onResize) onResize();
        setBounds ({ 0, 0, width, height });
        root.setBounds ({ 0, 0, width, height });
        confirm.setBounds ({ 0, 0, width, height });
        tubeNotice.setBounds ({ 0, 0, width, height });
        lockLayer.setBounds ({ 0, 0, width, height });
        savePrompt.setBounds ({ 0, 0, width, height });
        deletePrompt.setBounds ({ 0, 0, width, height });
        polarityDialog.setBounds ({ 0, 0, width, height });
        root.repaint();
    }

    // Quick's settings into the sections' own parameters (with host gestures), then Quick off
    void editQuickInFull()
    {
        if (! plugin.quickActive()) return;
        const auto values = quickValues (plugin.params.quick.faders());
        for (const auto& v : values)
        {
            auto l = link (std::string (v.path));
            if (l.param == nullptr) continue;
            l.begin();
            l.set (l.param->toNormalized (v.value));
            l.end();
        }
        link ("Quick/On").setOnce (0.0f);
        refresh (true, 0.0f);
    }

    // ---------------------------------------------------------------- presets
    float presetBarX() const { return std::round (width * 0.5f - 190); }
    // the header's centre line: the title's (OX's ink 13 .. 34.5)
    static constexpr float headerMid = 23.75f;
    // the latency, in the header row: between LEVEL and SHOW QUICK, against SHOW QUICK (the guide's callout for LEVEL
    // sits just right of LEVEL)
    Rect latencyBox() const
    {
        const float from = presetBarX() + 380 + 18 + 150, to = narrowWidth - cheekW - margin - 26 - 88 - 12;
        return { from, headerMid - 6, to - from, 12 };
    }
    bool browserOpen() const { return browser.isVisible(); }
    bool isCurrent (int factory, int user) const
    {
        if (factory >= 0) return factory == chosenFactory && chosenUser.empty();
        return user >= 0 && user < (int) userList.size() && userList[(size_t) user].file == chosenUser;
    }
    void toggleBrowser()
    {
        if (browser.isVisible()) { browser.setVisible (false); }
        else
        {
            userList = userPresets.list();
            if (chosenFactory > 0 && chosenUser.empty())   // open on the current preset's tab
                browser.tab = (int) plugin.presetList()[(size_t) chosenFactory].category + 1;
            browser.rebuild();
            browser.setVisible (true);
            browser.toFront();
        }
        presetBar.repaint();
    }
    // every preset parameter to its target, as edits the host sees (undo, automation)
    void applyTargets (const std::map<std::string, float>& targets)
    {
        for (const auto& [path, target] : targets)
        {
            auto l = link (path);
            if (l.param == nullptr || std::abs (l.param->getValue() - target) < 1.0e-6f) continue;
            l.begin();
            l.set (l.param->toNormalized (target));
            l.end();
        }
    }
    void noteChosen (int factory, const std::filesystem::path& user)
    {
        chosenFactory = factory;
        chosenUser = user;
        chosenTargets = factory >= 0 ? plugin.targetsOfFactory (factory) : plugin.targetsOf (UserPresets::load (user));
        // the song keeps it (0.14.1): reopened, the bar shows the preset again, with a * once changed
        if (! user.empty()) plugin.notePresetSource ({ true, utf8Name (user) });
        else plugin.notePresetSource ({ false, factory >= 0 ? plugin.programName (factory) : std::string() });
        updatePresetLabel();
    }
    // the preset the song kept (a new panel, or a song / undo restored): a user preset only while its file is there
    void takeKeptPreset()
    {
        seenLoads = plugin.loadCount();
        seenProgram = plugin.currentProgram();
        chosenFactory = -1; chosenUser.clear(); chosenTargets.clear();
        const auto kept = plugin.presetSource();
        if (kept.user)
        {
            std::error_code ec;
            const auto file = userPresets.fileFor (kept.name);
            if (! kept.name.empty() && std::filesystem::exists (file, ec))
            {
                chosenUser = file;
                chosenTargets = plugin.targetsOf (UserPresets::load (file));
            }
        }
        else if (const int i = plugin.programNamed (kept.name); i >= 0)
        {
            chosenFactory = i;
            chosenTargets = plugin.targetsOfFactory (i);
        }
        updatePresetLabel();
    }
    void chooseFactory (int index)
    {
        applyTargets (plugin.targetsOfFactory (index));
        plugin.noteProgram (index);
        seenProgram = index;
        noteChosen (index, {});
        browser.setVisible (false);
        refresh (true, 0.0f);
    }
    void chooseUser (int u)
    {
        if (u < 0 || u >= (int) userList.size()) return;
        applyTargets (plugin.targetsOf (UserPresets::load (userList[(size_t) u].file)));
        plugin.noteProgram (-1);
        seenProgram = -1;
        noteChosen (-1, userList[(size_t) u].file);
        browser.setVisible (false);
        refresh (true, 0.0f);
    }
    void stepPreset (int direction)
    {
        const int n = (int) plugin.presetList().size();
        chooseFactory (chosenFactory < 0 ? (direction > 0 ? 0 : n - 1) : (chosenFactory + direction + n) % n);
    }
    void openSavePrompt()
    {
        browser.setVisible (false);
        savePrompt.open (chosenUser.empty() ? std::string() : utf8Name (chosenUser));
        presetBar.repaint();
    }
    void saveUserPreset (const std::string& name)
    {
        if (! userPresets.save (name, plugin.presetValues())) return;
        userList = userPresets.list();
        for (const auto& u : userList)
            if (u.name == UserPresets::cleanName (name)) { plugin.noteProgram (-1); seenProgram = -1; noteChosen (-1, u.file); }
    }
    void askDelete (int u)
    {
        deletePrompt.user = u;
        deletePrompt.setVisible (true);
        deletePrompt.toFront();
        deletePrompt.repaint();
    }
    void deleteUserPreset (int u)
    {
        if (u < 0 || u >= (int) userList.size()) return;
        const bool wasChosen = userList[(size_t) u].file == chosenUser;
        userPresets.remove (userList[(size_t) u].name);
        userList = userPresets.list();
        if (wasChosen) { chosenUser.clear(); chosenTargets.clear(); plugin.notePresetSource ({}); }
        updatePresetLabel();
        if (browser.isVisible()) browser.rebuild();
    }
    // the bar's text: the preset in use (a * once changed); none known: a factory preset that matches exactly
    void updatePresetLabel()
    {
        auto matches = [this] (const std::map<std::string, float>& t)
        {
            if (t.empty()) return false;
            for (const auto& [path, target] : t)
            {
                auto it = params.find (path);
                if (it == params.end()) continue;
                const float span = std::max (1.0e-6f, it->second->maxValue() - it->second->minValue());
                if (std::abs (it->second->getValue() - target) > 1.0e-4f * span) return false;
            }
            return true;
        };
        if (chosenFactory < 0 && chosenUser.empty())
            for (int i = 0; i < (int) plugin.presetList().size(); ++i)
                if (matches (plugin.targetsOfFactory (i))) { chosenFactory = i; chosenTargets = plugin.targetsOfFactory (i); break; }
        std::string category, title = "Custom settings";
        if (! chosenUser.empty()) { category = "USER"; title = utf8Name (chosenUser); }
        else if (chosenFactory >= 0)
        {
            const auto& pr = plugin.presetList()[(size_t) chosenFactory];
            static const char* oxNames[] { "VOCAL", "GUITAR", "BASS", "DRUMS", "KEYS", "MIX" };
            static const char* liteNames[] { "VOICE", "GUITARS", "BASS", "DRUMS", "", "" };
            const char* const* names = lite ? liteNames : oxNames;
            title = std::string (pr.name);
            if (chosenFactory > 0)
            {
                category = names[(int) pr.category];
                // "Vocal - Clean Lead" under VOCAL reads "Clean Lead"
                const auto dash = title.find (" - ");
                std::string first = title.substr (0, dash);
                for (auto& c : first) c = (char) std::toupper ((unsigned char) c);
                if (dash != std::string::npos && category.rfind (first, 0) == 0) title = title.substr (dash + 3);
            }
        }
        const bool edited = ! chosenTargets.empty() && ! matches (chosenTargets);
        if (category != presetCategory || title != presetTitle || edited != presetEdited)
        {
            presetCategory = category; presetTitle = title; presetEdited = edited;
            presetBar.repaint();
        }
    }

    // a Quick fader in hand: which of Quick's settings it moves (any change along its whole travel, the other faders
    // and the mode as they are), lit while it is held and fading out over half a second after
    int quickFader = -1;
    bool quickHeld = false;
    float quickGlow = 0.0f;
    std::array<bool, quickValueCount> quickMoves {};

    void touchQuickFader (int fader, bool held)
    {
        quickHeld = held;
        if (! held) { lockLayer.repaint(); return; }
        quickFader = fader;
        quickGlow = 1.0f;
        const float lo[] { quickGateOffDb, 0.0f, quickGainMinDb }, hi[] { quickGateMaxDb, quickCompMaxDb, quickGainMaxDb };
        auto faders = plugin.params.quick.faders();
        auto at = [&] (float v)
        {
            (fader == 0 ? faders.gateDb : fader == 1 ? faders.compDb : faders.gainDb) = v;
            return quickValues (faders);
        };
        const auto first = at (lo[fader]);
        quickMoves.fill (false);
        for (int k = 1; k <= 48; ++k)
        {
            const auto v = at (lo[fader] + (hi[fader] - lo[fader]) * (float) k / 48.0f);
            for (size_t i = 0; i < v.size(); ++i) quickMoves[i] = quickMoves[i] || v[i].value != first[i].value;
        }
        lockLayer.repaint();
    }

    // while Quick is on: the controls it sets greyed, and a badge in place of a section's ON light
    void paintQuickLocks (ui::Graphics& g)
    {
        if (lite || ! plugin.quickActive()) return;
        for (const auto& [path, c] : controlFor)
        {
            const int slot = quickSlotOf (path);
            if (slot < 0 || ! c->isVisible() || dynamic_cast<SectionLight*> (c) != nullptr) continue;
            // a control the fader in hand moves: uncovered (its knob turns in full view) and ringed in red
            const float lit = quickFader >= 0 && quickMoves[(size_t) slot] ? quickGlow : 0.0f;
            if (lit < 0.99f)
            {
                // (0.16.0) the plate's own metal over it, so no patch shows round the control
                drawMetal (g, c->getBounds(), 0.6f * (1.0f - lit));
            }
            if (lit <= 0.0f) continue;
            const auto b = c->getBounds();
            if (dynamic_cast<Knob*> (c) != nullptr)
            {
                const Point centre { b.x + kW * 0.5f, b.y + 30.0f };
                g.setColour (colour::hot.withAlpha (0.25f * lit));
                g.drawRoundedRect (centred (centre, 48, 48), 24, 5.0f);
                g.setColour (colour::hot.withAlpha (0.95f * lit));
                g.drawRoundedRect (centred (centre, 47, 47), 23.5f, 2.2f);
            }
            else if (auto* t = dynamic_cast<Toggle*> (c))
            {
                const float top = t->caption.empty() ? 0.0f : 12.0f;
                const Rect pill { b.x - 2, b.y + top - 3, b.w + 4, std::min (20.0f, b.h - top) + 6 };
                g.setColour (colour::hot.withAlpha (0.95f * lit));
                g.drawRoundedRect (pill, 6, 2.0f);
            }
        }
        for (const auto& m : modules)
        {
            if (m.light == nullptr || quickSlotOf (m.title == "GATE" ? "Gate/On" : m.title == "COMPRESSOR" ? "Compressor/On"
                                                   : m.title == "LIMITER" ? "Limiter/On" : "") < 0) continue;
            const Rect badge { m.bounds.right() - 98, m.bounds.y + 4, 90, 16 };
            g.setColour (colour::ink);
            g.fillRoundedRect (badge, 8);
            g.setColour (colour::amber);
            g.drawRoundedRect (badge, 8, 1);
            g.setFont (uiFont (8.5f, true));
            g.drawText ("QUICK MODE", badge, ui::Justification::Centred);
        }
    }

    std::vector<std::pair<std::string, Rect>> captions;
    std::vector<Rect> separators;

    // ---------------------------------------------------------------- the EQ graph: curves, handles, dragging
    struct HandleParams { std::string freq, gain, q, on; };
    std::array<HandleParams, 6> handleParams { { { "Filters/HPF frequency", "", "", "Filters/HPF" },
                                                 { "EQ/Low frequency", "EQ/Low", "EQ/Low Q", "" },
                                                 { "EQ/Low-mid frequency", "EQ/Low-mid", "EQ/Low-mid Q", "" },
                                                 { "EQ/High-mid frequency", "EQ/High-mid", "EQ/High-mid Q", "" },
                                                 { "EQ/High frequency", "EQ/High", "EQ/High Q", "" },
                                                 { "Filters/LPF frequency", "", "", "Filters/LPF" } } };

    double rate() const { const double r = plugin.strip().sampleRate(); return r > 0 ? r : 48000.0; }
    bool on (const std::string& path) { const auto l = link (path); return l.param != nullptr && l.plain() >= 0.5f; }

    void connectGraphs()
    {
        auto bandView = [] (fx::Effect& e) { return dynamic_cast<fx::BandView*> (&e); };
        eqGraph.totalDb = [this, bandView] (float hz)
        {
            double m = 1.0;
            if (on ("Filters/On")) m *= filtersCopy->magnitudeAt (hz, rate());
            if (on ("EQ/On")) m *= eqCopy->magnitudeAt (hz, rate());
            return toDb ((float) m);
        };
        eqGraph.bandDb.clear();
        for (int b = 0; b < 6; ++b)
            eqGraph.bandDb.push_back ([this, b, bandView] (float hz)
            {
                auto* view = bandView (b == 0 || b == 5 ? *filtersCopy : *eqCopy);
                return toDb ((float) view->bandMagnitudeAt (b, hz, rate()));
            });
        eqGraph.onHandleBegin = [this] (int h)
        {
            if (lite)   // (OxLite: no ON switches; a point moved is a point used)
            {
                const auto& hp = handleParams[(size_t) h];
                for (const auto& path : { hp.on.empty() ? std::string ("EQ/On") : hp.on, std::string (hp.on.empty() ? "" : "Filters/On") })
                    if (! path.empty() && ! on (path)) link (path).setOnce (1.0f);
            }
            link (handleParams[(size_t) h].freq).begin();
            if (! handleParams[(size_t) h].gain.empty()) link (handleParams[(size_t) h].gain).begin();
        };
        eqGraph.onHandleEnd = [this] (int h)
        {
            link (handleParams[(size_t) h].freq).end();
            if (! handleParams[(size_t) h].gain.empty()) link (handleParams[(size_t) h].gain).end();
        };
        eqGraph.onHandleDrag = [this] (int h, float hz, float db)
        {
            link (handleParams[(size_t) h].freq).setPlain (hz);
            if (! handleParams[(size_t) h].gain.empty()) link (handleParams[(size_t) h].gain).setPlain (std::round (db * 10.0f) / 10.0f);
            refresh (true, 0.0f);
        };
        eqGraph.onHandleWheel = [this] (int h, float steps)
        {
            const auto& hp = handleParams[(size_t) h];
            if (hp.q.empty()) return;
            auto q = link (hp.q);
            q.begin();
            q.setPlain (q.plain() * (steps > 0 ? 1.12f : 1.0f / 1.12f));
            q.end();
            refresh (true, 0.0f);
        };
        eqGraph.onHandleReset = [this] (int h)
        {
            const auto& hp = handleParams[(size_t) h];
            auto l = link (hp.gain.empty() ? hp.freq : hp.gain);
            l.setOnce (l.defaultNorm());
            refresh (true, 0.0f);
        };
        driveView.curve = [this] (float in) { return dynamic_cast<fx::DriveView*> (driveCopy.get())->shapeAt (in); };
        compGraph.title = "COMP";
        compGraph.curveDb = [this] (float in)
        {
            auto* view = dynamic_cast<fx::DynamicsView*> (compCopy.get());
            return view->curveDb (in);
        };
    }

    // the effects' copies take the parameters' values
    void copyParameters()
    {
        for (const auto& group : plugin.params.sectionGroups)
        {
            fx::Effect* copy = group->section == filters ? filtersCopy.get() : group->section == eq ? eqCopy.get()
                             : group->section == compressor ? compCopy.get() : group->section == drive ? driveCopy.get() : nullptr;
            if (copy != nullptr)
                for (size_t i = 0; i < group->settings.size(); ++i)
                    copy->set (group->settings[i].second, plugin.effectiveValue (*group->settings[i].first, group->quickSlots[i]));
        }
    }

    double fingerprint()
    {
        double f = 0.0;
        int i = 1;
        for (auto& [path, p] : params) f += (double) p->getValue() * (double) (i++ % 97 + 1) * 1.000003;
        return f;
    }

    // ---------------------------------------------------------------- the timer: controls, curves, live displays
    void refresh (bool force, float seconds)
    {
        if (! lite) showQuickColumn (on ("Panel/Quick panel"));
        const bool voice = plugin.quickActive();
        if (voice != quickWasOn) { quickWasOn = voice; editInFull.repaint(); root.repaint(); lockLayer.repaint(); }   // (usable or not; the locks)
        if (! quickHeld && quickGlow > 0.0f)   // a fader let go: its red rings fade, the grey comes back
        {
            quickGlow = seconds > 0.0f ? std::max (0.0f, quickGlow - seconds / 0.5f) : quickGlow;
            if (quickGlow <= 0.0f) quickFader = -1;
            lockLayer.repaint();
        }
        for (auto& m : modules)
            if (m.light != nullptr && m.light->link.quickSlot >= 0 && m.light->isVisible() == voice)
            {
                m.light->setVisible (! voice);
                root.repaint();
            }
        if (quickPanelSwitch) quickPanelSwitch->sync();
        for (auto& c : controls) c->sync();
        autoKey.sync();
        if (polarityDialog.isVisible()) polarityDialog.update();
        const double f = fingerprint();
        const bool restored = plugin.loadCount() != seenLoads;
        if (restored) { takeKeptPreset(); force = true; }
        {   // (0.17.0) TUBE chosen by the user (not a song or preset opening with it): the notice, once per user
            const float character = link ("Compressor/Character").plain();
            if (! lite && character >= 1.5f && shownCharacter >= 0.0f && shownCharacter < 1.5f && ! restored)
            {
                const auto mark = userPresets.folder() / ".tube-latency-shown";
                std::error_code ec;
                if (! std::filesystem::exists (mark, ec))
                {
                    std::filesystem::create_directories (userPresets.folder(), ec);
                    std::ofstream (mark) << "Ox: TUBE's latency notice was shown\n";
                    tubeNotice.setVisible (true);
                    tubeNotice.toFront();
                }
            }
            shownCharacter = character;
        }
        if (plugin.currentProgram() != seenProgram)   // the host's preset menu chose one
        {
            seenProgram = plugin.currentProgram();
            if (seenProgram >= 0 && seenProgram != chosenFactory) noteChosen (seenProgram, {});
        }
        if (force || f != drawnFrom)
        {
            drawnFrom = f;
            updatePresetLabel();
            copyParameters();
            eqGraph.responseChanged();
            {
            std::vector<mv::EqGraph::Handle> handles;
            const bool filtersOn = on ("Filters/On"), eqOn = on ("EQ/On");
            const char* labels[] = { "H", "1", "2", "3", "4", "L" };
            for (int h = 0; h < 6; ++h)
            {
                const auto& hp = handleParams[(size_t) h];
                mv::EqGraph::Handle handle;
                handle.hz = link (hp.freq).plain();
                handle.gainFixed = hp.gain.empty();
                handle.db = hp.gain.empty() ? 0.0f : link (hp.gain).plain();
                handle.active = hp.gain.empty() ? (filtersOn && on (hp.on)) : (eqOn && std::abs (handle.db) > 0.05f);
                handle.colour = theme.bands[(size_t) h];
                handle.label = labels[h];
                handles.push_back (handle);
            }
            eqGraph.setHandles (handles);
            }
            compGraph.curveChanged();
            driveView.curveChanged();
            compGraph.setThreshold (link ("Compressor/Threshold").plain());
            const int latency = plugin.latencySamples();
            char buf[64];
            std::snprintf (buf, sizeof (buf), "LATENCY %.1f ms", 1000.0 * latency / rate());
            if (latencyText != buf) { latencyText = buf; root.repaint(); }
            // (0.17.0) the LIMITER's note: its own delay only (TUBE's is the compressor's; the header shows the whole)
            const int limiterLatency = plugin.limiterLatencySamples();
            std::snprintf (buf, sizeof (buf), limiterLatency == 0 ? "0 ms" : "%.1f ms", 1000.0 * limiterLatency / rate());
            latencyNote = buf;
        }
        if (seconds <= 0.0f) return;

        // the reading whose sound is heard now (driven by hand, as the tests do: the newest)
        const Live& live = heardDelay.push (readLive (seconds), timer ? plugin.heardClock.secondsToWait (rate(), seconds) : 0.0);

        // the spectrum before and after the EQ
        const int analyser = (int) std::lround (link ("Panel/Analyser").plain());   // 0 both, 1 after, 2 before, 3 off
        static const std::vector<float> none;
        if (analyser == 3) eqGraph.clearSpectrum();
        else if (live.moved)
            eqGraph.setSpectrum (before.frequencies(), analyser == 1 ? none : live.before, analyser == 2 ? none : live.after);
        updateSidesHint (seconds);

        // the compressor: where the sound is on its curve, and how much it turns down
        const bool compOn = on ("Compressor/On");
        compGraph.setLive (live.compDb, compGraph.curveDb ? compGraph.curveDb (live.compDb) : live.compDb, compOn);
        const float compReduction = compOn ? -toDb (live.compGain) : 0.0f;
        compGraph.pushReduction (compReduction);
        if (lite)
        {
            if (! compOn) compPeak.reset();
            compPeak.update (fx::dbToGain (compReduction), seconds);
            compMeter.setReduction (std::max (0.0f, compPeak.levelDb()), std::max (0.0f, compPeak.heldDb()), compOn);
        }

        // gate and limiter gain reduction, levels in and out
        // (a section that is off shows no reduction, and forgets what it held)
        if (! on ("Gate/On")) gatePeak.reset();
        if (! on ("Limiter/On")) limitPeak.reset();
        gatePeak.update (1.0f / std::max (1.0e-6f, live.gateGain), seconds);
        if (lite)   // the gate's view: what its detector hears against its threshold, shaded where it turned down
        {
            const bool gateOn = on ("Gate/On");
            gateView.setThreshold (link ("Gate/Threshold").plain(), gateOn);
            gateView.push (gateOn ? live.gateDb : -120.0f, gateOn && -toDb (live.gateGain) > 3.0f);
        }
        gateMeter.setReduction (std::max (0.0f, gatePeak.levelDb()), std::max (0.0f, gatePeak.heldDb()), on ("Gate/On"));
        limitPeak.update (1.0f / std::max (1.0e-6f, live.limitGain), seconds);
        limitMeter.setReduction (std::max (0.0f, limitPeak.levelDb()), std::max (0.0f, limitPeak.heldDb()), on ("Limiter/On"));
        // DUCK in the limiter's meter (0.14.0, the owner's option A): while it is on (even with the limiter off), the
        // bar splits, the limiter left, DUCK right in its own colour with its number under it; off, the limiter has
        // the whole bar
        // (OxLite: a DUCK column of its own beside LIM, while DUCK is on, 0.14.0)
        const bool duckOn = on ("Duck/On");
        if (! duckOn) duckPeak.reset();
        duckPeak.update (1.0f / std::max (1.0e-6f, live.duckGain), seconds);
        if (lite)
        {
            placeReductions (duckOn);
            duckMeter.setReduction (std::max (0.0f, duckPeak.levelDb()), std::max (0.0f, duckPeak.heldDb()), duckOn);
        }
        else
            limitMeter.setSecond (std::max (0.0f, duckPeak.levelDb()), std::max (0.0f, duckPeak.heldDb()), duckOn);
        const bool stereo = live.stereo;
        inPeak.update (live.in[0], seconds);
        inPeakR.update (live.in[1], seconds);
        outPeak.update (live.out[0], seconds);
        outPeakR.update (live.out[1], seconds);
        inMeter.setLevels (inPeak.levelDb(), inPeak.heldDb(), inPeak.clipped());
        outMeter.setLevels (outPeak.levelDb(), outPeak.heldDb(), outPeak.clipped());
        inMeterR.setLevels (inPeakR.levelDb(), inPeakR.heldDb(), inPeakR.clipped());
        outMeterR.setLevels (outPeakR.levelDb(), outPeakR.heldDb(), outPeakR.clipped());
        inMeterR.setVisible (stereo);   // a mono track: one bar
        outMeterR.setVisible (stereo);
        auto caption = [] (mv::LevelMeter& m, const char* text) { if (m.caption != text) { m.caption = text; m.repaint(); } };
        caption (inMeter, stereo ? "L" : "IN");
        caption (outMeter, stereo ? "L" : "OUT");

        // the drive: where the sound is on its curve, and the harmonics it adds there
        const bool driveOn = on ("Drive/On");
        drivePeak = std::max (live.driveIn, drivePeak * std::exp (-seconds / 0.3f));   // (a slow fall, so the dot is readable)
        float h2 = -120.0f, h3 = -120.0f;
        if (driveOn && drivePeak > 0.001f) fx::harmonicsOf (driveView.curve, std::min (drivePeak, 1.0f), h2, h3);
        driveView.setLive (drivePeak, h2, h3, driveOn);

        // loudness and true peak at Ox's output; left / right correlation
        truePeak.setHoldSeconds (3.0f);
        truePeak.update (live.truePeak, seconds);
        loudnessView.setValues (live.lufsOut, truePeak.heldDb(), true);
        {   // what Ox does to the loudness now: the output's against the input's (0.10.0)
            loudnessView.setDelta (live.lufsOut - live.lufsIn, live.lufsIn > -70.0f && live.lufsOut > -70.0f);
        }
        phaseView.setValue (live.phase, live.phaseStereo);
    }

    // ---------------------------------------------------------------- the panel's own drawing
    // `area` of the background picture, in the same place. The picture is the window with the QUICK column; without
    // it, what lies right of the last plates (the margin and the metal side) comes from the picture's right end.
    void drawMetal (ui::Graphics& g, const Rect& area, float opacity = 1.0f)
    {
        const auto& picture = metalPicture (lite);
        if (! picture.isValid()) return;
        const auto image = getImageCache().get (picture);
        auto piece = [&] (float from, float to, float top, float bottom, float shift)
        {
            const float x0 = std::max (from, area.x), x1 = std::min (to, area.right());
            const float y0 = std::max (top, area.y), y1 = std::min (bottom, area.bottom());
            if (x1 <= x0 || y1 <= y0) return;
            g.drawImage (image, { (x0 + shift) * 2, y0 * 2, (x1 - x0) * 2, (y1 - y0) * 2 }, { x0, y0, x1 - x0, y1 - y0 }, opacity);
        };
        const float shift = wideWidth - width;
        if (shift <= 0.0f) { piece (0, width, 0, height, 0); return; }
        const float side = width - cheekW, plates = side - margin + 3, top = headerH - 6;   // (the cuts: the side's seam; just past the plates' edge)
        piece (0, side, 0, top, 0);
        piece (side, width, 0, top, shift);
        piece (0, plates, top, height, 0);
        piece (plates, width, top, height, shift);
    }

    void paintPanel (ui::Graphics& g)
    {
        drawMetal (g, { 0, 0, width, height });   // the chassis, its sides, the plates and their title strips
        // header: NY | Ox CHANNEL STRIP (as Chop's and Mug Synth's: the maker, a thin line, the name), the latency
        const float nameX = cheekW + margin + 4 + 49;
        // (measured on the drawn letters, 2026-12-12, the owner's choice: NY's letters centred on Ox's height (Ox's ink
        // 13 .. 34.5, centre 23.75); the line runs that height, centred between NY's last ink (x 71) and the O's first (86.5))
        // CHANNEL STRIP: its capitals centred on that height too
        g.setColour (colour::cream);
        g.setFont (nyFont (22));
        g.drawText ("NY", { cheekW + margin + 4, 9.0f, 36, 30 }, ui::Justification::Left);
        g.setColour (colour::dimCream.withAlpha (0.6f));
        g.fillRect ({ 78.25f, 13, 1, 21.75f });
        g.setColour (colour::amber);
        g.setFont (serifFont (30));
        g.drawText ("OX", { nameX, 4, 70, 40 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.setFont (uiFont (9.5f, true));
        g.setLetterSpacing (2.0f);
        g.drawText (lite ? "LITE" : "CHANNEL STRIP", { nameX + 58.5f, 17, 200, 14 }, ui::Justification::Left);
        g.setLetterSpacing (0.0f);
        g.setFont (uiFont (8.5f));
        g.setFont (uiFont (8.0f));
        if (! lite) g.drawText (latencyText, latencyBox(), ui::Justification::Right);
        // the modules
        // (their plates and title strips are in the picture) dark letters; a screw where no ON switch sits in the strip
        for (const auto& m : modules)
        {
            if (m.quickColumn && ! quickShown) continue;
            const auto& mb = m.bounds;
            if (m.bare) continue;
            g.setColour (colour::stripInk);
            g.setFont (uiFont (10.5f, true));
            g.setLetterSpacing (1.5f);
            g.drawText (m.title, { mb.x + 10, mb.y + 4, mb.w - 70, 16 }, ui::Justification::Left);
            g.setLetterSpacing (0.0f);
            if (m.light == nullptr && ! (lite && m.title == "TONE")) drawScrew (g, { mb.right() - 13, mb.y + titleH * 0.5f });   // (TONE: its IN / OUT key there)
        }
        g.setFont (uiFont (8.5f, true));
        for (const auto& [text, area] : captions)
        {
            g.setColour (colour::amber.withAlpha (0.85f));
            g.drawText (text, area, ui::Justification::Left);
        }
        g.setColour (colour::moduleEdge);
        for (const auto& s : separators) g.fillRect (s);
        if (lite)   // the spectrum's key
        {
            const auto& sp = modules[2].bounds;
            g.setFont (uiFont (8.5f, true));
            g.setColour (Color::fromARGB (0xffa4560c));   // (0.13.0: dark enough for the light title strip)
            g.drawText ("OUT", { sp.right() - 40, sp.y + 6, 30, 12 }, ui::Justification::Right);
            g.setColour (Color::fromARGB (0xff6b604c));
            g.drawText ("IN", { sp.right() - 72, sp.y + 6, 28, 12 }, ui::Justification::Right);
        }
    }
};

// ================================================================================================================
OxEditor::OxEditor (OxPlugin& p) : plugin (p) {}
OxEditor::~OxEditor() = default;

OxEditor::Page& OxEditor::ensurePage() const
{
    auto& self = const_cast<OxEditor&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds ({ 0, 0, self.page->width, self.page->height });
        self.page->resized();
        self.page->onResize = [&self] { self.requestOwnResize ({ (int) self.page->width, (int) self.page->height }); };
    }
    return *self.page;
}

eacp::Graphics::View& OxEditor::view() { return ensurePage(); }
MakeASound::EditorSize OxEditor::initialSize() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void OxEditor::onAttached() { ensurePage().refresh (true, 0.0f); ensurePage().startTimer(); }
void OxEditor::onRemoved() { if (page != nullptr) page->stopTimer(); }
void OxEditor::tick (float seconds) { ensurePage().refresh (false, seconds); }
void OxEditor::editQuickInFull() { ensurePage().editQuickInFull(); }
void OxEditor::touchQuickFader (int fader, bool held) { ensurePage().touchQuickFader (fader, held); }
void OxEditor::choosePreset (int factoryIndex) { ensurePage().chooseFactory (factoryIndex); }
std::string OxEditor::presetLabel() const
{
    auto& p = ensurePage();
    return (p.presetCategory.empty() ? "" : p.presetCategory + " ") + p.presetTitle + (p.presetEdited ? " *" : "");
}
void OxEditor::openPresetBrowser (int tab)
{
    auto& p = ensurePage();
    if (! p.browser.isVisible()) p.toggleBrowser();
    p.browser.tab = tab;
    p.browser.rebuild();
}
bool OxEditor::saveUserPreset (const std::string& name, const std::string& folder)
{
    auto& p = ensurePage();
    p.userPresets = ox::UserPresets (folder);
    p.saveUserPreset (name);
    return ! p.chosenUser.empty() && utf8Name (p.chosenUser) == ox::UserPresets::cleanName (name);
}
bool OxEditor::tubeNoticeShown() const { return ensurePage().tubeNotice.isVisible(); }
void OxEditor::closeTubeNotice() { ensurePage().tubeNotice.setVisible (false); }
std::vector<std::string> OxEditor::creditsProblems()
{
    auto& p = ensurePage();
    return ny::creditsCardProblems (p, p.credits, { 70, 24 }, p.lite ? "OxLite" : "Ox", OX_VERSION_STRING);
}
void OxEditor::showCredits (bool show) { if (show) ensurePage().credits.open(); else ensurePage().credits.close(); }
void OxEditor::useUserPresetFolder (const std::string& folder)
{
    auto& p = ensurePage();
    p.userPresets = ox::UserPresets (folder);
    p.userList = p.userPresets.list();
    p.seenLoads = -1;   // (a kept user preset is looked for in this folder)
}
std::pair<int, int> OxEditor::size() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void OxEditor::openPolarityDialog (int reference)
{
    auto& p = ensurePage();
    p.openPolarityDialog();
    if (reference >= 0) p.polarityDialog.reference = reference;
    p.polarityDialog.update();
}
void OxEditor::clickPolarityDialog (bool startOrApply)
{
    auto& p = ensurePage();
    const auto r = startOrApply ? p.polarityDialog.start : p.polarityDialog.cancel;
    ui::MouseEvent e;
    e.position = r.center();
    p.polarityDialog.mouseUp (e);
}
void OxEditor::clickPolarityReference (int slot)
{
    auto& p = ensurePage();
    auto& d = p.polarityDialog;
    d.update();
    for (size_t i = 0; i < d.rows.size(); ++i)
        if (d.rows[i].slot == slot)
        {
            ui::MouseEvent ev;
            ev.position = { d.box.x + 166, d.box.y + d.tableTop + ((float) i - (float) d.scroll + 0.5f) * d.rowH };
            d.mouseUp (ev);
        }
}
std::array<float, 4> OxEditor::dragPolarityDialog (float dx, float dy)
{
    auto& d = ensurePage().polarityDialog;
    ui::MouseEvent e;
    e.position = { d.box.x + 200, d.box.y + 13 };
    d.mouseDown (e);
    e.position.x += dx; e.position.y += dy;
    d.mouseDrag (e);
    d.mouseUp (e);
    return { d.box.x, d.box.y, (float) d.getLocalBounds().w, (float) d.getLocalBounds().h };
}
void OxEditor::clickPolarityHalf (int side) { ensurePage().flipHalf (side); }
bool OxEditor::sidesHintShown() { auto& p = ensurePage(); return p.sidesHint.isVisible() && p.eqGraph.hintShown(); }
void OxEditor::clickSidesHint() { auto& p = ensurePage(); if (p.sidesHint.isVisible() && p.sidesHint.onFix) p.sidesHint.onFix(); }
bool OxEditor::showsParameter (const std::string& path) const
{
    auto& p = ensurePage();
    if (p.controlFor.count (path) > 0) return true;
    for (const auto& hp : p.handleParams) if (hp.freq == path || hp.gain == path || hp.q == path) return true;
    return false;
}

std::vector<unsigned char> OxEditor::snapshotPNG (float scale)
{
    auto& p = ensurePage();
    const auto image = p.renderToImage (scale);
    if (! image.isValid()) return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}
} // namespace ox::plugin
