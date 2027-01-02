// The SOUNDS panel (1.12.0, the owner: "the voice and its samples are edited in a separate panel, because the main panel is big
// and busy enough"). Over the whole window, for one drum voice that holds several sounds (Source/Sounds.h):
//   left    the voice's sounds: name, recordings, what plays them, where they sit left to right; click = hear; Add a sound...
//   middle  the chosen sound's recordings, a row per strength, the takes of a strength in turn: click = hear, double-click =
//           the sample editor, right-click = move to another strength / remove; + or an audio file dropped on a row adds one
//   below   the sound's own settings, added to the voice's: LEVEL PAN TUNE DECAY LO-PASS VELOCITY HUMANIZE, the Groove part and
//           the NOTES keys that play it, what a new hit stops
// Everything is heard at once. Undo / Redo / Revert; the kit reads "(edited)" until it is saved.
#pragma once

#include "Controls.h"
#include "../Samples/Recordings.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace jung::window
{
// A knob for a number that is no parameter (a sound's setting): drag, double-click = its default; its value under its name
class NumberKnob final : public kit::Component
{
public:
    // middle > low: the value at 12 o'clock (a frequency's or a time's range)
    NumberKnob (std::string caption, float low, float high, float normal, bool bipolar, float middle = 0.0f);
    std::function<std::string (float)> textOf;
    std::function<void()> onStart;             // a gesture begins
    std::function<void (float)> onChange;
    void setValue (float v) { if (v != value) { value = v; repaint(); } }
    float getValue() const { return value; }
    void dragBy (float pixels);                // tests
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDrag (const kit::Mouse&) override;
    void mouseUp (const kit::Mouse&) override;
    void mouseDoubleClick (const kit::Mouse&) override;

private:
    float toPosition (float v) const;
    float fromPosition (float p) const;
    void change (float v);
    std::string caption;
    float low, high, normal, skew = 1.0f, value = 0.0f, startPosition = 0.0f;
    bool bipolar, dragging = false, moved = false;
};

class SoundsPanel final : public kit::Component, public eacp::UI::FileDropTarget, private kit::Timer
{
public:
    explicit SoundsPanel (Context&);

    bool open (int voice);                     // false if the voice holds no sounds
    void close();
    std::function<void (int slot)> onEditSample;       // the sample editor on a sound's slot
    std::function<void()> onSaveKit, onShare, onClosed;

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseDoubleClick (const kit::Mouse&) override;
    void mouseMove (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;
    bool isInterestedInFileDrop (const eacp::Vector<std::string>& files) override;
    void filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point) override;
    void kitSaved() { madeHere.clear(); }      // a saved kit may use the samples made here

    // What the controls do (tests call these)
    int getVoice() const { return voice; }
    int getSelected() const { return selected; }       // its place in the kit's list
    int getChosenZone() const { return chosen; }
    void select (int sound);
    void edit (const std::function<void (std::vector<Sound>&)>&);   // one undo step
    void undo();
    void redo();
    void revert();
    bool addSound (const std::string& sampleId);
    bool takeFromVoice (int other);                    // another voice's sounds (or its own sample) come here
    void moveTo (int otherVoice);
    void removeSelected();                             // the only one left: back to an ordinary voice
    bool addRecording (const std::filesystem::path&, int row, std::string& error);
    bool setRecordingRow (int zone, int row);
    bool removeRecording (int zone);
    const std::vector<recordings::Recording>& getRecordings() const { return shown; }
    Box cardArea (int place) const;
    Box recordingArea (int index) const;
    Box addArea (int row) const;                       // the + at the end of a row
    NumberKnob& getKnob (int i) { return *knobs[(size_t) i]; }   // LEVEL PAN TUNE DECAY LO-PASS VELOCITY HUMANIZE
    kit::ComboBox& getPartBox() { return partBox; }
    kit::ComboBox& getKindBox() { return kindBox; }
    kit::ComboBox& getStopsBox() { return stopsBox; }
    kit::TextButton& getRemoveButton() { return removeButton; }
    kit::TextButton& getShareButton() { return shareButton; }
    static constexpr int numKnobs = 7;

private:
    Context& context;
    kit::Watch watch;
    int voice = 0, selected = -1, chosen = 0;
    std::vector<Sound> opened;
    std::vector<std::vector<Sound>> undoStack, redoStack;
    std::vector<std::string> madeHere;                 // user samples made since it opened; the unused ones go when it closes
    std::shared_ptr<SampleData> sample;                // the chosen sound's own copy, for the pictures
    std::string sampleShown;
    std::vector<recordings::Recording> shown;
    std::vector<std::vector<float>> shapes;            // each recording's outline, 0..1
    bool byStrength = false;
    std::array<uint32_t, maxSounds> lastHits {};
    std::array<float, maxSounds> lights {};
    std::array<std::unique_ptr<NumberKnob>, (size_t) numKnobs> knobs;
    kit::ComboBox partBox, kindBox, stopsBox;
    kit::TextButton undoButton { "Undo" }, redoButton { "Redo" }, revertButton { "Revert" }, shareButton { "SHARE" }, saveButton { "Save kit..." },
        doneButton { "Done" }, addButton { "+   Add a sound..." }, moveButton { "Move to voice..." }, removeButton { "Remove sound" };

    void timerCallback() override;
    void refresh();                                    // after any change: the list, the recordings, the controls
    void loadPicture();
    std::vector<int> own() const { return context.engine.soundsOfVoice (voice); }
    Sound current() const;
    void set (std::vector<Sound>);                     // plays and shows a list (undo, redo, edits)
    bool replaceSample (std::unique_ptr<SampleData>, std::string& error);
    void showAddMenu();
    void showMoveMenu();
    void showRecordingMenu (int index, const kit::Mouse&);
    void chooseRecording (int row);
    void hear (int sound, int zone);
    int rowAt (kit::Point) const;
    int takesIn (int row) const;
    float cellWidth() const;
    float cardPitch() const;
    Box card() const { return { 17.0f, 17.0f, 1246.0f, 694.0f }; }
    Box main() const { return { 308.0f, 84.0f, 935.0f, 608.0f }; }
};
} // namespace jung::window
