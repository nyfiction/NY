// The window's views of the recording (1.3.0 on eacp; each as it was since M4):
//   WaveformView   the whole recording, every note shaded in its label's colour (grey = left out), its name above it.
//                  Click a note = select, double-click = play; the wheel / trackpad scrolls, pinch or Cmd + wheel zooms.
//   NoteDetailView the selected note close up: the take (shaded), its waveform, the pitch track in cents around its
//                  note (+-150 c, a semitone dashed), markers (attack, leaves / slides, end click), the playhead.
// 2.2.0 (the owner): the close-up draws the PROCESSED take - as the keys play it and the zone file holds it: tuned,
// high-passed, levelled, the whole at -1 dBFS (TakeTimeline); a note with no take (left out) shows none.
// 2.4.0 (the owner): SamplesView, above, shows every playable take packed edge to edge; WaveformView is the recording
// as recorded, a thin strip under it (its real timeline, gaps and left-out notes included).
//   NoteTable      one row per note: number (a dot = edited), time, note, cents, length, Play, Include, Long, Label,
//                  level, vibrato, remark. Drawn as one view (only the rows in sight); its menus are the Mac's own.

#pragma once

#include "Widgets.h"
#include "../Core.h"
#include "../Engine/Timeline.h"
#include <functional>
#include <memory>

namespace sc::gui
{
// a scroll wheel or trackpad move as a fraction of a view (the overview) or in points (the list)
float wheelSteps (const MouseEvent&, bool horizontal);

using Processed = TakeTimeline;   // 2.2.0: the takes as they play, on the recording's timeline (Engine/Timeline.h)

class WaveformView final : public Widget
{
public:
    WaveformView() { setHandlesMouseEvents (true); }
    void setAudio (std::shared_ptr<const Audio>);   // the recording (2.4.0: drawn as recorded, a thin strip)
    void setNotes (const std::vector<Note>* list) { notes = list; repaint(); }
    void setSelected (int index) { selected = index; repaint(); }
    void setPlayhead (int frame) { if (frame != playhead) { playhead = frame; repaint(); } }
    void setPlaying (int index) { if (index != playingNote) { playingNote = index; repaint(); } }
    void showFrame (int frame);

    std::function<void (int)> onSelect, onPlay;

    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    bool mouseWheelMove (const MouseEvent&) override;
    bool mouseMagnify (const MouseEvent&) override;

private:
    double frameAtX (float x) const;
    float xOfFrame (double frame) const;
    int noteAt (float x) const;
    void zoomAround (float x, double factor);
    void clampView();

    std::shared_ptr<const Audio> audio;
    std::vector<float> blockMin, blockMax;   // per 256 frames of the recording's mono mix
    static constexpr int blockSize = 256;
    const std::vector<Note>* notes = nullptr;
    double viewStart = 0.0, viewLength = 1.0;   // frames
    int selected = -1, playhead = -1, playingNote = -1;
};

// 2.4.0 (the owner: "a similar display but containing only the usable samples, and without the spaces between them";
// "show only valid playable samples"): the takes as they play, packed edge to edge (2.7.0: low to high by pitch) - only notes
// that have a take (included, playable); each as wide as it is long, its kind's colour and name above it. Click =
// select, double-click = play; scroll and zoom as the recording strip.
class SamplesView final : public Widget
{
public:
    SamplesView() { setHandlesMouseEvents (true); }
    void setNotes (const std::vector<Note>* list) { notes = list; rebuild(); }
    void setProcessed (std::shared_ptr<const Processed> p) { processed = std::move (p); rebuild(); }
    void setSelected (int index) { selected = index; repaint(); }
    void setPlayhead (int frame) { if (frame != playhead) { playhead = frame; repaint(); } }   // the timeline's frame
    void setPlaying (int index) { if (index != playingNote) { playingNote = index; repaint(); } }
    void showNote (int index);
    int count() const { return (int) entries.size(); }
    double seconds() const;   // all of them, as played

