#include "JungWindow.h"
#include "Skin.h"
#include <eacp/Core/App/App.h>
#include "../BassKits.h"
#include "../Bundle.h"
#include "../Engine/ParamIds.h"
#include "../KitStore.h"
#include "../Presets.h"
#include "../Samples/Importer.h"
#include "../Text.h"
#include <cmath>
#include <cstdlib>

namespace jung::window
{
namespace
{
    constexpr float margin = 24, topH = 56, stripsY = 62, panelLabelY = stripsY + VoiceStrip::stripHeight + 6;
    constexpr float panelY = panelLabelY + 22;
    constexpr float sequencerY = panelY + VoicePanel::panelHeight + 8;

    std::string withoutEdited (std::string s)
    {
        if (const auto p = s.find (" (edited)"); p != std::string::npos) s = s.substr (0, p);
        return s;
    }

    std::string joinedLines (const std::string& text, const char* separator)
    {
        std::string out;
        size_t start = 0;
        while (start <= text.size())
        {
            const auto end = text.find ('\n', start);
            const auto line = text.substr (start, end == std::string::npos ? std::string::npos : end - start);
            if (! line.empty()) out += (out.empty() ? "" : separator) + line;
            if (end == std::string::npos) break;
            start = end + 1;
        }
        return out;
    }

