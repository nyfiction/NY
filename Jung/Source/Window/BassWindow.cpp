#include "BassWindow.h"
#include "JungWindow.h"
#include "Skin.h"
#include "../Bundle.h"
#include <eacp/Graphics/Graphics.h>
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr float margin = 24, rowY = 64, panelY = 86, notesY = panelY + BassPanel::panelHeight + 8;
    // "Bass Fretless Flats" -> "Fretless Flats": the heading says BASS already
    std::string withoutBass (std::string s) { return s.rfind ("Bass ", 0) == 0 ? s.substr (5) : s; }
    void place (kit::Component& c, float x, float y, float w, float h) { c.setBounds (Box { x, y, w, h }); }
}

BassWindow::BassWindow (JungEngine& engine, Edits& edits)
    : context (engine, edits),
      pan (context, id::bass::pan, "", true),
      level (context, id::bass::level, ""),
      mode (context, id::bass::mode, { "Synth", "Sample" }, false),
      bassPanel (context),
      notesPanel (context)
{
    context.dialogs = &dialogs;
    setSize (width, height);

    pan.setTooltip ("Pan: left to right");
    level.setTooltip ("Level: how loud the bass is");
    mode.getButton (0).setTooltip ("A synthesized bass");
    mode.getButton (1).setTooltip ("A recorded bass");
    for (auto* b : { &shareButton, &importButton })
        styleButton (*b);
    shareButton.setTooltip ("Take this bass to another Mac: one .jung file with its user samples; or import one (Jung's kits and presets too: their bass)");
    shareButton.onClick = [this] { showShareMenu(); };
    importButton.setTooltip ("Import a bass recording (one WAV of many notes): Jung finds, tunes and sorts the notes, "
                             "you play it from the keyboard, then it becomes a new bass kit");
    importButton.onClick = [this] { if (! importPanel->isVisible()) importPanel->open(); };
    bassKits.onChanged = [this] { bassPanel.refresh(); };
    for (auto* c : std::initializer_list<kit::Component*> { &pan, &level, &mode, &shareButton, &importButton, &bassKits.box, &bassKits.save,
                                                           &bassKits.remove, &bassPanel, &notesPanel, &logoButton, &guideButton })
        addAndMakeVisible (*c);

    importPanel = std::make_unique<ImportPanel> (context);
    importPanel->onBassChanged = [this] { bassKits.refresh(); bassPanel.refresh(); repaint(); };
    importPanel->onImported = [this] (const std::string& message, bool ok) { dialogs.message ("Import samples", message, ! ok); };
    tonePanel = std::make_unique<TonePanel> (context);
    tonePanel->onApplied = [this] { bassKits.refresh(); bassPanel.refresh(); };
    engine.rescanUserSamples();   // user samples another Jung saved meanwhile
    sampleViewer = std::make_unique<SampleViewer> (context);
    bassPanel.onImportAudio = importButton.onClick;
    bassPanel.onShowZones = [this] { sampleViewer->open (SampleManager::bassSlot); };
    bassPanel.onSuggestEq = [this] { tonePanel->open(); };
    logoButton.setTooltip ("About JungBass");
    logoButton.onClick = [this] { about.show(); about.grabKeyboardFocus(); };
    about.bassPlugin = true;
    tips.background = colours::panel;
    tips.border = colours::panelEdge;
    tips.textColour = colours::text;
    for (auto* c : std::initializer_list<kit::Component*> { importPanel.get(), tonePanel.get(), sampleViewer.get(), &about, &dialogs, &tips })
        addHidden (*c);

    resized();
    refreshNow();
}

BassWindow::~BassWindow() { stopTimer(); }

void BassWindow::startRefreshing()
{
    heardDelay = {};
    startTimerHz (30);
}

void BassWindow::timerCallback()
{
    constexpr double tickSeconds = (1000 / 30) * 0.001;
    showReading (Live::read (context.engine), context.engine.heardClock.secondsToWait (context.engine.getSampleRate(), tickSeconds));
}

void BassWindow::showReading (const Live& now, double waitSeconds, std::chrono::steady_clock::time_point at)
{
    context.live = heardDelay.push (now, waitSeconds, at);
    refreshAll();
}

