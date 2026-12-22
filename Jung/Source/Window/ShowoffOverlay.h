// Showoff (0.58.0): the card the window shows for 2 seconds when SHOWOFF is on (Source/Showoff.h decides what).
// A dimmed window, a rounded card that pops in, a line drawing, a big bold title and one line under it, then a
// fade. It never takes a click: the player keeps playing and the window keeps working underneath. A new message
// replaces the one showing. (1.1.0: on eacp.)

#pragma once

#include "Look.h"
#include "../Showoff.h"

#include <string>
#include <string_view>

namespace jung::window
{
// Drawing helpers the two Showoff layers share.
namespace showoffdraw
{
    // Helvetica Neue at a line height on the layout (as font() measures the system font).
    kit::Font helvetica (float height, bool bold);

    // Text fitted into a box (unscaled layout units): wrapped at spaces into up to maxLines lines, the font shrunk
    // from `height` until it fits (to 0.7 of it at least; then the last line is cut with "..."). `vertical` is
    // Align::topLeft, Align::left (centred) or Align::bottomLeft; `horizontal` Align::left, centred or right.
    // The whole block is then drawn scaled by `scale` about `centre` (1 = as laid out).
    void drawFitted (Painter&, std::string_view text, const Box& area, float height, bool bold, int maxLines,
                     kit::Align vertical, kit::Align horizontal = kit::Align::left,
                     float scale = 1.0f, kit::Point centre = {});

    // The transform that fits a path's bounds into a box, keeping its proportions, centred.
    eacp::GPUWidgets::AffineTransform fitInto (const kit::PathBuilder&, const Box& area);

    // A soft shadow under a rounded box (layout units), in a colour.
    void dropShadow (Painter&, const Box& box, float cornerRadius, float offsetY, float blur, Color colour);
}

class ShowoffOverlay final : public kit::Component, private kit::Timer
{
public:
    static constexpr double durationMs = 2000.0;

    ShowoffOverlay();
    void show (const showoff::Message& m);
    bool isShowing() const { return startMs > 0.0; }
    const showoff::Message& current() const { return message; }
    void setFrozenAt (double ms);   // tests: draw the card at this moment (no animation)

    void paint (Painter&) override;

    // The line drawing for an icon, in a 100 x 100 box (strokes, no fills), for the card and the tests.
    static kit::PathBuilder iconPath (showoff::Icon icon);
    static Color iconColourFor (showoff::Icon icon);   // 0.65.0: also for Showoff 2's message strip

private:
    void timerCallback() override;
    double elapsed() const;

    showoff::Message message;
    double startMs = 0.0, frozenMs = -1.0;
};
} // namespace jung::window
