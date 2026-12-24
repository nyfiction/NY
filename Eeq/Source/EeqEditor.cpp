#include "EeqEditor.h"
#include "EeqPlugin.h"
#include "PanelPicture.h"   // Assets/panel-background.jpg, built in (CMake: eeq_embed_file)

#include <CreditsCard/CreditsCard.h>
#include <CreditsCard/Testing.h>
#include <EffectsCore/EffectsCore.h>
#include <GuideButton/GuideButton.h>
#include <HostKeys/HostKeys.h>
#include <MeterViews/EqGraph.h>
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

namespace eeq
{
namespace ui = eacp::UI;
namespace mv = meterviews;
using ui::Color;
using ui::Point;
using ui::Rect;

namespace
{
// ------------------------------------------------------------------------------------------------ look
// Ox's hardware look (0.13.0), its neutrals moved a little towards blue (the owner, 2026-12-16: "only slight"); the
// lit keys stay amber (they differ from the rest in lightness too: the owner's colour vision)
constexpr float kW = 52, kH = 84;                      // a knob's cell
constexpr float titleH = 24, pad = 8, gap = 8, cheekW = 22, margin = 10, headerH = 48;
constexpr float startAngle = 3.7699112f, endAngle = 8.7964594f;   // 7 to 5 o'clock
constexpr float twoPi = 6.28318531f;
constexpr float bandW = 104;                           // a band's column
constexpr float filtersW = 2 * kW + 2 * pad, learnW = 168 + kW, mainW = 2 * kW + 2 * pad;   // (0.8.0: LEARN a knob wider, for POPS; the graph that much narrower)
// (0.7.0, the owner: 12 bands, the BANDS row scrolling sideways) eight columns show at a time, a scrollbar under them
constexpr int bandsShown = 8;
constexpr float bandColH = 266, scrollH = 10;          // a column's height; the scrollbar's strip under them
constexpr float bandsW = bandsShown * bandW + 2 * pad;
constexpr float innerW = bandsW + gap + mainW;
constexpr float panelW = innerW + 2 * (cheekW + margin);
constexpr float topRow = headerH + 4, topH = 258, bottomRow = topRow + topH + gap, bottomH = 312;
constexpr float panelH = bottomRow + bottomH + margin;

namespace colour
{
    const Color panel = Color::fromARGB (0xff212226);
    const Color plate = Color::fromARGB (0xff2f3236);   // the metal plates' colour, for what is dimmed on them
    const Color stripInk = Color::fromARGB (0xff22252a);
    const Color amberLight = Color::fromARGB (0xfff8c36c), amberDark = Color::fromARGB (0xffcf7f22);
    const Color beigeTop = Color::fromARGB (0xffdfe0dc), beigeBottom = Color::fromARGB (0xffa3a5a2);
    const Color inkTop = Color::fromARGB (0xff2a2c30), inkBottom = Color::fromARGB (0xff111214);
    const Color cream = Color::fromARGB (0xffe8e6dc);
    const Color dimCream = Color::fromARGB (0xff989a98);
    const Color amber = Color::fromARGB (0xfff2a33a);
}

// what Learn found, by colour (and by lightness: dark red boom .. near-white whistle); index = the Kind parameter
const std::array<Color, 8> kindColours { Color::fromARGB (0xffb9b6aa),   // - (set by hand)
                                         Color::fromARGB (0xffc2452e),   // Boom
                                         Color::fromARGB (0xffd9823a),   // Mud
                                         Color::fromARGB (0xfff2b53a),   // Boxy
                                         Color::fromARGB (0xfff3e08a),   // Honk
                                         Color::fromARGB (0xff57c8d8),   // Harsh
                                         Color::fromARGB (0xffcfe9ff),   // Whistle
                                         Color::fromARGB (0xff9a8cf6) }; // Ring

mv::Theme eeqTheme()
{
    mv::Theme t;
    // Ox's olive glass, a little cooler
    t.background = Color::fromARGB (0xff1a1c19);
    t.frame = Color::fromARGB (0xff4f5250);
    t.grid = Color::fromARGB (0xff2f332f);
    t.gridStrong = Color::fromARGB (0xff474b40);
    t.label = Color::fromARGB (0xff9fa29a);
    t.curve = Color::fromARGB (0xfff2a33a);
    t.spectrumBefore = Color::fromARGB (0x38c8b48a);
    t.spectrumAfter = Color::fromARGB (0xb0e6dcc0);
    t.bands.assign (kindColours.begin(), kindColours.end());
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
// the panel's background, decoded once for every Eeq (invalid: the plain panel colour stays)
const eacp::Graphics::Image& panelPicture()
{
    static const auto picture = eacp::Graphics::Image::decode (PanelPicture, PanelPictureSize);
    return picture;
}
Color mixed (Color a, Color b, float amountOfB) { return { a.r + (b.r - a.r) * amountOfB, a.g + (b.g - a.g) * amountOfB, a.b + (b.b - a.b) * amountOfB }; }
Rect centred (Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }
Point onCircle (Point c, float angle, float radius) { return { c.x + std::sin (angle) * radius, c.y - std::cos (angle) * radius }; }
void fillCircle (ui::Graphics& g, const Rect& r) { g.fillRoundedRect (r, std::min (r.w, r.h) * 0.5f); }
// (0.9.2) on / off told apart by shape, not by dimming (the owner: a control at off keeps its normal look):
// a filled dot when on, an empty ring when off, at the left of a pill
void onOffMark (ui::Graphics& g, const Rect& pill, bool on, Color ink)
{
    const Rect dot { pill.x + 6, pill.y + pill.h * 0.5f - 3.5f, 7, 7 };
    g.setColour (ink);
    if (on) fillCircle (g, dot);
    else g.drawRoundedRect ({ dot.x + 0.6f, dot.y + 0.6f, dot.w - 1.2f, dot.h - 1.2f }, dot.w * 0.5f, 1.2f);
}
float toDb (double gain) { return gain > 1.0e-6 ? 20.0f * (float) std::log10 (gain) : -120.0f; }

// ------------------------------------------------------------------------------------------------ parameter link
// One parameter as a control sees it: its value, and edits with the host's gestures (automation records them)
struct Link
{
    EeqPlugin* plugin = nullptr;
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
};

// ------------------------------------------------------------------------------------------------ knob (Ox's)
class Knob final : public Synced
{
public:
    Knob (Link l, std::string labelText) : link (l), label (std::move (labelText)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string label;
    // (0.8.0) a knob whose setting does nothing now (POPS outside Voice): drawn dim, this text for its value
    std::function<bool()> idle;
    std::string idleText;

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
        const Point c { w * 0.5f, 28.0f };
        const float radius = 15.0f;
        const int steps = link.steps();
        g.setColour (colour::cream.withAlpha (shownIdle ? 0.28f : 0.7f));
        const int ticks = steps > 0 && steps < 12 ? steps + 1 : 11;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / (float) (ticks - 1);
            g.drawLine (onCircle (c, a, radius + 2.0f), onCircle (c, a, radius + 5.0f), 1.0f);
        }
        const Rect knob = centred (c, radius * 2, radius * 2);
        g.setColour (Color::black (0.6f));
        fillCircle (g, { knob.x - 1, knob.y + 1, knob.w + 2, knob.h + 2 });
        g.setGradient (ui::Gradient::linear ({ knob.x, knob.y }, Color::fromARGB (0xff383a3e), { knob.right(), knob.bottom() }, Color::fromARGB (0xff060708)));
        fillCircle (g, knob);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff474a4e));
        for (int i = 0; i < 24; ++i)
        {
            const float a = twoPi * (float) i / 24.0f;
            g.drawLine (onCircle (c, a, radius * 0.86f), onCircle (c, a, radius * 0.99f), 0.8f);
        }
        const Rect cap = centred (c, radius * 1.28f, radius * 1.28f);
        g.setGradient (ui::Gradient::linear ({ cap.x, cap.y }, Color::fromARGB (0xffe4e6e8), { cap.right(), cap.bottom() }, Color::fromARGB (0xff7b7e82)));
        fillCircle (g, cap);
        g.clearGradient();
        g.setColour (Color::fromARGB (0xff28292c));
        g.drawRoundedRect (cap, cap.w * 0.5f, 0.8f);
        const float angle = startAngle + pos * (endAngle - startAngle);
        g.setColour (Color::white());
        g.drawLine (onCircle (c, angle, radius * 0.62f), onCircle (c, angle, radius * 0.97f), 2.2f);
        if (shownIdle)   // (dimmed: the plate's colour over it, half through; the knob only: wider, it shows on the metal)
        {
            g.setColour (colour::plate.withAlpha (0.6f));
            fillCircle (g, { knob.x - 1, knob.y, knob.w + 2, knob.h + 2 });
        }
        g.setColour (shownIdle ? colour::dimCream : colour::cream);
        g.setFont (uiFont (8.5f, true));
        g.drawText (label, { -4, 50, w + 8, 12 }, ui::Justification::Centred);
        g.setColour (dragging ? colour::cream : shownIdle ? colour::dimCream : colour::amber);
        g.setFont (uiFont (8.5f));
        g.drawText (shownIdle ? idleText : link.text(), { -6, 64, w + 12, 14 }, ui::Justification::Centred);
    }
    void mouseDown (const ui::MouseEvent& e) override { dragStart = link.norm(); downPos = e.position; dragging = true; link.begin(); repaint(); }
    void mouseDrag (const ui::MouseEvent& e) override
    {
        if (! dragging) return;
        const float span = e.modifiers.shift ? 800.0f : 200.0f;
        const float moved = (e.position.x - downPos.x) - (e.position.y - downPos.y);
        float v = dragStart + moved / span;
        if (const int s = link.steps(); s > 0 && s < 12) v = std::round (v * (float) s) / (float) s;
        link.set (v);
        sync();
    }
    void mouseUp (const ui::MouseEvent&) override { if (! dragging) return; dragging = false; link.end(); repaint(); }
    void mouseDoubleClick (const ui::MouseEvent&) override { link.setOnce (link.defaultNorm()); sync(); }
    bool mouseWheelMove (const ui::MouseEvent& e) override
    {
        const int s = link.steps();
        const float step = s > 0 && s < 100 ? 1.0f / (float) s : 0.01f;
        link.setOnce (link.norm() + (e.wheelDelta.y > 0 ? step : -step));
        sync();
        return true;
    }
private:
    float shown = -1.0f, dragStart = 0.0f;
    Point downPos;
    bool dragging = false, shownIdle = false;
};

