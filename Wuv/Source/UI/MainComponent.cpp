#include "MainComponent.h"
#include "Core/Platform.h"
#include "Core/DevPaths.h"
#include <iostream>
#include "Core/PitchTime.h"
#include "Core/Restoration.h"
#include "Core/Text.h"
#include "Dialogs.h"
#include "EffectDialog.h"
#include "ChainDialog.h"
#include "MarkerListDialog.h"
#include "BatchWindow.h"
#include "Core/AudioUnits.h"
#include "Core/FileIO.h"
#include "Core/Loudness.h"
#include "Core/Analysis.h"
#include "Core/Generate.h"
#include "Core/Ranges.h"
#include "SaveFolder.h"
#include "Kit/FileDialogs.h"
#include "Core/Progress.h"
#include "Core/Breaths.h"
#include "Core/EdgeClicks.h"
#include <chrono>
#include <cmath>
#include <sstream>
#include <thread>
#include <cstdlib>

namespace wuv
{
namespace fs = std::filesystem;

Buffer MainComponent::clipboard;

// WUV_TIMING=1: how long Apply's parts take, on stderr (1.0.5, finding a freeze)
static void timing (const std::string& what)
{
    static const bool on = std::getenv ("WUV_TIMING") != nullptr;
    if (! on) return;
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    std::cerr << "[timing " << duration_cast<milliseconds> (steady_clock::now() - t0).count() << " ms] " << what << std::endl;
}
double MainComponent::clipboardRate = 0.0;

namespace
{
constexpr float statusHeight = 26, tabsHeight = 40, transportHeight = 62, metersWidth = 280;   // (2026-12-17, the owner: wider, for the L / R spectra and the Solo keys beside the meters)
std::string channelsName (int n) { return n == 1 ? "Mono" : n == 2 ? "Stereo" : std::to_string (n) + " channels"; }
std::string fixed (double v, int decimals) { return text::fixed (v, decimals); }
// "48 kHz", "44.1 kHz"
std::string kiloHertz (double rate) { return fixed (rate / 1000.0, std::fmod (rate, 1000.0) == 0 ? 0 : 1); }
// The extensions Wuv opens (from FileIO's "*.wav;*.aif;...")
std::vector<std::string> readableExtensions()
{
    std::vector<std::string> out;
    for (auto part : text::split (readableWildcard(), ';'))
        if (text::startsWith (part, "*.")) out.push_back (part.substr (2));
    return out;
}
fs::path musicFolder() { return platform::musicFolder(); }
bool fileExists (const fs::path& f)
{
    std::error_code ec;
    return ! f.empty() && fs::is_regular_file (f, ec);
}
} // namespace

MainComponent::MainComponent (ui::Commands& cm, Settings& s)
    : commands (cm), settings (s), toolbar (cm), transport (cm, state), meters (player), transportPanel (cm, state),
      userPresets (s.getFile().parent_path() / "Presets.xml")
{
    loadSettings();
    meters.onOutputDevice = [this] { dialogs::showOutputDevice (output); };
    meters.eqShapesNow = [this] { auto* v = activeView(); return v != nullptr ? v->eqShapes : std::shared_ptr<const EqShapes>(); };
    // Audio Units: while one loads, its identifier sits in this file; if Wuv crashed there last time, the plug-in
    // goes into the user's skip table now, so it can't happen twice
    setAudioUnitCrashGuardFile (settings.getFile().parent_path() / "loading-audio-unit.txt");
    if (const auto crashed = takeCrashedAudioUnit(); ! crashed.empty())
        ui::callAsync ([crashed]
        {
            dialogs::showMessage ("Audio Unit skipped from now on", crashed + " crashed Wuv while loading last time, so Wuv added it to "
                                  "your skip table:\n" + userSkipListFile().string() + "\nDelete that line to try it again.");
        });
    state.changed = [this] { transport.refresh(); transportPanel.refresh(); repaint(); };
    toolbar.curveOf = [this] (bool in) { return in ? state.fadeInCurve : state.fadeOutCurve; };
    toolbar.showCurveMenu = [this] (bool in, ui::Component& anchor) { fadeCurvePopup (in).showUnder (anchor); };
    toolbar.listChains = [this] { return allChains(); };
    toolbar.onChainChosen = [this] (const std::string& name) { settings.setValue ("toolbarChain", name); saveSettings(); };
    // 1.0.7 (the owner): Save presets - a new tab starts with the last choice (a preset, or the user's own settings)
    state.initialSaveChoice = [this] (SaveOptions& o, const AudioDocument& d)
    {
        const AudioTraits a { d.sampleRate(), d.bitsPerSample, d.floatingPoint };
        const auto name = settings.getValue ("savePreset", defaultSavePreset);
        if (name == "Custom" && applyCustomSaveText (settings.getValue ("saveCustom"), o, a)) return;
        const auto* p = savePresetNamed (name);
        applySavePreset (p != nullptr ? *p : *savePresetNamed (defaultSavePreset), o, a);
    };
    state.saveChoiceChosen = [this] (const SaveOptions& o, const AudioDocument& d)
    {
        const AudioTraits a { d.sampleRate(), d.bitsPerSample, d.floatingPoint };
        const auto name = matchingSavePreset (o, a);
        settings.setValue ("savePreset", name.empty() ? std::string ("Custom") : name);
        if (name.empty()) settings.setValue ("saveCustom", customSaveText (o, a));
        saveSettings();
    };
    toolbar.onEditChain = [this] (const std::string& name) { openChain (name); };
    // (1.0.13, the owner) Breath Reduction's button: shown for chains with that step; off unless turned on (remembered)
    toolbar.chainHasBreath = [this] (const std::string& name)
    {
        for (const auto& p : allChains())
            if (p.name == name)
                return std::any_of (p.steps.begin(), p.steps.end(), [] (const ChainStepSpec& s) { return s.effect == breathEffectName && s.on; });
        return false;
    };
    toolbar.onBreathToggled = [this] (bool on) { settings.setValue ("breathReduction", on); saveSettings(); };
    toolbar.setBreathOn (settings.getBoolValue ("breathReduction", false));
    if (settings.containsKey ("toolbarChain"))   // a ready chain renamed since (0.15.0, 0.24.0): today's name
        settings.setValue ("toolbarChain", currentPresetName (settings.getValue ("toolbarChain")));
    // 0.20.0 (the owner): the (room-matched) podcast chain until the user chooses another
    toolbar.setChainSelection (settings.getValue ("toolbarChain", "Podcast (peaks -3)"));
    addAndMakeVisible (tabs);
    addAndMakeVisible (toolbar);
    transport.onSave = [this] { saveFromBar(); };
    addAndMakeVisible (transport);
    addAndMakeVisible (meters);
    addAndMakeVisible (transportPanel);
    transportPanel.onAbout = [this] { showAbout(); };   // the NY | WUV mark (1.0.20)
    addAndMakeVisible (toolbar.fileButtons());           // Open ... Crop, in the top bar (1.0.21)
    addChildComponent (emptyRecord);
    emptyRecord.setTooltip ("Record (Cmd-R): opens the Record window");
    emptyRecord.onClick = [this] { commands.invoke (cmd::recordNew); };
    addChildComponent (notes);
    addChildComponent (about);
    addChildComponent (progressCard);
    tabs.onSelect = [this] (int i) { selectTab (i); };
    tabs.onClose = [this] (int i) { closeTab (i); };
    tabs.onAdd = [this] { open(); };
    setWantsKeyboardFocus (true);
    startTimerHz (20);
    // takes left from last time (Wuv quit unexpectedly before they were saved or closed): to the Trash (0.18.0)
    if (const int n = trashLeftoverRecordings (settings); n > 0)
        postNote ("Recordings", std::to_string (n) + (n == 1 ? " unsaved recording" : " unsaved recordings")
                                + " from last time moved to the Trash (Finder > Trash to get one back).");
    refreshTabs();
}

MainComponent::~MainComponent()
{
    saveSettings();
    player.setDocument (nullptr);
    views.clear();
}

void MainComponent::loadSettings()
{
    state.snapToZero = settings.getBoolValue ("snapToZero", true);
    state.unit = settings.getIntValue ("timeUnit", 0) == 1 ? TimeUnit::samples : TimeUnit::time;
    state.fadeInCurve = (FadeCurve) std::clamp (settings.getIntValue ("fadeInCurve", (int) FadeCurve::sCurve), 0, 3);
    state.fadeOutCurve = (FadeCurve) std::clamp (settings.getIntValue ("fadeOutCurve", (int) FadeCurve::sCurve), 0, 3);
    state.view = (ViewMode) std::clamp (settings.getIntValue ("viewMode", 0), 0, 2);
    state.spectrogram.fftOrder = std::clamp (settings.getIntValue ("spectrogramFft", 11), 10, 13);
    state.spectrogram.floorDb = (float) std::clamp (settings.getDoubleValue ("spectrogramFloor", -100.0), -140.0, -60.0);
    state.spectrogram.logFrequency = settings.getBoolValue ("spectrogramLog", true);
    player.setLooping (settings.getBoolValue ("loop", false));
    recent.clear();
    std::istringstream lines (settings.getValue ("recentFiles"));   // one path per line, newest first
    for (std::string line; std::getline (lines, line);)
        if (! text::trim (line).empty() && recent.size() < 12) recent.emplace_back (text::trim (line));
}

void MainComponent::saveSettings()
{
    settings.setValue ("snapToZero", state.snapToZero);
    settings.setValue ("viewMode", (int) state.view);
    settings.setValue ("spectrogramFft", state.spectrogram.fftOrder);
    settings.setValue ("spectrogramFloor", (double) state.spectrogram.floorDb);
    settings.setValue ("spectrogramLog", state.spectrogram.logFrequency);
    settings.setValue ("timeUnit", state.unit == TimeUnit::samples ? 1 : 0);
    settings.setValue ("fadeInCurve", (int) state.fadeInCurve);
    settings.setValue ("fadeOutCurve", (int) state.fadeOutCurve);
    settings.setValue ("loop", player.isLooping());
    std::vector<std::string> lines;
    for (const auto& f : recent) lines.push_back (f.string());
    settings.setValue ("recentFiles", text::join (lines, "\n"));
}

void MainComponent::addRecent (const fs::path& f)
{
    recent.erase (std::remove (recent.begin(), recent.end(), f), recent.end());
    recent.insert (recent.begin(), f);
    if (recent.size() > 12) recent.resize (12);
}

// ------------------------------------------------------------------------------------------------ layout & painting
void MainComponent::resized()
{
    about.setBounds (getLocalBox());
    progressCard.setBounds (getLocalBox());
    auto r = getLocalBox();
    transportPanel.setBounds (r.removeFromTop (TransportPanel::preferredHeight));   // the top bar (1.0.20)
    toolbar.fileButtons().setBounds (TransportPanel::fileButtonsX, 0, toolbar.fileButtonsWidth(), TransportPanel::preferredHeight);
    tabs.setBounds (r.removeFromTop (tabsHeight));
    toolbar.setBounds (r.removeFromTop (toolbar.heightFor (getWidth())));   // two rows on a narrow window (0.20.0)
    r.removeFromBottom (statusHeight);
    transport.setBounds (r.removeFromBottom (transportHeight));
    // the right-hand column: levels and spectrum, notes (0.17.0; the transport moved to the top bar in 1.0.20)
    auto side = r.removeFromRight (metersWidth);
    const float metersH = std::clamp (side.getHeight() - 150.f, (float) Meters::minimumHeight, (float) Meters::preferredHeight);
    notes.setVisible (side.getHeight() - metersH >= 100);   // a very short window: no notes (they still collect)
    meters.setBounds (notes.isVisible() ? side.removeFromTop (metersH) : side);
    notes.setBounds (side);
    for (auto& v : views) v->setBounds (r);
    // twice the transport's Record button, centred under the title
    const auto rb = TransportPanel::recordButtonSize();
    const float w = std::max (60.f, rb.getWidth() * 2), h = std::max (28.f, rb.getHeight());
    auto below = dropBox().withTrimmedTop (70);
    emptyRecord.setBounds (below.withSizeKeepingCentre (w, h));
    emptyRecord.setVisible (views.empty());
}

// 1.0.21 (the owner): narrow enough for small screens, never so narrow that the toolbar or the top bar would need a
// second row: the wider of the two at their narrowest, and at least 960 (the bottom bar's fields)
float MainComponent::minimumWidth() const
{
    const float topBar = TransportPanel::fileButtonsX + toolbar.fileButtonsWidth() + 24 + TransportPanel::transportWidth() + layout::rightMargin;
    // (2026-12-17, the owner: "disable resizing to anything smaller than 2400 px" - Retina pixels: 1200 points; every bar
    // keeps all its fields in one row there)
    return std::ceil (std::max ({ 1200.0f, toolbar.minimumWidth(), topBar }));
}

ui::Box MainComponent::dropBox() const
{
    return getLocalBox().withTrimmedTop (TransportPanel::preferredHeight + tabsHeight + toolbar.heightFor (getWidth())).withTrimmedBottom (statusHeight + transportHeight)
                        .withTrimmedRight (metersWidth).withSizeKeepingCentre (460, 150);
}

void MainComponent::paint (ui::Painter& g)
{
    g.fillAll (colours::window);
    auto bar = getLocalBox().removeFromBottom (statusHeight);
    g.setColour (colours::chrome);
    g.fillRect (bar);
    bar = bar.withTrimmedLeft (14).withTrimmedRight (layout::rightMargin);
    g.setFont (uiFont (11.5f));
    g.setColour (colours::muted);
    std::string right;
    if (auto* v = activeView())
    {
        auto& d = v->document();
        std::string left = kiloHertz (d.sampleRate()) + " kHz"
                         + "     " + (d.floatingPoint ? std::string ("32-bit float") : std::to_string (d.bitsPerSample) + "-bit")
                         + "     " + channelsName (d.numChannels())
                         + "     " + formatTime (d.numSamples(), d.sampleRate())
                         + "     " + d.formatName;
        std::error_code ec;
        if (fileExists (d.file)) left += "     " + formatBytes ((std::int64_t) fs::file_size (d.file, ec));
        g.drawText (left, bar, ui::Align::left);
        if (const auto ranges = d.selectedRanges(); ranges.size() > 1)
        {
            int64 total = 0;
            for (const auto& r : ranges) total += r.length();
            right += std::to_string ((int) ranges.size()) + " ranges selected (" + formatTime (total, d.sampleRate()) + " in all)     ";
        }
        right += "Zoom 1 : " + (v->samplesPerPixel() >= 1.0 ? std::to_string (std::llround (v->samplesPerPixel()))
                                                            : "1/" + std::to_string (std::llround (1.0 / v->samplesPerPixel())));
        if (d.canUndo()) right += "     Undo: " + d.undoName() + " (" + std::to_string (d.undoDepth()) + (d.undoDepth() == 1 ? " step)" : " steps)");
    }
    if (! hideOutputName) right += "     Output: " + output.currentName();
    if (! status.empty() && ui::milliseconds() < statusUntil)
    {
        g.setColour (colours::amber);
        right = status;
    }
    g.drawText (right, bar, ui::Align::right);

    if (views.empty())
    {
        auto area = getLocalBox().withTrimmedTop (TransportPanel::preferredHeight + tabsHeight + toolbar.heightFor (getWidth())).withTrimmedBottom (statusHeight + transportHeight)
                        .withTrimmedRight (metersWidth);
        g.setColour (colours::lane);
        g.fillRect (area);
        auto box = dropBox();
        g.setColour (colours::border);
        g.drawRoundedRect (box, 12.0f, 1.0f);
        g.setColour (colours::text);
        g.setFont (uiFont (18.0f, true));
        g.drawText ("Drop audio files here", box.removeFromTop (70).withTrimmedTop (24), ui::Align::centred);
        // (below it: the Record button, emptyRecord)
    }
}

void MainComponent::showStatus (const std::string& m)
{
    status = m;
    statusUntil = ui::milliseconds() + 4000;
    repaint();
}

void MainComponent::timerCallback()
{
    if (emptyRecord.isVisible() != views.empty()) resized();   // the empty screen's Record button comes and goes
    transport.refresh();
    transportPanel.refresh();
    if (++toolbarTick % 4 == 0)
    {
        toolbar.refresh();
        repaint();
    }
    std::string t = windowTitle();
    if (auto* v = activeView())   // also notice edits that keep the title (the tabs, menus and toolbar follow them)
        t += "|" + std::to_string (v->document().undoDepth()) + "|" + std::to_string ((int) v->document().canRedo()) + "|"
           + std::to_string (v->document().changeCount());
    if (t != lastTitle)
    {
        lastTitle = t;
        refreshTabs();
        if (onTitleChanged) onTitleChanged();
    }
    // the menus list what can change (Open Recent, Undo's name, the tabs, Repeat ...): rebuilt when that changes
    std::string m = t + "|" + std::to_string (recent.size()) + (recent.empty() ? std::string() : recent.front().string())
                  + "|" + (lastEffect != nullptr ? lastEffect->displayName() : std::string()) + "|" + toolbar.chainSelection()
                  + "|" + std::to_string (views.size()) + "|" + std::to_string (active) + "|" + std::to_string ((int) state.view)
                  + std::to_string ((int) state.unit) + std::to_string ((int) state.snapToZero) + std::to_string ((int) player.isLooping())
                  + std::to_string ((int) state.fadeInCurve) + std::to_string ((int) state.fadeOutCurve)
                  + std::to_string (state.spectrogram.fftOrder) + std::to_string ((int) state.spectrogram.floorDb)
                  + std::to_string ((int) state.spectrogram.logFrequency) + std::to_string (audioUnitCatalog().usable.size());
    if (m != lastMenus)
    {
        lastMenus = m;
        if (onMenusChanged) onMenusChanged();
    }
}

std::string MainComponent::windowTitle() const
{
    if (auto* v = activeView())
    {
        auto& d = v->document();
        return "Wuv \xe2\x80\x94 " + d.title() + (d.isDirty() ? " (edited)" : "");
    }
    return "Wuv";
}

void MainComponent::refreshTabs()
{
    std::vector<DocTabs::Tab> list;
    for (auto& v : views)
    {
        auto& d = v->document();
        list.push_back ({ d.title(), d.file.empty() ? std::string ("Not saved yet") : d.file.string(), d.isDirty() });
    }
    tabs.setTabs (std::move (list), active);
    toolbar.refresh();
    repaint();
}

void MainComponent::selectTab (int i)
{
    if (i < 0 || i >= (int) views.size()) return;
    if (player.document() != &views[(size_t) i]->document())
    {
        player.stop();
        player.setDocument (&views[(size_t) i]->document());
    }
    active = i;
    for (size_t k = 0; k < views.size(); ++k) views[k]->setVisible ((int) k == i);
    transport.setDocView (views[(size_t) i].get());
    transportPanel.setDocView (views[(size_t) i].get());
    refreshTabs();
    if (onTitleChanged) onTitleChanged();
}

bool MainComponent::keyPressed (const ui::Key& k)
{
    if (working) return true;
    if (about.isVisible()) { about.keyPressed (k); return true; }   // the About card takes the keys while it's up
    return commands.keyPressed (k);
}

// ------------------------------------------------------------------------------------------------ files
void MainComponent::openDocument (std::unique_ptr<AudioDocument> d)
{
    auto v = std::make_unique<DocView> (std::move (d), state);
    addChildComponent (*v);
    v->toBack();
    views.push_back (std::move (v));
    resized();
    selectTab ((int) views.size() - 1);
}

void MainComponent::openFiles (const std::vector<fs::path>& files)
{
    std::vector<std::string> failed;
    for (const auto& f : files)
    {
        // already open: show it
        bool found = false;
        for (size_t i = 0; i < views.size(); ++i)
            if (views[i]->document().file == f) { selectTab ((int) i); found = true; break; }
        if (found) continue;
        auto loaded = loadAudioFile (f);
        if (! loaded.ok())
        {
            failed.push_back (f.filename().string() + ": " + loaded.error);
            continue;
        }
        auto d = std::make_unique<AudioDocument> (std::move (loaded.audio), loaded.sampleRate);
        d->file = f;
        d->formatName = loaded.formatName;
        d->bitsPerSample = loaded.bitsPerSample;
        d->floatingPoint = loaded.floatingPoint;
        d->loadMarkers (loaded.markers);
        // (1.0.17, the owner) the click of starting / stopping the recording, at either end: cut before it's shown -
        // one undo step, so Undo brings it back
        const auto trim = trimEdgeClicks (*d);
        const double rate = d->sampleRate();
        if (! isTemporaryRecording (f, settings)) addRecent (f);   // (a take may be gone soon)
        settings.setValue ("lastFolder", f.parent_path().string());
        openDocument (std::move (d));
        if (trim.any()) postNote ("Start / stop clicks - " + f.filename().string(), trim.text (rate));
    }
    saveSettings();
    if (! failed.empty())
        dialogs::showMessage ("Couldn't open", text::join (failed, "\n"));
}

fs::path MainComponent::startFolder() const
{
    const fs::path last = settings.getValue ("lastFolder");
    std::error_code ec;
    return ! last.empty() && fs::is_directory (last, ec) ? last : musicFolder();
}

void MainComponent::open()
{
    ui::OpenSpec spec;
    spec.title = "Open audio files";
    spec.startIn = startFolder();
    spec.extensions = readableExtensions();
    spec.multiple = true;
    ui::chooseToOpen (spec, [this, alive = watch.handle()] (std::vector<fs::path> chosen)
    {
        if (auto t = alive.lock(); t && *t) openFiles (chosen);
    });
}

void MainComponent::revert()
{
    auto* v = activeView();
    if (v == nullptr || ! fileExists (v->document().file)) return;
    const int index = active;
    dialogs::askThree ("Revert to the saved file?", "All changes to " + v->document().title() + " since it was saved are lost (this can't be undone).",
                       "Revert", "Keep", [this, index] (int r)
    {
        if (r != 1 || index < 0 || index >= (int) views.size()) return;
        const auto file = views[(size_t) index]->document().file;
        auto loaded = loadAudioFile (file);
        if (! loaded.ok()) { dialogs::showMessage ("Couldn't revert", loaded.error); return; }
        auto d = std::make_unique<AudioDocument> (std::move (loaded.audio), loaded.sampleRate);
        d->file = file; d->formatName = loaded.formatName; d->bitsPerSample = loaded.bitsPerSample; d->floatingPoint = loaded.floatingPoint;
        d->loadMarkers (loaded.markers);
        player.stop();
        player.setDocument (nullptr);
        auto v2 = std::make_unique<DocView> (std::move (d), state);
        addChildComponent (*v2);
        v2->toBack();
        views[(size_t) index] = std::move (v2);
        resized();
        selectTab (index);
    });
}

bool MainComponent::isTemporary (const AudioDocument& d) const { return isTemporaryRecording (d.file, settings); }

void MainComponent::ensureSaveFolder (std::function<void (bool)> then)
{
    if (! chosenSaveFolder (settings).empty()) { then (true); return; }
    ui::OpenSpec spec;
    spec.title = "Choose the folder Wuv saves your files in (asked once)";
    spec.startIn = musicFolder();
    spec.folders = true;
    ui::chooseToOpen (spec, [this, then, alive = watch.handle()] (std::vector<fs::path> chosen)
    {
        if (auto t = alive.lock(); ! t || ! *t) return;
        std::error_code ec;
        if (chosen.empty() || ! fs::is_directory (chosen.front(), ec)) { then (false); return; }
        const auto f = chosen.front();
        settings.setValue ("saveFolder", f.string());
        settings.setValue ("lastFolder", f.string());
        saveSettings();
        postNote ("Save folder", "Wuv saves new files and recordings in " + f.string() + " (the Record window's Change... picks another).");
        then (true);
    });
}

void MainComponent::save (DocView& v, bool saveAs, std::function<void (bool)> done)
{
    DocView* vp = &v;
    if (! saveAs && isTemporary (v.document()))   // a take: its own window asks for the name and shows the folder (0.26.0)
    {
        SaveOptions o;
        o.kind = FileKind::wav;
        o.bitsPerSample = v.document().floatingPoint ? 32 : std::clamp (v.document().bitsPerSample, 16, 32);
        saveTake (v, o, done);
        return;
    }
    ensureSaveFolder ([this, vp, saveAs, done] (bool ok)
    {
        const bool still = std::any_of (views.begin(), views.end(), [vp] (const auto& x) { return x.get() == vp; });
        if (! ok || ! still) { if (done) done (false); return; }
        saveNow (*vp, saveAs, done);
    });
}

void MainComponent::saveNow (DocView& v, bool saveAs, std::function<void (bool)> done)
{
    auto& d = v.document();
    if (! saveAs && isTemporary (d))   // a take: named, into a folder (the bar's Save can pick another format)
    {
        SaveOptions o;
        o.kind = FileKind::wav;
        o.bitsPerSample = d.floatingPoint ? 32 : std::clamp (d.bitsPerSample, 16, 32);
        saveTake (v, o, done);
        return;
    }
    const bool lossy = d.formatName == "MP3" || d.formatName == "AAC";
    const bool canSaveInPlace = ! d.file.empty() && ! lossy && (d.formatName == "WAV" || d.formatName == "AIFF" || d.formatName == "FLAC");
    if (! saveAs && canSaveInPlace)
    {
        SaveOptions o;
        o.kind = kindForName (d.formatName);
        o.bitsPerSample = d.floatingPoint ? 32 : d.bitsPerSample;
        if (o.kind == FileKind::flac) o.bitsPerSample = std::min (24, o.bitsPerSample);
        if (o.kind == FileKind::aiff && d.floatingPoint) o.bitsPerSample = 24;
        writeFile (v, d.file, o, done);
        return;
    }
    SaveOptions defaults;
    defaults.kind = d.file.empty() ? FileKind::wav : kindForName (d.formatName);
    defaults.bitsPerSample = d.floatingPoint ? 32 : std::max (16, d.bitsPerSample);
    if (lossy) defaults.bitsPerSample = 24;
    DocView* vp = &v;
    dialogs::askSaveOptions (defaults, d.sampleRate(), d.numChannels(), [this, vp, done] (SaveOptions o)
    {
        chooseFileAndWrite (*vp, o, done);
    });
}

// 0.26.0 (the owner): saving a new recording asks for its file name and shows the folder it goes into (Change... picks
// another, which becomes the save folder). Until a save folder is chosen, it offers ~/Music. Never overwrites: a name
// already there gets " 2".
void MainComponent::saveTake (DocView& v, const SaveOptions& o, std::function<void (bool)> done)
{
    DocView* vp = &v;
    const auto ext = extensionFor (o.kind);
    const auto folder = ! chosenSaveFolder (settings).empty() ? chosenSaveFolder (settings) : musicFolder();
    auto finish = [this, vp, o, ext, done] (std::string name, fs::path to)
    {
        const bool still = std::any_of (views.begin(), views.end(), [vp] (const auto& x) { return x.get() == vp; });
        if (! still) { if (done) done (false); return; }
        std::error_code ec;
        if (! fs::is_directory (to, ec) && ! fs::create_directories (to, ec)) { showStatus ("Can't use the folder " + to.string()); if (done) done (false); return; }
        if (chosenSaveFolder (settings) != to)
        {
            settings.setValue ("saveFolder", to.string());
            settings.setValue ("lastFolder", to.string());
            saveSettings();
            postNote ("Save folder", "Wuv saves new files and recordings in " + to.string() + " from now on.");
        }
        const auto file = uniqueFileIn (to, name, ext);
        if (file.stem().string() != name)
            postNote ("Saved under another name", name + ext + " was already there: the recording is " + file.filename().string() + ".");
        writeFile (*vp, file, o, done);
    };
    if (! snapshotTakeName.empty())   // (--snapshot: no window; and only ever inside the build folder)
    {
        const auto inside = fs::weakly_canonical (folder).string(), dev = fs::weakly_canonical (devOutputFolder()).string();
        if (! text::startsWith (inside, dev)) { std::cout << "refused: a snapshot saving to " << folder.string() << std::endl; if (done) done (false); return; }
        finish (snapshotTakeName, folder);
        return;
    }
    dialogs::askRecordingName (v.document().file.stem().string(), ext, folder, finish);
}

void MainComponent::chooseFileAndWrite (DocView& v, const SaveOptions& o, std::function<void (bool)> done)
{
    DocView* vp = &v;
    auto& d2 = vp->document();
    const auto folder = ! chosenSaveFolder (settings).empty() ? chosenSaveFolder (settings) : startFolder();
    auto name = d2.file.empty() ? fs::path (d2.title()) : d2.file.filename();   // (a take: not into Wuv's own folder)
    name.replace_extension (extensionFor (o.kind));
    if (o.sampleRate > 0 && std::abs (o.sampleRate - d2.sampleRate()) >= 0.5)   // a resampled copy: its own name
        name = name.stem().string() + " " + kiloHertz (o.sampleRate) + "k" + extensionFor (o.kind);
    const fs::path in = d2.file.empty() || isTemporary (d2) ? folder : d2.file.parent_path();
    ui::SaveSpec spec;
    spec.title = "Save " + nameFor (o.kind) + " file";
    spec.startIn = in;
    spec.suggestedName = name.string();
    spec.extensions = { extensionFor (o.kind).substr (1) };
    ui::chooseToSave (spec, [this, vp, o, done, alive = watch.handle()] (std::vector<fs::path> chosen)
    {
        if (auto t = alive.lock(); ! t || ! *t) return;
        if (chosen.empty() || ! std::any_of (views.begin(), views.end(), [vp] (const auto& x) { return x.get() == vp; }))
        {
            if (done) done (false);
            return;
        }
        auto f = chosen.front();
        if (text::lower (f.extension().string()) != extensionFor (o.kind)) f.replace_extension (extensionFor (o.kind));
        writeFile (*vp, f, o, done);
    });
}

void MainComponent::saveFromBar (const fs::path& to)
{
    auto* v = activeView();
    if (v == nullptr) return;
    if (! to.empty()) { writeFile (*v, to, v->saveChoice(), nullptr); return; }
    if (isTemporary (v->document())) { saveTake (*v, v->saveChoice(), nullptr); return; }   // (0.26.0) its name and folder first
    ensureSaveFolder ([this, v] (bool ok)
    {
        if (! ok || activeView() != v) return;
        auto& d = v->document();
        const auto o = v->saveChoice();
        const bool sameRate = o.sampleRate <= 0 || std::abs (o.sampleRate - d.sampleRate()) < 0.5;
        const bool inPlace = sameRate && fileExists (d.file) && o.kind == kindForName (d.formatName)
                             && (o.kind == FileKind::wav || o.kind == FileKind::aiff || o.kind == FileKind::flac);
        if (inPlace) writeFile (*v, d.file, o, nullptr);
        else chooseFileAndWrite (*v, o, nullptr);
    });
}

bool MainComponent::setSaveChoice (const std::string& textIn)
{
    auto* v = activeView();
    if (v == nullptr) return false;
    std::vector<std::string> parts;
    for (auto p : text::split (textIn, ',')) parts.push_back (text::trim (p));
    if (parts.empty()) return false;
    auto& o = v->saveChoice();
    const auto k = text::lower (parts[0]);
    o.kind = k == "mp3" ? FileKind::mp3 : k == "aac" ? FileKind::aac : k == "flac" ? FileKind::flac : text::startsWith (k, "aif") ? FileKind::aiff : FileKind::wav;
    auto number = [] (const std::string& s) { std::istringstream in (s); in.imbue (std::locale::classic()); double v = 0; in >> v; return v; };
    if (parts.size() > 1) o.sampleRate = number (parts[1]);
    if (parts.size() > 2)
    {
        const auto x = parts[2];
        if (o.kind == FileKind::mp3) { o.mp3Vbr = text::lower (x) == "vbr"; if (! o.mp3Vbr) o.mp3Bitrate = (int) number (x); }
        else if (o.kind == FileKind::aac) o.aacBitrate = (int) number (x);
        else o.bitsPerSample = (int) number (x);
    }
    transport.showSaveChoice();
    return true;
}

void MainComponent::writeFile (DocView& v, const fs::path& f, const SaveOptions& o, std::function<void (bool)> done)
{
    auto& d = v.document();
    auto withMarkers = o;
    withMarkers.markers = d.markers();
    const auto error = saveAudioFile (d.audio(), d.sampleRate(), f, withMarkers);
    if (! error.empty())
    {
        dialogs::showMessage ("Couldn't save " + f.filename().string(), error);
        if (done) done (false);
        return;
    }
    if (o.sampleRate > 0 && std::abs (o.sampleRate - d.sampleRate()) >= 0.5)
    {   // another rate: a resampled copy; this tab keeps its own audio, file and unsaved state
        addRecent (f);
        settings.setValue ("lastFolder", f.parent_path().string());
        saveSettings();
        showStatus ("Saved a copy at " + kiloHertz (o.sampleRate) + " kHz: " + f.filename().string() + " (this tab still holds the "
                    + kiloHertz (d.sampleRate()) + " kHz audio)");
        if (done) done (true);
        return;
    }
    if (isTemporary (d) && d.file != f)   // a take now saved for good: gone from Wuv's own folder (0.18.0)
    {
        std::error_code ec;
        fs::remove (d.file, ec);
    }
    d.file = f;
    d.formatName = nameFor (o.kind);
    const bool lossy = o.kind == FileKind::mp3 || o.kind == FileKind::aac;
    d.floatingPoint = lossy || (o.kind == FileKind::wav && o.bitsPerSample == 32);
    d.bitsPerSample = lossy ? 32 : o.bitsPerSample;
    d.markSaved();
    addRecent (f);
    settings.setValue ("lastFolder", f.parent_path().string());
    saveSettings();
    std::string note;
    const bool hasRegions = std::any_of (d.markers().begin(), d.markers().end(), [] (const Marker& m) { return m.isRegion(); });
    if (! d.markers().empty() && ! keepsMarkers (o.kind)) note = " - " + nameFor (o.kind) + " files can't hold markers: they weren't saved in it";
    else if (hasRegions && ! keepsRegions (o.kind)) note = " - AIFF keeps markers, not regions: each region was saved as a marker at its start";
    showStatus ("Saved " + f.filename().string() + note);
    {   // the bar now shows what was saved
        auto& c = v.saveChoice();
        const auto keepMp3 = c.mp3Vbr;
        c = o;
        c.markers = {};
        c.sampleRate = d.sampleRate();
        if (o.kind != FileKind::mp3) c.mp3Vbr = keepMp3;
        if (&v == activeView()) transport.showSaveChoice();
    }
    refreshTabs();
    if (done) done (true);
}

void MainComponent::discardActiveTab()
{
    const int index = active;
    if (index < 0 || index >= (int) views.size()) return;
    removeTab (index);
}

void MainComponent::removeTab (int index)
{
    auto* d = &views[(size_t) index]->document();
    if (player.document() == d) { player.stop(); player.setDocument (nullptr); }
    if (isTemporary (*d)) { std::error_code ec; fs::remove (d->file, ec); }   // a take never saved: deleted (0.18.0, the owner)
    views.erase (views.begin() + index);
    if (views.empty()) { active = -1; transport.setDocView (nullptr); transportPanel.setDocView (nullptr); refreshTabs(); if (onTitleChanged) onTitleChanged(); }
    else selectTab (std::min (index, (int) views.size() - 1));
}

void MainComponent::closeTab (int index, std::function<void (bool)> done)
{
    if (index < 0 || index >= (int) views.size()) { if (done) done (true); return; }
    auto finish = [this, index, done]
    {
        removeTab (index);
        if (done) done (true);
    };
    auto& d = views[(size_t) index]->document();
    const bool take = isTemporary (d);
    if (! d.isDirty() && ! take) { finish(); return; }
    selectTab (index);
    dialogs::askThree (take ? "Save the recording " + d.title() + "?" : "Save changes to " + d.title() + "?",
                       take ? "If you don't save it, the recording is deleted." : "If you don't save, your changes are lost.", "Save", "Don't Save",
                       [this, index, finish, done] (int r)
    {
        if (r == 0) { if (done) done (false); return; }
        if (r == 2) { finish(); return; }
        save (*views[(size_t) index], false, [finish, done] (bool saved) { if (saved) finish(); else if (done) done (false); });
    });
}

void MainComponent::closeAll (std::function<void (bool)> done)
{
    if (views.empty()) { done (true); return; }
    // the last tab first, so the indexes of the others stay valid
    closeTab ((int) views.size() - 1, [this, done] (bool ok)
    {
        if (! ok) { done (false); return; }
        closeAll (done);
    });
}

bool MainComponent::isInterestedInFileDrop (const eacp::Vector<std::string>& files)
{
    for (const auto& f : files) if (isReadable (fs::path (f))) return true;
    return false;
}

void MainComponent::filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point)
{
    if (working) return;
    std::vector<fs::path> list;
    for (const auto& f : files) if (isReadable (fs::path (f))) list.emplace_back (f);
    openFiles (list);
}

