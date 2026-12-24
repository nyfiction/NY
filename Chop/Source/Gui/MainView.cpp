#include "MainView.h"
#include "../Presets/Presets.h"
#include "../Presets/ZoneDocument.h"
#include "../Text.h"
#include "TypingKeys.h"
#include <eacp/Graphics/Graphics/Keyboard.h>

static_assert (sc::gui::typing::code::A == eacp::UI::KeyCode::A && sc::gui::typing::code::Quote == eacp::UI::KeyCode::Quote
                   && sc::gui::typing::code::Semicolon == eacp::UI::KeyCode::Semicolon && sc::gui::typing::code::X == eacp::UI::KeyCode::X
                   && sc::gui::typing::code::K == eacp::UI::KeyCode::K && sc::gui::typing::code::P == eacp::UI::KeyCode::P,
               "TypingKeys.h's codes are eacp's");
#include <SamplePlay/FromSampleCore.h>
#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Alert.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <chrono>
#include <set>
#include <thread>

namespace sc::gui
{
namespace fs = std::filesystem;
namespace
{
    double nowMs()
    {
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool isAudioFile (const fs::path& p)
    {
        const auto e = text::lower (p.extension().string());
        return e == ".wav" || e == ".aif" || e == ".aiff" || e == ".flac";
    }
    std::string capitalised (std::string s) { if (! s.empty()) s[0] = (char) std::toupper ((unsigned char) s[0]); return s; }
    std::string instrumentName (int i) { static const char* names[] { "General", "Bass", "Drums", "Chords" }; return names[std::clamp (i, 0, 3)]; }
    const std::string instrumentTip =
        "How the keyboard plays the takes. General: any kind, Speed or Keep length, Single or Loop, several keys at once "
        "(Voices). Bass: exactly as Jung's bass voice plays the zone file (one note at a time, its amp envelope, its choice "
        "of takes: long / vibrato keys play held takes, short short ones, the other kinds as a Groove would ask), without "
        "its processing; Single or Loop. Drums: as one of Jung's drum voices: C2 plays the first take, C#2 the second... in "
        "recording order, one hit at a time, each to its end. Chords: the recording read as chords (a strum, a piano "
        "chord...); one key plays its major chord, several keys the chord they make: the take of the closest chord, moved "
        "to your pitch.";
}

// the dimmed layer under a modal panel: nothing under it can be clicked
class MainView::Dimmer final : public Widget
{
public:
    Dimmer() { setHandlesMouseEvents (true); }
    std::function<void()> onClick;   // a click beside the panel
    void draw (Canvas& g) override { g.fillAll (Rgb { 0, 0, 0, 0.55f }, area()); }
    void mouseDown (const MouseEvent&) override {}
    void mouseUp (const MouseEvent&) override { if (onClick) onClick(); }
};

// 2.1.0: eacp's alerts, shown as this window's card (Apps::setAlertPresenter: the newest Chop window showing takes them)
namespace
{
    std::vector<MainView*>& openWindows()
    {
        static std::vector<MainView*> w;
        return w;
    }
    void presentAlert (const eacp::Apps::AlertOptions& o, eacp::Apps::AlertCallback done)
    {
        for (auto it = openWindows().rbegin(); it != openWindows().rend(); ++it)
            if ((*it)->isShowing() && (*it)->getHost() != nullptr && (*it)->showCard (o, done))
                return;
        eacp::Apps::Detail::showNativeAlert (o, std::move (done));
    }
}

MainView::MainView (Player& p) : player (p), dimmer (std::make_unique<Dimmer>())
{
    setGrabsFocusOnMouseDown (true);
    setHandlesMouseEvents (true);

    recordButton.setTip ("Record a sample from an audio input (Cmd-R)");
    recordButton.onClick = [this] { openRecorder(); };
    recordButton.decorate = [] (Canvas& g, Box r)   // the record dot
    {
        g.colour (look::record);
        g.fillEllipse ({ 12.0f, r.cy() - 5.0f, 10.0f, 10.0f });
    };
    openButton.onClick = [this] { chooseFile(); };
    clearButton.onClick = [this] { clearAll(); };   // 0.42.0
    clearButton.setTip ("Clear: close the recording (nothing loaded, as Chop starts). Your files and presets stay.");
    clearButton.setActive (false);
    writeButton.onClick = [this] { writeOutputs(); };
    writeButton.setActive (false);
    writeButton.fillOff = look::accent;
    writeButton.textOff = look::onAccent;
    guideButton.font = [] (float size) { eacp::UI::Font f; f.family = eacp::UI::defaultUIFontFamily(); f.pointSize = size; f.style = eacp::UI::FontStyle::Bold; return f; };
    addAndMakeVisible (guideButton);
    for (auto* b : { &recordButton, &openButton, &clearButton, &writeButton })
        add (*b);

    fileLabel.colour = look::softText;
    fileLabel.type = Type::mono (12.0f);
    fileLabel.set ("No recording yet");
    add (fileLabel);
    heldBox.setItems ({ { 1, "vibrato, else long plain" }, { 2, "long plain, else vibrato" } });
    heldBox.select (1);
    heldBox.setTip ("Which long takes the zone file uses for held notes (tag 1)");
    heldBox.onPick = [this] (int id)
    {
        heldBox.select (id);
        review.held = id == 2 ? HeldChoice::longPlainOnly : HeldChoice::vibratoElseLongPlain;
        applyEdits();
    };
    // 0.35.0 / 0.36.0: the presets, a sub-menu per category; marked afresh each time it opens; a choice loads at once
    presetBox.placeholder = "No preset";
    presetBox.textColour = look::accent;
#if defined (_WIN32)
    presetBox.setTip ("Presets: Write makes one (the recording, its zone file, every setting), kept in "
                      "%APPDATA%\\NY\\Chop\\Presets; your music app saves the one in use with the song");
#else
    presetBox.setTip ("Presets: Write makes one (the recording, its zone file, every setting), kept in "
                      "~/Library/Application Support/NY/Chop/Presets; Logic lists them too and saves the one in use with the song");
#endif
    presetBox.menuToShow = [this] (int& marked) { return presetMenu (marked); };
    presetBox.onPick = [this] (int id) { choosePreset (id); };
    for (auto* b : { &heldBox, &presetBox, &modeBox, &pitchBox, &midiBox })
    {
        b->setHandlesMouseEvents (true);
        add (*b);
    }
    refreshPresetMenu();

    summary.colour = look::dimText;
    summary.type = Type::plain (11.5f);
    summary.align = Align::right;
    warningsLine.colour = look::warn;
    warningsLine.type = Type::plain (11.5f);
    statusLabel.colour = look::good;
    statusLabel.type = Type::plain (12.0f);
    statusLabel.align = Align::right;
    statusLabel.squeeze = 0.8f;
    statusLabel.set (player.deviceError().empty() ? "" : "No audio output: " + player.deviceError());
    keysLabel.colour = look::dimText;
    keysLabel.type = Type::plain (11.0f);
    keysLabel.set ("Space play / stop   Up / Down select   Option-X include   Option-L long / short   1-8 label   R undo   A-' play notes (?)");
    for (auto* c : { &summary, &warningsLine, &statusLabel, &keysLabel })
        add (*c);

    overview.onSelect = [this] (int k) { selectNote (k); };
    overview.onPlay = [this] (int k) { selectNote (k); play (k); };
    add (overview);
    samples.onSelect = [this] (int k) { selectNote (k); };
    samples.onPlay = [this] (int k) { selectNote (k); play (k); };
    samples.onPlayPlace = [this] (int from, int end) { player.engine().playPlace (from, end); };   // 2.16.0: a generated take
    add (samples);
    add (detail);
    add (pressureMonitor);
    add (envelopePanel);
    add (volumePanel);
    add (effectsPanel);
    table.onSelect = [this] (int k) { selectNote (k); };
    table.onPlay = [this] (int k) { selectNote (k); play (k); };
    // (0.49.0: rows are the labelled notes - the unusable ones removed - so they are looked up there)
    table.isEdited = [this] (int k) { return k >= 0 && k < (int) labelled.notes.size() && ! review.editOf (labelled.notes[(size_t) k].onset, labelled.rate).empty(); };
    table.onLabel = [this] (int k, Label l) { editNote (k, [l] (Review& r, int onset, double rate) { r.setLabel (onset, rate, l); }); };
    table.onInclude = [this] (int k, bool on) { editNote (k, [on] (Review& r, int onset, double rate) { r.setExcluded (onset, rate, ! on); }); };
    table.onLong = [this] (int k, bool on) { editNote (k, [on] (Review& r, int onset, double rate) { r.setLong (onset, rate, on); }); };
    add (table);

    // the Play rack
    instrumentButtons.setTip (instrumentTip);
    instrumentButtons.onPick = [this] (int i) { pickInstrument (i); };
    voicesButtons.setTip ("Monophonic: one key at a time (a new key takes over the last one with a short crossfade). "
                          "Polyphonic: up to " + std::to_string (Player::polyphonicVoices) + " keys at once, each its own "
                          "voice (6 dB quieter, with a limiter so they never clip); choosing it sets Play to Dynamic. "
                          "Bass and Drums are always monophonic.");
    voicesButtons.amber = false;
    voicesButtons.onPick = [this] (int i)
    {
        if (player.instrumentChoice() != Player::generalInstrument)
            return;
        const bool poly = i == 1;
        player.setPolyphonic (poly);
        if (poly)
            wantedKind = Player::dynamicPlay;   // the owner: polyphonic plays Dynamic by default
        if (poly && modeBox.has (Player::dynamicPlay + 1))
            setPlayKind (Player::dynamicPlay);
        syncControls();
    };
    repeatButtons.onPick = [this] (int i) { player.setLoop (i == 1); };
    repeatButtons.setTip ("Single: a key plays the take once. Loop: a held key plays the attack once, then loops the take's "
                          "body (a smooth crossfade at the seam) until you let go (General and Bass)");
    for (auto* s : { &instrumentButtons, &voicesButtons, &repeatButtons })
        add (*s);
    modeBox.onPick = [this] (int id)
    {
        modeBox.select (id);
        wantedKind = id - 1;   // 0.47.1: your choice, kept across recordings
        setPlayKind (wantedKind);
        updateNotRecorded();
        missingLabel.set ({});
    };
    pitchBox.setItems ({ { 1, "Speed (higher = shorter)" }, { 2, "Keep length" } });
    pitchBox.select (2);
    pitchBox.setTip ("Speed: a take plays faster for a higher key (shorter), slower for a lower one. Keep length: the pitch "
                     "changes, the take's length doesn't. (General only: Bass and Drums play at Speed as Jung does; Chords "
                     "too, since Keep length roughens a chord, most at the loop's seams.)");
    pitchBox.onPick = [this] (int id) { pitchBox.select (id); player.setPitchMode (id == 2 ? sampleplay::GeneralInstrument::keepLength : sampleplay::GeneralInstrument::speed); };
    octaveToggle.onToggle = [this] (bool on) { player.setOctaveUp (on); updateMiniKeyboard(); };
    add (octaveToggle);
    midiBox.onPick = [this] (int id)
    {
        midiBox.select (id);
        const auto inputs = player.midiInputs();
        player.setMidiInput (id == 1 ? std::string ("*") : id == 2 ? std::string() : id - 3 < (int) inputs.size() ? inputs[(size_t) id - 3].id : std::string ("*"));
    };
    fillMidiMenu();
    midiBox.show (player.canChooseMidi());   // in a host (the AU) MIDI comes from the track
    notRecorded.colour = look::dimText;
    notRecorded.type = Type::plain (11.0f);
    notRecorded.lines = 3;
    nowPlaying.colour = look::good;
    nowPlaying.type = Type::mono (11.0f);
    nowPlaying.lines = 2;
    missingLabel.colour = look::orange;
    missingLabel.type = Type::plain (11.5f);
    for (auto* c : { &notRecorded, &nowPlaying, &missingLabel })
        add (*c);
    add (miniKeyboard);
    miniKeyboard.onKey = [this] (int k, bool down) { player.engine().playKey (k, down ? typingVelocity() : 0); };   // 2.14.0
    keymapButton.setTip ("The computer's keys that play notes (as in Logic Pro and Ableton Live)");
    keymapButton.onClick = [this] { showKeymap(); };
    add (keymapButton);
    add (shiftBar);

    // 0.35.0: the empty window, over everything under the top bar until a recording is open
    emptyState.onRecord = [this] { openRecorder(); };
    emptyState.onOpen = [this] { chooseFile(); };
    emptyState.onInstrument = [this] (int i) { pickInstrument (i); };   // 0.38.0
    add (emptyState);
    progressOverlay.show (false);
    add (progressOverlay);
    if (platform().openLink)   // the web page
    {
        markLink.setHandlesMouseEvents (true);
        markLink.setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
        markLink.onClick = [this] { focus(); showAbout(); };
        add (markLink);
        dimmer->onClick = [this] { if (about != nullptr) closeModal(); };   // beside About (the other panels hold work)
    }
    dimmer->show (false);
    add (*dimmer);

    syncControls();
    updateInstrumentControls();
    player.engine().onDocumentLoaded = [this, weak = std::weak_ptr<bool> (alive)] { if (weak.lock()) adoptDocument(); };
    adoptDocument();
    openWindows().push_back (this);
    eacp::Apps::setAlertPresenter (presentAlert);
}

MainView::~MainView()
{
    std::erase (openWindows(), this);
    *alive = false;
    player.engine().onDocumentLoaded = nullptr;
    recorder.reset();
    sheet.reset();
}

void MainView::adoptDocument()
{
    const auto d = player.engine().document();
    if (d.audio == nullptr || d.original == nullptr || (d.file == source && audio == d.audio))
        return;
    Loaded l;
    l.audio = d.audio;
    l.analysis = *d.original;
    show (d.file, std::move (l));
}

void MainView::ask (const std::string& title, const std::string& message, const std::vector<std::string>& buttons,
                    std::function<void (int)> done)
{
    if (askHook)   // (the snapshot mode answers at once)
    {
        const int a = askHook (title, message, buttons);
        if (done)
            done (a);
        return;
    }
    gui::ask (title, message, buttons, std::move (done));
}

bool MainView::showCard (const eacp::Apps::AlertOptions& o, std::function<void (int)> done)
{
    if (card != nullptr)
        return false;
    std::vector<std::string> names;
    for (const auto& b : o.buttons)
        names.push_back (b);
    if (names.empty())
        names.push_back ("OK");
    card = std::make_unique<AskCard> (o.title, o.message, names, std::clamp (o.defaultButton, 0, (int) names.size() - 1));
    card->onAnswer = [this, done] (int answer)
    {
        closeModal();
        onPage ([done, answer] { if (done) done (answer); });
    };
    showModal (*card, AskCard::width, card->height());
    return true;
}

bool MainView::modalOpen() const
{
    return recorder != nullptr || sheet != nullptr || about != nullptr || card != nullptr || keymap != nullptr;
}

// --- presets ---
void MainView::refreshPresetMenu()
{
    // 0.36.0: a category per instrument, each with its presets (the factory ones, then yours); the box shows the preset in use
    shownPresetsVersion = player.engine().presetsVersion();
    shownEntries = player.engine().presetEntries();
    std::vector<MenuItem> flat;
    for (size_t i = 0; i < shownEntries.size(); ++i)
        flat.push_back ({ (int) i + 1, shownEntries[i].name });
    presetBox.items = flat;   // (what the box shows; the menu is built at each opening)
    const auto current = player.engine().currentPresetName();
    int selectedId = 0;
    for (size_t i = 0; i < shownEntries.size(); ++i)
        if (shownEntries[i].name == current)
            selectedId = (int) i + 1;
    presetBox.selectedId = -1;
    presetBox.select (selectedId);
}

std::vector<MenuItem> MainView::presetMenu (int& markedId)
{
    // marked afresh at every opening (Jung 0.104.0's lesson): the preset in use ticked, its category ticked and amber
    std::vector<MenuItem> menu;
    markedId = 0;
    for (const auto& category : presets::categories())
    {
        MenuItem sub;
        sub.text = category;
        bool factoryDone = false, any = false, holds = false;
        for (size_t i = 0; i < shownEntries.size(); ++i)
        {
            const auto& e = shownEntries[i];
            if (e.category != category)
                continue;
            if (! e.factory && any && ! factoryDone)
                sub.sub.push_back (MenuItem::separator());   // the factory presets, then yours
            factoryDone |= ! e.factory;
            any = true;
            const bool ticked = presetBox.selectedId == (int) i + 1;
            holds |= ticked;
            sub.sub.push_back ({ (int) i + 1, e.name, true, ticked });
        }
        if (! any)
            sub.sub.push_back ({ -1, "None yet: Write makes one", false });
        sub.ticked = holds;
        menu.push_back (sub);
    }
    menu.push_back (MenuItem::separator());
    menu.push_back ({ 10000, "Show my presets folder" });
    return menu;
}

void MainView::choosePreset (int id)
{
    if (id == 10000)
    {
        std::error_code ec;
        fs::create_directories (presets::folder(), ec);
        openInFinder (presets::folder().string());
        return;
    }
    if (id < 1 || id > (int) shownEntries.size())
        return;
    const auto name = shownEntries[(size_t) id - 1].name;
    if (player.engine().loadPreset (name))   // always (the preset in use again = reload)
        setStatus ("Loading the preset \"" + name + "\"...");
    refreshPresetMenu();   // at once: the box shows what was chosen
}

void MainView::updateMiniKeyboard()
{
    int lowest = 128;   // three octaves from the C at or below the lowest take (an octave up with the octave setting)
    for (const auto& n : shown.notes)
        if (! n.excluded && n.root >= 0)
            lowest = std::min (lowest, n.root);
    if (lowest > 127)
        lowest = 48;
    miniKeyboard.setLowestC (lowest + (player.octaveUp() ? 12 : 0));
}

void MainView::relabel()
{
    labelledClass = Engine::labelClass (player.instrumentChoice());
    leftOut.clear();   // 0.49.0: the unusable notes, out of the list (the log still names them)
    labelled = audio != nullptr ? Engine::labelledFor (player.instrumentChoice(), *audio, original, &leftOut) : original;
}

void MainView::updateInstrumentControls()
{
    const auto choice = player.instrumentChoice();
    if (audio != nullptr && Engine::labelClass (choice) != labelledClass)   // 0.21.0 / 0.37.0: the labels follow the instrument
    {
        relabel();
        applyEdits (false);
        if (written)
            setWritten (false);   // other labels: other files
    }
    voicesButtons.setActive (choice == Player::generalInstrument);   // 0.45.0: Chords plays at Speed (Pitch greyed)
    pitchBox.setActive (choice == Player::generalInstrument);
    repeatButtons.setActive (choice != Player::drumInstrument);       // 0.32.0: Single / Loop in Bass too
    modeBox.setActive (choice != Player::drumInstrument && choice != Player::chordInstrument);
    octaveToggle.setActive (choice != Player::drumInstrument);
    table.setChordMode (choice == Player::chordInstrument);
    updateChordHint();
    pressureMonitor.setFade (choice != Player::drumInstrument ? 1.0f : 0.45f);
    repaint();
}

void MainView::syncControls()
{
    // the settings live in the host's parameters: the host (automation, a song) may change them too
    const int instrument = (int) player.instrumentChoice();
    emptyState.showInstrument (instrument);
    if (instrumentButtons.selected != instrument)
    {
        instrumentButtons.select (instrument);
        updateInstrumentControls();
    }
    voicesButtons.select (player.instrumentChoice() == Player::generalInstrument && player.polyphonic() ? 1 : 0);
    // 0.45.0: Chords always plays at Speed: shown so (greyed); the parameter keeps General's choice
    pitchBox.select (player.instrumentChoice() == Player::chordInstrument ? 1 : player.pitchMode() + 1);
    repeatButtons.select (player.loop() ? 1 : 0);
    if (octaveToggle.on != player.octaveUp())
    {
        octaveToggle.setOn (player.octaveUp());
        updateMiniKeyboard();
    }
    if (player.kind() != kindSet)   // 0.47.1: set from outside (the song, a preset, automation): that is the wish now
        wantedKind = kindSet = player.kind();
    if (! modeBox.items.empty() && modeBox.selectedId != player.kind() + 1 && modeBox.has (player.kind() + 1))
    {
        modeBox.select (player.kind() + 1);
        updateNotRecorded();
    }
}

void MainView::chooseFile()
{
    eacp::Apps::FilePickerOptions o;
    o.allowedExtensions = { "wav", "aif", "aiff", "flac" };
    o.title = "Open a recording";
    if (! source.empty())
        o.initialDirectory = source.parent_path().string();
    if (platform().chooseAudioFile)   // 2.10.0: the web's file input answers later
    {
        platform().chooseAudioFile ([weak = std::weak_ptr<bool> (alive), this] (const fs::path& f) { if (weak.lock()) openFile (f); });
        return;
    }
    if (const auto chosen = eacp::Apps::chooseFile (o))
        openFile (*chosen);
}

MainView::Loaded MainView::load (const fs::path& file, LoadProgress* progress)
{
    // 0.43.0 / 0.47.0: reading 0-10 %, the analysis 10-60 % note by note, the type guess 60-70 %, then the takes 70-100 %
    auto report = [progress] (float v, int stage) { if (progress != nullptr) { progress->value = v; progress->stage = stage; } };
    Loaded l;
    auto a = std::make_shared<Audio>();
    report (0.0f, 0);
    std::string error;
    if (isZoneFile (file))   // 0.36.0: a zone file (a preset's, or a Multi.wav opened): its zones are the notes
    {
        if (! loadZoneDocument (file, *a, l.analysis, error))
        {
            l.error = error;
            return l;
        }
        report (0.7f, 1);
    }
    else
    {
        if (! loadAudio (file, *a, error))
        {
            l.error = error;
            return l;
        }
        report (0.1f, 1);
        l.analysis = analyse (*a, [&report] (float f) { report (0.1f + 0.5f * f, 1); return true; });
        report (0.6f, 2);
        l.guess = guessType (*a, l.analysis);   // 0.38.0: what kind of recording
        l.guessed = true;
    }
    report (0.7f, 2);
    l.audio = std::move (a);
    return l;
}

void MainView::openFile (const fs::path& file)
{
    if (analysing)
        return;
    analysing = true;
    fileLabel.set ("Analysing " + text::name (file) + "...");
    auto progress = std::make_shared<LoadProgress>();
    loadProgress = progress;
    loadStarted = nowMs();
    progressDecided = waitingForTakes = overlayWanted = false;
    progressOverlay.setText ("Processing " + text::name (file));
    std::thread ([weak = std::weak_ptr<bool> (alive), file, progress, this]
    {
        auto loaded = std::make_shared<Loaded> (load (file, progress.get()));
        onPage ([weak, file, loaded, this]
        {
            if (weak.lock())
                show (file, std::move (*loaded));
        });
    }).detach();
}

bool MainView::openFileNow (const fs::path& file)
{
    auto loaded = load (file);
    const bool ok = loaded.error.empty();
    show (file, std::move (loaded));
    return ok;
}

void MainView::pickInstrument (int i)
{
    userChoseType = true;   // 0.38.0: from now on a different guess asks first
    player.setInstrument ((Player::Choice) i);
    updateInstrumentControls();
    syncControls();
}

void MainView::updateLoadProgress()
{
    // 0.43.0: "if processing hasn't reached 50% in 200 milliseconds, show a progress bar ... that disappears the moment it
    // reaches 100%". 0.47.0: 100 % = the instrument's takes are ready (the keys play)
    if (loadProgress == nullptr)
        return;
    float v = loadProgress->value.load();
    int stage = loadProgress->stage.load();
    if (waitingForTakes)
    {
        const bool nothingToPlay = std::none_of (shown.notes.begin(), shown.notes.end(), [] (const Note& n) { return ! n.excluded && n.root >= 0; });
        if (player.engine().takesReady() || nothingToPlay || nowMs() - loadStarted > 120000.0)
        {
            loadProgress = nullptr;
            waitingForTakes = overlayWanted = false;
            progressOverlay.show (false);
            return;
        }
        v = 0.7f + 0.3f * std::clamp (player.engine().takesProgress(), 0.0f, 1.0f);
        stage = 3;
    }
    if (! progressDecided && nowMs() - loadStarted >= 200.0)
    {
        progressDecided = true;
        overlayWanted = v < 0.5f;
    }
    const bool asking = analysing && ! waitingForTakes && v >= 0.7f;   // (the type question may be up)
    if (overlayWanted && ! asking && ! progressOverlay.isVisible())
    {
        progressOverlay.place (area());
        progressOverlay.show (true);
    }
    if (progressOverlay.isVisible())
    {
        static const char* stages[] { "Reading the file", "Finding and measuring the notes", "Working out what it is",
                                      "Preparing the takes to play" };
        progressOverlay.setProgress (v, stages[std::clamp (stage, 0, 3)]);
    }
}

void MainView::show (const fs::path& file, Loaded&& l)
{
    progressOverlay.show (false);
    if (! l.error.empty())
        loadProgress = nullptr;
    // 0.38.0: before the recording is processed, its type: the guess is set, unless you picked a type yourself and it
    // differs - then you are asked which
    typeNote.clear();
    typeReason.clear();
    if (l.error.empty() && l.guessed)
    {
        typeReason = "Chop guessed " + instrumentName (l.guess.instrument) + ": " + l.guess.reason;
        const int chosen = (int) player.instrumentChoice(), guessed = l.guess.instrument;
        const auto guessName = instrumentName (guessed), chosenName = instrumentName (chosen);
        if (guessed != chosen && ! userChoseType)
        {
            player.setInstrument ((Player::Choice) guessed);
            typeNote = "Detected " + guessName;
        }
        else if (guessed != chosen)
        {
            fileLabel.set (text::name (file) + ": which instrument?");
            auto held = std::make_shared<Loaded> (std::move (l));
            ask ("Which instrument?",
                 text::name (file) + " sounds like " + guessName + " (" + held->guess.reason + "), but " + chosenName
                     + " is chosen.\n\nPlay it as:",
                 { guessName + " (detected)", chosenName + " (your choice)" },
                 [this, weak = std::weak_ptr<bool> (alive), file, held, guessed, chosen, guessName] (int answer)
                 {
                     if (! weak.lock())
                         return;
                     const bool takeGuess = answer == 0;
                     player.setInstrument ((Player::Choice) (takeGuess ? guessed : chosen));
                     if (takeGuess)
                         typeNote = "Detected " + guessName;
                     showNow (file, std::move (*held));
                 });
            return;
        }
        else
            typeNote = "Detected " + guessName;
    }
    showNow (file, std::move (l));
}

void MainView::showNow (const fs::path& file, Loaded&& l)
{
    analysing = false;
    if (! l.error.empty())
    {
        fileLabel.set ("Can't open: " + l.error);
        return;
    }
    waitingForTakes = loadProgress != nullptr;   // 0.47.0: the bar (if it shows) waits for the takes
    player.engine().stop();
    emptyState.show (false);
    emptyState.setHighlighted (false);
    source = file;
    audio = l.audio;
    original = std::move (l.analysis);
    relabel();
    review.clear();
    const bool kept = review.load (source, audio->frames(), audio->rate);
    heldBox.select (review.held == HeldChoice::longPlainOnly ? 2 : 1);
    player.engine().setDocument (file, audio, std::make_shared<const Analysis> (original));
    heard = {};   // (readings still waiting name the notes of the recording before)
    overview.setAudio (audio);
    detail.setAudio (audio);
    showProcessed();   // nothing until this recording's takes are made
    selected = -1;
    applyEdits (false);
    syncControls();
    updateInstrumentControls();
    fileLabel.set (text::name (file) + "   " + text::fixed (audio->rate / 1000.0, 1) + " kHz, "
                   + (audio->isFloat ? std::string ("32-bit float") : std::to_string (audio->bits) + "-bit") + ", "
                   + std::to_string (audio->numChannels()) + " ch, " + text::fixed (audio->frames() / audio->rate, 1) + " s");
    setStatus (kept ? "Your earlier review of this file is back (" + std::to_string (review.count()) + " edits)."
               : ! typeNote.empty() ? typeNote + ": check, then Write."
                                   : std::string ("Analysed: check the notes, then Write."));
    statusLabel.setTip (typeReason);
    setWritten (false);
    clearButton.setActive (true);
    if (! writeWhenShown && ! presets::nameOf (file).empty())   // 0.42.0: a preset just loaded: nothing new to write
    {
        setWritten (true);
        setStatus ("Preset loaded: change something to Write.");
    }
    if (std::exchange (writeWhenShown, false) && ! shown.notes.empty())
        if (writeDefaults())
        {
            // the web (the owner: "Saving to the user-chosen folder should occur after the user pressed Write"): the
            // files stay in the browser's storage until Write copies them to the computer, so Write stays available
            const bool onComputer = ! platform().deliverWritten;
            setWritten (onComputer);
            setStatus (onComputer ? "Saved and processed into " + text::name (lastWritten) + ". Change something to write again."
                                  : "Processed. Press Write to save the files to your computer.");
        }
    player.setTitle ("Chop - " + text::name (file));
    if (! shown.notes.empty())
        selectNote (0);
    focus();
    repaint();
}

void MainView::clearAll()
{
    // 0.42.0: back to the empty window, nothing loaded; the settings stay, files on disk are untouched
    if (analysing || audio == nullptr)
        return;
    player.engine().stop();
    player.engine().clearDocument();
    heard = {};
    source.clear();
    audio = nullptr;
    original = shown = labelled = Analysis {};
    leftOut.clear();
    labelledClass = -1;
    review.clear();
    selected = -1;
    userChoseType = false;
    typeNote.clear();
    typeReason.clear();
    overview.setAudio (nullptr);
    detail.setAudio (nullptr);
    showProcessed();
    overview.setNotes (&shown.notes);
    samples.setNotes (&shown.notes);
    table.setNotes (&shown.notes, 48000.0);
    detail.setNote (nullptr, -1);
    shiftBar.setShift ({});
    fileLabel.set ("No recording yet");
    setStatus ({});
    statusLabel.setTip ({});
    warningsLine.set ({});
    summary.set ({});
    notRecorded.set ({});
    setWritten (false);
    clearButton.setActive (false);
    emptyState.show (true);
    player.setTitle ("Chop");
    repaint();
}

void MainView::setWritten (bool w)
{
    written = w;
    statusLabel.setColour (w ? look::good : look::dimText);   // green once written
    writeButton.setActive (! w && audio != nullptr && ! shown.notes.empty());
    writeButton.setTip (w ? "Already written: change something (a label, Include, Held, the instrument) to write again" : std::string());
    repaint();
}

void MainView::applyEdits (bool save)
{
    shown = review.apply (labelled);
    player.engine().setReview (review);
    overview.setNotes (&shown.notes);
    samples.setNotes (&shown.notes);
    table.setNotes (&shown.notes, shown.rate > 0.0 ? shown.rate : 48000.0);
    detail.setNote (selected >= 0 && selected < (int) shown.notes.size() ? &shown.notes[(size_t) selected] : nullptr, selected);
    updateSummary();
    fillModeMenu();
    rebuildZones();
    if (save && audio != nullptr && written)
        setWritten (false);   // a change: Write again
    if (save && audio != nullptr)
    {
        std::string error;
        setStatus (review.save (source, audio->frames(), audio->rate, error) ? std::string ("Review saved next to the recording.")
                                                                           : "Couldn't save the review: " + error);
    }
}

void MainView::rebuildZones()
{
    if (audio != nullptr)
        player.engine().rebuild (audio, shown, review.held);
}

void MainView::fillModeMenu()
{
    int count[std::size (allKinds)] {};
    for (const auto& n : shown.notes)
        if (! n.excluded && n.root >= 0)
            if (const int k = kindIndex (n); k >= 0)
                ++count[k];
    if (wantedKind < 0)
        wantedKind = kindSet = player.kind();
    std::vector<MenuItem> items;
    int first = 0, keep = 0, takes = 0;
    for (int k = 0; k < (int) std::size (allKinds); ++k)
        if (count[k] > 0)
        {
            items.push_back ({ k + 1, capitalised (allKinds[k]) + " notes (" + std::to_string (count[k]) + ")" });
            first = first == 0 ? k + 1 : first;
            keep = k == wantedKind ? k + 1 : keep;
            takes += count[k];
        }
    modeBox.setTip ("Which takes a key plays. Dynamic: each key's aftertouch (press a held key harder) picks them: "
                    "under 10 % the long take, from 10 % the vibrato take (crossfaded, no new attack), from 60 % a "
                    "played vibrato on top, deeper as you press (a key with no vibrato take near it: from 10 %).");
    if (takes > 0)   // 0.51.1: Dynamic with any takes (aftertouch at all times)
    {
        items.push_back ({ Player::dynamicPlay + 1, "Dynamic (aftertouch: long / vibrato)" });
        keep = wantedKind == Player::dynamicPlay ? Player::dynamicPlay + 1 : keep;
    }
    modeBox.setItems (items);
    const int id = keep > 0 ? keep : first;
    modeBox.select (id);
    updateMiniKeyboard();
    // 0.47.1: your choice missing from this recording's menu: the processor plays the menu's first, your choice is kept
    if (id > 0 && player.kind() != id - 1)
        setPlayKind (id - 1);
    updateNotRecorded();
}

void MainView::setPlayKind (int kind)
{
    kindSet = kind;
    if (player.kind() != kind)
        player.setKind (kind);
}

void MainView::updateChordHint()
{
    if (player.instrumentChoice() != Player::chordInstrument)
        return;
    int count = 0;
    std::set<std::string> names;
    for (const auto& n : shown.notes)
        if (! n.excluded && n.chord.valid())
        {
            ++count;
            names.insert (std::string (pitchClassName (n.chord.root)) + chordQualities()[(size_t) n.chord.quality].suffix);
        }
    notRecorded.set (count == 0 ? std::string ("No chord takes read yet")
                                : std::to_string (count) + " chord take" + (count == 1 ? "" : "s") + " (" + std::to_string (names.size())
                                      + " chord" + (names.size() == 1 ? "" : "s") + "). One key: its major chord; several: their chord.");
}

void MainView::updateNotRecorded()
{
    if (player.instrumentChoice() == Player::chordInstrument)
    {
        updateChordHint();
        return;
    }
    const int kind = modeBox.selectedId - 1;
    if (kind == Player::dynamicPlay)
    {
        notRecorded.set ("Aftertouch: 10 %+ vibrato takes, 60 %+ played vibrato");
        return;
    }
    if (kind < 0 || kind >= (int) std::size (allKinds))
    {
        notRecorded.set ({});
        return;
    }
    std::set<int> any, mine;
    const bool chordMode = std::string (allKinds[kind]) == "chord";
    for (const auto& n : shown.notes)
        if (! n.excluded && n.root >= 0 && kindIndex (n) >= 0 && (n.label == Label::chord) == chordMode)
        {
            any.insert (n.root);
            if (kindIndex (n) == kind)
                mine.insert (n.root);
        }
    if (mine.empty())
    {
        notRecorded.set ({});
        return;
    }
    const int reach = (int) sampleplay::pick::missingSemitones - 1;
    std::string t = "Sounds " + std::string (noteName (*mine.begin() - reach).text()) + " to " + noteName (*mine.rbegin() + reach).text()
                  + "; silent beyond (2 octaves from every " + allKinds[kind] + " take).";
    std::string shifted;
    for (int r : any)
        if (mine.count (r) == 0)
            shifted += (shifted.empty() ? "" : ", ") + std::string (noteName (r).text());
    if (! shifted.empty())
        t += "\nNo own " + std::string (allKinds[kind]) + " take (the nearest, pitch-shifted): " + shifted;
    notRecorded.set (t);
}

void MainView::fillMidiMenu()
{
    const auto inputs = player.midiInputs();
    midiDeviceCount = (int) inputs.size();
    const auto choice = player.midiInput();
    std::vector<MenuItem> items { { 1, "All inputs" }, { 2, "None" } };
    int selectedId = choice == "*" ? 1 : choice.empty() ? 2 : 1;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        items.push_back ({ (int) i + 3, inputs[i].name });
        if (inputs[i].id == choice)
            selectedId = (int) i + 3;
    }
    midiBox.setItems (items);
    midiBox.select (selectedId);
}

std::vector<std::pair<std::string, Rgb>> MainView::legend() const
{
    // the kinds of the playable samples (in the list's order of kinds), long and short sharing plain's colour
    bool any[std::size (allLabels)] {}, longPlain = false, shortPlain = false;
    for (const auto& n : shown.notes)
        if (! n.excluded && n.root >= 0)
            for (size_t i = 0; i < std::size (allLabels); ++i)
                if (allLabels[i] == n.label)
                {
                    any[i] = true;
                    if (n.label == Label::plain)
                        (n.isLong ? longPlain : shortPlain) = true;
                }
    std::vector<std::pair<std::string, Rgb>> out;
    for (size_t i = 0; i < std::size (allLabels); ++i)
        if (any[i] && allLabels[i] != Label::unclear)
        {
            std::string name = allLabels[i] == Label::plain ? (longPlain && shortPlain ? "long / short" : longPlain ? "long" : "short")
                                                           : std::string (labelName (allLabels[i]));
            out.push_back ({ look::upper (name), look::labelColour (allLabels[i]) });
        }
    return out;
}

void MainView::placeWarnings()
{
    // after the legend (as wide as the kinds present), before the summary
    float w = 100;
    for (const auto& [name, c] : legend())
        w += std::ceil (Canvas::width (name, look::titleType())) + 30;
    auto o = overviewArea.inset (14, 0);
    auto head = Box { o.x, overviewArea.y + 8, o.w, 18 };
    head.cutRight (350);
    head.cutLeft (std::max (420.0f, w - 14));
    warningsLine.place (head);
}

void MainView::updateSummary()
{
    int write = 0, left = 0;
    for (const auto& n : shown.notes)
        (n.excluded || n.root < 0 ? left : write) += 1;
    const auto tags = zoneTags (shown, review.held);
    const int zones = (int) std::count_if (tags.begin(), tags.end(), [] (int t) { return t >= 0; });
    const int held = (int) std::count (tags.begin(), tags.end(), 1);
    std::string t = std::to_string (shown.notes.size()) + " notes \xc2\xb7 " + std::to_string (write) + " to write \xc2\xb7 ";
    if (left > 0)
        t += std::to_string (left) + " left out \xc2\xb7 ";
    if (! leftOut.empty())
        t += std::to_string (leftOut.size()) + " unusable removed \xc2\xb7 ";
    const int made = player.instrumentChoice() == Player::drumInstrument ? 0 : samples.generatedCount();   // 2.16.0
    if (made > 0)
        t += std::to_string (made) + " generated \xc2\xb7 ";
    summary.set (t + std::to_string (zones + made) + " zones, " + std::to_string (held) + " held");
    summary.setTip (leftOut.empty() ? std::string()
                                    : "Unusable sounds (too quiet, pitch can't be read, ...) are removed from the list, the "
                                      "overview and the files; log.txt in the written folder names each one and why.");
    const auto list = player.instrumentChoice() == Player::drumInstrument ? std::vector<std::string> {} : warnings (shown);
    std::string all;
    for (const auto& s : list)
        all += s + " - re-record it?\n";
    warningsLine.set (list.empty() ? std::string() : list.front() + (list.size() > 1 ? " (+" + std::to_string (list.size() - 1) + " more)" : std::string()));
    warningsLine.setTip (text::trim (all));
    placeWarnings();
    repaint();
}

void MainView::selectNote (int index)
{
    if (index < 0 || index >= (int) shown.notes.size())
        return;
    selected = index;
    table.select (index);
    overview.setSelected (index);
    overview.showFrame (shown.notes[(size_t) index].onset);
    samples.setSelected (index);
    samples.showNote (index);
    detail.setNote (&shown.notes[(size_t) index], index);
}

void MainView::play (int index)
{
    if (index < 0 || index >= (int) shown.notes.size())
        return;
    // 2.2.0 (the owner: "Chop never to play an unprocessed sample"): the note's take, as the keys play it;
    // 2.3.0 (the owner): a left-out note (no take) plays its original, from the panel only
    const auto& n = shown.notes[(size_t) index];
    if (! player.engine().playNote (n))
        setStatus (n.excluded ? "Nothing to play for this note." : "The takes are still being made: try again in a moment.");
    else if (n.excluded)
        setStatus ("Left out: playing the original recording (the keys never play it).");
}

void MainView::editNote (int index, const std::function<void (Review&, int, double)>& edit, bool async)
{
    if (index < 0 || index >= (int) labelled.notes.size())   // 0.49.0: a row = a labelled note
        return;
    const int onset = labelled.notes[(size_t) index].onset;
    const double rate = labelled.rate;
    auto run = [this, edit, onset, rate, index]
    {
        edit (review, onset, rate);
        review.tidy (labelled.notes[(size_t) index], rate);
        applyEdits();
        selectNote (selected);   // keep the selection
    };
    if (! async)
    {
        run();
        return;
    }
    onPage ([weak = std::weak_ptr<bool> (alive), run] { if (weak.lock()) run(); });
}

// --- the modal panels ---
void MainView::showModal (Widget& w, float width, float height)
{
    if (&w != keymap.get())
        releaseWindowKeys();   // 2.14.0: no note left held under a panel (the key map lets them play on)
    dimmer->place (area());
    dimmer->show (true);
    dimmer->toFront();
    add (w);
    w.show (true);
    w.toFront();
    w.place (area().centred (width, height));
}

void MainView::closeModal()
{
    onPage ([weak = std::weak_ptr<bool> (alive), this]   // (from the panel's own button)
    {
        if (! weak.lock())
            return;
        recorder.reset();
        sheet.reset();
        about.reset();
        card.reset();
        keymap.reset();
        dimmer->show (false);
        focus();
    });
}

std::unique_ptr<WriteSheet> MainView::makeWriteSheet()
{
    if (audio == nullptr || shown.notes.empty())
        return nullptr;
    // 0.35.0: the preset's name: the one in use (Write updates it), else the recording's ("Rec 3"), made unique
    auto suggested = player.engine().currentPresetName();
    if (presets::load (suggested).factory)   // 0.36.0: a factory preset is never overwritten: a new one of yours
        suggested = presets::uniqueName (suggested);
    if (suggested.empty())
    {
        auto base = baseNameOf (source);
        if (text::endsWith (base, " Original"))
            base = base.substr (0, base.size() - 9);
        suggested = presets::uniqueName (base);
    }
    auto s = std::make_unique<WriteSheet> (source, shown, review.held, suggested, player.instrumentChoice() != Player::drumInstrument,
                                           modeNames()[(size_t) player.instrumentChoice()]);
    s->onHeldChanged = [this] (HeldChoice h)
    {
        review.held = h;
        heldBox.select (h == HeldChoice::longPlainOnly ? 2 : 1);
        applyEdits();
    };
    return s;
}

void MainView::openRecorder (const fs::path& settingsFile)
{
    if (modalOpen())
        return;
    player.engine().stop();
    recorder = std::make_unique<RecordPanel> (settingsFile, player.insideHost());   // in a host: the interface's rate kept
    recorder->onClose = [this] { closeModal(); };
    recorder->getInstrument = [this] { return (int) player.instrumentChoice(); };
    recorder->setInstrument = [this] (int i) { pickInstrument (i); };   // as the window's own buttons (0.38.0: your choice)
    recorder->syncInstrument();
    recorder->onProcess = [this] (const fs::path& f)
    {
        closeModal();
        onPage ([weak = std::weak_ptr<bool> (alive), this, f] { if (weak.lock()) processRecording (f); });
    };
    showModal (*recorder, RecordPanel::width, RecordPanel::height);
}

void MainView::writeOutputs()
{
    if (written || modalOpen())
        return;   // (Cmd-S too: nothing changed since it was written)
    sheet = makeWriteSheet();
    if (sheet == nullptr)
        return;
    player.engine().stop();
    sheet->onCancel = [this] { closeModal(); };
    sheet->onWrite = [this] (const WriteChoice& c)
    {
        closeModal();
        onPage ([weak = std::weak_ptr<bool> (alive), this, c] { if (weak.lock()) writeTo (c); });
    };
    showModal (*sheet, WriteSheet::width, WriteSheet::height);
}

void MainView::showKeymap()
{
    if (modalOpen() || progressOverlay.isVisible())
        return;
    keymap = std::make_unique<KeymapPanel>();
    keymap->onClose = [this] { closeModal(); };
    keymap->setState (typingBase(), typingVelocity());
    showModal (*keymap, KeymapPanel::width, KeymapPanel::height);
}

// --- 2.14.0: the computer's keys ---
int MainView::typingBase() const { return std::clamp (miniKeyboard.lowestC() + 12 * typingOctave, 0, 120); }
int MainView::typingVelocity() const { return typing::velocities[(size_t) std::clamp (velocityStep, 0, (int) typing::velocities.size() - 1)]; }

void MainView::typingChanged()
{
    setStatus ("Computer keys: A plays " + std::string (noteName (typingBase()).text()) + ", velocity "
               + std::to_string (typingVelocity()) + ".");
    if (keymap != nullptr)
        keymap->setState (typingBase(), typingVelocity());
}

void MainView::releaseWindowKeys()
{
    for (const auto& [code, note] : typed)
        player.engine().playKey (note, 0);
    typed.clear();
    typedMisses.clear();
    miniKeyboard.release();
}

void MainView::checkTypedKeys()
{
    if (! keyStateKnown)
        return;
    for (auto it = typed.begin(); it != typed.end();)
    {
        if (eacp::Graphics::Keyboard::isKeyPressed (it->first))
            typedMisses[it->first] = 0;
        else if (++typedMisses[it->first] >= 3)   // (~90 ms: not a key-up still on its way)
        {
            player.engine().playKey (it->second, 0);
            typedMisses.erase (it->first);
            it = typed.erase (it);
            continue;
        }
        ++it;
    }
}

bool MainView::keyUp (const KeyEvent& key)
{
    const auto it = typed.find (key.keyCode);
    if (it == typed.end())
        return false;
    player.engine().playKey (it->second, 0);
    typedMisses.erase (it->first);
    typed.erase (it);
    return true;
}

void MainView::showAbout()
{
    if (modalOpen() || progressOverlay.isVisible())
        return;
    about = std::make_unique<AboutPanel>();
    about->onClose = [this] { closeModal(); };
    showModal (*about, AboutPanel::width, AboutPanel::height());
}

bool MainView::writeDefaults()
{
    auto s = makeWriteSheet();
    return s != nullptr && writeTo (s->choice(), false);
}

bool MainView::writeTo (const WriteChoice& choice, bool tell)
{
    auto c = choice;
    std::error_code ec;
    // 0.55.0: a recording's folder named by the mode it's written in: renamed first (the take and its sidecar with it)
    if (! c.renameTo.empty() && c.folder == source.parent_path() && ! fs::exists (c.renameTo))
    {
        const auto oldName = text::name (source);
        fs::rename (c.folder, c.renameTo, ec);
        if (ec)
        {
            setStatus ("Writing failed: couldn't rename " + text::name (c.folder));
            return false;
        }
        c.folder = c.renameTo;
        const auto renamed = c.folder / (text::name (c.folder) + " Original" + source.extension().string());
        for (const auto& f : fs::directory_iterator (c.folder, ec))
            if (f.is_regular_file() && text::startsWith (f.path().filename().string(), oldName))   // the take and "<take>.chop.json"
                fs::rename (f.path(), c.folder / (renamed.filename().string() + f.path().filename().string().substr (oldName.size())), ec);
        source = renamed;
        fileLabel.set (text::replaced (fileLabel.text, oldName, text::name (source)));
        player.engine().setDocument (source, audio, std::make_shared<const Analysis> (original));
        player.setTitle ("Chop - " + text::name (source));
    }
    // 0.23.0: writing again into the recording's own folder: the earlier cut files to the Trash first
    if (c.replace && ! trashCutFiles (c.folder, source))
    {
        setStatus ("Writing failed: the earlier cut files in " + text::name (c.folder) + " couldn't go to the Trash");
        return false;
    }
    WriteOptions opt;
    opt.held = c.held;
    opt.zoneFile = c.zoneFile || ! c.presetName.empty();   // 0.36.0: a preset is its zone file
    opt.appVersion = CHOP_VERSION;
    opt.longTakeWarnings = player.instrumentChoice() != Player::drumInstrument;
    opt.leftOut = leftOut;
    opt.mode = c.mode;
    // 2.16.0: with the generated samples, as the keys play them (the zone file, its WAV and the Cut Notes hold them too)
    const auto withMade = player.engine().withGenerated (audio, shown);
    opt.recordedFrames = withMade.recordedFrames;
    const auto r = writeAll (*withMade.audio, withMade.analysis, source, c.folder, opt);
    if (! r.error.empty())
    {
        setStatus ("Writing failed: " + r.error);
        if (tell)
            ask ("Writing failed", r.error, { "OK" }, {});
        return false;
    }
    lastWritten = c.folder;
    std::string presetText, presetError;
    if (! c.presetName.empty())
        presetText = player.engine().savePreset (c.presetName, r, presetError) ? ", preset \"" + player.engine().currentPresetName() + "\""
                                                                              : ". The preset failed: " + presetError;
    setWritten (true);
    setStatus ("Wrote " + std::to_string (r.noteFiles.size()) + " notes" + (r.zones > 0 ? " and a " + std::to_string (r.zones) + "-zone file" : std::string())
               + " to " + text::name (c.folder) + presetText + ".");
    if (! tell)
        return true;
    if (platform().deliverWritten)   // the web: the folder saved to the computer as one zip, where the owner chooses
        deliverWritten (c.folder, std::to_string (r.noteFiles.size()) + " notes"
                                      + (r.zones > 0 ? ", the " + std::to_string (r.zones) + "-zone file" : std::string()) + " and log.txt");
    // (2.12.0, the owner: "I don't need a post-write dialog ('Written') in either version": the status line says it)
    return true;
}

void MainView::deliverWritten (const fs::path& folder, const std::string& what)
{
    // 2.10.0 (the web): the page saves the written folder as one zip where the owner chooses; its answer, then a card
    platform().deliverWritten (folder, [weak = std::weak_ptr<bool> (alive), this, folder, what] (const std::string& where)
    {
        if (! weak.lock())
            return;
        const auto name = text::name (folder);
        if (where == "!zip")
        {
            setStatus ("Downloaded " + name + ".zip.");
            return;
        }
        if (! where.empty() && where[0] != '!')
        {
            setStatus ("Saved " + where + " to your computer.");
            return;
        }
        const std::string why = text::startsWith (where, "!error:") ? "It couldn't be saved: " + where.substr (7) + "\n\n"
                                                                   : std::string();
        ask ("Save to your computer", why + what + " are ready. Save them to your computer as one zip file?",
             { "Save the zip...", "Later" },   // (the first is the card's main button)
             [weak, this, folder, what] (int answer)
             {
                 if (weak.lock() && answer == 0)
                     deliverWritten (folder, what);
             });
    });
}

void MainView::showLastWritten()
{
    if (fs::is_directory (lastWritten))
        showInFinder ((lastWritten / "log.txt").string());
}

// --- the timer ---
void MainView::showProcessed()
{
    // 2.2.0: the overview and the close-up draw the takes as they play (the engine's newest set, for this recording)
    shownTakesVersion = player.engine().shownTakesVersion();
    auto p = player.engine().shownTakes();
    if (audio == nullptr || p == nullptr || p->recordedFrames != audio->frames() || std::abs (p->audio->rate - audio->rate) > 0.5)
        p = nullptr;   // another recording's
    samples.setProcessed (p);
    detail.setProcessed (p);
    updateSummary();   // 2.16.0: the generated count
}

MainView::Live MainView::readLive()
{
    auto& e = player.engine();
    Live l;
    l.position = e.position();
    l.playing = e.playingNote();
    l.chordShift = e.chordKeys().shift();
    l.askedChord = e.chordKeys().askedChord();
    l.lastKey = e.lastKey();
    if (player.instrumentChoice() == Player::generalInstrument)
        l.keyCount = e.keyViews (l.keys.data(), (int) l.keys.size());
    l.missingCount = e.keys().missingCount.load();
    l.missingNote = e.keys().missingNote.load();
    l.missingKind = e.keys().missingKind.load();
    return l;
}

void MainView::tick()
{
    player.updateHeardWait();
    updateLoadProgress();
    checkTypedKeys();   // 2.14.0
    player.engine().followInstrument();   // 2.6.0: each instrument's own Reverb amount on the knob
    if (player.engine().shownTakesVersion() != shownTakesVersion)
        showProcessed();
    syncControls();
    // 0.35.0 / 0.36.0: refilled from the preset in use, never while the menu is open (Jung 0.104.0's lesson)
    if (player.engine().presetsVersion() != shownPresetsVersion && ! presetBox.menuOpen())
        refreshPresetMenu();
    const Live live = heard.push (readLive(), player.heardWait);
    const int pos = live.position;
    overview.setPlayhead (pos);
    samples.setPlayhead (pos);
    detail.setPlayhead (pos);
    const int k = playingShown = live.playing;
    overview.setPlaying (k);
    samples.setPlaying (k);
    table.setPlaying (k);
    std::string now;
    const auto choice = player.instrumentChoice();
    auto noteLabel = [this] (int i) { const auto& n = shown.notes[(size_t) i]; return "#" + std::to_string (i + 1) + " " + noteText (n) + " " + typeOf (n); };
    if (choice == Player::generalInstrument)   // 0.42.0: every sounding key (its take, a shift bar each)
    {
        auto views = live.keys;
        const int count = live.keyCount;
        std::sort (views.begin(), views.begin() + count, [] (const auto& x, const auto& y) { return x.key < y.key; });
        std::vector<ShiftBar::Entry> bars;
        std::vector<std::string> takes;
        const int octave = player.octaveUp() ? -12 : 0;
        for (int i = 0; i < count; ++i)
        {
            const auto& v = views[(size_t) i];
            if (v.root >= 0)
                bars.push_back ({ v.key + octave - v.root, noteName (v.key).text(), v.held });
            if (v.note >= 0 && v.note < (int) shown.notes.size())
                if (const auto l = noteLabel (v.note); std::find (takes.begin(), takes.end(), l) == takes.end())
                    takes.push_back (l);
        }
        shiftBar.setEntries (count > 1 ? bars : bars.empty() ? std::vector<ShiftBar::Entry> {}
                                                             : std::vector<ShiftBar::Entry> { { bars[0].shift, {}, bars[0].held } });
        for (const auto& t : takes)
            now += (now.empty() ? "" : ",  ") + t;
    }
    else if (k >= 0 && k < (int) shown.notes.size())
    {
        const auto& n = shown.notes[(size_t) k];
        now = noteLabel (k);
        if (choice == Player::chordInstrument)
        {
            shiftBar.setShift (live.chordShift);
            if (const int a = live.askedChord; a >= 0)
                now = std::string (pitchClassName (a / 32)) + chordQualities()[(size_t) (a % 32)].suffix + "   (" + noteLabel (k) + ")";
        }
        else if (choice == Player::bassInstrument && live.lastKey >= 0 && n.root >= 0)
            shiftBar.setShift (live.lastKey + (player.octaveUp() ? -12 : 0) - n.root);
        else
            shiftBar.setShift ({});
    }
    else
        shiftBar.setShift ({});
    if (now.empty() && audio != nullptr)
        now = player.engine().hasZones() ? "Play a key (MIDI, a click below, or A S D...)" : "Preparing the takes...";
    nowPlaying.set (now);
    auto& keys = player.engine().keys();
    if (const int mc = live.missingCount; mc != lastMissingCount)
    {
        lastMissingCount = mc;
        const int note = live.missingNote, kind = live.missingKind;
        if (note >= 0 && kind >= 0 && kind < (int) std::size (allKinds))
            missingLabel.set ("Missing: " + std::string (noteName (note).text()) + " " + allKinds[kind] + " (key "
                              + noteName (note - keys.octave.load()).text() + ")");
    }
    else if (k >= 0 && ! missingLabel.text.empty())
        missingLabel.set ({});
    if (++ticks % 30 == 0)
    {
        player.refreshMidi();
        if ((int) player.midiInputs().size() != midiDeviceCount)
            fillMidiMenu();
    }
}

// --- keys, drops ---
bool MainView::keyDown (const KeyEvent& key)
{
    namespace K = KeyCode;
    if (progressOverlay.isVisible())
        return true;   // (modal)
    if (recorder != nullptr)
    {
        recorder->key (key);
        return true;
    }
    if (sheet != nullptr)
    {
        sheet->key (key);
        return true;
    }
    if (about != nullptr)
    {
        about->key (key);
        return true;
    }
    if (card != nullptr)
    {
        card->key (key);
        return true;
    }
    if (keymap != nullptr && keymap->key (key))
        return true;
    const bool command = key.modifiers.command;
    const auto c = text::lower (key.charactersIgnoringModifiers);
    if (command && c == "o") { chooseFile(); return true; }
    if (command && c == "s") { writeOutputs(); return true; }
    if (command && c == "r") { openRecorder(); return true; }   // (plain R undoes a note's edits)
    // 2.14.0 (the owner): the computer's keys play notes, Logic Pro's and Ableton Live's way (TypingKeys.h); Shift = an
    // octave higher. Never with Command / Option / Control (the browser's and Chop's shortcuts keep those)
    if (! command && ! key.modifiers.alt && ! key.modifiers.control)
    {
        if (const int st = typing::semitoneOf (key.keyCode); st >= 0)
        {
            if (! key.isRepeat && typed.find (key.keyCode) == typed.end())
            {
                const int note = typingBase() + st + (key.modifiers.shift ? 12 : 0);
                if (note >= 0 && note <= 127)
                {
                    player.engine().playKey (note, typingVelocity());
                    typed[key.keyCode] = note;
                    // eacp says which keys are held (so a key let go in another app is let go here): if it doesn't know
                    // this one now, it can't be asked, and only key-ups release
                    keyStateKnown = keyStateKnown && eacp::Graphics::Keyboard::isKeyPressed (key.keyCode);
                }
            }
            return true;
        }
        const bool octave = key.keyCode == typing::octaveDown || key.keyCode == typing::octaveUp;
        const bool loudness = key.keyCode == typing::velocityDown || key.keyCode == typing::velocityUp;
        if (octave || loudness)
        {
            if (! key.isRepeat || loudness)
            {
                if (octave)
                {
                    const int step = key.keyCode == typing::octaveUp ? 1 : -1;
                    const int lowest = miniKeyboard.lowestC();
                    typingOctave = std::clamp (typingOctave + step, -lowest / 12, (120 - lowest) / 12);
                }
                else
                    velocityStep = std::clamp (velocityStep + (key.keyCode == typing::velocityUp ? 1 : -1), 0,
                                               (int) typing::velocities.size() - 1);
                typingChanged();
            }
            return true;
        }
    }
    if (keymap != nullptr)
        return ! (spaceToHost && key.keyCode == K::Space);   // (the map open: only Escape / Return and the note keys)
    if (command || selected < 0)
    {
        return false;
    }
    if (key.keyCode == K::Space && ! spaceToHost)
    {
        if (player.engine().isPlaying())
            player.engine().stop();
        else
            play (selected);
        return true;
    }
    if (key.keyCode == K::UpArrow || key.keyCode == K::DownArrow)
    {
        selectNote (table.neighbour (selected, key.keyCode == K::UpArrow ? -1 : 1));   // 2.3.0: in the list's order
        return true;
    }
    if (key.modifiers.alt && key.keyCode == K::X)   // 2.14.0: Option-X (X plays a note now)
    {
        const bool on = shown.notes[(size_t) selected].excluded;   // toggles
        editNote (selected, [on] (Review& r, int onset, double rate) { r.setExcluded (onset, rate, ! on); }, false);
        return true;
    }
    if (key.modifiers.alt && key.keyCode == K::L)   // 2.14.0: Option-L (L plays a note now)
    {
        const bool on = ! shown.notes[(size_t) selected].isLong;
        editNote (selected, [on] (Review& r, int onset, double rate) { r.setLong (onset, rate, on); }, false);
        return true;
    }
    if (c == "r")
    {
        editNote (selected, [] (Review& r, int onset, double rate) { r.resetNote (onset, rate); }, false);
        return true;
    }
    if (c.size() == 1 && c[0] >= '1' && c[0] <= '8')
    {
        if (player.instrumentChoice() == Player::chordInstrument)
            return true;   // 0.45.0: chords are long or short only (L), no labels
        const auto l = allLabels[c[0] - '1'];
        editNote (selected, [l] (Review& r, int onset, double rate) { r.setLabel (onset, rate, l); }, false);
        return true;
    }
    return false;
}

bool MainView::isInterestedInFileDrop (const eacp::Vector<std::string>& files)
{
    return files.size() == 1 && isAudioFile (files[0]) && ! modalOpen();
}

void MainView::fileDragEnter (const eacp::Vector<std::string>& files, eacp::UI::Point)
{
    emptyState.setHighlighted (isInterestedInFileDrop (files));
}

void MainView::filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point)
{
    emptyState.setHighlighted (false);
    if (isInterestedInFileDrop (files))
        openFile (files[0]);
}