// ------------------------------------------------------------------------------------------------ switch (Ox's)
// A pill showing the value; a click steps to the next (an On / Off switch lit when on)
class Toggle final : public Synced
{
public:
    Toggle (Link l, std::string captionText) : link (l), caption (std::move (captionText)) { setInterceptsMouseClicks (true); }
    Link link;
    std::string caption, onText, offText;
    std::function<bool()> lit;          // lit when this says so (else: a switch that is on)
    std::function<void()> onClick;      // instead of stepping the value

    void sync() override
    {
        const float v = link.plain();
        const bool l = isLit();
        if (v != shown || l != wasLit) { shown = v; wasLit = l; repaint(); }
    }
    bool isSwitch() const { return link.steps() == 1 && ! onText.empty(); }
    bool isLit() const { return lit ? lit() : isSwitch() && link.plain() >= 0.5f; }
    void paint (ui::Graphics& g) override
    {
        shown = link.plain();
        wasLit = isLit();
        const auto b = getLocalBounds();
        float top = 0;
        if (! caption.empty())
        {
            g.setColour (colour::cream);
            g.setFont (uiFont (8.5f, true));
            g.drawText (caption, { -4, 0, b.w + 8, 12 }, ui::Justification::Centred);
            top = 12;
        }
        const Rect pill { 1, top, b.w - 2, std::min (20.0f, b.h - top) };
        // (0.9.2) a switch that is off is a light pill like the others (was dark, grey writing: it read as
        // disabled); on is amber; both carry the on / off mark
        if (wasLit) fillAmber (g, pill, 4); else fillBeige (g, pill, 4);
        if (isSwitch()) onOffMark (g, pill, wasLit, wasLit ? Color::black() : colour::stripInk);
        g.setColour (wasLit ? Color::black() : colour::stripInk);
        std::string text = isSwitch() ? (shown < 0.5f && ! offText.empty() ? offText : onText) : (onText.empty() ? link.text() : onText);
        g.setFont (uiFont (9.0f, true));
        // a switch's writing is centred in what the mark leaves free
        const Rect room = isSwitch() ? Rect { pill.x + 13, pill.y, pill.w - 15, pill.h } : pill;
        if (g.measureText (text) > room.w - 6)
            if (const auto cut = text.find (" ("); cut != std::string::npos) text = text.substr (0, cut);
        if (g.measureText (text) > room.w - 6) g.setFont (uiFont (8.0f, true));
        g.drawText (text, room, ui::Justification::Centred);
    }
    void mouseUp (const ui::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.position)) return;
        if (onClick) { onClick(); return; }
        const int s = std::max (1, link.steps());
        link.setOnce (std::fmod (std::round (link.norm() * (float) s) + 1.0f, (float) s + 1.0f) / (float) s);
        sync();
    }
private:
    float shown = -1.0f;
    bool wasLit = false;
};

// A plain button (LEARN)
class Button final : public ui::Component
{
public:
    Button() { setInterceptsMouseClicks (true); }
    std::function<std::string()> text;
    std::function<bool()> lit;
    std::function<void()> onClick;
    // a bar along the button's foot: 0..1 how far along; busy() (working, no measure of how far): a moving piece
    std::function<float()> progress;
    std::function<bool()> busy;
    void paint (ui::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const Rect r { 1, 1, b.w - 2, b.h - 2 };
        const bool on = lit && lit();
        const bool small = b.h < 24;   // (a small one, CLEAR, looks as the bands' Static and LISTEN keys)
        if (on) fillAmber (g, r, small ? 4 : 5); else fillBeige (g, r, small ? 4 : 5);
        const Color ink = on ? Color::black() : colour::stripInk;
        g.setColour (ink);
        g.setFont (uiFont (small ? 9.0f : 11.0f, true));
        g.setLetterSpacing (1.0f);
        g.drawText (text ? text() : std::string(), r, ui::Justification::Centred);
        g.setLetterSpacing (0.0f);
        const Rect track { r.x + 6, r.bottom() - 6, r.w - 12, 3 };
        if (busy && busy())
        {
            const double t = std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
            const float piece = track.w * 0.3f, at = (float) std::fmod (t * 1.2, 1.0) * (track.w + piece) - piece;
            const float x0 = std::max (track.x, track.x + at), x1 = std::min (track.right(), track.x + at + piece);
            g.setColour (ink.withAlpha (0.18f));
            g.fillRoundedRect (track, 1.5f);
            g.setColour (ink.withAlpha (0.8f));
            if (x1 > x0) g.fillRoundedRect ({ x0, track.y, x1 - x0, track.h }, 1.5f);
        }
        else if (progress)
            if (const float p = progress(); p >= 0.0f)
            {
                g.setColour (ink.withAlpha (0.18f));
                g.fillRoundedRect (track, 1.5f);
                g.setColour (ink.withAlpha (0.8f));
                g.fillRoundedRect ({ track.x, track.y, track.w * std::min (p, 1.0f), track.h }, 1.5f);
            }
    }
    void mouseUp (const ui::MouseEvent& e) override { if (getLocalBounds().contains (e.position) && onClick) onClick(); }
};
} // namespace

