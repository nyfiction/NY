// The main window (M4; 1.3.0 on eacp): open a recording, check every note, then write.
//
//   top bar  NY | CHOP, the PRESET menu, the file's chip, the status, Record / Open / Clear, Held, Write
//   overview the whole recording, notes shaded by label (legend, summary and warnings in its title row)
//   Play     the instrument, the voices, Takes, Pitch, Repeat, the octave, MIDI in (the app), the mini keyboard, Now
//            playing and the shift bars
//   middle   the selected note close up over the note list (the keys under it)
//   right    Envelope + Volume, Effects, Keys & Aftertouch
//
// The analysis runs on a background thread (the window stays responsive). Every edit is applied on top of the
// analysis (Review) and saved at once next to the recording ("<file>.chop.json"), so reopening keeps it. The Write
// sheet and the Record panel are shown inside the window, over the rest (modal).

#pragma once

#include "Panels.h"
#include "Views.h"
#include "WriteSheet.h"
#include "About.h"
#include <GuideButton/GuideButton.h>
#include "Keymap.h"
#include "RecordPanel.h"
#include "../Review/Review.h"
#include "../Detect/TypeGuess.h"
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>

namespace sc::gui
{
class MainView final : public Widget, public eacp::UI::FileDropTarget
{
public:
    explicit MainView (Player&);
    ~MainView() override;

    void openFile (const std::filesystem::path&);     // analyses on a background thread
    bool openFileNow (const std::filesystem::path&);  // the same, waiting (the snapshot mode)
    void selectNote (int index);
    void chooseFile();
    void openRecorder (const std::filesystem::path& settingsFile = {});   // the Record panel
    void writeOutputs();                              // the Write sheet
    void showAbout();                                 // 2.0.1: About Chop (the Chop menu, a click on NY | CHOP)
    bool writeDefaults();                             // what the sheet offers by default, without asking (--write)
    std::unique_ptr<WriteSheet> makeWriteSheet();
    void processRecording (const std::filesystem::path& f) { writeWhenShown = true; openFile (f); }
    bool processRecordingNow (const std::filesystem::path& f) { writeWhenShown = true; return openFileNow (f); }
    bool canWrite() const { return audio != nullptr && ! shown.notes.empty() && ! written; }
    bool hasRecording() const { return audio != nullptr; }
    std::filesystem::path lastWrittenFolder() const { return lastWritten; }
    void showLastWritten();

    void draw (Canvas&) override;
    void resized() override;
    bool keyDown (const KeyEvent&) override;
    bool keyUp (const KeyEvent&) override;            // 2.14.0: a computer key's note released
    void showKeymap();                                // 2.14.0: the computer keys' map (the ? by the small keyboard)
    bool isInterestedInFileDrop (const eacp::Vector<std::string>& files) override;
    void fileDragEnter (const eacp::Vector<std::string>& files, eacp::UI::Point) override;
    void fileDragMove (const eacp::Vector<std::string>& files, eacp::UI::Point p) override { fileDragEnter (files, p); }
    void fileDragExit (const eacp::Vector<std::string>&) override { emptyState.setHighlighted (false); }
    void filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point) override;
    bool showCard (const eacp::Apps::AlertOptions&, std::function<void (int)> done);   // 2.1.0: a question as this window's card
    bool modalOpen() const;
    bool onlyAboutOpen() const { return about != nullptr; }   // (it types nothing: a host gets the keys it doesn't use)
    const AboutPanel* aboutForTest() const { return about.get(); }
    // 2.20.1: inside a music app the space bar is the host's (play / stop), not the note preview's
    void setSpaceToHost (bool host) { spaceToHost = host; }
    // The smallest window everything fits in (2.21.1, the owner: "a minimum height for the screen"; it was 680): the
    // Play rack with its MIDI-in menu, and the Record panel, need 800. The web page keeps it too (Web/page/index.html).
    static constexpr int minWidth = 1000, minHeight = 800;
    bool mouseWheelMove (const MouseEvent&) override;   // a wheel nothing else used: the web page scrolls
    void mouseDown (const MouseEvent&) override;   // (takes the keys)

