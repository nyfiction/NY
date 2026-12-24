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

    static constexpr int width = 600;
    static int height();   // (the credits' count decides)
    Box nameBoxForTest() const { return nameLink.placed(); }
    Box moreBoxForTest() const { return moreButton.placed(); }

private:
    // the owner, for every app's credits: the maker's name opens niryaniv.com, and a last line leads to the other apps
    struct NameLink final : Widget
    {
        NameLink();
        void draw (Canvas&) override;
        void mouseDown (const MouseEvent&) override {}
        void mouseUp (const MouseEvent&) override;
        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
    };
    Button closeButton { "Close" };
    NameLink nameLink;
    Button moreButton { "here" };
    Box moreBox;   // the words before the button
    Box licencesBox() const;
};
} // namespace sc::gui
