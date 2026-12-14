#pragma once
// The floating text panel (the owner, 2026-12-13): while a text is written in place, above it. First row: bold,
// italic, the size of the selected letters, the whole text's font, Done. Second row: alignment (left / centre /
// right), direction (left-to-right / right-to-left: Hebrew, Arabic; not the alignment), the letters' colour (white,
// black, or the colour picker) and the text's background (None, or a colour: the picker).
#include "App.h"
#include "TextEditor.h"
#include <optional>

namespace wuvi
{
// A small colour button (a swatch, framed when it's the colour in use; "None": a crossed box)
class Swatch : public ui::Component
{
public:
    std::optional<Rgba> colour;
    bool chosen = false;
    std::string label;                  // shown after the swatch ("None", "#112233"), if any
    std::function<void()> onClick;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override { if (onClick) onClick(); }
};

class TextPanel : public ui::Component
{
public:
    explicit TextPanel (TextEditor&);
    std::function<void()> onDone;
    std::function<void()> onTextColourPicker;     // the palette button
    std::function<void()> onBackgroundPicker;     // the background button
    void showSelection();                         // the selection's bold / italic / size / alignment / direction / colour
    void setFamily (const std::string&);          // the text's font, shown
    void setBackground (std::optional<Rgba>);     // the text's background, shown
    ui::Box textColourBox() const { return palette.getBox(); }
    ui::Box backgroundBox() const { return background.getBox(); }
    void paint (ui::Painter&) override;
    void resized() override;
    void paintOverChildren (ui::Painter&) override;
    static constexpr float width = 560, height = 90;
private:
    TextEditor& editor;
    ui::TextButton bold { "B" }, italic { "I" }, done { "Done" };
    ui::TextButton size, font;   // (native pop-up menus: they open above the editor)
    int currentSize = 120;
    std::string currentFamily;
    void menuUnder (ui::Component&, const std::vector<std::string>&, int checked, std::function<void (int)>);
    ui::TextButton left, centre, right, ltr { "LTR" }, rtl { "RTL" }, palette;
    ui::Label textLabel { "Text" }, backgroundLabel { "Background" };
    Swatch white, black, background;
    std::vector<std::string> families;
};
} // namespace wuvi