// ------------------------------------------------------------------------------------------------ editing helpers
bool MainComponent::processRange (const std::string& name, const std::function<void (Buffer&, int)>& fn, bool needsRange)
{
    auto* d = doc();
    if (d == nullptr) return false;
    if (needsRange && ! d->selection.hasRange()) { showStatus ("Select the part to " + text::lower (name) + " first"); return false; }
    if (d->hasSeveralRanges())   // Cmd-drag: each range on its own, one undo step
    {
        const auto ranges = d->selectedRanges();
        processRanges (*d, name, ranges, fn);
        showStatus (name + ": " + std::to_string ((int) ranges.size()) + " ranges");
        return true;
    }
    const auto range = d->rangeOrAll();
    if (range.length() <= 0) return false;
    Buffer part = copyRange (d->audio(), range.start, range.length());
    fn (part, range.channelMask);
    const auto keep = d->selection;
    d->replace (name, range.start, range.length(), std::move (part), keep);
    return true;
}

void MainComponent::wholeFile (const std::string& name, Buffer audio, double rate)
{
    auto* d = doc();
    if (d == nullptr) return;
    player.stop();
    auto sel = d->selection;
    const double ratio = rate / d->sampleRate();
    sel.start = (int64) std::llround ((double) sel.start * ratio);
    sel.end = (int64) std::llround ((double) sel.end * ratio);
    sel.channelMask = -1;
    d->replaceAll (name, std::move (audio), rate, sel);
}

