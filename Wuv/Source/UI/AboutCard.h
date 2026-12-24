#pragma once
// About Wuv (0.46.0): a card laid over the main window, in Wuv's own colours, instead of macOS's plain About panel.
// The Wuv menu's "About Wuv" shows it; a click outside the card, its x, or Esc closes it.
// 1.3.4 (the owner, in every NY app's credits): "Nir Yaniv" and the "here" key open his site and his apps page in the browser.
#include "Theme.h"
#include <eacp/Graphics/Image/Image.h>
#include <functional>
#include <string>

namespace wuv
{
class AboutCard final : public ui::Component
{
public:
    AboutCard();
    void show();          // comes to the front (its parent keeps it as big as itself)
    void hide();
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;
    bool keyPressed (const ui::Key&) override;

    enum class Link { none, site, apps };
    ui::Box linkBox (Link) const;                              // what a click has to hit
    static std::function<void (const std::string&)> opener;    // tests: gets the address instead of the browser

private:
    ui::Box card() const;
    ui::Box closeBox() const;
    ui::Box nameBox() const;   // "Nir Yaniv", as drawn
    ui::Box hereBox() const;   // the "here" key
    Link linkAt (ui::Point) const;
    void setOver (Link);
    Link over = Link::none, pressed = Link::none;
    eacp::Graphics::Image icon;
};
} // namespace wuv
