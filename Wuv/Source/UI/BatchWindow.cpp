#include "BatchWindow.h"
#include "Theme.h"
#include "Core/Text.h"
#include "Kit/FileDialogs.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace wuv
{
namespace
{
constexpr int width = 720, height = 600;
struct NormalizeChoice { const char* text; int mode; float target; };
const NormalizeChoice normalizeChoices[] = {
    { "Don't normalize", -1, 0.0f },
    { "Normalize peaks to -1 dBFS", 0, -1.0f },
    { "Loudness -14 LUFS (Spotify, YouTube)", 1, -14.0f },
    { "Loudness -16 LUFS (podcast, Apple Music)", 1, -16.0f },
    { "Loudness -19 LUFS (mono podcast)", 1, -19.0f },
    { "Loudness -23 LUFS (broadcast)", 1, -23.0f },
    { "RMS -20 dB (audiobook, ACX)", 2, -20.0f } };
struct FormatChoice { const char* text; FileKind kind; int bits; bool vbr; int kbps; };
const FormatChoice formatChoices[] = {
    { "WAV 24-bit", FileKind::wav, 24, false, 0 }, { "WAV 16-bit", FileKind::wav, 16, false, 0 },
    { "AIFF 24-bit", FileKind::aiff, 24, false, 0 }, { "FLAC 24-bit", FileKind::flac, 24, false, 0 },
    { "MP3 320 kbps", FileKind::mp3, 0, false, 320 }, { "MP3 VBR best (V0)", FileKind::mp3, 0, true, 0 },
    { "AAC 256 kbps (.m4a)", FileKind::aac, 0, false, 256 } };
std::filesystem::path musicFolder()
{
    const char* home = std::getenv ("HOME");
    return home != nullptr ? std::filesystem::path (home) / "Music" : std::filesystem::path();
}
}

// ------------------------------------------------------------------------------------------------ the file list
// Rows of 26 points on the lane colour with a 1-point border: the file's name on the left half, its state on the
// right. A click selects a row, Cmd-click adds or removes one, Shift-click a run; the wheel scrolls.
class BatchWindow::FileList : public ui::Component
{
public:
    explicit FileList (const std::vector<Item>& i) : items (i) {}
    static constexpr float rowHeight = 26.0f;
    std::set<int> selected;

    void update()
    {
        for (auto it = selected.begin(); it != selected.end();)
            it = *it >= (int) items.size() ? selected.erase (it) : std::next (it);
        scroll = std::clamp (scroll, 0.0f, maxScroll());
        repaint();
    }
    std::vector<int> selectedRows() const { return { selected.begin(), selected.end() }; }

    void paint (ui::Painter& g) override
    {
        g.setColour (colours::lane);
        g.fillRect (getLocalBox());
        g.save();
        g.clipTo (getLocalBox().reduced (1.0f));
        const float w = getWidth();
        for (int row = 0; row < (int) items.size(); ++row)
        {
            const float y = 1.0f + (float) row * rowHeight - scroll;
            if (y + rowHeight < 0.0f || y > getHeight()) continue;
            const auto& i = items[(size_t) row];
            g.setColour (selected.count (row) > 0 ? colours::buttonOn : (row % 2 == 0 ? colours::lane : colours::field));
            g.fillRect (1.0f, y, w - 2.0f, rowHeight);
            g.setFont (uiFont (13.0f));
            g.setColour (colours::text);
            g.drawText (i.file.filename().string(), ui::Box (11.0f, y, std::floor (w / 2) - 14.0f, rowHeight), ui::Align::left);
            g.setColour (i.ok ? colours::accentLight : text::startsWith (i.state, "failed") ? colours::danger : colours::muted);
            g.drawText (i.state, ui::Box (1.0f + std::floor (w / 2), y, std::floor (w / 2) - 10.0f, rowHeight), ui::Align::left);
        }
        g.restore();
        g.setColour (colours::border);
        g.drawRect (getLocalBox(), 1.0f);
    }
    void mouseDown (const ui::Mouse& e) override
    {
        const int row = (int) std::floor ((e.y() - 1.0f + scroll) / rowHeight);
        if (row < 0 || row >= (int) items.size()) { if (! e.mods.command && ! e.mods.shift) selected.clear(); repaint(); return; }
        if (e.mods.command) { if (! selected.erase (row)) selected.insert (row); }
        else if (e.mods.shift && ! selected.empty())
        {
            const int from = std::min (row, *selected.begin()), to = std::max (row, *selected.rbegin());
            for (int r = from; r <= to; ++r) selected.insert (r);
        }
        else { selected.clear(); selected.insert (row); }
        repaint();
    }
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const ui::Mouse& e) override
    {
        scroll = std::clamp (scroll - e.wheelY * (e.preciseWheel ? 1.0f : 3.0f), 0.0f, maxScroll());
        repaint();
    }

private:
    const std::vector<Item>& items;
    float scroll = 0.0f;
    float maxScroll() const { return std::max (0.0f, (float) items.size() * rowHeight + 2.0f - getHeight()); }
};