void BassWindow::refreshNow()
{
    if (! isTimerRunning())
        context.live = Live::read (context.engine);
    refreshAll();
}

void BassWindow::refreshAll()
{
    auto& e = context.engine;
    const Live& live = context.live;
    const bool slow = ++ticks % 6 == 0;
    context.syncAll();
    bassPanel.refresh();
    notesPanel.refresh();

    bool dirty = false;
    if (auto name = withoutBass (bassSoundName (context)); name != soundName)
    {
        soundName = std::move (name);
        dirty = true;
    }
    if (live.bassNote >= 0)
        if (auto t = NotesPanel::keyName (live.bassNote - id::jungbass::keyToPitch) + "   " + std::to_string ((int) std::lround (440.0 * std::exp2 ((live.bassNote - 69) / 12.0))) + " Hz"; t != lastNote)
        {
            lastNote = std::move (t);
            dirty = true;
        }
    const float newLight = live.bassTriggers != lastTriggers ? 1.0f : light < 0.02f ? 0.0f : light * 0.8f;
    lastTriggers = live.bassTriggers;
    if (std::abs (newLight - light) > 0.01f)
    {
        light = newLight;
        dirty = true;
    }
    if (slow || ticks == 1)
    {
        if (const auto r = e.getLoadReport(); r != report)
        {
            report = r;
            dirty = true;
        }
        bassKits.refresh();
    }
    if (dirty)
        repaint();
}

void BassWindow::showShareMenu()
{
    kit::PopupMenu menu;
    menu.addItem (1, "Export this bass...");
    menu.addItem (2, "Import a bass, or the bass of a kit or preset...");
    menu.showUnder (shareButton, [this, alive = std::weak_ptr<bool> (aliveToken)] (int result)
    {
        if (alive.expired() || result == 0)
            return;
        if (result == 1)
        {
            auto name = withoutEdited (bassKits.box.getText());
            if (name.empty() || name[0] == '(')
                name = "My Bass";
            eacp::Apps::FileSaveOptions options;
            options.title = "Export bass";
            options.initialDirectory = jung::platform::utf8 (platform::desktopFolder());
            options.suggestedName = text::legalFileName (name) + bundle::extension;
            options.allowedExtensions = { "jung" };
            eacp::Apps::chooseSaveFileAsync (options, [this, alive] (const std::optional<std::string>& chosen)
            {
                if (alive.expired() || ! chosen)
                    return;
                const auto file = jung::platform::u8path (*chosen).replace_extension (bundle::extension);
                std::string error;
                if (context.engine.exportBundle (file, false, error))
                    dialogs.message ("JungBass", "Bass exported to " + jung::platform::utf8 (file) + ". Open it with SHARE > Import in JungBass or Jung on any Mac.");
                else
                    dialogs.message ("JungBass", "Could not export: " + error, true);
            });
            return;
        }
        eacp::Apps::FilePickerOptions options;
        options.title = "Import a bass";
        options.initialDirectory = jung::platform::utf8 (platform::desktopFolder());
        options.allowedExtensions = { "jung" };
        eacp::Apps::chooseFileAsync (options, [this, alive] (const std::optional<std::string>& chosen)
        {
            if (! alive.expired() && chosen)
                importBundleFrom (jung::platform::u8path (*chosen));
        });
    });
}

void BassWindow::importBundleFrom (const std::filesystem::path& file)
{
    std::string reportText, error;
    const bool ok = context.engine.importBundle (file, reportText, error);
    refreshNow();
    bassKits.refresh();
    dialogs.message ("JungBass", ok ? reportText : "Could not import: " + error, ! ok);
}

Box BassWindow::nameArea() const { return { margin, rowY, 350, 20 }; }

void BassWindow::mouseDown (const kit::Mouse& m)
{
    if (nameArea().contains (m.position))   // a click on the name plays it, as in Jung
        context.engine.previewVoice (SampleManager::bassSlot);
}