    // for the snapshot mode and checks
    void followProcessor() { syncControls(); }
    ChoiceBox& presetBoxForTest() { return presetBox; }
    std::vector<MenuItem> presetMenuForTest (int& markedId) { return presetMenu (markedId); }
    void choosePresetForTest (int id) { choosePreset (id); }
    void timerTickForTest() { tick(); }
    int playingForTest() const { return playingShown; }   // 2.21.2: the note shown as playing
    void pickInstrumentForTest (int i) { pickInstrument (i); }
    void clearForTest() { clearAll(); }
    bool busyForTest() const { return analysing || waitingForTakes; }
    bool progressShownForTest() const { return progressOverlay.isVisible(); }
    RecordPanel* recordPanel() const { return recorder.get(); }
    WriteSheet* writeSheet() const { return sheet.get(); }
    std::function<void (const std::string&, const std::string&, const std::vector<std::string>&)> askForTest;   // (unused)
    // 0.38.0: the type question, answered without the dialog (the snapshot's --chosen shows it in a picture instead)
    std::function<int (const std::string& title, const std::string& message, const std::vector<std::string>& buttons)> askHook;

private:
    struct Loaded
    {
        std::shared_ptr<const Audio> audio;
        Analysis analysis;
        std::string error;
        bool guessed = false;
        TypeGuess guess;
    };
    struct LoadProgress { std::atomic<float> value { 0.0f }; std::atomic<int> stage { 0 }; };
    static Loaded load (const std::filesystem::path&, LoadProgress* = nullptr);
    void show (const std::filesystem::path&, Loaded&&);
    void showNow (const std::filesystem::path&, Loaded&&);
    void updateLoadProgress();
    void pickInstrument (int i);
    void applyEdits (bool save = true);
    void updateSummary();
    void play (int index);
    void editNote (int index, const std::function<void (Review&, int onset, double rate)>&, bool async = true);
    void rebuildZones();
    void fillMidiMenu();
    bool writeTo (const WriteChoice&, bool tell = true);
    void tick();
    void updateInstrumentControls();
    void syncControls();
    void relabel();
    void adoptDocument();
    void clearAll();
    void setWritten (bool);
    void setPlayKind (int kind);
    void updateChordHint();
    void updateMiniKeyboard();
    void fillModeMenu();
    void updateNotRecorded();
    void refreshPresetMenu();
    std::vector<MenuItem> presetMenu (int& markedId);
    void choosePreset (int itemId);
    void setStatus (const std::string& t) { statusLabel.set (t); repaint(); }
    void showModal (Widget&, float w, float h);
    void closeModal();
    Box markBox() const { return { topBar.x + 8, topBar.y, 170, topBar.h }; }   // NY | CHOP v...: a click opens About
    void ask (const std::string& title, const std::string& message, const std::vector<std::string>& buttons,
              std::function<void (int)> done);

