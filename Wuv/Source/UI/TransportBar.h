#pragma once
// Under the waveform (the play / record buttons moved to TransportPanel, top right, in 0.17.0): the position clock; the selection's start,
// end and length (type a time and press Return to change them); time / samples; the Waveform / Spectrogram / Split
// switch (0.20.0, from the toolbar; the visible range field was removed); and (0.15.0,
// the owner) Save with the format and its settings: WAV / AIFF / FLAC (sample rate, bits), MP3 / AAC (sample rate,
// bitrate). The settings belong to the tab (DocView::saveChoice) and start as the file's own. 0.45.0: on Wuv's UI kit.
#include "Icons.h"
#include "Commands.h"
#include "DocView.h"
#include "Kit/Widgets.h"
#include "Kit/Menus.h"
#include "Core/SavePresets.h"

namespace wuv
{
class TransportBar : public ui::Component
{
public:
    TransportBar (ui::Commands&, AppState&);
    void setDocView (DocView* v) { view = v; showSaveChoice(); refresh(); }
    void showSaveChoice();   // the active tab's choice into the selectors
    std::function<void()> onSave;
    void refresh();   // called ~20 times a second
    void resized() override;
    void paint (ui::Painter&) override;
private:
    ui::Commands& commands;
    AppState& state;
    DocView* view = nullptr;
    ui::TextField position;   // (1.0.23, the owner: framed like the selection fields; empty with no file)
    struct Field { ui::Label caption; ui::TextField editor; };
    Field selStart, selEnd, selLength;
    std::unique_ptr<IconButton> viewWave, viewSpectro, viewSplit;
    // one toggle (0.18.2, the owner): shows the unit in use, a click switches Time <-> Samples
    ui::Label unitCaption { "DISPLAY UNITS" }, positionCaption { "POSITION" };
    ui::TextButton unitToggle { "Time" };
    ui::TextButton save { "Save" };
    struct Choice { ui::Label caption; ui::ComboBox box; };
    Choice preset, format, rate, detail;   // detail: bits (WAV / AIFF / FLAC) or bitrate (MP3 / AAC); preset (1.0.7)
    void choiceChanged();
    void presetChosen();
    static constexpr int customId = 100;
    void remember();   // the user's choice: AppState::saveChoiceChosen
    void fillDetail();
    void commit (Field&);
    void setupField (Field&, const std::string& caption, bool editable);
};
} // namespace wuv
