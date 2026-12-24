#pragma once
// The window's content: tabs, toolbar, the active tab's view, the meters, the transport and the status bar. It
// performs every command (menus, shortcuts, buttons) on the active tab, and owns the open documents.
// 0.45.0: on Wuv's UI kit (eacp) - no JUCE.
#include "DocView.h"
#include "DocTabs.h"
#include "Toolbar.h"
#include "TransportBar.h"
#include "Meters.h"
#include "Audio/OutputDevice.h"
#include "Theme.h"
#include "Core/FileIO.h"
#include "Core/Effects.h"
#include "Core/Presets.h"
#include "Core/Chain.h"
#include "Core/Settings.h"
#include "Core/SavePresets.h"
#include "TransportPanel.h"
#include "Notes.h"
#include "AboutCard.h"
#include "ProgressWindow.h"
#include "AnalysisWindows.h"
#include "RecordWindow.h"
#include "Kit/Menus.h"
#include "Kit/Window.h"
#include <filesystem>
#include <map>

namespace wuv
{
class BatchWindow;

class MainComponent : public ui::Component,
                      public ui::CommandTarget,
                      public eacp::UI::FileDropTarget,
                      private ui::Timer
{
public:
    MainComponent (ui::Commands&, Settings&);
    ~MainComponent() override;

    void openFiles (const std::vector<std::filesystem::path>&);
    void openDocument (std::unique_ptr<AudioDocument>);
    // Asks about unsaved files one by one, then calls done (true = all handled, false = cancelled)
    void closeAll (std::function<void (bool)> done);
    std::string windowTitle() const;
    DocView* activeView() const { return active >= 0 && active < (int) views.size() ? views[(size_t) active].get() : nullptr; }
    void selectTab (int);

    // --- Component ---
    void paint (ui::Painter&) override;
    void resized() override;
    bool keyPressed (const ui::Key&) override;
    float minimumWidth() const;   // the window's (1.0.21): the toolbar and top bar always fit one row
    AboutCard& aboutCard() { return about; }   // --about-links
    void showAbout() { about.show(); }   // the Wuv menu's About Wuv (0.46.0)
    bool isAboutShown() const { return about.isVisible(); }   // the plain shortcuts (Space, M, R, L, Delete, arrows...)
    // --- commands ---
    std::vector<int> allCommands() override;
    void commandInfo (int, ui::CommandInfo&) override;
    bool perform (int) override;
    // --- the menu bar (rebuilt when what it lists changes: onMenusChanged) ---
    std::vector<ui::Menu> menus();
    std::function<void()> onMenusChanged;
    // --- drops ---
    bool isInterestedInFileDrop (const eacp::Vector<std::string>&) override;
    void filesDropped (const eacp::Vector<std::string>&, eacp::UI::Point) override;

    std::function<void()> onTitleChanged;
    void showStatus (const std::string& message);   // shown in the status bar for a few seconds
    void askTimeStretch (int mode);                // 0 = time stretch, 1 = change speed
    void timeStretch (int mode, double percent);   // percent = the new length
    // For --snapshot: an effect's dialog (with settings "i=value,...") drawn as a picture, or applied
    // (presetName: a factory or user preset applied first)
    eacp::Graphics::Image effectDialogImage (const std::string& effectName, const std::string& settings, const std::string& presetName = {});
    void applyEffectByName (const std::string& effectName, const std::string& settings, const std::string& presetName = {});
    // For --snapshot: the Effect Chain window with a chain picked, drawn as a picture; or that chain applied
    eacp::Graphics::Image chainDialogImage (const std::string& chainName, bool analyse = false, bool preview = false);
    eacp::Graphics::Image outputDeviceImage();   // the Output Device window's content (0.29.0)
    OutputDevice& outputDevice() { return output; }   // for --snapshot --output-device
    std::string playCheck (double seconds);           // --snapshot --play-check: plays the active tab, says what went out
    eacp::Graphics::Image markerListImage();   // the Markers and Regions window
    eacp::Graphics::Image analysisImage (bool spectrum);   // the Spectrum / Loudness window
    void saveActiveAs (const std::filesystem::path&);
    void discardActiveTab();   // snapshots: close the tab as "Don't Save" would
    // Applies a chain; when a Room Tone Analysis step in it ran, shows what it found and did (0.16.1, the owner)
    void applyChain (const EffectChain&, bool withTail);   // asks first when it would room-match twice in a row (0.32.0)
    void applyChainNow (const EffectChain&, bool withTail, std::function<void()> then = {});
    // (1.2.0) after a chain treated two microphones, one per side: asks whether to bring the voices closer together
    // (the owner: after processing) - for a Podcast chain into mono (L = R, the owner), else narrower; the answer
    // applies "Narrow Voices" as its own undo step
    void askNarrowVoices (const TwoMicResult&, const std::string& chainName);
    std::function<void (const std::string&)> onRoomReport;   // snapshots: print instead of a window
    bool hideOutputName = false;   // the release screenshot: no audio device names in the status bar
    bool synchronousWork = false;  // --snapshot: effects render on the spot (no thread, no progress window)
    std::vector<std::function<void()>> whenIdle;   // run once an effect's progress card has gone (1.2.0)
    bool isWorking() const { return working; }   // an effect / chain rendering (1.0.2): commands wait
    // The bottom bar's Save (0.15.0): its format / rate / bits for the active tab; in place when that is the file's
    // own WAV / AIFF / FLAC at its own rate, else asks where (`to` given: writes there, for snapshots)
    void saveFromBar (const std::filesystem::path& to = {});
    bool setSaveChoice (const std::string& kindRateDetail);   // snapshots: "mp3,48000,192"
    void applyChainByName (const std::string& chainName);

    Meters& levelMeters() { return meters; }   // for --snapshot --meters
    std::string snapshotTakeName;               // for --snapshot: a take saved under this name, without the window
    // (1.0.13) Breath Reduction: the first-Apply notice, and the toolbar's button (for --snapshot)
    static const char* const breathNoticeTitle;
    static const char* const breathNoticeText;
    // (1.2.0) two microphones, one per side: the question before a voice chain runs (for --snapshot too)
    static const char* const twoMicTitle;
    static std::string twoMicQuestion (bool mono);
    static bool podcastChain (const std::string& chainName);
    bool toolbarBreathShown() const { return toolbar.breathButtonShown(); }
    bool toolbarBreathOn() const { return toolbar.breathOn(); }
private:
    ui::Commands& commands;
    Settings& settings;
    Player player;
    OutputDevice output { player, settings };   // where it plays (0.29.0 / 0.30.0; 0.35.0: through makeasound)
    AppState state { player };
    DocTabs tabs;
    Toolbar toolbar;
    TransportBar transport;
    Meters meters;
    TransportPanel transportPanel;
    // the empty screen's Record button (0.19.1, the owner): twice as wide as the transport's, under "Drop audio files here"
    AboutCard about;
    TransportPanel::Button emptyRecord { "Record", Icon::record, TransportPanel::recordRed(), colours::white };
    ui::Box dropBox() const;
    NotesPanel notes;
    std::vector<std::unique_ptr<DocView>> views;
    int active = -1;
    int untitledCount = 0;
    std::vector<std::filesystem::path> recent;   // Open Recent: newest first, 12 at most (settings "recentFiles")
    void addRecent (const std::filesystem::path&);
    std::string status;
    double statusUntil = 0;
    std::string lastTitle, lastMenus;
    int toolbarTick = 0;
    ui::Watch watch;

    // the clipboard (shared by every tab)
    static Buffer clipboard;
    static double clipboardRate;

    void timerCallback() override;
    void refreshTabs();
    void closeTab (int index, std::function<void (bool)> done = {});
    void removeTab (int index);   // no questions (a take not saved is deleted)
    void save (DocView&, bool saveAs, std::function<void (bool)> done = {});
    void saveNow (DocView&, bool saveAs, std::function<void (bool)> done);
    // The first Save asks for the save folder (once); then calls then (false = cancelled) - 0.18.0
    void ensureSaveFolder (std::function<void (bool)> then);
    bool isTemporary (const AudioDocument&) const;
    void writeFile (DocView&, const std::filesystem::path&, const SaveOptions&, std::function<void (bool)> done);
    void saveTake (DocView&, const SaveOptions&, std::function<void (bool)> done);   // a new recording: name + folder (0.26.0)
    void chooseFileAndWrite (DocView&, const SaveOptions&, std::function<void (bool)> done);
    std::filesystem::path startFolder() const;   // where file panels open
    void open();
    void revert();
    bool processRange (const std::string& name, const std::function<void (Buffer&, int mask)>& fn, bool needsRange = false);
    void wholeFile (const std::string& name, Buffer audio, double rate);
    void playStop();
    // effects (M4)
    std::map<std::string, std::shared_ptr<Effect>> effectSettings;   // each effect opens with its last settings
    std::shared_ptr<Effect> lastEffect;
    std::shared_ptr<const NoiseProfile> noiseProfile;   // Capture Noise Profile (kept while Wuv is open)
    UserPresets userPresets;   // the user's effect presets and chains: Presets.xml next to the settings file
    std::shared_ptr<EffectChain> chain;   // the Effect Chain window's chain (kept while Wuv is open)
    void openChain (const std::string& presetName = {});   // presetName: load that saved chain first (the toolbar's edit button)
    void applyNamedChain (const std::string& name);       // the toolbar's Apply
    // (1.0.13) the toolbar's breath button on a chain: its Breath Reduction steps on or off; true if any is on
    bool applyBreathSwitch (EffectChain&);
    std::vector<ChainPreset> allChains() const;            // the ready chains, then the user's
    ui::PopupMenu fadeCurvePopup (bool fadeIn);
    ui::Menu fadeCurveMenu (bool fadeIn);
    void setFadeCurve (bool fadeIn, FadeCurve);
    void openMarkerList();
    std::unique_ptr<ToolWindow> spectrumWin, loudnessWin;   // the analysis windows (float beside the main one)
    // the Record and Batch Process windows (closing one frees what it holds: the input, the files)
    struct RecordShown { std::unique_ptr<RecordWindow> content; std::unique_ptr<ui::Window> window; };
    struct BatchShown { std::unique_ptr<BatchWindow> content; std::unique_ptr<ui::Window> window; };
    std::unique_ptr<RecordShown> recordWin;
    std::unique_ptr<BatchShown> batchWin;
    void openRecordWindow();
    void openBatchWindow();
    void showAnalysisWindow (bool spectrum);
    void setView (ViewMode);
    void exportRegionsOf (DocView&);
    bool lastTail = true;
    ui::PopupMenu effectsPopup();
    ui::Menu effectsMenu();
    void openEffect (const std::string& name);
    void prepareNoiseProfile (Effect&);        // for windows that preview: the captured profile, else estimated now
    void useCapturedNoiseProfile (Effect&);    // for Apply (1.0.4): only a captured one; the render estimates the rest
    // renders on a worker thread behind a ProgressWindow (1.0.2), then makes the edit; `then` runs after it
    void applyEffect (const Effect&, bool withTail, std::function<void()> then = {});
    bool working = false;
    ProgressWindow progressCard;   // (1.0.5: a card inside the window)
    void loadSettings();
    void saveSettings();
    bool hasDoc() const { return activeView() != nullptr; }
    AudioDocument* doc() const { auto* v = activeView(); return v != nullptr ? &v->document() : nullptr; }
};
} // namespace wuv