    std::function<void (int)> onSelect, onPlay;
    std::function<void (int from, int end)> onPlayPlace;   // 2.16.0: a generated take double-clicked (the timeline's stretch)
    int generatedCount() const { return processed != nullptr ? (int) processed->generated.size() : 0; }

    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    bool mouseWheelMove (const MouseEvent&) override;
    bool mouseMagnify (const MouseEvent&) override;

private:
    struct Entry { int note = 0; int start = 0; int length = 0; int from = 0; };   // packed start, the take's place
    // 2.16.0: entries past the notes' count are the generated takes (processed->generated)
    const Note& noteAt (int k) const;
    bool isGenerated (int k) const { return notes != nullptr && k >= (int) notes->size(); }
    void rebuild();
    double frameAtX (float x) const { return viewStart + (double) x / std::max (1.0f, area().w) * viewLength; }
    float xOfFrame (double f) const { return (float) ((f - viewStart) / viewLength * area().w); }
    int entryAt (float x) const;
    void zoomAround (float x, double factor);
    void clampView();
    int total() const { return entries.empty() ? 0 : entries.back().start + entries.back().length; }
    int fittedTotal = -1;   // the length the view last showed whole

    const std::vector<Note>* notes = nullptr;
    std::shared_ptr<const Processed> processed;
    std::vector<Entry> entries;
    std::vector<float> blockMin, blockMax;   // per 256 packed frames
    static constexpr int blockSize = 256;
    double viewStart = 0.0, viewLength = 1.0;
    int selected = -1, playhead = -1, playingNote = -1;
};

class NoteDetailView final : public Widget
{
public:
    void setAudio (std::shared_ptr<const Audio> a) { audio = std::move (a); repaint(); }
    void setProcessed (std::shared_ptr<const Processed> p) { processed = std::move (p); repaint(); }
    void setNote (const Note* n, int index) { note = n; noteIndex = index; repaint(); }
    void setPlayhead (int frame) { if (frame != playhead) { playhead = frame; repaint(); } }
    void draw (Canvas&) override;

private:
    std::shared_ptr<const Audio> audio;
    std::shared_ptr<const Processed> processed;
    const Note* note = nullptr;
    int noteIndex = -1, playhead = -1;
};

// 2.3.0 (the owner: "Organize the list of left-out notes under the list of accepted notes"): the notes to write first,
// in time order, then a "LEFT OUT" heading row and the left-out ones (time order). Everything outside speaks in note
// indices (the analysis's order, the # column); rows are only the list's own.
class NoteTable final : public Widget
{
public:
    NoteTable();
    void setNotes (const std::vector<Note>* notes, double rate);
    void select (int note);          // and scrolls it into view
    void setPlaying (int note);      // the keyboard's note: tinted green
    void setChordMode (bool);        // 0.45.0: no Label / Vibrato columns
    int selectedNote() const { return selected; }
    int neighbour (int note, int step) const;   // the note `step` rows away in the list's order (Up / Down), else `note`

    std::function<void (int)> onSelect, onPlay;
    std::function<void (int, Label)> onLabel;
    std::function<void (int, bool)> onInclude, onLong;
    std::function<bool (int)> isEdited;

    void draw (Canvas&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    bool mouseWheelMove (const MouseEvent&) override;

private:
    enum Column { colNumber, colTime, colNote, colCents, colSeconds, colPlay, colInclude, colLong, colLabel, colLevel, colVibrato, colRemark, columnCount };
    struct ColumnInfo { const char* title; float width; Align align; };
    static const ColumnInfo columns[columnCount];
    bool visible (int c) const { return ! (chordMode && (c == colLabel || c == colVibrato)); }
    float contentWidth() const;
    float rowsHeight() const;
    Box rowsArea() const;            // under the header, above the horizontal bar
    Box cellBox (int row, int column) const;   // in the view (scroll applied)
    int rowAt (float y) const;
    int columnAt (float x) const;
    void clampScroll();
    int noteAt (int row) const { return row >= 0 && row < (int) rows.size() ? rows[(size_t) row] : -1; }   // -1: the heading
    int rowOf (int note) const;
    const Note* note (int row) const { const int k = noteAt (row); return notes != nullptr && k >= 0 && k < (int) notes->size() ? &(*notes)[(size_t) k] : nullptr; }
    std::string cellText (int row, int column) const;
    void order();

    const std::vector<Note>* notes = nullptr;
    std::vector<int> rows;     // per row: a note index, or -1 for the "LEFT OUT" heading
    int leftOutCount = 0;
    double rate = 48000.0;
    int selected = -1, playingNote = -1;   // note indices
    bool chordMode = false;
    float scrollY = 0, scrollX = 0;
    enum class Drag { none, vertical, horizontal } dragging = Drag::none;
    float dragStart = 0, dragScrollStart = 0;
    static constexpr float headerHeight = 28, rowHeight = 24, barSize = 9;
};
} // namespace sc::gui
