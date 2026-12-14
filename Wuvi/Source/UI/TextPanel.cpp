#include "TextPanel.h"
#include <cmath>

namespace wuvi
{
namespace
{
// sizes in shot pixels (a 1080-line shot: 120 is a title, 48 a caption)
const int sizes[] = { 24, 32, 40, 48, 56, 64, 72, 84, 96, 120, 144, 168, 200, 240, 300, 400 };

ui::Color toColour (const Rgba& c) { return { (float) c.r, (float) c.g, (float) c.b, (float) c.a }; }
bool same (const Rgba& a, const Rgba& b) { return std::abs (a.r - b.r) + std::abs (a.g - b.g) + std::abs (a.b - b.b) < 0.02; }
} // namespace

void Swatch::paint (ui::Painter& g)
{
    const float s = getHeight() - 6;
    const ui::Box box { 3, 3, s, s };
    if (colour)
    {
        g.setColour (toColour (*colour));
        g.fillRoundedRect (box, 4);
        g.setColour (colours::faint);
        g.drawRoundedRect (box.reduced (0.5f), 4, 1);
    }
    else
    {
        // none: a crossed box
        g.setColour (colours::field);
        g.fillRoundedRect (box, 4);
        g.setColour (colours::faint);
        g.drawRoundedRect (box.reduced (0.5f), 4, 1);
        g.setColour (colours::danger);
        g.drawLine (box.x + 3, box.getBottom() - 3, box.getRight() - 3, box.y + 3, 1.5f);
    }
    if (chosen)
    {
        g.setColour (colours::accentLight);
        g.drawRoundedRect (box.expanded (2), 6, 2);
    }
    if (! label.empty())
    {
        g.setColour (colours::textSoft);
        g.setFont (uiFont (12));
        g.drawText (label, { s + 12, 0, getWidth() - s - 14, getHeight() });
    }
}

TextPanel::TextPanel (TextEditor& e) : editor (e)
{
    setVisible (false);
    bold.setFont (uiFont (15, true));
    auto it = uiFont (15);
    it.style = eacp::UI::FontStyle::Italic;
    italic.setFont (it);
    bold.setTooltip ("Bold: the selected letters (or what you type next)");
    italic.setTooltip ("Italic: the selected letters (or what you type next)");
    bold.onClick = [this] { editor.toggleBold(); showSelection(); };
    italic.onClick = [this] { editor.toggleItalic(); showSelection(); };
    size.setTooltip ("The size of the selected letters (pixels of the shot)");
    size.onClick = [this]
    {
        std::vector<std::string> items;
        int checked = -1;
        for (int i = 0; i < (int) std::size (sizes); ++i)
        {
            items.push_back (std::to_string (sizes[i]) + " px");
            if (sizes[i] == currentSize) checked = i;
        }
        menuUnder (size, items, checked, [this] (int i)
        {
            editor.setSize (sizes[i]);
            showSelection();
        });
    };
    families = TextEditor::families();
    font.setTooltip ("The font of the whole text");
    font.onClick = [this]
    {
        // the font list: each family with a sample in its own font, scrolling, a search field (native: above the editor)
        float x = font.getX(), y = font.getY();
        for (const eacp::UI::Component* c = font.getParentComponent(); c != nullptr; c = c->getParentComponent())
        {
            x += c->getBounds().x;
            y += c->getBounds().y;
        }
        editor.showFontList (x, y, font.getWidth(), font.getHeight(), currentFamily, [this] (std::string f)
        {
            editor.setFamily (f);
            setFamily (f);
        });
    };
    done.setTooltip ("Done writing (Escape, or a click in the picture)");
    done.setColours (colours::accent, colours::accent, colours::chrome, colours::chrome);
    done.onClick = [this] { if (onDone) onDone(); };

    // the second row
    left.setTooltip ("Align left (the lines the selection touches)");
    centre.setTooltip ("Centre");
    right.setTooltip ("Align right");
    left.setConnectedEdges (ui::TextButton::right);
    centre.setConnectedEdges (ui::TextButton::left | ui::TextButton::right);
    right.setConnectedEdges (ui::TextButton::left);
    left.onClick = [this] { editor.setAlignment (0); showSelection(); };
    centre.onClick = [this] { editor.setAlignment (1); showSelection(); };
    right.onClick = [this] { editor.setAlignment (2); showSelection(); };
    ltr.setTooltip ("Left to right: the order letters run in (English); the alignment stays as it is");
    rtl.setTooltip ("Right to left: the order letters run in (Hebrew, Arabic); the alignment stays as it is");
    ltr.setConnectedEdges (ui::TextButton::right);
    rtl.setConnectedEdges (ui::TextButton::left);
    ltr.onClick = [this] { editor.setRightToLeft (false); showSelection(); };
    rtl.onClick = [this] { editor.setRightToLeft (true); showSelection(); };
    for (auto* b : { &ltr, &rtl }) b->setFont (uiFont (11.5f, true));
    white.colour = Rgba { 1, 1, 1, 1 };
    black.colour = Rgba { 0, 0, 0, 1 };
    white.setTooltip ("White letters (the selection, or what you type next)");
    black.setTooltip ("Black letters");
    white.onClick = [this] { editor.setColour (1, 1, 1); showSelection(); };
    black.onClick = [this] { editor.setColour (0, 0, 0); showSelection(); };
    palette.setTooltip ("Another colour for the letters: the colour picker");
    palette.onClick = [this] { if (onTextColourPicker) onTextColourPicker(); };
    background.setTooltip ("The text's background: a rounded box behind the whole text (None: transparent)");
    background.onClick = [this] { if (onBackgroundPicker) onBackgroundPicker(); };
    for (auto* l : { &textLabel, &backgroundLabel })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (11.5f));
    }
    for (auto* c : std::initializer_list<ui::Component*> { &bold, &italic, &size, &font, &done, &left, &centre, &right, &ltr, &rtl,
                                                          &textLabel, &white, &black, &palette, &backgroundLabel, &background })
        addAndMakeVisible (*c);
}

