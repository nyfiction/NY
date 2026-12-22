#pragma once
// Tooltips (and a live value) for a component tree that isn't in a kit Window, e.g. a plug-in's view (1.1.0). The root
// owns a TooltipLayer as its top child and returns it from tipHost(); a component's tooltip then shows after the pointer
// rests on it, under it (or above, near the bottom).
#include "Kit.h"

namespace jung::kit
{
class TooltipLayer final : public Component, public TipHost, private Timer
{
public:
    TooltipLayer();
    void hovered (Component&) override;
    void unhovered (Component&) override;
    void showValue (Component& near, const std::string& text) override;
    void hideValue() override;
    void paint (Painter&) override;

    // colours (the root's look)
    Color background = argb (0xff1b1e20), border = argb (0xff3a3e41), textColour = argb (0xffece5d3);
    std::string shownText() const { return isVisible() ? text : std::string(); }   // tests

private:
    void timerCallback() override;
    void placeNear (Component&, float width, float height);
    Component* waitingFor = nullptr;
    std::string text;
    Box bubble;
    bool valueMode = false;
};
} // namespace jung::kit
