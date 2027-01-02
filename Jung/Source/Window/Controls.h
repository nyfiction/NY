// What every panel of Jung's window shares (1.1.0, on eacp): the Context (the engine, its parameters, the host's edit
// gestures, the list of controls to refresh) and the controls bound to one parameter each.
//
//   Knob          a rotary knob with its caption: drag up / right to raise, double-click for the default, the value
//                 shown in place of the caption while it moves
//   Slider        a horizontal slider with its name in front (1.9.0): the same gestures, and a press on the track
//                 moves the cap there
//   Choice        a choice parameter as a pop-up box with its caption
//   ChoiceButtons a choice parameter as joined buttons, the chosen one lit amber
//   ToggleButton  an on / off parameter as a button, lit amber when on
//   LongPressButton  a button telling a short press from a long one (0.6 s)
//
// Every bound control records its parameter's ID in Context::bindings, so a test can check that the window reaches
// every parameter. The window's timer calls Context::syncAll() (30 times a second): each control redraws only when its
// parameter moved.

#pragma once

#include "Look.h"
#include "Kit/Widgets.h"
#include "../JungEngine.h"
#include "Live.h"

#include <set>
#include <string>
#include <vector>

namespace jung::window
{
// The host's side of a change made in the window: a gesture's start, each new value, its end (automation records it).
class Edits
{
public:
    virtual ~Edits() = default;
    virtual void begin (int index) { (void) index; }
    virtual void changed (int index, float normalised) { (void) index; (void) normalised; }
    virtual void end (int index) { (void) index; }
};

class Synced;
class Dialogs;

class Context
{
public:
    Context (JungEngine& engineToUse, Edits& editsToUse) : engine (engineToUse), params (engineToUse.getParams()), edits (editsToUse) {}

    JungEngine& engine;
    ParamPort& params;
    Edits& edits;
    Live live = Live::read (engine);   // 1.5.1: what the moving displays show now (JungWindow holds it back to the heard sound)
    std::set<std::string> bindings;
    Dialogs* dialogs = nullptr;   // the window's message / question card (set by the window)

    static int indexOf (std::string_view id) { return params::indexOf (id); }
    static const params::Info& info (int index) { return params::table()[(size_t) index]; }
    float normalised (int index) const { return params.normalised (index); }
    float real (int index) const { return params.real (index); }
    float real (std::string_view id) const { return params.real (id); }

    // A whole gesture (a click): begin, the value, end.
    void setNormalisedOnce (int index, float n) { beginEdit (index); setNormalised (index, n); endEdit (index); }
    void setRealOnce (int index, float value) { setNormalisedOnce (index, info (index).toNormalised (value)); }
    void setRealOnce (std::string_view id, float value) { if (const int i = indexOf (id); i >= 0) setRealOnce (i, value); }
    // The parts of a drag.
    void beginEdit (int index) { edits.begin (index); }
    void setNormalised (int index, float n) { params.setNormalised (index, n); edits.changed (index, params.normalised (index)); }
    void endEdit (int index) { edits.end (index); }

    // A value as the window shows it next to a knob ("1.50 kHz", "-12.0 dB", "35 %").
    static std::string shownValue (int index, float real);

    void add (Synced& s) { synced.push_back (&s); }
    void remove (Synced& s);
    void syncAll();

private:
    std::vector<Synced*> synced;
};

// A control the timer keeps in step with its parameter.
class Synced : public kit::Component
{
public:
    explicit Synced (Context& c) : context (c) { context.add (*this); }
    ~Synced() override { context.remove (*this); }
    virtual void sync() = 0;

protected:
    Context& context;
};

class Knob final : public Synced
{
public:
    static constexpr float width = 62.0f, height = 64.0f;

    Knob (Context&, std::string_view paramId, std::string caption, bool bipolar = false);

    void sync() override;
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;
    void mouseDoubleClick (const kit::Mouse&) override;

    int parameterIndex() const { return index; }
    float shownPosition() const { return position; }
    // The value as shown while it moves (default: Context::shownValue)
    std::function<std::string (float real)> textOf;
    // As a drag of `pixels` up (negative = down) would (tests)
    void dragBy (float pixels);
    // 1.2.1 (the owner): the caption is the knob's value, always (frequency and cutoff knobs); nothing else shows while it moves
    void showValueAsCaption() { valueCaption = true; repaint(); }
    std::string captionText() const;   // what the caption reads now (tests)
    // 1.9.0 (MASTER VELOCITY): the value a wheel makes of it, 0..1: shown as an arc, and in words in the caption's place
    // unless that is `restText`. The knob itself stays where it is.
    void setPlayed (float normalised, const std::string& restText);
    float shownPlayed() const { return played; }
    void setDialHeight (float h) { dialHeight = h; repaint(); }   // the dial's own height (the caption stays at the bottom)

private:
    int index;
    std::string caption, rest;
    float played = -1.0f, dialHeight = 0.0f;
    bool bipolar, dragging = false, valueCaption = false;
    float position = 0.0f, dragStart = 0.0f;
};

class Slider final : public Synced
{
public:
    Slider (Context&, std::string_view paramId, std::string caption, float captionWidth);

