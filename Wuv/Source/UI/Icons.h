#pragma once
// Line icons (24 x 24 units, drawn as strokes, from the mockup). 0.45.0: on Wuv's UI kit (eacp).
#include "Kit/Kit.h"

namespace wuv
{
enum class Icon { open, save, undo, redo, cut, copy, paste, del, crop, silence, zoomIn, zoomOut, zoomSel, zoomFit,
                  marker, toStart, play, pause, stop, loop, record, chainEdit, viewWave, viewSpectro, viewSplit, snapZero,
                  breath };
// Draws the icon to fit `area`, stroked (or filled for transport shapes) in the current colour
void drawIcon (ui::Painter&, Icon, ui::Box area);

// A small square button showing an icon (toolbar / transport)
class IconButton : public ui::Component
{
public:
    IconButton (Icon i, const std::string& tip, bool round = false, bool primary = false);
    void setIcon (Icon i) { icon = i; repaint(); }
    void setToggleState (bool on) { if (toggled != on) { toggled = on; repaint(); } }
    bool getToggleState() const { return toggled; }
    void setClickingTogglesState (bool t) { clickToggles = t; }
    // (1.0.14, the owner) when on, drawn in the primary (Apply) button's colours instead of the toggled ones
    void setOnLooksPrimary (bool p) { onLooksPrimary = p; repaint(); }
    // (1.0.20, the owner) the plain buttons' fill and frame (as Normalize), at the icon button's own size
    void setFramed (bool f) { framed = f; repaint(); }
    std::function<void()> onClick;
    void paint (ui::Painter&) override;
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
    void mouseDown (const ui::Mouse&) override { down = true; repaint(); }
    void mouseUp (const ui::Mouse&) override;
protected:
    bool isOver() const { return over; }
    bool isDown() const { return down; }
private:
    Icon icon;
    bool round, primary, toggled = false, clickToggles = false, over = false, down = false, onLooksPrimary = false, framed = false;
};
} // namespace wuv