void BassWindow::mouseMove (const kit::Mouse& m)
{
    setMouseCursor (nameArea().contains (m.position) ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void BassWindow::mouseExit (const kit::Mouse&) { setMouseCursor (eacp::Graphics::MouseCursor::Default); }

void BassWindow::paint (Painter& g)
{
    auto& e = context.engine;
    skin::draw (g, getLocalBox(), skin::Layout::jungbass);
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
    g.setFont (font (30.0f, true));
    g.setColour (colours::accent);
    g.drawText ("JUNG", Box { margin + 52, 10, 120, 38 }, kit::Align::left, false);
    const float jungW = g.textWidth ("JUNG"), bassW = g.textWidth ("BASS");
    g.setColour (colours::bass);
    g.drawText ("BASS", Box { margin + 52 + jungW + 1, 10, 120, 38 }, kit::Align::left, false);
    g.setColour (colours::dimText);
    g.setFont (font (13.0f));
    g.drawText ("v" JUNG_VERSION, Box { margin + 52 + jungW + bassW + 8, 20, 70, 20 }, kit::Align::left, false);
    g.setFont (font (12.0f));
    g.drawText ("BASS KIT", Box { bassKits.box.getX() - 80, 20, 72, 18 }, kit::Align::right, false);
    g.drawText ("PAN", Box { pan.getX() - 50, 20, 46, 18 }, kit::Align::right, false);
    g.drawText ("LEVEL", Box { level.getX() - 60, 20, 56, 18 }, kit::Align::right, false);
    g.setFont (font (10.0f));
    g.drawText ("LAST NOTE", Box { 890, 14, 120, 12 }, kit::Align::centred, false);
    g.setColour (colours::accent);
    g.setFont (font (13.0f, true));
    g.drawText (lastNote.empty() ? "-" : lastNote, Box { 890, 27, 120, 17 }, kit::Align::centred, false);

    const Box lamp { margin, rowY + 5.0f, 10.0f, 10.0f };   // the bass's light: brighter at every note
    g.setColour (colours::bass.withAlpha (0.35f + 0.65f * light));
    g.fillRoundedRect (lamp, 3.0f);
    g.setColour (colours::bass);
    g.drawRoundedRect (lamp.reduced (0.5f), 3.0f, 1.0f);
    g.setFont (font (13.0f, true));
    g.drawText ("BASS   " + soundName, Box { margin + 18, rowY, 340, 20 }, kit::Align::left);

    const Box footer { margin + 26, height - 26, width - 2 * margin - 40, 18 };
    g.setFont (font (12.0f));
    g.setColour (report.empty() ? colours::dimText : colours::warning);
    if (! report.empty())
        g.drawText ("Song load: " + text::replaced (report, "\n", "  |  "), footer, kit::Align::left);
    else
        g.drawText ("Samples: " + (JungWindow::shownLibraryPath.empty() ? jung::platform::utf8 (e.getLibrary().getRoot()) : JungWindow::shownLibraryPath)
                        + "  (" + std::to_string (e.getLibrary().all().size()) + " files)", footer, kit::Align::left);
}

void BassWindow::resized()
{
    place (level, width - margin - 46, 8, 44, 44);
    place (pan, 1100, 8, 44, 44);
    place (bassKits.box, 390, 16, 290, 28);
    place (bassKits.save, 688, 16, 86, 28);
    place (bassKits.remove, 782, 16, 74, 28);
    place (importButton, width - margin - 120, rowY, 120, 20);
    place (shareButton, importButton.getX() - 8 - 70, rowY, 70, 20);
    place (mode, shareButton.getX() - 16 - 140, rowY, 140, 20);
    place (bassPanel, margin, panelY, width - 2 * margin, BassPanel::panelHeight);
    place (notesPanel, margin, notesY, width - 2 * margin, BassNotesPanel::panelHeight);
    place (logoButton, margin, 10, 280, 38);
    place (guideButton, margin, height - 28, 20, 20);
    for (auto* layer : std::initializer_list<kit::Component*> { sampleViewer.get(), importPanel.get(), tonePanel.get(), &about, &dialogs, &tips })
        if (layer != nullptr)
            layer->setBounds (Box { 0, 0, width, height });
}
} // namespace jung::window