void TextPanel::showSelection()
{
    const auto s = editor.selection();
    bold.setToggleState (s.bold);
    italic.setToggleState (s.italic);
    // the nearest size in the list
    int best = sizes[0];
    for (int v : sizes) if (std::abs (v - s.size) < std::abs (best - s.size)) best = v;
    currentSize = best;
    size.setButtonText (std::to_string (best) + " px  \xE2\x96\xBE");
    left.setToggleState (s.alignment == 0);
    centre.setToggleState (s.alignment == 1);
    right.setToggleState (s.alignment == 2);
    ltr.setToggleState (! s.rightToLeft);
    rtl.setToggleState (s.rightToLeft);
    const Rgba c { s.r, s.g, s.b, s.a };
    white.chosen = same (c, *white.colour);
    black.chosen = same (c, *black.colour);
    white.repaint();
    black.repaint();
    repaint();
}

void TextPanel::setFamily (const std::string& f)
{
    currentFamily = f;
    font.setButtonText (f + "  \xE2\x96\xBE");
}

// A native menu just under a button (its place in the window: the panel's and its parents' positions added up)
void TextPanel::menuUnder (ui::Component& button, const std::vector<std::string>& items, int checked, std::function<void (int)> done)
{
    float x = button.getX(), y = button.getBottom();
    for (const eacp::UI::Component* c = button.getParentComponent(); c != nullptr; c = c->getParentComponent())
    {
        x += c->getBounds().x;
        y += c->getBounds().y;
    }
    editor.popUpMenu (items, checked, x, y + 2, std::move (done));
}

void TextPanel::setBackground (std::optional<Rgba> c)
{
    background.colour = c;
    background.label = c ? toHex (*c) : "None";
    background.repaint();
}

void TextPanel::paint (ui::Painter& g)
{
    const auto b = getLocalBox();
    g.setColour (ui::Color::black().withAlpha (0.35f));
    g.fillRoundedRect (b.translated (0, 4).reduced (2), 10);
    g.setColour (colours::window);
    g.fillRoundedRect (b.withHeight (b.h - 4), 9);
    g.setColour (colours::border);
    g.drawRoundedRect (b.withHeight (b.h - 4).reduced (0.5f), 9, 1.0f);
    // separators in the second row
    g.setColour (colours::border);
    for (auto* c : std::initializer_list<ui::Component*> { &textLabel, &backgroundLabel })
        g.fillRect (c->getX() - 8, c->getY() + 4, 1, c->getHeight() - 8);
}

void TextPanel::resized()
{
    float y = 8, h = 30;
    float x = 10;
    bold.setBounds (x, y, 34, h);      x += 34 + 4;
    italic.setBounds (x, y, 34, h);    x += 34 + 10;
    size.setBounds (x, y, 92, h);      x += 92 + 8;
    font.setBounds (x, y, width - x - 10 - 64 - 8, h);
    done.setBounds (width - 10 - 64, y, 64, h);
    // the second row
    y = 46; h = 28;
    x = 10;
    for (auto* b : { &left, &centre, &right }) { b->setBounds (x, y, 32, h); x += 32; }
    x += 8;
    ltr.setBounds (x, y, 40, h); x += 40;
    rtl.setBounds (x, y, 40, h); x += 40 + 18;
    textLabel.setBounds (x, y, 30, h); x += 32;
    white.setBounds (x, y, h, h); x += h + 2;
    black.setBounds (x, y, h, h); x += h + 4;
    palette.setBounds (x, y, 32, h); x += 32 + 18;
    backgroundLabel.setBounds (x, y, 72, h); x += 74;
    background.setBounds (x, y, width - 10 - x, h);
}

void TextPanel::paintOverChildren (ui::Painter& g)
{
    // the alignment buttons' lines, and the palette's three colour dots
    const ui::Color line = colours::textSoft;
    g.setColour (line);
    int k = 0;
    for (auto* b : { &left, &centre, &right })
    {
        const auto r = b->getBox();
        const float lw[] = { 14, 9, 12, 7 };
        for (int i = 0; i < 4; ++i)
        {
            const float w = lw[i], yy = r.y + 8 + i * 4;
            const float xx = k == 0 ? r.x + 9 : k == 2 ? r.getRight() - 9 - w : r.getCentreX() - w / 2;
            g.fillRect (xx, yy, w, 1.5f);
        }
        ++k;
    }
    const auto p = palette.getBox();
    const ui::Color dots[] = { ui::argb (0xffff5a5a), ui::argb (0xff2fbfa5), ui::argb (0xff4a8cff) };
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (dots[i]);
        g.fillEllipse ({ p.getCentreX() - 9 + i * 6, p.getCentreY() - 3, 6, 6 });
    }
}
} // namespace wuvi
