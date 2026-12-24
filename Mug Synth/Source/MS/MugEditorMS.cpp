#include "MugEditorMS.h"
#include "HostKeys.h"
#include "MugSynthMS.h"
#include "UserPresetsMS.h"
#include "PresetViews/PresetViews.h"
#include "../Presets.h"

#include <ResEmbed/ResEmbed.h>
#include <GuideButton/GuideButton.h>
#include <eacp/Core/Core.h>
#include <eacp/UI/UI.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>

namespace mug::ms
{
namespace ui = eacp::UI;
namespace gw = eacp::GPUWidgets;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look
// Layout grid (pixels). Every control sits in a fixed-size cell.
constexpr int cellW = 74, cellH = 96, pad = 10, titleH = 28;
constexpr int cheekW = 26, margin = 12, headerH = 50;
constexpr int panelW = 1096, panelH = 628;   // the window (1.7.0; 1438 wide until 1.6.8). Another size or plate: make Resources/panel.jpg again
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // the knobs' travel: 216 deg .. 504 deg (7 to 5 o'clock)
constexpr float twoPi = 6.28318531f;

namespace colour
{
    const Color panel      = Color::fromARGB (0xff151413);
    const Color module     = Color::fromARGB (0xff1d1c1a);
    const Color moduleEdge = Color::fromARGB (0xff3b3834);
    const Color rule       = Color::fromARGB (0x4d9a9891);   // the thin lines between rows, on the metal (1.5.0)
    const Color cream      = Color::fromARGB (0xffece5d3);
    const Color dimCream   = Color::fromARGB (0xff9d968a);
    const Color amber      = Color::fromARGB (0xfff2a33a);
    const Color stereoBg   = Color::fromARGB (0xff14212b);
    const Color stereoEdge = Color::fromARGB (0xff2f4a5a);
    const Color teal       = Color::fromARGB (0xff45c6cf);
    const Color orange     = Color::fromARGB (0xffff8a3d);
    const Color hot        = Color::fromARGB (0xffff5a2a);   // pressure (the mod wheel is amber)
    const Color wheelRing  = Color::fromARGB (0xffffe9a0);   // 1.6.2: the mod wheel's rings, pale yellow: far lighter than
                                                              // pressure's orange-red, and on the knob's rim, not outside it
    const Color ink        = Color::fromARGB (0xff0e0e0d);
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


Rect rect (float x, float y, float w, float h) { return { x, y, w, h }; }
Rect centred (Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }
Rect reduced (const Rect& r, float dx, float dy) { return { r.x + dx, r.y + dy, r.w - 2 * dx, r.h - 2 * dy }; }
Rect reduced (const Rect& r, float d) { return reduced (r, d, d); }

// The NY title (the owner's rule for every NY app, applied to Mug 1.4.9): NY (upright bold Georgia), a thin line,
// "Mug" (bold italic Georgia), "S Y N T H". (x, y) = the top left of a 50-px header band; s scales it (the About card).
namespace title
{
    // Measured on the drawn letters (2x screenshot, 2026-12-13). The owner's choice: Mug sits so that its "u" is centred
    // on NY's letters (the u's ink y 19.5 .. 35, centre 27.25 = NY's centre); S Y N T H's capitals centred on it too; the line
    // 21 high (the M's height) centred on it, midway between NY's last ink (x 73.5) and the M's first (85.5).
    // Re-measure after any change.
    constexpr float nyY = 12.5f, lineX = 79.0f, lineTop = 16.75f, lineH = 21.0f, nameX = 49.0f, nameY = 1.25f,
                    subGap = 6.0f, subY = 7.5f;
}

void paintTitle (ui::Graphics& g, float x, float y, float s, float nyDy = 0.0f)
{
    g.setColour (colour::cream);
    g.setFont (serifFont (22.0f * s, false));
    g.drawText ("NY", rect (x, y + title::nyY * s + nyDy, 40 * s, 30 * s));
    g.setColour (colour::dimCream.withAlpha (0.6f));
    g.fillRect (rect (x + (title::lineX - 38.0f) * s, y + title::lineTop * s, std::max (1.0f, s), title::lineH * s));
    g.setColour (colour::cream);
    g.setFont (serifFont (30.0f * s, true));
    g.drawText ("Mug", rect (x + title::nameX * s, y + title::nameY * s, 120 * s, 46 * s));
    const float nameW = g.measureText ("Mug");
    g.setFont (uiFont (13.0f * s, true));
    g.drawText ("S Y N T H", rect (x + title::nameX * s + nameW + title::subGap * s, y + title::subY * s, 160 * s, 40 * s));
}

void fillCircle (ui::Graphics& g, const Rect& r) { g.fillRoundedRect (r, std::min (r.w, r.h) * 0.5f); }
void strokeCircle (ui::Graphics& g, const Rect& r, float t) { g.drawRoundedRect (r, std::min (r.w, r.h) * 0.5f, t); }

Point onCircle (Point c, float angle, float radius) { return { c.x + std::sin (angle) * radius, c.y - std::cos (angle) * radius }; }

// How often a vector shape was built (set again) since the editor opened: the test tool checks that idle
// timer ticks build none. Message thread only.
int shapeBuilds = 0;

// A path to be stroked: eacp asks for a tighter flatness than a fill needs (PathStroker.h).
gw::Path strokePath() { gw::Path p; p.setFlatness (0.01f); return p; }

// Round ends: eacp's drawLine keeps its rounded ends inside the line's length, while a stroke's round cap reaches
// half the width past the end point. Open ends are therefore pulled in by half the width, so a shape covers what
// the lines it replaces covered.

// A circular arc, clockwise from twelve o'clock like eacp's (and Mug's) angles, stroked with round ends.
void setArc (ui::PathShape& shape, Point c, float radius, float from, float to, float thickness)
{
    if (to < from) std::swap (from, to);
    const float trim = std::min (0.5f * thickness / radius, 0.5f * (to - from));   // half the width, as an angle
    auto path = strokePath();
    path.addCentredArc (c.x, c.y, radius, radius, 0.0f, from + trim, std::max (from + trim + 1.0e-4f, to - trim), true);
    shape.setStroke (path, { .width = thickness, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
    ++shapeBuilds;
}

// Text wrapped into a box, top-left first (the help panel).
void drawWrapped (ui::Graphics& g, const std::string& text, const Rect& box, float lineH)
{
    float y = box.y;
    size_t start = 0;
    while (start <= text.size() && y + lineH <= box.y + box.h + 0.5f)
    {
        const size_t nl = text.find ('\n', start);
        const std::string para = text.substr (start, nl == std::string::npos ? std::string::npos : nl - start);
        std::string line;
        size_t i = 0;
        if (para.empty()) y += lineH;
        while (i < para.size())
        {
            size_t j = para.find (' ', i);
            if (j == std::string::npos) j = para.size();
            const std::string word = para.substr (i, j - i);
            const std::string trial = line.empty() ? word : line + " " + word;
            if (! line.empty() && g.measureText (trial) > box.w)
            {
                g.drawText (line, rect (box.x, y, box.w, lineH));
                y += lineH;
                line = word;
            }
            else
                line = trial;
            i = j + 1;
        }
        if (! line.empty()) { g.drawText (line, rect (box.x, y, box.w, lineH)); y += lineH; }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
}

std::string noteName (int note)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return std::string (names[(note % 12 + 12) % 12]) + std::to_string (note / 12 - 2);   // middle C = C3
}

std::string fixed (float v, int decimals)
{
    char buf[32];
    std::snprintf (buf, sizeof (buf), "%.*f", decimals, (double) v);
    return buf;
}

// The Stereo Field help text: edit it here.
const char* const stereoHelpText =
    "Each voice runs two complete synth chains, one per side (left and right).\n\n"
    "LINK makes them identical. With LINK off, the sliders under it set how far the right chain "
    "departs from the left: pitch (DETUNE), FILTER, LFO PHASE and RATE, envelope speed (ENV OFFSET), analog "
    "DRIFT and the Pulse wave's width (PW L/R). FREE PHASE starts each note's oscillators at a random point.\n\n"
    "SPACE: NOTE PING bounces successive notes left and right. WIDTH widens or narrows the image, "
    "the reverb's included (above 100% risks mono cancellation). CHORUS adds vintage-style movement (in Low Mono only above 250 Hz), and the ping-pong DELAY "
    "bounces echoes between the sides. REVERB adds a hall: TIME is how long the tail lasts, MIX how "
    "much of it you hear (0 = off).\n\n"
    "Scope: a vertical line is mono, a cloud is wide. The bar below it is L/R correlation: +1 is mono, "
    "0 is wide, negative means the sides cancel in mono.\n\n"
    "Voice monitor: each column is a voice (up to 32; 8 columns, more while more notes sound). Amber = key pressure (aftertouch, per key for "
    "poly aftertouch and MPE); teal = the voice's left and right chain levels.";

// ------------------------------------------------------------------------------------------------ parameter link
// One parameter as a control sees it: its value, and edits with the host's gestures (so automation records them).
struct Link
{
    MugSynthMS& plugin;
    MakeASound::Parameter& param;

    float norm() const { return param.getNormalized(); }
    float plain() const { return param.getValue(); }
    std::string text() const { return param.valueToText (param.getValue()); }
    float defaultNorm() const { return param.toNormalized (param.defaultValue()); }

    void begin() { if (auto* l = plugin.hostEditListener()) l->beginParameterEdit (param.index()); }
    void end()   { if (auto* l = plugin.hostEditListener()) l->endParameterEdit (param.index()); }
    void set (float normalized)
    {
        param.setNormalized (std::clamp (normalized, 0.0f, 1.0f));
        if (auto* l = plugin.hostEditListener()) l->performParameterEdit (param.index(), param.getNormalized());
    }
    void setOnce (float normalized) { begin(); set (normalized); end(); }
};

// The panel's metal (1.5.0, the owner: "Tarnished Steel" for every NY app outside the Deep family, no wood sides): one baked
// picture of the whole background (steel, the section plates, the dark outside frame with its seams and screws), 2 pixels
// a point, drawn first. Resources/panel.jpg, made by DEV/Libs/WornMetal from Resources/panel.json: make it again whenever a
// module moves. Decoded once per process; the host keeps one texture of it while something draws it.
const eacp::Graphics::Image& panelMetal()
{
    static const auto image = []
    {
        const auto data = ResEmbed::get ("panel.jpg", "MugSynth");
        return data ? eacp::Graphics::Image::decode (data.data(), data.getSize()) : eacp::Graphics::Image();
    }();
    return image;
}

// The part `from` (in points) of the metal, at its own size, with its top left at (x, y).
void drawMetal (ui::Component& owner, ui::Graphics& g, const Rect& from, float x, float y)
{
    auto* host = owner.getHost();
    if (host == nullptr || ! panelMetal().isValid()) return;
    g.drawImage (host->getImageCache().get (panelMetal()), { from.x * 2, from.y * 2, from.w * 2, from.h * 2 }, { x, y, from.w, from.h });
}

// A control: repaints itself when its parameter moved (the timer asks).
struct Synced : ui::Component
{
    virtual void sync() {}
};

// A knob or slider, which the mod wheel and key pressure may move (the owner's principle, 0.16.0 pressure, 1.6.2 the wheel,
// 1.7.0 on sliders and faders too): every control they move shows it while they do. Pressure is orange-red, outside the
// control's travel: a glow, a bar (knobs: an arc) to the hardest-pressed key's value, a dot per pressed key. The mod wheel is
// pale yellow, on the travel itself (knobs: the rim): an outline, and a bar / arc to where the wheel takes it.
struct Movable : Synced
{
    explicit Movable (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;
    float wheelTo = -1.0f;          // where the mod wheel takes this control, 0..1; < 0 = the wheel doesn't move it
    float wheelLevel = 0.0f;        // the wheel's position while it moves this control (the outline's brightness)
    std::vector<float> dots;        // one per pressed key (0..1 positions)
    float halo = 0.0f;              // the strongest pressure while pressure moves this control (the TOUCH sliders: uses it)
    virtual void marksChanged() { repaint(); }

    float furthestDot (float pos) const
    {
        float far = pos;
        for (float d : dots)
            if (std::abs (d - pos) > std::abs (far - pos))
                far = d;
        return far;
    }
};

// ------------------------------------------------------------------------------------------------ knob
class Knob final : public Movable
{
public:
    Knob (Link l, std::string labelText, int stepCount, bool bipolarScale, bool showValueText)
        : Movable (l), label (std::move (labelText)), steps (stepCount), bipolar (bipolarScale),
          showValue (showValueText)
    {
    }

    std::string label;
    int steps;
    bool bipolar;
    bool showValue;
    float radius = 20.0f, labelY = 73.0f;   // (the filter's two are smaller, 1.7.0); the centre is always 45 px down
    std::function<void (const std::string&, Rect)> showBubble;   // the value popup while dragging
    std::function<void()> hideBubble;

    // The arcs, as eacp vector shapes (1.4.3; until then short straight pieces): built when what they depend on
    // changes, never on an idle tick.
    ui::PathShape wheelArc { *this }, wheelRim { *this }, haloRing { *this }, pressureArc { *this };
    bool builtOnce = false;
    float builtPos = 0, builtWheel = 0, builtFar = 0;   // what the arcs were last built from

    void sync() override
    {
        const float n = link.norm();
        if (n != shown) { shown = n; updateArcs(); repaint(); }
    }

    // Call after changing the value, wheelTo or dots (setting the same geometry again would be free, but building
    // the path is not, so this keeps what it built them from).
    void updateArcs()
    {
        const float pos = link.norm();
        const float far = furthestDot (pos);
        if (builtOnce && pos == builtPos && wheelTo == builtWheel && far == builtFar)
            return;
        builtOnce = true; builtPos = pos; builtWheel = wheelTo; builtFar = far;
        const Point c = centre();
        if (wheelTo >= 0.0f && std::abs (wheelTo - pos) > 0.002f) setArc (wheelArc, c, radius - 1.8f, angleOf (pos), angleOf (wheelTo), 3.6f);
        else wheelArc.clear();
        if (std::abs (far - pos) > 0.002f) setArc (pressureArc, c, radius + 3.0f, angleOf (pos), angleOf (far), 4.2f);
        else pressureArc.clear();
    }

    void resized() override
    {
        // The halo runs along the whole travel, so its geometry never changes.
        setArc (haloRing, centre(), radius + 3.0f, startAngle, endAngle, 2.6f);
        setArc (wheelRim, centre(), radius - 1.8f, startAngle, endAngle, 2.2f);   // the wheel's, on the rim
        builtOnce = false;
        updateArcs();
    }

    void marksChanged() override { updateArcs(); repaint(); }

    Point centre() const { return { getWidth() * 0.5f, 45.0f }; }
    static float angleOf (float p) { return startAngle + p * (endAngle - startAngle); }

    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        updateArcs();   // a no-op unless something changed since the shapes were built
        const Point c = centre();

        // Scale: tick marks around the knob, with 0-10 numbers like a vintage front panel.
        g.setColour (colour::cream.withAlpha (0.85f));
        const int ticks = steps > 1 ? steps : 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / (float) (ticks - 1);
            g.drawLine (onCircle (c, a, radius + 1.5f), onCircle (c, a, radius + 4.5f), 1.0f);
        }
        if (steps <= 1)
        {
            g.setFont (uiFont (7.5f));
            auto number = [&] (float frac, const std::string& t)
            {
                g.drawText (t, centred (onCircle (c, angleOf (frac), radius + 9.5f), 12, 9), ui::Justification::Centred);
            };
            if (bipolar) { number (0, "-"); number (0.5f, "0"); number (1, "+"); }
            else for (int i = 0; i <= 10; i += 2) number ((float) i / 10.0f, std::to_string (i));
        }

        // Skirt: black knurled ring.
        const auto knob = centred (c, radius * 2, radius * 2);
        g.setColour (Color::black (0.6f));
        fillCircle (g, rect (knob.x - 1, knob.y + 1, knob.w + 2, knob.h + 2));
        g.setGradient (ui::Gradient::linear ({ knob.x, knob.y }, Color::fromARGB (0xff3a3a3a),
                                             { knob.right(), knob.bottom() }, Color::fromARGB (0xff070707)));
        fillCircle (g, knob);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff4a4a4a));
        for (int i = 0; i < 28; ++i)
        {
            const float a = twoPi * (float) i / 28.0f;
            g.drawLine (onCircle (c, a, radius * 0.86f), onCircle (c, a, radius * 0.99f), 0.8f);
        }

        // Cap: brushed silver.
        const auto cap = reduced (knob, radius * 0.36f);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe6e6e6),
                                             { cap.right(), cap.bottom() }, Color::fromARGB (0xff7e7e7e)));
        fillCircle (g, cap);
        g.clearGradient();
        g.setColour (Color::fromARGB (0x30000000));
        strokeCircle (g, reduced (cap, cap.w * 0.2f), 0.8f);
        g.setColour (Color::fromARGB (0xff2a2a2a));
        strokeCircle (g, cap, 0.8f);

        // Mod wheel (1.6.2; MOD PITCH's amber arc since 0.15.0): a pale ring on the knob's rim, brighter the further the wheel
        // is up, and an arc from the setting to where the wheel takes it.
        if (wheelTo >= 0.0f)
        {
            g.setColour (colour::wheelRing.withAlpha (0.3f + 0.4f * std::min (1.0f, wheelLevel)));
            g.fillPath (wheelRim);
            if (std::abs (wheelTo - pos) > 0.002f)
            {
                g.setColour (colour::wheelRing);
                g.fillPath (wheelArc);
            }
        }

        // Key pressure halo (0.20.1): a ring along the whole travel, brighter the harder the key is pressed.
        if (halo > 0.01f)
        {
            g.setColour (colour::hot.withAlpha (0.35f + 0.45f * halo));
            g.fillPath (haloRing);
        }

        // Key pressure (0.16.0): an arc to the hardest-pressed key's value, and a dot per pressed key.
        if (! dots.empty())
        {
            const float far = furthestDot (pos), ring = radius + 3.0f;
            if (std::abs (far - pos) > 0.002f)
            {
                g.setColour (colour::hot);
                g.fillPath (pressureArc);
            }
            for (float d : dots)
            {
                g.setColour (Color::black (0.6f));
                fillCircle (g, centred (onCircle (c, angleOf (d), ring), 7.5f, 7.5f));
                g.setColour (colour::hot);
                fillCircle (g, centred (onCircle (c, angleOf (d), ring), 5.5f, 5.5f));
            }
        }

        // Pointer line on the skirt.
        const float angle = angleOf (pos);
        g.setColour (Color::white());
        g.drawLine (onCircle (c, angle, radius * 0.66f), onCircle (c, angle, radius * 0.97f), 2.6f);

        // Label, and the value for stepped knobs (and BEND RANGE)
        g.setColour (colour::cream);
        g.setFont (uiFont (9.5f, true));
        g.drawText (label, rect (0, labelY, getWidth(), 12), ui::Justification::Centred);
        if (showValue)
        {
            g.setColour (colour::amber);
            g.setFont (uiFont (9.0f));
            g.drawText (link.text(), rect (0, labelY + 12, getWidth(), 11), ui::Justification::Centred);
        }
    }

    void mouseDown (const ui::MouseEvent& e) override
    {
        dragStart = link.norm();
        downPos = e.position;
        link.begin();
        bubble();
    }

    void mouseDrag (const ui::MouseEvent& e) override
    {
        // Up / right turns it up; 250 px for the whole travel, Shift for fine moves (4x).
        const float span = e.modifiers.shift ? 1000.0f : 250.0f;
        const float moved = (e.position.x - downPos.x) - (e.position.y - downPos.y);
        link.set (dragStart + moved / span);
        sync();
        bubble();
    }

    void mouseUp (const ui::MouseEvent&) override
    {
        link.end();
        if (hideBubble) hideBubble();
    }

    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }

    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        const float step = steps > 1 ? 1.0f / (float) (steps - 1) : 0.01f;
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? step : -step));
        sync();
        return true;
    }

private:
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    void bubble()
    {
        if (showBubble)
        {
            const auto b = getBounds();
            showBubble (link.text(), rect (b.x + b.w * 0.5f - 40.0f, b.y - 4.0f, 80.0f, 18.0f));
        }
    }
};

// ------------------------------------------------------------------------------------------------ slider
// Three looks of one control (1.7.0): upright (contours, filter, TOUCH), the mixer's fader (a wide cap and thin level meters
// beside it) and a row (its name, a sideways slider, its value). Drag from the cap or click a place on the travel; Shift is
// fine (4x), double-click the default, the mouse wheel small steps.
class Slider final : public Movable
{
public:
    enum class Look { upright, fader, row };
    Slider (Link l, Look sliderLook, bool bipolarScale) : Movable (l), look (sliderLook), bipolar (bipolarScale) {}

