// Chop's controls (1.3.0; 2.1.0 on eacp's component UI): each an eacp::UI::Component that draws itself with Canvas
// in the Studio Hardware look. Widget is the base (draw, its area, active / greyed, a tooltip); the rest are the
// few kinds the window needs. Menus are eacp's PopupMenu in Chop's colours, the text field eacp's TextEditor.

#pragma once

#include "Platform.h"

#include "Canvas.h"
#include "Look.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sc::gui
{
using MouseEvent = eacp::UI::MouseEvent;
using KeyEvent = eacp::UI::KeyEvent;
namespace KeyCode = eacp::UI::KeyCode;

class Widget : public eacp::UI::Component
{
public:
    Widget();
    ~Widget() override;
    void paint (eacp::UI::Graphics&) override;
    virtual void draw (Canvas&) {}

    Box area() const;                 // its own size, at 0, 0
    void place (Box);                 // where it sits in its parent
    Box placed() const;               // that
    void setActive (bool);            // false: greyed and deaf to the mouse
    bool active() const { return activeFlag; }
    void setTip (const std::string& t) { tipText = t; }   // shown by the window after a pause over it
    const std::string& tip() const { return tipText; }
    void show (bool on) { setVisible (on); }
    bool shown() const { return isVisible(); }
    void setFade (float a) { if (a != fade) { fade = a; repaint(); } }   // drawn at this opacity
    void add (eacp::UI::Component& child) { addChildComponent (child); }   // (keeps its shown / hidden state)

    // eacp's, under the names Chop's code uses
    void setHandlesMouseEvents (bool b) { setInterceptsMouseClicks (b); }
    void setGrabsFocusOnMouseDown (bool b) { setWantsKeyboardFocus (b); }
    bool isHovering() const { return isMouseOver(); }
    void focus() { grabKeyboardFocus(); }
    bool hasFocus() const { return hasKeyboardFocus(); }

protected:
    bool activeFlag = true;
    float fade = 1.0f;

private:
    friend class Canvas;
    std::vector<std::unique_ptr<eacp::UI::PathShape>> shapes;   // the Canvas's, reused slot by slot each paint
    size_t nextShape = 0;
    std::string tipText;
};

// a line (or a few) of text: drawn, with a tooltip of its own
class Caption : public Widget
{
public:
    std::string text;
    Rgb colour = look::text;
    Type type = Type::plain (13.0f);
    Align align = Align::left;
    float squeeze = 1.0f;   // one line squeezed down to this much of its width before it is cut
    int lines = 1;          // more: wrapped from the top
    void set (const std::string& t) { if (t != text) { text = t; repaint(); } }
    void setColour (Rgb c) { colour = c; repaint(); }
    void draw (Canvas& g) override
    {
        g.colour (colour);
        if (lines > 1)
            g.wrapped (text, area(), type, align, 1.0f, lines);
        else
            g.text (text, area(), type, align, squeeze);
    }
};

// a menu, shown with popUp
struct MenuItem
{
    int id = 0;                  // 0: a separator (or, with text, a line that can't be chosen)
    std::string text;
    bool enabled = true, ticked = false;
    std::vector<MenuItem> sub;   // a sub-menu (id unused)
    static MenuItem separator() { return {}; }
};
// shown under `box` (in `from`'s coordinates), in the window; `done` is told the chosen id, 0 for none
void popUp (Widget& from, Box box, const std::vector<MenuItem>&, float minWidth, std::function<void (int)> done);

// a push button; `toggle` buttons show an "on" state (segments and switches are drawn by Segmented)
class Button : public Widget
{
public:
    explicit Button (std::string text = {});
    std::string label;
    Rgb fillOff = look::control, fillOn = look::controlOn, textOff = look::text, textOn = look::text;
    bool on = false, outlined = true;
    std::function<void()> onClick;
    std::function<void (Canvas&, Box)> decorate;   // drawn over it (the Record dot)
    void setOn (bool v) { if (v != on) { on = v; repaint(); } }
    void setLabel (const std::string& t) { if (t != label) { label = t; repaint(); } }
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    float textSize = 0;   // 0: from the height

private:
    bool pressed = false;
};

// connected buttons, one of them on (the instrument, the voices, single / loop)
class Segmented : public Widget
{
public:
    explicit Segmented (std::vector<std::string> names);
    std::vector<std::string> names;
    std::vector<bool> enabled;           // per segment (default all)
    int selected = 0;
    bool amber = true;                   // "on" in amber (else a lighter grey)
    std::function<void (int)> onPick;    // a segment clicked (even the one already on)
    void select (int i) { if (i != selected) { selected = i; repaint(); } }
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent& e) override { mouseX = -1; repaint(); (void) e; }
    void mouseMove (const MouseEvent& e) override { mouseX = e.position.x; repaint(); }
    float textSize = 0;

private:
    int segmentAt (float x) const;
    float mouseX = -1;
};