void MainComponent::playStop()
{
    auto* v = activeView();
    if (v == nullptr) return;
    auto& d = v->document();
    if (v->isPlayingThis())
    {
        const auto at = player.position();
        player.stop();
        if (! d.selection.hasRange()) d.setSelection ({ at, at, -1 });   // pause: carry on from here next time
        return;
    }
    player.setDocument (&d);
    if (d.selection.hasRange())
        player.play (d.selection.start, d.selection.end, player.isLooping());
    else
        player.play (d.selection.start >= d.numSamples() ? 0 : d.selection.start, -1, player.isLooping());
}

// ------------------------------------------------------------------------------------------------ commands
std::vector<int> MainComponent::allCommands()
{
    return { cmd::open, cmd::recordNew, cmd::batch, cmd::pasteMix, cmd::generate, cmd::close, cmd::save, cmd::saveAs, cmd::revert, cmd::clearRecent, cmd::undo, cmd::redo, cmd::cut, cmd::copy, cmd::paste, cmd::pasteNew, cmd::del, cmd::crop, cmd::silence, cmd::insertSilence, cmd::selectAll, cmd::selectNone, cmd::snapToZero, cmd::selectLeft, cmd::selectRight, cmd::selectBoth, cmd::gain, cmd::normalize, cmd::fadeIn, cmd::fadeOut, cmd::reverse, cmd::invert, cmd::dcOffset, cmd::resample, cmd::toMono, cmd::toStereo, cmd::swapChannels, cmd::leftOnly, cmd::rightOnly, cmd::statistics, cmd::zoomIn, cmd::zoomOut, cmd::zoomSel, cmd::zoomFit, cmd::unitTime, cmd::unitSamples, cmd::playStop, cmd::playSelection, cmd::playFromStart, cmd::loop, cmd::toStart, cmd::toEnd, cmd::stop, cmd::nextTab, cmd::prevTab, cmd::effectsMenu, cmd::repeatEffect, cmd::timeStretch, cmd::changeSpeed, cmd::captureNoise, cmd::effectChain,
                  cmd::addMarker, cmd::addRegion, cmd::prevMarker, cmd::nextMarker, cmd::markerList, cmd::exportRegions, cmd::clearMarkers, cmd::applyToolbarChain,
                  cmd::viewWaveform, cmd::viewSpectrogram, cmd::viewSplit, cmd::spectrumWindow, cmd::loudnessWindow };
}

