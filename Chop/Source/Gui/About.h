#pragma once
// About Chop (2.0.1): who made Chop and what it is built with, drawn in Chop's own look and shown inside the window
// over the dimmed rest, like the Write sheet (so it opens the same way in the app and inside a host). Its credits
// are the same as docs/credits.txt (the installer's "Credits and Licenses.txt"): keep the two in step.
#include "Widgets.h"
#include <functional>

namespace sc::gui
{
void drawIcon (Canvas&, Box);   // the icon (1.0.1's design), in a square box

// the icon alone, as a component (the app's --icon renders it to a PNG)
class IconView final : public Widget
{
public:
    void draw (Canvas& g) override { drawIcon (g, area()); }
};

class AboutPanel final : public Widget
{
public:
    AboutPanel();

    std::function<void()> onClose;

    void draw (Canvas&) override;
    void resized() override;
    bool key (const KeyEvent&);   // Return / Escape close
    void mouseUp (const MouseEvent&) override;   // the web: the licences line opens their file

    static constexpr int width = 600, height = 570;

private:
    Button closeButton { "Close" };
    Box licencesBox() const;
};
} // namespace sc::gui
