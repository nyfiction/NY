#include "FuzEditor.h"
#include "FuzPlugin.h"
#include "Background.h"
#include "Help.h"
#include "UserPresets.h"
#include "TwoNotes.h"

#include <HostKeys/HostKeys.h>
#include <MeterViews/Meters.h>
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

namespace fuz
{
namespace ui = eacp::UI;
namespace mv = meterviews;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look (Deep's, Eeq's, Ox's)
constexpr float titleH = 24, pad = 10, cheekW = 22, margin = 10;
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // 7 to 5 o'clock
constexpr float twoPi = 6.28318531f;
constexpr float panelW = 1170, panelH = 620;   // (1010 until 0.11.0: OUTPUT then took the whole right column; now it is wider, over FILTER)
constexpr float topRow = 56, bodyH = panelH - topRow - margin;
constexpr float stringX = cheekW + margin, sideW = 150, laneX = stringX + sideW + 8, laneW = 628, outX = laneX + laneW + 8, outW = panelW - stringX - outX;
constexpr float laneH = 182, laneStep = (bodyH - laneH) / 2;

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
    FuzPlugin* plugin = nullptr;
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
// the background picture, decoded once for every open panel
const eacp::Graphics::Image& metal()
{
    static const auto picture = eacp::Graphics::Image::decode (backgroundPicture, backgroundPictureSize);
    return picture;
}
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
    bool held = false;              // the knob SPECTRUM is showing, while it is in hand
    bool compact = false;           // smaller writing, closer under it: two rows in one lane (SYNTH, 0.10.0)
    std::function<void (bool held)> onTurn;   // pressed (true) and let go (false; also a wheel step, a double-click)

    static constexpr float top = 11.0f;                  // over the ring (the ticks)
    static float heightFor (float r) { return top + 2 * r + 46; }
    static float compactHeightFor (float r) { return top + 2 * r + 36; }

    void sync() override
    {
        const float n = link.norm();
        if (n != shown) { shown = n; repaint(); }
    }
    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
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
        // (never drawn dim, not even at 0 or off: a dim control reads as disabled. The owner, 2026-12-20, for every plug-in)
        if (held)   // the knob in hand: ringed
        {
            g.setColour (colour::amber);
            g.drawRoundedRect (centred (c, radius * 2 + 20, radius * 2 + 20), radius + 10, 1.6f);
        }
        const float type = compact ? 9.5f : 10.5f, labelAt = compact ? 10.0f : 14.0f, valueAt = compact ? 22.0f : 29.0f;
        g.setColour (colour::cream);
        g.setFont (uiFont (type, true));
        g.drawText (label, { -6, c.y + radius + labelAt, w + 12, 13 }, ui::Justification::Centred);
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (type));
        g.drawText (link.text(), { -8, c.y + radius + valueAt, w + 16, 14 }, ui::Justification::Centred);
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
    bool dragging = false;
};

// WAVE (0.10.0): the synth's waveform, three buttons in a row, each its shape (SAW, PULSE, TRI; the pulse's width is WIDTH under them).
// The chosen one is light with dark ink, the others dark with light ink (they differ in lightness, not only in colour).
class WaveChoice final : public Synced
{
public:
    explicit WaveChoice (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;
    static constexpr float captionH = 15, buttonW = 22, buttonH = 20, gap = 3;
    static constexpr float width = 3 * buttonW + 2 * gap, height = captionH + buttonH;
    int chosen() const { return std::clamp ((int) std::lround (link.plain()), 0, 2); }
    Rect button (int i) const { return { (buttonW + gap) * (float) i, captionH, buttonW, buttonH }; }
    void sync() override { if (chosen() != shown) { shown = chosen(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        g.setColour (colour::cream);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("WAVE", { -10, 0, getLocalBounds().w + 20, captionH - 3 }, ui::Justification::Centred);
        for (int i = 0; i < 3; ++i)
        {
            const Rect r = button (i), b { r.x + 0.5f, r.y + 0.5f, r.w - 1, r.h - 1 };
            const bool on = i == shown;
            g.setColour (on ? colour::cream : Color::fromARGB (0xff1a1a1b));
            g.fillRoundedRect (b, 3.0f);
            if (! on && i == over) { g.setColour (Color::white (0.1f)); g.fillRoundedRect (b, 3.0f); }
            g.setColour (on ? colour::cream : Color::fromARGB (0xff5c5c5c));
            g.drawRoundedRect (b, 3.0f, 1.0f);
            g.setColour (on ? colour::stripInk : Color::fromARGB (0xffc4c4c4));
            shape (g, i, { b.x + 4, b.y + 5, b.w - 8, b.h - 10 });
        }
    }
    void mouseDown (const ui::MouseEvent& e) override
    {
        if (onHover) onHover (false);
        for (int i = 0; i < 3; ++i)
            if (button (i).contains (e.position) && i != chosen()) { link.setPlainOnce ((float) i); sync(); }
    }
    void mouseMove (const ui::MouseEvent& e) override
    {
        int at = -1;
        for (int i = 0; i < 3; ++i) if (button (i).contains (e.position)) at = i;
        if (at != over) { over = at; repaint(); }
        Synced::mouseMove (e);
    }
    void mouseExit (const ui::MouseEvent& e) override { over = -1; repaint(); Synced::mouseExit (e); }
private:
    int shown = -1, over = -1;
    // two cycles of the waveform, in lines
    static void shape (ui::Graphics& g, int wave, Rect r)
    {
        static const std::vector<std::pair<float, float>> points[3] {
            { { 0, -1 }, { .5f, 1 }, { .5f, -1 }, { 1, 1 }, { 1, -1 } },
            { { 0, -1 }, { 0, 1 }, { .25f, 1 }, { .25f, -1 }, { .5f, -1 }, { .5f, 1 }, { .75f, 1 }, { .75f, -1 }, { 1, -1 }, { 1, 1 } },
            { { 0, 0 }, { .125f, 1 }, { .375f, -1 }, { .625f, 1 }, { .875f, -1 }, { 1, 0 } } };
        const auto& p = points[wave];
        auto at = [&] (size_t i) { return Point { r.x + r.w * p[i].first, r.y + r.h * 0.5f * (1 - p[i].second) }; };
        for (size_t i = 1; i < p.size(); ++i) g.drawLine (at (i - 1), at (i), 1.3f);
    }
};

// A layer's LEVEL (0.10.0, the owner: "a slider instead of a knob, show clearly where 0 is"; then "to the right of the slider a vertical level
// meter, showing the level of this section"): the fader, off at the foot, and beside it the layer's meter (what is heard of it: after the
// fader, nothing while muted), both on the fader's dB scale, so one bright line across them is 0 dB. M and S sit either side (Toggle).
// Up and down to move (shift: finer), a double click puts it on 0 dB.
class Fader final : public Synced
{
public:
    Fader (Link l, Color c) : link (l), colour (c) { setInterceptsMouseClicks (true); }
    Link link;
    const Color colour;                                    // the meter's: its screen's colour
    static constexpr float width = 60, height = 146, trackTop = 20, trackBottom = 120, thumbH = 11;
    static constexpr float trackX = width * 0.5f - 8, meterX = width * 0.5f + 7;   // their middles
    float meterDb = -100, heldDb = -100;
    float yOf (float norm) const { return trackBottom - norm * (trackBottom - trackTop); }
    float normOf (float db) const { return link.param->toNormalized (std::clamp (db, link.param->minValue(), link.param->maxValue())); }
    void setMeter (float db, float seconds)
    {
        meterDb = db;
        if (db >= heldDb) { heldDb = db; hold = 1.2f; }
        else if (hold > 0) hold -= seconds;
        else heldDb = std::max (-100.0f, heldDb - 12.0f * seconds);
        const float a = normOf (meterDb), b = normOf (heldDb);
        if (std::abs (a - shownMeter) > 0.002f || std::abs (b - shownHeld) > 0.002f) repaint();
    }
    void sync() override { const float n = link.norm(); if (n != shown) { shown = n; repaint(); } }
    void paint (ui::Graphics& g) override
    {
        const float n = shown = link.norm();
        g.setColour (colour::cream);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("LEVEL", { -10, 0, width + 20, 14 }, ui::Justification::Centred);
        // the scale: short marks outside the pair
        g.setColour (colour::dimCream);
        for (float db : { 6.0f, -6.0f, -12.0f, -24.0f, -40.0f })
        {
            const float y = yOf (normOf (db));
            g.fillRect ({ trackX - 8, y - 0.5f, 4, 1 });
            g.fillRect ({ meterX + 7, y - 0.5f, 4, 1 });
        }
        g.setFont (uiFont (7.5f, true));
        g.drawText ("off", { trackX - 30, trackBottom - 5, 20, 10 }, ui::Justification::Right);
        // the fader's slot, lit from the foot up to the thumb
        g.setColour (Color::black (0.75f));
        g.fillRoundedRect ({ trackX - 2, trackTop, 4, trackBottom - trackTop }, 2);
        g.setColour (colour::amber.withAlpha (0.55f));
        g.fillRoundedRect ({ trackX - 1, yOf (n), 2, trackBottom - yOf (n) }, 1);
        // the meter, and a thin line for its recent peak
        const Rect m { meterX - 4, trackTop, 8, trackBottom - trackTop };
        g.setColour (Color::black (0.75f));
        g.fillRoundedRect (m, 1.5f);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (m, 1.5f, 1.0f);
        shownMeter = normOf (meterDb);
        shownHeld = normOf (heldDb);
        if (meterDb > -99 && shownMeter > 0) { g.setColour (colour); g.fillRect ({ m.x + 1, yOf (shownMeter), m.w - 2, trackBottom - 0.5f - yOf (shownMeter) }); }
        if (heldDb > -99 && shownHeld > 0) { g.setColour (Color::white (0.9f)); g.fillRect ({ m.x + 1, yOf (shownHeld) - 0.75f, m.w - 2, 1.5f }); }
        // 0 dB: one bright line across both (a dark edge: it shows on a lit meter too), its number on the left
        const float zero = yOf (normOf (0.0f));
        g.setColour (Color::black (0.85f));
        g.fillRect ({ trackX - 10, zero - 1.5f, meterX + 13 - (trackX - 10), 3 });
        g.setColour (colour::cream);
        g.fillRect ({ trackX - 10, zero - 1, meterX + 13 - (trackX - 10), 2 });
        g.setFont (uiFont (8.5f, true));
        g.drawText ("0", { trackX - 30, zero - 6, 18, 12 }, ui::Justification::Right);
        // the thumb
        const Rect thumb { trackX - 10, yOf (n) - thumbH * 0.5f, 20, thumbH };
        g.setColour (Color::black (0.6f));
        g.fillRoundedRect ({ thumb.x - 0.5f, thumb.y + 1, thumb.w + 1, thumb.h + 1 }, 2.5f);
        g.setGradient (ui::Gradient::linear ({ thumb.x, thumb.y }, Color::fromARGB (0xffe4e6e8), { thumb.x, thumb.bottom() }, Color::fromARGB (0xff7b7e82)));
        g.fillRoundedRect (thumb, 2.5f);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff28292c));
        g.fillRect ({ thumb.x + 3, thumb.y + thumbH * 0.5f - 0.75f, thumb.w - 6, 1.5f });
        g.setColour (dragging ? colour::cream : colour::amber);
        g.setFont (uiFont (9.5f));
        g.drawText (link.text(), { -12, height - 16, width + 24, 14 }, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent& e) override { if (onHover) onHover (false); dragStart = link.norm(); downY = e.position.y; dragging = true; link.begin(); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging) return;
        link.set (dragStart + (downY - e.position.y) / ((trackBottom - trackTop) * (e.modifiers.shift ? 4.0f : 1.0f)));
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setPlainOnce (0.0f); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override { link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f)); sync(); return true; }
private:
    float shown = -1, dragStart = 0, downY = 0, hold = 0, shownMeter = -1, shownHeld = -1;
    bool dragging = false;
};

