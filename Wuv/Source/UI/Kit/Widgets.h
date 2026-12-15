#pragma once
// Wuv's widgets on the UI kit (0.45.0): labels, buttons, check boxes, choice boxes, sliders, text fields and pop-up
// menus, drawn in Wuv's dark look (the colours of the mockup; Theme.h). Text editing itself is eacp's TextEditor.
#include "Kit.h"

namespace wuv::ui
{
// The colours the widgets use (the theme's, set once in Theme.cpp)
struct WidgetColours
{
    Color field = argb (0xff15171b), border = argb (0xff2c3037), button = argb (0xff24272d), buttonOn = argb (0xff2b3a3f),
          text = argb (0xffe8ebef), textSoft = argb (0xffc9ced6), muted = argb (0xff9aa1ab), faint = argb (0xff6b727c),
          accent = argb (0xff2fbfa5), accentLight = argb (0xff7fe3d0), menu = argb (0xff20232a), menuHighlightText = argb (0xff0d1013);
    Color cream = argb (0xffcdc6b6), creamText = argb (0xff1d1e22);   // 1.1.0: raised (hardware-style) buttons
    // (the owner: a greyed-out key looked too like Record's red) an unavailable key: dark grey, its text light grey
    Color keyOff = argb (0xff34353a), keyOffText = argb (0xffa3a6ad);
};
WidgetColours& widgetColours();

// 1.1.0 (the owner's new look). A raised hardware-style button: a dark lip under a top-lit face, a bright top edge.
// The lip sits inside the box (a shadow outside it would be cut off by the component's edge).
void paintRaised (Painter&, Box, Color face, float radius, bool over, bool down, bool enabled);
// A warm glass screen (behind the waveform, the Record window's graph): brighter in the middle, dark towards the
// corners, sunk into its frame by an inner shadow
void paintScreen (Painter&, Box, Color middle, Color edge, float radius);
// A window's frame (the owner's Record window design): a grey chassis, a dark panel set into it above the footer
// (where the window's keys sit, on the chassis); footerHeight 0 = the panel fills the window inside a thin rim.
// Returns the panel.
Box paintChassis (Painter&, Box, float footerHeight);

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
    // 1.1.0: a raised key in its own colour (as the cream ones; the Record button is red)
    void setRaised (Color face, Color textColour) { bg = face; fg = textColour; raised = true; repaint(); }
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
    bool raised = false;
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
    // 1.1.0 (the owner): a 1970s-style knob instead of a bar - the value under it, drag up / down to turn it
    void setKnobStyle (bool k) { knob = k; resized(); repaint(); }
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
    bool dragging = false, knob = false;
    double dragFrom = 0;   // (a knob turns by how far the mouse moves, from where it was)
    float dragY = 0;
    Box track() const;
    Box knobArea() const;
    void paintKnob (Painter&);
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
} // namespace wuv::ui
