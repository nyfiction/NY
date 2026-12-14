#pragma once
// The colour picker (the owner, 2026-12-13), for a text's letters or its background: a saturation / brightness
// square and a hue bar, the colour's hex code, Pick (the Mac's loupe: a click anywhere on the screen, the picture
// included, takes that colour) and, for a background, None (transparent). Changes apply as they're made.
#include "App.h"
#include <optional>

namespace wuvi
{
class ColourPicker : public ui::Component
{
public:
    ColourPicker();
    // Shows a colour (none: the background's "None"); `allowNone`: the None button (backgrounds)
    void show (std::optional<Rgba>, bool allowNone);
    std::function<void (std::optional<Rgba>)> onChange;
    std::function<void()> onClose;
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    static constexpr float width = 300, height = 236;
private:
    double hue = 0, sat = 0, val = 1;
    bool none = false;
    enum class Grab { nothing, square, bar } grab = Grab::nothing;
    eacp::Graphics::Image square, bar;
    double squareHue = -1;
    ui::TextField hex;
    ui::TextButton pick { "Pick" }, noneButton { "None" }, close { "\xC3\x97" };
    ui::Box squareBox() const;
    ui::Box barBox() const;
    Rgba colour() const;
    void setColour (const Rgba&);
    void changed();
    void drawImages();
    void at (ui::Point);
};
} // namespace wuvi
