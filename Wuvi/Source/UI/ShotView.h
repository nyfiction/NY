#pragma once
// The shot's picture, as large as the panel allows, and its layers: drag a layer to move it, drag a corner to resize
// it (the aspect ratio is always kept), arrows nudge it; the small icon on a layer opens its floating dialog.
#include "App.h"
#include "LayerDialog.h"
#include "Core/Geometry.h"

namespace wuvi
{
class ShotView : public ui::Component
{
public:
    explicit ShotView (App&);
    void refresh();                    // the shot or its layers changed
    void newPreview() { repaint(); }
    void openLayer (const std::string& sourceId);   // (the snapshot mode)
    // The layer dialog lives in the window, not in this view (it opens at the picture's left, over the shots list):
    // the window adds it and places it when told
    LayerDialog& layerDialog() { return dialog; }
    std::function<void()> onPlaceDialog;
    ui::Box pictureBox() const;        // where the picture is drawn
    void setRoomAtRight (float w) { if (w != atRight) { atRight = w; repaint(); } }   // (the chat: the picture goes to the left)
    float roomAtRight() const { return atRight; }
    void paint (ui::Painter&) override;
    void paintOverChildren (ui::Painter&) override {}
    void resized() override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseDoubleClick (const ui::Mouse&) override;
    bool keyPressed (const ui::Key&) override;
private:
    App& app;
    float atRight = 0;
    LayerDialog dialog;
    std::string selected, hovered;
    enum class Drag { none, move, corner } drag = Drag::none;
    geometry::Corner corner = geometry::Corner::none;
    Layer startLayer;
    double guideX = -1, guideY = -1;   // dragging: the shot lines the layer is snapped to (-1: none)
    geometry::Point startPoint;
    double scale() const;
    geometry::Point toShot (ui::Point) const;
    ui::Box toView (const Layer&) const;
    ui::Box iconBox (const Layer&) const;
    VideoSource* find (const std::string& id);
};
} // namespace wuvi
