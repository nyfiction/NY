#include "KeyRoute.h"
#include "Kit/Widgets.h"

namespace jung::window
{
namespace
{
// 1.12.0 (the owner: an open menu kept the space bar from Logic): eacp's menus also take the space bar (as Return), Delete (as
// Esc), Home, End and the keypad's Enter. Here a menu has the arrows, Return and Esc, without modifiers; the rest is the host's.
bool isForMenu (const eacp::Graphics::KeyEvent& key)
{
    namespace kc = eacp::Graphics::KeyCode;
    if (key.modifiers.command || key.modifiers.control || key.modifiers.alt || key.modifiers.shift)
        return false;
    return key.keyCode == kc::UpArrow || key.keyCode == kc::DownArrow || key.keyCode == kc::LeftArrow || key.keyCode == kc::RightArrow
        || key.keyCode == kc::Return || key.keyCode == kc::Escape;
}
} // namespace

bool offerKey (eacp::UI::ComponentHost& host, const eacp::Graphics::KeyEvent& key, bool down)
{
    auto* target = host.getFocusedComponent();
    if (target == nullptr || ! target->isShowing())
        target = host.getRootComponent();

    if (kit::isOpenMenu (target) && ! isForMenu (key))
        return false;

    for (auto* c = target; c != nullptr; c = c->getParentComponent())
        if (down ? c->keyDown (key) : c->keyUp (key))
            return true;
    return false;
}
} // namespace jung::window
