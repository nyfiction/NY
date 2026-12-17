#pragma once
// The Notes section under the spectrum (0.17.0, the owner): reports that used to come up as message windows (what
// Room Tone Analysis found and did, and more later) are written here instead, newest at the bottom, with the time
// and a title. Read-only text; Clear empties it. 0.45.0: on Wuv's UI kit - the text is drawn here (wrapped, scrolled
// with the wheel or the scroll bar); Cmd-C or a right click copies all of it.
#include "Kit/Widgets.h"
#include "Icons.h"
#include <string>
#include <vector>

namespace wuv
{
class NotesPanel : public ui::Component, private ui::Timer
{
public:
    NotesPanel();
    ~NotesPanel() override;
    void add (const std::string& title, const std::string& text);
    std::string text() const { return all; }
    void paint (ui::Painter&) override;
    void resized() override;
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const ui::Mouse&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    bool keyPressed (const ui::Key&) override;
private:
    std::string all;   // every note, as text
    ui::TextButton clear { "Clear" };
    IconButton copy { Icon::copy, "Copy all the notes (Cmd-C)" };   // (1.2.2, the owner)
    float flash = 0.0f;   // the caption lights up when a note arrives
    void timerCallback() override;

    // the text, wrapped to the box: each line with where it starts in `all`
    struct Line { std::string text; size_t start; };
    std::vector<Line> lines;
    ui::Box textBox;            // the field the notes are drawn in
    float offset = 0.0f;        // scrolled down by (points)
    float dragFrom = -1.0f, dragOffset = 0.0f;   // dragging the scroll bar's thumb
    void layOut();
    float contentHeight() const;
    float maxOffset() const;
    void scrollTo (float y);
    ui::Box track() const;      // the scroll bar (only when the text doesn't fit)
    ui::Box thumb() const;
    void copyAll() const;
};

// Writes a note in the main window's Notes section (a message window if there is none)
void postNote (const std::string& title, const std::string& text);
} // namespace wuv
