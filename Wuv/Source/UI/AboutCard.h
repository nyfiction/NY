#pragma once
// About Wuv (0.46.0): a card laid over the main window, in Wuv's own colours, instead of macOS's plain About panel.
// The Wuv menu's "About Wuv" shows it; a click outside the card, its x, or Esc closes it.
#include "Theme.h"
#include <eacp/Graphics/Image/Image.h>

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
    bool keyPressed (const ui::Key&) override;

private:
    ui::Box card() const;
    ui::Box closeBox() const;
    eacp::Graphics::Image icon;
};
} // namespace wuv