    Look look;
    bool bipolar;
    std::string name;               // rows only
    float nameW = 0.0f;             // rows: the name's width; the value takes the last 40 px
    Color accent = colour::amber;   // rows: the scale, the filled part and the value
    float centreX = -1.0f;          // faders: the slot's place (< 0: the middle)
    bool numbers = false;           // faders: 10 / 5 / 0 beside the scale
    int numMeters = 0;              // faders: thin level meters right of the slot
    std::array<int, 2> litSegments {};   // ... how much of each is lit
    std::function<void (const std::string&, Rect)> showBubble;
    std::function<void()> hideBubble;

    static constexpr int meterSegments = 40;

    void sync() override
    {
        const float n = link.norm();
        if (n != shown) { shown = n; repaint(); }
    }

    void setMeter (int index, float fraction)
    {
        const int lit = (int) std::lround (std::clamp (fraction, 0.0f, 1.0f) * (float) meterSegments);
        if (lit != litSegments[(size_t) index]) { litSegments[(size_t) index] = lit; repaint(); }
    }

    // The travel: where the cap's centre is at 0 and at 1, along x for a row, along y for the others.
    bool sideways() const { return look == Look::row; }
    float low() const { return sideways() ? nameW + 8.0f : getHeight() - endGap(); }
    float high() const { return sideways() ? getWidth() - 48.0f : endGap(); }
    float endGap() const { return look == Look::fader ? 14.0f : 12.0f; }
    float across() const { return sideways() ? getHeight() * 0.5f + 1.0f : centreX >= 0.0f ? centreX : getWidth() * 0.5f; }
    float place (float norm) const { return low() + (high() - low()) * norm; }

    // A box round (place along the travel, offset across it): `along` long, `wide` across.
    Rect box (float at, float offset, float along, float wide) const
    {
        return sideways() ? centred ({ at, across() + offset }, along, wide) : centred ({ across() + offset, at }, wide, along);
    }
    // A bar between two values.
    Rect bar (float from, float to, float offset, float wide) const
    {
        const float a = place (from), b = place (to);
        return box ((a + b) * 0.5f, offset, std::abs (b - a), wide);
    }

    void paint (ui::Graphics& g) override
    {
        const float pos = shown = link.norm();
        const bool fader = look == Look::fader, row = look == Look::row;
        const float length = std::abs (high() - low()), slotW = fader ? 6.0f : 4.0f, middle = (low() + high()) * 0.5f;

        // Scale: 11 ticks (0-10) left of the slot (a row: above it); bipolar sliders mark the centre.
        for (int i = 0; i <= 10; ++i)
        {
            const bool major = i % 5 == 0, zero = bipolar && i == 5;
            const float at = place ((float) i / 10.0f), alpha = zero ? 0.95f : (major ? 0.75f : 0.4f);
            const float len = row ? (zero ? 4.0f : major ? 3.0f : 2.0f) : (zero ? 6.5f : major ? 4.5f : 3.0f);
            const float near = row ? 5.0f : 6.5f;
            g.setColour ((row ? accent : colour::cream).withAlpha (alpha));
            g.fillRect (box (at, -(near + len * 0.5f), zero ? 1.4f : 1.0f, len));
            if (numbers && major)
            {
                g.setColour (colour::cream.withAlpha (0.85f));
                g.setFont (uiFont (7.5f));
                g.drawText (std::to_string (i), rect (across() - 27.0f, at - 5.0f, 13.0f, 10.0f), ui::Justification::Right);
            }
        }

        // Key pressure's glow, behind the slot
        if (halo > 0.002f)
        {
            g.setColour (colour::hot.withAlpha (0.2f + 0.6f * std::min (1.0f, halo)));
            g.fillRoundedRect (box (middle, 0.0f, length + 12.0f, slotW + 6.0f), 4.0f);
        }
        const auto slot = box (middle, 0.0f, length + 8.0f, slotW);
        g.setColour (Color::fromARGB (0xff070707));
        g.fillRoundedRect (slot, 2.0f);
        g.setColour (colour::moduleEdge);
        g.drawRoundedRect (slot, 2.0f, 1.0f);
        if (row)
        {
            g.setColour (accent);
            g.fillRect (bar (bipolar ? 0.5f : 0.0f, pos, 0.0f, 2.0f));
        }
        if (fader) paintMeters (g);

        // The mod wheel: the slot's outline, and a bar in it to where the wheel takes the control
        if (wheelTo >= 0.0f)
        {
            g.setColour (colour::wheelRing.withAlpha (0.3f + 0.4f * std::min (1.0f, wheelLevel)));
            g.drawRoundedRect (box (middle, 0.0f, length + 9.0f, slotW + 1.0f), 2.5f, 1.4f);
            g.setColour (colour::wheelRing);
            g.fillRect (bar (pos, wheelTo, 0.0f, 3.0f));
        }
        const float dotLine = slotW * 0.5f + (row ? 3.0f : 4.5f);   // pressure's own line beside the slot
        if (! dots.empty())
        {
            g.setColour (colour::hot);
            g.fillRect (bar (pos, furthestDot (pos), dotLine, 3.0f));
        }

        paintCap (g, place (pos), fader);

        // Over the cap, so that small moves show too
        if (wheelTo >= 0.0f && std::abs (wheelTo - pos) > 0.002f)
        {
            const auto mark = box (place (wheelTo), 0.0f, 2.0f, slotW + 7.0f);
            g.setColour (Color::black (0.6f));
            g.fillRect (reduced (mark, -0.8f));
            g.setColour (colour::wheelRing);
            g.fillRect (mark);
        }
        for (float d : dots)
        {
            const float size = row ? 5.0f : 5.5f;
            g.setColour (Color::black (0.6f));
            fillCircle (g, box (place (d), dotLine, size + 1.8f, size + 1.8f));
            g.setColour (colour::hot);
            fillCircle (g, box (place (d), dotLine, size, size));
        }

        if (row)
        {
            g.setColour (colour::cream);
            g.setFont (uiFont (8.5f, true));
            g.drawText (name, rect (0, across() - 6.0f, nameW, 12.0f));
            g.setColour (accent);
            const auto text = valueText();
            float size = 9.0f;
            g.setFont (uiFont (size));
            while (size > 6.5f && g.measureText (text) > 39.0f) { size -= 0.5f; g.setFont (uiFont (size)); }
            g.drawText (text, rect (getWidth() - 40.0f, across() - 6.0f, 40.0f, 12.0f), ui::Justification::Right);
        }
    }

    void mouseDown (const ui::MouseEvent& e) override
    {
        const float at = along (e), cap = place (link.norm()), reach = look == Look::fader ? 11.0f : 8.0f;
        const float from = std::min (low(), high()) - 6.0f, to = std::max (low(), high()) + 6.0f;
        dragged = link.norm();
        link.begin();
        if (std::abs (at - cap) > reach && at >= from && at <= to)   // beside the cap: it comes to the pointer
            dragged = std::clamp ((at - low()) / (high() - low()), 0.0f, 1.0f);
        last = at;
        move();
    }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        const float at = along (e);
        dragged += (at - last) / (high() - low()) * (e.modifiers.shift ? 0.25f : 1.0f);
        last = at;
        move();
    }
    void mouseUp (const ui::MouseEvent&) override { link.end(); if (hideBubble) hideBubble(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        // whole steps for a parameter that has them (BEND: semitones)
        const float step = std::string_view (link.param.id()) == mug::id::bendRange ? 1.0f / (link.param.maxValue() - link.param.minValue()) : 0.01f;
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? step : -step));
        sync();
        return true;
    }

private:
    float shown = -1.0f, dragged = 0.0f, last = 0.0f;
    float along (const ui::MouseEvent& e) const { return sideways() ? e.position.x : e.position.y; }

    std::string valueText() const   // the readout with real signs, short enough for a row
    {
        auto s = link.text();
        if (s.rfind ("+-", 0) == 0) s = "\xc2\xb1" + s.substr (2);
        if (const auto deg = s.find (" deg"); deg != std::string::npos) s = s.substr (0, deg) + "\xc2\xb0";
        return s;
    }

    void move()
    {
        link.set (dragged);
        sync();
        if (showBubble)
        {
            const auto b = getBounds();
            showBubble (link.text(), rect (b.x + across() - 40.0f, b.y - 20.0f, 80.0f, 18.0f));
        }
    }

    void paintCap (ui::Graphics& g, float at, bool fader)
    {
        const auto cap = box (at, 0.0f, fader ? 17.0f : sideways() ? 9.0f : 12.0f, fader ? 22.0f : sideways() ? 14.0f : 20.0f);
        g.setColour (Color::black (0.55f));
        g.fillRoundedRect (rect (cap.x - 1, cap.y + 1, cap.w + 2, cap.h + 2), 2.5f);
        g.setGradient (ui::Gradient::vertical (Color::fromARGB (fader ? 0xff4c4c4c : 0xff3c3c3c), cap.y, Color::fromARGB (0xff080808), cap.bottom()));
        g.fillRoundedRect (cap, 2.5f);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff5a5751));
        g.drawRoundedRect (cap, 2.5f, 0.8f);
        if (fader)   // grip lines
        {
            g.setColour (Color::black (0.8f));
            for (float d : { -5.0f, 5.0f }) g.fillRect (box (at + d, 0.0f, 1.0f, 16.0f));
        }
        g.setColour (Color::fromARGB (0xffe2dfd8));
        g.fillRect (box (at, 0.0f, 1.8f, fader ? 18.0f : sideways() ? 10.0f : 15.0f));
    }

    void paintMeters (ui::Graphics& g)
    {
        const float top = high() - 8.0f, h = low() - high() + 16.0f, step = h / (float) meterSegments;
        for (int m = 0; m < numMeters; ++m)
        {
            const float x = across() + 14.0f + (float) m * 6.0f;
            g.setColour (Color::fromARGB (0xff070707));
            g.fillRoundedRect (rect (x, top, 4.0f, h), 1.0f);
            const int lit = litSegments[(size_t) m];
            for (int i = 0; i < lit; i += 2)   // two steps a segment; the loudest ones are cream
            {
                g.setColour (i >= meterSegments * 4 / 5 ? colour::cream : colour::amber);
                g.fillRect (rect (x + 0.6f, top + h - (float) (i + 2) * step + 0.6f, 2.8f, 2.0f * step - 1.0f));
            }
        }
    }
};

// ------------------------------------------------------------------------------------------------ rocker switch
class Rocker final : public Synced
{
public:
    Rocker (Link l, Color accentColour) : link (l), accent (accentColour) { setInterceptsMouseClicks (true); }
    Link link;
    Color accent;

    void sync() override
    {
        const bool on = link.plain() > 0.5f;
        if (on != shown) { shown = on; repaint(); }
    }

    void paint (ui::Graphics& g) override
    {
        shown = link.plain() > 0.5f;
        const auto r = reduced (getLocalBounds(), 2);
        g.setColour (Color::black());
        g.fillRoundedRect (reduced (r, -1), 4);
        // On: the right half stands out in the switch's colour (1.7.0: sideways); the half pushed in is darker
        const auto leftHalf = rect (r.x, r.y, r.w * 0.5f, r.h), rightHalf = rect (r.x + r.w * 0.5f, r.y, r.w * 0.5f, r.h);
        const auto& pressed = shown ? leftHalf : rightHalf;
        const auto& raised = shown ? rightHalf : leftHalf;
        const Color face = shown ? accent : Color::fromARGB (0xff6d6a64);
        g.setColour (face);
        g.fillRoundedRect (raised, 3);
        g.setColour (face.darker (0.55f));
        g.fillRoundedRect (pressed, 3);
        g.setColour (Color::white (isMouseOver() ? 0.35f : 0.2f));
        g.drawRoundedRect (r, 4, 1);
        g.setColour (Color::black (0.8f));
        g.setFont (uiFont (6.5f, true));
        g.drawText (shown ? "ON" : "OFF", raised, ui::Justification::Centred);
    }

    void mouseUp (const ui::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.position))
            link.setOnce (shown ? 0.0f : 1.0f);
        sync();
    }
    void mouseEnter (const ui::MouseEvent&) override { repaint(); }
    void mouseExit (const ui::MouseEvent&) override { repaint(); }

private:
    bool shown = false;
};

// ------------------------------------------------------------------------------------------------ segment switch
class SegmentSwitch final : public Synced
{
public:
    SegmentSwitch (Link l, std::vector<std::string> segmentLabels) : link (l), labels (std::move (segmentLabels))
    {
        setInterceptsMouseClicks (true);
    }
    Link link;
    std::vector<std::string> labels;
    Color accent = colour::amber;
    std::vector<mug::LfoShape> waves;   // drawn instead of the labels (the LFOs, 1.7.0)
    float textSize = 8.5f;
    float minMargin = 0.0f;   // after a paint: the narrowest space left and right of a label in its segment (tests)

    void sync() override
    {
        const int i = (int) std::lround (link.plain());
        if (i != index) { index = i; repaint(); }
    }

    void paint (ui::Graphics& g) override
    {
        index = (int) std::lround (link.plain());
        minMargin = 1.0e9f;
        const auto r = reduced (getLocalBounds(), 0.5f);
        g.setColour (colour::ink);
        g.fillRoundedRect (r, 3);
        const float segW = r.w / (float) labels.size();
        for (int i = 0; i < (int) labels.size(); ++i)
        {
            const auto seg = rect (r.x + segW * (float) i, r.y, segW, r.h);
            if (i == index)
            {
                g.setColour (accent);
                g.fillRoundedRect (reduced (seg, 1.0f), 2);
            }
            if (! waves.empty())
            {
                g.setColour (i == index ? Color::black() : colour::cream);
                paintWave (g, waves[(size_t) i], reduced (seg, 5.0f, 4.0f));
                continue;
            }
            g.setColour (i == index ? Color::black() : colour::dimCream);
            g.setFont (uiFont (textSize, true));
            g.drawText (labels[(size_t) i], seg, ui::Justification::Centred);
            minMargin = std::min (minMargin, (segW - g.measureText (labels[(size_t) i])) * 0.5f);
        }
        g.setColour (accent.withAlpha (0.6f));
        g.drawRoundedRect (r, 3, 1);
    }

    static void paintWave (ui::Graphics& g, mug::LfoShape shape, const Rect& r)
    {
        std::vector<Point> p;   // one cycle in 0..1 x 0..1, up = 0
        switch (shape)
        {
            case mug::LfoShape::triangle:   p = { { 0, 1 }, { 0.25f, 0 }, { 0.75f, 1 }, { 1, 0 } }; break;
            case mug::LfoShape::sine:       for (int i = 0; i <= 12; ++i) p.push_back ({ (float) i / 12.0f, 0.5f - 0.5f * std::sin (twoPi * (float) i / 12.0f) }); break;
            case mug::LfoShape::square:     p = { { 0, 1 }, { 0, 0 }, { 0.5f, 0 }, { 0.5f, 1 }, { 1, 1 }, { 1, 0 } }; break;
            case mug::LfoShape::saw:        p = { { 0, 1 }, { 0.5f, 0 }, { 0.5f, 1 }, { 1, 0 } }; break;
            case mug::LfoShape::sampleHold: p = { { 0, 0.6f }, { 0.25f, 0.6f }, { 0.25f, 0 }, { 0.5f, 0 }, { 0.5f, 1 }, { 0.75f, 1 }, { 0.75f, 0.35f }, { 1, 0.35f } }; break;
        }
        for (size_t i = 1; i < p.size(); ++i)
            g.drawLine ({ r.x + r.w * p[i - 1].x, r.y + r.h * p[i - 1].y }, { r.x + r.w * p[i].x, r.y + r.h * p[i].y }, 1.3f);
    }

    void mouseDown (const ui::MouseEvent& e) override
    {
        const int n = (int) labels.size();
        const int seg = std::clamp ((int) (e.position.x * (float) n / std::max (1.0f, getWidth())), 0, n - 1);
        link.setOnce (link.param.toNormalized ((float) seg));
        sync();
    }

private:
    int index = -1;
};

// ------------------------------------------------------------------------------------------------ STEREO bar
class StereoBar final : public Synced
{
public:
    explicit StereoBar (Link l) : link (l) { setInterceptsMouseClicks (true); }
    Link link;

    void setActive (bool a) { if (a != active) { active = a; repaint(); } }
    void sync() override
    {
        const float v = link.plain();
        if (v != value) { value = v; repaint(); }
    }

    void paint (ui::Graphics& g) override
    {
        value = link.plain();
        const auto r = reduced (getLocalBounds(), 0.5f);
        g.setColour (colour::ink);
        g.fillRoundedRect (r, 3);
        const auto inner = reduced (r, 2.0f, 2.5f);
        const float half = inner.w * 0.5f * value;
        g.setColour (colour::teal.withAlpha (0.9f));   // the same whether it has copies to work on or not (1.6.3, the owner's rule: a control at zero / off keeps its normal look; dimmed reads as disabled)
        if (half > 0.5f)
            g.fillRoundedRect (rect (inner.x + inner.w * 0.5f - half, inner.y, half * 2.0f, inner.h), 1.5f);
        g.setColour (colour::dimCream.withAlpha (0.5f));
        g.fillRect (rect (inner.x + inner.w * 0.5f - 0.5f, inner.y, 1.0f, inner.h));   // centre mark
        g.setColour (colour::cream);
        g.setFont (uiFont (8.5f, true));
        g.drawText (std::to_string ((int) std::lround (value * 100.0f)) + " %", reduced (r, 4.0f, 0.0f), ui::Justification::Right);
        g.setColour (colour::amber.withAlpha (0.6f));
        g.drawRoundedRect (r, 3, 1);
    }