// ================================================================================================================
struct EeqEditor::Page final : ui::ComponentHost
{
    struct Module { std::string title; Rect bounds; };
    struct Root final : ui::Component
    {
        Page& page;
        explicit Root (Page& p) : page (p) {}
        void paint (ui::Graphics& g) override { page.paintPanel (g); }
    };

    // a band's column: its title strip (number, what it is; a click switches it), its controls, what it cuts now
    struct BandColumn final : Synced
    {
        Page& page;
        int band;
        BandColumn (Page& p, int b) : page (p), band (b) { setInterceptsMouseClicks (true); }
        float cutNow = 0.0f;
        void paint (ui::Graphics& g) override
        {
            const auto b = getLocalBounds();
            const bool on = page.on (page.bandPath (band, "On"));
            const int kind = std::clamp ((int) std::lround (page.link (page.bandPath (band, "Kind")).plain()), 0, 7);
            // the title: number and kind, in the kind's colour while on; (0.9.2) light while off, not dark and dim
            // (it read as disabled); the on / off mark tells them apart
            const Rect strip { 2, 0, b.w - 4, 20 };
            if (on) { vGradient (g, strip, kindColours[(size_t) kind], mixed (kindColours[(size_t) kind], colour::plate, 0.25f)); g.fillRoundedRect (strip, 4); g.clearGradient(); }
            else fillBeige (g, strip, 4);
            onOffMark (g, strip, on, on ? Color::black() : colour::stripInk);
            g.setColour (on ? Color::black() : colour::stripInk);
            g.setFont (uiFont (9.5f, true));
            std::string title = std::to_string (band + 1);
            if (kind > 0) title += "  " + kindNames()[(size_t) kind];
            for (auto& ch : title) ch = (char) std::toupper ((unsigned char) ch);
            g.drawText (title, strip, ui::Justification::Centred);
            // what it does now: a bar from the middle (0 dB), to the left as it cuts, to the right as it boosts
            // (24 dB: the end), and the number
            const Rect bar { 8, b.h - 18, b.w - 16, 6 };
            fillInk (g, bar, 3);
            const float amount = std::clamp (cutNow / 24.0f, -1.0f, 1.0f), half = bar.w * 0.5f, mid = bar.x + half;
            if (amount != 0.0f)
            {
                g.setColour (kindColours[(size_t) kind]);
                const float len = std::max (2.0f, half * std::abs (amount));
                g.fillRoundedRect ({ amount < 0.0f ? mid - len : mid, bar.y, len, bar.h }, 3);
            }
            g.setColour (colour::dimCream);
            g.fillRect ({ mid - 0.5f, bar.y - 1, 1.0f, bar.h + 2 });   // the middle mark
            g.setColour (colour::dimCream);
            g.setFont (uiFont (8.0f));
            char buf[32];
            std::snprintf (buf, sizeof (buf), on ? "%.1f dB" : "off", cutNow);
            g.drawText (buf, { 0, b.h - 11, b.w, 11 }, ui::Justification::Centred);
        }
        void mouseUp (const ui::MouseEvent& e) override
        {
            if (e.position.y > 20 || ! getLocalBounds().contains (e.position)) return;
            auto l = page.link (page.bandPath (band, "On"));
            l.setOnce (l.plain() >= 0.5f ? 0.0f : 1.0f);
            page.refresh (true, 0.0f);
        }
    };

    EeqPlugin& plugin;
    mv::Theme theme = eeqTheme();
    Root root { *this };
    std::map<std::string, MakeASound::Parameter*> params;
    std::vector<std::unique_ptr<Synced>> controls;
    std::map<std::string, Synced*> controlFor;
    std::vector<std::unique_ptr<BandColumn>> columns;
    std::vector<Module> modules;
    mv::EqGraph eqGraph { theme };
    fx::SpectrumAnalyzer before { 12 }, after { 12 };
    std::unique_ptr<fx::Effect> eqCopy = fx::createEffect ("Resonance EQ"), passesCopy = fx::createEffect ("Channel EQ");
    // (0.9.1, the owner: the displays showed sounds a bit before they were heard) what comes from the sound, read once a
    // tick; the panel draws the reading whose sound is being heard now (HeardTime). Settings are drawn at once.
    struct Live
    {
        std::vector<float> before, after;        // the spectra; moved: one of them has something to show
        bool moved = false;
        std::array<float, bandCount> cuts {};    // what each band does (dB)
        void absorb (const Live& b) { moved = moved || b.moved; }   // (a late timer passed over b; nothing here is a peak)
    };
    ny::HeardDelay<Live> heardDelay;
    Live shownLive;
    bool haveLive = false;                       // false: nothing read since the panel opened
    double waitByHand = 0.0;                     // tests: how long to wait when no timer runs, and their own clock
    ny::HeardDelay<Live>::Time handClock {};
    // the EQ as it is heard now: every band Static at the cut it shows
    std::unique_ptr<fx::Effect> heardCopy = fx::createEffect ("Resonance EQ");
    Button learnButton, allButton, clearButton;
    int seenApplied = 0;          // the plug-in's Learns applied, as the panel last told
    bool allShownRunning = false; // LEARN ALL was running at the last refresh
    // (0.4.1, the owner: which track's Eeq is still learning) LEARN's list shows every Eeq of the latest LEARN ALL,
    // by track, the unfinished first, from when it starts until this Eeq's own LEARN or CLEAR is pressed
    bool showAllRows = false;
    LearnAll::Overview allNow;
    std::vector<rs::Finding> listening;    // what Learn has found so far (while it listens)
    std::string learnNote = "Play the part, then press LEARN", shownNote;
    double drawnFrom = -1.0;
    float drawnCuts = 0.0f;
    std::optional<eacp::Threads::Timer> timer;
    float width = panelW, height = panelH;
    Rect learnText;
    // keys: the panel types nothing, so every key is the music app's (its transport on the space bar, its shortcuts;
    // the owner, 2026-12-16: a panel never blocks the host's keys); only Esc closes the credits window while it is open
    MakeASound::Editor* editor = nullptr;
    ny::HostKeys hostKeys { *this };
    void keyDown (const eacp::Graphics::KeyEvent& key) override { if (! credits.keyDown (key)) hostKeys.handOn (key, editor, *this); }
    void keyUp (const eacp::Graphics::KeyEvent& key) override { if (! credits.keyUp (key)) hostKeys.handOn (key, editor, *this); }

