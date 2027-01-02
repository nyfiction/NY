// Jung's window on eacp (1.1.0, the makeasound plan's step 4), laid out in 1280 x 728 design units and shown at 87.5 %
// (1120 x 637 points), as the window has been since 0.28.0:
//
//   top bar    NY, JUNG, version, GROOVE / NOTES, SHOWOFF (the star), KBD 2, 1st, PLAY AT, the preset menu, SWITCHING + Edit, EDIT GROOVE, outputs,
//              MASTER
//   strips     8 voices and the bass: click one to edit it
//   KIT row    the kit menu, SAVE KIT, DELETE, SHARE (the bass selected: BASS KIT, SAVE BASS, DELETE, IMPORT SAMPLES)
//   panel      the selected voice's (or the bass's) sound
//   sequencer  Groove, variation, pressure, the 12 pattern pads; EDIT GROOVE swaps the panel and sequencer for the editor
//   notes      NOTES mode (1.11.0): the drum keys and their settings, in the sequencer's place (NotesPanel.h)
//   footer     the sample library (or a song-load warning)
//   overlays   the sample editor, IMPORT SAMPLES, SUGGEST EQ, the preset keys, Showoff, and the dialog card
//
// It needs only the engine (JungEngine.h) and somewhere to send the host's edit gestures (Edits): the plug-in shell, a
// test or a tool builds it the same way. The window's timer (30 Hz) refreshes everything from the engine's state.

#pragma once

#include "AboutCard.h"
#include "Controls.h"
#include "Dialogs.h"
#include "GrooveEditor.h"
#include "ImportPanel.h"
#include "Panels.h"
#include "PresetKeysPanel.h"
#include "SampleViewer.h"
#include "SoundsPanel.h"
#include "Sequencer.h"
#include "ShowoffOverlay.h"
#include "ShowoffStage.h"
#include "Strips.h"
#include "TonePanel.h"
#include "NotesPanel.h"
#include "BassKitRow.h"
#include "Kit/Tooltip.h"

#include <array>
#include <chrono>
#include <memory>

namespace jung::window
{
// SHOWOFF as a small star (1.11.0): cream = off, on amber with the mode's number beside it
class StarButton final : public kit::TextButton
{
public:
    using kit::TextButton::TextButton;
    void paint (Painter&) override;
};

class JungWindow final : public kit::Component, private kit::Timer
{
public:
    static constexpr float width = 1280.0f, height = 728.0f;   // design units
    static constexpr float shownScale = 0.875f;                  // on screen: 1120 x 637

    JungWindow (JungEngine&, Edits&);
    ~JungWindow() override;

    void paint (Painter&) override;
    void resized() override;
    kit::TipHost* tipHost() override { return &tips; }

    void startRefreshing();
    void stopRefreshing() { stopTimer(); }
    void refreshNow();
    // One tick (the timer, tests): a reading in, the one that is heard now drawn
    void showReading (const Live& now, double waitSeconds, std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now());

    // For the tests (what the old window offered them).
    Context& getContext() { return context; }
    const std::set<std::string>& getBindings() const { return context.bindings; }
    void selectVoice (int voice);
    int getSelectedVoice() const { return selected; }
    bool isShowingSampleControls() const;
    bool isShowingBassPanel() const { return bassPanel->isVisible(); }
    std::string getStripName (int voice) const { return strips[(size_t) voice]->getSoundName(); }
    bool stripHasWarning (int voice) const { return strips[(size_t) voice]->hasWarning(); }
    bool stripShowsOutput (int voice) const { return strips[(size_t) voice]->isShowingOutput(); }
    VoiceStrip& getStrip (int v) { return *strips[(size_t) v]; }
    BassStrip& getBassStrip() { return *bassStrip; }
    VoicePanel& getVoicePanel (int v) { return *panels[(size_t) v]; }
    BassPanel& getBassPanel() { return *bassPanel; }
    SequencerPanel& getSequencer() { return *sequencer; }
    NotesPanel& getNotesPanel() { return *notesPanel; }           // 1.11.0
    ChoiceButtons& getModeButtons() { return playMode; }
    kit::TextButton& getStandardKeysButton() { return standardKeysButton; }
    bool isShowingNotes() const { return notesPanel->isVisible(); }
    void showGrooveEditor (bool show);
    bool isShowingGrooveEditor() const { return grooveEditor->isVisible(); }
    GrooveEditor& getGrooveEditor() { return *grooveEditor; }
    kit::ComboBox& getKitBox() { return kitBox; }
    kit::ComboBox& getBassKitBox() { return bassKits.box; }
    kit::ComboBox& getPresetBox() { return presetBox; }
    kit::TextButton& getSwitchPresetButton() { return switchPreset.button; }
    kit::TextButton& getPresetKeysEditButton() { return presetKeysEditButton; }
    kit::TextButton& getShowoffButton() { return showoffButton; }
    kit::TextButton& getEndOnOneButton() { return endOnOne.button; }
    LongPressButton& getKeyboardsButton() { return keyboardsButton; }
    kit::TextButton& getShareButton() { return shareButton; }
    kit::TextButton& getImportButton() { return importButton; }
    PresetKeysPanel& getPresetKeysPanel() { return *presetKeysPanel; }
    SampleViewer& getSampleViewer() { return *sampleViewer; }
    SoundsPanel& getSoundsPanel() { return *soundsPanel; }          // 1.12.0
    void openSounds (int voice);                                    // (an ordinary voice: its sample becomes its first sound)
    ImportPanel& getImportPanel() { return *importPanel; }
    TonePanel& getTonePanel() { return *tonePanel; }
    ShowoffOverlay& getShowoffOverlay() { return *showoffOverlay; }
    ShowoffStage& getShowoffStage() { return *showoffStage; }
    Dialogs& getDialogs() { return dialogs; }
    AboutCard& getAboutCard() { return about; }       // 1.1.1
    LogoButton& getLogoButton() { return logoButton; }
    GuideHelpButton& getGuideButton() { return guideButton; }
    kit::TooltipLayer& getTooltips() { return tips; }
    ShowoffStage::Input showoffStageInput() const;
    showoff::Snapshot showoffSnapshot() const;
    void openImportPanel();
    void importBundleFrom (const std::filesystem::path&);
    // 0.78.0: imports a recording into `slot` (a drum voice or the bass) as a user sample and opens the sample editor on
    // it. False with the reason; report = what was found.
    bool importAudioFrom (const std::filesystem::path&, int slot, std::vector<std::string>& report, std::string& error);

