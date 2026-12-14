#pragma once
// A window holding one Wuv component (0.45.0, on eacp): the main window, a dialog (Effect, Chain, Record ...), a
// floating tool window. The close button calls onClose (the owner decides: ask about unsaved files, or close).
// A dialog can be modal: while it is open, the other windows ignore the mouse and keys (it comes to the front if
// one is clicked). Tooltips show after the pointer rests on a component that has one.
// snapshot() draws a component into a PNG with no window at all (--snapshot).
#include "Kit.h"
#include <filesystem>

namespace wuvi::ui
{
struct WindowSpec
{
    std::string title = "Wuvi";
    float width = 640, height = 400;
    float minWidth = 0, minHeight = 0;
    bool resizable = false;
    bool primary = false;    // the app's main window
    bool utility = false;    // a small floating panel (title bar a little thinner)
    bool modal = false;
    Color background = argb (0xff1b1d22);
};

class Window
{
public:
    // The window shows `content` (not owned: the caller keeps it alive while the window exists)
    Window (Component& content, const WindowSpec&);
    ~Window();
    Window (const Window&) = delete;
    Window& operator= (const Window&) = delete;

    static Window* of (const eacp::UI::ComponentHost*);   // the window a component is shown in, if any

    void setTitle (const std::string&);
    void setVisible (bool);
    bool isVisible();
    void toFront();
    void centre();                               // on the screen (or over the main window, for a dialog)
    void setContentSize (float w, float h);      // the content's size (the window follows)
    Box getFrame() const;                        // position and content size, in screen points
    void setFrame (const Box&);
    // "x y w h" (screen points), for the settings; restore() ignores one that is off every screen
    std::string stateString() const;
    void restoreState (const std::string&);
    Component& getContent() { return content; }
    eacp::Graphics::Window& native() { return *window; }
    eacp::UI::ComponentHost& componentHost();

    std::function<void()> onClose;    // the close button (default: nothing happens - the owner must close it)

    // Keys no component took (after the focused one and its parents)
    std::function<bool (const Key&)> onUnhandledKey;

    // used by Component (tooltips)
    void hovered (Component*);
    void unhovered (Component*);

    static bool anyModalOpen();

private:
    struct Host;
    struct Tip;
    Component& content;
    WindowSpec spec;
    std::unique_ptr<Host> host;
    std::unique_ptr<eacp::Graphics::Window> window;
    std::unique_ptr<Tip> tip;
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
};

// Draws `component` at its current size into a PNG (scale 2 = Retina pixels); nothing appears on screen.
// It is placed in a host of its own for the duration and put back where it was after.
bool snapshot (Component&, const std::filesystem::path& png, float scale = 2.0f);
// The same, into an image (for composing several into one picture)
eacp::Graphics::Image renderImage (Component&, float scale = 2.0f);
} // namespace wuvi::ui