void MainComponent::commandInfo (int id, ui::CommandInfo& info)
{
    using K = ui::Key;
    enum { none = 0, command = 1, shift = 2, alt = 4, ctrl = 8 };
    auto key = [&info] (int k, int mods) { info.addKey (k, (mods & command) != 0, (mods & shift) != 0, (mods & alt) != 0, (mods & ctrl) != 0); };
    auto* d = doc();
    const bool has = d != nullptr;
    const bool range = has && d->selection.hasRange();
    const bool several = has && d->hasSeveralRanges();
    const bool bothChannels = has && d->selection.allChannels (d->numChannels());
    const bool stereo = has && d->numChannels() == 2;
    auto set = [&] (const std::string& name, const std::string& category, bool enabled = true) { info.set (name, category, enabled); };
    switch (id)
    {
        case cmd::open:         set ("Open...", "File"); key ('o', command); break;
        case cmd::recordNew:    set ("Record...", "File"); key ('r', command); break;
        case cmd::batch:        set ("Batch Process...", "File"); key ('b', command | alt); break;
        case cmd::pasteMix:     set ("Paste Mix...", "Edit", has && clipboard.numFrames() > 0); key ('v', command | alt); break;
        case cmd::generate:     set ("Generate...", "Process"); break;
        case cmd::close:        set ("Close Tab", "File", has); key ('w', command); break;
        case cmd::save:         set ("Save", "File", has); key ('s', command); break;
        case cmd::saveAs:       set ("Save As / Export...", "File", has); key ('s', command | shift); break;
        case cmd::revert:       set ("Revert to Saved", "File", has && d->isDirty() && fileExists (d->file)); break;
        case cmd::clearRecent:  set ("Clear Recent", "File", ! recent.empty()); break;
        case cmd::undo:         set (has && d->canUndo() ? "Undo " + d->undoName() : std::string ("Undo"), "Edit", has && d->canUndo()); key ('z', command); break;
        case cmd::redo:         set (has && d->canRedo() ? "Redo " + d->redoName() : std::string ("Redo"), "Edit", has && d->canRedo()); key ('z', command | shift); break;
        case cmd::cut:          set ("Cut", "Edit", range); key ('x', command); break;
        case cmd::copy:         set ("Copy", "Edit", range); key ('c', command); break;
        case cmd::paste:        set ("Paste", "Edit", has && clipboard.numFrames() > 0); key ('v', command); break;
        case cmd::pasteNew:     set ("Paste to New Tab", "Edit", clipboard.numFrames() > 0); key ('v', command | shift); break;
        case cmd::del:          set ("Delete", "Edit", range); key (K::del, none); key (K::backspace, none); break;
        case cmd::crop:         set ("Crop to Selection", "Edit", range && bothChannels && ! several); key ('t', command); break;
        case cmd::silence:      set ("Silence", "Edit", range); key ('l', command); break;
        case cmd::insertSilence:set ("Insert Silence...", "Edit", has); break;
        case cmd::selectAll:    set ("Select All", "Edit", has); key ('a', command); break;
        case cmd::selectNone:   set ("Select None", "Edit", range); key (K::escape, none); break;
        case cmd::snapToZero:   set ("Snap Selections to Zero Crossings", "Edit"); info.ticked = (state.snapToZero); break;
        case cmd::selectLeft:   set ("Left Channel Only", "Edit", stereo); info.ticked = (stereo && d->selection.channelMask == 1); break;
        case cmd::selectRight:  set ("Right Channel Only", "Edit", stereo); info.ticked = (stereo && d->selection.channelMask == 2); break;
        case cmd::selectBoth:   set ("Both Channels", "Edit", stereo); info.ticked = (stereo && d->selection.channelMask == -1); break;
        case cmd::gain:         set ("Gain...", "Process", has); key ('g', command | alt); break;
        case cmd::normalize:    set ("Normalize...", "Process", has); key ('n', command | alt); break;
        case cmd::fadeIn:       set ("Fade In", "Process", range); key ('i', command | alt); break;
        case cmd::fadeOut:      set ("Fade Out", "Process", range); key ('o', command | alt); break;
        case cmd::reverse:      set ("Reverse", "Process", has); key ('r', command | alt); break;
        case cmd::invert:       set ("Invert (Flip Polarity)", "Process", has); break;
        case cmd::dcOffset:     set ("Remove DC Offset", "Process", has); break;
        case cmd::resample:     set ("Resample...", "Process", has); break;
        case cmd::toMono:       set ("To Mono (mix)", "Process", has && d->numChannels() > 1); break;
        case cmd::toStereo:     set ("To Stereo", "Process", has && d->numChannels() == 1); break;
        case cmd::swapChannels: set ("Swap Left and Right", "Process", stereo); break;
        case cmd::leftOnly:     set ("Keep Left Only (mono)", "Process", stereo); break;
        case cmd::rightOnly:    set ("Keep Right Only (mono)", "Process", stereo); break;
        case cmd::statistics:   set ("Statistics...", "Analyze", has); key ('i', command | shift); break;
        case cmd::zoomIn:       set ("Zoom In", "View", has); key ('=', command); key ('+', command); break;
        case cmd::zoomOut:      set ("Zoom Out", "View", has); key ('-', command); break;
        case cmd::zoomSel:      set ("Zoom to Selection", "View", range); key ('e', command); break;
        case cmd::zoomFit:      set ("Show Whole File", "View", has); key ('0', command); break;
        case cmd::unitTime:     set ("Time (m:s.ms)", "View"); info.ticked = (state.unit == TimeUnit::time); break;
        case cmd::viewWaveform: set ("Waveform", "View"); info.ticked = (state.view == ViewMode::waveform); key ('1', command | alt); break;
        case cmd::viewSpectrogram: set ("Spectrogram", "View"); info.ticked = (state.view == ViewMode::spectrogram); key ('2', command | alt); break;
        case cmd::viewSplit:    set ("Waveform and Spectrogram", "View"); info.ticked = (state.view == ViewMode::split); key ('3', command | alt); break;
        case cmd::spectrumWindow: set ("Spectrum...", "Analyze", has); key ('f', command | shift); break;
        case cmd::loudnessWindow: set ("Loudness...", "Analyze", has); key ('l', command | shift); break;
        case cmd::unitSamples:  set ("Samples", "View"); info.ticked = (state.unit == TimeUnit::samples); break;
        case cmd::playStop:     set ("Play / Pause", "Transport", has); key (' ', none); break;
        case cmd::playSelection:set ("Play Selection", "Transport", range); key (' ', shift); break;
        case cmd::playFromStart:set ("Play from Start", "Transport", has); key (' ', alt); break;
        case cmd::loop:         set ("Loop", "Transport"); info.ticked = (player.isLooping()); key ('l', none); break;
        case cmd::toStart:      set ("Go to Start", "Transport", has); key (K::home, none); break;
        case cmd::toEnd:        set ("Go to End", "Transport", has); key (K::end, none); break;
        case cmd::stop:         set ("Stop", "Transport", has); key ('.', command); break;
        case cmd::nextTab:      set ("Next Tab", "Window", views.size() > 1); key (K::tab, ctrl); break;
        case cmd::prevTab:      set ("Previous Tab", "Window", views.size() > 1); key (K::tab, ctrl | shift); break;
        case cmd::effectsMenu:  set ("Effects", "Effects", has); break;
        case cmd::timeStretch:  set ("Time Stretch...", "Effects", has); break;
        case cmd::changeSpeed:  set ("Change Speed...", "Effects", has); break;
        case cmd::addMarker:    set ("Add Marker", "Markers", has); key ('m', none); break;
        case cmd::addRegion:    set ("Add Region from Selection", "Markers", range); key ('r', none); break;
        case cmd::prevMarker:   set ("Previous Marker", "Markers", has && ! d->markers().empty()); key (K::left, command); break;
        case cmd::nextMarker:   set ("Next Marker", "Markers", has && ! d->markers().empty()); key (K::right, command); break;
        case cmd::markerList:   set ("Markers and Regions...", "Markers", has); key ('m', command | shift); break;
        case cmd::exportRegions:set ("Export Regions...", "Markers", has && std::any_of (d->markers().begin(), d->markers().end(), [] (const Marker& m) { return m.isRegion(); })); break;
        case cmd::clearMarkers: set ("Delete All Markers and Regions", "Markers", has && ! d->markers().empty()); break;
        case cmd::applyToolbarChain:
            set (! toolbar.chainSelection().empty() ? "Apply Chain: " + toolbar.chainSelection() : std::string ("Apply the Toolbar's Chain"), "Effects",
                 has && ! toolbar.chainSelection().empty());
            key ('a', command | shift);
            break;
        case cmd::effectChain:  set ("Effect Chain...", "Effects", has); key ('e', command | shift); break;
        case cmd::captureNoise: set ("Capture Noise Profile", "Effects", range); key ('p', command | alt); break;
        case cmd::repeatEffect: set (lastEffect != nullptr ? "Repeat " + lastEffect->displayName() : std::string ("Repeat Last Effect"), "Effects", has && lastEffect != nullptr);
                                key ('y', command); break;
        default: break;
    }
}

