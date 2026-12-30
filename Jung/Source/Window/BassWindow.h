// JungBass's window (1.11.0): Jung's bass alone, for playing by hand. 1280 x 528 design units, shown at 87.5 % (1120 x 462),
// in Jung's look, its titles in the bass's teal:
//
//   top bar    NY, JUNGBASS, version, BASS KIT, SAVE BASS, DELETE, LAST NOTE, PAN, LEVEL
//   row        the bass's name and light, Synth / Sample, SHARE, IMPORT SAMPLES
//   panel      the bass's sound, as in Jung (Panels.h), DUCK listening to the side chain
//   notes      how it is played, and the keys (BassNotesPanel.h)
//   footer     the guide's "?", the sample library (or a song-load warning)
//   overlays   the sample editor, IMPORT SAMPLES, SUGGEST EQ, About, the dialog card: Jung's own
#pragma once

#include "AboutCard.h"
#include "BassKitRow.h"
#include "BassNotesPanel.h"
#include "Dialogs.h"
#include "ImportPanel.h"
#include "Panels.h"
#include "SampleViewer.h"
#include "TonePanel.h"
#include "Kit/Tooltip.h"

#include <chrono>
#include <memory>

namespace jung::window
{
class BassWindow final : public kit::Component, private kit::Timer
{
public:
    static constexpr float width = 1280.0f, height = 528.0f;   // design units
    static constexpr float shownScale = 0.875f;

    BassWindow (JungEngine&, Edits&);
    ~BassWindow() override;

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;
    kit::TipHost* tipHost() override { return &tips; }

    void startRefreshing();
    void stopRefreshing() { stopTimer(); }
    void refreshNow();
    void showReading (const Live& now, double waitSeconds, std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now());

    // For the tests
    Context& getContext() { return context; }
    const std::set<std::string>& getBindings() const { return context.bindings; }
    BassPanel& getBassPanel() { return bassPanel; }
    BassNotesPanel& getNotesPanel() { return notesPanel; }
    kit::ComboBox& getBassKitBox() { return bassKits.box; }
    kit::TextButton& getShareButton() { return shareButton; }
    ImportPanel& getImportPanel() { return *importPanel; }
    TonePanel& getTonePanel() { return *tonePanel; }
    SampleViewer& getSampleViewer() { return *sampleViewer; }
    Dialogs& getDialogs() { return dialogs; }
    AboutCard& getAboutCard() { return about; }
    GuideHelpButton& getGuideButton() { return guideButton; }
    const std::string& getSoundName() const { return soundName; }
    const std::string& getLastNoteText() const { return lastNote; }
    void importBundleFrom (const std::filesystem::path&);

private:
    void timerCallback() override;
    void refreshAll();
    void showShareMenu();
    Box nameArea() const;

    Context context;
    ny::HeardDelay<Live> heardDelay;
    int ticks = 0;
    std::string report, soundName, lastNote;
    uint32_t lastTriggers = 0;
    float light = 0.0f;

    Knob pan, level;
    ChoiceButtons mode;
    kit::TextButton shareButton { "SHARE" }, importButton { "IMPORT SAMPLES" };
    BassKitRow bassKits { context };
    BassPanel bassPanel;
    BassNotesPanel notesPanel;
    std::unique_ptr<SampleViewer> sampleViewer;
    std::unique_ptr<ImportPanel> importPanel;
    std::unique_ptr<TonePanel> tonePanel;
    Dialogs dialogs;
    AboutCard about;
    LogoButton logoButton;
    GuideHelpButton guideButton;
    kit::TooltipLayer tips;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool> (true);
};
} // namespace jung::window