    explicit Page (EeqPlugin& p) : plugin (p)
    {
        setBackgroundColour (colour::panel);
        plugin.parameters().forEach ([this] (MakeASound::Parameter& param, std::string_view id, std::string_view, bool, bool, auto)
                                     { params[std::string (id)] = &param; });
        before.setTilt (3.0f); after.setTilt (3.0f);   // pink noise reads flat
        before.setFallRate (36.0f); after.setFallRate (36.0f);
        eqGraph.eqScale = mv::DbAxis { 24.0f, -24.0f };   // 0 dB in the middle: the bands cut or boost (the owner, 2026-12-16)
        layout();
        connectGraph();
        setRootComponent (root);
        seenApplied = plugin.learnsApplied();
        allShownRunning = plugin.learnAll().overview().running();
        refresh (true, 0.0f);
    }
    ~Page() override { timer.reset(); }

    void startTimer()
    {
        heardDelay = {};   // (readings from before the panel was closed)
        haveLive = false;
        timer.emplace ([this] { refresh (false, 1.0f / 30.0f); }, 33);
    }
    void stopTimer() { timer.reset(); }

    static std::string bandPath (int band, const std::string& name) { return "Band " + std::to_string (band + 1) + "/" + name; }
    Link link (const std::string& path)
    {
        auto it = params.find (path);
        return { &plugin, it == params.end() ? nullptr : it->second };
    }
    bool on (const std::string& path) { const auto l = link (path); return l.param != nullptr && l.plain() >= 0.5f; }
    double rate() const { const double r = plugin.sampleRate(); return r > 0 ? r : 48000.0; }

    template <typename T>
    T& addControl (std::unique_ptr<T> c, const std::string& path, Rect r, ui::Component* parent = nullptr)
    {
        auto& ref = *c;
        (parent != nullptr ? *parent : static_cast<ui::Component&> (root)).addAndMakeVisible (ref);
        ref.setBounds (r);
        if (! path.empty()) controlFor[path] = &ref;
        controls.push_back (std::move (c));
        return ref;
    }
    Knob& knob (const std::string& path, const std::string& label, float x, float y, ui::Component* parent = nullptr)
    {
        return addControl (std::make_unique<Knob> (link (path), label), path, { x, y, kW, kH }, parent);
    }
    Toggle& toggle (const std::string& path, const std::string& caption, Rect r, ui::Component* parent = nullptr)
    {
        return addControl (std::make_unique<Toggle> (link (path), caption), path, r, parent);
    }
    // the BANDS row: every band's column in a strip that scrolls sideways (a trackpad swipe, shift + wheel, the bar)
    ny::GuideButton guideButton { "Eeq", "eeq-releases" };
    // the credits window (the owner, 2026-12-24: in every app and plug-in): a click on NY | Eeq opens it
    ny::CreditsMark creditsMark;
    ny::CreditsCard credits { creditsText() };
    static ny::CreditsText creditsText()   // (as docs/licenses.txt, which it shows too)
    {
        return { "Eeq", EEQ_VERSION_STRING,
                 { { "MakeASound", "by Eyal Amir: the plug-in" },
                   { "eacp", "by Eyal Amir: the window and its graphics (with miniz and {fmt} inside)" },
                   { "Miro, EADataStructures, ESIMD, ResEmbed", "by Eyal Amir: what MakeASound and eacp build on" },
#if defined (_WIN32)
                   { "VST 3 SDK", "by Steinberg Media Technologies GmbH: the VST3 format" },
#else
                   { "AudioUnitSDK", "by Apple: the Audio Unit format" },
#endif
                   { "Signalsmith Stretch, Signalsmith Linear", "by Geraint Luff / Signalsmith Audio: part of EffectsCore" },
                   { "EffectsCore, ResonanceScan, MeterViews, InstanceLink, HostKeys", "NY's own: the sound, what LEARN hears, the graph, LEARN ALL, the keys" } },
#if defined (_WIN32)
                 "VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries."
#else
                 {}
#endif
               };
    }
    ui::Viewport bandsView;
    ui::Component bandsStrip;
    void showBand (int k)   // scrolls the row so band k shows (a handle dragged in the graph)
    {
        const float left = (float) k * bandW, x = bandsView.getViewPosition().x, w = bandsView.getViewArea().w;
        if (left < x) bandsView.setViewPosition ({ left, 0 });
        else if (left + bandW > x + w) bandsView.setViewPosition ({ left + bandW - w, 0 });
    }