void MainView::mouseDown (const MouseEvent& e)
{
    focus();
    if (markBox().contains (e.position.x, e.position.y))   // the About box (in the app and in a host)
        showAbout();
}

bool MainView::mouseWheelMove (const MouseEvent& e)
{
    if (! platform().scrollPage || e.modifiers.command)
        return false;
    platform().scrollPage (-wheelSteps (e, false) * (e.preciseWheel ? 1.0f : 3.0f));
    return true;
}

// --- drawing and layout ---
void MainView::draw (Canvas& g)
{
    // 0.29.0: Studio Hardware: charcoal modules on a darker ground
    metal::window (g, area());   // 2.21.0: worn steel
    for (const auto* w : { (const Widget*) &envelopePanel, (const Widget*) &volumePanel, (const Widget*) &pressureMonitor, (const Widget*) &effectsPanel })
        metal::shadow (g, w->placed(), 6.0f);   // (these draw their own plates)
    for (const auto& [m, at] : { std::pair<Box, metal::Place> { topBar, metal::place::topBar }, { overviewArea, metal::place::samples },
                                 { rackArea, metal::place::rack }, { detailArea, metal::place::detail }, { tableArea, metal::place::list } })
    {
        if (m.empty())
            continue;
        metal::shadow (g, m, 9.0f);
        look::module (g, m, at);
    }
    {   // NY | CHOP v<version> (0.35.0: as Jung and Mug Synth); the big letters a little above the bar's centre
        // (its optical centre: centred exactly, they look low), both letter blocks centred at the same height
        const float x = topBar.x + 16, y = topBar.y, h = topBar.h;
        g.colour (look::text);
        g.text ("NY", { x, y - 0.5f, 36, h }, Type { 22.0f, true, "Georgia" });
        g.colour (look::dimText.withAlpha (0.6f));
        g.fill ({ x + 38, y + 14, 1, h - 28 });
        g.colour (look::accent);
        g.text ("CHOP", { x + 48, y - 1.5f, 80, h }, Type::strong (26.0f));
        g.colour (look::dimText);
        g.text ("v" CHOP_VERSION, { x + 126, y, 50, h }, Type::plain (11.5f));   // centred as the bar's other fields
    }
    g.colour (look::dimText);
    g.text ("PRESET", presetLabelBox, look::titleType(), Align::right);
    g.text ("Held:", heldLabelBox, Type::plain (13.0f), Align::right);
    if (! fileChip.empty())
    {
        g.colour (look::field);
        g.fillRound (fileChip, 7.0f);
        g.colour (look::panelLine);
        g.outlineRound (fileChip.inset (0.5f), 7.0f, 1.0f);
    }
    if (written)
    {
        const auto r = statusLabel.placed();
        const float textW = std::min (r.w, Canvas::width (statusLabel.text, statusLabel.type));
        g.colour (Rgb::hex (0xff7cc47c));
        g.fillEllipse ({ r.right() - textW - 16, r.cy() - 4.0f, 8.0f, 8.0f });
    }
    auto titleRow = [] (Box m) { return Box { m.x + 14, m.y + 8, m.w - 28, 18 }; };
    look::title (g, "Samples", titleRow (overviewArea));
    {   // the legend: 2.5.0 (the owner): each kind among the playable samples, in its own colour
        float x = overviewArea.x + 100;
        for (const auto& [name, c] : legend())
        {
            g.colour (c);
            g.fillRound ({ x, overviewArea.y + 13.0f, 8.0f, 8.0f }, 2.0f);
            g.colour (look::dimText);
            const float w = Canvas::width (name, look::titleType());
            g.text (name, { x + 12, overviewArea.y + 8, w + 4, 18 }, look::titleType());
            x += std::ceil (w) + 30;
        }
    }
    if (! recordingCaption.empty())   // 2.4.0: the thin strip under the samples
    {
        g.colour (look::dimText);
        g.text (look::upper ("Recording"), recordingCaption, look::titleType());
        const float w = Canvas::width (look::upper ("Recording"), look::titleType());
        if (audio != nullptr)
            g.text ("as recorded, with the gaps  \xc2\xb7  " + text::fixed (audio->frames() / audio->rate, 1) + " s",
                    recordingCaption.fromLeft (recordingCaption.x + w + 12), Type::plain (11.0f));
        const float lw = Canvas::width (look::upper ("Left out"), look::titleType());   // the grey notes in it
        g.colour (Rgb::hex (0xff74777e));   // (2.21.0: lighter, to show on the steel)
        g.fillRound ({ recordingCaption.right() - lw - 12, recordingCaption.cy() - 4.0f, 8.0f, 8.0f }, 2.0f);
        g.colour (look::dimText);
        g.text (look::upper ("Left out"), { recordingCaption.right() - lw, recordingCaption.y, lw + 2, recordingCaption.h }, look::titleType());
    }
    look::title (g, "Play", titleRow (rackArea));
    g.colour (look::dimText);
    for (const auto& [label, box] : { std::pair<const char*, Box> { "Instrument", instrumentLabelBox }, { "Voices", voicesLabelBox },
                                      { "Takes", modeLabelBox }, { "Pitch", pitchLabelBox }, { "Repeat", repeatLabelBox } })
        g.text (label, box.fromLeft (box.x + 1), Type::plain (11.5f));
    if (midiBox.isVisible())
        g.text ("MIDI in", midiLabelBox, Type::plain (11.5f));
    if (! nowArea.empty())
    {
        g.colour (look::field);
        g.fillRound (nowArea, 7.0f);
        g.colour (look::panelLine);
        g.outlineRound (nowArea.inset (0.5f), 7.0f, 1.0f);
        look::title (g, "Now playing", { nowArea.x + 10, nowArea.y + 5, nowArea.w - 20, 14 });
    }
}

