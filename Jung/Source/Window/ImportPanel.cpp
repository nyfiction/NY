#include "ImportPanel.h"
#include <eacp/Core/App/App.h>
#include "../Text.h"

#include <eacp/GPUWidgets/Path/PathStroker.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr float boxW = 660.0f, boxH = 470.0f;

    std::string lower (std::string s)
    {
        for (auto& c : s)
            c = (char) std::tolower ((unsigned char) c);
        return s;
    }

    std::string trimmed (const std::string& s)
    {
        const auto first = s.find_first_not_of (" \t\r\n");
        if (first == std::string::npos)
            return {};
        return s.substr (first, s.find_last_not_of (" \t\r\n") - first + 1);
    }

    std::string joinLines (const std::vector<std::string>& lines)
    {
        std::string out;
        for (size_t i = 0; i < lines.size(); ++i)
            out += (i > 0 ? "\n" : "") + lines[i];
        return out;
    }

    // A file this panel takes: audio, or a Sample Cutter zone file (.json)
    bool isImportable (const std::filesystem::path& f)
    {
        const auto ext = lower (jung::platform::utf8 (f.extension()));
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".json";
    }
}

// The summary: wrapped lines in a dark box, scrolled with the wheel or the trackpad.
struct ImportPanel::TextView final : kit::Component
{
    std::string text;
    float scroll = 0.0f, contentHeight = 0.0f;

    void setText (std::string t)
    {
        text = std::move (t);
        scroll = 0.0f;
        repaint();
    }
    float visibleHeight() const { return getHeight() - 10.0f; }
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const kit::Mouse& m) override
    {
        const float step = (m.preciseWheel ? m.wheelY : m.wheelY * 40.0f) / kit::designScale();
        scroll = std::clamp (scroll - step, 0.0f, std::max (0.0f, contentHeight - visibleHeight()));
        repaint();
    }
    void paint (Painter& g) override
    {
        const auto r = getLocalBox();
        g.setColour (colours::control);
        g.fillRect (r);
        const Box inner = r.reduced (5.0f);
        g.save();
        g.clipTo (inner);
        g.setColour (colours::text);
        g.setFont (font (13.0f));
        contentHeight = g.drawWrapped (text, Box { inner.x, inner.y - scroll, inner.w - 8.0f, 100000.0f });
        g.restore();
        if (contentHeight > visibleHeight())
        {
            const float track = visibleHeight(), thumb = std::max (20.0f, track * track / contentHeight);
            const float y = inner.y + (track - thumb) * scroll / std::max (1.0f, contentHeight - track);
            g.setColour (colours::dimText.withAlpha (0.5f));
            g.fillRoundedRect (Box { r.getRight() - 8.0f, y, 5.0f, thumb }, 2.5f);
        }
        g.setColour (colours::panelEdge);
        g.drawRect (r, 1.0f);
    }
};

ImportPanel::ImportPanel (Context& c) : context (c), detailText (std::make_unique<TextView>())
{
    setWantsKeyboardFocus (true);
    chooseButton.onClick = [this]
    {
        eacp::Apps::FilePickerOptions options;   // 1.1.2: eacp's panel, modeless (Logic keeps running)
        options.title = "Import a bass recording (a WAV of many notes)";
        options.initialDirectory = jung::platform::utf8 (platform::musicFolder());
        options.allowedExtensions = { "wav", "aif", "aiff", "flac", "json" };   // + Sample Cutter zone files
        eacp::Apps::chooseFileAsync (options, [alive = watch.handle(), this] (const std::optional<std::string>& chosen)
        {
            if (auto token = alive.lock(); token && *token && chosen && std::filesystem::is_regular_file (jung::platform::u8path (*chosen)))
                load (jung::platform::u8path (*chosen));
        });
    };
    importButton.onClick = [this] { doImport(); };
    cancelButton.onClick = [this] { close(); };
    for (auto* b : { &chooseButton, &importButton, &cancelButton })
        styleButton (*b);
    nameLabel.setColour (colours::accent);
    nameLabel.setFont (font (12.0f, true));
    nameEditor.setTooltip ("The name of the new bass kit and its sample");
    nameEditor.setFont (font (14.0f));
    for (auto* child : std::initializer_list<kit::Component*> { &chooseButton, &importButton, &cancelButton, &nameLabel, &nameEditor, detailText.get() })
        addAndMakeVisible (*child);
    updateControls();
}

ImportPanel::~ImportPanel()
{
    stopWorker();
    context.engine.endImportPreview (false);
}

std::string ImportPanel::getSummaryText() const { return detailText->text; }

Box ImportPanel::box() const
{
    const float h = std::min (boxH, getHeight() - 16.0f);   // (JungBass's window is lower)
    return { std::floor ((getWidth() - boxW) / 2.0f), std::floor ((getHeight() - h) / 2.0f), boxW, h };
}

Box ImportPanel::dropArea() const { return box().reduced (20.0f).withTrimmedTop (44.0f).withHeight (90.0f); }

