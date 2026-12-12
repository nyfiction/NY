// About Jung (1.1.1): a card laid over the window, in Jung's own look (the top bar's NY | JUNG mark, a hairline of the
// nine voices' colours, amber captions, cream text), as Mug Synth's and Wuv's About cards are in theirs. A click on the
// JUNG name in the top bar opens it; a click outside the card, its x, Esc or Return closes it.

#pragma once

#include "Look.h"

namespace jung::window
{
class AboutCard final : public kit::Component
{
public:
    AboutCard();
    void show();
    void hide();
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    Box card() const;
    Box closeBox() const;
};

// The NY | JUNG mark and version in the top bar, as one invisible button (the window paints the mark itself)
class LogoButton final : public kit::Component
{
public:
    LogoButton() { setTooltip ("About Jung"); }
    std::function<void()> onClick;
    void mouseUp (const kit::Mouse& m) override { if (getLocalBox().contains (m.position) && onClick) onClick(); }
};
} // namespace jung::window