    void sync() override;
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;
    void mouseDoubleClick (const kit::Mouse&) override;

    float shownPosition() const { return position; }
    std::string captionText() const;                       // the name, or the value while it moves
    std::function<std::string (float real)> textOf;
    Box trackArea() const { return { captionWidth, 0.0f, getWidth() - captionWidth, getHeight() }; }

private:
    float capCentre() const { return trackArea().x + capWidth * 0.5f + position * (trackArea().w - capWidth); }
    static constexpr float capWidth = 12.0f;
    int index;
    std::string caption;
    float captionWidth, position = 0.0f, dragStart = 0.0f;
    bool dragging = false;
};

class Choice final : public Synced
{
public:
    Choice (Context&, std::string_view paramId, std::string caption);
    void sync() override;
    void resized() override;
    void paint (Painter&) override;
    kit::ComboBox box;
    float captionInset = 0.0f;   // 1.9.0: 1 = the caption starts where the box's black does

private:
    int index;
    std::string caption;
};

class ChoiceButtons final : public Synced
{
public:
    ChoiceButtons (Context&, std::string_view paramId, std::vector<std::string> labels, bool vertical);
    void sync() override;
    void resized() override;
    int getIndex() const { return chosen; }
    kit::TextButton& getButton (int i) { return *buttons[(size_t) i]; }

private:
    int index, chosen = -1;
    bool vertical;
    std::vector<std::unique_ptr<kit::TextButton>> buttons;
};

// A whole-number parameter as its value in a box with - and + beside it (FROM KEY).
class Stepper final : public Synced
{
public:
    Stepper (Context&, std::string_view paramId);
    void sync() override;
    void resized() override;
    void paint (Painter&) override;
    void step (int by);

private:
    static constexpr float boxW = 56.0f, buttonW = 24.0f, gap = 4.0f;
    int index;
    float shown = -1.0f;
    kit::TextButton down { "-" }, up { "+" };
};

// An on / off parameter as a button (lit amber when on).
class ToggleButton final : public Synced
{
public:
    ToggleButton (Context&, std::string_view paramId, std::string text);
    void sync() override;
    void resized() override { button.setBounds (getLocalBox()); }
    kit::TextButton button;

private:
    int index;
};

// A button with a short press and a long press (held 0.6 s or more), told apart on release.
class LongPressButton final : public kit::TextButton
{
public:
    using kit::TextButton::TextButton;
    std::function<void()> onShortPress, onLongPress;
    static constexpr double longMs = 600.0;
    void mouseDown (const kit::Mouse& m) override;
    void mouseUp (const kit::Mouse& m) override;

private:
    double downMs = 0.0;
};

// A small dim caption (centred) or label.
class Caption final : public kit::Component
{
public:
    explicit Caption (std::string t = {}, kit::Align a = kit::Align::centred) : text (std::move (t)), align (a) { setInterceptsMouseClicks (false); }
    void setText (std::string t) { if (t != text) { text = std::move (t); repaint(); } }
    const std::string& getText() const { return text; }
    void setColour (Color c) { colour = c; repaint(); }
    void setTextSize (float s, bool b = false) { size = s; bold = b; repaint(); }
    void paint (Painter& g) override;

private:
    std::string text;
    kit::Align align;
    Color colour = colours::dimText;
    float size = 11.5f;
    bool bold = false;
};

// A sample menu: "Import audio file..." (importMenuItem), "(none)" (noneItem), then the library by category (user
// samples under "User - <category>"); library entry i = id i + 2.
inline constexpr int importMenuItem = 999999;
inline constexpr int severalMenuItem = 999998;   // 1.12.0, a drum voice: "Several sounds in this voice..."
void fillSampleMenu (kit::ComboBox&, const std::vector<SampleInfo>& library, int noneItem, bool drum = false);

// The preset menu, one sub-menu per genre (0.57.0), the current preset's genre ticked (0.58.0). Item id = preset index +
// idOffset; withNone adds "(none)" as id 1.
void fillPresetMenu (kit::ComboBox&, int idOffset, int current, bool withNone);
int presetGroupOf (int preset);

// What the bass plays, in short ("Fretless Flats Extra", "Synth Saw").
std::string bassSoundName (const Context&);

// A button in the window's style: lit amber (black text) when its toggle state is on.
void styleButton (kit::TextButton&);
} // namespace jung::window
