#pragma once
// The shot's camera look (the owner, 2026-12-13), at the right of the bottom bar: LOOK, on / off, and the preset
// (its sample picture and name; a click opens the presets, each shown on the sample scene). Cameras only: the
// displays, apps, windows and texts keep their colours.
#include "App.h"

namespace wuvi
{
// The presets, each on the sample scene (Core/Look), as a grid over the window
class LookPicker : public ui::Component
{
public:
    explicit LookPicker (App&);
    void show();
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override;
    static constexpr int columns = 4, thumbW = 168, thumbH = 95;
    static constexpr float width = columns * (thumbW + 12) + 12, height = 2 * (thumbH + 34) + 46;
    std::function<void()> onChosen;
    void resized() override { close.setBounds (width - 12 - 24, 8, 24, 24); }
private:
    App& app;
    ui::TextButton close { "\xC3\x97" };
    std::vector<eacp::Graphics::Image> thumbs;
    ui::Box cell (int i) const;
};

class LookPanel : public ui::Component
{
public:
    LookPanel (App&, LookPicker&);
    void refresh();
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseUp (const ui::Mouse&) override;
    static constexpr float width = 250;
    std::function<void()> onOpenPicker;
private:
    App& app;
    LookPicker& picker;
    ui::SwitchButton onOff { "OFF" };
    eacp::Graphics::Image thumb;
    std::string thumbFor;
    ui::Box presetBox() const;
    bool hasCamera() const;
};

// One preset's sample picture (w x h)
eacp::Graphics::Image lookSample (const std::string& presetId, int w, int h);
} // namespace wuvi