    // ---------------------------------------------------------------- layout
    // the bottom row's lines, shared by BANDS and MAIN so their buttons line up
    static float bandsTop() { return bottomRow + titleH + 4; }
    static float modeRowY() { return bandsTop() + 22 + 2 * kH + 2; }
    static float listenRowY() { return bandsTop() + 22 + 2 * kH + 26; }
    void layout()
    {
        const float L = cheekW + margin;
        // FILTERS: HPF and LPF, each: on (lit), frequency, slope / type
        {
            const float x = L, y = topRow;
            modules.push_back ({ "FILTERS", { x, y, filtersW, topH } });
            auto& hpf = toggle ("Filters/HPF", "", { x + pad, y + titleH + 6, kW - 4, 20 });
            hpf.onText = "HPF";
            knob ("Filters/HPF frequency", "FREQ", x + pad + kW, y + titleH + 2);
            toggle ("Filters/HPF type", "SLOPE", { x + pad, y + titleH + 34, kW - 4, 32 });
            auto& lpf = toggle ("Filters/LPF", "", { x + pad, y + titleH + 124, kW - 4, 20 });
            lpf.onText = "LPF";
            knob ("Filters/LPF frequency", "FREQ", x + pad + kW, y + titleH + 120);
            toggle ("Filters/LPF type", "SLOPE", { x + pad, y + titleH + 152, kW - 4, 32 });
        }
        // the graph
        const float graphX = L + filtersW + gap, graphW = innerW - filtersW - learnW - 2 * gap;
        modules.push_back ({ "RESONANCES", { graphX, topRow, graphW, topH } });
        root.addAndMakeVisible (eqGraph);
        eqGraph.setBounds ({ graphX + pad, topRow + titleH + 4, graphW - 2 * pad, topH - titleH - 12 });
        // LEARN
        {
            const float x = graphX + graphW + gap, y = topRow;
            modules.push_back ({ "LEARN", { x, y, learnW, topH } });
            toggle ("Learn/Source", "SOURCE", { x + pad, y + titleH + 4, learnW - 2 * pad - 2 * kW - 4, 32 });
            knob ("Learn/Sensitivity", "SENS", x + learnW - pad - 2 * kW, y + titleH);
            // (0.8.0) POPS: the plosives' thump out (0 = off); only on Voice (the owner), dim otherwise
            auto& pops = knob ("Pops/Fix", "POPS", x + learnW - pad - kW, y + titleH);
            pops.idle = [this] { return ! plugin.popsWork(); };
            pops.idleText = "Voice only";
            root.addAndMakeVisible (learnButton);
            learnButton.setBounds ({ x + pad, y + titleH + 40, learnW - 2 * pad - 2 * kW - 4, 26 });
            learnButton.text = [this] { return learnLabel(); };
            learnButton.lit = [this] { return plugin.learner().phase() == Learner::Phase::listening; };
            learnButton.progress = [this] { return learnProgress(); };
            learnButton.busy = [this] { return plugin.learner().phase() == Learner::Phase::finishing; };
            learnButton.onClick = [this] { pressLearn(); };
            // LEARN ALL (0.4.0): every Eeq in the project; its progress is how many have finished
            root.addAndMakeVisible (allButton);
            allButton.setBounds ({ x + pad, y + titleH + 70, learnW - 2 * pad - 2 * kW - 4, 20 });
            allButton.text = [this] { return allLabel(); };
            allButton.lit = [this] { return plugin.learnAll().overview().running(); };
            allButton.onClick = [this] { pressLearnAll(); };
            learnText = { x + pad, y + titleH + kH + 10, learnW - 2 * pad, topH - titleH - kH - 16 };
        }
        // BANDS
        {
            const float x = L, y = bottomRow;
            modules.push_back ({ "BANDS", { x, y, bandsW, bottomH } });
            root.addAndMakeVisible (bandsView);
            bandsView.setBounds ({ x + pad, bandsTop(), bandsShown * bandW, bandColH + scrollH });
            bandsStrip.setBounds ({ 0, 0, bandCount * bandW, bandColH });
            bandsView.setContent (bandsStrip);
            bandsView.setScrollbarsShown (true, false);
            ui::ScrollbarStyle bar;
            bar.track = colour::inkBottom;
            bar.thumb = colour::dimCream;
            bar.thickness = 6.0f;
            bandsView.setScrollbarStyle (bar);
            for (int k = 0; k < bandCount; ++k)
            {
                const float cx = (float) k * bandW, top = 0.0f, rowOffset = bandsTop();   // (in the strip)
                auto col = std::make_unique<BandColumn> (*this, k);
                bandsStrip.addAndMakeVisible (*col);
                col->setBounds ({ cx, top, bandW - 4, bandColH });
                controlFor[bandPath (k, "On")] = col.get();
                columns.push_back (std::move (col));
                knob (bandPath (k, "Frequency"), "FREQ", cx, top + 22, &bandsStrip);
                knob (bandPath (k, "Cut"), "CUT", cx + kW - 4, top + 22, &bandsStrip);
                knob (bandPath (k, "Q"), "Q", cx, top + 22 + kH, &bandsStrip);
                knob (bandPath (k, "Threshold"), "THRESH", cx + kW - 4, top + 22 + kH, &bandsStrip);
                toggle (bandPath (k, "Mode"), "", { cx + 4, modeRowY() - rowOffset, bandW - 12, 20 }, &bandsStrip);
                auto& listen = toggle ("EQ/Listen", "", { cx + 4, listenRowY() - rowOffset, bandW - 12, 20 }, &bandsStrip);
                listen.onText = "LISTEN";
                listen.lit = [this, k] { return (int) std::lround (link ("EQ/Listen").plain()) == k + 1; };
                listen.onClick = [this, k]
                {
                    auto l = link ("EQ/Listen");
                    l.setPlainOnce ((int) std::lround (l.plain()) == k + 1 ? 0.0f : (float) (k + 1));
                };
                controlFor.erase ("EQ/Listen");
            }
        }
        // MAIN
        {
            const float x = L + bandsW + gap, y = bottomRow;
            modules.push_back ({ "MAIN", { x, y, mainW, bottomH } });
            knob ("EQ/Depth", "DEPTH", x + pad, y + titleH + 6);
            knob ("EQ/Output", "OUTPUT", x + pad + kW, y + titleH + 6);
            knob ("EQ/Attack", "ATTACK", x + pad, y + titleH + 6 + kH + 8);
            knob ("EQ/Release", "RELEASE", x + pad + kW, y + titleH + 6 + kH + 8);
            // its buttons on the bands' rows: ANALYSER's pill with Static / Dynamic, CLEAR with LISTEN
            toggle ("Panel/Analyser", "ANALYSER", { x + pad, modeRowY() - 12, mainW - 2 * pad, 32 });
            // CLEAR (the owner, 2026-12-16): Eeq as new (every setting at its default, not learned)
            root.addAndMakeVisible (clearButton);
            clearButton.setBounds ({ x + pad, listenRowY(), mainW - 2 * pad, 20 });
            clearButton.text = [] { return std::string ("CLEAR"); };
            clearButton.onClick = [this] { pressClear(); };
        }
        // (0.9.3) the "?" at the header's right end: opens the guide
        root.addAndMakeVisible (guideButton);
        guideButton.setBounds ({ panelW - cheekW - margin - 18, 14, 18, 18 });
        guideButton.font = [] (float size) { return uiFont (size, true); };
        root.addAndMakeVisible (creditsMark);
        creditsMark.setBounds ({ cheekW + margin, 4, 112, 40 });
        creditsMark.onClick = [this] { credits.open(); };
        root.addChildComponent (credits);
        setBounds ({ 0, 0, width, height });
        root.setBounds ({ 0, 0, width, height });
    }

    // ---------------------------------------------------------------- the graph
    void connectGraph()
    {
        eqGraph.totalDb = [this] (float hz)
        {
            // as it is now: the filters, and the bands at what they cut this moment (dynamic bands moving)
            double m = 1.0;
            if (on ("Filters/HPF") || on ("Filters/LPF")) m *= passesCopy->magnitudeAt (hz, rate());
            if (auto* live = dynamic_cast<fx::ResonanceView*> (heardCopy.get())) m *= live->liveMagnitudeAt (hz, rate());
            return toDb (m);
        };
        eqGraph.bandDb.clear();
        for (int b = 0; b < bandCount; ++b)
            eqGraph.bandDb.push_back ([this, b] (float hz)
            {
                auto* view = dynamic_cast<fx::BandView*> (eqCopy.get());
                return toDb (view->bandMagnitudeAt (b, hz, rate()));
            });
        for (int f = 0; f < 2; ++f)   // HPF, LPF (Channel EQ's bands 0 and 5)
            eqGraph.bandDb.push_back ([this, f] (float hz)
            {
                auto* view = dynamic_cast<fx::BandView*> (passesCopy.get());
                return toDb (view->bandMagnitudeAt (f == 0 ? 0 : 5, hz, rate()));
            });
        eqGraph.onHandleBegin = [this] (int h)
        {
            if (h < bandCount) showBand (h);
            link (handleFreq (h)).begin();
            if (h < bandCount)
            {
                link (bandPath (h, "Cut")).begin();
                if (! on (bandPath (h, "On"))) link (bandPath (h, "On")).setOnce (1.0f);   // a band moved is a band used
            }
        };
        eqGraph.onHandleEnd = [this] (int h)
        {
            link (handleFreq (h)).end();
            if (h < bandCount) link (bandPath (h, "Cut")).end();
        };
        eqGraph.onHandleDrag = [this] (int h, float hz, float db)
        {
            link (handleFreq (h)).setPlain (hz);
            if (h < bandCount) link (bandPath (h, "Cut")).setPlain (std::clamp (std::round (db * 10.0f) / 10.0f, -24.0f, 24.0f));
            refresh (true, 0.0f);
        };
        eqGraph.onHandleWheel = [this] (int h, float steps)
        {
            if (h >= bandCount) return;
            auto q = link (bandPath (h, "Q"));
            q.setPlainOnce (q.plain() * (steps > 0 ? 1.12f : 1.0f / 1.12f));
            refresh (true, 0.0f);
        };
        eqGraph.onHandleReset = [this] (int h)
        {
            if (h >= bandCount) return;
            link (bandPath (h, "On")).setOnce (0.0f);
            refresh (true, 0.0f);
        };
    }
    std::string handleFreq (int h) const
    {
        if (h < bandCount) return bandPath (h, "Frequency");
        return h == bandCount ? "Filters/HPF frequency" : "Filters/LPF frequency";
    }

