#pragma once
// The left column: the shots, active ones on top, inactive below. A click shows a shot; the round button on each
// turns it on or off (an active shot records); a right click renames, resizes, duplicates or deletes it.
#include "App.h"

namespace wuvi
{
class ShotList : public ui::Component
{
public:
    explicit ShotList (App&);
    void refresh() { repaint(); }
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseDown (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override { hover = -1; repaint(); }
    static constexpr float width = 260;
private:
    struct Row { std::string id; ui::Box box, power; bool active; };
    std::vector<Row> layout() const;
    void showMenu (const std::string& shotId, const ui::Mouse&);
    App& app;
    ui::TextButton add { "+ New shot" };
    int hover = -1;
    float activeHeadingY = 0, inactiveHeadingY = 0;
};

// Draws a shot's latest picture (or an empty frame) fitted into a box
void drawShotThumbnail (ui::Painter&, const eacp::Graphics::Image&, const Shot&, ui::Box, float opacity = 1.0f);
} // namespace wuvi