bool MainComponent::perform (int id)
{
    if (working) return true;   // (1.0.2: a render under way; the progress window is up)
    auto* v = activeView();
    auto* d = doc();
    switch (id)
    {
        case cmd::open: open(); return true;
        case cmd::recordNew: openRecordWindow(); return true;
        case cmd::batch: openBatchWindow(); return true;
        case cmd::generate:
        {
            auto* dd = doc();
            GenerateOptions defaults;
            defaults.type = (Waveform) std::clamp (settings.getIntValue ("generateType", 0), 0, 7);
            defaults.frequency = settings.getDoubleValue ("generateFrequency", 1000.0);
            defaults.levelDb = (float) settings.getDoubleValue ("generateLevel", -18.0);
            defaults.seconds = settings.getDoubleValue ("generateSeconds", 5.0);
            const bool replaceSel = dd != nullptr && dd->selection.hasRange();
            if (replaceSel) defaults.seconds = (double) dd->selection.length() / dd->sampleRate();
            const std::string where = dd == nullptr ? "Into a new tab (48 kHz, stereo)."
                                     : replaceSel ? "Replaces the selection (" + formatTime (dd->selection.length(), dd->sampleRate()) + ")."
                                                  : "Inserted at the cursor (" + formatTime (dd->selection.start, dd->sampleRate()) + ").";
            dialogs::askGenerate (defaults, where, replaceSel, [this, replaceSel] (GenerateOptions o)
            {
                settings.setValue ("generateType", (int) o.type);
                settings.setValue ("generateFrequency", o.frequency);
                settings.setValue ("generateLevel", (double) o.levelDb);
                if (! replaceSel) settings.setValue ("generateSeconds", o.seconds);
                const auto name = "Generate " + waveformNames()[(int) o.type];
                auto* dd2 = doc();
                if (dd2 == nullptr)
                {
                    auto nd = std::make_unique<AudioDocument> (generate (o, 48000.0, 2), 48000.0);
                    nd->untitledName = "Untitled " + std::to_string (++untitledCount);
                    nd->formatName = "WAV";
                    nd->bitsPerSample = 24;
                    openDocument (std::move (nd));
                    return;
                }
                player.stop();
                const auto s2 = dd2->selection;
                auto audio = generate (o, dd2->sampleRate(), dd2->numChannels());
                const auto len = (int64) audio.numFrames();
                if (replaceSel && s2.hasRange())
                {
                    audio.resize (audio.numChannels(), (int) s2.length(), true);   // exactly the selection
                    if (! s2.allChannels (dd2->numChannels()) && s2.channelMask != -1)   // one channel: the other kept
                    {
                        const auto original = copyRange (dd2->audio(), s2.start, s2.length());
                        for (int c = 0; c < dd2->numChannels(); ++c)
                            if (! ((s2.channelMask >> c) & 1)) audio.copyIn (c, 0, original, c, 0, original.numFrames());
                    }
                    dd2->replace (name, s2.start, s2.length(), std::move (audio), s2);
                }
                else
                    dd2->replace (name, s2.start, 0, std::move (audio), { s2.start, s2.start + len, -1 });
            });
            return true;
        }
        case cmd::close: closeTab (active); return true;
        case cmd::save: if (v) save (*v, false); return true;
        case cmd::saveAs: if (v) save (*v, true); return true;
        case cmd::revert: revert(); return true;
        case cmd::clearRecent: recent.clear(); saveSettings(); return true;
        case cmd::nextTab: if (! views.empty()) selectTab ((active + 1) % (int) views.size()); return true;
        case cmd::prevTab: if (! views.empty()) selectTab ((active + (int) views.size() - 1) % (int) views.size()); return true;
        case cmd::snapToZero: state.snapToZero = ! state.snapToZero; saveSettings(); toolbar.refresh(); return true;
        case cmd::viewWaveform: setView (ViewMode::waveform); return true;
        case cmd::viewSpectrogram: setView (ViewMode::spectrogram); return true;
        case cmd::viewSplit: setView (ViewMode::split); return true;
        case cmd::spectrumWindow: showAnalysisWindow (true); return true;
        case cmd::loudnessWindow: showAnalysisWindow (false); return true;
        case cmd::unitTime: state.unit = TimeUnit::time; saveSettings(); transport.resized(); transport.refresh(); repaint(); return true;
        case cmd::unitSamples: state.unit = TimeUnit::samples; saveSettings(); transport.resized(); transport.refresh(); repaint(); return true;
        case cmd::loop:
            player.setLooping (! player.isLooping());
            saveSettings();
            showStatus (player.isLooping() ? "Loop on" : "Loop off");
            return true;
        case cmd::effectsMenu:
            if (hasDoc()) effectsPopup().showUnder (toolbar);
            return true;
        case cmd::timeStretch:
        case cmd::changeSpeed:
            if (hasDoc()) askTimeStretch (id == cmd::changeSpeed ? 1 : 0);
            return true;
        case cmd::effectChain: openChain(); return true;
        case cmd::applyToolbarChain: applyNamedChain (toolbar.chainSelection()); return true;
        case cmd::markerList: openMarkerList(); return true;
        case cmd::exportRegions: exportRegionsOf (*v); return true;
        case cmd::captureNoise:
        {
            if (! hasDoc() || ! d->selection.hasRange()) return true;
            const auto r = d->selection;
            noiseProfile = captureNoiseProfile (copyRange (d->audio(), r.start, r.length()), d->sampleRate(), r.channelMask, false);
            if (noiseProfile == nullptr)
            {
                dialogs::showMessage ("Capture Noise Profile", "Select a little more: at least "
                                      + fixed (SpectralDenoiser::fftSize / d->sampleRate() * 1000.0, 0) + " ms of noise only.");
                return true;
            }
            auto& fx = effectSettings["Noise Reduction"];
            if (fx == nullptr) fx = std::shared_ptr<Effect> (createEffect ("Noise Reduction"));
            setNoiseProfile (*fx, noiseProfile);
            showStatus ("Noise profile captured from " + fixed (noiseProfile->seconds, 1) + " s: now select what to clean and open Noise Reduction");
            return true;
        }
        case cmd::repeatEffect:
            if (hasDoc() && lastEffect != nullptr)
            {
                if (auto* c = dynamic_cast<EffectChain*> (lastEffect.get())) applyChain (*c, lastTail);
                else applyEffect (*lastEffect, lastTail);
            }
            return true;
        case cmd::pasteNew:
        {
            if (clipboard.numFrames() == 0) return true;
            auto nd = std::make_unique<AudioDocument> (clipboard, clipboardRate);
            nd->untitledName = "Untitled " + std::to_string (++untitledCount);
            nd->formatName = "WAV";
            nd->bitsPerSample = 24;
            openDocument (std::move (nd));
            return true;
        }
        default: break;
    }
    if (v == nullptr || d == nullptr) return false;
    const auto sel = d->selection;
    switch (id)
    {
        case cmd::undo: player.stop(); d->undo(); return true;
        case cmd::redo: player.stop(); d->redo(); return true;
        case cmd::copy:
        case cmd::cut:
        {
            if (d->hasSeveralRanges())   // several ranges: copied joined end to end; Cut removes them all
            {
                const auto ranges = d->selectedRanges();
                clipboard = joinRanges (d->audio(), ranges);
                clipboardRate = d->sampleRate();
                if (id == cmd::copy) { showStatus ("Copied " + std::to_string ((int) ranges.size()) + " ranges, joined (" + formatTime (clipboard.numFrames(), d->sampleRate()) + ")"); return true; }
                player.stop();
                deleteRanges (*d, "Cut", ranges);
                return true;
            }
            if (! sel.hasRange()) return true;
            Buffer part = copyRange (d->audio(), sel.start, sel.length());
            if (! sel.allChannels (d->numChannels()))
            {
                // one channel selected: copy just that one (mono)
                const int ch = (sel.channelMask & 1) ? 0 : 1;
                Buffer mono (1, part.numFrames());
                mono.copyIn (0, 0, part, ch, 0, part.numFrames());
                part = std::move (mono);
            }
            clipboard = std::move (part);
            clipboardRate = d->sampleRate();
            if (id == cmd::copy) { showStatus ("Copied " + formatTime (sel.length(), d->sampleRate())); return true; }
            [[fallthrough]];
        }
        case cmd::del:
        {
            if (d->hasSeveralRanges())
            {
                player.stop();
                const auto ranges = d->selectedRanges();
                for (const auto& r : ranges)
                    if (! r.allChannels (d->numChannels()))
                    {
                        dialogs::showMessage ("Delete", "One of the ranges is a single channel: one channel can't be shorter than the other. "
                                                        "Use Silence for it, or select both channels.");
                        return true;
                    }
                deleteRanges (*d, "Delete", ranges);
                showStatus ("Deleted " + std::to_string ((int) ranges.size()) + " ranges");
                return true;
            }
            if (! sel.hasRange()) return true;
            player.stop();
            if (! sel.allChannels (d->numChannels()))
            {
                // one channel can't be shorter than the other: silence it instead
                processRange (id == cmd::cut ? "Cut (silenced one channel)" : "Silence", [] (Buffer& b, int mask)
                {
                    for (int c = 0; c < b.numChannels(); ++c) if ((mask >> c) & 1) b.clear (c, 0, b.numFrames());
                });
                showStatus ("One channel selected: silenced instead of removed");
                return true;
            }
            d->replace (id == cmd::cut ? "Cut" : "Delete", sel.start, sel.length(), {}, { sel.start, sel.start, -1 });
            return true;
        }
        case cmd::paste:
        {
            if (clipboard.numFrames() == 0) return true;
            player.stop();
            Buffer clip = clipboardRate != d->sampleRate() ? resample (clipboard, clipboardRate, d->sampleRate()) : clipboard;
            if (clipboardRate != d->sampleRate()) showStatus ("Pasted audio resampled from " + fixed (clipboardRate, 0) + " Hz");
            clip = conformChannels (clip, d->numChannels());
            const auto at = sel.start;
            const auto len = (int64) clip.numFrames();
            d->replace ("Paste", at, sel.hasRange() ? sel.length() : 0, std::move (clip), { at, at + len, -1 });
            return true;
        }
        case cmd::pasteMix:
        {
            if (clipboard.numFrames() == 0) return true;
            dialogs::askPasteMix ((float) settings.getDoubleValue ("pasteMixClip", 0.0), (float) settings.getDoubleValue ("pasteMixExisting", 0.0),
                                  [this] (float clipDb, float existingDb)
            {
                settings.setValue ("pasteMixClip", (double) clipDb);
                settings.setValue ("pasteMixExisting", (double) existingDb);
                auto* dd = doc();
                if (dd == nullptr) return;
                player.stop();
                Buffer clip = clipboardRate != dd->sampleRate() ? resample (clipboard, clipboardRate, dd->sampleRate()) : clipboard;
                clip = conformChannels (clip, dd->numChannels());
                const auto at = dd->selection.start;
                const auto overlap = std::min<int64> ((int64) clip.numFrames(), dd->numSamples() - at);
                Buffer segment = copyRange (dd->audio(), at, overlap);
                mixInto (segment, 0, clip, clipDb, existingDb);
                const auto len = (int64) segment.numFrames();
                dd->replace ("Paste Mix", at, overlap, std::move (segment), { at, at + len, -1 });
            });
            return true;
        }
        case cmd::crop:
            if (! sel.hasRange()) return true;
            player.stop();
            d->replaceAll ("Crop", copyRange (d->audio(), sel.start, sel.length()), d->sampleRate(), { 0, sel.length(), -1 },
                           markersAfterCrop (d->markers(), sel.start, sel.length()));
            return true;
        case cmd::silence:
            player.stop();
            processRange ("Silence", [] (Buffer& b, int mask)
            {
                for (int c = 0; c < b.numChannels(); ++c) if (mask == -1 || ((mask >> c) & 1)) b.clear (c, 0, b.numFrames());
            }, true);
            return true;
        case cmd::insertSilence:
            dialogs::askNumber ("Insert Silence", "Inserted at the cursor (" + formatTime (sel.start, d->sampleRate()) + ").", "Seconds", 1.0,
                                [this, d] (double seconds)
            {
                if (seconds <= 0) return;
                player.stop();
                const auto len = (int64) std::llround (seconds * d->sampleRate());
                const auto at = d->selection.start;
                d->replace ("Insert Silence", at, 0, silence (d->numChannels(), len), { at, at + len, -1 });
            });
            return true;
        case cmd::addMarker:
        {
            auto m = d->markers();
            const auto pos = v->isPlayingThis() ? v->playhead() : sel.start;   // while playing: where it is now (tap M in time)
            m.push_back ({ nextMarkerId (m), pos, 0, defaultMarkerName (m, false) });
            d->setMarkers ("Add Marker", std::move (m));
            return true;
        }
        case cmd::addRegion:
        {
            if (d->hasSeveralRanges()) { regionsFromRanges (*d, d->selectedRanges()); return true; }   // one region per range
            if (! sel.hasRange()) return true;
            auto m = d->markers();
            m.push_back ({ nextMarkerId (m), sel.start, sel.length(), defaultMarkerName (m, true) });
            d->setMarkers ("Add Region", std::move (m));
            return true;
        }
        case cmd::prevMarker:
        case cmd::nextMarker:
        {
            const bool next = id == cmd::nextMarker;
            const auto from = v->isPlayingThis() ? v->playhead() : sel.start;
            std::optional<int64> target;
            for (const auto& m : d->markers())
                for (auto p : { m.position, m.isRegion() ? m.end() : m.position })
                    if (next ? p > from && (! target || p < *target) : p < from && (! target || p > *target)) target = p;
            if (! target) return true;
            d->setSelection ({ *target, *target, -1 });
            v->ensureVisible (*target);
            if (v->isPlayingThis()) player.play (*target, -1, player.isLooping());
            return true;
        }
        case cmd::clearMarkers: d->setMarkers ("Delete All Markers", {}); return true;
        case cmd::selectAll: d->setExtraRanges ({}); d->setSelection ({ 0, d->numSamples(), -1 }); return true;
        case cmd::selectNone: d->setExtraRanges ({}); d->setSelection ({ sel.start, sel.start, -1 }); return true;
        case cmd::selectLeft:  { auto s = sel; s.channelMask = 1; d->setSelection (s); return true; }
        case cmd::selectRight: { auto s = sel; s.channelMask = 2; d->setSelection (s); return true; }
        case cmd::selectBoth:  { auto s = sel; s.channelMask = -1; d->setSelection (s); return true; }
        case cmd::gain:
            dialogs::askNumber ("Gain", "Changes the level of the " + std::string (sel.hasRange() ? "selection" : "whole file") + ".", "Gain (dB)", 3.0,
                                [this] (double db) { processRange ("Gain " + fixed (db, 1) + " dB", [db] (Buffer& b, int m) { applyGain (b, m, (float) db); }); });
            return true;
        case cmd::normalize:
        {
            const auto r = d->rangeOrAll();
            const auto lv = measure (d->audio(), r.start, r.length(), r.channelMask);
            const double lufs = integratedLufs (d->audio(), d->sampleRate(), r.start, r.length(), r.channelMask);
            const std::string info2 = std::string (sel.hasRange() ? "The selection" : "The whole file") + " peaks at "
                + (lv.peak > 0 ? fixed (toDb (lv.peak), 2) + " dBFS" : std::string ("silence"))
                + ", loudness " + (std::isfinite (lufs) ? fixed (lufs, 1) + " LUFS" : std::string ("-inf")) + ".";
            const int lastMode = settings.getIntValue ("normalizeMode", settings.getBoolValue ("normalizeLoudness", false) ? 1 : 0);
            const float lastTarget = (float) settings.getDoubleValue ("normalizeTarget", lastMode == 1 ? -14.0 : lastMode == 2 ? -20.0 : -1.0);
            dialogs::askNormalize (info2, lastMode, lastTarget, [this] (int mode, float target)
            {
                settings.setValue ("normalizeMode", mode);
                settings.setValue ("normalizeTarget", (double) target);
                auto* dd = doc();
                if (dd == nullptr) return;
                const double rate = dd->sampleRate();
                float applied = 0.0f;
                processRange ("Normalize", [&] (Buffer& b, int m)
                {
                    applied = mode == 1 ? loudnessNormalizeGainDb (b, rate, m, target)
                            : mode == 2 ? rmsNormalizeGainDb (b, m, target)
                                        : peakNormalizeGainDb (b, m, target);
                    applyGain (b, m, applied);
                });
                std::string msg = "Normalized: " + std::string (applied >= 0 ? "+" : "") + fixed (applied, 2) + " dB";
                if (mode != 0)
                {
                    const auto r2 = dd->rangeOrAll();
                    const float pk = toDb (measure (dd->audio(), r2.start, r2.length(), r2.channelMask).peak);
                    const float limit = mode == 2 ? -3.0f : -1.0f;   // ACX wants peaks under -3; streaming, -1
                    if (pk > limit)
                        msg += " - peaks now reach " + fixed (pk, 1) + " dBFS" + (pk > 0.0f ? " (clipping)" : "")
                            + ": run the Limiter (preset " + (mode == 2 ? "Audiobook ACX" : "Podcast or Mastering") + ")";
                }
                showStatus (msg);
            });
            return true;
        }
        case cmd::fadeIn:
        case cmd::fadeOut:
        {
            const bool in = id == cmd::fadeIn;
            const auto curve = in ? state.fadeInCurve : state.fadeOutCurve;
            processRange (in ? "Fade In" : "Fade Out", [in, curve] (Buffer& b, int m) { applyFade (b, m, in, curve); }, true);
            return true;
        }
        case cmd::reverse: processRange ("Reverse", [] (Buffer& b, int m) { wuv::reverse (b, m); }); return true;
        case cmd::invert: processRange ("Invert", [] (Buffer& b, int m) { wuv::invert (b, m); }); return true;
        case cmd::dcOffset: processRange ("Remove DC Offset", [] (Buffer& b, int m) { removeDcOffset (b, m); }); return true;
        case cmd::resample:
            dialogs::askResample (d->sampleRate(), [this] (double rate)
            {
                auto* dd = doc();
                if (dd == nullptr || rate == dd->sampleRate()) return;
                auto out = wuv::resample (dd->audio(), dd->sampleRate(), rate);
                wholeFile ("Resample to " + fixed (rate, 0) + " Hz", std::move (out), rate);
            });
            return true;
        case cmd::toMono: wholeFile ("To Mono", convertChannels (d->audio(), ChannelConversion::toMono), d->sampleRate()); return true;
        case cmd::toStereo: wholeFile ("To Stereo", convertChannels (d->audio(), ChannelConversion::toStereo), d->sampleRate()); return true;
        case cmd::swapChannels: wholeFile ("Swap Channels", convertChannels (d->audio(), ChannelConversion::swap), d->sampleRate()); return true;
        case cmd::leftOnly: wholeFile ("Keep Left", convertChannels (d->audio(), ChannelConversion::leftOnly), d->sampleRate()); return true;
        case cmd::rightOnly: wholeFile ("Keep Right", convertChannels (d->audio(), ChannelConversion::rightOnly), d->sampleRate()); return true;
        case cmd::statistics:
        {
            const auto r = d->rangeOrAll();
            std::string t = std::string (sel.hasRange() ? "Selection: " : "Whole file: ") + formatTime (r.length(), d->sampleRate())
                          + " (" + std::to_string (r.length()) + " samples)\n\n";
            for (int c = 0; c < d->numChannels(); ++c)
            {
                const auto lv = measure (d->audio(), r.start, r.length(), 1 << c);
                double sum = 0.0;
                const float* p = d->audio().readChannel (c, (int) r.start);
                for (int64 i = 0; i < r.length(); ++i) sum += p[i];
                const double dc = r.length() > 0 ? sum / (double) r.length() : 0.0;
                const std::string name = d->numChannels() == 2 ? (c == 0 ? "Left" : "Right") : d->numChannels() == 1 ? "Mono" : "Channel " + std::to_string (c + 1);
                t += name + ":  peak " + (lv.peak > 0 ? fixed (toDb (lv.peak), 2) + " dBFS" : std::string ("-inf"))
                   + ",  RMS " + (lv.rms > 0 ? fixed (toDb (lv.rms), 2) + " dB" : std::string ("-inf"))
                   + ",  DC offset " + fixed (dc * 100.0, 3) + " %\n";
            }
            const double lufs = integratedLufs (d->audio(), d->sampleRate(), r.start, r.length());
            {
                const auto rep = loudnessReport (d->audio(), d->sampleRate(), r.start, r.length(), r.channelMask);
                t += "True peak: " + (std::isfinite (rep.truePeakDb) ? fixed (rep.truePeakDb, 2) + " dBTP" : std::string ("-inf"))
                   + (rep.clippedSamples > 0 ? ",  " + std::to_string (rep.clippedSamples) + " samples at full scale (clipping)" : std::string (",  no clipping"))
                   + "\nLoudness range: " + fixed (rep.range, 1) + " LU   (Analyze > Loudness for the full report)\n";
            }
            t += "\nIntegrated loudness: " + (std::isfinite (lufs) ? fixed (lufs, 1) + " LUFS" : std::string ("-inf")) + "\n";
            {
                const auto acx = acxCheck (copyRange (d->audio(), r.start, r.length()), d->sampleRate());
                auto mark = [] (bool ok) { return std::string (ok ? "OK  " : "NO  "); };
                t += "\nAudiobook check (ACX / Audible): " + std::string (acx.passes() ? "passes" : "does not pass") + "\n"
                   + mark (acx.rmsOk) + "RMS " + fixed (acx.rmsDb, 1) + " dB (needs -23 to -18)\n"
                   + mark (acx.peakOk) + "Peak " + fixed (acx.peakDb, 1) + " dBFS (needs -3 or lower)\n"
                   + mark (acx.noiseOk) + "Noise floor " + (acx.noiseFloorDb > -199 ? fixed (acx.noiseFloorDb, 1) : std::string ("-inf"))
                   + " dB (needs -60 or lower)\n";
                if (acx.digitalSilence) t += "Note: the quietest part is digital silence; ACX wants room tone between phrases.\n";
                if (! acx.passes()) t += "Fix: Normalize to \"Audiobook (ACX)\", then the Limiter's \"Audiobook ACX\" preset; Noise Reduction for the floor.\n";
            }
            dialogs::showMessage ("Statistics - " + d->title(), t);
            return true;
        }
        case cmd::zoomIn: v->zoomIn(); return true;
        case cmd::zoomOut: v->zoomOut(); return true;
        case cmd::zoomSel: v->zoomToSelection(); return true;
        case cmd::zoomFit: v->zoomToFit(); return true;
        case cmd::playStop: playStop(); return true;
        case cmd::playSelection:
            if (sel.hasRange()) { player.setDocument (d); player.play (sel.start, sel.end, player.isLooping()); }
            return true;
        case cmd::playFromStart: player.setDocument (d); player.play (0, -1, player.isLooping()); return true;
        case cmd::stop: player.stop(); return true;
        case cmd::toStart:
            d->setSelection ({ 0, 0, -1 });
            v->ensureVisible (0);
            if (v->isPlayingThis()) player.play (0, -1, player.isLooping());
            return true;
        case cmd::toEnd:
            player.stop();
            d->setSelection ({ d->numSamples(), d->numSamples(), -1 });
            v->ensureVisible (d->numSamples());
            return true;
        default: break;
    }
    return false;
}

