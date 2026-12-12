#pragma once
// The computer keys' map (2.14.0, the owner: "a small keyboard layout helper button (a question mark) ... in the small
// keyboard panel ... will open a modal display of the qwerty keys that can be used for playing"). Shown inside the
// window over the dimmed rest, like About; the keys still play while it is open (try them with the map in view), and
// the notes it names follow the octave and velocity as Z / X / C / V change them.
#include "Widgets.h"
#include <functional>

namespace sc::gui
{
class KeymapPanel final : public Widget
{
public:
    KeymapPanel();

    std::function<void()> onClose;
    void setState (int baseKey, int velocity);   // what A plays, the velocity

    void draw (Canvas&) override;
    void resized() override;
    bool key (const KeyEvent&);   // Return / Escape close (other keys: the window plays them)

    static constexpr int width = 680, height = 400;

private:
    Button closeButton { "Close" };
    int base = 48, velocity = 100;
};
} // namespace sc::gui