void ImportPanel::resized()
{
    const auto b = box().reduced (20.0f);
    const auto drop = dropArea();
    chooseButton.setBounds (Box { drop.getRight() - 130.0f, drop.getBottom() - 34.0f, 120.0f, 24.0f });
    detailText->setBounds (Box { b.x, drop.getBottom() + 12.0f, b.w, b.getBottom() - drop.getBottom() - 12.0f - 46.0f });
    const float y = b.getBottom() - 30.0f;
    nameLabel.setBounds (Box { b.x + 5.0f, y, 45.0f, 30.0f });   // (the caption sits 5 in, as it always has)
    nameEditor.setBounds (Box { b.x + 52.0f, y + 2.0f, 300.0f, 26.0f });
    cancelButton.setBounds (Box { b.getRight() - 90.0f, y + 2.0f, 90.0f, 26.0f });
    importButton.setBounds (Box { b.getRight() - 90.0f - 98.0f, y + 2.0f, 90.0f, 26.0f });
}

void ImportPanel::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto r = box();
    g.setColour (colours::panel);
    g.fillRoundedRect (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (colours::accent);
    g.setFont (font (15.0f, true));
    g.drawText ("IMPORT SAMPLES  -  a bass recording", r.reduced (20.0f).withHeight (30.0f), kit::Align::left);

    const auto d = dropArea();
    g.setColour (dragging ? colours::accent.withAlpha (0.18f) : colours::control);
    g.fillRoundedRect (d, 6.0f);
    g.setColour (dragging ? colours::accent : colours::panelEdge);
    {
        kit::PathBuilder outline;
        outline.addRoundedRect (d.reduced (1.0f), 6.0f);
        eacp::GPUWidgets::DashPattern dash;
        dash.lengths = { 6.0f, 4.0f };
        g.strokePath (eacp::GPUWidgets::dashPath (outline, dash), 1.5f, false);
    }
    g.setFont (font (14.0f));
    const auto area = d.reduced (14.0f, 10.0f).withTrimmedRight (140.0f);
    const auto name = jung::platform::utf8 (file.filename());
    std::string line1, line2;
    switch (stage)
    {
        case Stage::empty:
            line1 = "Drag a recording here: one WAV with many notes";
            line2 = "(each note long, a few short, with vibrato, slides, double stops...)";
            break;
        case Stage::analysing:
            line1 = "Analysing " + name + "...  " + std::to_string ((int) std::lround (progress.load() * 100.0f)) + " %";
            line2 = "Finding the notes, their pitch and kind (as Sample Cutter does)";
            break;
        case Stage::ready:
            line1 = name;
            line2 = "Play your keyboard to hear it. Import saves it as a sample and a new bass kit.";
            break;
        case Stage::failed:
            line1 = "Could not use " + name;
            line2 = error;
            break;
    }
    const float half = std::floor (area.h / 2.0f);
    g.setColour (stage == Stage::failed ? colours::warning : colours::text);
    g.drawText (line1, area.withHeight (half), kit::Align::bottomLeft);
    g.setColour (colours::dimText);
    const auto below = area.withTrimmedTop (half);   // at most two lines
    g.save();
    g.clipTo (below);
    g.drawWrapped (line2, below);
    g.restore();
}

void ImportPanel::mouseDown (const kit::Mouse& m)
{
    if (! box().contains (m.position))
        close();
}

bool ImportPanel::keyPressed (const kit::Key& k)
{
    if (k.key == kit::Key::escape)
    {
        close();
        return true;
    }
    return false;
}

bool ImportPanel::isInterestedInFileDrop (const eacp::Vector<std::string>& files)
{
    return files.size() == 1 && isImportable (jung::platform::u8path (files[0]));
}

void ImportPanel::filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point)
{
    dragging = false;
    repaint();
    if (! files.empty())
        load (jung::platform::u8path (files[0]));
}

void ImportPanel::open()
{
    stage = Stage::empty;
    recording.reset();
    nameEditor.setText ({});
    detailText->setText ({});
    updateControls();
    setVisible (true);
    toFront();
    grabKeyboardFocus();
}

void ImportPanel::close()
{
    stopWorker();
    const bool was = context.engine.isImportPreviewing();
    context.engine.endImportPreview (false);
    recording.reset();
    stage = Stage::empty;
    setVisible (false);
    if (was && onBassChanged)
        onBassChanged();
}

void ImportPanel::stopWorker()
{
    stopTimer();
    cancel.store (true);
    if (worker.joinable())
        worker.join();   // the analysis checks `cancel` as it goes: this is quick
    cancel.store (false);
}

