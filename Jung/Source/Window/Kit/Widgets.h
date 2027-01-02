#pragma once
// The kit's widgets (from the owner's Wuv, 0.45.0): labels, buttons, choice boxes, text fields and
// pop-up menus, drawn in Jung's look (Mug Synth's palette, 0.65.0). Text editing itself is eacp's TextEditor.
#include "Kit.h"

namespace jung::kit
{
// The colours the widgets use (Jung's palette)
struct WidgetColours
{
    Color field = argb (0xff0e0e0d), border = argb (0xff3a3e41), button = argb (0xff0e0e0d), buttonOn = argb (0xfff2a33a),
          text = argb (0xffece5d3), textSoft = argb (0xffece5d3), muted = argb (0xff9d968a), faint = argb (0xff6f6a61),
          accent = argb (0xfff2a33a), accentLight = argb (0xff000000), menu = argb (0xff1b1e20), menuHighlightText = argb (0xffffffff);
};
WidgetColours& widgetColours();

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
    enum Edge { left = 1, right = 2, top = 4, bottom = 8 };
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

class PopupMenu;

// A pop-up choice of items with ids (> 0), section headings and separators
class ComboBox : public Component
{
public:
    ComboBox();
    void addItem (std::string text, int id, bool enabled = true);
    void addSectionHeading (std::string text);
    void addSeparator();
    // A sub-menu of items (ids > 0, chosen like any item); ticked = drawn with a tick (it holds the choice, say)
    void addSubMenu (std::string text, std::vector<std::pair<std::string, int>> items, bool ticked = false);
    void clear();
    int getNumItems() const;                  // the choosable items (top level)
    std::string getItemText (int index) const;
    int getItemId (int index) const;
    void setSelectedId (int id, bool notify = false);   // 0 = nothing chosen
    int getSelectedId() const { return selected; }
    std::string getText() const;
    void setText (std::string t) { custom = std::move (t); selected = 0; repaint(); }   // shown with nothing chosen
    void setTextWhenNothingSelected (std::string t) { empty = std::move (t); repaint(); }
    void setFont (const Font& f) { font = f; repaint(); }
    void setTextColour (std::optional<Color> c) { textColour = c; repaint(); }
    std::function<void()> onChange;
    // Called before the pop-up is built (to fill it fresh), and instead of the default pop-up when set
    std::function<void()> onBeforePopup;
    std::function<void()> customPopup;
    bool isPopupOpen() const { return popupOpen; }
    void showPopup();
    void paint (Painter&) override;
    void mouseDown (const Mouse&) override { showPopup(); }
private:
    struct Item
    {
        std::string text; int id = 0; bool enabled = true, heading = false, separator = false, ticked = false;
        std::vector<std::pair<std::string, int>> sub;
    };
    std::vector<Item> items;
    int selected = 0;
    std::string empty, custom;
    std::optional<Font> font;
    std::optional<Color> textColour;
    bool popupOpen = false;
};

// One line of editable text (eacp's TextEditor inside, in Jung's colours)
class TextField : public Component
{
public:
    explicit TextField (std::string text = {});
    void setText (std::string t, bool notify = false);
    std::string getText() const;
    void setPlaceholder (std::string p);
    void setReadOnly (bool);
    // Disabled = dimmed and read-only (eacp's editor inside isn't a kit component, so the kit's enabled state alone
    // wouldn't stop typing)
    void setEnabled (bool);
    void setFont (const Font&);
    void selectAll();
    void focus();
    bool hasFocus() const;
    std::function<void()> onTextChange, onReturnKey, onEscapeKey, onFocusLost;
    void resized() override;
    void paint (Painter&) override;
private:
    eacp::UI::TextEditor editor;
    bool readOnly = false;
};

// Whether this is a menu that is open (what has the keyboard while one is)
bool isOpenMenu (const eacp::UI::Component* c);

// A pop-up menu (in the window; its items run actions, or report their ids)
class PopupMenu
{
public:
    PopupMenu();
    void addItem (int id, std::string text, bool enabled = true, bool ticked = false);
    void addItem (std::string text, std::function<void()> action, bool enabled = true, bool ticked = false);
    void addSeparator();
    void addSectionHeader (std::string text);
    void addSubMenu (std::string text, PopupMenu sub, bool enabled = true, bool ticked = false);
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
} // namespace jung::kit