// ------------------------------------------------------------------------------------------------ effects
namespace
{
// The Effects menu's entries, built once for both of its forms (the menu bar's and the pop-up's)
struct EffectEntry { std::string group, name; };
std::vector<std::string> effectGroups()
{
    std::vector<std::string> groups;
    for (const auto& e : builtInEffects())
        if (groups.empty() || groups.back() != e.group) groups.push_back (e.group);
    return groups;
}
// Audio Units by maker: maker -> (display name, "AU:" + identifier)
std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> audioUnitsByMaker()
{
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> out;
    for (const auto& p : audioUnitCatalog().usable)
    {
        const auto maker = p.maker.empty() ? std::string ("Other") : p.maker;
        if (out.empty() || out.back().first != maker) out.push_back ({ maker, {} });
        out.back().second.push_back ({ p.name, "AU:" + p.identifier });
    }
    return out;
}
} // namespace

ui::Menu MainComponent::effectsMenu()
{
    ui::Menu m (commands, "Effects");
    m.add (cmd::effectChain);
    m.add (cmd::applyToolbarChain);
    m.addSeparator();
    for (const auto& group : effectGroups())
    {
        ui::Menu sub (commands, group);
        for (const auto& e : builtInEffects())
            if (e.group == group)
            {
                const auto name = e.name;
                sub.addAction (name + "...", [this, name] { openEffect (name); }, hasDoc());
            }
        if (group == "Pitch and Time") { sub.add (cmd::timeStretch); sub.add (cmd::changeSpeed); }
        if (group == "Restoration")
        {
            sub.addAction ("Breath Reduction...", [this] { openEffect ("Breath Reduction"); }, hasDoc());   // (1.0.9: Wuv's own)
            sub.addSeparator();
            sub.add (cmd::captureNoise);
        }
        m.addSubMenu (group, std::move (sub), hasDoc());
    }
    ui::Menu units (commands, "Audio Units");
    for (const auto& [maker, list] : audioUnitsByMaker())
    {
        ui::Menu byMaker (commands, maker);
        for (const auto& [name, id] : list) byMaker.addAction (name, [this, id = id] { openEffect (id); }, hasDoc());
        units.addSubMenu (maker, std::move (byMaker), hasDoc());
    }
    if (audioUnitCatalog().usable.empty()) units.addAction ("(none installed)", [] {}, false);
    units.addSeparator();
    units.addAction ("Look for Audio Units again", [] { reloadPluginSkipList(); audioUnitCatalog (true); });
    m.addSubMenu ("Audio Units", std::move (units), true);
    return m;
}

ui::PopupMenu MainComponent::effectsPopup()
{
    ui::PopupMenu m;
    auto command = [this, &m] (int id)
    {
        const auto i = commands.info (id);
        m.addItem (i.name, [this, id] { commands.invoke (id); }, i.enabled, i.ticked);
    };
    command (cmd::effectChain);
    command (cmd::applyToolbarChain);
    m.addSeparator();
    for (const auto& group : effectGroups())
    {
        ui::PopupMenu sub;
        for (const auto& e : builtInEffects())
            if (e.group == group)
            {
                const auto name = e.name;
                sub.addItem (name + "...", [this, name] { openEffect (name); }, hasDoc());
            }
        if (group == "Pitch and Time")
            for (int id : { (int) cmd::timeStretch, (int) cmd::changeSpeed })
            {
                const auto i = commands.info (id);
                sub.addItem (i.name, [this, id] { commands.invoke (id); }, i.enabled);
            }
        if (group == "Restoration")
        {
            sub.addItem ("Breath Reduction...", [this] { openEffect ("Breath Reduction"); }, hasDoc());   // (1.0.9)
            sub.addSeparator();
            const auto i = commands.info (cmd::captureNoise);
            sub.addItem (i.name, [this] { commands.invoke (cmd::captureNoise); }, i.enabled);
        }
        m.addSubMenu (group, std::move (sub), hasDoc());
    }
    ui::PopupMenu units;
    for (const auto& [maker, list] : audioUnitsByMaker())
    {
        ui::PopupMenu byMaker;
        for (const auto& [name, id] : list) byMaker.addItem (name, [this, id = id] { openEffect (id); }, hasDoc());
        units.addSubMenu (maker, std::move (byMaker), hasDoc());
    }
    m.addSubMenu ("Audio Units", std::move (units), hasDoc());
    return m;
}

void MainComponent::openEffect (const std::string& name)
{
    auto* d = doc();
    if (d == nullptr) return;
    auto& fx = effectSettings[name];
    if (fx == nullptr && text::startsWith (name, "AU:"))
    {
        std::string error;
        fx = std::shared_ptr<Effect> (createAudioUnitEffect (name.substr (3), error));
        if (fx == nullptr) { effectSettings.erase (name); dialogs::showMessage ("Audio Unit", error); return; }
    }
    if (fx == nullptr) fx = std::shared_ptr<Effect> (createEffect (name));
    if (fx == nullptr) return;
    prepareNoiseProfile (*fx);
    player.stop();
    EffectDialog::show (fx, *d, player, lastTail, &userPresets, [this] (std::shared_ptr<Effect> e, bool tail)
    {
        lastEffect = e;
        lastTail = tail;
        applyEffect (*e, tail);
    });
}

void MainComponent::openRecordWindow()
{
    if (recordWin == nullptr)
    {
        auto shown = std::make_unique<RecordShown>();
        shown->content = std::make_unique<RecordWindow> (settings);
        auto* content = shown->content.get();
        ui::WindowSpec spec;
        spec.title = "Record";
        spec.width = content->getWidth();
        spec.height = content->getHeight();
        shown->window = std::make_unique<ui::Window> (*content, spec);
        auto closeIt = [this] { ui::callAsync (ui::ifAlive (watch, [this] { recordWin.reset(); })); };
        // Stop: the take opens in a tab, the window closes, back to the main window (0.19.0, the owner)
        content->onRecorded = [this, closeIt] (const fs::path& f)
        {
            openFiles ({ f });
            closeIt();
            if (auto* w = getWindow()) w->toFront();
        };
        content->onClose = closeIt;
        shown->window->onClose = closeIt;
        shown->window->centre();
        recordWin = std::move (shown);
    }
    recordWin->window->setVisible (true);
    recordWin->window->toFront();
}

void MainComponent::openBatchWindow()
{
    if (batchWin == nullptr)
    {
        auto shown = std::make_unique<BatchShown>();
        shown->content = std::make_unique<BatchWindow> (settings, userPresets);
        auto* content = shown->content.get();
        ui::WindowSpec spec;
        spec.title = "Batch Process";
        spec.width = content->getWidth();
        spec.height = content->getHeight();
        shown->window = std::make_unique<ui::Window> (*content, spec);
        auto closeIt = [this] { ui::callAsync (ui::ifAlive (watch, [this] { batchWin.reset(); })); };
        content->onClose = closeIt;
        shown->window->onClose = closeIt;
        shown->window->centre();
        batchWin = std::move (shown);
    }
    batchWin->window->setVisible (true);
    batchWin->window->toFront();
}

namespace
{
struct CurveItem { FadeCurve curve; const char* name; };
const CurveItem curveItems[] = { { FadeCurve::sCurve, "S-curve (smooth at both ends)" }, { FadeCurve::linear, "Linear" },
                                 { FadeCurve::fast, "Logarithmic (changes fast at first)" }, { FadeCurve::slow, "Exponential (changes slowly at first)" } };
} // namespace

void MainComponent::setFadeCurve (bool in, FadeCurve c)
{
    (in ? state.fadeInCurve : state.fadeOutCurve) = c;
    saveSettings();
    toolbar.refresh();
}

ui::PopupMenu MainComponent::fadeCurvePopup (bool in)
{
    ui::PopupMenu m;
    const auto current = in ? state.fadeInCurve : state.fadeOutCurve;
    for (const auto& [curve, name] : curveItems)
        m.addItem (name, [this, in, c = curve] { setFadeCurve (in, c); }, true, curve == current);
    return m;
}

ui::Menu MainComponent::fadeCurveMenu (bool in)
{
    ui::Menu m (commands);
    const auto current = in ? state.fadeInCurve : state.fadeOutCurve;
    for (const auto& [curve, name] : curveItems)
        m.addAction (name, [this, in, c = curve] { setFadeCurve (in, c); }, true, curve == current);
    return m;
}

std::vector<ChainPreset> MainComponent::allChains() const
{
    std::vector<ChainPreset> list = factoryChains();
    for (const auto& c : userPresets.chains()) list.push_back (c);
    return list;
}

const char* const MainComponent::breathNoticeTitle = "Breath Reduction is experimental";
const char* const MainComponent::breathNoticeText =
    "This chain will also reduce breaths, swallows and lip smacks, replacing them with the room tone of the same "
    "recording.\n\nBreath Reduction is new and experimental: on some recordings it may touch sounds it shouldn't, or "
    "miss some, with unexpected results. Listen to the result, and Undo (Cmd-Z) if anything sounds wrong.\n\n"
    "To turn it off, click the breath button next to Apply.";

bool MainComponent::applyBreathSwitch (EffectChain& c)
{
    bool active = false;
    const auto steps = c.steps();
    for (int i = 0; i < (int) steps.size(); ++i)
        if (steps[(size_t) i].effect != nullptr && steps[(size_t) i].effect->name() == breathEffectName)
        {
            c.setOn (i, toolbar.breathOn());
            active = active || toolbar.breathOn();
        }
    return active;
}

void MainComponent::applyNamedChain (const std::string& name)
{
    auto* d = doc();
    if (d == nullptr || name.empty()) return;
    auto c = std::make_shared<EffectChain>();
    bool found = false;
    for (const auto& p : allChains())
        if (p.name == name) { buildChain (*c, p, &userPresets); found = true; break; }
    if (! found || c->steps().empty()) { showStatus ("No chain called " + name); return; }
    const bool breath = applyBreathSwitch (*c);
    // (1.0.13, the owner) the first Apply with Breath Reduction on: it's experimental - say so, once
    if (breath && ! settings.getBoolValue ("breathNoticeSeen", false))
    {
        if (synchronousWork) std::cerr << "breath notice: shown here (not in snapshots)" << std::endl;
        else
        {
            dialogs::askTwo (breathNoticeTitle, breathNoticeText, "Apply", [this, name, alive = watch.handle()]
            {
                if (auto t = alive.lock(); ! t || ! *t) return;
                settings.setValue ("breathNoticeSeen", true);
                saveSettings();
                applyNamedChain (name);
            });
            return;
        }
    }
    useCapturedNoiseProfile (*c);   // (1.0.4: an estimate is made behind the progress window)
    lastEffect = std::shared_ptr<Effect> (cloneEffect (*c));
    showStatus ("Applying the chain " + name + (d->selection.hasRange() ? " to the selection" : " to the whole file") + "...");
    applyChain (*c, lastTail);
}

void MainComponent::setView (ViewMode mode)
{
    state.view = mode;
    saveSettings();
    toolbar.refresh();
    for (auto& v : views) v->repaint();
}

void MainComponent::showAnalysisWindow (bool spectrum)
{
    auto& win = spectrum ? spectrumWin : loudnessWin;
    if (win == nullptr)
    {
        DocumentSource source = [this] { return doc(); };
        if (spectrum) win = std::make_unique<ToolWindow> ("Spectrum", new SpectrumView (source), 760, 420);
        else win = std::make_unique<ToolWindow> ("Loudness", new LoudnessView (source), 760, 600);
    }
    win->setVisible (true);
    win->toFront();
}

eacp::Graphics::Image MainComponent::analysisImage (bool spectrum)
{
    DocumentSource source = [this] { return doc(); };
    if (spectrum)
    {
        SpectrumView v (source);
        v.setSize (760, 420);
        v.refreshNow();
        v.resized();
        return ui::renderImage (v);
    }
    LoudnessView v (source);
    v.setSize (760, 600);
    v.refreshNow();
    v.resized();
    return ui::renderImage (v);
}

void MainComponent::openMarkerList()
{
    auto* v = activeView();
    if (v == nullptr) return;
    MarkerListDialog::show (v->document(), state.unit, [this, v] { exportRegionsOf (*v); });
}

void MainComponent::exportRegionsOf (DocView& v)
{
    auto& d = v.document();
    if (std::none_of (d.markers().begin(), d.markers().end(), [] (const Marker& m) { return m.isRegion(); }))
    {
        dialogs::showMessage ("Export Regions", "There are no regions: select a part and press R to make one.");
        return;
    }
    SaveOptions defaults;
    defaults.kind = d.file.empty() ? FileKind::wav : kindForName (d.formatName);
    defaults.bitsPerSample = d.floatingPoint ? 32 : std::max (16, d.bitsPerSample);
    DocView* vp = &v;
    dialogs::askSaveOptions (defaults, d.sampleRate(), d.numChannels(), [this, vp] (SaveOptions o)
    {
        ui::OpenSpec spec;
        spec.title = "Choose a folder for the regions";
        spec.startIn = startFolder();
        spec.folders = true;
        ui::chooseToOpen (spec, [this, vp, o, alive = watch.handle()] (std::vector<fs::path> chosen)
        {
            if (auto t = alive.lock(); ! t || ! *t) return;
            if (chosen.empty() || ! std::any_of (views.begin(), views.end(), [vp] (const auto& x) { return x.get() == vp; })) return;
            const auto folder = chosen.front();
            auto& d2 = vp->document();
            std::vector<std::string> problems;
            const auto title = d2.title();
            const auto dot = title.rfind ('.');
            const auto base = dot != std::string::npos && dot > 0 ? title.substr (0, dot) : title;
            const auto files = exportRegions (d2.audio(), d2.sampleRate(), d2.markers(), folder, base, o, problems);
            settings.setValue ("lastFolder", folder.string());
            std::string msg = std::to_string (files.size()) + (files.size() == 1 ? " region" : " regions") + " exported to " + folder.string();
            if (! problems.empty()) msg += "\n\nProblems:\n" + text::join (problems, "\n");
            if (! problems.empty()) dialogs::showMessage ("Export Regions", msg);
            else showStatus (msg);
        });
    });
}

