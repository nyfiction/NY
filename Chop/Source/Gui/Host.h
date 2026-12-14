#pragma once
// The window (2.1.0): one eacp ComponentHost - a GPU-drawn native view - with MainView as its root component. The AU
// editor's view and the app's window are this. It also shows the widgets' tooltips (eacp's components have none):
// after the pointer rests 0.7 s on a widget with a tip, a small card in Chop's look beside it, gone on any click, key
// or move off.
#include "MainView.h"
#include <eacp/Core/Threads/Timer.h>
#include <functional>

namespace sc::gui
{
class WindowHost final : public eacp::UI::ComponentHost
{
public:
    explicit WindowHost (Player&);
    ~WindowHost() override;
    MainView& main() { return view; }

    void resized() override;
    void mouseMoved (const eacp::Graphics::MouseEvent&) override;
    void mouseDown (const eacp::Graphics::MouseEvent&) override;
    void mouseExited (const eacp::Graphics::MouseEvent&) override;
    void mouseWheel (const eacp::Graphics::MouseEvent&) override;
    void keyDown (const eacp::Graphics::KeyEvent&) override;
    void keyUp (const eacp::Graphics::KeyEvent&) override;

    // 2.20.1 (the owner): inside a music app, the keys the window doesn't use go on to the host (its transport, its
    // shortcuts). Set by the plug-in's editor when it is in a host; true when the host took the key. Unset (the app,
    // the web page): keys the window doesn't use are let go as before.
    std::function<bool (const eacp::Graphics::KeyEvent&)> passToHost;

private:
    class Tip;
    void hideTip();
    void tick();

    MainView view;
    std::unique_ptr<Tip> tip;
    const Widget* pointing = nullptr;   // the widget whose tip is waiting or shown
    eacp::UI::Point pointer;
    double restingSince = 0;
    eacp::Threads::Timer timer { [this] { tick(); }, 100 };
};
} // namespace sc::gui
