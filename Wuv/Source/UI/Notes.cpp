#include "Notes.h"
#include "Theme.h"
#include "Dialogs.h"
#include "Core/Text.h"
#include <algorithm>
#include <cmath>
#include <ctime>

namespace wuv
{
namespace
{
NotesPanel* current = nullptr;   // the main window's (there is one)
const ui::Font& noteFont() { static const ui::Font f = uiFont (12.0f); return f; }
constexpr float lineHeight = 15.0f, indent = 4.0f, barWidth = 8.0f;

std::string timeNow()   // "14:05"
{
    const std::time_t t = std::time (nullptr);
    std::tm local {};
#if defined (_WIN32)
    localtime_s (&local, &t);
#else
    localtime_r (&t, &local);
#endif
    char buf[16];
    std::strftime (buf, sizeof (buf), "%H:%M", &local);
    return buf;
}
}

NotesPanel::NotesPanel()
{
    current = this;
    setWantsKeyboardFocus (true);
    clear.setTooltip ("Empty the notes");
    clear.onClick = [this] { all.clear(); offset = 0.0f; layOut(); repaint(); };
    addAndMakeVisible (clear);
    copy.setFramed (true);
    copy.onClick = [this] { copyAll(); };
    addAndMakeVisible (copy);
}

NotesPanel::~NotesPanel() { if (current == this) current = nullptr; }

void NotesPanel::add (const std::string& title, const std::string& t)
{
    std::string s;
    if (! all.empty()) s += "\n\n";
    s += timeNow() + "  " + title + "\n" + text::trim (t);
    const size_t start = all.size() + (all.empty() ? 0 : 2);
    all += s;
    layOut();
    // the newest note's first line in view: at the bottom if all of it fits, else that line at the top
    float noteTop = contentHeight();
    for (size_t i = 0; i < lines.size(); ++i)
        if (lines[i].start >= start) { noteTop = (float) i * lineHeight; break; }
    scrollTo (std::min (maxOffset(), noteTop));
    flash = 1.0f;
    startTimerHz (30);
    repaint();
}

// Wraps every paragraph at spaces to the box's width (a word wider than the box is cut by characters)
void NotesPanel::layOut()
{
    lines.clear();
    const float width = std::max (20.0f, textBox.getWidth() - 2 * indent - barWidth);
    auto fits = [&] (const std::string& s) { return ui::textWidth (s, noteFont()) <= width; };
    size_t pos = 0;
    while (pos <= all.size() && ! all.empty())
    {
        const size_t end = std::min (all.find ('\n', pos), all.size());
        size_t lineStart = pos;
        std::string line;
        size_t i = pos;
        while (i < end)
        {
            size_t wordEnd = all.find (' ', i);
            wordEnd = wordEnd == std::string::npos || wordEnd > end ? end : wordEnd + 1;   // the word with its space
            const std::string word = all.substr (i, wordEnd - i);
            if (fits (line + word) || line.empty())
            {
                if (line.empty() && ! fits (word))   // too long for a line on its own: cut it
                {
                    size_t n = word.size();
                    while (n > 1 && ! fits (word.substr (0, n))) { --n; while (n > 1 && (word[n] & 0xc0) == 0x80) --n; }
                    lines.push_back ({ word.substr (0, n), i });
                    i += n;
                    lineStart = i;
                    continue;
                }
                line += word;
            }
            else   // the line is full: the word starts the next one (looked at again there)
            {
                lines.push_back ({ line, lineStart });
                line.clear();
                lineStart = i;
                continue;
            }
            i = wordEnd;
        }
        lines.push_back ({ line, lineStart });
        if (end >= all.size()) break;
        pos = end + 1;
    }
    scrollTo (offset);
}

float NotesPanel::contentHeight() const { return (float) lines.size() * lineHeight + 2 * indent; }
float NotesPanel::maxOffset() const { return std::max (0.0f, contentHeight() - textBox.getHeight()); }
void NotesPanel::scrollTo (float y) { offset = std::clamp (y, 0.0f, maxOffset()); repaint(); }

ui::Box NotesPanel::track() const
{
    if (maxOffset() <= 0.0f) return {};
    return textBox.reduced (2.0f).withLeft (textBox.getRight() - 2.0f - barWidth);
}

ui::Box NotesPanel::thumb() const
{
    const auto t = track();
    if (t.isEmpty()) return {};
    const float h = std::max (16.0f, t.getHeight() * textBox.getHeight() / contentHeight());
    return t.withHeight (h).withY (t.getY() + (t.getHeight() - h) * offset / maxOffset());
}

void NotesPanel::mouseWheelMove (const ui::Mouse& e) { scrollTo (offset - e.wheelY); }

void NotesPanel::mouseDown (const ui::Mouse& e)
{
    dragFrom = -1.0f;
    if (! textBox.contains (e.position)) return;
    grabKeyboardFocus();
    if (e.mods.isPopupMenu())
    {
        ui::PopupMenu m;
        m.addItem ("Copy all", [this] { copyAll(); }, ! all.empty());
        m.showAtMouse (*this, e);
        return;
    }
    const auto t = track();
    if (! t.isEmpty() && t.contains (e.position))
    {
        const auto th = thumb();
        if (! th.contains (e.position))   // a click on the track: the thumb's middle goes there
            scrollTo ((e.y() - t.getY() - th.getHeight() / 2) / std::max (1.0f, t.getHeight() - th.getHeight()) * maxOffset());
        dragFrom = e.y();
        dragOffset = offset;
    }
}

void NotesPanel::mouseDrag (const ui::Mouse& e)
{
    if (dragFrom < 0.0f) return;
    const auto t = track(), th = thumb();
    if (t.isEmpty()) return;
    scrollTo (dragOffset + (e.y() - dragFrom) / std::max (1.0f, t.getHeight() - th.getHeight()) * maxOffset());
}

bool NotesPanel::keyPressed (const ui::Key& k)
{
    if (k.is ('c', true)) { copyAll(); return true; }
    if (k.key == ui::Key::up || k.key == ui::Key::down) { scrollTo (offset + (k.key == ui::Key::up ? -lineHeight : lineHeight)); return true; }
    if (k.key == ui::Key::pageUp || k.key == ui::Key::pageDown)
    {
        scrollTo (offset + (k.key == ui::Key::pageUp ? -1.0f : 1.0f) * std::max (lineHeight, textBox.getHeight() - lineHeight));
        return true;
    }
    if (k.key == ui::Key::home || k.key == ui::Key::end) { scrollTo (k.key == ui::Key::home ? 0.0f : maxOffset()); return true; }
    return false;
}

void NotesPanel::copyAll() const
{
    if (! all.empty()) eacp::Clipboard::copyText (all);
}

void NotesPanel::timerCallback()
{
    flash -= 1.0f / 60.0f;   // ~2 s
    if (flash <= 0.0f) { flash = 0.0f; stopTimer(); }
    repaint();
}

void NotesPanel::paint (ui::Painter& g)
{
    ui::paintPlate (g, getLocalBox().withTop (-20), 0.0f, { 610, getY() - 20 });   // (the Meters' plate goes on)
    auto r = getLocalBox().reduced (12, 0).removeFromTop (26).withTrimmedTop (6);
    g.setColour (colours::muted.interpolatedWith (colours::accentLight, flash));
    g.setFont (uiFont (11.0f, true));
    g.drawText ("NOTES", r, ui::Align::left);

    // the read-only text field
    if (textBox.isEmpty()) return;
    g.setColour (colours::field);
    g.fillRoundedRect (textBox, 5.0f);
    g.setColour (colours::border);
    g.drawRoundedRect (textBox.reduced (0.5f), 5.0f, 1.0f);
    g.save();
    g.clipTo (textBox.reduced (1.0f));
    g.setFont (noteFont());
    const float x = textBox.getX() + indent, w = textBox.getWidth() - 2 * indent - barWidth;
    if (all.empty())
    {
        g.setColour (colours::faint);
        g.drawText ("Reports appear here", ui::Box (x, textBox.getY() + indent, w, lineHeight), ui::Align::left);
    }
    else
    {
        g.setColour (colours::textSoft);
        const auto first = (size_t) std::max (0.0f, std::floor ((offset - indent) / lineHeight));
        for (size_t i = first; i < lines.size(); ++i)
        {
            const float y = textBox.getY() + indent + (float) i * lineHeight - offset;
            if (y > textBox.getBottom()) break;
            g.drawText (lines[i].text, ui::Box (x, y, w + barWidth, lineHeight), ui::Align::left, false);
        }
    }
    g.restore();
    // the scroll bar, when the text doesn't fit
    const auto th = thumb();
    if (! th.isEmpty())
    {
        g.setColour (ui::withMultipliedAlpha (colours::muted, 0.5f));
        g.fillRoundedRect (th, barWidth / 2);
    }
}

void NotesPanel::resized()
{
    auto r = getLocalBox().reduced (12, 0);
    auto top = r.removeFromTop (26).withTrimmedTop (4);
    clear.setBounds (top.removeFromRight (52).withSizeKeepingCentre (52, 20));
    top.removeFromRight (6);
    copy.setBounds (top.removeFromRight (26).withSizeKeepingCentre (26, 20));
    r.removeFromTop (4);
    textBox = r.withTrimmedBottom (12);
    layOut();
}

void postNote (const std::string& title, const std::string& text)
{
    if (current != nullptr) current->add (title, text);
    else dialogs::showMessage (title, text);
}
} // namespace wuv