    // The footer's sample library path, when set: every published picture shows the installed path, never a test
    // machine's temporary folder. Empty = the real path.
    static inline std::string shownLibraryPath;

private:
    Waiting waiting;
    ny::HeardDelay<Live> heardDelay;   // 1.5.1 (Live.h)
    void refreshAll();
    void timerCallback() override;   // 30 Hz: lights, meters, pads; slower things every 6th tick

    // Edits forwarded to the host, and the window's own (the master knob and buttons) through the same Context.
    Context context;
    int selected = 0, ticks = 0;
    std::string report, tempoText, lastKeyText;

    Knob master;
    std::array<std::unique_ptr<VoiceStrip>, numVoices> strips;
    std::array<std::unique_ptr<VoicePanel>, numVoices> panels;
    std::unique_ptr<BassStrip> bassStrip;
    std::unique_ptr<BassPanel> bassPanel;
    std::unique_ptr<SequencerPanel> sequencer;
    std::unique_ptr<NotesPanel> notesPanel;       // 1.11.0: in the sequencer's place in NOTES mode
    std::unique_ptr<GrooveEditor> grooveEditor;
    kit::TextButton editGrooveButton { "EDIT GROOVE" };
    ChoiceButtons playMode;                      // GROOVE / NOTES (1.11.0)
    kit::TextButton standardKeysButton { "Standard keys" };
    int shownNotes = -1;
    void showPlayMode();
    uint32_t stageDrumHits = 0;   // SHOWOFF 2 in NOTES mode: it plays along while keys are played
    double stageDrumMs = -1.0e9;
    kit::ComboBox presetBox;
    int shownPreset = -2;   // 0.104.0: the preset the menu was last filled for (its genre ticked)
    void fillPresetBox (int preset);

    ToggleButton endOnOne;                       // "1st" (0.61.0)
    LongPressButton keyboardsButton { "KBD 2" };  // 0.79.0
    ToggleButton switchPreset;                   // SWITCHING (0.27.0 / 0.28.0)
    kit::TextButton presetKeysEditButton { "Edit" };
    StarButton showoffButton { "SHOWOFF" }; // 0.58.0 / 0.65.0: Off -> 1 -> 2
    void setShowoffMode (int mode);

    kit::ComboBox outputsBox;                    // "Stereo Output" / "Multi-Output" (0.26.0)

    kit::ComboBox kitBox;
    kit::TextButton saveKitButton { "SAVE KIT" }, deleteKitButton { "DELETE" }, shareButton { "SHARE" };
    std::vector<std::string> kitItemIds;
    int kitListRevision = -1;
    void rebuildKitList();
    void refreshKitBox();
    void askKitName();
    void showShareMenu (kit::Component* under = nullptr);
    void exportBundleTo (const std::filesystem::path&, bool wholePreset);
    void importAudio (int slot);

    BassKitRow bassKits { context };
    kit::TextButton importButton { "IMPORT SAMPLES" };
    void updateKitRow();
    void showSelectedPanel();

    std::unique_ptr<PresetKeysPanel> presetKeysPanel;
    std::unique_ptr<SampleViewer> sampleViewer;
    std::unique_ptr<SoundsPanel> soundsPanel;
    std::unique_ptr<ImportPanel> importPanel;
    std::unique_ptr<TonePanel> tonePanel;
    std::unique_ptr<ShowoffStage> showoffStage;
    std::unique_ptr<ShowoffOverlay> showoffOverlay;
    Dialogs dialogs;
    AboutCard about;          // 1.1.1: the JUNG name opens it
    LogoButton logoButton;
    GuideHelpButton guideButton;   // 1.7.1: the Getting Started guide (footer, bottom left)
    kit::TooltipLayer tips;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool> (true);   // callbacks from the file panels check it

    Box tempoArea() const { return { presetBox.getX() - 8 - 82, 14, 82, 32 }; }
    Box versionArea() const { return { 24 + 128, 20, 70, 20 }; }
    Box modeArea() const { return { versionArea().x + 52, 16, 124, 28 }; }
    Box showoffArea() const { return { modeArea().getRight() + 7, 20, 26, 20 }; }
    Box keyboardsArea() const { return { showoffArea().getRight() + 6, 20, 42, 20 }; }
    Box endOnOneArea() const { return { tempoArea().x - 5 - 34, 16, 34, 28 }; }
    Box kitLabelArea() const;
};
} // namespace jung::window