    Player& player;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    // the top bar
    ny::GuideButton guideButton { "Chop", "chop-releases" };   // 2.21.5: the "?" after the version
    Button recordButton { "     Record" }, openButton { "Open" }, clearButton { "Clear" }, writeButton { "Write" };
    ChoiceBox heldBox, presetBox;
    Caption fileLabel, statusLabel;
    int shownPresetsVersion = -1;
    std::vector<presets::Entry> shownEntries;
    // the overview
    Caption summary, warningsLine;
    SamplesView samples;      // 2.4.0: the playable takes, packed (where the overview was)
    WaveformView overview;    // 2.4.0: the recording as recorded, a thin strip under them
    // the Play rack
    Segmented instrumentButtons { { "General", "Bass", "Drums", "Chords" } }, voicesButtons { { "Mono", "Poly 10" } },
              repeatButtons { { "Single", "Loop" } };
    ChoiceBox modeBox, pitchBox, midiBox;
    TickBox octaveToggle { "Keys an octave above the takes" };
    Caption notRecorded, nowPlaying, missingLabel;
    MiniKeyboard miniKeyboard { player };
    Button keymapButton { "?" };
    ShiftBar shiftBar;
    // the middle and the right
    NoteDetailView detail;
    NoteTable table;
    Caption keysLabel;
    PressureMonitor pressureMonitor { player };
    VolumePanel volumePanel { player };
    EffectsPanel effectsPanel { player };
    EnvelopePanel envelopePanel { player };
    EmptyState emptyState;
    ProgressOverlay progressOverlay;
    // modal: the dimmed layer and what it shows
    class Dimmer;
    std::unique_ptr<Dimmer> dimmer;
    // over NY | CHOP: a hand cursor and a click (or tap) that opens About
    struct MarkLink final : Widget
    {
        std::function<void()> onClick;
        void mouseDown (const MouseEvent&) override {}
        void mouseUp (const MouseEvent& e) override { if (area().contains (e.position.x, e.position.y) && onClick) onClick(); }
    };
    MarkLink markLink;
    std::unique_ptr<RecordPanel> recorder;
    std::unique_ptr<WriteSheet> sheet;
    std::unique_ptr<AboutPanel> about;
    std::unique_ptr<AskCard> card;
    std::unique_ptr<KeymapPanel> keymap;

    Box recordingCaption;
    Box topBar, overviewArea, rackArea, detailArea, tableArea, nowArea, fileChip, presetLabelBox, heldLabelBox;
    Box instrumentLabelBox, voicesLabelBox, modeLabelBox, pitchLabelBox, repeatLabelBox, midiLabelBox;

    std::shared_ptr<LoadProgress> loadProgress;
    double loadStarted = 0.0;
    bool progressDecided = false, waitingForTakes = false, overlayWanted = false;
    bool userChoseType = false;
    std::vector<Note> leftOut;
    int wantedKind = -1, kindSet = -1;
    std::string typeNote, typeReason;
    int midiDeviceCount = -1, lastMissingCount = 0, ticks = 0;

    std::filesystem::path source, lastWritten;
    std::shared_ptr<const Audio> audio;
    Analysis original, shown, labelled;
    int labelledClass = -1;
    Review review;
    int selected = -1;
    bool analysing = false, writeWhenShown = false, written = false;

    // 2.14.0: notes from the computer's keys (TypingKeys.h): each held key's note, the octave (Z / X) and velocity (C / V)
    std::map<uint16_t, int> typed, typedMisses;
    int typingOctave = 0, velocityStep = 5;
    bool spaceToHost = false;
    bool keyStateKnown = true;   // eacp tells whether a key is still held (else only key-ups release)
    int typingBase() const;      // what A plays
    int typingVelocity() const;
    void typingChanged();        // the status line, the map
    void releaseWindowKeys();    // every note the window's keys hold, let go
    void checkTypedKeys();       // the timer: a key let go where the window didn't hear it (another app, the tab)

    // 2.21.2: everything the timer reads from the playing engine, at once; shown when its sound is heard (Player::heardWait)
    struct Live
    {
        int position = -1, playing = -1, chordShift = 0, askedChord = -1, lastKey = -1;
        std::array<sampleplay::GeneralInstrument::KeyView, Player::polyphonicVoices + 6> keys {};
        int keyCount = 0, missingCount = 0, missingNote = -1, missingKind = -1;
        void absorb (const Live&) {}   // (nothing here is a peak)
    };
    Live readLive();
    ny::HeardDelay<Live> heard;
    int playingShown = -1;

    int shownTakesVersion = -1;
    void showProcessed();
    void deliverWritten (const std::filesystem::path& folder, const std::string& what);   // 2.10.0: the web's Write
    std::vector<std::pair<std::string, Rgb>> legend() const;   // 2.5.0: the kinds present, their colours
    void placeWarnings();

    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};
} // namespace sc::gui
