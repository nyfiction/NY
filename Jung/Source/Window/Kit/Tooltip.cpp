#include "Tooltip.h"
#include <cmath>

namespace jung::kit
{
namespace
{
    Font tipFont() { return uiFont (12.0f / 1.19f); }
    constexpr float maxWidth = 320.0f, padX = 9.0f, lineH = 16.0f;
}

TooltipLayer::TooltipLayer()
{
    setInterceptsMouseClicks (false);
    setVisible (false);
}

void TooltipLayer::hovered (Component& c)
{
    if (valueMode)
        return;
    setVisible (false);
    waitingFor = &c;
    stopTimer();
    if (! c.getTooltip().empty())
        startTimer (650);
}

void TooltipLayer::unhovered (Component& c)
{
    if (valueMode || waitingFor != &c)
        return;
    stopTimer();
    setVisible (false);
    waitingFor = nullptr;
}

void TooltipLayer::timerCallback()
{
    stopTimer();
    if (waitingFor == nullptr || waitingFor->getTooltip().empty() || getParentComponent() == nullptr)
        return;
    text = waitingFor->getTooltip();
    const float wide = textWidth (text, tipFont());
    const float w = std::min (maxWidth, wide + 2 * padX);
    const int lines = std::max (1, (int) std::ceil (wide / (maxWidth - 2 * padX)));
    placeNear (*waitingFor, w, 10.0f + lineH * (float) lines);
}

void TooltipLayer::showValue (Component& near, const std::string& value)
{
    stopTimer();
    valueMode = true;
    text = value;
    placeNear (near, textWidth (text, tipFont()) + 2 * padX, 22.0f);
}

void TooltipLayer::hideValue()
{
    valueMode = false;
    setVisible (false);
}

void TooltipLayer::placeNear (Component& c, float w, float h)
{
    // c's box in this layer's coordinates (both under the same root)
    Box r = c.getLocalBox();
    for (eacp::UI::Component* p = &c; p != nullptr && p != getParentComponent(); p = p->getParentComponent())
        if (auto* k = dynamic_cast<Component*> (p))
        {
            const auto b = k->getBox();
            r.x += b.x;
            r.y += b.y;
        }
    float x = std::clamp (r.getCentreX() - w * 0.5f, 4.0f, getWidth() - w - 4.0f);
    float y = r.getBottom() + 4.0f;
    if (y + h > getHeight() - 4.0f)
        y = r.y - h - 4.0f;
    bubble = { x, y, w, h };
    setVisible (true);
    toFront();
    repaint();
}

void TooltipLayer::paint (Painter& g)
{
    g.setColour (background);
    g.fillRoundedRect (bubble, 4.0f);
    g.setColour (border);
    g.drawRoundedRect (bubble.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (textColour);
    g.setFont (tipFont());
    if (valueMode)
        g.drawText (text, bubble, Align::centred, false);
    else
        g.drawWrapped (text, bubble.reduced (padX, 5.0f));
}
} // namespace jung::kit