void MainComponent::saveActiveAs (const fs::path& f)
{
    auto* v = activeView();
    if (v == nullptr) return;
    SaveOptions o;
    const auto ext = text::lower (f.extension().string());
    o.kind = ext == ".aif" || ext == ".aiff" ? FileKind::aiff : ext == ".flac" ? FileKind::flac : FileKind::wav;
    o.bitsPerSample = 24;
    writeFile (*v, f, o, nullptr);
}

eacp::Graphics::Image MainComponent::markerListImage()
{
    auto* v = activeView();
    if (v == nullptr) return {};
    MarkerListDialog dialog (v->document(), state.unit);
    dialog.resized();
    return ui::renderImage (dialog);
}

void MainComponent::openChain (const std::string& presetName)
{
    auto* d = doc();
    if (d == nullptr) return;
    if (chain == nullptr) chain = std::make_shared<EffectChain>();
    if (! presetName.empty() && chain->chainName != presetName)   // from the toolbar: that chain, as saved
        for (const auto& p : allChains())
            if (p.name == presetName) { buildChain (*chain, p, &userPresets); break; }
    if (! presetName.empty()) applyBreathSwitch (*chain);   // (from the toolbar: its breath button's state)
    for (const auto& st : chain->steps()) prepareNoiseProfile (*st.effect);   // this file's noise, unless captured
    player.stop();
    ChainDialog::show (chain, *d, player, userPresets, lastTail, [this] (Effect& fx) { prepareNoiseProfile (fx); },
                       [this] (std::shared_ptr<EffectChain> c, bool tail)
    {
        if (c->steps().empty()) return;
        lastEffect = std::shared_ptr<Effect> (cloneEffect (*c));   // Repeat uses the chain as it was applied
        lastTail = tail;
        applyChain (*c, tail);
        // a saved chain becomes the toolbar's choice too (its Apply then runs it)
        for (const auto& p : allChains())
            if (p.name == c->chainName) { toolbar.setChainSelection (p.name); settings.setValue ("toolbarChain", p.name); break; }
    });
}

eacp::Graphics::Image MainComponent::outputDeviceImage()
{
    auto panel = dialogs::makeOutputDevicePanel (output);
    return ui::renderImage (*panel);
}

eacp::Graphics::Image MainComponent::chainDialogImage (const std::string& chainName, bool analyse, bool preview)
{
    auto* d = doc();
    if (d == nullptr) return {};
    if (chain == nullptr) chain = std::make_shared<EffectChain>();
    ChainDialog dialog (chain, *d, player, userPresets, true);
    dialog.prepareStep = [this] (Effect& fx) { prepareNoiseProfile (fx); };
    if (! chainName.empty() && ! dialog.chooseChain (chainName)) showStatus ("No chain " + chainName);
    if (analyse)   // as the Analyse button of the (first) Room Tone Analysis step
    {
        const auto steps = chain->steps();
        for (int i = 0; i < (int) steps.size(); ++i)
            if (steps[(size_t) i].effect->name() == "Room Tone Analysis")
            {
                const auto r = d->rangeOrAll();
                chain->tuneFromRoomTone (i, copyRange (d->audio(), r.start, r.length()), d->sampleRate());
                std::cout << roomReportOf (*steps[(size_t) i].effect).text() << std::endl;
                break;
            }
        dialog.refreshForSnapshot();
    }
    if (preview)   // as the Preview button, without the playing (0.25.2)
    {
        dialog.prepareForPreview();
        for (const auto& st : chain->steps())
            if (st.effect->name() == "Room Tone Analysis") { std::cout << roomReportOf (*st.effect).text() << std::endl; break; }
    }
    dialog.resized();
    return ui::renderImage (dialog);
}

void MainComponent::applyChainByName (const std::string& chainName)
{
    auto c = std::make_shared<EffectChain>();
    for (const auto& f : factoryChains()) if (f.name == chainName) buildChain (*c, f, &userPresets);
    for (const auto& u : userPresets.chains()) if (u.name == chainName) buildChain (*c, u, &userPresets);
    if (c->steps().empty()) { showStatus ("No chain " + chainName); return; }
    useCapturedNoiseProfile (*c);
    applyChain (*c, true);
}

void MainComponent::useCapturedNoiseProfile (Effect& fx)
{
    if (noiseProfile == nullptr) return;
    if (auto* c = dynamic_cast<EffectChain*> (&fx)) { for (const auto& s : c->steps()) useCapturedNoiseProfile (*s.effect); return; }
    if (fx.name() == "Noise Reduction") setNoiseProfile (fx, noiseProfile);
}

void MainComponent::prepareNoiseProfile (Effect& fx)
{
    // Noise Reduction uses the captured profile, or else estimates one from the quietest moments of what it will clean
    auto* d = doc();
    if (d == nullptr || fx.name() != "Noise Reduction") return;
    auto p = noiseProfile;
    if (p == nullptr)
    {
        const auto r = d->rangeOrAll();
        p = captureNoiseProfile (copyRange (d->audio(), r.start, r.length()), d->sampleRate(), r.channelMask, true);
    }
    setNoiseProfile (fx, p);
}

// 0.32.0 (the owner): a chain with a Room Tone Analysis matches the recording to its room (noise reduction, EQ,
// compressor, de-esser set from it); one right after another processes it twice, so Wuv asks first
void MainComponent::applyChain (const EffectChain& c, bool withTail)
{
    auto analyses = [] (const EffectChain& ch)
    {
        for (const auto& s : ch.steps()) if (s.on && s.effect->name() == "Room Tone Analysis") return true;
        return false;
    };
    auto* v = activeView();
    if (v == nullptr || ! analyses (c)) { applyChainNow (c, withTail); return; }
    auto& d = v->document();
    const bool justMatched = v->roomMatchedDepth >= 0 && d.canUndo() && d.undoDepth() == v->roomMatchedDepth
                             && d.undoName() == v->roomMatchedName;
    auto run = [this, v] (const EffectChain& ch, bool tail)
    {
        applyChainNow (ch, tail, [this, v]
        {
            if (activeView() == v && v->document().canUndo())
            {
                v->roomMatchedDepth = v->document().undoDepth();
                v->roomMatchedName = v->document().undoName();
            }
        });
    };
    if (! justMatched) { run (c, withTail); return; }
    std::shared_ptr<Effect> keep (cloneEffect (c));   // (the caller's chain may be gone when the answer comes)
    auto previous = v->roomMatchedName;
    if (const auto at = previous.find ("Chain: "); at != std::string::npos) previous = previous.substr (at + 7);
    dialogs::askTwo ("Room-match it again?",
                     d.title() + " was just processed by \"" + previous
                         + "\", which already matched it to its room: the noise reduction, EQ, compressor and de-esser were set from "
                           "this recording. Running a room-matched chain again processes it twice - more noise reduction and "
                           "compression than it needs.\n\nTo try another chain, Undo (Cmd-Z) first.",
                     "Apply Again", [this, keep, withTail, run, v, alive = watch.handle()]
    {
        if (auto t = alive.lock(); ! t || ! *t) return;
        if (activeView() != v) return;   // (that tab was closed or another one chosen meanwhile)
        if (auto* ch = dynamic_cast<EffectChain*> (keep.get())) run (*ch, withTail);
    });
}

const char* const MainComponent::twoMicTitle = "Two microphones, one per side";
std::string MainComponent::twoMicQuestion (bool mono)
{
    return std::string ("This sounds like two people, each on their own microphone: one on the left, one on the right. Each "
           "side was treated as its own recording - cleaning, levels and limiting - so both voices are now equally loud and "
           "clean, and each microphone is turned down while only the other person talks.\n\n"
           "With one voice fully in each ear, a conversation is tiring to listen to. ")
         + (mono ? "Mono puts both voices in the centre - the left and right channels the same, as podcasts usually are"
                 : "Narrow places the two voices a little left and right of the centre")
         + " (its own step: Undo takes back only that). Keep Apart leaves them where they were recorded.";
}

bool MainComponent::podcastChain (const std::string& chainName)
{
    return text::containsIgnoringCase (chainName, "podcast");
}

void MainComponent::askNarrowVoices (const TwoMicResult& r, const std::string& chainName)
{
    auto* v = activeView();
    if (v == nullptr) return;
    const float ceiling = r.ceilingDb;
    const bool mono = podcastChain (chainName);   // (the owner: podcasts end up mono)
    auto narrow = [this, v, ceiling, mono]
    {
        if (activeView() != v || working) return;
        auto fx = createNarrowVoicesEffect (mono ? TwoMicSpread::centre : TwoMicSpread::narrow, ceiling);
        applyEffect (*fx, false);
    };
    if (synchronousWork)   // --snapshot: no window; the setting twoMicSpread (1 = yes, the default; 0 = keep apart)
    {
        const bool yes = settings.getIntValue ("twoMicSpread", 1) == 1;
        std::cerr << "two microphones: asked " << (mono ? "Mono" : "Narrow") << " / Keep Apart -> " << (yes ? (mono ? "Mono" : "Narrow") : "Keep Apart") << std::endl;
        if (yes) narrow();
        return;
    }
    dialogs::askThree (twoMicTitle, twoMicQuestion (mono), mono ? "Mono" : "Narrow", "Keep Apart",
                       [narrow, alive = watch.handle()] (int answer)
    {
        if (auto t = alive.lock(); ! t || ! *t) return;
        if (answer == 1) narrow();
    });
}

void MainComponent::applyChainNow (const EffectChain& c, bool withTail, std::function<void()> then)
{
    std::vector<std::pair<std::shared_ptr<Effect>, int>> rooms;   // each analysis step, and its count before
    for (const auto& s : c.steps())
        if (s.on && s.effect->name() == "Room Tone Analysis") rooms.push_back ({ s.effect, roomReportOf (*s.effect).generation });
    auto twoMic = c.twoMicResult;   // (shared with the copy that renders)
    auto eq = c.eqApplied;          // (1.2.2: the EQ it ran, first in the note)
    auto shapes = c.eqShapes;       // (2026-12-17: and its curves, for the Spectrum panel)
    applyEffect (c, withTail, [this, rooms, then, twoMic, eq, shapes, chainName = c.chainName]
    {
    if (auto* v = activeView(); v != nullptr && shapes != nullptr && ! shapes->empty())
        v->eqShapes = std::make_shared<EqShapes> (*shapes);   // (a copy: the chain's own is filled again by the next Apply)
    if (chainName == acxChainName)   // 1.0.7 (the owner): the ACX chain chooses the ACX MP3 for Save
        if (auto* v = activeView())
        {
            const auto& d = v->document();
            applySavePreset (*savePresetNamed (acxSavePreset), v->saveChoice(), { d.sampleRate(), d.bitsPerSample, d.floatingPoint });
            if (state.saveChoiceChosen) state.saveChoiceChosen (v->saveChoice(), d);
            transport.showSaveChoice();
        }
    if (twoMic && twoMic->used)   // (1.2.0) both sides' reports in one note, then the question (once the card has gone)
    {
        showStatus ("Two microphones: each side treated as its own recording");
        if (onRoomReport) onRoomReport (twoMic->text());
        postNote ("Two microphones - what it did", twoMic->text() + "\nUndo (Cmd-Z) and Redo to hear the difference.");
        if (twoMic->spread == TwoMicSpread::keep)
            whenIdle.push_back ([this, result = *twoMic, chainName] { askNarrowVoices (result, chainName); });
    }
    else
    for (const auto& [fx, before] : rooms)
    {
        const auto report = roomReportOf (*fx);
        if (report.generation == before) continue;
        std::string line = "Room Tone Analysis: " + report.tuning.shortText();
        if (report.measured)
            line += "; room tone " + fixed (report.influence.roomAfter - report.influence.roomBefore, 1) + " dB, voice "
                  + fixed (report.influence.voiceAfter - report.influence.voiceBefore, 1) + " dB";
        showStatus (line);
        if (onRoomReport) onRoomReport (report.text());
        postNote ("Room Tone Analysis - what it did", (eq ? eqBlock (*eq) + "\n\nDETAILS\n" : std::string()) + report.text()
                                                      + "\nUndo (Cmd-Z) and Redo to hear the difference.");
    }
    if (then) then();
    });
}