    void mouseDown (const ui::MouseEvent& e) override { dragStart = value; downX = e.position.x; link.begin(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        const float span = e.modifiers.shift ? 600.0f : std::max (40.0f, getWidth());
        link.set (std::clamp (dragStart + (e.position.x - downX) / span, 0.0f, 1.0f));
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { link.end(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }

private:
    float value = -1.0f, dragStart = 0.0f, downX = 0.0f;
    bool active = false;
};

// ------------------------------------------------------------------------------------------------ button
class Button final : public ui::Component
{
public:
    explicit Button (std::string t) : text (std::move (t)) { setInterceptsMouseClicks (true); }
    std::string text;
    bool enabled = true;
    std::function<void()> onClick;

    void setText (const std::string& t) { if (t != text) { text = t; repaint(); } }
    void setEnabled (bool e) { if (e != enabled) { enabled = e; repaint(); } }

    void paint (ui::Graphics& g) override
    {
        const float alpha = enabled ? 1.0f : 0.3f;   // clearly off when there is nothing to do
        const auto r = reduced (getLocalBounds(), 0.5f);
        g.setColour ((down ? colour::amber.withAlpha (0.8f) : colour::ink).withAlpha (alpha));
        g.fillRoundedRect (r, 4);
        g.setColour (colour::amber.withAlpha ((isMouseOver() && enabled ? 1.0f : 0.6f) * alpha));
        g.drawRoundedRect (r, 4, 1);
        g.setColour ((down ? Color::black() : colour::amber).withAlpha (alpha));
        g.setFont (uiFont (std::min (12.0f, getHeight() * 0.5f), true));
        g.drawText (text, r, ui::Justification::Centred);
    }

    void mouseDown (const ui::MouseEvent&) override { if (enabled) { down = true; repaint(); } }
    void mouseUp (const ui::MouseEvent& e) override
    {
        const bool click = down && getLocalBounds().contains (e.position);
        down = false;
        repaint();
        if (click && enabled && onClick) onClick();
    }
    void mouseEnter (const ui::MouseEvent&) override { repaint(); }
    void mouseExit (const ui::MouseEvent&) override { repaint(); }

private:
    bool down = false;
};
} // namespace

// ================================================================================================================
// The page: the panel's components in an eacp host.
struct MugEditorMS::Page final : ui::ComponentHost
{
    // ---------------------------------------------------------------- layout description (as before 1.4.0)
    struct Caption { std::string text; Rect area; Color colour; float size = 8.5f; ui::Justification place = ui::Justification::Left; };
    struct Module
    {
        std::string title;
        Rect bounds;
        bool stereo = false, hasHelp = false;   // teal; room for the "?" at the title's right
    };

    // ---------------------------------------------------------------- the panel's own drawing
    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
        void paintOverChildren (ui::Graphics& g) override { page.paintBubble (g); }
    };

    // ---------------------------------------------------------------- displays
    // Everything live, read once a tick (1.5.1, the owner: the displays showed sounds a bit before they were heard, since a
    // music app processes audio ahead of time). The panel draws `live`: the reading whose sound is being heard now
    // (Libs/HeardTime). Nothing below reads the engine's displays directly.
    struct Live
    {
        struct Voice { int note = -1, state = 0; float pressure = 0, levelL = 0, levelR = 0; };
        struct Envelope { int stage = -1; float level = 0, progress = 0; };
        float bend = 0, modWheel = 0, ribbon = 0, pressure = 0;
        int scale = 0, chord = 0;
        std::array<float, mug::mod::numSrc> sources {};
        std::array<float, Engine::numMeters> meters {};
        std::array<Envelope, 2> envelopes {};
        std::array<Voice, Engine::numVoices> voices {};
        std::vector<float> scopeL, scopeR, waveL, waveR;   // the sound that arrived since the tick before
        long number = 0;                                   // which reading: its sound is drawn once
        void absorb (const Live& before)   // a late timer passed over the reading before this one: its sound still counts
        {
            for (auto [mine, its] : { std::pair { &scopeL, &before.scopeL }, { &scopeR, &before.scopeR },
                                      { &waveL, &before.waveL }, { &waveR, &before.waveR } })
                mine->insert (mine->begin(), its->begin(), its->end());
        }
    };
    Live live;
    ny::HeardDelay<Live> heardDelay;
    long readings = 0;
    std::chrono::steady_clock::time_point handTime {};   // test tool (tickHeardLater)
    bool newSound = false;   // `live` is a reading not drawn before
    static constexpr int timerHz = 30;

    Live readLive()
    {
        constexpr auto relaxed = std::memory_order_relaxed;
        auto& e = plugin.getEngine();
        Live now;
        now.bend = e.bendDisplay.load (relaxed);
        now.modWheel = e.modWheelDisplay.load (relaxed);
        now.ribbon = e.ribbonDisplay.load (relaxed);
        now.pressure = e.pressureDisplay.load (relaxed);
        now.scale = e.scaleDisplay.load (relaxed);
        now.chord = e.chordDisplay.load (relaxed);
        for (size_t m = 0; m < now.meters.size(); ++m) now.meters[m] = e.mixerDisplay[m].load (relaxed);
        for (size_t r = 0; r < now.sources.size(); ++r) now.sources[r] = e.modSourceDisplay[r].load (relaxed);
        for (size_t i = 0; i < 2; ++i)
            now.envelopes[i] = { e.envelopeDisplay.stage[i].load (relaxed), e.envelopeDisplay.level[i].load (relaxed),
                                 e.envelopeDisplay.progress[i].load (relaxed) };
        const auto& vm = e.voiceMonitor;
        for (size_t i = 0; i < now.voices.size(); ++i)
            now.voices[i] = { vm.note[i].load (relaxed), vm.state[i].load (relaxed), vm.pressure[i].load (relaxed),
                              vm.levelL[i].load (relaxed), vm.levelR[i].load (relaxed) };
        e.scope.pull (now.scopeL, now.scopeR, 1024);
        e.wave.pull (now.waveL, now.waveR, WaveDisplay::keep);
        now.number = ++readings;
        return now;
    }

    using Time = ny::HeardDelay<Live>::Time;
    void showReading (double secondsToWait, Time at = std::chrono::steady_clock::now())
    {
        const long before = live.number;
        live = heardDelay.push (readLive(), secondsToWait, at);
        newSound = live.number != before;
    }

    struct WheelsDisplay final : ui::Component
    {
        Page& page;
        float bend = 0, mod = 0, ribbon = 0, pressure = 0;
        explicit WheelsDisplay (Page& p) : page (p) {}

        bool refresh()
        {
            const float b = page.live.bend, m = page.live.modWheel, rb = page.live.ribbon, pr = page.live.pressure;
            const bool modMoved = std::abs (m - mod) > 0.001f;
            if (std::abs (b - bend) > 0.001f || modMoved || std::abs (rb - ribbon) > 0.002f || std::abs (pr - pressure) > 0.002f)
            {
                bend = b; mod = m; ribbon = rb; pressure = pr;
                repaint();
            }
            return modMoved;
        }

        void paint (ui::Graphics& g) override
        {
            refresh();
            const float rowH = getHeight() / 4.0f;
            constexpr float nameW = 66.0f, readW = 42.0f;
            auto row = [&] (int index, const std::string& name, float value, bool bipolar, const std::string& readout, bool hotBar)
            {
                const auto area = rect (0, rowH * (float) index, getWidth(), rowH);
                g.setColour (colour::amber);
                g.setFont (uiFont (8.0f, true));
                g.drawText (name, rect (area.x, area.y, nameW, area.h));
                const auto bar = rect (area.x + nameW, area.y + area.h * 0.5f - 4.0f, area.w - nameW - readW - 6.0f, 8.0f);
                g.setColour (colour::ink);
                g.fillRoundedRect (bar, 2);
                g.setColour (colour::moduleEdge);
                g.drawRoundedRect (bar, 2, 1);
                const auto inner = reduced (bar, 1.5f);
                g.setColour (hotBar ? colour::hot : colour::amber);
                if (bipolar)
                {
                    const float cx = inner.x + inner.w * 0.5f, w = inner.w * 0.5f * std::clamp (value, -1.0f, 1.0f);
                    g.fillRect (rect (std::min (cx, cx + w), inner.y, std::abs (w), inner.h));
                    g.setColour (colour::cream.withAlpha (0.6f));
                    g.fillRect (rect (cx - 0.5f, bar.y - 1, 1.0f, bar.h + 2));
                }
                else
                    g.fillRect (rect (inner.x, inner.y, inner.w * std::clamp (value, 0.0f, 1.0f), inner.h));
                g.setColour (colour::cream);   // also at rest (1.6.3, the owner's rule: a control at zero / off keeps its normal look; dimmed reads as disabled)
                g.setFont (uiFont (9.0f, true));
                g.drawText (readout, rect (bar.right() + 6.0f, area.y, readW, area.h));
            };
            auto pct = [] (float v) { return std::to_string ((int) std::lround (std::abs (v) * 100.0f)) + " %"; };
            const float range = page.plugin.params.find (mug::id::bendRange)->getValue();
            const float semis = bend * range;
            row (0, "PITCH WHEEL", bend, true, (semis > 0.005f ? "+" : "") + fixed (semis, 2) + " st", false);
            row (1, "MOD WHEEL", mod, false, pct (mod), false);
            row (2, "RIBBON", ribbon, true, std::abs (ribbon) < 0.005f ? std::string ("centre") : (ribbon < 0 ? "L " : "R ") + pct (ribbon), false);
            row (3, "PRESSURE", pressure, false, pct (pressure), true);
        }
    };

    struct EnvelopeView final : ui::Component
    {
        Page& page;
        int index;   // 0 filter, 1 loudness
        float lastStage = -2, lastLevel = -1, lastProgress = -1;
        // The shape under the curve and its outline, as eacp vector shapes (1.4.3; until then 1-pixel strips and
        // four lines), built when A / D / S / R or the size change.
        ui::PathShape area { *this }, outline { *this };
        std::array<float, 4> builtFrom { -1, -1, -1, -1 };
        EnvelopeView (Page& p, int i) : page (p), index (i) {}

        float value (const char* pid) const { return page.plugin.params.find (pid)->getValue(); }
        std::array<float, 4> adsr() const
        {
            using namespace mug;
            return { value (index == 0 ? id::fAttack : id::aAttack), value (index == 0 ? id::fDecay : id::aDecay),
                     value (index == 0 ? id::fSustain : id::aSustain), value (index == 0 ? id::fRelease : id::aRelease) };
        }
        Rect curveArea() const { return reduced (getLocalBounds(), 4, 6); }

        // The corners of the drawn shape: start, attack peak, decay end, sustain end, release end.
        struct Corners { float x0, xA, xD, xS, xR, bottom, top, yS; };
        Corners corners (const std::array<float, 4>& v) const
        {
            const auto r = curveArea();
            auto seg = [] (float seconds) { return std::log1p (seconds / 0.005f) / std::log1p (10.0f / 0.005f); };
            const float a = seg (v[0]), d = seg (v[1]), rel = seg (v[3]);
            const float hold = 0.35f, scale = r.w / (a + d + hold + rel);
            const float s = std::clamp (v[2], 0.0f, 1.0f);
            Corners c;
            c.x0 = r.x; c.bottom = r.bottom(); c.top = r.y;
            c.xA = c.x0 + a * scale; c.xD = c.xA + d * scale; c.xS = c.xD + hold * scale; c.xR = c.xS + rel * scale;
            c.yS = c.bottom - s * r.h;
            return c;
        }

        void updateShapes (bool force)
        {
            const auto v = adsr();
            if (! force && v == builtFrom) return;
            builtFrom = v;
            const auto c = corners (v);
            gw::Path fill;
            fill.moveTo ({ c.x0, c.bottom });
            fill.lineTo ({ c.xA, c.top });
            fill.lineTo ({ c.xD, c.yS });
            fill.lineTo ({ c.xS, c.yS });
            fill.lineTo ({ c.xR, c.bottom });
            fill.close();
            area.setPath (fill);
            // The outline's two open ends are pulled in by half its width along their segments (see setArc).
            auto pulledIn = [] (Point end, Point towards, float by)
            {
                const float dx = towards.x - end.x, dy = towards.y - end.y, len = std::sqrt (dx * dx + dy * dy);
                return len > 2.0f * by ? Point { end.x + dx / len * by, end.y + dy / len * by } : end;
            };
            auto line = strokePath();
            line.moveTo (pulledIn ({ c.x0, c.bottom }, { c.xA, c.top }, 0.7f));
            line.lineTo ({ c.xA, c.top });
            line.lineTo ({ c.xD, c.yS });
            line.lineTo ({ c.xS, c.yS });
            line.lineTo (pulledIn ({ c.xR, c.bottom }, { c.xS, c.yS }, 0.7f));
            outline.setStroke (line, { .width = 1.4f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
            shapeBuilds += 2;
        }
        void resized() override { updateShapes (true); }

        void refresh()
        {
            updateShapes (false);   // an envelope slider moved: setting the shapes repaints the view
            const auto& now = page.live.envelopes[(size_t) index];
            const float st = (float) now.stage, lv = now.level, pr = now.progress;
            if (st != lastStage || std::abs (lv - lastLevel) > 0.002f || std::abs (pr - lastProgress) > 0.002f)
            {
                lastStage = st; lastLevel = lv; lastProgress = pr;
                repaint();
            }
        }

        void paint (ui::Graphics& g) override
        {
            updateShapes (false);   // a no-op unless A / D / S / R changed since they were built
            const Color accent = index == 0 ? colour::amber : colour::cream;
            const auto r = getLocalBounds();
            g.setColour (colour::ink);
            g.fillRoundedRect (r, 3);
            g.setColour (colour::moduleEdge);
            g.drawRoundedRect (reduced (r, 0.5f), 3, 1);

            const auto c = corners (builtFrom);
            const float x0 = c.x0, xA = c.xA, xD = c.xD, xS = c.xS, xR = c.xR, bottom = c.bottom;
            const auto curve = curveArea();

            // The area under the shape, then the outline.
            g.setColour (accent.withAlpha (0.12f));
            g.fillPath (area);
            g.setColour (accent.withAlpha (0.85f));
            g.fillPath (outline);

            const auto& now = page.live.envelopes[(size_t) index];
            const int stage = now.stage;
            if (stage >= 0)
            {
                const float progress = std::clamp (now.progress, 0.0f, 1.0f);
                const float level = std::clamp (now.level, 0.0f, 1.0f);
                const float starts[] { x0, xA, xD, xS }, ends[] { xA, xD, xS, xR };
                const float x = starts[stage] + (ends[stage] - starts[stage]) * progress, y = bottom - level * curve.h;
                g.setColour (accent.withAlpha (0.3f));
                fillCircle (g, centred ({ x, y }, 11, 11));
                g.setColour (Color::white());
                fillCircle (g, centred ({ x, y }, 5, 5));
            }
        }
    };

    struct VoiceMonitor final : ui::Component
    {
        Page& page;
        explicit VoiceMonitor (Page& p) : page (p) {}
        using Column = Live::Voice;
        std::array<Column, Engine::numVoices> last {};

        std::array<Column, Engine::numVoices> columns() const
        {
            auto cols = page.live.voices;
            // Always in pitch order (the user's rule, 0.7.1): sounding notes low to high, the fading tail of a note before
            // the held one, free voices last.
            std::stable_sort (cols.begin(), cols.end(), [] (const Column& a, const Column& b)
            {
                const bool aFree = a.state == 0, bFree = b.state == 0;
                if (aFree != bFree) return bFree;
                if (aFree) return false;
                if (a.note != b.note) return a.note < b.note;
                return a.state == 2 && b.state == 1;
            });
            return cols;
        }

        void refresh()
        {
            const auto cols = columns();
            bool changed = false;
            for (size_t i = 0; i < cols.size(); ++i)
                changed |= cols[i].note != last[i].note || cols[i].state != last[i].state
                        || std::abs (cols[i].pressure - last[i].pressure) > 0.003f
                        || std::abs (cols[i].levelL - last[i].levelL) > 0.003f || std::abs (cols[i].levelR - last[i].levelR) > 0.003f;
            if (changed) { last = cols; repaint(); }
        }

        void paint (ui::Graphics& g) override
        {
            const auto r = getLocalBounds();
            g.setColour (Color::fromARGB (0xff081016));
            g.fillRoundedRect (r, 6);
            g.setColour (colour::stereoEdge);
            g.drawRoundedRect (reduced (r, 0.5f), 6, 1);
            const Color dimLabel = Color::fromARGB (0xff5d7380), track = Color::fromARGB (0xff1c2c36);
            g.setFont (uiFont (8.5f));
            const float lx = r.w - 108;
            g.setColour (colour::amber);    g.fillRoundedRect (rect (lx, 11, 9, 7), 1.5f);
            g.setColour (colour::dimCream); g.drawText ("pressure", rect (lx + 13, 8, 44, 12));
            g.setColour (colour::teal);     g.fillRoundedRect (rect (lx + 64, 11, 9, 7), 1.5f);
            g.setColour (colour::dimCream); g.drawText ("L / R", rect (lx + 77, 8, 28, 12));
            const float side = r.w < 200.0f ? 7.0f : 12.0f;

            auto levelToFraction = [] (float level)
            {
                const float db = 20.0f * std::log10 (std::max (level, 1.0e-6f) / 0.35f);
                return std::clamp ((db + 40.0f) / 40.0f, 0.0f, 1.0f);
            };
            const auto cols = columns();
            last = cols;
            // 1.4.7: 32 voices. 8 columns as before; while more notes sound, 16 / 24 / 32 narrower ones (sounding voices
            // first, so the free ones at the end are the ones left out). Columns too narrow for a name share one line:
            // how many voices sound and their lowest - highest note.
            int sounding = 0, lowNote = 128, highNote = -1;
            for (const auto& c : cols)
                if (c.state != 0) { ++sounding; lowNote = std::min (lowNote, c.note); highNote = std::max (highNote, c.note); }
            const int voices = std::clamp ((sounding + 7) / 8 * 8, 8, Engine::numVoices);
            const float colW = (r.w - 2.0f * side) / (float) voices, barTop = 26, barH = r.h - 72, inset = colW < 30.0f ? 1.0f : 6.0f;
            const bool named = colW >= 16.0f;
            if (! named)
            {
                g.setFont (uiFont (10.0f, true));
                g.setColour (colour::cream);
                g.drawText (std::to_string (sounding) + " voices   " + noteName (lowNote) + " - " + noteName (highNote),
                            rect (side, barTop + barH + 12, r.w - 2.0f * side, 14), ui::Justification::Centred);
                g.setFont (uiFont (7.5f));
                g.setColour (dimLabel);
                g.drawText ("of " + std::to_string (Engine::numVoices), rect (side, barTop + barH + 27, r.w - 2.0f * side, 11),
                            ui::Justification::Centred);
            }
            for (int i = 0; i < voices; ++i)
            {
                const auto& col = cols[(size_t) i];
                const bool held = col.state == 1, active = col.state != 0;
                const float pressure = std::clamp (col.pressure, 0.0f, 1.0f);
                const float levels[2] { levelToFraction (col.levelL), levelToFraction (col.levelR) };
                const float x0 = side + (float) i * colW, u = std::min (1.0f, colW / 52.0f), px = x0 + colW / 2 - 24 * u;
                if (i > 0) { g.setColour (track); g.fillRect (rect (x0 - 1, barTop, 1.0f, named ? r.h - barTop - 14 : barH)); }
                g.setColour (track);
                g.fillRoundedRect (rect (px, barTop, 18 * u, barH), 3);
                if (active && pressure > 0.001f)
                {
                    g.setColour (held ? colour::amber : Color::fromARGB (0xff6d6a64));
                    g.fillRoundedRect (rect (px, barTop + barH * (1 - pressure), 18 * u, barH * pressure), 3);
                }
                for (int c = 0; c < 2; ++c)
                {
                    const float bx = px + 26 * u + (float) c * 13.0f * u;
                    g.setColour (track);
                    g.fillRoundedRect (rect (bx, barTop, 9 * u, barH), 2);
                    if (active && levels[c] > 0.0f)
                    {
                        g.setColour (held ? colour::teal : Color::fromARGB (0xff4d6470));
                        g.fillRoundedRect (rect (bx, barTop + barH * (1 - levels[c]), 9 * u, barH * levels[c]), 2);
                    }
                    if (named && colW >= 30.0f)
                    {
                        g.setColour (dimLabel);
                        g.setFont (uiFont (7.0f, true));
                        g.drawText (c == 0 ? "L" : "R", rect (bx - 2, barTop + barH + 1, 9 * u + 4, 10), ui::Justification::Centred);
                    }
                }
                if (! named)
                    continue;
                // note name (shrunk to fit a narrow column) and state
                const std::string name = active ? noteName (col.note) : std::string ("-");
                float size = 10.0f;
                g.setFont (uiFont (size, true));
                while (size > 6.5f && g.measureText (name) > colW - inset) { size -= 0.5f; g.setFont (uiFont (size, true)); }
                g.setColour (! active ? Color::fromARGB (0xff4a5a63) : held ? colour::cream : colour::dimCream);
                g.drawText (name, rect (x0, barTop + barH + 12, colW - inset, 14), ui::Justification::Centred);
                g.setFont (uiFont (colW < 30.0f ? 6.5f : 7.5f));
                g.setColour (held ? colour::teal : dimLabel);
                g.drawText (held ? "held" : active ? (colW >= 36.0f ? "release" : "rel.") : "free",
                            rect (x0, barTop + barH + 27, colW - inset, 11), ui::Justification::Centred);
            }
        }
    };

    struct StereoScope final : ui::Component
    {
        Page& page;
        std::vector<float> l, r;
        float correlation = 1.0f;
        explicit StereoScope (Page& p) : page (p) {}

        void refresh()
        {
            // Nothing new since the last look (audio paused, or two looks within one block): keep showing the last points.
            if (! page.newSound || page.live.scopeL.empty())
                return;
            constexpr size_t most = 1024;   // the newest points
            const auto& nl = page.live.scopeL;
            const auto& nr = page.live.scopeR;
            const auto skip = (std::ptrdiff_t) (nl.size() - std::min (nl.size(), most));
            l.assign (nl.begin() + skip, nl.end());
            r.assign (nr.begin() + skip, nr.end());
            double lr = 0, ll = 0, rr = 0;
            for (size_t i = 0; i < l.size(); ++i) { lr += l[i] * r[i]; ll += l[i] * l[i]; rr += r[i] * r[i]; }
            const double energy = std::sqrt (ll * rr);
            const float target = energy > 1e-9 ? (float) (lr / energy) : 1.0f;
            correlation += (target - correlation) * 0.3f;
            repaint();
        }

        void paint (ui::Graphics& g) override
        {
            auto area = getLocalBounds();
            g.setColour (Color::fromARGB (0xff081016));
            g.fillRoundedRect (area, 6);
            g.setColour (colour::stereoEdge);
            g.drawRoundedRect (reduced (area, 0.5f), 6, 1);
            const auto meter = reduced (rect (area.x, area.bottom() - 22, area.w, 22), 17, 6);
            const auto plot = reduced (rect (area.x, area.y, area.w, area.h - 22), 8);
            const Point c = plot.center();
            const float half = std::min (plot.w, plot.h) * 0.5f;

            g.setColour (colour::stereoEdge.withAlpha (0.7f));
            g.drawLine ({ c.x, c.y - half }, { c.x, c.y + half }, 1);
            g.drawLine ({ c.x - half, c.y }, { c.x + half, c.y }, 0.5f);
            g.drawLine ({ c.x - half * 0.7f, c.y - half * 0.7f }, { c.x + half * 0.7f, c.y + half * 0.7f }, 0.5f);
            g.drawLine ({ c.x + half * 0.7f, c.y - half * 0.7f }, { c.x - half * 0.7f, c.y + half * 0.7f }, 0.5f);
            g.setFont (uiFont (9, true));
            g.setColour (colour::teal.withAlpha (0.7f));
            g.drawText ("L", centred ({ c.x - half * 0.78f, c.y - half * 0.78f }, 14, 12), ui::Justification::Centred);
            g.drawText ("R", centred ({ c.x + half * 0.78f, c.y - half * 0.78f }, 14, 12), ui::Justification::Centred);

            // Points: x = side (R - L), y = mid (L + R).
            g.setColour (colour::teal.withAlpha (0.55f));
            const float scale = half * 1.4f;
            for (size_t i = 0; i < l.size(); ++i)
            {
                const float x = c.x + (r[i] - l[i]) * 0.7071f * scale, y = c.y - (l[i] + r[i]) * 0.7071f * scale;
                if (plot.contains (Point { x, y }))
                    g.fillRect (rect (x, y, 1.3f, 1.3f));
            }

            // Correlation meter: +1 = mono, 0 = wide, -1 = out of phase.
            g.setColour (Color::fromARGB (0xff1c2c36));
            g.fillRoundedRect (meter, 3);
            const float mx = meter.x + (correlation * 0.5f + 0.5f) * meter.w, mc = meter.x + meter.w * 0.5f;
            g.setColour (correlation < 0 ? colour::orange : colour::teal);
            g.fillRect (rect (std::min (mx, mc), meter.y, std::abs (mx - mc), meter.h));
            g.setColour (colour::cream.withAlpha (0.8f));
            g.setFont (uiFont (8));
            g.drawText ("-1", rect (meter.x - 14, meter.y, 14, meter.h), ui::Justification::Right);
            g.drawText ("+1", rect (meter.right() + 1, meter.y, 16, meter.h));
        }
    };

    // 1.4.13: an oscilloscope in the header, between the title and MOD MATRIX; since 1.4.14 two screens side by side,
    // L and R, each about half of it. Each shows its side of the output over the last ~25 ms, both started on the same
    // rising zero crossing (of a smoothed L + R) so the two stand still together and show how the sides differ, and both
    // scaled to the louder side's recent peak (a quiet pad fills them as a loud lead does; a quieter side looks
    // quieter). The traces are eacp shapes rebuilt only when new audio arrived.
    struct WaveDisplay final : ui::Component
    {
        Page& page;
        std::vector<float> histL, histR;
        float peakHold = 0.0f;
        long taken = 0;              // test tool: samples taken in so far
        int points = 0;              // test tool: points in each trace last built
        float drawnHeight = 0.0f;    // test tool: how tall the taller trace is, 0..1 of its screen
        ui::PathShape traceL { *this }, traceR { *this };
        static constexpr int span = 600;      // samples shown (the feed keeps every 2nd: ~25 ms at 48 kHz)
        static constexpr int keep = 4 * span;
        static constexpr float gap = 8.0f;
        explicit WaveDisplay (Page& p) : page (p) {}

        Rect half (int side) const
        {
            const auto b = getLocalBounds();
            const float w = (b.w - gap) * 0.5f;
            return rect (b.x + (float) side * (w + gap), b.y, w, b.h);
        }
        Rect screen (int side) const { return reduced (half (side), 5.0f, 4.0f); }

        void refresh()
        {
            const auto& newL = page.live.waveL;
            const auto& newR = page.live.waveR;
            if (! page.newSound || newL.empty())
                return;
            taken += (long) newL.size();
            histL.insert (histL.end(), newL.begin(), newL.end());
            histR.insert (histR.end(), newR.begin(), newR.end());
            if ((int) histL.size() > keep)
            {
                histL.erase (histL.begin(), histL.end() - keep);
                histR.erase (histR.begin(), histR.end() - keep);
            }
            rebuild();
        }

        void rebuild()
        {
            const int n = (int) histL.size();
            if (n < 2) return;
            const int shown = std::min (span, n);
            // Trigger: the last rising zero crossing of a smoothed L + R, early enough that a whole span follows it.
            int start = n - shown;
            float lp = 0.0f, prev = 0.0f;
            const int searchFrom = std::max (0, n - 2 * shown);
            for (int i = searchFrom; i <= n - shown; ++i)
            {
                lp += 0.15f * (histL[(size_t) i] + histR[(size_t) i] - lp);
                if (i > searchFrom && prev < 0.0f && lp >= 0.0f) start = i;
                prev = lp;
            }
            float peak = 0.0f;
            for (int i = start; i < start + shown; ++i)
                peak = std::max ({ peak, std::abs (histL[(size_t) i]), std::abs (histR[(size_t) i]) });
            peakHold = std::max (peak, peakHold * 0.85f);
            drawnHeight = 0.0f;
            for (int side = 0; side < 2; ++side)
            {
                const auto& h = side == 0 ? histL : histR;
                const auto s = screen (side);
                const float mid = s.y + s.h * 0.5f, scale = peakHold > 1.0e-4f ? s.h * 0.46f / peakHold : 0.0f;
                auto path = strokePath();
                float lo = mid, hi = mid;
                for (int i = 0; i < shown; ++i)
                {
                    const float y = mid - h[(size_t) (start + i)] * scale;
                    const Point pt { s.x + s.w * (float) i / (float) (span - 1), y };
                    if (i == 0) path.moveTo (pt); else path.lineTo (pt);
                    lo = std::min (lo, y); hi = std::max (hi, y);
                }
                (side == 0 ? traceL : traceR).setStroke (path, { .width = 1.3f, .cap = gw::LineCap::Round, .join = gw::LineJoin::Round });
                drawnHeight = std::max (drawnHeight, s.h > 0 ? (hi - lo) / s.h : 0.0f);
            }
            points = shown;
            repaint();
        }

        void paint (ui::Graphics& g) override
        {
            for (int side = 0; side < 2; ++side)
            {
                const auto area = half (side);
                g.setColour (Color::fromARGB (0xff0b0a09));
                g.fillRoundedRect (area, 4);
                const auto s = screen (side);
                g.setColour (colour::dimCream.withAlpha (0.12f));
                for (int k = 1; k < 4; ++k)   // a scope's graticule: four divisions across, the centre line
                    g.fillRect (rect (s.x + s.w * (float) k / 4.0f, s.y, 1.0f, s.h));
                g.setColour (colour::dimCream.withAlpha (0.25f));
                g.fillRect (rect (s.x, s.y + s.h * 0.5f - 0.5f, s.w, 1.0f));
                if (points > 1)
                {
                    g.setColour (colour::amber);
                    g.fillPath (side == 0 ? traceL : traceR);
                }
                g.setColour (colour::amber.withAlpha (0.45f));
                g.drawRoundedRect (reduced (area, 0.5f), 4, 1);
                g.setColour (colour::dimCream.withAlpha (0.8f));   // the side's letter, in the screen's top-left corner
                g.setFont (uiFont (8.0f, true));
                g.drawText (side == 0 ? "L" : "R", rect (area.x + 5, area.y + 2, 10, 10), ui::Justification::Left);
            }
        }
    };

    struct HelpButton final : ui::Component
    {
        std::function<void()> onClick;
        std::string glyph = "?";                              // "?" (Stereo Field help) or "i" (About, header)
        Color fill = Color::fromARGB (0xff081016), ring = colour::teal;
        HelpButton() { setInterceptsMouseClicks (true); }
        void paint (ui::Graphics& g) override
        {
            const auto r = reduced (getLocalBounds(), 0.5f);
            g.setColour (fill);
            fillCircle (g, r);
            g.setColour (isMouseOver() ? colour::cream : ring);
            strokeCircle (g, r, 1.0f);
            g.setFont (glyph == "i" ? serifFont (12.0f, true) : uiFont (11.0f, true));
            g.drawText (glyph, r, ui::Justification::Centred);
        }
        void mouseUp (const ui::MouseEvent& e) override { if (getLocalBounds().contains (e.position) && onClick) onClick(); }
        void mouseEnter (const ui::MouseEvent&) override { repaint(); }
        void mouseExit (const ui::MouseEvent&) override { repaint(); }
    };

    struct HelpOverlay final : ui::Component
    {
        HelpOverlay() { setInterceptsMouseClicks (true); setWantsKeyboardFocus (true); }
        Rect card() const { return centred (getLocalBounds().center(), 560, 330); }
        Rect closeBox() const { const auto c = card(); return rect (c.right() - 34, c.y + 8, 24, 24); }

        void paint (ui::Graphics& g) override
        {
            g.fillAll (Color::black (0.55f));
            const auto c = card();
            g.setColour (colour::stereoBg);
            g.fillRoundedRect (c, 8);
            g.setColour (colour::teal);
            g.drawRoundedRect (c, 8, 1.2f);
            g.setFont (uiFont (13.0f, true));
            g.drawText ("STEREO FIELD", rect (c.x + 20, c.y + 14, 300, 20));
            g.setColour (colour::dimCream);
            g.setFont (uiFont (17.0f));
            g.drawText ("\xc3\x97", closeBox(), ui::Justification::Centred);
            g.setColour (colour::stereoEdge);
            g.fillRect (rect (c.x + 20, c.y + 40, c.w - 40, 1.0f));
            g.setColour (colour::cream);
            g.setFont (uiFont (12.0f));
            drawWrapped (g, stereoHelpText, rect (c.x + 20, c.y + 52, c.w - 40, c.h - 86), 15.0f);
            g.setColour (Color::fromARGB (0xff5d7380));
            g.setFont (uiFont (8.5f));
            g.drawText ("click outside or press Esc to close", rect (c.x, c.bottom() - 22, c.w, 22), ui::Justification::Centred);
        }
        void mouseDown (const ui::MouseEvent& e) override
        {
            if (! card().contains (e.position) || closeBox().contains (e.position))
                setVisible (false);
        }
        bool keyDown (const ui::KeyEvent& key) override
        {
            if (key.keyCode == ui::KeyCode::Escape) { setVisible (false); return true; }
            return false;
        }
    };

    // ---------------------------------------------------------------- About (1.4.1): the "i" button by the NY mark
    struct AboutOverlay final : ui::Component
    {
        AboutOverlay() { setInterceptsMouseClicks (true); setWantsKeyboardFocus (true); }
#if defined (__EMSCRIPTEN__)
        static constexpr float extraH = 15.0f;   // the browser version names one more line of libraries (1.6.6)
#else
        static constexpr float extraH = 0.0f;
#endif
        static constexpr float moreH = 18.0f;    // the last line, to NY's other apps
        // The links (the owner, 2026-12-24: every NY app's credits): a new tab in a browser, the default browser from the
        // plug-in. They open when the press is let go on them: browsers refuse a new tab at the start of a touch.
        std::function<void (const std::string&)> openLink = [] (const std::string& url) { eacp::Apps::openExternalURL (url); };   // the test tool puts its own here
        enum class Target { none, name, licences, apps };
        Rect nameArea {}, appsButton {};         // set by paint, which measures the text
        Target pressed = Target::none, over = Target::none;
        Target targetAt (Point p) const
        {
            if (nameArea.contains (p)) return Target::name;
#if defined (__EMSCRIPTEN__)
            if (licenceLine().contains (p)) return Target::licences;   // the plug-in's line names a file instead
#endif
            if (appsButton.contains (p)) return Target::apps;
            return Target::none;
        }
        void setOver (Target t)
        {
            if (t == over) return;
            over = t;
            setMouseCursor (t == Target::none ? eacp::Graphics::MouseCursor::Default : eacp::Graphics::MouseCursor::PointingHand);
            repaint();
        }
        void mouseMove (const ui::MouseEvent& e) override { setOver (targetAt (e.position)); }
        void mouseExit (const ui::MouseEvent&) override { setOver (Target::none); }
        void mouseCancel (const ui::MouseEvent&) override { pressed = Target::none; }
        void mouseUp (const ui::MouseEvent& e) override
        {
            const auto t = std::exchange (pressed, Target::none);
            if (t == Target::none || t != targetAt (e.position)) return;
            openLink (t == Target::name ? "https://niryaniv.com/"
                      : t == Target::apps ? "https://niryaniv.com/apps/" : "https://nyfiction.com/mug/licenses.txt");
        }
        Rect card() const { return centred (getLocalBounds().center(), 520, 290 + extraH + moreH); }
        Rect closeBox() const { const auto c = card(); return rect (c.right() - 34, c.y + 8, 24, 24); }
        Rect licenceLine() const { const auto c = card(); return rect (c.x + 36, c.y + 236 + extraH, c.w - 72, 14); }

        void paint (ui::Graphics& g) override
        {
            g.fillAll (Color::black (0.55f));
            const auto c = card();
            // The main panel's look: a dark steel face, the metal frame's sides, amber captions, cream text.
            g.setGradient (ui::Gradient::vertical (Color::fromARGB (0xff24272a), c.y, Color::fromARGB (0xff1b1d1f), c.bottom()));
            g.fillRoundedRect (c, 8);
            g.clearGradient();
            // The sides: pieces of the panel's own outside frame, at their own size, a screw at each end
            const float sideH = (c.h - 16) * 0.5f, pw = panelW, ph = panelH;
            for (const auto& [from, x] : { std::pair { 6.0f, c.x }, std::pair { pw - 20.0f, c.right() - 14 } })
            {
                drawMetal (*this, g, rect (from, 5, 14, sideH), x, c.y + 8);
                drawMetal (*this, g, rect (from, ph - 5 - sideH, 14, sideH), x, c.y + 8 + sideH);
            }
            g.setColour (Color::black (0.6f));
            g.fillRect (rect (c.x + 14, c.y + 8, 1, c.h - 16));
            g.fillRect (rect (c.right() - 15, c.y + 8, 1, c.h - 16));
            g.setColour (colour::moduleEdge);
            g.drawRoundedRect (c, 8, 1.2f);

            const float x = c.x + 36, w = c.w - 72;
            paintTitle (g, x, c.y + 6.4f, 34.0f / 30.0f, -0.25f);   // the panel's title, a little larger (NY measured 0.25 low at this size)
            g.setColour (colour::dimCream);
            g.setFont (uiFont (17.0f));
            g.drawText ("\xc3\x97", closeBox(), ui::Justification::Centred);

            g.setColour (colour::amber);
            g.setFont (uiFont (10.0f, true));
            g.drawText (std::string ("VERSION ") + MUG_VERSION_STRING, rect (x, c.y + 60, w, 14));
            g.setColour (colour::cream);
            g.setFont (uiFont (12.0f));
            g.drawText ("A stereo, dual-chain analog-style synthesizer.", rect (x, c.y + 78, w, 16));
            g.setFont (uiFont (13.0f, true));
            const std::string by = "Created by ", nir = "Nir Yaniv";
            const float byW = g.measureText (by), nirW = g.measureText (nir);
            g.drawText (by, rect (x, c.y + 98, byW + 4, 18));
            nameArea = rect (x + byW, c.y + 96, nirW, 22);
            g.setColour (over == Target::name ? colour::cream : colour::amber);
            g.drawText (nir, rect (x + byW, c.y + 98, nirW + 4, 18));
            g.fillRect (rect (x + byW, c.y + 115, nirW, 1.0f));   // underlined: a link (not by colour alone)

            g.setColour (colour::moduleEdge);
            g.fillRect (rect (x, c.y + 128, w, 1.0f));
            g.setColour (colour::amber);
            g.setFont (uiFont (10.0f, true));
            g.drawText ("BUILT WITH", rect (x, c.y + 138, w, 14));
            g.setColour (colour::cream);
            g.setFont (uiFont (12.0f));
            drawWrapped (g, "MakeASound, the audio plug-in library by Eyal Amir, and his libraries eacp, Miro, "
                            "EADataStructures, ESIMD and ResEmbed (MIT licence).\n"
#if defined (_WIN32)
                            "Steinberg's VST 3 SDK (MIT licence).\n"   // the Windows VST3 (1.4.8)
#elif defined (__EMSCRIPTEN__)
                            "Emscripten and its C / C++ libraries (MIT and LLVM licences).\n"   // the browser version (1.6.6)
                            "stb by Sean Barrett and the DejaVu fonts, inside eacp.\n"
#else
                            "Apple's AudioUnitSDK (Apache License 2.0).\n"
#endif
                            "EffectsCore and PerKeyPressure, NY's own libraries.",
                         rect (x, c.y + 158, w, 96 + extraH), 15.0f);
            g.setColour (colour::dimCream);
            g.setFont (uiFont (9.5f));
#if defined (__EMSCRIPTEN__)
            // The browser version (1.6.6, the Legal Dept.): its licence texts beside the page; a click on the line opens them.
            g.setColour (colour::amber);
            g.drawText ("The licence texts: nyfiction.com/mug/licenses.txt (click to open)", licenceLine());
#else
            g.drawText ("The licence texts are in Licenses.txt, in the installer's folder.", licenceLine());
#endif
            g.setColour (Color::fromARGB (0xff6b665d));
            g.setFont (uiFont (8.5f));
            // the way out beside the x: the card's last line is the one to NY's other apps
            g.drawText ("click outside or press Esc to close", rect (closeBox().x - 206, closeBox().y, 200, closeBox().h), ui::Justification::Right);
            g.setColour (colour::moduleEdge);
            g.fillRect (rect (x, c.bottom() - 48, w, 1.0f));
            g.setColour (colour::cream);
            g.setFont (uiFont (12.0f));
            const std::string more = "For more of Nir's apps and plugins, click";
            const float moreW = g.measureText (more);
            g.drawText (more, rect (x, c.bottom() - 37, moreW + 4, 22));
            appsButton = rect (x + moreW + 8, c.bottom() - 37, 48, 22);
            g.setColour (colour::ink);
            g.fillRoundedRect (appsButton, 4);
            g.setColour (over == Target::apps ? colour::cream : colour::amber);
            g.drawRoundedRect (reduced (appsButton, 0.5f), 4, 1);
            g.setFont (uiFont (11.0f, true));
            g.drawText ("here", appsButton, ui::Justification::Centred);
        }
        void mouseDown (const ui::MouseEvent& e) override
        {
            pressed = targetAt (e.position);
            if (pressed != Target::none) return;
            if (! card().contains (e.position) || closeBox().contains (e.position))
                setVisible (false);
        }
        bool keyDown (const ui::KeyEvent& key) override
        {
            if (key.keyCode == ui::KeyCode::Escape) { setVisible (false); return true; }
            return false;
        }
    };

    // The owner, 2026-12-24 (every NY app): a click on NY | Mug SYNTH opens the About card, as the "i" does.
    struct TitleMark final : ui::Component
    {
        std::function<void()> onClick;
        TitleMark() { setInterceptsMouseClicks (true); setMouseCursor (eacp::Graphics::MouseCursor::PointingHand); }
        void mouseUp (const ui::MouseEvent& e) override { if (getLocalBounds().contains (e.position) && onClick) onClick(); }
    };

    // ---------------------------------------------------------------- modulation matrix (0.27.0)
    struct ModCell final : Synced
    {
        Link link;
        bool onMainPanel, bipolar, isDepth;
        float shown = -1.0f, dragStart = 0.0f, downY = 0.0f;
        std::string tip;
        ModCell (Link l, bool shownOnMain, bool depthCell)
            : link (l), onMainPanel (shownOnMain), bipolar (l.param.minValue() < 0.0f), isDepth (depthCell)
        {
            setInterceptsMouseClicks (true);
        }
        bool isRouteOn() const
        {
            const float n = link.norm();
            return bipolar ? std::abs (n - 0.5f) > 1.0e-4f : n > 1.0e-4f;
        }
        void sync() override { const float n = link.norm(); if (n != shown) { shown = n; repaint(); } }

        void paint (ui::Graphics& g) override
        {
            const float norm = shown = link.norm();
            const auto r = reduced (getLocalBounds(), 0.5f);
            const float amount = bipolar ? norm * 2.0f - 1.0f : norm;
            const bool on = isDepth ? norm < 0.9999f : isRouteOn();
            const Color hue = amount >= 0.0f ? colour::amber : colour::teal;
            g.setColour (Color::fromARGB (0xff232220));
            g.fillRoundedRect (r, 4);
            if (on)
            {
                g.setColour (hue.withAlpha (0.16f + 0.22f * std::abs (amount)));
                g.fillRoundedRect (r, 4);
                const float y = r.bottom() - 4.0f, w = r.w - 8.0f;
                const float x0 = bipolar ? r.x + r.w * 0.5f : r.x + 4.0f, len = bipolar ? w * 0.5f * amount : w * amount;
                g.setColour (hue);
                g.fillRect (rect (std::min (x0, x0 + len), y, std::abs (len), 2.0f));
            }
            g.setColour (on ? hue.withAlpha (0.9f) : (isMouseOver() ? colour::cream : colour::dimCream));   // an empty cell: plain, not faint (1.6.3, the owner's rule: a control at zero / off keeps its normal look; dimmed reads as disabled)
            g.drawRoundedRect (r, 4, on ? 1.2f : 1.0f);
            if (onMainPanel)
            {
                g.setColour (colour::cream.withAlpha (0.8f));
                fillCircle (g, rect (r.right() - 7.0f, r.y + 3.0f, 4.0f, 4.0f));
            }
            const int shownValue = (int) std::lround (amount * 100.0f);
            g.setFont (uiFont (11.0f, on));
            g.setColour (colour::cream);
            g.drawText (on || isDepth ? std::string (bipolar && shownValue > 0 ? "+" : "") + std::to_string (shownValue) : std::string ("-"),
                        rect (r.x, r.y, r.w, r.h - 3.0f), ui::Justification::Centred);
        }
        void mouseDown (const ui::MouseEvent& e) override { dragStart = link.norm(); downY = e.position.y; link.begin(); }
        void mouseDrag (const ui::MouseEvent& e) override
        {
            const float span = e.modifiers.shift ? 600.0f : 150.0f;
            link.set (dragStart - (e.position.y - downY) / span);
            sync();
        }
        void mouseUp (const ui::MouseEvent&) override { link.end(); }
        void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }
        bool mouseWheelMove (const ui::MouseEvent& e) override { link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? 0.01f : -0.01f)); sync(); return true; }
        void mouseEnter (const ui::MouseEvent&) override { repaint(); }
        void mouseExit (const ui::MouseEvent&) override { repaint(); }
    };

