#pragma once
// The top bar (1.0.20, the owner: a title bar like Chop's): "NY | WUV v<version>" on the left (a click opens About),
// the transport on the right - Go to start, Record (red, white dot), Play / Pause (green), Stop, Loop: five rounded
// rectangles of one size, the last ending on layout::rightMargin. (0.17.0-1.0.19 it was a row at the top of the
// right-hand column.) The position clock and the selection fields stay in the bar under the waveform.
#include "Icons.h"
#include "Commands.h"
#include "DocView.h"
#include "Theme.h"
#include "Kit/Menus.h"

namespace wuv
{
// The "?" that opens the Getting Started guide (the owner, 2026-12-22: tiny, out of the other controls' way)
class GuideKey : public ui::Component
{
public:
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

class TransportPanel : public ui::Component
{
public:
    TransportPanel (ui::Commands&, AppState&);
    void setDocView (DocView* v) { view = v; refresh(); }
    void refresh();   // ~20 times a second, with the bottom bar
    void resized() override;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;   // a hand over the mark (1.3.4)
    static constexpr int preferredHeight = 52;
    static constexpr float buttonWidth = 64, buttonHeight = 32, buttonGap = 8;
    // 1.0.21: the toolbar's file and edit buttons (Toolbar::fileButtons) start here, after the mark
    static constexpr float fileButtonsX = 214;
    static float transportWidth() { return 5 * buttonWidth + 4 * buttonGap; }
    // the empty screen's Record is twice this: the size the transport's Record had up to 1.0.19 (kept)
    static ui::Box recordButtonSize() { return { 0, 0, 41, 32 }; }
    std::function<void()> onAbout;   // a click on the NY | WUV mark
    static ui::Color recordRed() { return ui::argb (0xffe5484d); }

    // A rounded-rectangle button with an icon; `fill` transparent = the plain button colour (and a toggle shows "on")
    class Button : public ui::Component
    {
    public:
        Button (const std::string& name, Icon, ui::Color fill = colours::transparent, ui::Color glyph = colours::transparent);
        void setIcon (Icon i) { icon = i; repaint(); }
        void setToggleState (bool on) { if (toggled != on) { toggled = on; repaint(); } }
        bool getToggleState() const { return toggled; }
        const std::string& getName() const { return name; }
        std::function<void()> onClick;
        void paint (ui::Painter&) override;
        void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
        void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
        void mouseDown (const ui::Mouse&) override { down = true; repaint(); }
        void mouseUp (const ui::Mouse&) override;
    private:
        std::string name;
        Icon icon;
        ui::Color fill, glyph;
        bool toggled = false, over = false, down = false;
    };

private:
    ui::Commands& commands;
    AppState& state;
    DocView* view = nullptr;
    ui::Box markBox() const { return { 8, 0, fileButtonsX - 16, (float) getHeight() }; }
    GuideKey guide;
    Button record, play, toStart, stop, loop;
};
} // namespace wuv