    void place (kit::Component& c, float x, float y, float w, float h) { c.setBounds (Box { x, y, w, h }); }
}

JungWindow::JungWindow (JungEngine& engine, Edits& edits)
    : context (engine, edits),
      master (context, id::masterVolume, ""),
      endOnOne (context, id::endOnOne, "1st"),
      switchPreset (context, id::presetKeys, "SWITCHING"),
      pitchWheelBox (context, id::pitchBendRange, "")
{
    context.dialogs = &dialogs;
    setSize (width, height);

    master.setTooltip ("Master volume (all outputs)");
    addAndMakeVisible (master);

    for (int v = 0; v < numVoices; ++v)
    {
        strips[(size_t) v] = std::make_unique<VoiceStrip> (context, v, [this] (int voice) { selectVoice (voice); });
        addAndMakeVisible (*strips[(size_t) v]);
        panels[(size_t) v] = std::make_unique<VoicePanel> (context, v);
        addHidden (*panels[(size_t) v]);
    }
    bassStrip = std::make_unique<BassStrip> (context, [this] (int voice) { selectVoice (voice); });
    addAndMakeVisible (*bassStrip);
    bassPanel = std::make_unique<BassPanel> (context);
    addHidden (*bassPanel);
    sequencer = std::make_unique<SequencerPanel> (context);
    addAndMakeVisible (*sequencer);
    grooveEditor = std::make_unique<GrooveEditor> (context);
    addHidden (*grooveEditor);

    styleButton (editGrooveButton);
    editGrooveButton.setTooltip ("Edit the patterns of this Groove (step editor)");
    editGrooveButton.onClick = [this] { showGrooveEditor (! grooveEditor->isVisible()); };
    addAndMakeVisible (editGrooveButton);

    switchPreset.button.setConnectedEdges (kit::TextButton::right);   // one control with Edit
    switchPreset.button.setTooltip ("On: MIDI notes C3..B3 load presets (C3 = the first preset unless you change it with Edit)");
    addAndMakeVisible (switchPreset);
    styleButton (presetKeysEditButton);
    presetKeysEditButton.setConnectedEdges (kit::TextButton::left);
    presetKeysEditButton.setTooltip ("Choose which preset each key C3..B3 loads");
    presetKeysEditButton.onClick = [this] { presetKeysPanel->open(); };
    addAndMakeVisible (presetKeysEditButton);

    fillPresetBox (engine.currentPreset.load());   // 0.57.0: one sub-menu per genre
    presetBox.setTextWhenNothingSelected ("(song)");
    presetBox.setTooltip ("Factory presets: a Groove and the kit that plays it");
    presetBox.onChange = [this]
    {
        if (const int i = presetBox.getSelectedId() - 1; i >= 0)
        {
            context.engine.applyPreset (i);
            fillPresetBox (context.engine.currentPreset.load());   // 0.104.0: its genre ticked at once
        }
    };
    addAndMakeVisible (presetBox);

    endOnOne.button.setTooltip ("Stop on the 1st beat: when you let go of the keys, Jung plays to the next bar's beat 1 "
                                "and ends there with a kick and ride (and the bass's root). Off: it stops on the next beat.");
    addAndMakeVisible (endOnOne);
    styleButton (keyboardsButton);
    keyboardsButton.setFont (font (11.5f));
    keyboardsButton.setTooltip ("Second keyboard: another MIDI keyboard loads presets (C2 = the first preset in its list, each key "
                                "up the next); the main keyboard's C3-B3 then do nothing. Click: on / off. Hold a second: swap the keyboards.");
    keyboardsButton.onShortPress = [this] { context.engine.setSecondKeyboard (! context.engine.isSecondKeyboardOn()); refreshNow(); };
    keyboardsButton.onLongPress = [this] { context.engine.swapKeyboards(); refreshNow(); };
    keyboardsButton.setToggleState (engine.isSecondKeyboardOn());
    addAndMakeVisible (keyboardsButton);

    pitchWheelBox.box.setTooltip ("Pitch wheel: bends every drum live, up and down by this range");
    addAndMakeVisible (pitchWheelBox);
    styleButton (modWheelButton);
    modWheelButton.setTooltip ("Mod wheel on/off: at the bottom the pattern plays as written, pushing up (from 1 %) adds the "
                               "busier layers, above 20 % every chorus cycle starts with a ride accent, and near the top the "
                               "pattern's rolls or double-time (on the next beat)");
    modWheelButton.onClick = [this]
    {
        context.setRealOnce (id::modWheelMode, context.real (id::modWheelMode) > 0.5f ? 0.0f : 1.0f);
        refreshNow();
    };
    context.bindings.insert (id::modWheelMode);
    addAndMakeVisible (modWheelButton);
    outputsBox.addItem ("Stereo Output", 1);
    outputsBox.addItem ("Multi-Output", 2);
    outputsBox.setTooltip ("Stereo: every voice plays on Jung's main output. Multi: each voice plays on its own output "
                           "(by role), for Logic's Multi-Output version; each voice's OUTPUT menu appears.");
    outputsBox.onChange = [this] { context.setRealOnce (id::outputMode, (float) (outputsBox.getSelectedId() - 1)); };
    context.bindings.insert (id::outputMode);
    addAndMakeVisible (outputsBox);

    kitBox.setTextWhenNothingSelected ("(custom)");
    kitBox.setTooltip ("Kits: the setup of all 8 voices. Choosing one keeps the Groove and its patterns.");
    kitBox.onChange = [this]
    {
        if (const int i = kitBox.getSelectedId() - 1; i >= 0 && i < (int) kitItemIds.size())
        {
            context.engine.applyKit (kitItemIds[(size_t) i]);
            refreshKitBox();
        }
    };
    addAndMakeVisible (kitBox);
    for (auto* b : { &saveKitButton, &deleteKitButton, &shareButton, &saveBassKitButton, &deleteBassKitButton, &importButton })
        styleButton (*b);
    saveKitButton.setTooltip ("Save the 8 voices as a user kit, for any song and Groove");
    saveKitButton.onClick = [this] { askKitName(); };
    addAndMakeVisible (saveKitButton);
    deleteKitButton.setTooltip ("Move this user kit to the Trash (songs keep their own voices)");
    deleteKitButton.onClick = [this]
    {
        const auto kid = context.engine.getKitId();
        std::string name = kid;
        for (const auto& k : listUserKits())
            if (k.id == kid)
                name = k.name;
        dialogs.ask ("Delete user kit", "Move the kit \"" + name + "\" to the Trash? The voices stay as they are.",
                     { { "Move to Trash", 1 }, { "Cancel", 0 } },
                     [this, kid] (int result)
                     {
                         if (result == 1 && deleteUserKit (kid))
                             ++context.engine.userKitRevision;
                     });
    };
    addAndMakeVisible (deleteKitButton);
    shareButton.setTooltip ("Take a kit or a whole preset to another Mac: one .jung file with its user samples; or import one");
    shareButton.onClick = [this] { showShareMenu(); };
    addAndMakeVisible (shareButton);

    bassKitBox.setTextWhenNothingSelected ("(custom)");
    bassKitBox.setTooltip ("Bass kits: the bass's sound and settings, for any drum kit. \"Kit's own bass\" goes back to the drum kit's.");
    bassKitBox.onChange = [this]
    {
        if (const int i = bassKitBox.getSelectedId() - 1; i >= 0 && i < (int) bassKitItemIds.size())
        {
            context.engine.applyBassKit (bassKitItemIds[(size_t) i]);
            refreshBassKitBox();
            bassPanel->refresh();
        }
    };
    addHidden (bassKitBox);
    saveBassKitButton.setTooltip ("Save the bass as it is now as a user bass kit, for any drum kit");
    saveBassKitButton.onClick = [this] { askBassKitName(); };
    addHidden (saveBassKitButton);
    deleteBassKitButton.setTooltip ("Move this user bass kit to the Trash (its sample stays; songs keep their own bass)");
    deleteBassKitButton.onClick = [this]
    {
        const auto bid = context.engine.getBassKitId();
        std::string name = bid;
        for (const auto& k : listUserBassKits())
            if (k.id == bid)
                name = k.name;
        dialogs.ask ("Delete user bass kit",
                     "Move the bass kit \"" + name + "\" to the Trash? The bass stays as it is, and its sample stays in User Samples.",
                     { { "Move to Trash", 1 }, { "Cancel", 0 } },
                     [this, bid] (int result)
                     {
                         if (result == 1)
                             context.engine.deleteBassKit (bid);
                         refreshBassKitBox();
                     });
    };
    addHidden (deleteBassKitButton);
    importButton.setTooltip ("Import a bass recording (one WAV of many notes): Jung finds, tunes and sorts the notes, "
                             "you play it from the keyboard, then it becomes a new bass kit");
    importButton.onClick = [this] { openImportPanel(); };
    addHidden (importButton);

    importPanel = std::make_unique<ImportPanel> (context);
    importPanel->onBassChanged = [this]
    {
        refreshBassKitBox();
        bassPanel->refresh();
        bassStrip->refresh();
        repaint();
    };
    importPanel->onImported = [this] (const std::string& message, bool ok) { dialogs.message ("Import samples", message, ! ok); };
    tonePanel = std::make_unique<TonePanel> (context);
    tonePanel->onApplied = [this]
    {
        refreshBassKitBox();
        bassPanel->refresh();
        bassStrip->refresh();
    };
    presetKeysPanel = std::make_unique<PresetKeysPanel> (context);

    styleButton (showoffButton);
    showoffButton.setFont (font (11.5f));
    showoffButton.setTooltip ("For demo videos. SHOWOFF 1: a big card for 2 seconds when you start the bass, change preset, go "
                              "to a chorus or a break... SHOWOFF 2: a drummer and a bassist play along, with those messages "
                              "at the bottom. Click to cycle Off, 1, 2.");
    showoffButton.onClick = [this] { setShowoffMode ((context.engine.showoffMode.load() + 1) % 3); };
    addAndMakeVisible (showoffButton);
    showoffStage = std::make_unique<ShowoffStage>();
    addHidden (*showoffStage);
    showoffOverlay = std::make_unique<ShowoffOverlay>();
    addHidden (*showoffOverlay);
    setShowoffMode (engine.showoffMode.load());
    addHidden (*presetKeysPanel);
    addHidden (*importPanel);
    addHidden (*tonePanel);
    engine.rescanUserSamples();   // 0.76.0: user samples another Jung saved meanwhile
    sampleViewer = std::make_unique<SampleViewer> (context);
    addHidden (*sampleViewer);
    for (int v = 0; v < numVoices; ++v)
    {
        panels[(size_t) v]->onShowZones = [this, v] { sampleViewer->open (v); };
        panels[(size_t) v]->onImportAudio = [this, v] { importAudio (v); };
    }
    bassPanel->onImportAudio = [this] { importAudio (SampleManager::bassSlot); };
    bassPanel->onShowZones = [this] { sampleViewer->open (SampleManager::bassSlot); };
    bassPanel->onSuggestEq = [this] { tonePanel->open(); };
    logoButton.onClick = [this] { about.show(); about.grabKeyboardFocus(); };
    addAndMakeVisible (logoButton);
    addAndMakeVisible (guideButton);
    addHidden (about);
    addHidden (dialogs);   // over everything
    tips.background = colours::panel;
    tips.border = colours::panelEdge;
    tips.textColour = colours::text;
    addHidden (tips);      // and the tooltips over that

    resized();
    selectVoice (std::clamp (engine.selectedVoice.load(), 0, numVoices));
    refreshNow();
}

JungWindow::~JungWindow()
{
    stopTimer();
}

bool JungWindow::isShowingSampleControls() const
{
    return selected == numVoices ? bassPanel->showsSampleControls() : panels[(size_t) selected]->showsSampleControls();
}

Box JungWindow::kitLabelArea() const { return { kitBox.getX() - 74, panelLabelY, 70, 20 }; }

//==============================================================================
// Kits

void JungWindow::rebuildKitList()
{
    kitListRevision = context.engine.userKitRevision.load();
    kitBox.clear();
    kitItemIds.clear();
    kitBox.addSectionHeading ("Factory kits");
    for (const auto& k : factoryKits())
    {
        kitItemIds.push_back (k.id);
        kitBox.addItem (k.name, (int) kitItemIds.size());
    }
    const auto user = listUserKits();
    if (! user.empty())
    {
        kitBox.addSeparator();
        kitBox.addSectionHeading ("User kits");
        for (const auto& k : user)
        {
            kitItemIds.push_back (k.id);
            kitBox.addItem (k.name, (int) kitItemIds.size());
        }
    }
}

void JungWindow::refreshKitBox()
{
    auto& e = context.engine;
    if (kitListRevision != e.userKitRevision.load())
        rebuildKitList();
    const auto kid = e.getKitId();
    const auto it = std::find (kitItemIds.begin(), kitItemIds.end(), kid);
    const int item = it == kitItemIds.end() ? 0 : (int) (it - kitItemIds.begin()) + 1;
    if (item > 0 && e.isKitEdited())
    {
        const auto text = kitBox.getItemText (item - 1) + " (edited)";
        if (kitBox.getText() != text)
            kitBox.setText (text);
    }
    else if (kitBox.getSelectedId() != item || kitBox.getText() != (item > 0 ? kitBox.getItemText (item - 1) : std::string()))
        kitBox.setSelectedId (item);
    deleteKitButton.setEnabled (isUserKitId (kid) && item > 0);
}

void JungWindow::askKitName()
{
    auto suggestion = withoutEdited (kitBox.getText());
    if (suggestion.empty() || suggestion == "(custom)")
        suggestion = "My Kit";
    dialogs.askText ("Save kit", "A name for the 8 voices as they are now:", suggestion, "Save",
                     [this] (int result, std::string name)
                     {
                         if (result != 1)
                             return;
                         std::string error;
                         if (context.engine.saveKitAs (name, error).empty())
                             dialogs.message ("Jung", "Could not save the kit: " + error, true);
                         refreshKitBox();
                     });
}

void JungWindow::rebuildBassKitList()
{
    auto& e = context.engine;
    bassKitListRevision = e.userBassKitRevision.load();
    bassKitListKitPointer = e.getKitBassKitId() + "|" + e.getKitId();
    bassKitBox.clear();
    bassKitItemIds.clear();
    std::string own = "Kit's own bass";
    if (const auto* fb = findFactoryBassKit (e.getKitBassKitId()))
        own += "  (" + std::string (fb->name) + ")";
    bassKitItemIds.push_back ({});
    bassKitBox.addItem (own, 1);
    bassKitBox.addSectionHeading ("Factory bass kits");
    for (const auto& b : factoryBassKits())
    {
        bassKitItemIds.push_back (b.id);
        bassKitBox.addItem (b.name, (int) bassKitItemIds.size());
    }
    const auto user = listUserBassKits();
    if (! user.empty())
    {
        bassKitBox.addSeparator();
        bassKitBox.addSectionHeading ("User bass kits");
        for (const auto& b : user)
        {
            bassKitItemIds.push_back (b.id);
            bassKitBox.addItem (b.name, (int) bassKitItemIds.size());
        }
    }
}

void JungWindow::refreshBassKitBox()
{
    auto& e = context.engine;
    if (bassKitListRevision != e.userBassKitRevision.load() || bassKitListKitPointer != e.getKitBassKitId() + "|" + e.getKitId())
        rebuildBassKitList();
    const auto bid = e.getBassKitId();
    int item = 0;
    if (! bid.empty())
        if (const auto it = std::find (bassKitItemIds.begin() + 1, bassKitItemIds.end(), bid); it != bassKitItemIds.end())
            item = (int) (it - bassKitItemIds.begin()) + 1;
    if (bid.empty() && isUserKitId (e.getKitId()))
        item = 1;   // a user kit's own saved bass
    if (item > 0 && e.isBassKitEdited())
    {
        const auto text = bassKitBox.getItemText (item - 1) + " (edited)";
        if (bassKitBox.getText() != text)
            bassKitBox.setText (text);
    }
    else if (bassKitBox.getSelectedId() != item || bassKitBox.getText() != (item > 0 ? bassKitBox.getItemText (item - 1) : std::string()))
        bassKitBox.setSelectedId (item);
    deleteBassKitButton.setEnabled (isUserBassKitId (bid) && item > 0);
}

void JungWindow::askBassKitName()
{
    auto suggestion = withoutEdited (bassKitBox.getText());
    if (const auto p = suggestion.find ("  ("); p != std::string::npos)
        suggestion = suggestion.substr (0, p);
    if (suggestion.empty() || suggestion == "(custom)" || suggestion == "Kit's own bass")
        suggestion = "My Bass";
    dialogs.askText ("Save bass kit", "A name for the bass as it is now:", suggestion, "Save",
                     [this] (int result, std::string name)
                     {
                         if (result != 1)
                             return;
                         std::string error;
                         if (context.engine.saveBassKitAs (name, error).empty())
                             dialogs.message ("Jung", "Could not save the bass kit: " + error, true);
                         refreshBassKitBox();
                     });
}

void JungWindow::updateKitRow()
{
    const bool editing = grooveEditor->isVisible();
    const bool bass = selected == numVoices;
    for (auto* c : std::initializer_list<kit::Component*> { &kitBox, &saveKitButton, &deleteKitButton })
        c->setVisible (! editing && ! bass);
    for (auto* c : std::initializer_list<kit::Component*> { &bassKitBox, &saveBassKitButton, &deleteBassKitButton, &importButton })
        c->setVisible (! editing && bass);
    shareButton.setVisible (! editing);
    resized();
    if (bass)
        refreshBassKitBox();
    repaint();
}

void JungWindow::openImportPanel()
{
    if (! importPanel->isVisible())
        importPanel->open();
}

//==============================================================================
// Importing and sharing

void JungWindow::importAudio (int slot)
{
    if (slot == SampleManager::bassSlot)   // 0.93.0: a bass recording goes through IMPORT SAMPLES
    {
        openImportPanel();
        return;
    }
    eacp::Apps::FilePickerOptions options;   // 1.1.2: eacp's panels, modeless (Logic keeps running)
    options.title = "Import a drum recording (one hit, or a loop)";
    options.initialDirectory = jung::platform::utf8 (platform::musicFolder());
    options.allowedExtensions = { "wav", "aif", "aiff", "flac", "json" };
    eacp::Apps::chooseFileAsync (options, [this, slot, alive = std::weak_ptr<bool> (aliveToken)] (const std::optional<std::string>& picked)
    {
        if (alive.expired() || ! picked)
            return;
        const std::vector<std::filesystem::path> chosen { jung::platform::u8path (*picked) };
        std::vector<std::string> lines;
        std::string error;
        if (importAudioFrom (chosen.front(), slot, lines, error))
        {
            std::string text;
            for (const auto& l : lines) text += l + "\n";
            dialogs.message ("Imported " + jung::platform::utf8 (chosen.front().filename()),
                             text + "\nSaved as a user sample. Check it in the sample editor; change what you like and Save.");
        }
        else
            dialogs.message ("Jung", "Could not import: " + error, true);
    });
}

bool JungWindow::importAudioFrom (const std::filesystem::path& file, int slot, std::vector<std::string>& report, std::string& error)
{
    auto& e = context.engine;
    const bool bass = slot == SampleManager::bassSlot;
    std::string idText;
    std::vector<std::string> lines;
    std::filesystem::path zoneJson, zoneWav;
    bool ok = true;
    if (importer::isZonePair (file, zoneJson, zoneWav))   // 0.89.0: a Chop zone file, as it is
    {
        if (! bass)
        {
            error = "a Sample Cutter zone file is a bass sample: import it from the bass's sample menu";
            return false;
        }
        ok = importer::importZonePair (file, e.getLibrary().getUserRoot(), idText, lines, error);
    }
    else if (file.extension() == ".json")
    {
        error = jung::platform::utf8 (file.filename()) + " is not a Sample Cutter zone file (or its WAV is not beside it)";
        return false;
    }
    else
        ok = importer::importFile (file, bass, e.getLibrary().getUserRoot(), idText, lines, error);
    report.insert (report.end(), lines.begin(), lines.end());
    if (! ok)
        return false;
    e.rescanUserSamples();
    if (bass)
        context.setRealOnce (id::bass::mode, (float) (int) VoiceMode::sample);
    else
    {
        context.setRealOnce (voiceParamKey (slot, id::mode), (float) (int) VoiceMode::sample);
        // a loop plays its slices (Markers); one hit plays whole
        context.setRealOnce (voiceParamKey (slot, id::slices), (float) sliceChoiceIndex (idText.rfind ("user:Breaks/", 0) == 0 ? -1 : 0));
    }
    e.getSamples().setSampleSync (slot, idText);
    selectVoice (slot);
    refreshNow();
    sampleViewer->open (slot);
    return true;
}

void JungWindow::showShareMenu()
{
    kit::PopupMenu menu;
    menu.addItem (1, "Export kit...");
    menu.addItem (2, "Export preset (Groove, kit, bass and settings)...");
    menu.addSeparator();
    menu.addItem (3, "Import kit or preset...");
    menu.showUnder (shareButton, [this, alive = std::weak_ptr<bool> (aliveToken)] (int result)
    {
        if (alive.expired())
            return;
        if (result == 1 || result == 2)
        {
            const bool preset = result == 2;
            auto name = withoutEdited (preset ? presetBox.getText() : kitBox.getText());
            if (name.empty() || name[0] == '(')
                name = preset ? "My Preset" : "My Kit";
            eacp::Apps::FileSaveOptions options;
            options.title = preset ? "Export preset" : "Export kit";
            options.initialDirectory = jung::platform::utf8 (platform::desktopFolder());
            options.suggestedName = text::legalFileName (name) + bundle::extension;
            options.allowedExtensions = { "jung" };
            eacp::Apps::chooseSaveFileAsync (options, [this, preset, alive] (const std::optional<std::string>& chosen)
            {
                if (! alive.expired() && chosen)
                    exportBundleTo (jung::platform::u8path (*chosen).replace_extension (bundle::extension), preset);
            });
        }
        else if (result == 3)
        {
            eacp::Apps::FilePickerOptions options;
            options.title = "Import a kit or preset";
            options.initialDirectory = jung::platform::utf8 (platform::desktopFolder());
            options.allowedExtensions = { "jung" };
            eacp::Apps::chooseFileAsync (options, [this, alive] (const std::optional<std::string>& chosen)
            {
                if (! alive.expired() && chosen)
                    importBundleFrom (jung::platform::u8path (*chosen));
            });
        }
    });
}

void JungWindow::exportBundleTo (const std::filesystem::path& file, bool wholePreset)
{
    std::string error;
    if (context.engine.exportBundle (file, wholePreset, error))
        dialogs.message ("Jung", std::string (wholePreset ? "Preset" : "Kit") + " exported to " + jung::platform::utf8 (file)
                                     + ". Open it with SHARE > Import on any Mac with Jung.");
    else
        dialogs.message ("Jung", "Could not export: " + error, true);
}

void JungWindow::importBundleFrom (const std::filesystem::path& file)
{
    std::string reportText, error;
    const bool ok = context.engine.importBundle (file, reportText, error);
    refreshKitBox();
    refreshNow();
    dialogs.message ("Jung", ok ? reportText : "Could not import: " + error, ! ok);
}

//==============================================================================

void JungWindow::showGrooveEditor (bool show)
{
    editGrooveButton.setToggleState (show);
    if (show)
        grooveEditor->reloadFromProcessor();
    grooveEditor->setVisible (show);
    sequencer->setVisible (! show);
    updateKitRow();
    showSelectedPanel();
    repaint();
}

void JungWindow::showSelectedPanel()
{
    const bool editing = grooveEditor->isVisible();
    for (int v = 0; v < numVoices; ++v)
        panels[(size_t) v]->setVisible (! editing && v == selected);
    bassPanel->setVisible (! editing && selected == numVoices);
}

void JungWindow::selectVoice (int voice)
{
    selected = std::clamp (voice, 0, numVoices);   // numVoices = the bass
    context.engine.selectedVoice.store (selected);
    for (int v = 0; v < numVoices; ++v)
        strips[(size_t) v]->setSelected (v == selected);
    bassStrip->setSelected (selected == numVoices);
    showSelectedPanel();
    updateKitRow();
    if (selected == numVoices)
        bassPanel->refresh();
    else
        panels[(size_t) selected]->refresh();
    repaint();
}

void JungWindow::setShowoffMode (int mode)
{
    auto& e = context.engine;
    const int was = e.showoffMode.exchange (mode);
    if (was == 0 && mode > 0)
        e.showoffDetector.start (showoffSnapshot());   // count "the first times" from now
    showoffButton.setButtonText (mode == 0 ? "SHOWOFF" : mode == 1 ? "SHOWOFF 1" : "SHOWOFF 2");
    showoffButton.setToggleState (mode > 0);
    if (mode != 2)
        showoffStage->hideNow();
}

ShowoffStage::Input JungWindow::showoffStageInput() const
{
    ShowoffStage::Input in;
    auto& e = context.engine;
    const Live& live = context.live;
    const int pattern = live.playingPattern;
    in.drums = pattern >= 0 && live.drumsPlaying;
    in.bass = pattern >= 0 && live.bassTonality >= 0;
    for (int v = 0; v < numVoices; ++v)
    {
        in.voiceHits[(size_t) v] = live.voiceTriggers[(size_t) v];
        in.voiceVelocity[(size_t) v] = live.voiceVelocity[(size_t) v];
    }
    in.bassHits = live.bassTriggers;
    in.bassNote = live.bassNote;
    in.bassKey = BassStrip::tonalityText (live.bassTonality);
    if (pattern >= 0)
    {
        const auto names = e.getGrooves().getPatternNames();
        const std::string name = pattern < (int) names.size() ? names[(size_t) pattern] : std::string();
        const char* role = pattern < 4 ? "Verse" : pattern < 8 ? "Chorus" : "Break";
        in.title = (in.drums ? std::string (role) + " " + std::to_string (pattern + 1) : std::string ("Bass line")) + " \xc2\xb7 " + name;
    }
    const auto& presets = factoryPresets();
    const int preset = e.currentPreset.load();
    std::string tempo = tempoText;
    if (const auto p = tempo.find ("  "); p != std::string::npos) tempo.replace (p, 2, " ");
    in.info = (preset >= 0 && preset < (int) presets.size() ? std::string (presets[(size_t) preset].name) : std::string ("Jung"))
              + (tempo.empty() ? std::string() : " \xc2\xb7 " + tempo);
    return in;
}

showoff::Snapshot JungWindow::showoffSnapshot() const
{
    showoff::Snapshot s;
    auto& e = context.engine;
    const Live& live = context.live;
    s.pattern = live.playingPattern;
    s.drums = s.pattern >= 0 && live.drumsPlaying;
    s.bassKeyPresses = live.bassKeyPresses;
    s.presetSerial = e.presetSerial.load();
    s.preset = e.currentPreset.load();
    int synth = 0;
    for (int v = 0; v < numVoices; ++v)
        if (context.real (voiceParamKey (v, id::mode)) < 0.5f)
            ++synth;
    s.synthKit = synth > numVoices / 2;
    s.polyLevel = live.densityLevel;
    s.styleLevel = live.styleLevel;
    s.pitchWheel = live.pitchWheel;
    s.bassPressureLevel = live.bassPressureLevel;
    s.modWheel = live.modWheel;
    if (context.real (id::bass::mode) < 0.5f)
        s.bassKind = 0;
    else
        s.bassKind = e.getSamples().getSampleId (SampleManager::bassSlot).find ("Upright") != std::string::npos ? 2 : 1;
    return s;
}

void JungWindow::fillPresetBox (int preset)
{
    fillPresetMenu (presetBox, 1, preset, false);
    shownPreset = preset;
}

void JungWindow::startRefreshing()
{
    waiting = {};
    heardDelay = {};   // (nothing left from before the window was closed)
    startTimerHz (30);
}

void JungWindow::timerCallback()
{
    // 1.5.1: the reading whose sound is being heard now
    constexpr double tickSeconds = (1000 / 30) * 0.001;
    showReading (Live::read (context.engine), context.engine.heardClock.secondsToWait (context.engine.getSampleRate(), tickSeconds));
}

void JungWindow::showReading (const Live& now, double waitSeconds, std::chrono::steady_clock::time_point at)
{
    context.live = heardDelay.push (now, waitSeconds, at);
    waiting.apply (context.live, now, waitSeconds, at);
    refreshAll();
}

void JungWindow::refreshNow()
{
    if (! isTimerRunning())   // driven by hand (tests, pictures, just before the timer starts): the newest reading
        context.live = Live::read (context.engine);
    refreshAll();
}

void JungWindow::refreshAll()
{
    auto& e = context.engine;
    const Live& live = context.live;
    const bool slow = ++ticks % 6 == 0;
    context.syncAll();
    if (keyboardsButton.getToggleState() != e.isSecondKeyboardOn())
        keyboardsButton.setToggleState (e.isSecondKeyboardOn());
    for (const auto& c : e.takeKeyboardCards())
        showoffOverlay->show ({ c.title, c.subtitle, showoff::Icon::bassPressure });
    const int showoff = e.showoffMode.load();
    if (showoffButton.getToggleState() != (showoff > 0))
        setShowoffMode (showoff);
    if (showoff > 0)
    {
        const double now = kit::milliseconds();
        if (const auto m = e.showoffDetector.update (showoffSnapshot()))
        {
            if (showoff == 1)
                showoffOverlay->show (*m);
            else
                showoffStage->showMessage (*m, now);
        }
        if (showoff == 2)
            showoffStage->update (showoffStageInput(), now);
    }
    if (grooveEditor->isVisible())
        grooveEditor->refresh();
    // 0.104.0: refill when the LOADED preset changed, never while the menu is open.
    if (const int preset = e.currentPreset.load(); preset != shownPreset && ! presetBox.isPopupOpen())
    {
        fillPresetBox (preset);
        ticks = 5;   // the tempo display on this tick
    }
    {
        const bool on = context.real (id::modWheelMode) > 0.5f;
        if (modWheelButton.getToggleState() != on || shownWheelOn != on)
        {
            modWheelButton.setToggleState (on);
            modWheelButton.setButtonText (on ? "On" : "Off");
            shownWheelOn = on;
            repaint();
        }
    }
    if (const int out = (int) std::lround (context.real (id::outputMode)) + 1; outputsBox.getSelectedId() != out)
        outputsBox.setSelectedId (out);
    if (const float i = live.grooveIntensity; std::abs (i - shownIntensity) > 0.005f || live.styleLevel != shownStyle
                                                  || std::abs (live.modWheel - shownWheel) > 0.004f)
    {
        shownIntensity = i;
        shownWheel = live.modWheel;
        shownStyle = live.styleLevel;
        repaint();
    }
    for (auto& s : strips)
        s->refresh();
    bassStrip->refresh();
    if (selected == numVoices)
        bassPanel->refresh();
    else
        panels[(size_t) selected]->refresh();
    sequencer->refresh (slow);
    if (slow || ticks == 1)
    {
        const auto r = e.getLoadReport();
        const auto t = e.getGrooves().getTempo();
        const int meter = live.playingMeter;
        const auto text = t.bpm > 0.0 ? std::to_string ((int) std::lround (t.bpm)) + " BPM  " + std::to_string (meter / 100) + "/"
                                            + std::to_string (meter % 100)
                                      : std::string();
        if (r != report || text != tempoText)
        {
            report = r;
            tempoText = text;
            repaint();
        }
        refreshKitBox();
        if (bassKitBox.isVisible())
            refreshBassKitBox();
        repaint (/* the selected voice's name may change */);
    }
}

void JungWindow::paint (Painter& g)
{
    auto& e = context.engine;
    skin::draw (g, getLocalBox(), grooveEditor->isVisible() ? skin::Layout::groove
                                  : selected == numVoices   ? skin::Layout::bass
                                                            : skin::Layout::drums);

    // Top bar: the NY mark (Georgia Bold, as on Mug Synth), a divider, then JUNG
    {
        kit::Font georgia;
        georgia.family = "Georgia";
        georgia.pointSize = 24.0f / 1.19f;
        georgia.style = eacp::UI::FontStyle::Bold;
        g.setColour (colours::text);
        g.setFont (georgia);
        g.drawText ("NY", Box { margin, 13, 40, 32 }, kit::Align::left, false);
    }
    g.setColour (colours::dimText.withAlpha (0.6f));
    g.fillRect (Box { margin + 42, 16, 1, 26 });
    g.setColour (colours::accent);
    g.setFont (font (30.0f, true));
    g.drawText ("JUNG", Box { margin + 52, 10, 120, 38 }, kit::Align::left, false);
    g.setColour (colours::dimText);
    g.setFont (font (13.0f));
    g.drawText ("v" JUNG_VERSION, versionArea(), kit::Align::left, false);
    if (! tempoText.empty())
    {
        const auto r = tempoArea();
        g.setColour (colours::panel);
        g.fillRoundedRect (r, 6.0f);
        const Box inner = r.reduced (10.0f, 0.0f);
        g.setColour (colours::dimText);
        g.setFont (font (10.0f));
        g.drawText ("PLAY AT", Box { inner.x, inner.y, 44, inner.h }, kit::Align::left, false);
        g.setColour (colours::accent);
        g.setFont (font (13.5f, true));
        g.drawText (tempoText, Box { inner.x + 44, inner.y, inner.w - 44, inner.h }, kit::Align::right, false);
    }
    {   // SWITCHING and Edit: joined buttons, a divider on each side (0.28.0)
        g.setColour (colours::dimText.withAlpha (0.45f));
        const auto sb = switchPreset.getBox(), eb = presetKeysEditButton.getBox();
        g.fillRect (Box { sb.x - 8, sb.y + 3, 1, sb.h - 6 });
        g.fillRect (Box { eb.getRight() + 8, sb.y + 3, 1, sb.h - 6 });
    }
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("MASTER", Box { width - margin - 110, 20, 60, 18 }, kit::Align::right, false);

    {   // Footer, right: the wheels
        g.setColour (colours::dimText);
        g.setFont (font (11.5f, true));
        g.drawText ("PITCH WHEEL", Box { pitchWheelBox.getX() - 84, height - 30, 80, 22 }, kit::Align::right, false);
        g.drawText ("MOD WHEEL", Box { modWheelButton.getX() - 74, height - 30, 70, 22 }, kit::Align::right, false);
        const auto m = intensityMeter();
        g.setColour (colours::control);
        g.fillRoundedRect (m, 3.0f);
        g.setColour (! shownWheelOn ? colours::dimText : shownStyle > 0 ? colours::orange : colours::accent);
        g.fillRect (Box { m.x, m.y + 2.0f, m.w * std::clamp (shownWheel, 0.0f, 1.0f), m.h - 4.0f });
        g.setColour (colours::text.withAlpha (0.7f));   // above 20 % every chorus cycle starts with a ride accent
        g.fillRect (Box { m.x + m.w * 0.2f - 0.5f, m.y - 2.0f, 1.0f, m.h + 4.0f });
        g.setColour (colours::accent);   // where rolls / double-time start (x2, then x4)
        for (float t : { 0.8f, 0.95f })
            g.fillRect (Box { m.x + m.w * t - 0.5f, m.y - 2.0f, 1.0f, m.h + 4.0f });
    }

    const auto libraryText = "Samples: " + (shownLibraryPath.empty() ? jung::platform::utf8 (e.getLibrary().getRoot()) : shownLibraryPath);
    const Box footer { margin + 26, height - 26, pitchWheelBox.getX() - 126 - margin, 18 };   // 1.7.1: after the guide's "?"
    if (grooveEditor->isVisible())
    {
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText (libraryText, footer, kit::Align::left);
        return;
    }

    // The selected voice's heading
    const bool isBass = selected == numVoices;
    g.setColour (isBass ? colours::bass : colours::voice (selected));
    g.fillRoundedRect (Box { margin, panelLabelY + 5.0f, 10.0f, 10.0f }, 3.0f);
    g.setFont (font (13.0f, true));
    g.drawText (isBass ? "BASS   " + bassStrip->getSoundName() + "   " + bassStrip->getTonalityText()
                       : "VOICE " + std::to_string (selected + 1) + "   " + strips[(size_t) selected]->getSoundName(),
                Box { margin + 18, panelLabelY, 400, 20 }, kit::Align::left);
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText (isBass ? "C1-B2: the bass's root and scale." : "C0-G0 play voices 1-8. Double-click a knob: default.",
                Box { margin + 330, panelLabelY, shareButton.getX() - margin - 350, 20 }, kit::Align::right);
    g.setColour (colours::accent);
    g.setFont (font (12.0f, true));
    g.drawText (isBass ? "BASS KIT" : "KIT", kitLabelArea(), kit::Align::right, false);

    // Footer: the sample library, or a song-load warning in red in its place (0.79.0)
    g.setFont (font (12.0f));
    if (! report.empty())
    {
        g.setColour (colours::warning);
        g.drawText ("Song load: " + joinedLines (report, "  |  "), footer, kit::Align::left);
    }
    else
    {
        g.setColour (colours::dimText);
        g.drawText (libraryText + "  (" + std::to_string (e.getLibrary().all().size()) + " files)", footer, kit::Align::left);
    }
}

void JungWindow::resized()
{
    place (master, width - margin - 46, 8, 44, 44);
    place (outputsBox, width - margin - 112 - 116, 16, 116, 28);
    place (editGrooveButton, outputsBox.getX() - 8 - 112, 16, 112, 28);
    place (presetKeysEditButton, editGrooveButton.getX() - 17 - 46, 16, 46, 28);
    place (switchPreset, presetKeysEditButton.getX() - 104, 16, 104, 28);
    place (presetBox, switchPreset.getX() - 17 - 180, 16, 180, 28);
    const Box all { 0, 0, width, height };
    for (auto* layer : std::initializer_list<kit::Component*> { presetKeysPanel.get(), sampleViewer.get(), showoffOverlay.get(),
                                                               importPanel.get(), tonePanel.get(), &about, &dialogs, &tips })
        if (layer != nullptr)
            layer->setBounds (all);
    if (showoffStage != nullptr)
        showoffStage->setBounds (Box { 0, topH, width, height - topH });
    showoffButton.setBounds (showoffArea());
    place (logoButton, margin, 10, versionArea().x + 44 - margin, 38);   // NY | JUNG and the version
    place (guideButton, margin, height - 28, 20, 20);   // 1.7.1: the guide's "?", bottom left (18 points on screen)
    endOnOne.setBounds (endOnOneArea());
    keyboardsButton.setBounds (keyboardsArea());
    place (modWheelButton, intensityMeter().x - 50, height - 30, 42, 22);
    place (pitchWheelBox, modWheelButton.getX() - 78 - 98, height - 30, 90, 22);
    place (deleteKitButton, width - margin - 70, panelLabelY, 70, 20);
    place (saveKitButton, deleteKitButton.getX() - 86, panelLabelY, 80, 20);
    place (kitBox, saveKitButton.getX() - 246, panelLabelY, 240, 20);
    deleteBassKitButton.setBounds (deleteKitButton.getBox());
    saveBassKitButton.setBounds (saveKitButton.getBox());
    bassKitBox.setBounds (kitBox.getBox());
    place (importButton, kitBox.getX() - 74 - 8 - 120, panelLabelY, 120, 20);
    place (shareButton, (selected == numVoices ? importButton.getX() : kitBox.getX() - 74) - 8 - 70, panelLabelY, 70, 20);
    if (grooveEditor != nullptr)
        place (*grooveEditor, margin, panelLabelY, width - 2 * margin, sequencerY + SequencerPanel::panelHeight - panelLabelY);
    const float stripGap = 8;
    const float stripW = std::floor ((width - 2 * margin - 8 * stripGap) / (float) (numVoices + 1));
    for (int v = 0; v < numVoices; ++v)
        if (strips[(size_t) v] != nullptr)
            place (*strips[(size_t) v], margin + (float) v * (stripW + stripGap), stripsY, stripW, VoiceStrip::stripHeight);
    if (bassStrip != nullptr)
        place (*bassStrip, width - margin - stripW, stripsY, stripW, VoiceStrip::stripHeight);
    for (auto& p : panels)
        if (p != nullptr)
            place (*p, margin, panelY, width - 2 * margin, VoicePanel::panelHeight);
    if (bassPanel != nullptr)
        place (*bassPanel, margin, panelY, width - 2 * margin, BassPanel::panelHeight);
    if (sequencer != nullptr)
        place (*sequencer, margin, sequencerY, width - 2 * margin, SequencerPanel::panelHeight);
}
} // namespace jung::window