    void copyParameters()
    {
        eqCopy->copyParamsFrom (plugin.eq());
        passesCopy->copyParamsFrom (plugin.filters());
        heardCopy->copyParamsFrom (plugin.eq());
        const float depth = link ("EQ/Depth").plain() / 100.0f;
        for (int k = 0; k < bandCount; ++k)
        {
            using namespace fx::resonance;
            heardCopy->set (bandParam (k, BandParam::mode), 0.0f);
            heardCopy->set (bandParam (k, BandParam::cut), depth > 0.0f ? cutToShow (k) / depth : 0.0f);
        }
    }
    Live readLive (float seconds)
    {
        Live now;
        const bool b1 = before.update (plugin.before, rate(), seconds), b2 = after.update (plugin.after, rate(), seconds);
        now.before = before.levelsDb();
        now.after = after.levelsDb();
        now.moved = b1 || b2 || now.before.front() > fx::SpectrumAnalyzer::floorDb || now.after.front() > fx::SpectrumAnalyzer::floorDb;
        if (auto* live = dynamic_cast<fx::ResonanceView*> (&plugin.eq()))
            for (int k = 0; k < bandCount; ++k) now.cuts[(size_t) k] = live->cutNowDb (k);
        return now;
    }
    // what band k does, as shown: off or Static, its setting now; Dynamic, what it did to the sound heard now, never
    // past its whole cut as it is set now
    float cutToShow (int k)
    {
        auto* live = dynamic_cast<fx::ResonanceView*> (&plugin.eq());
        if (live == nullptr) return 0.0f;
        if (! haveLive || ! on (bandPath (k, "On")) || link (bandPath (k, "Mode")).plain() < 0.5f) return live->cutNowDb (k);
        const float full = link (bandPath (k, "Cut")).plain() * link ("EQ/Depth").plain() / 100.0f;
        return std::clamp (shownLive.cuts[(size_t) k], std::min (full, 0.0f), std::max (full, 0.0f));
    }
    double fingerprint()
    {
        double f = 0.0;
        int i = 1;
        for (auto& [path, p] : params) f += (double) p->getValue() * (double) (i++ % 97 + 1) * 1.000003;
        return f;
    }

    // ---------------------------------------------------------------- LEARN
    std::string learnLabel() const
    {
        auto& l = plugin.learner();
        // (0.8.0, the owner: not "STOP": someone whose Learn started by itself would not find the LEARN button) a
        // click still finishes it early
        if (l.phase() == Learner::Phase::listening) return "LEARNING...";
        if (l.phase() == Learner::Phase::finishing) return "WORKING";
        return "LEARN";
    }
    static bool drum (rs::Source s) { return s == rs::Source::snareTom || s == rs::Source::kick; }
    // how far Learn is towards having learned enough (it stops by itself then): hits for a drum, seconds otherwise
    float learnProgress() const
    {
        auto& l = plugin.learner();
        if (l.phase() != Learner::Phase::listening) return -1.0f;
        if (drum (l.recognised().source))
            return std::min ((float) l.hitsHeard() / Learner::drumHits, (float) (l.secondsHeard() / Learner::drumSeconds));
        return (float) (l.secondsHeard() / Learner::otherSeconds);
    }
    // what the sound was heard as: "Snare / Tom", or, under General, "General: Snare / Tom" once recognised
    std::string heardAs() const
    {
        const auto set = (rs::Source) std::clamp (plugin.parameters().learn.source.getIndex(), 0, (int) rs::Source::mix);
        const auto r = plugin.learner().recognised();
        if (set == rs::Source::general && r.source != rs::Source::general) return std::string ("heard as ") + rs::sourceName (r.source);
        return "";
    }
    Learner::Phase shownPhase = Learner::Phase::idle;
    std::string allLabel() const
    {
        const auto o = plugin.learnAll().overview();
        if (! o.running()) return "LEARN ALL";
        char buf[48];
        std::snprintf (buf, sizeof (buf), "STOP ALL %d/%d", o.done(), o.total);
        return buf;
    }
    // LEARN ALL: every Eeq (this one too) starts learning; while they learn, STOP ALL: those still listening finish
    void pressLearnAll()
    {
        auto& all = plugin.learnAll();
        if (all.overview().running()) all.requestStop();
        else
        {
            all.requestAll();
            listening.clear();
            learnNote = "All Eeqs listening: play the song";
            allShownRunning = true;
            showAllRows = true;
        }
        refresh (true, 0.0f);
    }
    // when every Eeq of a LEARN ALL has finished: how it went
    static std::string allSummary (const LearnAll::Overview& o)
    {
        char buf[96];
        if (o.set == o.total) std::snprintf (buf, sizeof (buf), "All %d Eeq%s learned and set", o.total, o.total == 1 ? "" : "s");
        else if (o.tooLittle > 0) std::snprintf (buf, sizeof (buf), "%d of %d set; %d heard too little", o.set, o.total, o.tooLittle);
        else std::snprintf (buf, sizeof (buf), "%d of %d set; %d stopped", o.set, o.total, o.total - o.set);
        return buf;
    }
    // a row of the list: the track's name (this Eeq marked), and how its Learn is doing
    // (0.4.2) a row: the track's name, what its Eeq heard the sound as (the owner: under LEARN ALL each Eeq works out
    // what instrument it is on and learns for it), how its Learn is doing. This Eeq's row: a ring round its dot.
    struct RowText { std::string name, heard, state; };
    static RowText rowText (const LearnAll::Row& r)
    {
        std::string name = r.name.empty() ? "(no name)" : r.name;
        if (name.size() > 11) name = name.substr (0, 10) + "..";
        static const char* heardNames[] = { "other", "voice", "guitar", "snare/tom", "kick", "bass", "mix" };
        const std::string heard = r.source >= 0 && r.source < 7 ? heardNames[r.source] : "";
        char state[32];
        switch (r.status)
        {
            case LearnAll::listening: std::snprintf (state, sizeof (state), "%.0f s", r.seconds); break;
            case LearnAll::working:   std::snprintf (state, sizeof (state), "working"); break;
            case LearnAll::set:       std::snprintf (state, sizeof (state), "set"); break;
            case LearnAll::tooLittle: std::snprintf (state, sizeof (state), "quiet"); break;
            default:                  std::snprintf (state, sizeof (state), "stopped"); break;
        }
        return { name, heard, state };
    }
    std::vector<std::string> allRows() const
    {
        std::vector<std::string> out;
        if (! showAllRows) return out;
        for (const auto& r : allNow.rows)
        {
            const auto t = rowText (r);
            out.push_back (t.name + (r.self ? " (here)" : "") + ": " + (t.heard.empty() ? "" : t.heard + ", ") + t.state);
        }
        return out;
    }
    void pressClear()
    {
        plugin.clearAll();
        listening.clear();
        showAllRows = false;
        learnNote = "Cleared: Eeq as new";
        shownPhase = Learner::Phase::idle;
        refresh (true, 0.0f);
    }
    void pressLearn()
    {
        auto& l = plugin.learner();
        if (l.phase() == Learner::Phase::listening) l.stop();
        else if (l.phase() != Learner::Phase::finishing)
        {
            plugin.startLearning();
            listening.clear();
            showAllRows = false;
            learnNote = "Play the part: Learn stops by itself";
        }
        refresh (true, 0.0f);
    }