// M or S beside a fader: on = light with dark ink, off = dark with light ink
class Toggle final : public Synced
{
public:
    Toggle (Link l, std::string t, bool amberOn = false) : link (l), letter (std::move (t)), amber (amberOn) { setInterceptsMouseClicks (true); }
    Link link;
    std::string letter;
    const bool amber;   // (FILTER's ON: amber when on, as the owner's mockup)
    bool on() const { return link.plain() > 0.5f; }
    void sync() override { if (on() != shown) { shown = on(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = on();
        const auto b = getLocalBounds();
        const Rect r { 0.5f, 0.5f, b.w - 1, b.h - 1 };
        if (shown && amber) fillAmber (g, r, 3.0f);
        else
        {
            g.setColour (shown ? colour::cream : Color::fromARGB (0xff1a1a1b));
            g.fillRoundedRect (r, 3.0f);
        }
        if (! shown && over) { g.setColour (Color::white (0.1f)); g.fillRoundedRect (r, 3.0f); }
        if (! (shown && amber)) { g.setColour (shown ? colour::cream : Color::fromARGB (0xff5c5c5c)); g.drawRoundedRect (r, 3.0f, 1.0f); }
        g.setColour (shown ? colour::stripInk : Color::fromARGB (0xffc4c4c4));
        g.setFont (uiFont (letter.size() > 1 ? 8.5f : 9.5f, true));
        g.drawText (letter, r, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent&) override { if (onHover) onHover (false); link.setPlainOnce (on() ? 0.0f : 1.0f); sync(); }
    void mouseEnter (const ui::MouseEvent& e) override { over = true; repaint(); Synced::mouseEnter (e); }
    void mouseExit (const ui::MouseEvent& e) override { over = false; repaint(); Synced::mouseExit (e); }
private:
    bool shown = false, over = false;
};

// FILTER's APPLY TO (0.11.0): FUZZ and ALL side by side in the module's strip, left of its title (as ON is right of it; TOUCH took the
// place under DEPTH they had in the owner's mockup): the chosen one light with dark ink, the other dark with light ink
class TargetChoice final : public Synced
{
public:
    explicit TargetChoice (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;
    static constexpr float buttonW = 36, gap = 3, width = 2 * buttonW + gap, height = 16;
    int chosen() const { return link.plain() > 0.5f ? 1 : 0; }
    Rect button (int i) const { return { (buttonW + gap) * (float) i, 0, buttonW, height }; }
    void sync() override { if (chosen() != shown) { shown = chosen(); repaint(); } }
    void paint (ui::Graphics& g) override
    {
        shown = chosen();
        static const char* names[2] { "FUZZ", "ALL" };
        for (int i = 0; i < 2; ++i)
        {
            const Rect r = button (i), b { r.x + 0.5f, r.y + 0.5f, r.w - 1, r.h - 1 };
            const bool on = i == shown;
            g.setColour (on ? colour::cream : Color::fromARGB (0xff1a1a1b));
            g.fillRoundedRect (b, 3.0f);
            if (! on && i == over) { g.setColour (Color::white (0.1f)); g.fillRoundedRect (b, 3.0f); }
            g.setColour (on ? colour::cream : Color::fromARGB (0xff5c5c5c));
            g.drawRoundedRect (b, 3.0f, 1.0f);
            g.setColour (on ? colour::stripInk : Color::fromARGB (0xffc4c4c4));
            g.setFont (uiFont (8.5f, true));
            g.drawText (names[i], b, ui::Justification::Centred);
        }
    }
    void mouseDown (const ui::MouseEvent& e) override
    {
        if (onHover) onHover (false);
        for (int i = 0; i < 2; ++i)
            if (button (i).contains (e.position) && i != chosen()) { link.setPlainOnce ((float) i); sync(); }
    }
    void mouseMove (const ui::MouseEvent& e) override
    {
        int at = -1;
        for (int i = 0; i < 2; ++i) if (button (i).contains (e.position)) at = i;
        if (at != over) { over = at; repaint(); }
        Synced::mouseMove (e);
    }
    void mouseExit (const ui::MouseEvent& e) override { over = -1; repaint(); Synced::mouseExit (e); }
private:
    int shown = -1, over = -1;
};

// FILTER's screen (0.11.0): the envelope as A, D, S and R set it (time across, each part given room by its length, not to scale), from
// CUTOFF at the foot to CUTOFF + DEPTH at the top, and a dot where it is now (in step with the sound heard). Amber while it works on the
// fuzz, white on everything (as the fuzz's and the output's screens). With TOUCH over 0 the playing shapes it, which no drawing of A D
// S R can show (the owner: the dot jumped with nothing under it): then it draws what it did, the last 3 s scrolling right to left,
// the dot at the newest end, over the A D S R shape (always shown: the owner, as ATTACK and RELEASE shape it even at TOUCH 100 %),
// which keeps a dot of its own.
class EnvelopeView final : public Synced
{
public:
    EnvelopeView (Link a, Link d, Link s, Link r, Link cut, Link dep, Link to, Link feel)
        : attack (a), decay (d), sustain (s), release (r), cutoff (cut), depth (dep), target (to), touch (feel) { setInterceptsMouseClicks (true); }
    Link attack, decay, sustain, release, cutoff, depth, target, touch;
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
        const std::array<float, 8> now { attack.plain(), decay.plain(), sustain.plain(), release.plain(), cutoff.plain(), depth.plain(), target.plain(), tracing() ? 1.0f : 0.0f };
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
        const Color c = onAll() ? Color::white() : colour::amber;
        g.setColour (c.withAlpha (0.18f));   // the A D S R shape, always (ATTACK and RELEASE shape it even at TOUCH 100 %)
        g.fillPath (fill);
        g.setColour (c);
        g.fillPath (line);
        if (tracing())   // TOUCH up: the trace a thin line over the shape, in the other one of amber and white
        {
            g.setColour (onAll() ? colour::amber : Color::white());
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
    std::array<float, 8> drawnFor { -1, -1, -1, -1, -1, -1, -1, -1 };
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
    bool onAll() const { return target.plain() > 0.5f; }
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

// ------------------------------------------------------------------------------------------------ a layer's screen
// Three periods of one layer, as it sounds now, drawn to fill the screen; the bar beside it says how loud the layer is
// in the mix (dB, 60 of them), since its shape alone does not
class WaveView final : public Synced
{
public:
    explicit WaveView (Color c) : colour (c) { setInterceptsMouseClicks (true); }
    const Color colour;
    bool bar = true;                       // (the string's and the mix's have meters of their own)
    float level = -100.0f;                 // dB, falling slowly
    float height = 0.0f;                   // how tall the wave stands now, 0..1 (tests)
    void show (const std::vector<LayerTap::Frame>& frames, Layer layer, size_t from, size_t count, float seconds)
    {
        const auto r = plot();
        float top = 0;
        for (size_t i = 0; i < count; ++i) top = std::max (top, std::abs (frames[from + i][layer]));
        const float db = top > 1e-5f ? 20.0f * std::log10 (top) : -100.0f;
        level = std::max (db, level - 40.0f * seconds);
        // quiet things are drawn small: what is under -46 dB is nearly nothing
        const float scale = 1.0f / std::max (top, 0.005f);
        height = top * scale;
        constexpr int points = 170;
        auto p = path();
        auto f = path();
        f.moveTo ({ r.x, r.y + r.h * 0.5f });
        for (int i = 0; i < points; ++i)
        {
            const float at = count > 1 ? (float) i / (float) (points - 1) * (float) (count - 1) : 0.0f;
            const size_t k = (size_t) at;
            const float t = at - (float) k, a = count ? frames[from + k][layer] : 0.0f, b = k + 1 < count ? frames[from + k + 1][layer] : a;
            const Point q { r.x + r.w * (float) i / (float) (points - 1), r.y + r.h * (0.5f - 0.47f * std::clamp ((a + t * (b - a)) * scale, -1.0f, 1.0f)) };
            if (i == 0) p.moveTo (q); else p.lineTo (q);
            f.lineTo (q);
        }
        f.lineTo ({ r.right(), r.y + r.h * 0.5f });
        f.close();
        line.setStroke (p, { .width = 1.8f, .cap = eacp::GPUWidgets::LineCap::Round, .join = eacp::GPUWidgets::LineJoin::Round });
        fill.setPath (f);
        repaint();
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds(), r = plot();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
        g.setColour (Color::fromARGB (0xff2a2f31));
        g.fillRect ({ r.x, r.y + r.h * 0.5f, r.w, 1 });
        g.setColour (colour.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (colour);
        g.fillPath (line);
        if (! bar) return;
        const Rect track { b.w - 11, 8, 4, b.h - 16 };
        g.setColour (Color::fromARGB (0xff2a2f31));
        g.fillRoundedRect (track, 2);
        const float h = track.h * std::clamp ((level + 60.0f) / 60.0f, 0.0f, 1.0f);
        g.setColour (colour);
        if (h > 1) g.fillRoundedRect ({ track.x, track.bottom() - h, track.w, h }, std::min (2.0f, h * 0.5f));
    }
private:
    using Path = eacp::GPUWidgets::Path;
    ui::PathShape line { *this }, fill { *this };
    static Path path() { Path p; p.setFlatness (0.05f); return p; }
    Rect plot() const { const auto b = getLocalBounds(); return { 6, 8, b.w - (bar ? 22.0f : 12.0f), b.h - 16 }; }
};

// ------------------------------------------------------------------------------------------------ the gate and the leveler
// Two narrow meters, one each side of the string's screen. GATE: the string's level against the gate's setting (a line
// across), bright while the gate is open, an outline only while it is shut. LEV: what the leveler does to the note, up from the zero line
// or down from it. Told apart by light and shape, not by hue.
class SideMeter final : public Synced
{
public:
    enum class Kind { gate, leveler };
    explicit SideMeter (Kind k) : kind (k) { setInterceptsMouseClicks (true); }
    const Kind kind;
    float value = -100.0f, line = 0.0f;        // dB; line: the gate's setting
    bool open = false, idle = false;           // idle: the leveler is at 0 %
    void show (float v, float l, bool isOpen, bool isIdle)
    {
        if (std::abs (v - value) < 0.05f && l == line && isOpen == open && isIdle == idle) return;
        value = v; line = l; open = isOpen; idle = isIdle;
        repaint();
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const Rect r { (b.w - barW) * 0.5f, 0, barW, b.h - 13 };
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (r, 2);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (r, 2, 1);
        const Rect in { r.x + 2, r.y + 2, r.w - 4, r.h - 4 };
        const float lo = kind == Kind::gate ? -80.0f : -12.0f, hi = kind == Kind::gate ? 0.0f : 24.0f;
        auto y = [&] (float db) { return in.y + in.h * (hi - std::clamp (db, lo, hi)) / (hi - lo); };
        if (kind == Kind::gate)
        {
            const Rect f { in.x, y (value), in.w, in.bottom() - y (value) };
            if (f.h > 1)
            {
                g.setColour (open ? colour::cream : colour::dimCream.withAlpha (0.45f));
                if (open) g.fillRect (f); else g.drawRect (f, 1);
            }
            g.setColour (colour::amber);
            g.fillRect ({ r.x - 2, y (line) - 1, r.w + 4, 2 });
        }
        else
        {
            const float zero = y (0), at = y (value);
            if (std::abs (at - zero) > 0.5f) { g.setColour (colour::amber); g.fillRect ({ in.x, std::min (zero, at), in.w, std::abs (at - zero) }); }
            g.setColour (idle ? colour::moduleEdge : colour::cream);
            g.fillRect ({ r.x - 2, zero - 0.5f, r.w + 4, 1 });
        }
        g.setColour (idle ? colour::moduleEdge : colour::dimCream);
        g.setFont (uiFont (7.0f, true));
        g.drawText (kind == Kind::gate ? "GATE" : "LEV", { -4, b.h - 11, b.w + 8, 11 }, ui::Justification::Centred);
    }
private:
    static constexpr float barW = 10;
};
// ------------------------------------------------------------------------------------------------ the notes
// What is being played, as a MIDI editor would show it, always moving from right to left: a bar for each note, its height on the
// screen its pitch, its length how long it sounds, its brightness how hard it was plucked. A bar starts at the pluck, though its
// pitch is known only a moment later. The rows (dark ones: the black keys) glide to keep what is on screen in view.
//   - a pulled string: the bar bends with the pitch. A pitch that glides is the same note; one that jumps is another.
//   - two strings: two bars (TwoNotes.h looks for the second; it needs a sixth of a second of them).
class NoteRoll final : public Synced
{
public:
    NoteRoll() { setInterceptsMouseClicks (true); for (auto& p : ribbons) p = std::make_unique<ui::PathShape> (*this); }
    struct Note
    {
        int midi; double start, end; float strength;        // seconds on the roll's own clock; end < 0: still sounding
        int voice = 0;                                      // 1: the second of two
        double settled = 0; int readings = 0;               // the pitch it began with (its own tuning, not the piano's), from its first readings
        struct Bend { double at; float by; };
        std::vector<Bend> bends;                            // how far it is pulled, semitones, as it goes
        float most = 0;                                     // the furthest
    };
    std::vector<Note> notes;
    static constexpr double span = 4.0;                              // seconds across
    double sinceStart() const { return now - pluckedAt; }            // how long ago the last pluck was
    std::array<int, 2> pairNow() const { return inPair ? std::array<int, 2> { std::min (seen[0], seen[1]), std::max (seen[0], seen[1]) } : std::array<int, 2> { 0, 0 }; }   // the two notes, or 0, 0
    // once a tick: the pitch now (0: none), how many note starts the sound has heard, how loud the string is (dB)
    void tick (float seconds, float hz, long plucks, float db)
    {
        now += seconds;
        if (plucks != heard)
        {
            if (heard >= 0 && plucks > heard) {
                // (two strings beat, and a beat can pass for a pluck: a pair goes on until it is heard to be over)
                if (! inPair) { finish (0, now); strength = 0; }
                pluckedAt = now - 0.5 * seconds;
            }
            heard = plucks;
        }
        strength = std::max (strength, std::clamp ((db + 45.0f) / 35.0f, 0.0f, 1.0f));
        if (db < -90) { finish (0, now); finish (1, now); inPair = false; }
        if (hz > 0)
        {
            const double exact = exactOf (hz);
            knownAt = now;
            auto* n = sounding (0);
            auto* other = sounding (1);
            // (with two strings sounding the follower takes one, then the other: only what fits the first is its)
            if (! inPair || n == nullptr || std::abs (exact - last) < 0.6)
            {
                if (n != nullptr && std::abs (exact - last) >= jump)
                {
                    // so soon after its start: the first reading of this note was wrong, not another note
                    if (now - n->start < settles) { n->midi = (int) std::lround (exact); n->readings = 0; n->bends.clear(); n->most = 0; }
                    else { finish (0, now); n = nullptr; }
                }
                if (n == nullptr && ! (other != nullptr && std::abs (exact - other->midi) < 0.6)) n = begin (0, (int) std::lround (exact), now - pluckedAt < 0.2 ? pluckedAt : after >= 0 && now - after < 0.4 ? after : now);
                after = -1;
                if (n != nullptr) { last = exact; n->strength = std::max (n->strength, strength); pull (*n, exact); }
            }
            unknownFor = 0;
        }
        else if (! inPair && sounding (0) != nullptr && (unknownFor += seconds) > 0.12) finish (0, now - unknownFor);
        while (! notes.empty() && notes.front().end >= 0 && notes.front().end < now - span - 0.2) notes.erase (notes.begin());
        // the rows in view: what is on screen and a little air, at least an octave and a half
        if (! notes.empty())
        {
            double low = 200, high = 0;
            for (const auto& n : notes) { low = std::min (low, n.midi - (double) n.most); high = std::max (high, n.midi + (double) n.most); }
            const double tall = std::max (18.0, high - low + 5), middle = 0.5 * (low + high);
            const double go = 1.0 - std::exp (-seconds / 0.25);
            rows += go * (tall - rows);
            centre += go * (middle - centre);
        }
        shapeRibbons();
        repaint();
    }
    // what TwoNotes found just now (high 0: one note, or none)
    void pair (TwoNotes::Found f)
    {
        if (f.high <= 0)
        {
            hits = 0;
            if (inPair && ++misses >= 4)
            {
                // over: at the last pluck, if there was one just now, else a moment ago
                const bool another = now - pluckedAt < 0.6;
                finish (1, another ? pluckedAt : now - 0.2);
                if (another) { finish (0, pluckedAt); after = pluckedAt; }
                else if (now - knownAt > 0.1) finish (0, now - 0.2);     // (both strings stopped)
                inPair = false;
                misses = 0;
            }
            return;
        }
        misses = 0;
        const int a = (int) std::lround (exactOf (f.low)), b = (int) std::lround (exactOf (f.high));
        hits = a == seen[0] && b == seen[1] ? hits + 1 : 1;
        seen[0] = a; seen[1] = b;
        if (hits < 3) return;                               // (three readings alike: a fifth of a second)
        double from = now - pluckedAt < 0.8 ? pluckedAt : now - 0.2;
        if (! inPair)      // what was read before the two were told apart was neither: bars just begun are theirs
            for (size_t i = notes.size(); i-- > 0;)
                if (const auto& q = notes[i]; now - q.start < 0.75 && q.end >= 0 && q.end - q.start < 0.4 && q.midi != a && q.midi != b) { from = std::min (from, q.start); notes.erase (notes.begin() + (long) i); }
        auto* n = sounding (0);
        if (n != nullptr && n->midi != a && n->midi != b) from = std::min (from, n->start);
        if (n == nullptr) n = begin (0, a, from);
        else if (n->midi != a && n->midi != b) { n->midi = a; n->readings = 0; n->bends.clear(); n->most = 0; }
        last = n->midi;
        const int wanted = n->midi == a ? b : a;
        auto* o = sounding (1);
        if (o != nullptr && o->midi != wanted) { finish (1, now); o = nullptr; }
        if (o == nullptr) begin (1, wanted, from);
        inPair = true;
    }
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour (Color::fromARGB (0xff14181a));
        g.fillRoundedRect (b, 4);
        const Rect r { 3, 3, b.w - 6, b.h - 6 };
        const float row = r.h / (float) rows;
        auto top = [&] (double midi) { return r.y + r.h * 0.5f - (float) (midi - centre + 0.5) * row; };
        auto clipped = [&] (float x, float y, float w, float h)
        {
            const float y0 = std::max (y, r.y), y1 = std::min (y + h, r.bottom()), x0 = std::max (x, r.x), x1 = std::min (x + w, r.right());
            return Rect { x0, y0, std::max (0.0f, x1 - x0), std::max (0.0f, y1 - y0) };
        };
        const int lowest = (int) std::floor (centre - rows / 2) - 1, highest = (int) std::ceil (centre + rows / 2) + 1;
        for (int m = lowest; m <= highest; ++m)
        {
            const int key = ((m % 12) + 12) % 12;
            const bool black = key == 1 || key == 3 || key == 6 || key == 8 || key == 10;
            if (black) { const auto q = clipped (r.x, top (m), r.w, row); if (q.h > 0) { g.setColour (Color::black (0.35f)); g.fillRect (q); } }
            if (key == 0)
            {
                const float y = top (m) + row;
                if (y > r.y && y < r.bottom()) { g.setColour (Color::fromARGB (0xff3b4144)); g.fillRect ({ r.x, y - 0.5f, r.w, 1 }); }
            }
        }
        // the seconds, moving along
        g.setColour (Color::fromARGB (0xff262b2d));
        for (double t = std::ceil (now - span); t < now; t += 1.0) g.fillRect ({ xOf (t, r), r.y, 1, r.h });
        size_t shape = 0;
        for (const auto& n : notes)
        {
            const double end = n.end < 0 ? now : n.end;
            const Color c = n.end < 0 ? Color::fromARGB (0xffffd28a) : colour::amber.withAlpha (0.45f + 0.5f * n.strength);
            const float h = std::max (2.0f, row - 1.0f);
            if (n.most < shownBend)
            {
                const float x0 = xOf (n.start, r), x1 = xOf (end, r);
                const auto q = clipped (x0, top (n.midi) + 0.5f, std::max (1.5f, x1 - x0 - 1.0f), h);
                if (q.w <= 0 || q.h <= 0) continue;
                g.setColour (c);
                g.fillRoundedRect (q, std::min ({ 1.5f, q.w * 0.5f, q.h * 0.5f }));
                continue;
            }
            // pulled: the bar goes with the pitch, a thin line stays where it began
            const auto rail = clipped (xOf (n.start, r), top (n.midi) + 0.5f * row - 0.5f, (float) ((end - n.start) / span) * r.w - 1.0f, 1);
            if (rail.w > 0 && rail.h > 0) { g.setColour (colour::dimCream.withAlpha (0.45f)); g.fillRect (rail); }
            if (shape < ribbons.size()) { g.setColour (c); g.fillPath (*ribbons[shape++]); }
        }
        // the Cs, over everything at the left
        g.setFont (uiFont (7.0f, true));
        g.setColour (colour::dimCream.withAlpha (0.8f));
        for (int m = lowest; m <= highest; ++m)
            if (((m % 12) + 12) % 12 == 0 && top (m) > r.y - 1 && top (m) + row < r.bottom() + 1)
                g.drawText ("C" + std::to_string (m / 12 - 1), { r.x + 2, top (m) + row * 0.5f - 5, 20, 10 }, ui::Justification::Left);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (b, 4, 1);
    }
private:
    static constexpr double settles = 0.17, tooShort = 0.11, jump = 0.75;    // jump: between two ticks, semitones
    static constexpr float shownBend = 0.45f;                                // a note pulled less than this stays a plain bar
    double now = 0, pluckedAt = -1, unknownFor = 0, rows = 18, centre = 36;  // (C2 in the middle to begin with)
    double last = 0, dropped = -1, after = -1, knownAt = -1;   // knownAt: when the follower last knew a note
    long heard = -1;
    float strength = 0;
    bool inPair = false;
    int hits = 0, misses = 0, seen[2] {};
    // the pulled notes' bars, each one shape (slices side by side show their seams)
    std::array<std::unique_ptr<ui::PathShape>, 12> ribbons;
    void shapeRibbons()
    {
        const auto b = getLocalBounds();
        const Rect r { 3, 3, b.w - 6, b.h - 6 };
        const float row = r.h / (float) rows, h = std::max (2.0f, row - 1.0f);
        size_t shape = 0;
        for (const auto& n : notes)
        {
            if (n.most < shownBend) continue;
            if (shape >= ribbons.size()) break;
            std::vector<Point> edge;
            auto add = [&] (double t, float by)
            {
                const float y = r.y + r.h * 0.5f - (float) (n.midi + (double) by - centre + 0.5) * row + 0.5f;
                edge.push_back ({ std::clamp (xOf (t, r), r.x, r.right()), y });
            };
            add (n.start, 0);
            for (const auto& q : n.bends) if (xOf (q.at, r) > r.x - 4) add (q.at, q.by);
            add (n.end < 0 ? now : n.end, n.bends.empty() ? 0.0f : n.bends.back().by);
            eacp::GPUWidgets::Path p;
            p.setFlatness (0.05f);
            for (size_t i = 0; i < edge.size(); ++i) { const Point q { edge[i].x, std::clamp (edge[i].y, r.y, r.bottom()) }; if (i == 0) p.moveTo (q); else p.lineTo (q); }
            for (size_t i = edge.size(); i-- > 0;) p.lineTo ({ edge[i].x, std::clamp (edge[i].y + h, r.y, r.bottom()) });
            p.close();
            ribbons[shape++]->setPath (p);
        }
    }
    static double exactOf (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
    float xOf (double t, const Rect& r) const { return r.right() - (float) ((now - t) / span) * r.w; }
    Note* sounding (int voice)
    {
        for (size_t i = notes.size(); i-- > 0;) if (notes[i].voice == voice && notes[i].end < 0) return &notes[i];
        return nullptr;
    }
    Note* begin (int voice, int midi, double from)
    {
        if (voice == 0 && dropped >= 0 && now - dropped < 0.3) from = std::min (from, dropped);   // (what was taken away was this note's beginning)
        if (voice == 0) dropped = -1;
        for (const auto& n : notes) if (n.voice == voice && n.end >= 0) from = std::max (from, n.end);
        Note n { midi, std::min (from, now), -1.0, strength };
        n.voice = voice;
        notes.push_back (n);
        return &notes.back();
    }
    // how far the string is pulled from where this note settled
    void pull (Note& n, double exact)
    {
        if (now - n.start < 0.1) return;                    // (a pluck is sharp for a moment)
        if (n.readings < 3) { n.settled = (n.settled * n.readings + exact) / (n.readings + 1); ++n.readings; return; }
        const double by = exact - n.settled, size = std::abs (by);
        const double in = std::clamp ((size - 0.12) / 0.25, 0.0, 1.0);      // (under an eighth of a tone: the string's own wavering)
        n.bends.push_back ({ now, (float) (by * in * in * (3 - 2 * in)) });
        n.most = std::max (n.most, (float) size);
    }
    // a note is over; one too short to have been one (a first, wrong reading) is taken away, and the next begins where it did
    void finish (int voice, double at)
    {
        for (size_t i = notes.size(); i-- > 0;)
        {
            auto& n = notes[i];
            if (n.voice != voice || n.end >= 0) continue;
            n.end = std::max (n.start, at);
            if (n.end - n.start < tooShort) { if (voice == 0) dropped = n.start; notes.erase (notes.begin() + (long) i); }
            return;
        }
    }
};
} // namespace

// ================================================================================================================
struct FuzEditor::Page final : ui::ComponentHost
{
    struct Module { std::string title; Rect bounds; };
    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
    };

    FuzPlugin& plugin;
    Root root { *this };
    std::map<std::string, MakeASound::Parameter*> params;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<WaveChoice> waveChoice;
    std::unique_ptr<EnvelopeView> envelope;            // FILTER's screen (0.11.0)
    std::vector<std::unique_ptr<Synced>> others;       // the faders, M and S
    std::array<Fader*, 3> faders {};                   // CLEAN's, SYNTH's, FUZZ's
    std::map<std::string, Synced*> controlFor;
    std::vector<Module> modules;
    // the screens, one a layer
    WaveView stringWave { colour::dimCream }, cleanWave { colour::cream }, synthWave { teal }, fuzzWave { colour::amber }, mixWave { Color::white() };
    SideMeter gateMeter { SideMeter::Kind::gate }, levelerMeter { SideMeter::Kind::leveler };
    float stringDb = -100.0f, liftDb = 0.0f;           // as the two show them
    std::array<WaveView*, layerCount> waves { &stringWave, &cleanWave, &synthWave, &fuzzWave, &mixWave };
    std::vector<LayerTap::Frame> frames;
    std::string note;                                  // "" = none now
    float hz = 0.0f, noteHeld = 0.0f, lockHeld = 0.0f; // held a moment, so a new pluck does not make them flicker
    HoverArea noteArea;
    NoteRoll roll;
    TwoNotes twoNotes;
    std::vector<LayerTap::Frame> lately;
    std::vector<float> stringLately;
    int lookTurn = 0;
    mv::Theme theme = meterTheme();
    mv::LevelMeter inMeter { theme }, outMeter { theme };
    fx::PeakMeter inPeak, outPeak;
    float limiting = 0.0f;
    Button match, helpKey;
    ny::GuideButton guideButton { "DeepFuzz", "deepfuzz-releases" };
    // the credits window (the owner, 2026-12-24: in every app and plug-in): a click on NY | DeepFuzz opens it
    ny::CreditsMark creditsMark;
    ny::CreditsCard credits { creditsText() };
    static ny::CreditsText creditsText()   // (as docs/licenses.txt, which it shows too)
    {
        return { "DeepFuzz", FUZ_VERSION_STRING,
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

    // A music app works ahead: the newest sound is heard later (54 ms in Logic with large blocks, 352 ms in a song with slow
    // plug-ins on other tracks). So everything
    // that moves with the sound is read once a tick, and the panel shows the reading whose sound is being heard now
    // (HeardTime). Not the loudness and MATCH: those measure, they show no moment.
    struct Live
    {
        double played = 0;                             // the plug-in's seconds at this reading
        bool playing = false, open = false, locked = false;
        float hz = 0, stringDb = -100, liftDb = 0, inPeak = 0, outPeak = 0, limiterGain = 1;
        float filterEnv = 0, filterShape = 0, filterStageTime = 0;   // FILTER's envelope (0.11.0); A D S R's alone
        float filterHigh = 0;                          // ... the highest it reached since the reading before
        int filterStage = 0;
        long plucks = 0;
        void absorb (const Live& b)                    // a late timer passes over the reading before this one: its peaks still show
        {
            inPeak = std::max (inPeak, b.inPeak);
            outPeak = std::max (outPeak, b.outPeak);
            limiterGain = std::min (limiterGain, b.limiterGain);
            filterHigh = std::max (filterHigh, b.filterHigh);
        }
    };
    Live live;                                         // the one to show
    ny::HeardDelay<Live> heardDelay;
    double testWait = 0, testNow = 0;                  // (driven by hand: no wait, or what a test asks for; the ticks are the clock)
    Live readLive (float seconds)
    {
        auto& e = plugin.sound();
        Live l;
        l.played = played;
        l.playing = silentFor <= 0.2f;
        l.open = l.playing && e.shownOpen();
        l.locked = l.playing && e.shownLocked();
        l.hz = l.playing ? e.shownHz() : 0.0f;
        l.stringDb = l.playing ? e.shownStringDb() : -100.0f;
        l.liftDb = l.open ? e.shownLiftDb() : 0.0f;
        l.plucks = e.shownPlucks();
        l.filterEnv = l.playing ? e.shownFilterEnvelope() : 0.0f;
        l.filterShape = l.playing ? e.shownFilterShape() : 0.0f;
        l.filterStage = l.playing ? e.shownFilterStage() : 0;
        l.filterStageTime = e.shownFilterStageTime();
        if (seconds > 0) { const float high = e.takeFilterEnvelopeHigh(); l.filterHigh = l.playing ? high : 0.0f; }
        if (seconds > 0) { l.inPeak = plugin.takeInputPeak(); l.outPeak = plugin.takeOutputPeak(); l.limiterGain = e.takeLowestLimiterGain(); }
        return l;
    }
    // the layers' newest frames, as many as asked for, up to the moment being shown
    void readShown (std::vector<LayerTap::Frame>& into, size_t count)
    {
        const size_t behind = (size_t) std::round (std::clamp (played - live.played, 0.0, FuzPlugin::longestWait) * plugin.sampleRate());
        plugin.sound().layers.readLatest (into, (int) (count + behind));
        into.resize (into.size() - std::min (into.size(), behind));
    }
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
        if (credits.keyDown (key)) return;   // (open, it takes Esc; every other key still goes on to the host)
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

    explicit Page (FuzPlugin& p) : plugin (p)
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
    Knob& knob (const std::string& path, const std::string& label, float cx, float cy, float r, float w = 76.0f)
    {
        auto k = std::make_unique<Knob> (link (path), label, r);
        root.addAndMakeVisible (*k);
        k->setBounds ({ cx - w * 0.5f, cy - r - Knob::top, w, Knob::heightFor (r) });
        controlFor[path] = k.get();
        knobs.push_back (std::move (k));
        return *knobs.back();
    }
    Knob& smallKnob (const std::string& path, const std::string& label, float cx, float cy, float w = 62)   // (SYNTH's two rows)
    {
        constexpr float r = 13;
        auto& k = knob (path, label, cx, cy, r, w);
        k.compact = true;
        k.setBounds ({ cx - w * 0.5f, cy - r - Knob::top, w, Knob::compactHeightFor (r) });
        return k;
    }
    template <typename C> void screen (C& c, Rect r) { root.addAndMakeVisible (c); c.setBounds (r); }

    static float laneTop (int i) { return topRow + laneStep * (float) i; }
    static float laneKnobY (int i) { return laneTop (i) + 86.0f; }
    // the lanes' screens; STRING's and OUTPUT's line up with CLEAN's, the notes with SYNTH's (the owner, 2026-12-19)
    static constexpr float screenH = laneH - titleH - 6 - pad;
    static float screenY (int lane) { return laneTop (lane) + titleH + 6; }
    // 0.10.0: SYNTH and FUZZ have five columns of small knobs in two rows (from the lane's top), SYNTH's first WAVE over WIDTH; every lane
    // ends in its fader with M and S, after a line at dividerX
    static constexpr float gridX = laneX + 225.0f, gridStep = 66.0f, gridRowY[2] { 56.0f, 126.0f };   // (FUZZ's knobs on SYNTH's first four columns: the owner, 2026-12-20)
    static constexpr float dividerX = laneX + laneW - 90.0f, levelMid = laneX + laneW - 46.0f;   // the LEVEL space after the line, and its middle
    static constexpr float filterScreenW = 172.0f, filterLineX = outX + pad + filterScreenW + 6;   // FILTER: its screen's width, the line after A D S R
    template <typename C> C& add (std::unique_ptr<C> c, const std::string& path, Rect r)
    {
        root.addAndMakeVisible (*c);
        c->setBounds (r);
        controlFor[path] = c.get();
        auto& done = *c;
        others.push_back (std::move (c));
        return done;
    }

    void layout()
    {
        // the string: what comes in and which note it is
        const float sc = stringX + sideW * 0.5f;
        modules.push_back ({ "STRING", { stringX, topRow, sideW, bodyH } });
        stringWave.bar = mixWave.bar = false;
        constexpr float meterW = 24;
        screen (stringWave, { stringX + 6 + meterW, screenY (0), sideW - 12 - 2 * meterW, screenH });
        screen (gateMeter, { stringX + 5, screenY (0), meterW, screenH + 13 });
        screen (levelerMeter, { stringX + sideW - 5 - meterW, screenY (0), meterW, screenH + 13 });
        screen (noteArea, { stringX + pad, 242, sideW - 2 * pad, 28 });
        screen (roll, { stringX + 6, screenY (1), sideW - 12, screenH });
        knob ("String/Input", "INPUT", sc - 36, 450, 17, 70);
        knob ("String/Leveler", "LEVELER", sc + 36, 450, 17, 70);
        knob ("String/Gate", "GATE", sc - 36, 544, 17, 70);
        knob ("String/Release", "RELEASE", sc + 36, 544, 17, 70);

        // the lanes: each a screen, its knobs, its fader with M and S
        struct One { const char *path, *label; };
        const char* layerNames[3] { "Clean", "Synth", "Fuzz" };
        const One cleanKnobs[5] { { "Clean/Low cut", "LOW CUT" }, { "Clean/Top", "TOP" }, { "Clean/Even", "EVEN" }, { "Clean/Punch", "PUNCH" }, { "Clean/Warmth", "WARMTH" } };
        WaveView* screens[3] { &cleanWave, &synthWave, &fuzzWave };
        for (int i = 0; i < 3; ++i)
        {
            const float top = laneTop (i);
            modules.push_back ({ i == 0 ? "CLEAN" : i == 1 ? "SYNTH" : "FUZZ", { laneX, top, laneW, laneH } });
            screen (*screens[i], { laneX + pad, screenY (i), 172, screenH });
            const std::string at = layerNames[i];
            screens[i]->bar = false;   // (the fader's meter shows it now)
            faders[(size_t) i] = &add (std::make_unique<Fader> (link (at + "/Level"), screens[i]->colour), at + "/Level", { levelMid - Fader::width * 0.5f, top + 30, Fader::width, Fader::height });
            const float middle = top + 30 + (Fader::trackTop + Fader::trackBottom) * 0.5f + 8;   // M left of the pair, S right of it
            add (std::make_unique<Toggle> (link (at + "/Mute"), "M"), at + "/Mute", { levelMid - 39, middle - 9, 18, 18 });
            add (std::make_unique<Toggle> (link (at + "/Solo"), "S"), at + "/Solo", { levelMid + 21, middle - 9, 18, 18 });
        }
        for (int k = 0; k < 5; ++k) knob (cleanKnobs[k].path, cleanKnobs[k].label, gridX + gridStep * (float) k, laneKnobY (0), 23, gridStep);   // (on SYNTH's and FUZZ's columns: the owner, 2026-12-20)
        // SYNTH (0.10.0): WAVE over WIDTH, then the tone over the movement
        {
            const float top = laneTop (1);
            waveChoice = std::make_unique<WaveChoice> (link ("Synth/Wave"));
            root.addAndMakeVisible (*waveChoice);
            waveChoice->setBounds ({ gridX - WaveChoice::width * 0.5f, top + 34, WaveChoice::width, WaveChoice::height });
            controlFor["Synth/Wave"] = waveChoice.get();
            smallKnob ("Synth/Width", "WIDTH", gridX, top + gridRowY[1]);
            const One rows[2][4] { { { "Synth/Cutoff", "CUTOFF" }, { "Synth/Resonance", "RESONANCE" }, { "Synth/Detune", "DETUNE" }, { "Synth/Sub", "SUB" } },
                                   { { "Synth/Sweep", "SWEEP" }, { "Synth/Sweep rise", "RISE" }, { "Synth/Sweep fall", "FALL" }, { "Synth/Follow", "FOLLOW" } } };
            for (int r = 0; r < 2; ++r)
                for (int k = 0; k < 4; ++k)
                    smallKnob (rows[r][k].path, rows[r][k].label, gridX + gridStep * (float) (k + 1), top + gridRowY[r]);
        }
        // FUZZ (0.10.0): what goes in and how hard, over how it grows into a note
        {
            const float top = laneTop (2);
            const One rows[2][5] { { { "Fuzz/Source", "SOURCE" }, { "Fuzz/Low cut", "LOW CUT" }, { "Fuzz/Sustain", "SUSTAIN" }, { "Fuzz/Tone", "TONE" }, { "Fuzz/Mids", "MIDS" } },
                                   { { "Fuzz/Swell", "SWELL" }, { "Fuzz/Swell time", "SWELL TIME" }, { "Fuzz/Bias", "BIAS" }, { "Fuzz/Octave", "OCTAVE" }, { nullptr, nullptr } } };
            for (int r = 0; r < 2; ++r)
                for (int k = 0; k < 5; ++k)
                    if (rows[r][k].path != nullptr) smallKnob (rows[r][k].path, rows[r][k].label, gridX + gridStep * (float) k, top + gridRowY[r]);
        }

        // what comes out (0.11.0, the owner's mockup B: over the first two lanes, wider; the meters beside GLUE, OUTPUT and MATCH)
        const float mc = outX + 70, oc = outX + 212;   // the meters' middle, the knobs'
        modules.push_back ({ "OUTPUT", { outX, topRow, outW, laneStep + laneH } });
        screen (mixWave, { outX + pad, screenY (0), outW - 2 * pad, screenH });
        inMeter.showScale = outMeter.showScale = false;
        inMeter.caption = "IN"; outMeter.caption = "OUT";
        screen (inMeter, { mc - 34, 242, 22, 168 });
        screen (outMeter, { mc + 12, 242, 22, 168 });
        screen (meterArea, { mc - 40, 242, 80, 168 });
        knob ("Output/Glue", "GLUE", oc - 36, 280, 19, 70);
        knob ("Output/Level", "OUTPUT", oc + 36, 280, 19, 70);
        loudnessAt = { oc - 72, 354, 144, 14 };
        screen (match, { oc - 46, 376, 92, 22 });
        // the envelope filter (0.11.0): on FUZZ's row, beside it. Its screen over A D S R, a line, then CUTOFF DEPTH / EMPHASIS TOUCH; FUZZ | ALL and ON in its strip
        {
            const float top = laneTop (2), ax = outX + pad, ky = top + gridRowY[1];
            modules.push_back ({ "FILTER", { outX, top, outW, laneH } });
            envelope = std::make_unique<EnvelopeView> (link ("Filter/Attack"), link ("Filter/Decay"), link ("Filter/Sustain"), link ("Filter/Release"),
                                                       link ("Filter/Cutoff"), link ("Filter/Depth"), link ("Filter/Apply to"), link ("Filter/Touch"));
            screen (*envelope, { ax, top + 30, filterScreenW, 68 });
            const char* adsr[4][2] { { "Filter/Attack", "A" }, { "Filter/Decay", "D" }, { "Filter/Sustain", "S" }, { "Filter/Release", "R" } };
            for (int k = 0; k < 4; ++k) smallKnob (adsr[k][0], adsr[k][1], ax + 21.5f + 43.0f * (float) k, ky, 43);
            const float c1 = filterLineX + 33, c2 = filterLineX + 95;
            smallKnob ("Filter/Cutoff", "CUTOFF", c1, top + gridRowY[0]);
            smallKnob ("Filter/Depth", "DEPTH", c2, top + gridRowY[0]);
            smallKnob ("Filter/Emphasis", "EMPHASIS", c1, ky);
            smallKnob ("Filter/Touch", "TOUCH", c2, ky);
            add (std::make_unique<TargetChoice> (link ("Filter/Apply to")), "Filter/Apply to", { outX + 12, top + 4, TargetChoice::width, TargetChoice::height });
            add (std::make_unique<Toggle> (link ("Filter/On"), "ON", true), "Filter/On", { outX + outW - 44, top + 4, 32, 16 });
        }
        match.text = "MATCH";
        match.onClick = [this] { pressMatch(); };
        screen (helpKey, { panelW - cheekW - margin - 146, 14, 52, 20 });
        helpKey.text = "HELP";
        helpKey.size = 9.0f;
        helpKey.onClick = [this] { pressHelp(); };
        root.addAndMakeVisible (guideButton);   // the "?" at the header's right end: opens the guide
        guideButton.setBounds ({ panelW - cheekW - margin - 18, 15, 18, 18 });
        guideButton.font = [] (float size) { return uiFont (size, true); };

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

        // the balloons: every control, and over them all the balloon itself
        addHelp ("Presets", presetBar);
        for (auto& [path, c] : controlFor) addHelp (path, *c);
        addHelp ("String", stringWave);
        addHelp ("Gate meter", gateMeter);
        addHelp ("Leveler meter", levelerMeter);
        addHelp ("Notes", roll);
        addHelp ("Clean wave", cleanWave);
        addHelp ("Synth wave", synthWave);
        addHelp ("Fuzz wave", fuzzWave);
        addHelp ("Filter envelope", *envelope);
        addHelp ("Mix wave", mixWave);
        addHelp ("Meters", meterArea);
        addHelp ("Match", match);
        addHelp ("Help", helpKey);
        root.addChildComponent (balloon);
        // the credits window: its mark over the drawn NY | DeepFuzz, the card itself in front of everything
        root.addAndMakeVisible (creditsMark);
        creditsMark.setBounds ({ cheekW + margin, 4, 205, 40 });
        creditsMark.onClick = [this] { credits.open(); };
        root.addChildComponent (credits);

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
            userSettings = values.empty() ? std::optional<Settings>() : FuzPlugin::settingsOf (values);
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
        const auto wanted = FuzPlugin::settingsOf (values);   // (a copy: if the host makes us wait meanwhile, the timer can read userSettings afresh)
        userSettings = wanted;
        plugin.choosePreset (wanted, { true, name });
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
        savePrompt.open (from.user ? from.name : "My DeepFuzz");
    }
    bool savePreset (const std::string& wanted)
    {
        const auto name = UserPresets::cleanName (wanted);
        const auto now = plugin.settings();
        if (! userPresets().save (name, FuzPlugin::valuesOf (now))) return false;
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
        auto out = link ("Output/Level");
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

    // ---------------------------------------------------------------- the screens
    static std::string nameOf (float f)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (f / 440.0));
        return names[((midi % 12) + 12) % 12] + std::to_string (midi / 12 - 1);
    }
    void updateNote (float seconds)
    {
        const float now = live.hz;
        const auto was = note;
        const bool wasLocked = lockHeld > 0;
        const float wasHz = hz;
        if (now > 0) { hz = now; note = nameOf (now); noteHeld = 0.2f; }
        else if ((noteHeld -= seconds) <= 0) note.clear();
        if (now > 0 && live.locked) lockHeld = 0.2f; else lockHeld = std::max (0.0f, lockHeld - seconds);
        if (note != was || wasLocked != (lockHeld > 0) || std::abs (hz - wasHz) > 0.05f) root.repaint();
    }
    void updateWaves (float seconds)
    {
        const double rate = plugin.sampleRate();
        const double period = note.empty() || hz < 20 ? 0.015 * rate : rate / hz;
        const size_t shown = (size_t) (3 * period), spare = (size_t) (2 * period) + 2;
        if (! live.playing) frames.clear();            // the music app is stopped: nothing sounds
        else readShown (frames, shown + spare);
        size_t from = 0, count = std::min (frames.size(), shown);
        if (frames.size() >= shown + spare)
        {
            // stand still: start where the string's fundamental is at the same point of its turn every time
            double re = 0, im = 0;
            const size_t look = (size_t) (2 * period);
            for (size_t i = 0; i < look; ++i)
            {
                const double a = 6.283185307179586 * (double) i / period;
                re += frames[spare + i][string] * std::cos (a);
                im -= frames[spare + i][string] * std::sin (a);
            }
            double turn = -std::atan2 (im, re) / 6.283185307179586;     // periods from `spare` to a crest
            turn -= std::ceil (turn);                                   // -1 .. 0: earlier, where there are samples
            from = (size_t) std::max (0.0, (double) spare + turn * period);
        }
        for (int l = 0; l < layerCount; ++l) waves[(size_t) l]->show (frames, (Layer) l, from, count, seconds);
        // the faders' meters: what is heard of each layer (the screens' own reading, which waits for the sound), nothing while muted
        const auto on = [this] (const char* p) { return link (p).plain() > 0.5f; };
        const bool solo = on ("Clean/Solo") || on ("Synth/Solo") || on ("Fuzz/Solo");
        const bool heard[3] { solo ? on ("Clean/Solo") : ! on ("Clean/Mute"), solo ? on ("Synth/Solo") : ! on ("Synth/Mute"), solo ? on ("Fuzz/Solo") : ! on ("Fuzz/Mute") };
        const Layer layer[3] { clean, synth, fuzz };
        for (size_t i = 0; i < 3; ++i)
            if (faders[i] != nullptr) faders[i]->setMeter (heard[i] ? waves[(size_t) layer[i]]->level : -100.0f, seconds);
    }

    // ---------------------------------------------------------------- the timer
    void refresh (float seconds)
    {
        for (auto& k : knobs) k->sync();
        if (waveChoice) waveChoice->sync();
        for (auto& o : others) o->sync();
        updatePresetBar();
        if (! over.empty() && ! balloon.isVisible() && seconds > 0 && overFor < restSeconds
            && (overFor += seconds) >= restSeconds && Help::shared().wants (over)) showBalloon (over);
        if (helpKey.lit != Help::shared().always()) { helpKey.lit = Help::shared().always(); helpKey.repaint(); }   // (another DeepFuzz's)
        // how much sound came since the last look (none while the music app is stopped)
        const double now = plugin.secondsPlayed(), fresh = std::clamp (now - played, 0.0, 1.0);
        played = now;
        silentFor = fresh > 0 ? 0.0f : silentFor + seconds;
        if (timer && seconds > 0) live = heardDelay.push (readLive (seconds), plugin.heardClock.secondsToWait (plugin.sampleRate(), seconds));
        else if (! timer)
        {
            using Clock = std::chrono::steady_clock;
            testNow += seconds;
            live = heardDelay.push (readLive (seconds), testWait, Clock::time_point (std::chrono::duration_cast<Clock::duration> (std::chrono::duration<double> (testNow))));
        }
        updateNote (seconds);
        {   // the notes, on and on, also while the music app is stopped
            roll.tick (seconds, live.open ? live.hz : 0.0f, live.plucks, live.stringDb);
            if (++lookTurn % 2 == 0 && seconds > 0)      // (15 times a second) two strings at once?
            {
                const double rate = plugin.sampleRate(), pluck = roll.sinceStart() - 0.03, since = pluck < TwoNotes::shortest ? TwoNotes::longest : std::min (pluck, TwoNotes::longest);
                TwoNotes::Found f;
                if (live.open)
                {
                    readShown (lately, (size_t) (since * rate));
                    stringLately.resize (lately.size());
                    for (size_t i = 0; i < lately.size(); ++i) stringLately[i] = lately[i][string];
                    f = twoNotes.find (stringLately, rate);
                }
                const auto was = roll.pairNow();
                roll.pair (f);
                if (roll.pairNow() != was) root.repaint();
            }
        }
        {
            stringDb = std::max (live.stringDb, stringDb - 60.0f * seconds);
            liftDb = live.liftDb + std::exp (-seconds / 0.05f) * (liftDb - live.liftDb);
            if (live.open != gateMeter.open) root.repaint();   // (the line under the note says so too)
            gateMeter.show (stringDb, link ("String/Gate").plain(), live.open, false);
            levelerMeter.show (liftDb, 0.0f, true, link ("String/Leveler").plain() < 0.5f);
        }
        updateWaves (seconds);
        if (seconds > 0) envelope->push (std::max (live.filterHigh, live.filterEnv));
        envelope->show (live.filterEnv, live.filterStage, live.filterStageTime, live.filterShape);
        if (seconds > 0)
        {
            inPeak.update (live.inPeak, seconds);
            outPeak.update (live.outPeak, seconds);
            const float limited = -20.0f * std::log10 (std::max (1e-4f, live.limiterGain));
            limiting = std::max (limited, limiting - 6.0f * seconds);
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
        if (auto* host = root.getHost(); host != nullptr && metal().isValid())      // the frame, the plates and their strips
            g.drawImage (host->getImageCache().get (metal()), b);
        const float L = cheekW + margin + 4;
        g.setColour (colour::cream);
        g.setFont (serifFont (22, false));
        g.drawText ("NY", { L, 9.0f + lockupNyDy, 36, 30 }, ui::Justification::Left);
        g.setColour (colour::dimCream.withAlpha (0.6f));
        g.fillRect ({ lockupLineX, lockupInkTop, 1, lockupInkBottom - lockupInkTop });
        g.setColour (colour::amber);
        g.setFont (serifFont (30, true));
        g.drawText ("DeepFuzz", { L + 49, 4, 180, 40 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.setFont (uiFont (9.5f, true));
        g.setLetterSpacing (2.0f);
        g.drawText ("LIVE SYNTH FUZZ", { lockupSubX, 17 + lockupSubDy, 200, 14 }, ui::Justification::Left);
        g.setLetterSpacing (0.0f);
        g.setFont (uiFont (8.0f));
        g.drawText ("LATENCY 0.0 ms", { b.w - cheekW - margin - 224, 16, 200, 14 }, ui::Justification::Right);
        for (const auto& m : modules)
        {
            const Rect strip { m.bounds.x + 3, m.bounds.y + 3, m.bounds.w - 6, titleH - 6 };
            g.setColour (colour::stripInk);
            g.setFont (uiFont (9.5f, true));
            g.setLetterSpacing (1.5f);
            g.drawText (m.title, strip, ui::Justification::Centred);
            g.setLetterSpacing (0.0f);
        }
        // the note, in one line between the two screens: its name, and beside it its frequency and what the sound is made of now
        const auto two = roll.pairNow();
        const bool both = two[0] > 0, now = both || ! note.empty();
        const Rect s = modules[0].bounds;
        char buf[32];
        g.setColour (now ? colour::amber : colour::dimCream.withAlpha (0.5f));
        g.setFont (uiFont (both ? 15.0f : 21.0f, true));
        auto named = [] (int m) { return nameOf (440.0f * std::pow (2.0f, (float) (m - 69) / 12.0f)); };
        g.drawText (both ? named (two[0]) + " " + named (two[1]) : now ? note : "-", { s.x + 10, 243, both ? 76.0f : 46.0f, 26 }, ui::Justification::Left);
        g.setFont (uiFont (10.0f));
        g.setColour (now ? colour::cream : colour::dimCream);
        if (both) std::snprintf (buf, sizeof (buf), "2 notes"); else if (now) std::snprintf (buf, sizeof (buf), "%.1f Hz", hz); else std::snprintf (buf, sizeof (buf), "play a note");
        g.drawText (buf, { s.x + 56, now ? 243.0f : 249.0f, s.w - 66, 14 }, ui::Justification::Right);
        if (now)
        {
            g.setColour (lockHeld > 0 && gateMeter.open ? teal : colour::dimCream);
            g.setFont (uiFont (7.5f, true));
            g.drawText (! gateMeter.open ? "GATE SHUT" : lockHeld > 0 ? "LOCKED" : "SHAPING", { s.x + 56, 257, s.w - 66, 11 }, ui::Justification::Right);
        }
        // the lines between things
        g.setColour (colour::moduleEdge);
        for (int i = 0; i < 3; ++i) g.fillRect ({ dividerX, laneTop (i) + titleH + 10, 1, laneH - titleH - 22 });
        g.fillRect ({ filterLineX, laneTop (2) + titleH + 10, 1, laneH - titleH - 22 });
        // TONE's two ends
        const float tx = gridX + gridStep * 3, ty = laneTop (2) + gridRowY[0] - 33;
        g.setColour (colour::dimCream);
        g.setFont (uiFont (8.0f, true));
        g.drawText ("GRIT", { tx - 38, ty, 30, 10 }, ui::Justification::Centred);
        g.drawText ("FIZZ", { tx + 8, ty, 30, 10 }, ui::Justification::Centred);
        g.setColour (loudness == "LIMITING" ? colour::amber : colour::cream);
        g.setFont (uiFont (9.5f, true));
        g.drawText (loudness, loudnessAt, ui::Justification::Centred);
    }
    // the lockup (NY's rule), measured on the drawn letters (2026-12-19, the panel picture at 2x): DeepFuzz 13.5 .. 34.5, centre 24; NY
    // 16.5 .. 31.5, centre 24; the line midway between NY's last ink (71) and the D's first (84); the subtitle 10 after the last z (235)
    static constexpr float lockupNyDy = 0.5f, lockupSubDy = 0.0f, lockupSubX = 245.5f;
    static constexpr float lockupLineX = 77.25f, lockupInkTop = 13.5f, lockupInkBottom = 34.5f;
};

// ================================================================================================================
FuzEditor::FuzEditor (FuzPlugin& p) : plugin (p) {}
FuzEditor::~FuzEditor() = default;

FuzEditor::Page& FuzEditor::ensurePage() const
{
    auto& self = const_cast<FuzEditor&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds ({ 0, 0, self.page->width, self.page->height });
        self.page->resized();
    }
    return *self.page;
}

eacp::Graphics::View& FuzEditor::view() { return ensurePage(); }
MakeASound::EditorSize FuzEditor::initialSize() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void FuzEditor::onAttached() { ensurePage().refresh (0.0f); ensurePage().startTimer(); }
void FuzEditor::onRemoved() { if (page != nullptr) page->stopTimer(); }
void FuzEditor::tick (float seconds) { ensurePage().refresh (seconds); }
void FuzEditor::holdBack (double seconds) { ensurePage().testWait = seconds; }
void FuzEditor::pressMatch() { ensurePage().pressMatch(); }
std::pair<float, float> FuzEditor::screenPlace (const std::string& which) const
{
    auto& p = ensurePage();
    const ui::Component& c = which == "string" ? (const ui::Component&) p.stringWave : which == "clean" ? p.cleanWave : which == "synth" ? p.synthWave : which == "mix" ? (const ui::Component&) p.mixWave : p.roll;
    return { c.getBounds().y, c.getBounds().h };
}
std::vector<std::array<double, 5>> FuzEditor::rollNotes() const
{
    std::vector<std::array<double, 5>> v;
    for (const auto& n : ensurePage().roll.notes) v.push_back ({ (double) n.midi, n.end < 0 ? -1.0 : n.end - n.start, n.start, (double) n.voice, (double) n.most });
    return v;
}
bool FuzEditor::hasBackground() const { return metal().isValid() && metal().width() == 2 * (int) panelW && metal().height() == 2 * (int) panelH; }
std::string FuzEditor::noteName() const { return ensurePage().note; }
std::string FuzEditor::loudnessText() const { return ensurePage().loudness; }
std::string FuzEditor::matchLabel() const { return ensurePage().match.text; }
void FuzEditor::hover (const std::string& control) { ensurePage().hover (control); }
float FuzEditor::waveHeight (int layer) const { return ensurePage().waves[(size_t) layer]->height; }
float FuzEditor::gateLevel() const { return ensurePage().gateMeter.value; }
bool FuzEditor::gateOpen() const { return ensurePage().gateMeter.open; }
float FuzEditor::levelerDb() const { return ensurePage().levelerMeter.value; }
float FuzEditor::waveLevel (int layer) const { return ensurePage().waves[(size_t) layer]->level; }
float FuzEditor::laneMeter (int lane) const { return ensurePage().faders[(size_t) lane]->meterDb; }
void FuzEditor::pressHelp() { ensurePage().pressHelp(); }
void FuzEditor::openPresets (bool open) { ensurePage().openPresets (open); }
void FuzEditor::chooseFactory (int index) { ensurePage().chooseFactory (index); }
void FuzEditor::chooseUser (const std::string& name) { ensurePage().chooseUser (name); }
void FuzEditor::stepPreset (int direction) { ensurePage().stepPreset (direction); }
bool FuzEditor::savePreset (const std::string& name) { return ensurePage().savePreset (name); }
void FuzEditor::deletePreset (const std::string& name) { ensurePage().deletePreset (name); }
void FuzEditor::openSave() { ensurePage().openSave(); }
std::string FuzEditor::presetTitle() const
{
    auto& p = ensurePage();
    p.updatePresetBar();
    return (p.presetBar.category.empty() ? "" : p.presetBar.category + ": ") + p.presetBar.title + (p.presetBar.edited ? " *" : "");
}
void FuzEditor::useUserFolder (const std::string& folder, const std::string& trash)
{
    userPresets() = UserPresets (folder);
    userPresets().trash = trash;
}
std::string FuzEditor::balloonTitle() const { return ensurePage().balloon.isVisible() ? ensurePage().balloon.text.title : ""; }
bool FuzEditor::balloonFits() const { return ensurePage().balloon.fits; }
bool FuzEditor::showsParameter (const std::string& path) const { return ensurePage().controlFor.count (path) > 0; }

std::vector<std::string> FuzEditor::creditsProblems()
{
    auto& p = ensurePage();
    return ny::creditsCardProblems (p, p.credits, { 90, 24 }, "DeepFuzz", FUZ_VERSION_STRING);
}
void FuzEditor::showCredits (bool show) { if (show) ensurePage().credits.open(); else ensurePage().credits.close(); }

std::vector<unsigned char> FuzEditor::snapshotPNG (float scale)
{
    const auto image = ensurePage().renderToImage (scale);
    if (! image.isValid()) return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}
} // namespace fuz