    // 1.4.15: the pitch wheel's RANGE in the matrix (the same parameter as BEND RANGE on the panel): whole
    // semitones, up and down alike. Drag up / down, Shift fine, the mouse wheel one step, double-click the default.
    struct RangeCell final : Synced
    {
        Link link;
        float shown = -1.0f, dragStart = 0.0f, downY = 0.0f;
        explicit RangeCell (Link l) : link (l) { setInterceptsMouseClicks (true); }
        float step() const { return 1.0f / std::max (1.0f, link.param.maxValue() - link.param.minValue()); }
        void sync() override { const float n = link.norm(); if (n != shown) { shown = n; repaint(); } }
        void paint (ui::Graphics& g) override
        {
            shown = link.norm();
            const auto r = reduced (getLocalBounds(), 0.5f);
            g.setColour (Color::fromARGB (0xff232220));
            g.fillRoundedRect (r, 4);
            g.setColour (isMouseOver() ? colour::cream : colour::amber.withAlpha (0.9f));
            g.drawRoundedRect (r, 4, 1.2f);
            g.setColour (colour::cream);
            g.setFont (uiFont (11.0f, true));
            g.drawText ("\xc2\xb1" + std::to_string ((int) std::lround (link.plain())) + " st", r, ui::Justification::Centred);
        }
        void mouseDown (const ui::MouseEvent& e) override { dragStart = link.norm(); downY = e.position.y; link.begin(); }
        void mouseDrag (const ui::MouseEvent& e) override
        {
            const float span = e.modifiers.shift ? 600.0f : 150.0f;
            link.set (dragStart - (e.position.y - downY) / span);
            sync();
        }
        void mouseUp (const ui::MouseEvent&) override { link.end(); }
        void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }
        bool mouseWheelMove (const ui::MouseEvent& e) override { link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? step() : -step())); sync(); return true; }
        void mouseEnter (const ui::MouseEvent&) override { repaint(); }
        void mouseExit (const ui::MouseEvent&) override { repaint(); }
    };

    // 1.4.16: OCTAVE beside RANGE: a click steps the range 2 -> 12 -> 24 -> 2 semitones (shown as 0, 1, 2 octaves;
    // "-" when RANGE is set to something else, and a click then starts at 0).
    struct OctaveCell final : Synced
    {
        Link link;
        int shown = -2;
        explicit OctaveCell (Link l) : link (l) { setInterceptsMouseClicks (true); }
        static constexpr float ranges[3] { 2.0f, 12.0f, 24.0f };
        int index() const
        {
            const int r = (int) std::lround (link.plain());
            return r == 2 ? 0 : r == 12 ? 1 : r == 24 ? 2 : -1;
        }
        void click()
        {
            const int i = index();
            link.setOnce (link.param.toNormalized (ranges[i < 0 ? 0 : (i + 1) % 3]));
            sync();
        }
        void sync() override { const int i = index(); if (i != shown) { shown = i; repaint(); } }
        void paint (ui::Graphics& g) override
        {
            shown = index();
            const auto r = reduced (getLocalBounds(), 0.5f);
            g.setColour (Color::fromARGB (0xff232220));
            g.fillRoundedRect (r, 4);
            g.setColour (isMouseOver() ? colour::cream : colour::amber.withAlpha (0.9f));
            g.drawRoundedRect (r, 4, 1.2f);
            g.setColour (colour::cream);
            g.setFont (uiFont (11.0f, true));
            g.drawText (shown < 0 ? std::string ("-") : std::to_string (shown), r, ui::Justification::Centred);
        }
        void mouseDown (const ui::MouseEvent&) override { click(); }
        void mouseEnter (const ui::MouseEvent&) override { repaint(); }
        void mouseExit (const ui::MouseEvent&) override { repaint(); }
    };

    struct ModMatrix final : ui::Component
    {
        Page& page;
        // 1.4.15: a last row, PITCH WHEEL, that sets how the wheel behaves (it routes nothing): RANGE, MODE, and the
        // scale SCALE mode plays (from the last chord). Its row index is mod::numSrc.
        std::unique_ptr<RangeCell> bendRange;
        std::unique_ptr<SegmentSwitch> bendMode;
        std::unique_ptr<OctaveCell> bendOctave;
        int shownScale = -1, shownChord = -1;
        float shownBend = 0.0f;
        std::unique_ptr<ModCell> cells[mod::numSrc][mod::numDst];
        std::unique_ptr<ModCell> depths[mod::numSrc];
        float shown[mod::numSrc] {};
        float keyPressure[Engine::numVoices] {};

        explicit ModMatrix (Page& p) : page (p)
        {
            setInterceptsMouseClicks (true);
            setWantsKeyboardFocus (true);
            using namespace mug::mod;
            for (int r = 0; r < numSrc; ++r)
            {
                for (int d = 0; d < numDst; ++d)
                    if (const char* pid = cellId (r, d))
                    {
                        // On the main panel too: every legacy route except the wheel's vibrato amount, MOD PW, MOD SPREAD.
                        const auto* legacy = legacyId (r, d);
                        const bool shortcut = legacy != nullptr && legacy != mug::id::wheelVib
                                              && legacy != mug::id::lfoPw && legacy != mug::id::lfoSpread;
                        cells[r][d] = std::make_unique<ModCell> (page.link (pid), shortcut, false);
                        addAndMakeVisible (*cells[r][d]);
                    }
                depths[r] = std::make_unique<ModCell> (page.link (depthId (r)), false, true);
                addAndMakeVisible (*depths[r]);
            }
            bendRange = std::make_unique<RangeCell> (page.link (mug::id::bendRange));
            addAndMakeVisible (*bendRange);
            bendOctave = std::make_unique<OctaveCell> (page.link (mug::id::bendRange));
            addAndMakeVisible (*bendOctave);
            bendMode = std::make_unique<SegmentSwitch> (page.link (mug::id::bendMode), std::vector<std::string> { "SMOOTH", "CHROMATIC", "SCALE", "ARP" });
            addAndMakeVisible (*bendMode);
        }
        static constexpr float colW = 47.0f, headW = 138.0f, depthGap = 12.0f;   // 1.7.0, for the narrower window (58 / 150 / 14 before)
        static constexpr float wheelGap = 10.0f;   // the PITCH WHEEL row sits a little apart: it routes nothing
        // The PITCH WHEEL row's places, in cell columns, all on one line: RANGE label 0, box 1; OCTAVE label 2, button 3;
        // MODE label 4, switch 5-11 (four equal segments, at least 10 px beside CHROMATIC);
        // SCALE (in ARP: CHORD) label 12, name 13-14, note 15- (and under DEPTH, which this row doesn't have).
        Rect wheelSpan (int firstColumn, int columns) const
        {
            const auto a = cellBounds (mod::numSrc, firstColumn);
            return rect (a.x, a.y, (float) columns * colW - 3.0f, a.h);
        }

        Rect card() const
        {
            using namespace mug::mod;
            return centred (getLocalBounds().center(), 24.0f + headW + (float) numDst * colW + depthGap + colW + 21.0f,
                            48.0f + 36.0f + (float) (numSrc + 1) * 34.0f + wheelGap + 50.0f);
        }
        Rect cellBounds (int row, int column) const
        {
            const auto c = card();
            const float x = column < mod::numDst ? c.x + 24.0f + headW + (float) column * colW
                                                 : c.x + 24.0f + headW + (float) mod::numDst * colW + depthGap;
            return rect (std::round (x), std::round (c.y + 48.0f + 36.0f + (float) row * 34.0f + (row >= mod::numSrc ? wheelGap : 0.0f)), colW - 3.0f, 28.0f);
        }
        // The dashed outlines of routes that cannot exist, as one eacp shape (1.4.3; until then a 3 x 1 rectangle
        // per dash): each side's centre line cut 3 on / 3 off, starting 4 px in from the corner, as before.
        ui::PathShape impossible { *this };
        void buildImpossible()
        {
            gw::Path all;
            auto side = [&all] (Point from, Point along, float length)
            {
                const float last = 4.0f + 6.0f * std::floor ((length - 8.0f - 0.001f) / 6.0f);   // where the last dash starts
                gw::Path line;
                line.moveTo ({ from.x + along.x * 4.0f, from.y + along.y * 4.0f });
                line.lineTo ({ from.x + along.x * (last + 3.0f), from.y + along.y * (last + 3.0f) });
                all.append (gw::dashPath (line, { .lengths = { 3.0f, 3.0f } }));
            };
            for (int r = 0; r < mod::numSrc; ++r)
                for (int d = 0; d < mod::numDst; ++d)
                    if (cells[r][d] == nullptr)
                    {
                        const auto b = reduced (cellBounds (r, d), 0.5f);
                        side ({ b.x, b.y + 0.5f }, { 1, 0 }, b.w);
                        side ({ b.x, b.bottom() - 0.5f }, { 1, 0 }, b.w);
                        side ({ b.x + 0.5f, b.y }, { 0, 1 }, b.h);
                        side ({ b.right() - 0.5f, b.y }, { 0, 1 }, b.h);
                    }
            impossible.setPath (gw::strokeToFill (all, { .width = 1.0f, .cap = gw::LineCap::Butt }));
            ++shapeBuilds;
        }
        void resized() override
        {
            for (int r = 0; r < mod::numSrc; ++r)
            {
                for (int d = 0; d < mod::numDst; ++d)
                    if (cells[r][d] != nullptr) cells[r][d]->setBounds (cellBounds (r, d));
                depths[r]->setBounds (cellBounds (r, mod::numDst));
            }
            bendRange->setBounds (wheelSpan (1, 1));
            bendOctave->setBounds (wheelSpan (3, 1));
            bendMode->setBounds (wheelSpan (5, 7));
            buildImpossible();
        }
        int activeRoutes() const
        {
            int n = 0;
            for (auto& row : cells) for (auto& c : row) if (c != nullptr && c->isRouteOn()) ++n;
            return n;
        }
        bool hasParameter (const std::string& pid) const
        {
            for (int r = 0; r < mod::numSrc; ++r)
            {
                for (int d = 0; d < mod::numDst; ++d)
                    if (cells[r][d] != nullptr && cells[r][d]->link.param.id() == pid) return true;
                if (depths[r]->link.param.id() == pid) return true;
            }
            return pid == mug::id::bendRange || pid == mug::id::bendMode;
        }
        void refresh (bool force)
        {
            bool changed = force;
            const auto& now = page.live;
            for (int r = 0; r < mod::numSrc; ++r)
            {
                const float v = now.sources[(size_t) r];
                changed |= std::abs (v - shown[r]) > 0.004f;
                shown[r] = v;
            }
            for (int i = 0; i < Engine::numVoices; ++i)
            {
                const auto& voice = now.voices[(size_t) i];
                const float v = voice.state == 1 ? voice.pressure : 0.0f;
                changed |= std::abs (v - keyPressure[i]) > 0.004f;
                keyPressure[i] = v;
            }
            for (auto& row : cells) for (auto& c : row) if (c != nullptr) c->sync();
            for (auto& d : depths) d->sync();
            bendRange->sync();
            bendMode->sync();
            bendOctave->sync();
            const int scale = now.scale;
            const float bend = now.bend;
            changed |= scale != shownScale || now.chord != shownChord || std::abs (bend - shownBend) > 0.004f;
            shownScale = scale;
            shownChord = now.chord;
            shownBend = bend;
            if (changed) repaint();
        }

        void paint (ui::Graphics& g) override
        {
            using namespace mug::mod;
            g.fillAll (Color::black (0.6f));
            const auto c = card();
            g.setColour (colour::module);
            g.fillRoundedRect (c, 8);
            g.setColour (colour::amber.withAlpha (0.7f));
            g.drawRoundedRect (c, 8, 1.2f);
            g.setColour (colour::amber);
            g.setFont (uiFont (13.0f, true));
            g.drawText ("MODULATION", rect (c.x + 24, c.y + 14, 140, 20));
            g.setColour (colour::dimCream);
            g.setFont (uiFont (11.0f));
            g.drawText ("sources (rows) move destinations (columns): drag a cell up or down to set how much", rect (c.x + 150, c.y + 14, 600, 20));
            g.setFont (uiFont (17.0f));
            g.drawText ("\xc3\x97", rect (c.right() - 34, c.y + 8, 24, 24), ui::Justification::Centred);
            g.setColour (colour::moduleEdge);
            g.fillRect (rect (c.x + 20, c.y + 42, c.w - 40, 1.0f));

            // Column headers (two lines when long)
            for (int d = 0; d <= numDst; ++d)
            {
                g.setFont (uiFont (9.0f, true));
                const auto cb = cellBounds (0, d);
                std::string name = d == numDst ? std::string ("DEPTH") : std::string (dstName[d]);
                std::transform (name.begin(), name.end(), name.begin(), [] (unsigned char ch) { return (char) std::toupper (ch); });
                g.setColour (d == numDst ? colour::amber : colour::cream);
                const auto space = name.find (' ');
                const auto first = name.substr (0, space);
                float size = 9.0f;
                while (size > 7.0f && g.measureText (first) > cb.w + 2) { size -= 0.5f; g.setFont (uiFont (size, true)); }
                if (g.measureText (name) > cb.w + 2 && space != std::string::npos)
                {
                    g.drawText (name.substr (0, space), rect (cb.x - 2, c.y + 50, cb.w + 4, 14), ui::Justification::Centred);
                    g.drawText (name.substr (space + 1), rect (cb.x - 2, c.y + 64, cb.w + 4, 14), ui::Justification::Centred);
                }
                else
                    g.drawText (name, rect (cb.x - 2, c.y + 64, cb.w + 4, 14), ui::Justification::Centred);
            }

            for (int r = 0; r < numSrc; ++r)
            {
                const auto cell = cellBounds (r, 0);
                const auto head = rect (c.x + 24.0f, cell.y, headW - 8.0f, cell.h);
                std::string name = srcName[r];
                std::transform (name.begin(), name.end(), name.begin(), [] (unsigned char ch) { return (char) std::toupper (ch); });
                g.setColour (colour::cream);
                g.setFont (uiFont (10.5f, true));
                g.drawText (name, rect (head.x, head.y, head.w, 16.0f));
                std::string info;
                if (r == lfo1) info = fixed (page.plugin.params.find (mug::id::lfoRate)->getValue(), 2) + " Hz";
                if (r == lfo2)
                {
                    auto* shape = page.plugin.params.find (mug::id::lfo2Shape);
                    std::string waveName = shape->valueToText (shape->getValue());
                    std::transform (waveName.begin(), waveName.end(), waveName.begin(), [] (unsigned char ch) { return (char) std::tolower (ch); });
                    info = fixed (page.plugin.params.find (mug::id::lfo2Rate)->getValue(), 2) + " Hz " + waveName;
                }
                if (! info.empty())
                {
                    g.setColour (colour::dimCream);
                    g.setFont (uiFont (8.5f));
                    g.drawText (info, rect (head.x, head.y, head.w, 16.0f), ui::Justification::Right);
                }
                const bool bipolarSource = r == lfo1 || r == lfo2 || r == key || r == ribbon;
                const auto bar = rect (head.x, head.y + 20.0f, head.w, 4.0f);
                g.setColour (Color::fromARGB (0xff2c2a27));
                g.fillRoundedRect (bar, 2.0f);
                const float v = std::clamp (shown[r], -1.0f, 1.0f);
                g.setColour (colour::amber);
                if (bipolarSource)
                {
                    const float mid = bar.x + bar.w * 0.5f, len = bar.w * 0.5f * v;
                    g.fillRect (rect (std::min (mid, mid + len), bar.y, std::abs (len), bar.h));
                    g.setColour (colour::dimCream);
                    g.fillRect (rect (mid - 0.5f, bar.y - 1.0f, 1.0f, bar.h + 2.0f));
                }
                else if (v > 0.0f)
                    g.fillRoundedRect (rect (bar.x, bar.y, bar.w * v, bar.h), 2.0f);
                if (r == press)   // 0.27.2: one dot per pressed key (the bar is the strongest)
                    for (int i = 0; i < Engine::numVoices; ++i)
                        if (keyPressure[i] > 0.01f)
                        {
                            const float x = bar.x + bar.w * std::min (1.0f, keyPressure[i]), cy = bar.y + bar.h * 0.5f;
                            g.setColour (Color::black());
                            fillCircle (g, rect (x - 3.5f, cy - 3.5f, 7.0f, 7.0f));
                            g.setColour (colour::hot);
                            fillCircle (g, rect (x - 2.5f, cy - 2.5f, 5.0f, 5.0f));
                        }
            }
            paintWheelRow (g);
            // Routes that cannot exist: a faint dashed outline
            g.setColour (colour::moduleEdge.withAlpha (0.6f));
            g.fillPath (impossible);
            g.setColour (colour::moduleEdge);
            g.fillRect (rect (cellBounds (0, numDst).x - 8.0f, c.y + 52.0f, 1.0f, (float) numSrc * 34.0f + 30.0f));
            g.setColour (colour::dimCream);
            g.setFont (uiFont (9.5f));
            g.drawText ("Shift-drag: fine   \xc2\xb7   double-click: back to 0   \xc2\xb7   \xe2\x97\x8f also on the main panel   \xc2\xb7   "
                        "dashed: not possible   \xc2\xb7   DEPTH scales a whole row   \xc2\xb7   Esc or click outside to close",
                        rect (c.x + 24.0f, c.bottom() - 34.0f, c.w - 48.0f, 16.0f), ui::Justification::Centred);
        }
        void paintWheelRow (ui::Graphics& g)
        {
            const auto c = card();
            const auto cell = cellBounds (mod::numSrc, 0);
            g.setColour (colour::moduleEdge);
            g.fillRect (rect (c.x + 20.0f, cell.y - wheelGap * 0.5f - 3.0f, cellBounds (0, mod::numDst).x - 8.0f - (c.x + 20.0f), 1.0f));
            const auto head = rect (c.x + 24.0f, cell.y, headW - 8.0f, cell.h);
            g.setColour (colour::cream);
            g.setFont (uiFont (10.5f, true));
            g.drawText ("PITCH WHEEL", rect (head.x, head.y, head.w, 16.0f));
            const auto bar = rect (head.x, head.y + 20.0f, head.w, 4.0f);   // the wheel, like the bipolar sources
            g.setColour (Color::fromARGB (0xff2c2a27));
            g.fillRoundedRect (bar, 2.0f);
            const float mid = bar.x + bar.w * 0.5f, len = bar.w * 0.5f * std::clamp (shownBend, -1.0f, 1.0f);
            g.setColour (colour::amber);
            g.fillRect (rect (std::min (mid, mid + len), bar.y, std::abs (len), bar.h));
            g.setColour (colour::dimCream);
            g.fillRect (rect (mid - 0.5f, bar.y - 1.0f, 1.0f, bar.h + 2.0f));

            g.setFont (uiFont (9.0f, true));
            g.setColour (colour::amber);
            g.drawText ("RANGE", wheelSpan (0, 1), ui::Justification::Centred);
            g.drawText ("OCTAVE", wheelSpan (2, 1), ui::Justification::Centred);
            g.drawText ("MODE", wheelSpan (4, 1), ui::Justification::Centred);
            const int mode = (int) std::lround (bendMode->link.plain());
            const bool arpMode = mode == 3, scaleMode = mode == 2 || arpMode;
            g.drawText (arpMode ? "CHORD" : "SCALE", wheelSpan (12, 1), ui::Justification::Centred);
            const auto nameBox = reduced (wheelSpan (13, 2), 0.5f);
            g.setColour (Color::fromARGB (0xff232220));
            g.fillRoundedRect (nameBox, 4);
            g.setColour (scaleMode ? colour::amber.withAlpha (0.9f) : colour::moduleEdge);
            g.drawRoundedRect (nameBox, 4, 1.0f);
            const mug::scales::Scale sc { std::clamp (shownScale / 8, 0, 11), std::clamp (shownScale % 8, 0, mug::scales::numModes - 1) };
            g.setColour (colour::cream);   // in every mode (1.6.3, the owner's rule: a control at zero / off keeps its normal look; dimmed reads as disabled)
            const auto name = arpMode ? mug::scales::chordNotes ((uint16_t) (shownChord & 0x0FFF), std::clamp (shownChord / 4096, 0, 11)) : sc.name();
            float size = 11.0f;   // (a chord of many notes: smaller, so it fits)
            g.setFont (uiFont (size, scaleMode));
            while (size > 6.0f && g.measureText (name) > nameBox.w - 8.0f) { size -= 0.5f; g.setFont (uiFont (size, scaleMode)); }
            g.drawText (name, nameBox, ui::Justification::Centred);
            g.setColour (colour::dimCream);
            g.setFont (uiFont (8.5f));
            const auto note = wheelSpan (15, mod::numDst - 15);
            g.drawText ("from the last chord (3+ notes)",
                        rect (note.x + 2.0f, note.y, note.w + depthGap + colW - 2.0f, note.h), ui::Justification::Left);
        }
        void mouseDown (const ui::MouseEvent& e) override
        {
            const auto c = card();
            if (! c.contains (e.position) || rect (c.right() - 34, c.y + 8, 24, 24).contains (e.position))
                setVisible (false);
        }
        bool keyDown (const ui::KeyEvent& key) override
        {
            if (key.keyCode == ui::KeyCode::Escape) { setVisible (false); return true; }
            return false;
        }
    };

    // ---------------------------------------------------------------- dialogs (SAVE / SAVE AS)
    struct DialogLayer final : ui::Component
    {
        std::string title, message;
        std::vector<std::pair<std::string, int>> buttons;   // (text, result)
        std::vector<std::unique_ptr<Button>> buttonViews;
        std::unique_ptr<ui::TextEditor> field;
        std::function<void (int, const std::string&)> onResult;
        int returnResult = 1, escapeResult = 0;

        DialogLayer() { setInterceptsMouseClicks (true); setWantsKeyboardFocus (true); }
        Rect card() const { return centred (getLocalBounds().center(), 420, field != nullptr ? 170 : 140); }

        void open (std::string t, std::string m, std::vector<std::pair<std::string, int>> b, std::optional<std::string> fieldText,
                   std::function<void (int, const std::string&)> done)
        {
            title = std::move (t); message = std::move (m); buttons = std::move (b); onResult = std::move (done);
            for (auto& v : buttonViews) removeChildComponent (*v);
            buttonViews.clear();
            if (field != nullptr) { removeChildComponent (*field); field.reset(); }
            if (fieldText)
            {
                field = std::make_unique<ui::TextEditor> (*fieldText);
                field->setFont (uiFont (13.0f));
                field->setColour (colour::cream);
                field->setAccentColour (colour::amber);
                field->onReturnKey = [this] (const std::string&) { finish (returnResult); };
                field->onEscapeKey = [this] { finish (escapeResult); };
                addAndMakeVisible (*field);
            }
            for (auto& [text, result] : buttons)
            {
                auto v = std::make_unique<Button> (text);
                const int r = result;
                v->onClick = [this, r] { finish (r); };
                addAndMakeVisible (*v);
                buttonViews.push_back (std::move (v));
            }
            setVisible (true);
            toFront();
            resized();
            repaint();
            if (field != nullptr) { field->grabKeyboardFocus(); field->selectAll(); }
            else grabKeyboardFocus();
        }

        std::string fieldText() const { return field != nullptr ? field->getText() : std::string(); }

        void finish (int result)
        {
            if (! isVisible()) return;
            const auto text = fieldText();
            auto done = std::move (onResult);
            onResult = nullptr;
            setVisible (false);
            if (done) done (result, text);
        }

        void resized() override
        {
            const auto c = card();
            if (field != nullptr) field->setBounds (rect (c.x + 20, c.y + 74, c.w - 40, 26));
            float x = c.right() - 20;
            for (int i = (int) buttonViews.size() - 1; i >= 0; --i)
            {
                const float w = std::max (74.0f, 16.0f + 7.5f * (float) buttonViews[(size_t) i]->text.size());
                x -= w;
                buttonViews[(size_t) i]->setBounds (rect (x, c.bottom() - 42, w, 26));
                x -= 8;
            }
        }

        void paint (ui::Graphics& g) override
        {
            g.fillAll (Color::black (0.55f));
            const auto c = card();
            g.setColour (Color::fromARGB (0xff1a1917));
            g.fillRoundedRect (c, 8);
            g.setColour (colour::amber);
            g.drawRoundedRect (c, 8, 1.2f);
            g.setColour (colour::cream);
            g.setFont (uiFont (14.0f, true));
            g.drawText (title, rect (c.x + 20, c.y + 14, c.w - 40, 20));
            g.setFont (uiFont (12.0f));
            drawWrapped (g, message, rect (c.x + 20, c.y + 40, c.w - 40, 34), 15.0f);
        }

        bool keyDown (const ui::KeyEvent& key) override
        {
            if (key.keyCode == ui::KeyCode::Escape) { finish (escapeResult); return true; }
            if (key.keyCode == ui::KeyCode::Return) { finish (returnResult); return true; }
            return false;
        }
    };

    // ================================================================================================ the page
    MugSynthMS& plugin;
    Root root { *this };
    std::vector<Module> modules;
    std::vector<Caption> captions;
    std::vector<Rect> lines;                           // the thin dividers inside modules
    std::vector<std::unique_ptr<Synced>> controls;     // knobs, sliders, switches, bars
    std::vector<std::pair<std::string, Synced*>> byId; // which control shows which parameter
    std::array<StereoBar*, 3> stereoBars {}, fanBars {};
    std::array<Knob*, 3> pwKnobs {}, morphKnobs {};   // 1.4.11: one cell, PW on Pulse, MORPH on the other waves
    std::array<Slider*, 5> mixerFaders {};            // 1.7.0: OSC 1-3, NOISE, VOLUME (their meters)
    static constexpr int width = panelW, height = panelH;

    WheelsDisplay wheels { *this };
    EnvelopeView filterEnvView { *this, 0 }, ampEnvView { *this, 1 };
    VoiceMonitor voiceMonitor { *this };
    StereoScope scope { *this };
    WaveDisplay waveDisplay { *this };
    HelpButton helpButton, aboutButton;
    ny::GuideButton guideButton { "Mug Synth", "mugsynth-releases" };   // (1.6.5) the "?" beside the "i": opens the guide
    HelpOverlay helpOverlay;
    AboutOverlay aboutOverlay;
    TitleMark titleMark;
    std::unique_ptr<ModMatrix> modPanel;
    // The preset selector (1.4.14, PresetViews: Ox's selector, shared): < > and the preset's name open a browser grouped
    // by ROLE (the categories) or CHARACTER (Presets.h presetCharacters); the user's presets at its foot (x: to the Trash).
    static presetviews::Theme presetTheme()
    {
        presetviews::Theme th;
        th.panel = Color::fromARGB (0xff1a1917);
        th.edge = colour::moduleEdge;
        th.accent = colour::amber;
        th.ink = colour::ink;
        th.text = colour::cream;
        th.dimText = colour::dimCream;
        return th;
    }
    presetviews::Library presetLib;
    presetviews::PresetBar presetBar { presetTheme() };
    std::unique_ptr<presetviews::Browser> browser;
    presetviews::DeletePrompt deletePrompt { presetTheme() };
    Button saveButton { "SAVE AS" };
    Button modButton { "MOD MATRIX" };
    DialogLayer dialog;
    Dialog dialogKind = Dialog::none;

    // ---------------------------------------------------------------- keys (1.4.10)
    // The owner (2026-12-14, every NY plug-in): while the panel is open, keys it does not use, above all the space bar
    // (the music app's play / stop), go on to the host. Mug uses keys only while something that takes them is open:
    // Esc closes the help, About, the matrix and the PRESET menu, the SAVE dialogs type a name and take Return / Esc.
    // Then the panel's components get the keys as before; otherwise every key goes straight to the host.
    MakeASound::Editor* editor = nullptr;
    HostKeys hostKeys { *this };

    bool wantsKeys() const
    {
        return helpOverlay.isVisible() || aboutOverlay.isVisible() || (modPanel != nullptr && modPanel->isVisible())
            || dialog.isVisible() || (browser != nullptr && browser->isVisible()) || deletePrompt.isVisible();
    }
    void keyDown (const eacp::Graphics::KeyEvent& key) override { handKey (key, true); }
    void keyUp (const eacp::Graphics::KeyEvent& key) override { handKey (key, false); }
    void handKey (const eacp::Graphics::KeyEvent& key, bool down)
    {
        if (down && key.keyCode == ui::KeyCode::Escape && (deletePrompt.isVisible() || (browser != nullptr && browser->isVisible())))
        {
            if (deletePrompt.isVisible()) deletePrompt.setVisible (false); else closeBrowser();
            return;
        }
        if (wantsKeys())
        {
            if (down) ui::ComponentHost::keyDown (key); else ui::ComponentHost::keyUp (key);
            return;
        }
        if (! ((editor != nullptr && editor->forwardUnhandledKey (key)) || hostKeys.pass (key)))
            passKeyOn();
    }
    std::vector<std::string> userPresetNames;
    std::string bubbleText;
    Rect bubbleArea;
    int ticks = 0;
    std::optional<eacp::Threads::Timer> timer;

    explicit Page (MugSynthMS& p) : plugin (p)
    {
        setBackgroundColour (colour::panel);
        buildPanel();
        modPanel = std::make_unique<ModMatrix> (*this);

        for (auto* c : std::initializer_list<ui::Component*> { &scope, &waveDisplay, &filterEnvView, &ampEnvView, &voiceMonitor, &wheels, &helpButton,
                                                              &aboutButton, &guideButton, &presetBar, &saveButton, &modButton })
            root.addAndMakeVisible (*c);
        helpButton.onClick = [this] { modPanel->setVisible (false); aboutOverlay.setVisible (false); helpOverlay.setVisible (true); helpOverlay.toFront(); helpOverlay.grabKeyboardFocus(); };
        // The About button: a small amber "i" right of SAVE, at the header's right end (1.4.9: the NY mark moved into
        // the title at the left, so PRESET, SAVE and "i" moved 46 px right).
        aboutButton.glyph = "i";
        aboutButton.fill = colour::ink;
        aboutButton.ring = colour::amber;
        aboutButton.setBounds (rect ((float) (width - cheekW - margin - 18), 17, 18, 18));
        guideButton.setBounds (rect ((float) (width - cheekW - margin - 42), 17, 18, 18));
        guideButton.ink = guideButton.ring = colour::amber;
        guideButton.font = [] (float size) { return uiFont (size, true); };
        aboutButton.onClick = [this] { modPanel->setVisible (false); helpOverlay.setVisible (false); aboutOverlay.setVisible (true); aboutOverlay.toFront(); aboutOverlay.grabKeyboardFocus(); };
        titleMark.setBounds (rect ((float) (cheekW + margin) - 4, 6, 206, (float) headerH - 12));   // the title's letters (paintTitle)
        titleMark.onClick = [this] { aboutButton.onClick(); };
        root.addAndMakeVisible (titleMark);

        // 1.4.14: the preset bar (was the PRESET label and box) ends where the box did; MOD MATRIX moved left for it.
        const float barRight = (float) (width - cheekW - margin - 48 - 70), barW = 252;
        presetBar.showSave = false;   // Mug keeps its own SAVE / SAVE AS
        presetBar.setBounds (rect (barRight - barW, 13, barW, 26));
        presetBar.onStep = [this] (int direction) { stepPreset (direction); };
        presetBar.onName = [this] { if (browser->isVisible()) closeBrowser(); else openBrowser(); };
        saveButton.setBounds (rect (barRight + 6, 13, 64, 26));
        saveButton.onClick = [this] { closeBrowser(); savePressedImpl(); };
        modButton.setBounds (rect (presetBar.getBounds().x - 12 - 120, 13, 120, 26));
        modButton.onClick = [this] { helpOverlay.setVisible (false); aboutOverlay.setVisible (false); showMatrix (true); };

        buildPresetLibrary();
        browser = std::make_unique<presetviews::Browser> (presetLib, presetviews::Actions {
            .chooseFactory = [this] (int i) { closeBrowser(); chooseImpl (i + 1); },
            .chooseUser = [this] (int u) { closeBrowser(); chooseImpl (userIdBase + u); },
            .askDelete = [this] (int u) { if (u >= 0 && u < (int) userPresetNames.size()) deletePrompt.ask (userPresetNames[(size_t) u]); },
            .close = [this] { closeBrowser(); },
            .axisChanged = [this] (int a) { plugin.browserAxis = a; updatePresetBar(); } }, presetTheme());
        browser->maxHeight = (float) height - 48;
        browser->setBounds (rect (barRight + 4 - 540, 42, 540, browser->maxHeight));
        browser->alignRight = barRight + 4;
        browser->setVisible (false);
        root.addChildComponent (*browser);
        deletePrompt.trashName = trashName();
        deletePrompt.confirm = [this] { deleteUserPreset (deletePrompt.name); };
        root.addChildComponent (deletePrompt);
        deletePrompt.setBounds (rect (0, 0, (float) width, (float) height));
        deletePrompt.setVisible (false);
        root.addChildComponent (helpOverlay);
        root.addChildComponent (aboutOverlay);
        root.addChildComponent (*modPanel);
        root.addChildComponent (dialog);
        for (auto* layer : std::initializer_list<ui::Component*> { &helpOverlay, &aboutOverlay, modPanel.get(), &dialog })
        {
            layer->setBounds (rect (0, 0, (float) width, (float) height));
            layer->setVisible (false);   // opened by "?", MOD MATRIX and SAVE
        }

        setRootComponent (root);
        root.setBounds (rect (0, 0, (float) width, (float) height));
        userPresetNames = UserPresetFiles::names();
        refresh (true);
    }

    ~Page() override { timer.reset(); }

    void startTimer() { timer.emplace ([this]
    {
        constexpr double tickSeconds = 1.0 / timerHz;
        showReading (plugin.heardClock.secondsToWait (plugin.currentSampleRate(), tickSeconds));
        refresh (false);
    }, timerHz); }
    void stopTimer() { timer.reset(); }

    Link link (const char* pid) { return Link { plugin, *plugin.params.find (pid) }; }

    // ---------------------------------------------------------------- layout (1.7.0, the owner's choice of the mockups)
    // The top row follows the sound: OSCILLATORS, MIXER over FILTER, MODIFIERS (both contours, both LFOs); under it the STEREO
    // FIELD, VOICES, TOUCH over PLAYING. Places are in points; a module's metal plate is in Resources/panel.jpg
    // (Resources/panel.json has the same numbers).
    template <typename C>
    C* place (const char* pid, std::unique_ptr<C> control, const Rect& area)
    {
        auto* c = control.get();
        c->setBounds (area);
        byId.push_back ({ pid, c });
        root.addAndMakeVisible (*c);
        controls.push_back (std::move (control));
        return c;
    }
    std::function<void (const std::string&, Rect)> bubbleShower() { return [this] (const std::string& t, Rect r) { bubbleText = t; bubbleArea = r; root.repaint(); }; }
    std::function<void()> bubbleHider() { return [this] { bubbleText.clear(); root.repaint(); }; }

    Knob* addKnob (const char* pid, const char* label, const Rect& area, bool bipolar = false, float radius = 20.0f, float labelY = 73.0f)
    {
        const mug::ParamSpec* spec = nullptr;
        for (const auto& s : mug::parameterSpecs()) if (std::string_view (s.id) == pid) spec = &s;
        const bool isChoice = spec->kind == mug::ParamSpec::Kind::choice;
        auto k = std::make_unique<Knob> (link (pid), label, isChoice ? (int) spec->choices.size() : 0, bipolar, isChoice);
        k->radius = radius;
        k->labelY = labelY;
        k->showBubble = bubbleShower();
        k->hideBubble = bubbleHider();
        return place (pid, std::move (k), area);
    }
    // An upright slider with its slot's middle at cx, from top to top + h, and its label (one or two lines) under it.
    Slider* addSlider (const char* pid, const char* label, float cx, float top, float h, float w, bool bipolar = false, const char* label2 = nullptr)
    {
        auto s = std::make_unique<Slider> (link (pid), Slider::Look::upright, bipolar);
        s->showBubble = bubbleShower();
        s->hideBubble = bubbleHider();
        captions.push_back ({ label, rect (cx - 25, top + h + 4, 50, 10), colour::cream, 7.5f, ui::Justification::Centred });
        if (label2 != nullptr) captions.push_back ({ label2, rect (cx - 25, top + h + 13, 50, 10), colour::cream, 7.5f, ui::Justification::Centred });
        return place (pid, std::move (s), rect (cx - w * 0.5f, top - 8, w, h + 16));
    }
    Slider* addFader (const char* pid, const char* label, float cx, float top, float h, bool numbers, int meters)
    {
        auto s = std::make_unique<Slider> (link (pid), Slider::Look::fader, false);
        s->centreX = numbers ? 29.0f : 16.0f;
        s->numbers = numbers;
        s->numMeters = meters;
        s->showBubble = bubbleShower();
        s->hideBubble = bubbleHider();
        const float x = cx - s->centreX, right = cx + 14.0f + (float) meters * 6.0f + 1.0f;
        captions.push_back ({ label, rect (cx - 25 + (meters > 1 ? 6 : 4), top + h + 8, 50, 12), colour::cream, 9.0f, ui::Justification::Centred });
        return place (pid, std::move (s), rect (x, top - 6, right - x, h + 12));
    }
    // A row: name, sideways slider, value; cy is its middle.
    Slider* addRow (const char* pid, const char* name, float x, float cy, float w, float nameW, float h, Color accent, bool bipolar = false)
    {
        auto s = std::make_unique<Slider> (link (pid), Slider::Look::row, bipolar);
        s->name = name;
        s->nameW = nameW;
        s->accent = accent;
        return place (pid, std::move (s), rect (x, cy - h * 0.5f, w, h));
    }
    SegmentSwitch* addSwitch (const char* pid, std::vector<std::string> labels, const Rect& area)
    {
        return place (pid, std::make_unique<SegmentSwitch> (link (pid), std::move (labels)), area);
    }
    StereoBar* addBar (const char* pid, const Rect& area) { return place (pid, std::make_unique<StereoBar> (link (pid)), area); }
    void addCaption (const char* text, float x, float y, Color c = colour::amber) { captions.push_back ({ text, rect (x, y, 160, 11), c }); }
    void addRule (float x, float y, float w) { lines.push_back (rect (x, y, w, 1)); }
    void addDivider (float x, float y, float h) { lines.push_back (rect (x, y, 1, h)); }

    void buildPanel()
    {
        using namespace mug;
        const float x1 = (float) (cheekW + margin), y1 = (float) headerH, y2 = 386;
        modules = {
            { "OSCILLATORS", rect (x1, y1, 464, 324) },
            { "MIXER", rect (510, y1, 240, 158) },
            { "FILTER", rect (510, 216, 240, 158) },
            { "MODIFIERS", rect (758, y1, 300, 324) },
            { "STEREO FIELD", rect (x1, y2, 484, 228), true, true },
            { "VOICES", rect (530, y2, 170, 228), true },
            { "TOUCH", rect (708, y2, 350, 118) },
            { "PLAYING", rect (708, 512, 350, 102) },
        };
        waveDisplay.setBounds (rect (240, 9, 300, 33));
        buildOscillators (x1 + pad, y1 + titleH);
        buildMixerAndFilter();
        buildModifiers (758, y1);
        buildStereoField (x1, y2);
        voiceMonitor.setBounds (rect (538, y2 + 28, 154, 190));
        buildTouchAndPlaying (708, y2);
        updateMorphKnobs();
    }

    void buildOscillators (float x, float y)
    {
        using namespace mug;
        struct Osc { const char *range, *tune, *wave, *pw, *morph, *spread, *phase, *stack, *fan, *stereo; };
        const Osc oscs[] {
            { id::osc1Range, id::pitchEnv, id::osc1Wave, id::osc1Pw, id::osc1Morph, id::osc1Spread, id::osc1Phase, id::osc1Stack, id::osc1Fan, id::osc1Stereo },
            { id::osc2Range, id::osc2Detune, id::osc2Wave, id::osc2Pw, id::osc2Morph, id::osc2Spread, id::osc2Phase, id::osc2Stack, id::osc2Fan, id::osc2Stereo },
            { id::osc3Range, id::osc3Detune, id::osc3Wave, id::osc3Pw, id::osc3Morph, id::osc3Spread, id::osc3Phase, id::osc3Stack, id::osc3Fan, id::osc3Stereo } };
        const char* names[] { "OSCILLATOR 1", "OSCILLATOR 2", "OSCILLATOR 3" };
        for (int i = 0; i < 3; ++i)
        {
            const auto& o = oscs[i];
            const float rowY = y + (float) (i * cellH);
            auto cell = [&] (int column) { return rect (x + (float) (column * cellW), rowY, (float) cellW, (float) cellH); };
            if (i > 0) addRule (x - 2, rowY, 448);
            addKnob (o.range, "RANGE", cell (0));
            addKnob (o.tune, i == 0 ? "ENV > PITCH" : "DETUNE", cell (1), i > 0);
            addKnob (o.wave, "WAVEFORM", cell (2));
            // MORPH (1.4.11) in the PW knob's cell; the waveform decides which one shows (updateMorphKnobs). Each keeps its
            // own value, so going to Pulse and back brings the width and the morph back as they were.
            pwKnobs[(size_t) i] = addKnob (o.pw, "PW", cell (3));
            morphKnobs[(size_t) i] = addKnob (o.morph, "MORPH", cell (3));
            addKnob (o.spread, "SPREAD", cell (4));
            addKnob (o.phase, "PHASE", cell (5));
            // The row's caption line: name, STACK, FAN above MORPH, STEREO above SPREAD and PHASE
            addCaption (names[i], x, rowY + 1);
            addSwitch (o.stack, { "1", "2", "3", "4" }, rect (x + 76, rowY, 68, 13));
            addCaption ("STACK", x + 150, rowY + 1);
            addCaption ("FAN", x + 3 * cellW - 26, rowY + 1);
            fanBars[(size_t) i] = addBar (o.fan, rect (x + 3 * cellW, rowY, cellW - 12, 13));
            addCaption ("STEREO", x + 4 * cellW + 8, rowY + 1);
            stereoBars[(size_t) i] = addBar (o.stereo, rect (x + 4 * cellW + 54, rowY, 2 * cellW - 62, 13));
        }
    }

    void buildMixerAndFilter()
    {
        using namespace mug;
        const char* mixIds[] { id::mixOsc1, id::mixOsc2, id::mixOsc3, id::mixNoise };
        const char* mixNames[] { "OSC 1", "OSC 2", "OSC 3", "NOISE" };
        for (int i = 0; i < 4; ++i)
            mixerFaders[(size_t) i] = addFader (mixIds[i], mixNames[i], 543.0f + 37.0f * (float) i, 84, 90, i == 0, 1);
        addDivider (680, 78, 118);
        mixerFaders[4] = addFader (id::volume, "VOLUME", 712, 84, 90, false, 2);

        addSwitch (id::fSlope, { "24 dB", "12 dB", "VINT" }, rect (520, 243, 112, 13));
        addKnob (id::cutoff, "CUTOFF", rect (511, 257, 67, 90), false, 18.0f, 72.0f);
        addKnob (id::emphasis, "EMPHASIS", rect (577, 257, 63, 90), false, 15.0f, 72.0f);
        addDivider (641, 244, 120);
        addSlider (id::contour, "CONT.", 657, 246, 92, 26, false, "AMT");
        addSlider (id::keyTrack, "KBD", 683, 246, 92, 26, false, "TRACK");
        addSlider (id::drive, "DRIVE", 709, 246, 92, 26);
        addSlider (id::hpCutoff, "HI", 735, 246, 92, 26, false, "PASS");
    }

    void buildModifiers (float x, float y)
    {
        using namespace mug;
        const float half = 150, l = x + 10, r = x + half + 10, w = half - 20;
        const char* names[] { "A", "D", "S", "R" };
        const char* ids[2][4] { { id::fAttack, id::fDecay, id::fSustain, id::fRelease }, { id::aAttack, id::aDecay, id::aSustain, id::aRelease } };
        for (int b = 0; b < 2; ++b)
        {
            const float bx = b == 0 ? l : r;
            addCaption (b == 0 ? "FILTER CONTOUR" : "LOUDNESS CONTOUR", bx, y + 29);
            for (int i = 0; i < 4; ++i)
                addSlider (ids[b][i], names[i], bx + 14 + 34.0f * (float) i, y + 46, 64, 32);
            (b == 0 ? filterEnvView : ampEnvView).setBounds (rect (bx, y + 128, w, 44));
        }
        addDivider (x + half, y + 28, 146);

        addRule (l, y + 180, 2 * half - 20);
        addCaption ("LFO 1", l, y + 187);
        addSwitch (id::lfoShape, { "", "", "", "", "" }, rect (l + 32, y + 185, w - 32, 15))->waves
            = { LfoShape::triangle, LfoShape::sine, LfoShape::square, LfoShape::saw, LfoShape::sampleHold };
        addRow (id::lfoRate, "RATE", l, y + 215, w, 34, 20, colour::amber);
        addRow (id::lfoDelay, "DELAY", l, y + 235, w, 34, 20, colour::amber);
        addCaption ("LFO 2", r, y + 187);
        addSwitch (id::lfo2Shape, { "", "", "", "" }, rect (r + 32, y + 185, w - 32, 15))->waves
            = { LfoShape::sine, LfoShape::triangle, LfoShape::square, LfoShape::saw };
        addRow (id::lfo2Rate, "RATE", r, y + 215, w, 34, 20, colour::amber);

        addRule (l, y + 249, 2 * half - 20);
        addCaption ("LFO 1 >", l, y + 254);
        addRow (id::lfoPitch, "PITCH", l, y + 275, w, 34, 17, colour::amber);
        addRow (id::lfoFilter, "FILTER", l, y + 292, w, 34, 17, colour::amber);
        addRow (id::lfoAmp, "AMP", l, y + 309, w, 34, 17, colour::amber);
        addCaption ("FILTER CONTOUR >", r, y + 254);
        addRow (id::envPw, "PULSE W.", r, y + 275, w, 42, 17, colour::amber, true);
    }

    void buildStereoField (float x, float y)
    {
        using namespace mug;
        const float w = 172, l = x + 10, r = x + 199;
        const std::pair<const char*, const char*> switches[] { { id::stLink, "LINK L/R" }, { id::stFreePhase, "FREE PHASE" } };
        for (int i = 0; i < 2; ++i)
        {
            const float sx = l + 85.0f * (float) i;
            place (switches[i].first, std::make_unique<Rocker> (link (switches[i].first), i == 0 ? colour::teal : colour::orange), rect (sx, y + 26, 34, 17));
            captions.push_back ({ switches[i].second, rect (sx + 38, y + 29, 52, 11), colour::cream, 8.0f });
        }
        const std::pair<const char*, const char*> spread[] { { id::stDetune, "DETUNE" }, { id::stFilter, "FILTER" }, { id::stLfoPhase, "LFO PHASE" },
            { id::stLfoRate, "LFO RATE" }, { id::stEnv, "ENV OFFSET" }, { id::stDrift, "DRIFT" }, { id::stPw, "PW L/R" } };
        const std::pair<const char*, const char*> space[] { { id::stPing, "NOTE PING" }, { id::stWidth, "WIDTH" }, { id::dlyTime, "DELAY TIME" },
            { id::dlyFeedback, "FEEDBACK" }, { id::dlyMix, "DELAY MIX" }, { id::revTime, "REVERB TIME" }, { id::revMix, "REVERB MIX" } };
        for (int i = 0; i < 7; ++i)
        {
            const float cy = y + 60 + 23.5f * (float) i;
            addRow (spread[i].first, spread[i].second, l, cy, w, 60, 22, colour::teal, spread[i].first == id::stLfoRate);
            addRow (space[i].first, space[i].second, r, cy, w, 68, 22, colour::teal);
        }
        addDivider (x + 190, y + 28, 190);
        addCaption ("SPACE", r, y + 29, colour::orange);
        captions.push_back ({ "CHORUS", rect (r + 42, y + 29, 44, 11), colour::cream });
        addSwitch (id::chorus, { "Off", "I", "II" }, rect (r + 84, y + 27, w - 84, 15))->accent = colour::teal;
        scope.setBounds (rect (x + 378, y + 28, 98, 190));
        helpButton.setBounds (rect (x + 484 - 28, y + 5, 18, 18));
    }

    void buildTouchAndPlaying (float x, float y)
    {
        using namespace mug;
        const std::pair<const char*, const char*> touch[] { { id::velAmp, "LOUD" }, { id::velFilterEnv, "F.ENV" }, { id::velAttack, "ATK" },
            { id::atFilter, "FILT" }, { id::atVibrato, "VIB" }, { id::atPitch, "PITCH" }, { id::atAmp, "LOUD" },
            { id::atDrive, "DRIVE" }, { id::atSpread, "L/R" }, { id::atPw, "PW" } };
        addCaption ("VELOCITY >", x + 10, y + 26);
        addCaption ("PRESSURE >", x + 118, y + 26);
        for (int i = 0; i < 10; ++i)
        {
            const auto* pid = touch[i].first;
            addSlider (pid, touch[i].second, x + 25 + 33.0f * (float) i + (i > 2 ? 6 : 0), y + 42, 56, 32,
                       pid == id::atFilter || pid == id::atPitch || pid == id::atPw);
        }
        addDivider (x + 110, y + 27, 84);

        const float py = 512;
        wheels.setBounds (rect (x + 10, py + 27, 170, 69));
        addDivider (x + 186, py + 28, 66);
        addSwitch (id::voiceMode, { "Poly", "Mono", "Legato", "Low M." }, rect (x + 194, py + 28, 146, 16))->textSize = 7.5f;
        addRow (id::glide, "GLIDE", x + 194, py + 63, 146, 34, 22, colour::amber);
        addRow (id::bendRange, "BEND", x + 194, py + 84, 146, 34, 22, colour::amber);
    }

    Synced* findControl (const char* pid) const
    {
        for (auto& [id, c] : byId) if (id == pid) return c;
        return nullptr;
    }

    // ---------------------------------------------------------------- painting
    void paintModule (ui::Graphics& g, const Module& m)
    {
        const auto r = m.bounds;
        // (the plate itself is in the panel's metal picture)
        const auto title = rect (r.x, r.y, r.w, (float) titleH);
        g.setColour (m.stereo ? colour::teal : colour::cream);
        g.setFont (uiFont (12.5f, true));
        g.drawText (m.title, title, ui::Justification::Centred);
        const float tw = g.measureText (m.title) + 20, cy = title.y + title.h * 0.5f, cx = title.x + title.w * 0.5f;
        g.setColour ((m.stereo ? colour::teal : colour::cream).withAlpha (0.35f));
        g.drawLine ({ r.x + 10, cy }, { cx - tw * 0.5f, cy }, 1);
        g.drawLine ({ cx + tw * 0.5f, cy }, { r.right() - (m.hasHelp ? 38.0f : 10.0f), cy }, 1);
    }

    void paintPanel (ui::Graphics& g)
    {
        const auto bounds = rect (0, 0, (float) width, (float) height);
        drawMetal (root, g, bounds, 0, 0);   // the steel, the plates, the frame

        const auto header = rect ((float) (cheekW + margin), 0, bounds.w - 2.0f * (cheekW + margin), (float) headerH);
        paintTitle (g, header.x, header.y, 1.0f);

        for (auto& m : modules)
            paintModule (g, m);

        g.setColour (colour::rule);
        for (const auto& line : lines)
            g.fillRect (line);
        for (const auto& c : captions)
        {
            g.setColour (c.colour);
            g.setFont (uiFont (c.size, true));
            g.drawText (c.text, c.area, c.place);
        }
    }

    void paintBubble (ui::Graphics& g)
    {
        if (bubbleText.empty())
            return;
        g.setColour (Color::fromARGB (0xf0101010));
        g.fillRoundedRect (bubbleArea, 4);
        g.setColour (colour::amber);
        g.drawRoundedRect (bubbleArea, 4, 1);
        g.setColour (colour::cream);
        g.setFont (uiFont (11.0f));
        g.drawText (bubbleText, bubbleArea, ui::Justification::Centred);
    }

    // ---------------------------------------------------------------- the timer: displays, indicators, preset box
    // The timer has chosen the reading to show; a redraw in between (a preset chosen) keeps it. Without a timer (the test
    // tool, the pictures) it is the newest.
    void refresh (bool force)
    {
        if (! timer && force) showReading (0.0);
        updateMorphKnobs();
        for (auto& c : controls) c->sync();
        wheels.refresh();
        updateMeters();
        updateWheelIndicators();
        filterEnvView.refresh();
        ampEnvView.refresh();
        voiceMonitor.refresh();
        scope.refresh();
        waveDisplay.refresh();
        newSound = false;
        updatePressureIndicators();
        if (modPanel->isVisible() || force) modPanel->refresh (force);
        if (force || ++ticks % 8 == 0)   // ~4 Hz
        {
            updateStereoBars();
            if (ticks % 64 == 0 && dialogKind == Dialog::none && UserPresetFiles::names() != userPresetNames)   // every ~2 s
                userPresetNames = UserPresetFiles::names();
            updatePresetBar();
            updateSaveButton();
            const int n = modPanel->activeRoutes();
            modButton.setText (n > 0 ? "MOD MATRIX  " + std::to_string (n) : std::string ("MOD MATRIX"));
        }
    }

    // 1.7.0: the mixer's meters. A source: 0 dB = one full wave, -33..+15 dB (a chord adds up); the output: -48..0 dB of full scale.
    void updateMeters()
    {
        auto fraction = [] (float level, float lowest) { return level > 1.0e-5f ? (20.0f * std::log10 (level) - lowest) / 48.0f : 0.0f; };
        for (size_t i = 0; i < 4; ++i) mixerFaders[i]->setMeter (0, fraction (live.meters[i], -33.0f));
        mixerFaders[4]->setMeter (0, fraction (live.meters[4], -48.0f));
        mixerFaders[4]->setMeter (1, fraction (live.meters[5], -48.0f));
    }

    // Every control that a matrix source moves, with how it moves it: visit (parameter, route amount, the voice's own maths:
    // the control's value and source x route -> the value it has now). Used for the mod wheel (1.6.2) and key pressure
    // (0.16.0; since 1.7.0 its matrix routes too, not only the TOUCH ones). Destinations with no control of their own
    // (Pitch, Vib 2, Attack) show only in the matrix.
    using Moved = std::function<double (double, float)>;
    void eachMovedControl (int source, const std::function<void (const char*, float, const Moved&)>& visit)
    {
        using namespace mug;
        auto value = [this] (const char* pid) { return plugin.params.find (pid)->getValue(); };
        const float depth = value (mod::depthId (source));
        auto move = [&] (const char* pid, int destination, const Moved& moved)
        {
            const char* cell = mod::cellId (source, destination);
            const float route = cell != nullptr ? value (cell) * depth : 0.0f;
            if (std::abs (route) >= 0.001f) visit (pid, route, moved);
        };
        const Moved scaled = [] (double b, float g) { return b * std::max (0.0, 1.0 + g); }, added = [] (double b, float g) { return b + g; };
        const Moved faster = [] (double b, float g) { return b * std::exp2 (2.0 * g); };
        move (id::lfoPitch, mod::vib1, added);                       // LFO 1 > PITCH: +1 st
        move (id::cutoff,   mod::cutoff, [] (double b, float g) { return b * std::exp2 (3.0 * g); });
        move (id::emphasis, mod::emph,   [] (double b, float g) { return b + 0.5 * g; });
        move (id::contour,  mod::envAmt, scaled);
        move (id::drive,    mod::drive,  added);
        move (id::volume,   mod::loud,   [] (double b, float g) { return 1.0 + g > 1.0e-4 ? b + 20.0 * std::log10 (1.0 + g) : -1.0e9; });
        move (id::lfoRate,  mod::lfo1Rate, faster);
        move (id::lfo2Rate, mod::lfo2Rate, faster);
        for (const char* pid : { id::lfoPitch, id::lfoFilter, id::lfoAmp })
            if (value (pid) > 0.0f) move (pid, mod::lfo1Amt, scaled);
        if (value (id::stLink) <= 0.5f)
        {
            move (id::stDetune, mod::lr, [] (double b, float g) { return b + 30.0 * g; });
            move (id::stFilter, mod::lr, [] (double b, float g) { return b + 12.0 * g; });
        }
        move (id::mixOsc1, mod::oscMix, [] (double b, float g) { return b * std::clamp (1.0 + g, 0.0, 2.0); });
        move (id::mixOsc2, mod::oscMix, [] (double b, float g) { return b * std::clamp (1.0 - g, 0.0, 2.0); });
        const char* waveIds[]   { id::osc1Wave, id::osc2Wave, id::osc3Wave };
        const char* pwIds[]     { id::osc1Pw, id::osc2Pw, id::osc3Pw };
        const char* morphIds[]  { id::osc1Morph, id::osc2Morph, id::osc3Morph };
        const char* spreadIds[] { id::osc1Spread, id::osc2Spread, id::osc3Spread };
        for (int i = 0; i < 3; ++i)
        {
            if (std::lround (value (waveIds[i])) == (int) Wave::pulse) move (pwIds[i], mod::pw, [] (double b, float g) { return b + 40.0 * g; });
            else move (morphIds[i], mod::morph, added);
            if (value (spreadIds[i]) > 0.0f) move (spreadIds[i], mod::spread, scaled);
        }
    }
    Movable* movable (const char* pid) const { return dynamic_cast<Movable*> (findControl (pid)); }
    static float movedTo (Movable& c, const Moved& moved, float amount)   // 0..1
    {
        auto& p = c.link.param;
        return p.toNormalized ((float) std::clamp (moved (p.getValue(), amount), (double) p.minValue(), (double) p.maxValue()));
    }

    void updateWheelIndicators()
    {
        const float wheel = wheels.mod;
        std::map<Movable*, float> targets;   // control -> its value with the wheel
        if (wheel > 0.001f)
            eachMovedControl (mug::mod::wheel, [&] (const char* pid, float route, const Moved& moved)
            {
                if (auto* c = movable (pid)) targets[c] = movedTo (*c, moved, wheel * route);
            });
        for (auto& control : controls)
            if (auto* c = dynamic_cast<Movable*> (control.get()))
            {
                const auto it = targets.find (c);
                const float to = it != targets.end() ? it->second : -1.0f, level = to >= 0.0f ? wheel : 0.0f;
                if (to != c->wheelTo || std::abs (level - c->wheelLevel) > 0.01f) { c->wheelTo = to; c->wheelLevel = level; c->marksChanged(); }
            }
    }
    float wheelTargetOf (const std::string& pid)   // test tool
    {
        auto* c = movable (pid.c_str());
        return c != nullptr ? c->wheelTo : -2.0f;
    }

    // PW on a Pulse, MORPH on Triangle / Saw / Square (1.4.11). FAN is lit while it has copies to spread.
    void updateMorphKnobs()
    {
        const char* waveIds[]  { mug::id::osc1Wave, mug::id::osc2Wave, mug::id::osc3Wave };
        const char* stackIds[] { mug::id::osc1Stack, mug::id::osc2Stack, mug::id::osc3Stack };
        for (int i = 0; i < 3; ++i)
        {
            if (pwKnobs[(size_t) i] == nullptr) continue;
            const bool pulse = std::lround (plugin.params.find (waveIds[i])->getValue()) == (int) mug::Wave::pulse;
            if (pwKnobs[(size_t) i]->isVisible() != pulse || morphKnobs[(size_t) i]->isVisible() == pulse)
            {
                pwKnobs[(size_t) i]->setVisible (pulse);
                morphKnobs[(size_t) i]->setVisible (! pulse);
            }
            fanBars[(size_t) i]->setActive (! pulse && plugin.params.find (stackIds[i])->getValue() > 0.5f);
        }
    }

    void updateStereoBars()
    {
        auto value = [this] (const char* pid) { return plugin.params.find (pid)->getValue(); };
        const bool linked = value (mug::id::stLink) > 0.5f;
        const char* stackIds[]  { mug::id::osc1Stack, mug::id::osc2Stack, mug::id::osc3Stack };
        const char* spreadIds[] { mug::id::osc1Spread, mug::id::osc2Spread, mug::id::osc3Spread };
        for (int i = 0; i < 3; ++i)
            stereoBars[(size_t) i]->setActive (! linked && value (stackIds[i]) > 0.5f && value (spreadIds[i]) > 0.0f);
    }

    // Key pressure: a dot per pressed key on every control it moves; the TOUCH > PRESSURE sliders in use glow.
    void updatePressureIndicators()
    {
        using namespace mug;
        std::vector<float> keys;
        for (const auto& voice : live.voices)
            if (voice.state == 1 && voice.pressure > 0.01f) keys.push_back (voice.pressure);
        float strongest = 0.0f;
        for (float k : keys) strongest = std::max (strongest, k);

        std::map<Movable*, std::vector<float>> marks;   // control -> its value for each pressed key
        if (! keys.empty())
        {
            eachMovedControl (mod::press, [&] (const char* pid, float route, const Moved& moved)
            {
                auto* c = movable (pid);
                if (c == nullptr) return;
                auto& dots = marks[c];
                dots.clear();
                for (float pressure : keys) dots.push_back (movedTo (*c, moved, pressure * route));
            });
            for (const char* pid : { id::atFilter, id::atVibrato, id::atPitch, id::atAmp, id::atDrive, id::atSpread, id::atPw })
            {
                const bool unheard = pid == id::atSpread && plugin.params.find (id::stLink)->getValue() > 0.5f;
                if (std::abs (plugin.params.find (pid)->getValue()) > 0.001f && ! unheard) marks[movable (pid)];   // glows, no dots
            }
        }
        for (auto& control : controls)
            if (auto* c = dynamic_cast<Movable*> (control.get()))
            {
                const auto it = marks.find (c);
                const auto dots = it != marks.end() ? it->second : std::vector<float>();
                const float halo = it != marks.end() ? strongest : 0.0f;
                if (dots != c->dots || std::abs (halo - c->halo) > 0.01f || (halo == 0.0f) != (c->halo == 0.0f)) { c->dots = dots; c->halo = halo; c->marksChanged(); }
            }
    }
    int pressureDotsOn (const std::string& pid) const { auto* c = movable (pid.c_str()); return c != nullptr ? (int) c->dots.size() : -1; }   // test tool

    // ---------------------------------------------------------------- presets
    int wantedItemId() const
    {
        const auto& user = plugin.currentUserPreset();
        for (size_t i = 0; i < userPresetNames.size(); ++i)
            if (userPresetNames[i] == user) return userIdBase + (int) i;
        return plugin.currentProgram() + 1;
    }

    std::string presetName() const
    {
        const int id = wantedItemId();
        if (id >= userIdBase) return userPresetNames[(size_t) (id - userIdBase)];
        const auto& presets = factoryPresets();
        return id >= 1 && id <= (int) presets.size() ? presets[(size_t) id - 1].name : std::string();
    }

    std::vector<MenuEntry> menuEntries() const
    {
        std::vector<MenuEntry> out;
        const auto& presets = factoryPresets();
        const int selected = wantedItemId();
        for (const auto& category : presetCategories())
        {
            MenuEntry e { category };
            for (int i : presetMenuOrder (category))
            {
                const bool t = i + 1 == selected;
                e.items.push_back ({ presets[(size_t) i].name, t });
                e.ticked |= t;
            }
            if (! e.items.empty()) out.push_back (std::move (e));
        }
        MenuEntry user { "User" };
        for (size_t i = 0; i < userPresetNames.size(); ++i)
        {
            const bool t = userIdBase + (int) i == selected;
            user.items.push_back ({ userPresetNames[i], t });
            user.ticked |= t;
        }
        out.push_back (std::move (user));
        return out;
    }

    // ---------------------------------------------------------------- the preset browser (1.4.14)
    static std::string upper (std::string s) { for (auto& c : s) c = (char) std::toupper ((unsigned char) c); return s; }
    static const char* trashName()
    {
#if defined (_WIN32)
        return "Recycle Bin";
#else
        return "Trash";
#endif
    }

    // Built once: the factory presets in the menu's order, each with its ROLE (category) and CHARACTER; a row's dim
    // line names its place in the other grouping.
    void buildPresetLibrary()
    {
        const auto& presets = factoryPresets();
        const auto roles = presetCategories();
        const auto characters = presetCharacters();
        presetviews::Axis role { "ROLE", {} }, character { "CHARACTER", {} };
        for (int r = 0; r < (int) roles.size(); ++r) role.tabs.push_back ({ upper (roles[(size_t) r]), presetviews::Tab::Kind::category, r });
        for (int c = 0; c < (int) characters.size(); ++c) character.tabs.push_back ({ upper (characters[(size_t) c]), presetviews::Tab::Kind::category, c });
        presetLib.axes = { role, character };
        presetLib.factory.clear();
        for (const auto& p : presets)
        {
            presetviews::Entry e;
            e.title = p.name;
            const auto rIt = std::find (roles.begin(), roles.end(), std::string (p.category));
            const auto ch = presetCharacter (p.name);
            const auto cIt = std::find (characters.begin(), characters.end(), ch);
            e.category = { (int) (rIt - roles.begin()), cIt == characters.end() ? -1 : (int) (cIt - characters.begin()) };
            e.lineIn = { ch.empty() ? std::string() : ch + " character", std::string (p.category) };
            presetLib.factory.push_back (std::move (e));
        }
        presetLib.order.clear();
        for (const auto& category : roles)
            for (int i : presetMenuOrder (category)) presetLib.order.push_back (i);
        presetLib.userHeading = "USER PRESETS";
        presetLib.noUserText = "None yet: SAVE AS keeps the settings you have now.";
        syncPresetLibrary();
    }

    // What is loaded now, and the user's presets, into the library (cheap; the timer and every choice call it).
    void syncPresetLibrary()
    {
        presetLib.user = userPresetNames;
        presetLib.currentUser = -1;
        const auto& user = plugin.currentUserPreset();
        for (size_t i = 0; i < userPresetNames.size(); ++i)
            if (userPresetNames[i] == user) presetLib.currentUser = (int) i;
        presetLib.currentFactory = presetLib.currentUser >= 0 ? -1 : plugin.currentProgram();
    }

    void updatePresetBar()
    {
        syncPresetLibrary();
        std::string category;
        if (presetLib.currentUser >= 0) category = "USER";
        else if (const int c = presetLib.categoryOf (presetLib.currentFactory, plugin.browserAxis); c >= 0)
            category = presetLib.axes[(size_t) plugin.browserAxis].tabs[(size_t) c].label;
        presetBar.setPreset (category, presetName(), plugin.isModifiedSincePresetLoad(), browser != nullptr && browser->isVisible());
    }

    void openBrowser()
    {
        userPresetNames = UserPresetFiles::names();
        syncPresetLibrary();
        helpOverlay.setVisible (false); aboutOverlay.setVisible (false); modPanel->setVisible (false);
        browser->axis = std::clamp (plugin.browserAxis, 0, 1);
        browser->openOnCurrent();
        browser->setVisible (true);
        browser->toFront();
        updatePresetBar();
    }
    void closeBrowser()
    {
        if (browser != nullptr && browser->isVisible()) browser->setVisible (false);
        updatePresetBar();
    }

    // < >: the next / previous factory preset in the browser's order (a User preset steps from the first).
    void stepPreset (int direction)
    {
        const auto order = presetLib.listOrder();
        const int n = (int) order.size();
        if (n == 0) return;
        int at = -1;
        for (int k = 0; k < n; ++k) if (order[(size_t) k] == presetLib.currentFactory) at = k;
        const int next = at < 0 ? (direction > 0 ? 0 : n - 1) : (at + direction + n) % n;
        chooseImpl (order[(size_t) next] + 1);
        if (browser->isVisible()) browser->openOnCurrent();
    }

    void deleteUserPreset (const std::string& name)
    {
        UserPresetFiles::remove (name);
        plugin.forgetUserPreset (name);
        userPresetNames = UserPresetFiles::names();
        syncPresetLibrary();
        if (browser->isVisible()) browser->rebuild();
        refresh (true);
    }

    // Always loads, even the preset already chosen (choosing it again undoes your changes).
    void chooseImpl (int id)
    {
        if (id >= userIdBase && id - userIdBase < (int) userPresetNames.size())
        {
            if (! plugin.loadUserPreset (userPresetNames[(size_t) (id - userIdBase)]))
                userPresetNames = UserPresetFiles::names();   // its file is gone
        }
        else if (id >= 1 && id <= plugin.numPrograms())
        {
            plugin.setCurrentProgram (id - 1);
            plugin.notifyHostParameterValuesChanged();
        }
        syncPresetLibrary();
        if (browser != nullptr && browser->isVisible()) browser->repaint();
        refresh (true);
    }

    void updateSaveButton()
    {
        saveButton.setText (plugin.currentUserPreset().empty() ? "SAVE AS" : "SAVE");
        saveButton.setEnabled (dialogKind == Dialog::none && plugin.isModifiedSincePresetLoad());
    }

    void showMatrix (bool shown)
    {
        if (shown) { modPanel->refresh (true); modPanel->setVisible (true); modPanel->toFront(); modPanel->grabKeyboardFocus(); }
        else modPanel->setVisible (false);
    }

    // ---------------------------------------------------------------- SAVE / SAVE AS
    void openDialogLayer (Dialog kind, std::string title, std::string message, std::vector<std::pair<std::string, int>> buttons,
                          std::optional<std::string> field, std::function<void (int, const std::string&)> done)
    {
        dialogKind = kind;
        updateSaveButton();
        dialog.open (std::move (title), std::move (message), std::move (buttons), std::move (field),
                     [this, done] (int r, const std::string& text)
                     {
                         dialogKind = Dialog::none;
                         done (r, text);
                         updateSaveButton();
                     });
    }

    void savePressedImpl()
    {
        const auto user = plugin.currentUserPreset();
        if (! user.empty())
        {
            openDialogLayer (Dialog::overwrite, "Save preset", "Overwrite the User preset \"" + user + "\" with the current settings?",
                             { { "Overwrite", 1 }, { "Save As New...", 2 }, { "Cancel", 0 } }, std::nullopt,
                             [this] (int r, const std::string&) { overwriteChosenImpl (r); });
            return;
        }
        nameChosenImpl (-1, factoryPresets()[(size_t) plugin.currentProgram()].name);   // -1 = ask
    }

    void overwriteChosenImpl (int result)
    {
        const auto user = plugin.currentUserPreset();
        if (result == 1) saveAsNamed (user);
        else if (result == 2) nameChosenImpl (-1, user + " 2");
    }

    // result -1: open the name dialog with this suggestion; 1: the user chose this name; 0: cancel.
    void nameChosenImpl (int result, const std::string& name)
    {
        if (result == -1)
        {
            openDialogLayer (Dialog::name, "Save As User preset", "A name for the new preset (it goes into the User category):",
                             { { "Save", 1 }, { "Cancel", 0 } }, name,
                             [this] (int r, const std::string& text) { nameChosenImpl (r, text); });
            return;
        }
        const auto trimmed = UserPresetFiles::trimmed (name);
        if (result != 1 || trimmed.empty())
            return;
        if (UserPresetFiles::exists (trimmed))
        {
            openDialogLayer (Dialog::replace, "Save As User preset", "A User preset called \"" + trimmed + "\" already exists. Replace it?",
                             { { "Replace", 1 }, { "Cancel", 0 } }, std::nullopt,
                             [this, trimmed] (int r, const std::string&) { if (r == 1) saveAsNamed (trimmed); });
            return;
        }
        saveAsNamed (trimmed);
    }

    void saveAsNamed (const std::string& name)
    {
        if (! plugin.saveUserPreset (name))
        {
            openDialogLayer (Dialog::error, "Save preset", "Could not write the preset file:\n" + UserPresetFiles::utf8 (UserPresetFiles::fileFor (name)),
                             { { "OK", 0 } }, std::nullopt, [] (int, const std::string&) {});
            return;
        }
        userPresetNames = UserPresetFiles::names();
        refresh (true);
    }

    bool showsParameter (const std::string& pid) const
    {
        if (modPanel->hasParameter (pid)) return true;
        for (auto& [id, c] : byId) if (id == pid && c->isVisible()) return true;
        for (size_t i = 0; i < 3; ++i)   // PW and MORPH share a cell: the waveform shows one, the other is a click away
            if (pwKnobs[i] != nullptr && (pwKnobs[i]->link.param.id() == pid || morphKnobs[i]->link.param.id() == pid))
                return true;
        return false;
    }
};