// ------------------------------------------------------------------------------------------------ the window
BatchWindow::BatchWindow (Settings& s, UserPresets& up) : settings (s), userPresets (up)
{
    list = std::make_unique<FileList> (items);
    chain.addItem ("No effects", 1);
    for (const auto& c : factoryChains()) chains.push_back (c);
    for (const auto& c : userPresets.chains()) chains.push_back (c);
    std::string group;
    for (size_t i = 0; i < chains.size(); ++i)
    {
        if (chains[i].group != group) { group = chains[i].group; chain.addSectionHeading (group); }
        chain.addItem (chains[i].name, (int) i + 2);
    }
    for (int i = 0; i < (int) std::size (normalizeChoices); ++i) normalize.addItem (normalizeChoices[i].text, i + 1);
    for (int i = 0; i < (int) std::size (formatChoices); ++i) format.addItem (formatChoices[i].text, i + 1);
    chain.setSelectedId (std::max (1, settings.getIntValue ("batchChain", 1)));
    if (chain.getSelectedId() == 0) chain.setSelectedId (1);
    normalize.setSelectedId (settings.getIntValue ("batchNormalize", 1));
    format.setSelectedId (settings.getIntValue ("batchFormat", 1));
    suffix.setText (settings.getValue ("batchSuffix", " (processed)"));
    folder = settings.getValue ("batchFolder", (musicFolder() / "Wuv Processed").string());
    for (auto* l : { &chainLabel, &normalizeLabel, &formatLabel, &folderLine, &suffixLabel, &summary })
    {
        l->setFont (uiFont (13.0f));
        l->setColour (colours::textSoft);
    }
    folderLine.setColour (colours::muted);
    summary.setColour (colours::muted);
    for (auto* c : std::initializer_list<ui::Component*> { list.get(), &chain, &normalize, &format, &chainLabel, &normalizeLabel, &formatLabel,
                                                           &folderLine, &suffixLabel, &summary, &suffix, &add, &remove, &clear, &changeFolder, &go, &close })
        addAndMakeVisible (*c);
    go.setColours (colours::accent, {}, ui::argb (0xff0d1013));
    add.onClick = [this]
    {
        ui::OpenSpec spec;
        spec.title = "Files to process";
        spec.startIn = settings.getValue ("lastFolder");
        spec.extensions = { "wav", "aif", "aiff", "flac", "mp3", "m4a", "aac", "caf", "ogg" };
        spec.multiple = true;
        ui::chooseToOpen (spec, [this, alive = watch.handle()] (std::vector<std::filesystem::path> chosen)
        {
            if (! alive.expired()) addFiles (chosen);
        });
    };
    remove.onClick = [this]
    {
        if (running) return;
        const auto rows = list->selectedRows();
        for (int i = (int) rows.size() - 1; i >= 0; --i) items.erase (items.begin() + rows[(size_t) i]);
        list->selected.clear();
        refresh();
    };
    clear.onClick = [this] { if (! running) { items.clear(); refresh(); } };
    changeFolder.onClick = [this]
    {
        ui::OpenSpec spec;
        spec.title = "Where to save the processed files";
        spec.startIn = folder;
        spec.folders = true;
        ui::chooseToOpen (spec, [this, alive = watch.handle()] (std::vector<std::filesystem::path> chosen)
        {
            if (alive.expired() || chosen.empty()) return;
            folder = chosen.front();
            settings.setValue ("batchFolder", folder.string());
            refresh();
        });
    };
    go.onClick = [this] { if (running) { running = false; stopTimer(); refresh(); } else start(); };
    close.onClick = [this] { running = false; stopTimer(); if (onClose) onClose(); };
    refresh();
    setSize (width, height);
}

BatchWindow::~BatchWindow()
{
    stopTimer();
}

void BatchWindow::addFiles (const std::vector<std::filesystem::path>& files)
{
    for (const auto& f : files)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file (f, ec) && std::none_of (items.begin(), items.end(), [&] (const Item& i) { return i.file == f; }))
            items.push_back ({ f, "waiting", false });
    }
    refresh();
}