    // ---------------------------------------------------------------- the timer
    void refresh (bool force, float seconds)
    {
        for (auto& c : controls) c->sync();
        auto& l = plugin.learner();
        const auto phase = l.phase();
        if (phase == Learner::Phase::listening)
        {
            listening = l.latest();
            const auto as = heardAs();
            learnNote = as.empty() ? "Play the part: Learn stops by itself" : "Listening: " + as;
        }
        if (phase == Learner::Phase::finishing) learnNote = "Working out the bands...";
        if (phase == Learner::Phase::idle && shownPhase != Learner::Phase::idle && l.tooShort())
        {
            learnNote = "Too little sound: LEARN again";
            listening.clear();
        }
        shownPhase = phase;
        plugin.applyIfReady();
        if (plugin.learnsApplied() != seenApplied)   // (the plug-in's own timer may have applied it)
        {
            seenApplied = plugin.learnsApplied();
            int used = 0;
            for (int k = 0; k < bandCount; ++k) used += on (bandPath (k, "On")) ? 1 : 0;
            const auto as = heardAs();
            char buf[128];
            if (used == 0) std::snprintf (buf, sizeof (buf), "No resonance stood out%s%s", as.empty() ? "" : ", ", as.c_str());
            else std::snprintf (buf, sizeof (buf), "Set %d band%s%s%s", used, used == 1 ? "" : "s", as.empty() ? "" : ", ", as.c_str());
            learnNote = buf;
            if (plugin.popsWork() && link ("Pops/Fix").plain() > 0.0f) learnNote += "; pops: POPS on";
            listening.clear();
            force = true;
            shownPhase = Learner::Phase::idle;
        }
        // LEARN ALL: when the last Eeq of it has finished, say how it went
        const auto all = plugin.learnAll().overview();
        if (all.running())
        {
            showAllRows = true;   // (also when another Eeq's panel started it)
            const int left = all.listening + all.working;
            char buf[96];
            std::snprintf (buf, sizeof (buf), "Still learning: %d of %d Eeq%s", left, all.total, all.total == 1 ? "" : "s");
            learnNote = buf;
        }
        if (allShownRunning && ! all.running() && all.total > 0) learnNote = allSummary (all);
        allShownRunning = all.running();
        allNow = all;
        if (all.running()) root.repaint();   // (the seconds in the list)
        learnButton.repaint();
        allButton.repaint();
        if (phase == Learner::Phase::listening || learnNote != shownNote) { shownNote = learnNote; root.repaint(); }
        plugin.applyParameters();   // (the bars follow a setting at once, also while the host's transport is stopped)
        // the live readings whose sound is heard now (driven by hand, as the tests do: the newest)
        if (seconds > 0.0f)
        {
            if (timer) shownLive = heardDelay.push (readLive (seconds), plugin.heardClock.secondsToWait (rate(), seconds));
            else
            {
                handClock += std::chrono::duration_cast<std::chrono::steady_clock::duration> (std::chrono::duration<float> (seconds));
                shownLive = heardDelay.push (readLive (seconds), waitByHand, handClock);
            }
            haveLive = true;
        }
        // what the bands cut now
        float cuts = 0.0f;
        for (int k = 0; k < bandCount; ++k)
        {
            const float c = cutToShow (k);
            cuts += c * (float) (k + 1);
            if (std::abs (c - columns[(size_t) k]->cutNow) > 0.05f) { columns[(size_t) k]->cutNow = c; columns[(size_t) k]->repaint(); }
        }
        const double f = fingerprint();
        if (force || f != drawnFrom || std::abs (cuts - drawnCuts) > 0.05f)
        {
            if (force || f != drawnFrom) for (auto& c : columns) c->repaint();
            drawnFrom = f;
            drawnCuts = cuts;
            copyParameters();
            eqGraph.responseChanged();
            std::vector<mv::EqGraph::Handle> handles;
            for (int k = 0; k < bandCount; ++k)
            {
                mv::EqGraph::Handle h;
                h.hz = link (bandPath (k, "Frequency")).plain();
                h.db = link (bandPath (k, "Cut")).plain();
                h.active = on (bandPath (k, "On"));
                h.colour = kindColours[(size_t) std::clamp ((int) std::lround (link (bandPath (k, "Kind")).plain()), 0, 7)];
                h.label = std::to_string (k + 1);
                handles.push_back (h);
            }
            for (int p = 0; p < 2; ++p)
            {
                mv::EqGraph::Handle h;
                h.hz = link (p == 0 ? "Filters/HPF frequency" : "Filters/LPF frequency").plain();
                h.gainFixed = true;
                h.active = on (p == 0 ? "Filters/HPF" : "Filters/LPF");
                h.colour = colour::cream;
                h.label = p == 0 ? "H" : "L";
                handles.push_back (h);
            }
            eqGraph.setHandles (handles);
        }
        if (seconds <= 0.0f) return;
        const int analyser = (int) std::lround (link ("Panel/Analyser").plain());   // 0 both, 1 after, 2 before, 3 off
        static const std::vector<float> none;
        if (analyser == 3) eqGraph.clearSpectrum();
        else if (shownLive.moved)
            eqGraph.setSpectrum (before.frequencies(), analyser == 1 ? none : shownLive.before, analyser == 2 ? none : shownLive.after);
    }