// ================================================================================================================
MugEditorMS::MugEditorMS (MugSynthMS& p) : plugin (p) {}
MugEditorMS::~MugEditorMS() = default;

MugEditorMS::Page& MugEditorMS::ensurePage() const
{
    auto& self = const_cast<MugEditorMS&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds (rect (0, 0, (float) self.page->width, (float) self.page->height));
        self.page->resized();
    }
    return *self.page;
}

eacp::Graphics::View& MugEditorMS::view() { return ensurePage(); }
MakeASound::EditorSize MugEditorMS::initialSize() const { return { ensurePage().width, ensurePage().height }; }
void MugEditorMS::onAttached() { ensurePage().refresh (true); ensurePage().startTimer(); }
void MugEditorMS::onRemoved() { if (page != nullptr) page->stopTimer(); }

void MugEditorMS::tick() { ensurePage().refresh (true); }
void MugEditorMS::tickHeardLater (int ticks) 
{
    auto& p = ensurePage();
    constexpr auto tick = std::chrono::milliseconds (33);   // a timer's time, kept by hand: always even
    p.handTime = (p.handTime == Page::Time {} ? std::chrono::steady_clock::now() : p.handTime) + tick;
    p.showReading (0.033 * ticks, p.handTime);
    p.refresh (false);
}
long MugEditorMS::waveSamplesShown() const { return ensurePage().waveDisplay.taken; }
bool MugEditorMS::showsParameter (const std::string& pid) const { return ensurePage().showsParameter (pid); }
int MugEditorMS::panelMetalWidth() const { return panelMetal().isValid() ? panelMetal().width() : 0; }
int MugEditorMS::panelMetalHeight() const { return panelMetal().isValid() ? panelMetal().height() : 0; }
void MugEditorMS::clickBendOctave() { ensurePage().modPanel->bendOctave->click(); }
float MugEditorMS::bendModeMargin() const { return ensurePage().modPanel->bendMode->minMargin; }
bool MugEditorMS::morphKnobShown (int i) const { return ensurePage().morphKnobs[(size_t) i]->isVisible(); }
float MugEditorMS::wheelTargetOf (const std::string& pid) const { return ensurePage().wheelTargetOf (pid); }
int MugEditorMS::pressureDotsOn (const std::string& pid) const { return ensurePage().pressureDotsOn (pid); }
std::array<int, 6> MugEditorMS::mixerMeters() const
{
    const auto& f = ensurePage().mixerFaders;
    return { f[0]->litSegments[0], f[1]->litSegments[0], f[2]->litSegments[0], f[3]->litSegments[0], f[4]->litSegments[0], f[4]->litSegments[1] };
}
int MugEditorMS::waveDisplayPoints() const { return ensurePage().waveDisplay.points; }
float MugEditorMS::waveDisplayHeight() const { return ensurePage().waveDisplay.drawnHeight; }
void MugEditorMS::showHelp (bool shown)
{
    auto& p = ensurePage();
    if (shown) p.helpButton.onClick();
    else p.helpOverlay.setVisible (false);
}
void MugEditorMS::showModMatrix (bool shown) { auto& p = ensurePage(); p.helpOverlay.setVisible (false); p.showMatrix (shown); }
bool MugEditorMS::isHelpShown() const { return ensurePage().helpOverlay.isVisible(); }
void MugEditorMS::showAbout (bool shown)
{
    auto& p = ensurePage();
    if (shown) p.aboutButton.onClick();
    else p.aboutOverlay.setVisible (false);
}
void MugEditorMS::onLink (std::function<void (const std::string&)> open) { ensurePage().aboutOverlay.openLink = std::move (open); }
std::vector<std::array<float, 2>> MugEditorMS::aboutCentres() const
{
    auto& p = ensurePage();
    std::vector<std::array<float, 2>> centres;
    for (const auto& r : { p.titleMark.getBounds(), p.aboutOverlay.nameArea, p.aboutOverlay.appsButton })
        centres.push_back ({ r.x + r.w * 0.5f, r.y + r.h * 0.5f });
    return centres;
}
bool MugEditorMS::isAboutShown() const { return ensurePage().aboutOverlay.isVisible(); }
int MugEditorMS::shapeBuildCount() { return shapeBuilds; }
bool MugEditorMS::isModMatrixShown() const { return ensurePage().modPanel->isVisible(); }
bool MugEditorMS::openPresetMenu() { auto& p = ensurePage(); p.openBrowser(); return p.browser->isVisible(); }
bool MugEditorMS::isPresetMenuOpen() const { return ensurePage().browser->isVisible(); }
void MugEditorMS::closePresetMenu() { ensurePage().closeBrowser(); }
void MugEditorMS::choose (int itemId) { auto& p = ensurePage(); p.closeBrowser(); p.chooseImpl (itemId); }
std::string MugEditorMS::presetBoxText() const { auto& p = ensurePage(); p.updatePresetBar(); return p.presetBar.title; }
std::string MugEditorMS::presetBarCategory() const { auto& p = ensurePage(); p.updatePresetBar(); return p.presetBar.category; }
void MugEditorMS::setBrowserAxis (int axis) { auto& p = ensurePage(); if (! p.browser->isVisible()) p.openBrowser(); p.browser->setAxis (axis); }
int MugEditorMS::browserAxis() const { return ensurePage().browser->axis; }
int MugEditorMS::browserTab() const { return ensurePage().browser->tab; }
std::string MugEditorMS::browserTabLabel (int axis, int tab) const
{
    const auto& axes = ensurePage().presetLib.axes;
    return axis >= 0 && axis < (int) axes.size() && tab >= 0 && tab < (int) axes[(size_t) axis].tabs.size() ? axes[(size_t) axis].tabs[(size_t) tab].label : std::string();
}
int MugEditorMS::browserMarkedTab (int axis) const { return ensurePage().browser->markedTab (axis); }
std::vector<int> MugEditorMS::browserRows() const
{
    const auto& b = *ensurePage().browser;
    std::vector<int> out;
    for (int i = 0; i < b.rowCount(); ++i) out.push_back (b.rowFactory (i));
    return out;
}
void MugEditorMS::browserClickRow (int row) { ensurePage().browser->clickRow (row); }
void MugEditorMS::stepPreset (int direction) { ensurePage().stepPreset (direction); }
void MugEditorMS::deleteUserPreset (const std::string& name) { ensurePage().deleteUserPreset (name); }
std::vector<MugEditorMS::MenuEntry> MugEditorMS::presetMenu() const { return ensurePage().menuEntries(); }
std::string MugEditorMS::saveButtonText() const { return ensurePage().saveButton.text; }
bool MugEditorMS::isSaveEnabled() const { return ensurePage().saveButton.enabled; }
void MugEditorMS::savePressed() { ensurePage().savePressedImpl(); }
MugEditorMS::Dialog MugEditorMS::openDialog() const { return ensurePage().dialogKind; }
std::string MugEditorMS::dialogNameText() const { return ensurePage().dialog.fieldText(); }
void MugEditorMS::overwriteChosen (int result) { auto& p = ensurePage(); p.dialog.finish (-99); p.overwriteChosenImpl (result); }
void MugEditorMS::nameChosen (int result, const std::string& name) { auto& p = ensurePage(); p.dialog.finish (-99); p.nameChosenImpl (result, name); }
void MugEditorMS::replaceChosen (int result, const std::string& name)
{
    auto& p = ensurePage();
    p.dialog.finish (-99);
    if (result == 1) p.saveAsNamed (UserPresetFiles::trimmed (name));
}

std::vector<unsigned char> MugEditorMS::snapshotPNG (float scale)
{
    auto& p = ensurePage();
    const auto image = p.renderToImage (scale);
    if (! image.isValid())
        return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}

} // namespace mug::ms

namespace mug::ms
{
std::vector<std::pair<int, int>> MugEditorMS::voiceMonitorColumns() const
{
    std::vector<std::pair<int, int>> r;
    for (const auto& c : ensurePage().voiceMonitor.columns())
        r.push_back ({ c.note, c.state });
    return r;
}
} // namespace mug::ms