BatchSettings BatchWindow::settingsFromUi() const
{
    BatchSettings s;
    const int c = chain.getSelectedId() - 2;
    if (c >= 0 && c < (int) chains.size()) s.chain = chains[(size_t) c];
    const auto& n = normalizeChoices[std::clamp (normalize.getSelectedId() - 1, 0, (int) std::size (normalizeChoices) - 1)];
    s.normalizeMode = n.mode;
    s.normalizeTarget = n.target;
    const auto& f = formatChoices[std::clamp (format.getSelectedId() - 1, 0, (int) std::size (formatChoices) - 1)];
    s.save.kind = f.kind;
    if (f.bits > 0) s.save.bitsPerSample = f.bits;
    s.save.mp3Vbr = f.vbr;
    s.save.mp3VbrQuality = 0;
    if (f.kind == FileKind::mp3 && ! f.vbr) s.save.mp3Bitrate = f.kbps;
    if (f.kind == FileKind::aac) s.save.aacBitrate = f.kbps;
    s.folder = folder;
    s.suffix = suffix.getText();
    return s;
}

void BatchWindow::start()
{
    if (items.empty()) return;
    settings.setValue ("batchChain", chain.getSelectedId());
    settings.setValue ("batchNormalize", normalize.getSelectedId());
    settings.setValue ("batchFormat", format.getSelectedId());
    settings.setValue ("batchSuffix", suffix.getText());
    for (auto& i : items) { i.state = "waiting"; i.ok = false; }
    next = 0;
    running = true;
    refresh();
    startTimer (30);
}

void BatchWindow::timerCallback()
{
    if (! running || next >= items.size())
    {
        stopTimer();
        running = false;
        refresh();
        return;
    }
    auto& item = items[next];
    item.state = "processing...";
    list->repaint();
    const auto r = processFile (item.file, settingsFromUi(), &userPresets);
    item.ok = r.error.empty();
    item.state = item.ok ? "\xe2\x9c\x93 " + r.written.filename().string()
                               + (std::isfinite (r.lufsAfter) ? "  (" + text::fixed (r.lufsAfter, 1) + " LUFS)" : std::string())
                         : "failed: " + r.error;
    ++next;
    refresh();
}

void BatchWindow::refresh()
{
    list->update();
    int done = 0, failed = 0;
    for (const auto& i : items) { if (i.ok) ++done; else if (text::startsWith (i.state, "failed")) ++failed; }
    folderLine.setText ("Saved in " + folder.string() + "  (the originals are never changed)");
    summary.setText (items.empty() ? std::string ("Add files to process: they all get the same effects, then normalizing, in one format.")
                     : std::to_string ((int) items.size()) + " files" + (done + failed > 0 ? ", " + std::to_string (done) + " done" + (failed > 0 ? ", " + std::to_string (failed) + " failed" : std::string()) : std::string())
                       + (running ? " - working..." : ""));
    go.setButtonText (running ? "Stop" : "Start");
    go.setEnabled (! items.empty());
    for (auto* c : std::initializer_list<ui::Component*> { &chain, &normalize, &format, &suffix, &add, &remove, &clear, &changeFolder })
        c->setEnabled (! running);
}

void BatchWindow::paint (ui::Painter& g)
{
    g.fillAll (colours::window);
    g.setColour (colours::line);
    g.drawHorizontalLine (getHeight() - 58, 0.0f, getWidth());
    g.setColour (colours::panel);
    g.fillRect (getLocalBox().removeFromBottom (57));
}

void BatchWindow::resized()
{
    auto r = getLocalBox().reduced (18, 14);
    auto buttons = r.removeFromTop (30);
    add.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (8);
    remove.setBounds (buttons.removeFromLeft (84));
    buttons.removeFromLeft (8);
    clear.setBounds (buttons.removeFromLeft (70));
    r.removeFromTop (8);
    list->setBounds (r.removeFromTop (230));
    r.removeFromTop (6);
    summary.setBounds (r.removeFromTop (22));
    r.removeFromTop (8);
    auto line = [&] (ui::Label& l, ui::Component& c)
    {
        auto row = r.removeFromTop (30);
        l.setBounds (row.removeFromLeft (120));
        c.setBounds (row.removeFromLeft (360));
        r.removeFromTop (8);
    };
    line (chainLabel, chain);
    line (normalizeLabel, normalize);
    line (formatLabel, format);
    line (suffixLabel, suffix);
    auto frow = r.removeFromTop (28);
    changeFolder.setBounds (frow.removeFromRight (90).reduced (0, 1));
    folderLine.setBounds (frow);
    auto footer = getLocalBox().removeFromBottom (57).reduced (18, 12);
    go.setBounds (footer.removeFromLeft (120));
    close.setBounds (footer.removeFromRight (90));
}
} // namespace wuv
