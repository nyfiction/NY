#pragma once
// Wuv's widgets on the UI kit (0.45.0): labels, buttons, check boxes, choice boxes, sliders, text fields and pop-up
// menus, drawn in Wuv's dark look (the colours of the mockup; Theme.h). Text editing itself is eacp's TextEditor.
#include "Kit.h"

namespace wuvi::ui
{
// The colours the widgets use (the theme's, set once in Theme.cpp)
struct WidgetColours
{
    Color field = argb (0xff1a1d21), border = argb (0xff4a4f55), button = argb (0xff43474d), buttonOn = argb (0xff2b3e3d),
          text = argb (0xffe8eaed), textSoft = argb (0xffc9ccd1), muted = argb (0xff9a9fa6), faint = argb (0xff6e737a),
          accent = argb (0xff2fbfa5), accentLight = argb (0xff7fe3d0), menu = argb (0xff2a2c30), menuHighlightText = argb (0xff0d1013);
};
WidgetColours& widgetColours();

// The graphite look (2026-12-14): buttons softly raised (a faint gradient, a light top edge, a thin shadow), cards a
// little lighter at the top, wells (fields, the picture's background) sunken with a shadow along their top edge
// A colour lighter (f > 1) or darker (f < 1) in proportion (eacp's brighter / darker add or take away a fixed amount)
inline Color shade (Color c, float f) { return { std::min (1.f, c.r * f), std::min (1.f, c.g * f), std::min (1.f, c.b * f), c.a }; }
void drawRaised (Painter&, Box, float radius, Color base, Color border, bool hover = false, bool down = false);
void drawCard (Painter&, Box, float radius, Color top, Color bottom, Color border);
void drawWell (Painter&, Box, float radius, Color fill, Color border);

class Label : public Component
{
public:
    explicit Label (std::string text = {});
    void setText (std::string t) { if (t != text) { text = std::move (t); repaint(); } }
    const std::string& getText() const { return text; }
    void setFont (const Font& f) { font = f; repaint(); }
    const Font& getFont() const { return font; }
    void setColour (Color c) { colour = c; repaint(); }
    void setJustification (Align a) { align = a; repaint(); }
    void setWrapping (bool w) { wraps = w; repaint(); }   // several lines (at spaces and newlines)
    void paint (Painter&) override;
private:
    std::string text;
    Font font;
    Color colour = widgetColours().textSoft;
    Align align = Align::left;
    bool wraps = false;
};

class TextButton : public Component
{
public:
    explicit TextButton (std::string text = {});
    void setButtonText (std::string t) { text = std::move (t); repaint(); }
    const std::string& getButtonText() const { return text; }
    void setToggleState (bool on) { if (toggled != on) { toggled = on; repaint(); } }
    bool getToggleState() const { return toggled; }
    void setClickingTogglesState (bool t) { clickToggles = t; }
    // colours: background off / on, text off / on (optional: else the theme's)
    void setColours (std::optional<Color> background, std::optional<Color> backgroundOn = {},
                     std::optional<Color> textColour = {}, std::optional<Color> textOn = {});
    void setFont (const Font& f) { font = f; repaint(); }
    enum Edge { left = 1, right = 2 };
    void setConnectedEdges (int edges) { connected = edges; repaint(); }   // flat sides where two buttons touch
    std::function<void()> onClick;
    void paint (Painter&) override;
    void mouseEnter (const Mouse&) override { over = true; repaint(); }
    void mouseExit (const Mouse&) override { over = false; repaint(); }
    void mouseDown (const Mouse&) override { down = true; repaint(); }
    void mouseUp (const Mouse&) override;
    bool keyPressed (const Key&) override;
    void click();   // as if clicked
protected:
    std::string text;
    bool toggled = false, clickToggles = false, over = false, down = false;
    std::optional<Color> bg, bgOn, fg, fgOn;
    std::optional<Font> font;
    int connected = 0;
};

// A TextButton drawn as a sliding switch (the graphite look): its text inside the track, the knob at the end it's
// switched to (on: right, the track lit in the accent; off: left). Clicks as a TextButton.
class SwitchButton : public TextButton
{
public:
    using TextButton::TextButton;
    void paint (Painter&) override;
};

// A small rotary control for a value -1..1 around 0 (the Look panel's brightness, contrast, hue, saturation; the
// owner, 2026-12-14): a ring of ticks lit from the top (0) toward the value, a dark cap with a light pointer, its
// label under it. Drag up / down to turn it (150 pt: the whole way); a double-click: back to 0.
class Knob : public Component
{
public:
    explicit Knob (std::string label = {}) : label (std::move (label)) {}
    void setValue (double v, bool notify = false);
    double getValue() const { return value; }
    std::function<void()> onValueChange;
    void paint (Painter&) override;
    void mouseDown (const Mouse&) override;
    void mouseDrag (const Mouse&) override;
    void mouseUp (const Mouse&) override { dragging = false; repaint(); }
    void mouseDoubleClick (const Mouse&) override { setValue (0, true); }
    Box labelBox() const;   // where its label is (for lining things up with it)
    bool isDragging() const { return dragging; }
    void setMaxDiameter (float d) { maxDiameter = d; repaint(); }   // (34 pt; a small one: less)
private:
    Box knobBox() const;
    std::string label;
    float maxDiameter = 34;
    double value = 0, dragFrom = 0;
    bool dragging = false;
};

class ToggleButton : public Component
{
public:
    explicit ToggleButton (std::string text = {});
    void setButtonText (std::string t) { text = std::move (t); repaint(); }
    void setToggleState (bool on) { if (state != on) { state = on; repaint(); } }
    bool getToggleState() const { return state; }
    std::function<void()> onClick;
    void paint (Painter&) override;
    void mouseUp (const Mouse&) override;
private:
    std::string text;
    bool state = false;
};

class PopupMenu;

// A pop-up choice of items with ids (> 0), section headings and separators
class ComboBox : public Component
{
public:
    ComboBox();
    void addItem (std::string text, int id, bool enabled = true);
    void addSectionHeading (std::string text);
    void addSeparator();
    void clear();
    int getNumItems() const;                  // the choosable items
    std::string getItemText (int index) const;
    int getItemId (int index) const;
    void setSelectedId (int id, bool notify = false);   // 0 = nothing chosen
    int getSelectedId() const { return selected; }
    std::string getText() const;
    void setText (std::string t) { custom = std::move (t); selected = 0; repaint(); }   // shown with nothing chosen
    void setTextWhenNothingSelected (std::string t) { empty = std::move (t); repaint(); }
    void setFont (const Font& f) { font = f; repaint(); }
    std::function<void()> onChange;
    void showPopup();
    void paint (Painter&) override;
    void mouseDown (const Mouse&) override { showPopup(); }
private:
    struct Item { std::string text; int id = 0; bool enabled = true, heading = false, separator = false; };
    std::vector<Item> items;
    int selected = 0;
    std::string empty, custom;
    std::optional<Font> font;
};

// A horizontal slider with its value as text on the right (click the text to type one)
class Slider : public Component
{
public:
    Slider();
    ~Slider() override;
    void setRange (double min, double max, double interval = 0);
    void setSkewFromMidPoint (double mid);   // that value sits in the middle of the track
    void setValue (double v, bool notify = false);
    double getValue() const { return value; }
    void setDefault (double v) { def = v; }   // a double-click goes back to it
    void setTextBoxWidth (float w) { textW = w; resized(); }
    std::function<std::string (double)> textFromValue;   // default: the number
    std::function<double (const std::string&)> valueFromText;
    std::function<void()> onValueChange, onDragStart, onDragEnd;
    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const Mouse&) override;
    void mouseDrag (const Mouse&) override;
    void mouseUp (const Mouse&) override;
    void mouseDoubleClick (const Mouse&) override;
    double proportionOf (double v) const;
    double valueOf (double proportion) const;
private:
    double min = 0, max = 1, interval = 0, value = 0, skew = 1;
    std::optional<double> def;
    float textW = 64;
    bool dragging = false;
    Box track() const;
    Box textArea() const;
    std::string shownText() const;
    struct Typing;
    std::unique_ptr<Typing> typing;
    void startTyping();
};