// a tick box with its text
class TickBox : public Widget
{
public:
    explicit TickBox (std::string text = {});
    std::string label;
    bool on = false;
    Rgb textColour = look::softText;
    float textSize = 12.5f;
    std::function<void (bool)> onToggle;
    void setOn (bool v) { if (v != on) { on = v; repaint(); } }
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
};

// a menu button showing its choice
class ChoiceBox : public Widget
{
public:
    std::vector<MenuItem> items;
    int selectedId = 0;
    std::string placeholder;             // shown with nothing chosen
    Rgb textColour = look::text, background = look::field, edge = look::panelLine;
    float textSize = 0;                  // 0: from the height
    bool bold = true;
    std::function<void (int)> onPick;    // the user chose an item
    std::function<std::vector<MenuItem> (int& markedId)> menuToShow;   // instead of `items` (the PRESET menu)
    void setItems (std::vector<MenuItem> i) { items = std::move (i); repaint(); }
    void select (int id) { if (id != selectedId) { selectedId = id; repaint(); } }
    bool has (int id) const;
    std::string textOf (int id) const;
    bool menuOpen() const { return opened; }
    void openMenu();
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;

private:
    bool opened = false;
};

// a vertical slider (Envelope, Volume): the value 0..1 along its track; click or drag sets it, a double-click resets
class VSlider : public Widget
{
public:
    float value = 0;                     // 0..1
    Rgb trackColour = look::accent, capColour = look::text, backColour = look::panelLine;
    std::function<void (float)> onChange;
    std::function<void()> onDragStart, onDragEnd, onReset;
    void setValue (float v) { if (v != value) { value = v; repaint(); } }
    float trackTop() const { return 8.0f; }   // the track's ends (the cap's centre at 0 and 1)
    float trackBottom() const;
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void setFromY (float y);
    bool dragging = false;
};

// a knob (Effects): the value 0..1 around 270 degrees; dragging up or right turns it up, a double-click resets
class Knob : public Widget
{
public:
    float value = 0;
    bool bipolar = false;                // the arc from the middle (Tone)
    std::function<void (float)> onChange;
    std::function<void()> onDragStart, onDragEnd, onReset;
    void setValue (float v) { if (v != value) { value = v; repaint(); } }
    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

private:
    float startValue = 0;
    bool dragging = false;
};

// a one-line text field: eacp's TextEditor in Chop's frame (Return submits, Escape is the field's onEscape)
class TextField : public Widget
{
public:
    TextField();
    std::string text() const { return editor.getText(); }
    void setText (const std::string& t) { editor.setText (t); }
    void setPlaceholder (const std::string& t) { editor.setPlaceholder (t); }
    std::function<void (const std::string&)> onChange, onSubmit;
    std::function<void()> onEscape;
    void draw (Canvas&) override;
    void resized() override;

private:
    eacp::UI::TextEditor editor;
};

// --- questions and Finder ---
// a question with buttons (the first is the default); `done` is told the index pressed. eacp's alert: inside a
// Chop window it is that window's own card (MainView registers it), else the Mac's.
void ask (const std::string& title, const std::string& message, const std::vector<std::string>& buttons,
          std::function<void (int)> done = {}, bool warning = false);
void showInFinder (const std::string& path);   // the file selected in a Finder window
void openInFinder (const std::string& folder); // the folder opened
} // namespace sc::gui