    // ---------------------------------------------------------------- the panel
    void paintPanel (ui::Graphics& g)
    {
        const auto b = root.getLocalBounds();
        g.setColour (colour::panel);
        g.fillRect (b);
        // (0.9.0, the owner, 2026-12-19: Tarnished Steel) the whole background - the frame with its sides and screws, the
        // plates, their title strips - is one picture, 2 pixels a point, made for this layout (Assets/panel.json)
        if (const auto& metal = panelPicture(); metal.isValid())
            if (auto* host = root.getHost()) g.drawImage (host->getImageCache().get (metal), b);
        // the title lockup: NY | Eeq, RESONANCE EQ (NY's rule for new plug-ins: NY and the subtitle centred on the
        // name's ink height, the line that height, midway between NY's last ink and the name's first; measured on the
        // drawn letters: see EeqTests' header check)
        const float L = cheekW + margin + 4;
        g.setColour (colour::cream);
        g.setFont (serifFont (22, false));
        g.drawText ("NY", { L, 9.0f + lockupNyDy, 36, 30 }, ui::Justification::Left);
        g.setColour (colour::dimCream.withAlpha (0.6f));
        g.fillRect ({ lockupLineX, lockupInkTop, 1, lockupInkBottom - lockupInkTop });
        g.setColour (colour::amber);
        g.setFont (serifFont (30, true));
        g.drawText ("Eeq", { L + 49, 4, 80, 40 }, ui::Justification::Left);
        g.setColour (colour::dimCream);
        g.setFont (uiFont (9.5f, true));
        g.setLetterSpacing (2.0f);
        g.drawText ("RESONANCE EQ", { L + 49 + lockupNameW + 10, 17 + lockupSubDy, 200, 14 }, ui::Justification::Left);
        g.setLetterSpacing (0.0f);
        g.setFont (uiFont (8.0f));
        const int latency = plugin.latencySamples();
        char buf[48];
        std::snprintf (buf, sizeof (buf), "LATENCY %.1f ms", 1000.0 * latency / rate());
        g.drawText (buf, { b.w - cheekW - margin - 226, 16, 200, 14 }, ui::Justification::Right);
        // the modules' titles, on the picture's strips
        g.setColour (colour::stripInk);
        g.setFont (uiFont (9.5f, true));
        g.setLetterSpacing (1.5f);
        for (const auto& m : modules)
            g.drawText (m.title, { m.bounds.x + 3, m.bounds.y + 3, m.bounds.w - 6, titleH - 6 }, ui::Justification::Centred);
        g.setLetterSpacing (0.0f);
        // LEARN: what it says, and what it is finding
        g.setColour (colour::cream);
        g.setFont (uiFont (8.5f, true));
        g.drawText (learnNote, { learnText.x - 2, learnText.y, learnText.w + 4, 24 }, ui::Justification::Centred);
        g.setFont (uiFont (8.5f));
        float y = learnText.y + 26;
        if (showAllRows && allNow.total > 0)
        {
            // LEARN ALL: every Eeq in it by track; those still learning first and bright (an amber dot while it
            // listens, a cream one while it works), the finished dim (light and dark differ: the owner's colour vision)
            const int rows = (int) ((learnText.bottom() - y) / 14.0f);
            for (int i = 0; i < (int) allNow.rows.size() && i < rows; ++i)
            {
                const auto& r = allNow.rows[(size_t) i];
                const auto t = rowText (r);
                const bool more = i == rows - 1 && (int) allNow.rows.size() > rows;
                if (more)
                {
                    g.setColour (colour::dimCream);
                    std::snprintf (buf, sizeof (buf), "+ %d more", (int) allNow.rows.size() - i);
                    g.drawText (buf, { learnText.x + 14, y, learnText.w - 14, 13 }, ui::Justification::Left);
                    break;
                }
                const bool open = ! r.finished();
                g.setColour (r.status == LearnAll::listening ? colour::amber : open ? colour::cream : colour::dimCream.withAlpha (0.5f));
                g.fillRoundedRect ({ learnText.x + 2, y + 3, 7, 7 }, 3.5f);
                if (r.self)
                {
                    g.setColour (colour::cream);
                    g.drawRoundedRect ({ learnText.x, y + 1, 11, 11 }, 5.5f, 1.0f);
                }
                g.setColour (open ? colour::cream : colour::dimCream);
                g.setFont (uiFont (8.5f, open));
                g.drawText (t.name, { learnText.x + 14, y, 60, 13 }, ui::Justification::Left);
                g.setColour (colour::dimCream);
                g.setFont (uiFont (8.0f));
                g.drawText (t.heard, { learnText.x + 74, y, 44, 13 }, ui::Justification::Left);
                g.setColour (open ? colour::cream : colour::dimCream);
                g.setFont (uiFont (8.5f, open));
                g.drawText (t.state, { learnText.right() - 34, y, 34, 13 }, ui::Justification::Right);
                y += 14;
            }
            return;
        }
        for (const auto& f : listening)
        {
            if (y > learnText.bottom() - 12) break;
            g.setColour (kindColours[(size_t) std::clamp ((int) f.kind + 1, 0, 7)]);
            g.fillRoundedRect ({ learnText.x + 2, y + 3, 7, 7 }, 3.5f);
            g.setColour (colour::cream);
            std::snprintf (buf, sizeof (buf), "%.0f Hz  %s  %.1f dB%s", f.hz, rs::kindName (f.kind), f.cutDb, f.dynamic ? "  dyn" : "");
            g.drawText (buf, { learnText.x + 14, y, learnText.w - 14, 13 }, ui::Justification::Left);
            y += 14;
        }
    }
    // the lockup, measured on the drawn letters (2026-12-16, the panel picture at 2x): Eeq's ink without the q's tail
    // (the E: 13.5 .. 34.5, centre 24.0) is the name's height; NY's ink 16 .. 31.5 (centre 23.75) and the subtitle's
    // capitals (20.5 .. 28, centre 24.25) centred on it; the line runs that height, midway between NY's last ink
    // (x 71.5) and the E's first (84.0); the subtitle starts 10 points after the q's last ink (142)
    static constexpr float lockupNyDy = 0.0f, lockupSubDy = 0.0f, lockupNameW = 57.0f;
    static constexpr float lockupLineX = 77.25f, lockupInkTop = 13.5f, lockupInkBottom = 34.5f;
};

// ================================================================================================================
EeqEditor::EeqEditor (EeqPlugin& p) : plugin (p) {}
EeqEditor::~EeqEditor() = default;

EeqEditor::Page& EeqEditor::ensurePage() const
{
    auto& self = const_cast<EeqEditor&> (*this);
    if (self.page == nullptr)
    {
        self.page = std::make_unique<Page> (plugin);
        self.page->editor = &self;
        self.page->setBounds ({ 0, 0, self.page->width, self.page->height });
        self.page->resized();
    }
    return *self.page;
}

eacp::Graphics::View& EeqEditor::view() { return ensurePage(); }
MakeASound::EditorSize EeqEditor::initialSize() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
void EeqEditor::onAttached()
{
    // an Eeq that has never learned starts Learn when its panel opens (the owner, 2026-12-16)
    if (plugin.learner().phase() == Learner::Phase::idle && plugin.takeAutoLearn()) ensurePage().pressLearn();
    ensurePage().refresh (true, 0.0f);
    ensurePage().startTimer();
}
void EeqEditor::onRemoved() { if (page != nullptr) page->stopTimer(); }
void EeqEditor::tick (float seconds) { ensurePage().refresh (false, seconds); }
void EeqEditor::setHeardWait (double seconds) { ensurePage().waitByHand = seconds; }
float EeqEditor::shownCutDb (int band) const { return ensurePage().columns[(size_t) band]->cutNow; }
double EeqEditor::shownCurveDb (float hz) const { return ensurePage().eqGraph.totalDb (hz); }
const std::vector<float>& EeqEditor::shownSpectrumAfter() const { return ensurePage().shownLive.after; }
void EeqEditor::pressLearn() { ensurePage().pressLearn(); }
void EeqEditor::pressClear() { ensurePage().pressClear(); }
void EeqEditor::pressLearnAll() { ensurePage().pressLearnAll(); }
std::vector<std::string> EeqEditor::creditsProblems()
{
    auto& p = ensurePage();
    return ny::creditsCardProblems (p, p.credits, { 90, 24 }, "Eeq", EEQ_VERSION_STRING);
}
void EeqEditor::showCredits (bool show) { if (show) ensurePage().credits.open(); else ensurePage().credits.close(); }
void EeqEditor::showBand (int band) { ensurePage().showBand (band); }
float EeqEditor::bandsScrolled() const { return ensurePage().bandsView.getViewPosition().x; }
std::string EeqEditor::allLabel() const { return ensurePage().allLabel(); }
std::string EeqEditor::note() const { return ensurePage().learnNote; }
std::vector<std::string> EeqEditor::allRows() const { return ensurePage().allRows(); }
std::string EeqEditor::learnLabel() const { return ensurePage().learnLabel(); }
std::pair<int, int> EeqEditor::size() const { return { (int) ensurePage().width, (int) ensurePage().height }; }
bool EeqEditor::showsParameter (const std::string& path) const { return ensurePage().controlFor.count (path) > 0; }

std::vector<unsigned char> EeqEditor::snapshotPNG (float scale)
{
    auto& p = ensurePage();
    const auto image = p.renderToImage (scale);
    if (! image.isValid()) return {};
    const auto png = image.toPng();
    return { png.begin(), png.end() };
}
} // namespace eeq