void MainComponent::applyEffect (const Effect& fx, bool withTail, std::function<void()> then)
{
    auto* d = doc();
    if (d == nullptr || working) return;
    player.stop();
    const std::string name = fx.displayName();
    const double rate = d->sampleRate();
    // 1.0.2: the render works on its own copies (the effect and the audio), on a worker thread, while a progress
    // window shows; the edit itself is made back here, on the message thread
    std::shared_ptr<Effect> job (cloneEffect (fx));
    if (job == nullptr) return;
    struct Work
    {
        std::vector<Buffer> inputs, outputs;   // each range's audio (one: the selection or the file)
        std::vector<Selection> ranges;
    };
    auto work = std::make_shared<Work>();
    const bool several = d->hasSeveralRanges();
    Selection range;
    if (several)
    {
        work->ranges = d->selectedRanges();
        for (const auto& r : work->ranges) work->inputs.push_back (copyRange (d->audio(), r.start, r.length()));
    }
    else
    {
        range = d->rangeOrAll();
        if (range.length() <= 0) return;
        work->inputs.push_back (copyRange (d->audio(), range.start, range.length()));
    }
    auto progress = std::make_shared<RenderProgress>();
    const int mask = several ? (work->ranges.empty() ? -1 : work->ranges.front().channelMask) : range.channelMask;
    auto render = [job, work, rate, withTail, several, progress, mask]
    {
        timing ("render starts");
        const ScopedRenderProgress reporting (progress.get());
        // 1.0.4: a Noise Reduction with no captured profile gets its estimate here, behind the window
        if (needsNoiseProfile (*job))
        {
            progress->set (0, 0, "Estimating the noise profile");
            fillMissingNoiseProfiles (*job, work->inputs.front(), rate, mask);
        }
        for (size_t k = 0; k < work->inputs.size(); ++k)
        {
            if (several) progress->set ((int) k + 1, (int) work->inputs.size(), "range " + std::to_string (k + 1));
            work->outputs.push_back (renderEffect (*job, work->inputs[k], rate, several ? false : withTail));
        }
    };
    auto finish = [this, work, several, range, name, job, then, v = activeView(), sync = synchronousWork]
    {
        timing ("finish starts");
        if (activeView() != v || v == nullptr) { working = false; progressCard.finish(); return; }   // (can't happen while the card is up)
        auto* d = &v->document();
        if (several)
        {
            size_t k = 0;
            processRanges (*d, name, work->ranges, [&] (Buffer& b, int)
            {
                const Buffer& out = work->outputs[k++];
                for (int c = 0; c < b.numChannels(); ++c) b.copyIn (c, 0, out, c, 0, std::min (b.numFrames(), out.numFrames()));
            });
            showStatus (name + ": " + std::to_string ((int) work->ranges.size()) + " ranges");
        }
        else
        {
            const int64 len = range.length();
            Buffer out = std::move (work->outputs.front());
            const int64 tailLen = out.numFrames() - len;
            const int64 following = std::min (tailLen, d->numSamples() - range.end);   // audio after the selection the tail rings into
            const int channels = d->numChannels();
            // the tail is mixed into the audio that follows (and lengthens the file if it rings past the end)
            const Buffer after = copyRange (d->audio(), range.end, following);
            for (int c = 0; c < channels; ++c)
                out.addIn (c, (int) len, after, c, 0, (int) following);
            // channels outside a one-channel selection stay as they were
            if (! range.allChannels (channels) && range.channelMask != -1)
            {
                const Buffer original = copyRange (d->audio(), range.start, len + following);
                for (int c = 0; c < channels; ++c)
                {
                    if ((range.channelMask >> c) & 1) continue;
                    out.clear (c, 0, out.numFrames());
                    out.copyIn (c, 0, original, c, 0, original.numFrames());
                }
            }
            Selection after2 = d->selection;
            timing ("replace starts");
            d->replace (name, range.start, len + following, std::move (out), after2);
            timing ("replace done");
            showStatus (tailLen > 0 ? name + ": done, tail of " + fixed ((double) tailLen / d->sampleRate(), 1) + " s" : name + ": done");
        }
        {   // 1.0.9: what Breath Reduction did (alone, or as chain steps) - in Notes
            std::vector<const Effect*> breathSteps;
            if (auto* c = dynamic_cast<const EffectChain*> (job.get())) { for (const auto& st : c->steps()) if (st.on && st.effect->name() == "Breath Reduction") breathSteps.push_back (st.effect.get()); }
            else if (job->name() == "Breath Reduction") breathSteps.push_back (job.get());
            for (const auto* b : breathSteps)
            {
                const auto found = breathFindingsOf (*b);
                if (! found.measured) continue;
                const bool remove = b->get (0) >= 0.5f;
                postNote ("Breath Reduction - what it did", found.text (remove ? std::string ("replaced with room tone")
                                                                                : "reduced by " + std::to_string ((int) std::lround (b->get (1))) + " dB over room tone")
                                                            + "\nUndo (Cmd-Z) and Redo to hear the difference.");
            }
        }
        if (then) then();
        timing ("follow-up done");
        // 1.0.6 (the owner): the card stays - modal - until the new waveform has been drawn
        auto idle = [this]
        {
            working = false;
            auto next = std::move (whenIdle);
            whenIdle.clear();
            for (auto& f : next) f();
        };
        if (sync) { idle(); return; }   // (--snapshot: nothing is drawn until the picture)
        progressCard.finishWhen ([v] { return v->showsLatest(); }, [this, idle]
        {
            idle();
            timing ("card gone: the new waveform is drawn");
        });
    };
    working = true;
    if (synchronousWork) { render(); finish(); return; }
    progressCard.start ("Applying " + name, progress);
    std::thread ([render, finish, progress, alive = watch.handle()]
    {
        render();
        timing ("render done");
        progress->finished = true;
        ui::callAsync ([finish, alive]
        {
            if (auto t = alive.lock(); ! t || ! *t) return;
            finish();
        });
    }).detach();
}

void MainComponent::askTimeStretch (int mode)
{
    auto* d = doc();
    if (d == nullptr) return;
    const auto r = d->rangeOrAll();
    const std::string info = std::string (d->selection.hasRange() ? "The selection" : "The whole file") + " is " + formatTime (r.length(), d->sampleRate()) + " long.";
    const double last = settings.getDoubleValue ("stretchPercent", 100.0);
    dialogs::askStretch (info, mode, last, [this] (int how, double percent)
    {
        settings.setValue ("stretchPercent", percent);
        timeStretch (how, percent);
    });
}

void MainComponent::timeStretch (int how, double percent)
{
    auto* dd = doc();
    if (dd == nullptr) return;
    if (dd->hasSeveralRanges())
    {
        dialogs::showMessage ("Time Stretch", "Time Stretch and Change Speed work on one range at a time: click to keep just one.");
        return;
    }
    const auto range = dd->rangeOrAll();
    if (! range.allChannels (dd->numChannels()) && range.channelMask != -1)
    {
        dialogs::showMessage ("Time Stretch", "One channel can't be made longer or shorter than the other: select both channels.");
        return;
    }
    if (std::abs (percent - 100.0) < 1e-6 || range.length() <= 0) return;
    player.stop();
    const double rate = dd->sampleRate();
    const Buffer input = copyRange (dd->audio(), range.start, range.length());
    const int64 newLength = (int64) std::llround ((double) range.length() * percent / 100.0);
    Buffer out = how == 0 ? stretchAudio (input, rate, newLength, 0.0, false) : changeSpeed (input, rate, 100.0 / percent);
    const int64 outLength = out.numFrames();
    auto pct = fixed (percent, 2);   // "97.50" -> "97.5", "100.00" -> "100"
    while (pct.find ('.') != std::string::npos && (pct.back() == '0' || pct.back() == '.'))
    {
        const bool dot = pct.back() == '.';
        pct.pop_back();
        if (dot) break;
    }
    pct += " %";
    dd->replace ((how == 0 ? "Time Stretch " : "Change Speed ") + pct, range.start, range.length(), std::move (out),
                 { range.start, range.start + outLength, -1 }, true);   // markers inside stretch with it
    std::string msg = std::string (how == 0 ? "Time stretched to " : "Speed changed: length ") + pct + " (" + formatTime (outLength, rate) + ")";
    if (how == 1)
    {
        const double st = speedToSemitones (100.0 / percent);
        msg += ", pitch " + std::string (st >= 0 ? "+" : "") + fixed (st, 2) + " semitones";
    }
    showStatus (msg);
}

namespace
{
bool applyPresetByName (Effect& fx, UserPresets& user, const std::string& presetName)
{
    for (const auto& p : factoryPresets (fx.name())) if (p.name == presetName) { applyPreset (fx, p); return true; }
    for (const auto& p : user.forEffect (fx.name())) if (p.name == presetName) { applyPreset (fx, p); return true; }
    return false;
}

// "0=1000,3=6": parameter index = value
void applySettingsText (Effect& fx, const std::string& textIn)
{
    for (const auto& kv : text::split (textIn, ','))
    {
        const auto eq = kv.find ('=');
        if (eq == std::string::npos) continue;
        std::istringstream a (kv.substr (0, eq)), b (kv.substr (eq + 1));
        a.imbue (std::locale::classic()); b.imbue (std::locale::classic());
        int index = -1;
        float value = 0;
        if ((a >> index) && (b >> value)) fx.set (index, value);
    }
}
} // namespace

void MainComponent::applyEffectByName (const std::string& name, const std::string& settingsText, const std::string& presetName)
{
    auto fx = createEffect (name);
    if (fx == nullptr) return;
    useCapturedNoiseProfile (*fx);
    if (! presetName.empty() && ! applyPresetByName (*fx, userPresets, presetName)) showStatus ("No preset " + presetName);
    applySettingsText (*fx, settingsText);
    applyEffect (*fx, false);
}

eacp::Graphics::Image MainComponent::effectDialogImage (const std::string& name, const std::string& settingsText, const std::string& presetName)
{
    auto* d = doc();
    auto fx = std::shared_ptr<Effect> (createEffect (name));
    if (d == nullptr || fx == nullptr) return {};
    prepareNoiseProfile (*fx);
    applySettingsText (*fx, settingsText);
    EffectDialog dialog (fx, *d, player, true, &userPresets);
    if (! presetName.empty()) dialog.choosePreset (presetName);
    dialog.resized();
    if (const auto v = dialog.pluginViewSummary(); ! v.empty()) std::cout << "plug-in view: " << v << std::endl;
    return ui::renderImage (dialog);
}

// ------------------------------------------------------------------------------------------------ menus
std::vector<ui::Menu> MainComponent::menus()
{
    std::vector<ui::Menu> bar;
    auto menu = [this] (const char* title) { return ui::Menu (commands, title); };
    {
        auto m = menu ("File");
        m.add (cmd::open); m.add (cmd::recordNew); m.add (cmd::batch);
        ui::Menu recentMenu (commands);
        for (const auto& f : recent)
            if (fileExists (f)) recentMenu.addAction (f.filename().string(), [this, f] { openFiles ({ f }); });
        recentMenu.addSeparator();
        recentMenu.add (cmd::clearRecent);
        m.addSubMenu ("Open Recent", std::move (recentMenu), ! recent.empty());
        m.addSeparator();
        m.add (cmd::close); m.add (cmd::save); m.add (cmd::saveAs); m.add (cmd::revert);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Edit");
        m.add (cmd::undo); m.add (cmd::redo); m.addSeparator();
        m.add (cmd::cut); m.add (cmd::copy); m.add (cmd::paste); m.add (cmd::pasteNew); m.add (cmd::pasteMix); m.add (cmd::del); m.addSeparator();
        m.add (cmd::crop); m.add (cmd::silence); m.add (cmd::insertSilence); m.addSeparator();
        m.add (cmd::selectAll); m.add (cmd::selectNone);
        ui::Menu ch (commands);
        ch.add (cmd::selectBoth); ch.add (cmd::selectLeft); ch.add (cmd::selectRight);
        m.addSubMenu ("Channels to Edit", std::move (ch));
        m.addSeparator();
        m.add (cmd::snapToZero);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Process");
        m.add (cmd::gain); m.add (cmd::normalize); m.add (cmd::generate); m.addSeparator();
        m.add (cmd::fadeIn); m.add (cmd::fadeOut);
        m.addSubMenu ("Fade In Curve", fadeCurveMenu (true));
        m.addSubMenu ("Fade Out Curve", fadeCurveMenu (false));
        m.addSeparator();
        m.add (cmd::reverse); m.add (cmd::invert); m.add (cmd::dcOffset); m.addSeparator();
        m.add (cmd::resample);
        ui::Menu ch (commands);
        for (int id : { (int) cmd::toMono, (int) cmd::toStereo, (int) cmd::swapChannels, (int) cmd::leftOnly, (int) cmd::rightOnly }) ch.add (id);
        m.addSubMenu ("Channels", std::move (ch));
        bar.push_back (std::move (m));
    }
    {
        auto m = effectsMenu();
        m.addSeparator();
        m.add (cmd::repeatEffect);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Markers");
        m.add (cmd::addMarker); m.add (cmd::addRegion); m.addSeparator();
        m.add (cmd::prevMarker); m.add (cmd::nextMarker); m.addSeparator();
        m.add (cmd::markerList); m.add (cmd::exportRegions); m.addSeparator();
        m.add (cmd::clearMarkers);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Analyze");
        m.add (cmd::statistics); m.add (cmd::loudnessWindow); m.add (cmd::spectrumWindow);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("View");
        m.add (cmd::zoomIn); m.add (cmd::zoomOut); m.add (cmd::zoomSel); m.add (cmd::zoomFit); m.addSeparator();
        m.add (cmd::viewWaveform); m.add (cmd::viewSpectrogram); m.add (cmd::viewSplit);
        ui::Menu sp (commands);
        const auto& so = state.spectrogram;
        for (int order : { 10, 11, 12, 13 })
            sp.addAction ("FFT " + std::to_string (1 << order) + (order == 11 ? " (balanced)" : order < 11 ? " (sharper in time)" : " (sharper in pitch)"),
                          [this, order] { state.spectrogram.fftOrder = order; saveSettings(); for (auto& v : views) v->repaint(); }, true, so.fftOrder == order);
        sp.addSeparator();
        for (int fl : { -80, -100, -120 })
            sp.addAction ("Show down to " + std::to_string (fl) + " dB",
                          [this, fl] { state.spectrogram.floorDb = (float) fl; saveSettings(); for (auto& v : views) v->repaint(); }, true, (int) so.floorDb == fl);
        sp.addSeparator();
        sp.addAction ("Log frequency (music, voice)", [this] { state.spectrogram.logFrequency = true; saveSettings(); for (auto& v : views) v->repaint(); }, true, so.logFrequency);
        sp.addAction ("Linear frequency", [this] { state.spectrogram.logFrequency = false; saveSettings(); for (auto& v : views) v->repaint(); }, true, ! so.logFrequency);
        m.addSubMenu ("Spectrogram Settings", std::move (sp));
        m.addSeparator();
        m.add (cmd::unitTime); m.add (cmd::unitSamples);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Transport");
        m.add (cmd::playStop); m.add (cmd::playSelection); m.add (cmd::playFromStart); m.add (cmd::stop); m.addSeparator();
        m.add (cmd::loop); m.addSeparator();
        m.add (cmd::toStart); m.add (cmd::toEnd);
        bar.push_back (std::move (m));
    }
    {
        auto m = menu ("Window");
        m.add (cmd::nextTab); m.add (cmd::prevTab);
        if (! views.empty()) m.addSeparator();
        for (size_t i = 0; i < views.size(); ++i)
            m.addAction (views[i]->document().title(), [this, i] { selectTab ((int) i); }, true, (int) i == active);
        bar.push_back (std::move (m));
    }
    return bar;
}

// 0.35.0 (makeasound pilot): plays the active tab from its start for `seconds` on the current output (snapshots use
// the silent Zoom device: --setting audioOutputSystem=0 --setting outputDevice=ZoomAudioDevice), waiting on this
// thread (the stream's audio thread runs on its own), then reports how far it got and what the meters saw
std::string MainComponent::playCheck (double seconds)
{
    auto* v = activeView();
    if (v == nullptr) return "play check: no file open";
    auto& d = v->document();
    player.setDocument (&d);
    player.takeMeter();
    player.play (0, -1, false);
    std::this_thread::sleep_for (std::chrono::milliseconds ((int) (seconds * 1000.0)));
    const auto pos = player.position();
    player.stop();
    const auto m = player.takeMeter();
    auto db = [] (float g) { return g > 0.0f ? 20.0f * std::log10 (g) : -100.0f; };
    return "play check on " + output.currentName() + ": " + fixed ((double) pos / d.sampleRate(), 2) + " s of "
         + fixed (seconds, 2) + " s played; peak L " + fixed (db (m.peak[0]), 1) + " dB, R " + fixed (db (m.peak[1]), 1)
         + " dB; short-term " + fixed (m.shortTermLufs, 1) + " LUFS";
}
} // namespace wuv
