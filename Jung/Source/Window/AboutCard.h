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
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    bool bassPlugin = false;   // JungBass's card (1.11.0)
    Box card() const;
    Box closeBox() const;
    // The credits' links (the owner, 2026-12-24, every NY app): the name opens niryaniv.com, "here" the apps page
    Box nameBox() const { return nameArea; }
    Box hereBox() const { return hereArea; }
    static constexpr const char* siteUrl = "https://niryaniv.com/";
    static constexpr const char* appsUrl = "https://niryaniv.com/apps/";
    static std::function<void (const std::string&)> opener;   // tests: gets the address instead of the browser

private:
    void openLink (const char* url);
    mutable Box nameArea, hereArea;   // set by paint (the text's real width); before that, close estimates
    void layoutLinks() const;
};

// The NY | JUNG mark and version in the top bar, as one invisible button (the window paints the mark itself)
class LogoButton final : public kit::Component
{
public:
    LogoButton() { setTooltip ("About Jung"); setMouseCursor (eacp::Graphics::MouseCursor::PointingHand); }
    std::function<void()> onClick;
    void mouseUp (const kit::Mouse& m) override { if (getLocalBox().contains (m.position) && onClick) onClick(); }
};

// 1.7.1 (the owner, 2026-12-22: in every NY app and plug-in): a tiny "?" in the footer's corner that opens the Getting
// Started guide (Libs/GuideButton: the installed PDF, else the download page), drawn in Jung's own look.
class GuideHelpButton final : public kit::Component
{
public:
    GuideHelpButton() { setTooltip ("Getting Started guide"); }
    std::function<void()> onClick;   // default: ny::openGuide ("Jung", "jung-releases"); tests replace it
    void paint (Painter& g) override;
    void mouseUp (const kit::Mouse& m) override;
    void mouseEnter (const kit::Mouse&) override { over = true; repaint(); }
    void mouseExit (const kit::Mouse&) override { over = false; repaint(); }

private:
    bool over = false;
};
} // namespace jung::window
