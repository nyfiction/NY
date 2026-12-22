#include "KeyRoute.h"

namespace jung::window
{
bool offerKey (eacp::UI::ComponentHost& host, const eacp::Graphics::KeyEvent& key, bool down)
{
    auto* target = host.getFocusedComponent();
    if (target == nullptr || ! target->isShowing())
        target = host.getRootComponent();

    for (auto* c = target; c != nullptr; c = c->getParentComponent())
        if (down ? c->keyDown (key) : c->keyUp (key))
            return true;
    return false;
}
} // namespace jung::window