void MainView::resized()
{
    // 0.29.0, Studio Hardware: the top bar; the overview; then the Play rack | the note close-up over the list | the
    // envelope over the keys' aftertouch
    auto r = area().inset (12);
    topBar = r.cutTop (52);
    r.cutTop (10);
    emptyState.place (r);
    progressOverlay.place (area());
    dimmer->place (area());
    markLink.place (markBox());
    overviewArea = r.cutTop (198);   // 2.4.0: the samples (as the overview was) + the recording strip
    r.cutTop (10);
    rackArea = r.cutLeft (272);
    r.cutLeft (10);
    auto right = r.cutRight (300);
    r.cutRight (10);
    detailArea = r.cutTop (178);
    r.cutTop (10);
    tableArea = r;
    {   // the top bar, right to left: Write, Held, Clear, Open, Record, the status; the file's chip after the name
        auto t = topBar.inset (12, 9);
        writeButton.place (t.cutRight (84));
        t.cutRight (8);
        heldBox.place (t.cutRight (172));
        heldLabelBox = t.cutRight (42);
        t.cutRight (10);
        clearButton.place (t.cutRight (58));
        t.cutRight (6);
        openButton.place (t.cutRight (60));
        t.cutRight (6);
        recordButton.place (t.cutRight (90));
        t.cutRight (12);
        t.cutLeft (198);   // NY | CHOP v... and the "?"
        guideButton.setBounds ({ topBar.x + 184, topBar.y + 17, 18, 18 });
        presetLabelBox = t.cutLeft (56).inset (0, 0).sized (48, t.h);
        presetBox.place (t.cutLeft (154));
        t.cutLeft (10);
        statusLabel.place (t.cutRight (std::floor (std::min (230.0f, t.w * 2 / 5))));
        t.cutRight (10);
        fileChip = t;
        fileLabel.place (t.inset (10, 0));
    }
    {   // the overview: the title row (legend drawn, summary and warnings), the waveform
        auto o = overviewArea.inset (14, 0);
        auto head = Box { o.x, overviewArea.y + 8, o.w, 18 };
        summary.place (head.cutRight (340));
        head.cutLeft (420);
        warningsLine.place (head);
        placeWarnings();
        samples.place ({ o.x, overviewArea.y + 30, o.w, 108 });
        recordingCaption = { o.x, overviewArea.y + 144, o.w, 14 };
        overview.place ({ o.x, overviewArea.y + 160, o.w, 28 });
    }
    {   // the Play rack
        auto k = Box { rackArea.x + 14, rackArea.y + 32, rackArea.w - 28, rackArea.h - 46 };
        auto withLabel = [&k] (Box& label, float h)
        {
            label = k.cutTop (16);
            auto row = k.cutTop (h);
            k.cutTop (10);
            return row;
        };
        instrumentButtons.place (withLabel (instrumentLabelBox, 32));
        voicesButtons.place (withLabel (voicesLabelBox, 28));
        modeBox.place (withLabel (modeLabelBox, 32));
        k.cutTop (-6);
        notRecorded.place (k.cutTop (30));
        k.cutTop (6);
        auto two = k.cutTop (16);
        pitchLabelBox = two.cutLeft (std::floor (two.w / 2 + 4));
        repeatLabelBox = two;
        auto pr = k.cutTop (30);
        pitchBox.place (pr.cutLeft (std::floor (pr.w / 2 - 4)));
        pr.cutLeft (8);
        repeatButtons.place (pr);
        k.cutTop (10);
        octaveToggle.place (k.cutTop (22));
        k.cutTop (8);
        if (midiBox.isVisible())
        {
            auto m = k.cutTop (28);
            midiLabelBox = m.cutLeft (52);
            midiBox.place (m);
        }
        const float shiftHeight = std::clamp (k.h - 60 - 8 - 48 - 6 - 6, 16.0f, 110.0f);
        shiftBar.place (k.cutBottom (shiftHeight));
        k.cutBottom (6);
        miniKeyboard.place (k.cutBottom (48));   // (2.14.0: plays when clicked)
        k.cutBottom (8);
        {   // Now playing, and right of it the ? (2.14.0: the computer keys' map), the same height
            auto row = k.cutBottom (50);
            keymapButton.place (row.cutRight (30));
            row.cutRight (6);
            nowArea = row;
        }
        nowPlaying.place ({ nowArea.x + 8, nowArea.y + 18, nowArea.w - 16, 26 });
        missingLabel.place ({ nowArea.x + 8, nowArea.y + 34, nowArea.w - 16, 14 });
    }
    detail.place (detailArea.inset (10));
    {   // the list, the keys under it
        auto tb = tableArea.inset (1);
        keysLabel.place (tb.cutBottom (22).inset (12, 0));
        table.place (tb.inset (0, 2));
    }
    {   // 0.34.0: the envelope, and the Volume right of it
        auto top = right.cutTop (236);
        volumePanel.place (top.cutRight (72));
        top.cutRight (8);
        envelopePanel.place (top);
    }
    right.cutTop (10);
    const float keysHeight = std::floor ((right.h - 10) / 2);   // 0.48.0: Keys & Aftertouch at half its height, the Effects above
    pressureMonitor.place (right.cutBottom (keysHeight));
    right.cutBottom (10);
    effectsPanel.place (right);
    if (recorder != nullptr)
        recorder->place (area().centred (RecordPanel::width, RecordPanel::height));
    if (sheet != nullptr)
        sheet->place (area().centred (WriteSheet::width, WriteSheet::height));
    if (about != nullptr)
        about->place (area().centred (AboutPanel::width, AboutPanel::height()));
    if (card != nullptr)
        card->place (area().centred (AskCard::width, card->height()));
    if (keymap != nullptr)
        keymap->place (area().centred (KeymapPanel::width, KeymapPanel::height));
}
} // namespace sc::gui
