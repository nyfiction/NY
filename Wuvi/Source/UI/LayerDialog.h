#pragma once
// The floating layer dialog (the owner's design: it opens from the small icon on a layer in the video): the layer's
// place and size (the aspect ratio is always kept), its crop, its rotation in quarter turns, Fit / Fill / Centre /
// Reset, its zoom (100-200 %, into the picture's middle), its order and whether it shows, and Auto Arrange (the whole
// shot's layout; each click the next one). A click anywhere outside it closes it, as its x does (the owner, 2026-12-15).
// It opens at the left of the picture (over the shots list, so the picture stays in view) and can be dragged anywhere
// in the window by its background (the owner, 2026-12-15); Wuvi's recording of its own window leaves it out.
#include "App.h"

namespace wuvi
{
class LayerDialog : public ui::Component
{
public:
    explicit LayerDialog (App&);
    ~LayerDialog() override;
    void show (const std::string& sourceId);
    void hide();
    const std::string& sourceId() const { return id; }
    void refresh();                     // from the layer (fields being typed in are left alone)
    std::function<void()> onClose;
    std::function<void()> onMoved;      // shown, hidden or dragged
    bool wasDragged() const { return dragged; }
    void setLimits (ui::Box b) { limits = b; }   // where dragging may take it (its parent's coordinates)
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void resized() override;
    static constexpr float width = 284, height = 506;
private:
    App& app;
    std::string id;
    ui::TextButton close { "\xC3\x97" };
    ui::TextField x, y, w, h, top, bottom, left, right;
    ui::Label xl { "X" }, yl { "Y" }, wl { "Width" }, hl { "Height" }, tl { "Top" }, bl { "Bottom" }, ll { "Left" }, rl { "Right" };
    ui::TextButton r0 { "0\xC2\xB0" }, r90 { "90\xC2\xB0" }, r180 { "180\xC2\xB0" }, r270 { "270\xC2\xB0" };
    ui::Slider zoom;
    int clickListener = 0;
    bool dragged = false, grabbing = false;
    ui::Point grab;
    ui::Box limits;
    ui::TextButton fit { "Fit" }, fill { "Fill" }, centre { "Centre" }, reset { "Reset" };
    ui::TextButton forward { "Forward" }, back { "Back" }, hidden { "Hide" };
    ui::TextButton autoArrange { "Auto Arrange" };
    VideoSource* source();
    Shot* shot();
    void apply (ui::TextField&);
    void edited();
};
} // namespace wuvi
