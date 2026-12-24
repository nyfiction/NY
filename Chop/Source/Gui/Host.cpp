#include "Host.h"
#include <algorithm>
#include <chrono>

namespace sc::gui
{
namespace
{
    double now()
    {
        using namespace std::chrono;
        return duration<double> (steady_clock::now().time_since_epoch()).count();
    }
    constexpr double tipDelay = 0.7;
    constexpr float tipMaxWidth = 340, tipPad = 8;
    Type tipType() { return Type::plain (12.0f); }
}

// the tooltip: a small card, wrapped to at most tipMaxWidth
class WindowHost::Tip final : public Widget
{
public:
    std::string text;
    void draw (Canvas& g) override
    {
        const auto r = area();
        g.colour (look::field);
        g.fillRound (r, 6.0f);
        g.colour (look::controlLine);
        g.outlineRound (r.inset (0.5f), 6.0f, 1.0f);
        g.colour (look::softText);
        g.wrapped (text, r.inset (tipPad, tipPad - 2), tipType());
    }
    Box sizeFor() const
    {
        const auto lines = Canvas::lines (text, tipMaxWidth - 2 * tipPad, tipType());
        float w = 0;
        for (const auto& l : lines)
            w = std::max (w, Canvas::width (l, tipType()));
        return { 0, 0, std::ceil (w) + 2 * tipPad + 2, (float) lines.size() * Canvas::lineHeight (tipType()) + 2 * tipPad - 2 };
    }
};

WindowHost::WindowHost (Player& p) : view (p), tip (std::make_unique<Tip>())
{
    setBackgroundColour ({ look::background.r, look::background.g, look::background.b, 1.0f });
    setRootComponent (view);
    tip->show (false);
    view.add (*tip);
    setFocusedComponent (&view);
}

WindowHost::~WindowHost()
{
    view.removeChildComponent (*tip);
}

void WindowHost::resized()
{
    ComponentHost::resized();
    hideTip();
}

void WindowHost::hideTip()
{
    if (tip->shown())
        tip->show (false);
    pointing = nullptr;
    restingSince = 0;
}

void WindowHost::mouseMoved (const eacp::Graphics::MouseEvent& e)
{
    ComponentHost::mouseMoved (e);
    pointer = { e.pos.x, e.pos.y };
    // the nearest widget under the pointer that has a tip
    const Widget* found = nullptr;
    for (auto* c = view.getComponentAt (view.rootPointToLocal (pointer)); c != nullptr; c = c->getParentComponent())
        if (auto* w = dynamic_cast<const Widget*> (c); w != nullptr && ! w->tip().empty() && w != tip.get())
        {
            found = w;
            break;
        }
    if (found != pointing)
    {
        hideTip();
        pointing = found;
        restingSince = found != nullptr ? now() : 0;
    }
}

void WindowHost::tick()
{
    if (pointing == nullptr || tip->shown() || restingSince == 0 || now() - restingSince < tipDelay)
        return;
    tip->text = pointing->tip();
    auto box = tip->sizeFor();
    const auto at = view.rootPointToLocal (pointer);
    box.x = std::clamp (at.x + 12.0f, 4.0f, std::max (4.0f, view.getWidth() - box.w - 4.0f));
    box.y = at.y + 22.0f + box.h > view.getHeight() - 4.0f ? at.y - box.h - 8.0f : at.y + 22.0f;
    tip->place (box);
    tip->show (true);
    tip->toFront();
    tip->repaint();
}

void WindowHost::mouseDown (const eacp::Graphics::MouseEvent& e) { hideTip(); ComponentHost::mouseDown (e); }
void WindowHost::mouseExited (const eacp::Graphics::MouseEvent& e) { hideTip(); ComponentHost::mouseExited (e); }
void WindowHost::mouseWheel (const eacp::Graphics::MouseEvent& e) { hideTip(); ComponentHost::mouseWheel (e); }
// Inside a host, a key the window doesn't keep goes on to the host. While a sheet, the Record panel or a card is open
// every key stays here (as before: the Write sheet's name field types).
void WindowHost::keyDown (const eacp::Graphics::KeyEvent& e)
{
    hideTip();
    if (! passToHost || (view.modalOpen() && ! view.onlyAboutOpen()))
        return ComponentHost::keyDown (e);
    if (! view.keyDown (e) && ! passToHost (e))
        passKeyOn();
}

void WindowHost::keyUp (const eacp::Graphics::KeyEvent& e)
{
    if (! passToHost || (view.modalOpen() && ! view.onlyAboutOpen()))
        return ComponentHost::keyUp (e);
    if (! view.keyUp (e) && ! passToHost (e))
        passKeyOn();
}
} // namespace sc::gui
