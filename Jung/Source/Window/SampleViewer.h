// The sample zone editor (0.75.0 the viewer, 0.76.0 editing: phase 2 of the sample editor; 1.1.0 on eacp).
//
// Opened by the ZONES button next to a sample menu (a drum voice's or the bass's), over the whole window (plugin windows
// in Logic handle child windows badly). It decodes its own copy of the sample (the "source") and shows:
//   - the whole file with its zones (bass: the takes; a drum voice: the slices its SLICES setting plays), numbered;
//     a bass zone tinted by its tag (teal = a take for short notes, amber = for held notes); parts of the file no zone
//     uses are dark
//   - the selected zone, larger, with a little of the file around it: drag its start or end handle to trim it; a click
//     inside sets the split point
//   - its settings: bass ROOT, TUNE (a correction in cents), GAIN, TAG, DETECT (finds the root and tune); drums GAIN;
//     SPLIT (at the split point) and DELETE; bass REACH for the whole sample
//   - bass: the keyboard map E0..C4 (which zone each note plays, how far it is pitched: BassVoice::pickZone itself);
//     drums: the slice list
// Every change is heard at once: the edit is rendered (ZoneEdit.h) and handed to the voice (SampleManager::
// publishEdited). Nothing on disk changes until Save (a user sample: overwrite) or Save As (a new user sample in Jung's
// own user folder). Revert goes back to the file; Undo / Redo (200 steps). Done with unsaved changes asks first.
//
// While it is open, every MIDI key auditions this sample (JungEngine::auditionSlot): the bass plays an octave below
// the key's MIDI pitch (0.78.1: Logic's key names then match the editor's) (the short-note or held-note takes, HELD
// NOTES switch), a drum voice plays slice 1 from C1 (MIDI 36) up; the zone a key plays is selected. The patterns don't
// play this voice meanwhile.

#pragma once

#include "Controls.h"
#include "../Samples/ZoneEdit.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace jung::window
{
// A number with - and + beside it (ROOT, TUNE, GAIN, REACH): click them or drag them up / down; click the number to
// type one. Not a parameter: the editor reads and sets it.
class NumberBox final : public kit::Component
{
public:
    NumberBox (double min, double max, double step);
    void setValue (double v, bool notify = false);
    double getValue() const { return value; }
    std::function<std::string (double)> textOf;
    std::function<void()> onValueChange;

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;

private:
    double min, max, step, value = 0.0, dragStart = 0.0;
    enum class Press { none, text, up, down };
    Press pressed = Press::none;
    bool dragged = false;
    std::unique_ptr<kit::TextField> typing;
    kit::Watch watch;
    Box textArea() const;
    Box upArea() const;
    Box downArea() const;
    void change (double v);
    void startTyping();
    void finishTyping (bool keep);
};

class SampleViewer final : public kit::Component, private kit::Timer
{
public:
    explicit SampleViewer (Context&);
    ~SampleViewer() override;

    // slot: 0..7 a drum voice, SampleManager::bassSlot the bass. False (and stays closed) if that slot has no sample.
    bool open (int slot);
    void close();          // closes at once (unsaved edits are dropped: the voice goes back to its file)
    void requestClose();   // Done: asks first if there are unsaved edits

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;
    void mouseMove (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    struct Zone   // what the viewer shows of a zone (source frames)
    {
        int start = 0, end = 0;
        int root = -1, tag = -1;
        float peakDb = -120.0f, rmsDb = -120.0f;
        int kind = -1;                          // 0.89.0, zone scheme 2 (Engine/ZoneKinds.h)
        std::array<int, 2> chord { -1, -1 };    // a chord zone's [lower, upper]
    };
    struct MapEntry { int zone = -1; int shift = 0; int alternatives = 1; int kind = -1; };

    // For tests and the map.
    static constexpr int mapLow = 16, mapHigh = 60;   // E0 .. C4 (C4 = middle C)
    int getSlot() const { return slot; }
    const std::vector<Zone>& getZones() const { return zones; }
    int getSelectedZone() const { return selected; }
    void selectZone (int z);
    bool isBass() const;
    MapEntry mapFor (int note, bool held) const;   // bass only
    std::string getTitle() const { return title; }
    static std::string noteName (int note);   // scientific names: 28 = E1 (41 Hz), the bass's lowest string

    // Editing (the buttons call these; tests too).
    const EditState& getState() const { return state; }
    void edit (const std::function<void (EditState&)>& change);   // one undo step, heard at once
    bool hasUnsavedEdits() const { return state != saved; }
    void undo();
    void redo();
    void revert();
    bool splitSelected (int frame);
    bool deleteSelected();
    bool detectSelected();
    bool save (std::string& error);                                  // a user sample: overwrite it
    bool saveAs (const std::string& name, std::string& error);       // a new user sample; the voice plays it
    bool canSave() const;
    std::string getSampleId() const { return sampleId; }

    bool kinded() const;   // 0.89.0: a zone-scheme-2 sample (its zones have kinds)
    kit::ComboBox& getKindBox() { return kindBox; }
    kit::ComboBox& getHeldChoiceBox() { return heldChoiceBox; }

private:
    int voiceOfSlot() const;                     // the voice it is edited for
    void useSample (const std::string& id);      // the slot (and its sound, 1.12.0) plays the saved file
    Context& context;
    kit::Watch watch;
    int slot = -1, selected = 0, sliceChoiceAtOpen = -1;
    std::string sampleId, category;
    std::unique_ptr<SampleData> source;
    SampleData mapData;   // the edited zones' roots / tags (no audio): what the map asks pickZone
    std::vector<float> mono;
    EditState state, saved;
    std::vector<EditState> undoStack, redoStack;
    std::vector<Zone> zones;
    std::string title, subtitle, infoLine;
    double bpm = 0.0;

    // the zone view
    enum class Drag { none, start, end };
    Drag drag = Drag::none;
    int viewFrom = 0, viewTo = 0;   // frozen while dragging
    int cursor = -1;                // the split point (source frame), -1 none
    int lastAuditionCount = 0;
    bool onHandle = false;

    kit::TextButton doneButton { "Done" }, undoButton { "Undo" }, redoButton { "Redo" }, revertButton { "Revert" },
        saveButton { "Save" }, saveAsButton { "Save As..." };
    kit::TextButton detectButton { "DETECT" }, splitButton { "SPLIT" }, deleteButton { "DELETE" }, heldButton { "HELD NOTES" };
    NumberBox rootBox { 0, 127, 1 }, centsBox { -100, 100, 1 }, gainBox { -24, 12, 0.5 }, reachBox { 0, 12, 1 };
    kit::ComboBox tagBox;
    kit::ComboBox kindBox, heldChoiceBox;   // 0.89.0: zone scheme 2 (in place of tagBox)

    Box box() const;
    Box overviewArea() const;
    Box zoneArea() const;
    Box toolArea() const;
    Box detailArea() const;   // the bass's keyboard map, or the drums' slice list
    Box mapCell (int note, bool held) const;
    Box sliceCell (int z) const;
    bool tagged() const;

    void changed (bool publish);   // after the state changed: zones, map data, controls, the voice
    void syncControls();
    void updateView();
    int frameAt (float x) const;   // in the zone view
    float xOf (int frame) const;
    void timerCallback() override;
    void askName();
    void showSaveError (const std::string& error);
    void setSlices (int choice);

    void drawWave (Painter&, Box r, int from, int to, Color) const;
    void drawMap (Painter&) const;
    void drawSlices (Painter&) const;
    Color zoneColour (const Zone&) const;
};
} // namespace jung::window