void ImportPanel::load (const std::filesystem::path& f)
{
    auto& engine = context.engine;
    // A zone file from the Sample Cutter app ("... Multi.json" with its WAV): taken as it is, no analysis (0.89.0)
    if (std::filesystem::path json, wav; importer::isZonePair (f, json, wav))
    {
        std::string id, err;
        std::vector<std::string> lines;
        bool ok = importer::importZonePair (f, engine.getLibrary().getUserRoot(), id, lines, err);
        if (ok)
        {
            engine.endImportPreview (false);
            engine.rescanUserSamples();
            const auto kit = engine.createBassKitFromSample (id, jung::platform::utf8 (wav.stem()), err);
            ok = ! kit.empty();
        }
        if (ok)
            setVisible (false);
        if (onBassChanged)
            onBassChanged();
        if (onImported)
            onImported (ok ? joinLines (lines) + "\nA new bass kit, now playing." : "Could not import: " + err, ok);
        return;
    }

    stopWorker();
    engine.endImportPreview (false);
    recording.reset();
    file = f;
    error.clear();
    progress.store (0.0f);
    stage = Stage::analysing;
    detailText->setText ({});
    updateControls();
    const int gen = ++generation;
    // Its result is handed back on the message thread (the panel may be gone by then: the watch; or a newer file chosen).
    auto back = [alive = watch.handle(), this, gen] (std::shared_ptr<std::unique_ptr<importer::BassRecording>> rec, std::string err)
    {
        if (auto token = alive.lock(); token && *token && generation == gen)
            showResult (std::move (*rec), err);
    };
    // The analysis off the message thread.
    worker = std::thread ([this, f, back]
    {
        auto rec = std::make_unique<importer::BassRecording>();
        std::string errText;
        const bool ok = importer::analyseBassRecording (f, *rec, errText, [this] (float x)
        {
            progress.store (x);
            return ! cancel.load();
        });
        if (cancel.load())
            return;
        auto shared = std::make_shared<std::unique_ptr<importer::BassRecording>> (ok ? std::move (rec) : nullptr);
        kit::callAsync ([back, shared, errText] { back (shared, errText); });
    });
    startTimerHz (8);
}

bool ImportPanel::loadNow (const std::filesystem::path& f, std::string& err)
{
    stopWorker();
    file = f;
    auto rec = std::make_unique<importer::BassRecording>();
    const bool ok = importer::analyseBassRecording (f, *rec, err);
    showResult (ok ? std::move (rec) : nullptr, err);
    return ok;
}

void ImportPanel::showResult (std::unique_ptr<importer::BassRecording> rec, const std::string& err)
{
    if (worker.joinable())
        worker.join();   // it has handed its result over: it is ending
    stopTimer();
    recording = std::move (rec);
    error = err;
    stage = recording != nullptr ? Stage::ready : Stage::failed;
    std::vector<std::string> lines;
    if (recording != nullptr)
    {
        lines = recording->summary;
        if (! recording->warnings.empty())
        {
            lines.push_back ({});
            lines.push_back ("Warnings (held notes there use the nearest other take; re-record them if you like):");
            for (const auto& w : recording->warnings)
                lines.push_back ("  " + w);
        }
        if (! recording->leftOut.empty())
        {
            lines.push_back ({});
            for (const auto& l : recording->leftOut)
                lines.push_back (l);
        }
        auto name = jung::platform::utf8 (file.stem());
        if (name.size() >= 8 && lower (name.substr (name.size() - 8)) == " samples")
            name.resize (name.size() - 8);
        nameEditor.setText (name, false);
        context.engine.beginImportPreview (importer::sampleDataOf (*recording, "import-preview"));
        if (onBassChanged)
            onBassChanged();
    }
    detailText->setText (joinLines (lines));
    updateControls();
    repaint();
}

void ImportPanel::updateControls()
{
    importButton.setEnabled (stage == Stage::ready);
    nameEditor.setEnabled (stage == Stage::ready);
    chooseButton.setEnabled (stage != Stage::analysing);
}

bool ImportPanel::importNow (const std::string& name, std::string& id, std::string& err)
{
    if (recording == nullptr)
    {
        err = "nothing to import";
        return false;
    }
    auto& engine = context.engine;
    const auto clean = ! trimmed (name).empty() ? trimmed (name) : jung::platform::utf8 (file.stem());
    std::string sampleId;
    if (! importer::writeBassRecording (*recording, clean, engine.getLibrary().getUserRoot(), sampleId, err))
        return false;
    engine.rescanUserSamples();
    engine.endImportPreview (true);
    err.clear();
    id = engine.createBassKitFromSample (sampleId, clean, err);
    if (id.empty())
        return false;
    recording.reset();
    stage = Stage::empty;
    if (onBassChanged)
        onBassChanged();
    return true;
}

void ImportPanel::doImport()
{
    std::string id, err;
    const auto name = nameEditor.getText();
    const int zones = recording != nullptr ? recording->zones.zones() : 0;
    const bool ok = importNow (name, id, err);
    if (ok)
        setVisible (false);
    if (onImported)
        onImported (ok ? "\"" + trimmed (name) + "\": " + std::to_string (zones) + " takes, saved as a user sample and a new bass kit (now playing)."
                       : "Could not import: " + err,
                    ok);
}
} // namespace jung::window
