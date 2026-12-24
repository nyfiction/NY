#pragma once
// Wuvi's credits (the owner, 2026-12-24: every NY app has them): a click on the NY | wuvi title opens a card over the
// window: the name, the version, who made it, what it is built with, the licence texts (scrolled), and the way to Nir's
// other apps. The x, Escape or a click outside closes it. Nothing here touches the engine: a take goes on under it.
#include "App.h"

namespace wuvi
{
// The title in the top bar, as something to click (TopBar draws it)
class TitleKey : public ui::Component
{
public:
    TitleKey();
    std::function<void()> onClick;
    void mouseUp (const ui::Mouse& m) override { if (getLocalBox().contains (m.position) && onClick) onClick(); }
};

class Credits : public ui::Component
{
public:
    Credits();
    void open();
    void close() { setVisible (false); }
    // A check: clicks and scrolls as the mouse does; `openAgain` opens it from the title
    bool tryIt (const std::function<bool()>& openAgain);
    static inline bool onlySay = false;   // (checks: links are printed, not opened)

    void paint (ui::Painter&) override;
    void resized() override;
    bool keyPressed (const ui::Key&) override;   // (Escape; the rest goes on to the window's commands)
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const ui::Mouse&) override;

private:
    enum class Hit { none, outside, close, name, here, bar };
    Hit hitAt (ui::Point) const;
    ui::Box card() const, closeBox() const, nameBox() const, hereBox() const, licenceBox() const, barBox() const;
    float overflow() const;
    void scrollTo (float);
    std::vector<std::string> lines;   // the licence texts, long lines folded to the box's width
    int foldedAt = 0;
    float scroll = 0, grabbedScroll = 0;
    Hit over = Hit::none, pressed = Hit::none;
};
} // namespace wuvi