// One line of editable text (eacp's TextEditor inside, in Wuv's colours)
class TextField : public Component
{
public:
    explicit TextField (std::string text = {});
    void setText (std::string t, bool notify = false);
    std::string getText() const;
    void setPlaceholder (std::string p);
    void setReadOnly (bool);
    void setFont (const Font&);
    void setTextColour (Color);
    void selectAll();
    void focus();
    bool hasFocus() const;
    std::function<void()> onTextChange, onReturnKey, onEscapeKey, onFocusLost;
    void resized() override;
    void paint (Painter&) override;
private:
    eacp::UI::TextEditor editor;
};

bool anyMenuOpen();   // (a native view over the window would cover it)

// A pop-up menu (in the window; its items run actions, or report their ids)
class PopupMenu
{
public:
    PopupMenu();
    void addItem (int id, std::string text, bool enabled = true, bool ticked = false);
    void addItem (std::string text, std::function<void()> action, bool enabled = true, bool ticked = false);
    void addSeparator();
    void addSectionHeader (std::string text);
    void addSubMenu (std::string text, PopupMenu sub, bool enabled = true);
    bool isEmpty() const;
    // Shows it under `target` (or at the mouse); onResult gets the chosen id (0 = dismissed; items with actions
    // run them instead)
    void showUnder (Component& target, std::function<void (int)> onResult = {});
    void showAtMouse (Component& target, const Mouse&, std::function<void (int)> onResult = {});
    eacp::UI::PopupMenu& raw() { return *menu; }
private:
    std::shared_ptr<eacp::UI::PopupMenu> menu;
    void show (Component& target, Box anchor, std::function<void (int)> onResult);
};
} // namespace wuvi::ui
