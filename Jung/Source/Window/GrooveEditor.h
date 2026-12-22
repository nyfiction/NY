// The Groove step editor (M9b; 1.1.0, on eacp): shown instead of the voice panel and sequencer while
// "EDIT GROOVE" is on.
//
//   header   Groove name, pattern 1-12, pattern name, bars, layer (Base / + / ++)
//   meter    0.25.0: tabs 4/4, 3/4, 5/4, 7/4 - which meter's version of the patterns is edited.
//            It follows the meter Logic reports (shown next to the tabs); a click picks one by
//            hand, and a meter the Groove has no version for gets one, made from the main set.
//   toolbar  undo, redo, copy, paste, clear pattern, revert, save as user Groove, delete
//   grid     8 voices x the pattern's steps, 2 bars per page (with page buttons)
//            click = add (x) / remove a hit, shift-click = cycle X x o g, drag = paint,
//            right-click = velocity, slice (sample voices); a placed hit is previewed
//            0.29.0: a 9th row, the bass line: click = add a note (the root) / remove it, a click
//            inside a note ends it there, drag = its length, shift-click = cycle its velocity,
//            right-click = degree, octave, accidental, length, slide; the METER row also sets the
//            pattern's bass scale and register
//
// Every edit is applied at once (the song keeps it) and clears that pattern's stored
// variations. "Save as User Groove" makes it available in other songs.

#pragma once

#include "Controls.h"
#include "../Seq/GrooveModel.h"

#include <array>
#include <utility>
#include <optional>
#include <string>
#include <vector>

namespace jung::window
{
class GrooveEditor final : public kit::Component
{
public:
    explicit GrooveEditor (Context&);

    void refresh();   // the window's timer: playhead, external Groove changes
    float getShownPlayhead() const { return playhead; }   // tests: quarter notes, -1 = none
    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;

    // For tests and the buttons.
    void selectPattern (int pattern);
    static constexpr std::array<std::pair<int, int>, 6> meterTabs { { { 4, 4 }, { 3, 4 }, { 5, 4 }, { 7, 4 }, { 7, 8 }, { 5, 8 } } };
    void selectMeter (int numerator, int denominator = 4);   // creates the set if it is missing
    int getMeterNumerator() const { return model.numerator; }
    int getPattern() const { return pattern; }
    void setLayer (int layer);
    void clickCell (int voice, int step, bool cycle);   // as a click (cycle = shift-click)
    static constexpr int bassRow = 8;                   // 0.29.0: the bass line's row
    void clickBass (int step, bool cycle);              // as a click on the bass row
    void setBassNote (const GrooveModel::BassNote&);    // in the layer being edited (one undo step)
    void setBassScale (int scale);
    void setBassLow (int note);
    void setCellValue (int voice, int step, char c);
    void undo();
    void redo();
    void copyPattern();
    void pastePattern();
    void clearPattern();
    void setBars (int bars);
    void setPressureStyle (int item);    // style * 2 + tuplet: 0/1 busy, 2/3 rolls, 4/5 double; odd = quintuplets
    bool saveAsUserGroove (std::string& error);
    void revert();
    const GrooveModel& getModel() const { return model; }
    void reloadFromProcessor();

private:
    Box gridArea() const;
    int firstStepShown() const { return page * 2 * model.resolution; }
    int stepsShown() const;
    bool cellAt (kit::Point, int& voice, int& step) const;
    void apply (int changedPattern);   // model -> engine (+ undo)
    void pushUndo();
    void loadModel (const std::string& json);   // keeps the meter being edited
    void updateControls();
    void showCellMenu (int voice, int step, const kit::Mouse&);
    void showBassMenu (int step, const kit::Mouse&);
    void previewBass (const GrooveModel::BassNote&);
    void askToDelete();

    Context& context;
    GrooveModel model;
    std::string loadedJson;   // what the engine plays, as last seen
    int pattern = 0, layer = 0, page = 0;
    std::vector<std::string> undoStack, redoStack;
    std::optional<PatternGrid> clipboard;
    int clipboardResolution = 0;   // a pattern pastes only into a meter with as many steps per bar
    int followedHostMeter = 0;     // the host meter the tabs last followed (numerator * 100 + denominator)

    Caption grooveCaption { "GROOVE", kit::Align::left }, patternCaption { "PATTERN", kit::Align::left },
        barsCaption { "BARS", kit::Align::left }, layerCaption { "EDIT LAYER", kit::Align::left },
        pressureCaption { "PRESSURE", kit::Align::left }, help { {}, kit::Align::left },
        meterCaption { "METER", kit::Align::left }, meterInfo { {}, kit::Align::left };
    std::array<kit::TextButton, meterTabs.size()> meterButtons;
    kit::TextField grooveName, patternName;
    std::array<kit::TextButton, numPatterns> patternButtons;
    kit::ComboBox barsBox, layerBox, pressureBox, bassScaleBox, bassLowBox;
    Caption bassCaption { "BASS", kit::Align::left };
    kit::TextButton undoButton { "Undo" }, redoButton { "Redo" }, copyButton { "Copy" }, pasteButton { "Paste" },
        clearButton { "Clear pattern" }, revertButton { "Revert" }, saveButton { "Save as User" },
        deleteButton { "Delete" }, prevPage { "<" }, nextPage { ">" };

    // Painting with the mouse: the value set by the press is applied to every cell dragged over.
    int dragVoice = -1;
    char dragValue = '.';
    int lastDragStep = -1;
    int dragBassStart = -1;   // dragging a bass note's length
    float playhead = -1.0f;
    kit::Watch alive;         // menus and questions answer later: only while the editor is there
};
} // namespace jung::window
