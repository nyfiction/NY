#include "MainComponent.h"
#include "Metal.h"
#include "Core/Arrange.h"
#include "Core/FrameRates.h"
#include "Core/Geometry.h"
#include "Core/Naming.h"
#include "Core/Windows.h"
#include "MacWindow.h"
#include "Core/ProjectFile.h"
#include "Kit/FileDialogs.h"
#include <iostream>
#include <chrono>
#include <cmath>

namespace wuvi
{
namespace
{
constexpr float bottomH = 210, headerH = 48, gapY = 12;
// the line above the bottom bar: WHOLE PROJECT (0.3.0: the sound, the mixer and Look are the same in every shot)
constexpr float projectLabelH = 22;
constexpr float recordW = 150, recordH = 42, shotW = 42, healthW = 106, timeW = 118, countW = 70;

std::string clock (double s)
{
    const int t = (int) std::floor (s);
    char b[32];
    std::snprintf (b, sizeof b, "%02d:%02d:%02d", t / 3600, (t / 60) % 60, t % 60);
    return b;
}
double now() { return ui::milliseconds() / 1000.0; }
} // namespace

MainComponent::MainComponent (ui::Commands& c, std::filesystem::path projectFile, bool save)
    : commands (c), eng (Engine::create()), file (std::move (projectFile)), autosave (save),
      top (*this), list (*this), shotView (*this), sources (*this, SourcesPanel::Kind::sounds), layouts (*this), pictures (*this, SourcesPanel::Kind::pictures), mixer (*this), galleryView (*this),
      sourceDialog (*this), shotDialogView (*this)
{
    proj = projectfile::starter();
    if (! file.empty() && std::filesystem::exists (file))
    {
        std::string error;
        Project loaded;
        if (projectfile::load (file, loaded, error)) proj = std::move (loaded);
        else note = "The project couldn't be read (" + error + "): a new one was started";
    }
    if (! proj.shots.empty()) current = proj.shots.front().id;

    streamButton.onClick = [this] { pressStream(); };
    addAndMakeVisible (streamButton);
    shotButton.onClick = [this] { screenshot(); };
    shotButton.setTooltip ("Screenshot: saves the shot shown as a picture (PNG, at the shot's size) in the recordings folder");
    addAndMakeVisible (shotButton);
    addChildComponent (streamHealth);
    streamHealth.setVisible (false);
    chatButton.onClick = [this] { chatWanted = ! chat.isVisible(); showChat (chatWanted); };
    chatButton.setTooltip ("Shows or hides the stream's chat beside the shot");
    addChildComponent (chatButton);
    chatButton.setVisible (false);
    shotView.addChildComponent (chat);
    chat.onChannel = [this] (const std::string& c)
    {
        // (kept for the next stream; a link is only this one's)
        if (streaming::chatPlace (chatService, c).kind != streaming::ChatPlace::Kind::youtubeVideo) streamDialog.keepChannel (chatPreset, c);
    };
    chat.setVisible (false);
    streamDialog.onStart = [this] (const streaming::Preset& p, const std::string& key, std::string& error) { return startStream (p, key, error); };
    streamDialog.onStop = [this] { stopStream(); };
    record.onClick = [this] { toggleRecord(); };
    record.setTooltip ("Records every active shot, each into its own file (Cmd-R)");
    addAndMakeVisible (record);
    time.setFont (ui::monoFont (20));
    time.setText ("00:00:00");
    time.setColour (colours::led);
    time.setJustification (ui::Align::centred);
    addAndMakeVisible (time);
    count.setColour (colours::muted);
    count.setFont (uiFont (13));
    count.setJustification (ui::Align::right);
    addAndMakeVisible (count);
    addAndMakeVisible (top);
    addAndMakeVisible (list);
    for (auto* b : { &tabShot, &tabGallery })
    {
        b->setFont (uiFont (12, true));
        addAndMakeVisible (*b);
    }
    tabShot.setConnectedEdges (ui::TextButton::right);
    tabGallery.setConnectedEdges (ui::TextButton::left);
    tabShot.onClick = [this] { showGallery (false); };
    tabGallery.onClick = [this] { showGallery (true); };
    tabShot.setTooltip ("One shot: its picture, sources and mixer (Cmd-1)");
    tabGallery.setTooltip ("Every active shot at once (Cmd-2)");
    addAndMakeVisible (shotView);
    addAndMakeVisible (sources);
    addAndMakeVisible (layouts);
    addAndMakeVisible (pictures);
    addAndMakeVisible (mixer);
    addAndMakeVisible (leftDivider);
    addAndMakeVisible (rightDivider);
    // dragging the gaps: the Sources panel's right edge, the Look panel's left edge; saved with the project
    leftDivider.onStart = [this] { widthAtDrag = proj.settings.sourcesWidth; };
    leftDivider.onDrag = [this] (float dx) { proj.settings.sourcesWidth = widthAtDrag + dx; resized(); };
    rightDivider.onStart = [this] { widthAtDrag = proj.settings.lookWidth; };
    rightDivider.onDrag = [this] (float dx) { proj.settings.lookWidth = widthAtDrag - dx; resized(); };
    for (auto* d : { &leftDivider, &rightDivider })
    {
        d->onEnd = [this] { changed (false); };
        d->setTooltip ("Drag to resize the panels");
    }
    addChildComponent (galleryView);
    addAndMakeVisible (lookPanel);
    // the layer dialog: in the window (it opens over the shots list, at the picture's left), under the other dialogs
    addChildComponent (shotView.layerDialog());
    shotView.layerDialog().setVisible (false);
    shotView.onPlaceDialog = [this] { placeLayerDialog(); };
    shotView.layerDialog().onMoved = [this] { updateOwnCover(); };
    addChildComponent (sourceDialog);
    addChildComponent (shotDialogView);
    addChildComponent (streamDialog);
    addChildComponent (credits);      // (under the quit question)
    addChildComponent (quitDialog);
    quitDialog.onStopAndQuit = [this] { stopAndQuit(); };
    shotView.addChildComponent (textPanel);   // (over the picture, as the layer dialog is)
    shotView.addChildComponent (colourPicker);
    colourPicker.setVisible (false);
    textPanel.onTextColourPicker = [this] { showColourPicker (false); };
    textPanel.onBackgroundPicker = [this] { showColourPicker (true); };
    textPanel.onDone = [this] { endTextEditing(); };
    textEditor.onSelectionChange = [this] { textPanel.showSelection(); };
    textEditor.onEscape = [this] { endTextEditing(); };
    textEditor.onTextChange = [this] { textTyped(); };
    // (the kit's addChildComponent doesn't hide: say so)
    galleryView.setVisible (false);
    sourceDialog.setVisible (false);
    shotDialogView.setVisible (false);
    streamDialog.setVisible (false);
    quitDialog.setVisible (false);
    credits.setVisible (false);
    textPanel.setVisible (false);
    updateRates();
    syncEngine();
    refreshAll();
    startTimerHz (60);   // (60: a new picture shown up to 16 ms sooner - Disco's lag, 2026-12-14; the rest runs at 30)
}

MainComponent::~MainComponent()
{
    stopTimer();
    if (saveAt > 0) save();
}

// ------------------------------------------------------------------------------------------ the App
Shot* MainComponent::currentShot()
{
    if (auto* s = proj.findShot (current)) return s;
    if (proj.shots.empty()) return nullptr;
    current = proj.shots.front().id;
    return &proj.shots.front();
}

// ------------------------------------------------------------------------------------------ text elements
std::pair<int, int> MainComponent::textSize (const VideoSource& v)
{
    return eng->textSize (v.richText.empty() ? defaultTitleRtf() : v.richText, v.font);
}

double MainComponent::shotScale()
{
    auto* s = currentShot();
    return s != nullptr && s->width > 0 ? shotView.pictureBox().w / s->width : 1.0;
}

ui::Box MainComponent::shotToWindow (const Layer& l)
{
    const auto pic = shotView.pictureBox();
    const double k = shotScale();
    return { (float) (shotView.getX() + pic.x + l.x * k), (float) (shotView.getY() + pic.y + l.y * k),
             (float) (l.w * k), (float) (l.h * k) };
}

void MainComponent::editText (const std::string& id)
{
    endTextEditing();
    // the shot holding it, shown
    for (auto& s : proj.shots)
        if (s.findVideo (id) != nullptr && s.id != current) selectShot (s.id);
    if (gallery) showGallery (false);
    auto* shot = currentShot();
    auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
    if (v == nullptr || v->kind != VideoKind::text) return;
    editingText = id;
    lastSize = { getWidth(), getHeight() };   // (only a real change of size ends writing)
    const auto box = shotToWindow (v->layer);
    const double k = shotScale() * (v->nativeW > 0 ? v->layer.w / v->nativeW : 1.0);   // window points per text pixel
    textEditor.begin (v->richText.empty() ? defaultTitleRtf() : v->richText, v->font.empty() ? defaultTitleFont() : v->font,
                      box.x, box.y, box.w, box.h, k);
    // the panel above the text (below it when there's no room), in the shot view
    const float bx = box.x - shotView.getX(), by = box.y - shotView.getY();
    float y = by - TextPanel::height - 10;
    if (y < 6) y = by + box.h + 10;
    const float x = std::clamp (bx, 6.f, std::max (6.f, shotView.getWidth() - TextPanel::width - 6));
    textPanel.setBounds (x, std::clamp (y, 6.f, std::max (6.f, shotView.getHeight() - TextPanel::height - 6)), TextPanel::width, TextPanel::height);
    textPanel.setFamily (v->font.empty() ? defaultTitleFont() : v->font);
    textPanel.setBackground (parseColour (v->textBackground));
    if (const auto bg = parseColour (v->textBackground)) textEditor.setBackdrop (true, bg->r, bg->g, bg->b, bg->a);
    textPanel.showSelection();
    textPanel.setVisible (true);
    textPanel.toFront();
    message ("Writing " + v->name + ": select letters to make them bold, italic or another size. Done: Escape.");
}

// The colour picker under the text panel: for the selected letters, or the text's background (None allowed)
void MainComponent::showColourPicker (bool background)
{
    auto* shot = currentShot();
    auto* v = shot != nullptr ? shot->findVideo (editingText) : nullptr;
    if (v == nullptr) return;
    const auto p = textPanel.getBox();
    float y = p.getBottom() + 6;
    if (y + ColourPicker::height > shotView.getHeight() - 6) y = p.y - ColourPicker::height - 6;
    const auto anchor = background ? textPanel.backgroundBox() : textPanel.textColourBox();
    const float x = std::clamp (p.x + anchor.x - 20, 6.f, std::max (6.f, shotView.getWidth() - ColourPicker::width - 6));
    colourPicker.setBounds (x, std::max (6.f, y), ColourPicker::width, ColourPicker::height);
    const std::string id = editingText;
    if (background)
    {
        colourPicker.onChange = [this, id] (std::optional<Rgba> c)
        {
            for (auto& s : proj.shots)
                if (auto* t = s.findVideo (id)) t->textBackground = c ? toHex (*c) : std::string();
            textPanel.setBackground (c);
            textEditor.setBackdrop (c.has_value(), c ? c->r : 0, c ? c->g : 0, c ? c->b : 0, c ? c->a : 1);
            changed (false);
        };
        colourPicker.show (parseColour (v->textBackground), true);
    }
    else
    {
        colourPicker.onChange = [this] (std::optional<Rgba> c)
        {
            if (c) textEditor.setColour (c->r, c->g, c->b);
            textPanel.showSelection();
        };
        const auto s = textEditor.selection();
        colourPicker.show (Rgba { s.r, s.g, s.b, 1 }, false);
    }
    colourPicker.onClose = [this] { textEditor.focus(); };
}

void MainComponent::endTextEditing()
{
    if (editingText.empty()) return;
    colourPicker.setVisible (false);
    const auto id = editingText;
    editingText.clear();
    const auto rtf = textEditor.rtf();
    const auto family = textEditor.family();
    textEditor.end();
    textPanel.setVisible (false);
    for (auto& s : proj.shots)
        if (auto* v = s.findVideo (id)) applyText (*v, rtf, family);
    changed (true);
}

// The text as written into its source: its new natural size, the layer keeping its scale and its top-left corner
// (so the editor over it stays put while it's typed)
void MainComponent::applyText (VideoSource& v, const std::string& rtf, const std::string& family)
{
    if (! rtf.empty()) v.richText = rtf;
    v.font = family.empty() ? defaultTitleFont() : family;
    const auto [w, h] = textSize (v);
    const bool turned = v.layer.rotation == 90 || v.layer.rotation == 270;
    const double k = v.nativeW > 0 ? (turned ? v.layer.h : v.layer.w) / v.nativeW : 1.0;
    v.nativeW = w;
    v.nativeH = h;
    v.layer.crop = {};
    v.layer.w = (turned ? h : w) * k;
    v.layer.h = (turned ? w : h) * k;
}

// While it's typed: the text's box (its frame, its background) follows it
void MainComponent::textTyped()
{
    auto* shot = currentShot();
    auto* v = shot != nullptr ? shot->findVideo (editingText) : nullptr;
    if (v == nullptr) return;
    applyText (*v, textEditor.rtf(), textEditor.family());
    changed (false);
}

void MainComponent::selectShot (const std::string& id)
{
    // the shot streaming stays chosen (the owner, 2026-12-18)
    if (! streamShot.empty() && id != streamShot)
    {
        message ("Streaming \"" + (proj.findShot (streamShot) != nullptr ? proj.findShot (streamShot)->name : std::string()) + "\": stop the stream to show another shot");
        return;
    }
    if (id != current)
    {
        endTextEditing();
        lookSequences.erase (id);   // (the Look panel takes that shot's latest camera picture at once)
    }
    if (proj.findShot (id) == nullptr) return;
    current = id;
    if (gallery) showGallery (false);
    syncEngine();
    refreshAll();
    if (onStateChanged) onStateChanged();
}

void MainComponent::restoreView (const std::string& shotId, bool g)
{
    if (proj.findShot (shotId) != nullptr) current = shotId;
    showGallery (g);
}

void MainComponent::showGallery (bool g)
{
    gallery = g;
    if (g && shotView.layerDialog().isVisible()) shotView.layerDialog().hide();
    shotView.setVisible (! g);
    sources.setVisible (! g);
    layouts.setVisible (! g);
    pictures.setVisible (! g);
    mixer.setVisible (! g);
    leftDivider.setVisible (! g);
    rightDivider.setVisible (! g);
    galleryView.setVisible (g);
    syncEngine();
    refreshAll();
    if (onStateChanged) onStateChanged();
    resized();
}

void MainComponent::changed (bool structural)
{
    syncEngine();
    if (structural)
    {
        updateRates();
        refreshAll();
    }
    else
    {
        shotView.repaint();
        layouts.refresh();   // (a picture moved by hand: no layout is chosen any more)
        placeLeftColumn();
        mixer.repaint();
        bigMixer.content().repaint();
    }
    saveAt = now() + (structural ? 0.0 : 0.5);
    if (onTitleChanged) onTitleChanged();
}

void MainComponent::editSource (const std::string& id)
{
    auto open = [this, id]
    {
        sourceDialog.setBounds (getLocalBox());
        sourceDialog.open (id);
    };
    // a picture source (not a text): Wuvi's window is taken as a still first, so that a "Wuvi: this window" chosen in
    // the dialog shows the window as it was without it (the owner, 2026-12-15)
    auto* shot = currentShot();
    const auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
    if (v == nullptr || v->kind == VideoKind::text || editOpening) { open(); return; }
    editOpening = true;
    eng->snapOwnWindow (ui::ifAlive (alive, [this, open] { editOpening = false; open(); }));
}

void MainComponent::sourceChanged (const std::string& id)
{
    auto* shot = currentShot();
    auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
    if (v == nullptr) return;
    arrange::lineUp (*v, *shot);
    lineUpPending[id] = now() + 10;
}

void MainComponent::showCredits()
{
    endTextEditing();   // (its editor is a native view over the window)
    credits.setBounds (getLocalBox());
    credits.open();
}

bool MainComponent::tryCredits()
{
    const bool wasRecording = recording();
    auto press = [this] { credits.close(); top.pressTitle(); return credits.isVisible(); };
    auto esc = [this] { ui::Key k; k.key = ui::Key::escape; return keyPressed (k) && ! credits.isVisible(); };
    const bool ok = press() && credits.tryIt (press) && press() && esc() && recording() == wasRecording;
    std::cout << "credits: " << (ok ? "all as it should be" : "WRONG") << ", recording " << recording() << std::endl;
    return ok;
}

void MainComponent::shotDialog (const std::string& id)
{
    shotDialogView.setBounds (getLocalBox());
    shotDialogView.open (id);
}

// The Screenshot button: the shot shown, as the file would have it, a PNG at its size in the recordings folder
void MainComponent::screenshot()
{
    const auto* shot = proj.findShot (current);
    if (shot == nullptr) { message ("Choose a shot first"); return; }
    const auto base = proj.settings.folder.empty() ? naming::defaultFolder() : std::filesystem::path (proj.settings.folder);
    std::error_code ec;
    std::filesystem::create_directories (base, ec);
    const auto file = naming::stillFile (base, std::chrono::system_clock::now(), *shot);
    eng->takeScreenshot (shot->id, file, [this, file] (bool ok, std::string error)
    {
        if (! ok) { message ("The screenshot wasn't saved: " + error); return; }
        lastTake = file;
        message ("Saved " + file.filename().string() + ". Cmd-Shift-R shows it in Finder.");
    });
}

void MainComponent::message (const std::string& m)
{
    note = m;
    noteUntil = now() + 8;
    repaint();
}

const eacp::Graphics::Image& MainComponent::preview (const std::string& id)
{
    static const eacp::Graphics::Image none;
    const auto it = previews.find (id);
    return it != previews.end() ? it->second : none;
}

// ------------------------------------------------------------------------------------------ keeping in step
std::set<std::string> MainComponent::shownShots() const
{
    std::set<std::string> s;
    for (const auto& shot : proj.shots) if (shot.active) s.insert (shot.id);   // (the list's thumbnails)
    if (! gallery && ! current.empty()) s.insert (current);
    return s;
}

void MainComponent::syncEngine()
{
    eng->sync (proj, shownShots());
    eng->setMonitorShot (current);
    updatePreviewSizes();
}

void MainComponent::updatePreviewSizes()
{
    for (const auto& s : proj.shots)
    {
        int side = 160;   // the list's thumbnails
        if (! gallery && s.id == current)
        {
            const auto b = shotView.pictureBox();
            side = (int) std::max (b.w, b.h) * 2;
        }
        else if (gallery && s.active) side = galleryView.pictureSide();
        eng->setPreviewSize (s.id, std::clamp (side, 160, 2400));
    }
}

void MainComponent::updateRates()
{
    // the rates every camera in the active shots supports
    std::vector<std::vector<double>> cams;
    for (const auto& s : proj.shots)
    {
        if (! s.active) continue;
        for (const auto& v : s.video)
        {
            if (v.kind != VideoKind::camera) continue;
            auto it = cameraRates.find (v.device);
            if (it == cameraRates.end()) it = cameraRates.emplace (v.device, eng->cameraRates (v.device)).first;
            cams.push_back (it->second);
        }
    }
    const auto offered = rates::common (cams);
    const int fps = rates::choose (proj.settings.fps, offered);
    if (fps != proj.settings.fps && ! recording())
    {
        proj.settings.fps = fps;
        message ("The frame rate is now " + std::to_string (fps) + " fps: every camera in the active shots supports it");
    }
    top.setRates (offered);
}

void MainComponent::refreshAll()
{
    top.refresh();
    const int n = proj.activeCount();
    count.setText (std::to_string (n) + (n == 1 ? " shot" : " shots"));
    record.recording = recording();
    record.repaint();
    time.setColour (colours::led);
    if (! recording()) time.setText ("00:00:00");
    list.refresh();
    shotView.refresh();
    sources.refresh();
    layouts.refresh();
    pictures.refresh();
    placeLeftColumn();
    mixer.refresh();
    bigMixer.content().repaint();
    lookPanel.refresh();
    galleryView.repaint();
    tabShot.setToggleState (! gallery);
    tabGallery.setToggleState (gallery);
    repaint();
}

void MainComponent::checkFrameSizes()
{
    // a source's real picture size (once it runs) sets its layer's aspect
    bool any = false;
    for (auto& s : proj.shots)
    {
        std::string layout;   // (the one it was in: laid out again at the real shapes; the owner's Layout section, 2026-12-29)
        bool resizedHere = false;
        for (auto& v : s.video)
            if (const auto size = eng->frameSize (v); v.kind != VideoKind::text && size && (size->first != v.nativeW || size->second != v.nativeH))
            {
                if (! resizedHere) layout = arrange::currentOption (s);
                resizedHere = true;
                geometry::setNativeSize (v, size->first, size->second);
                // (a source just changed: lined up again at its real shape)
                if (const auto p = lineUpPending.find (v.id); p != lineUpPending.end())
                {
                    if (p->second > now()) arrange::lineUp (v, s);
                    lineUpPending.erase (p);
                }
                any = true;
            }
        if (! layout.empty()) arrange::refit (s, layout);
    }
    if (any) changed (false);
}

void MainComponent::pumpPreviews()
{
    for (const auto& id : shownShots())
    {
        auto& seq = sequences[id];
        eacp::Graphics::Image img;
        if (eng->takePreview (id, img, seq)) previews[id] = img;
    }
    layouts.takePictures();
}

// Live streaming (the owner, 2026-12-18): the shot shown, its size and rate worked out for the platform
bool MainComponent::startStream (const streaming::Preset& p, const std::string& key, std::string& error)
{
    auto* shot = currentShot();
    if (shot == nullptr || gallery) { error = "Show the shot to stream first (Shot, not Gallery)"; return false; }
    const auto q = streaming::autoQuality (p.service, shot->width, shot->height, proj.settings.fps, p.videoKbps);
    Engine::StreamSettings set;
    set.shotId = shot->id;
    set.url = StreamDialog::checkServer.empty() ? p.serverOrDefault() : StreamDialog::checkServer;
    set.key = key;
    set.width = q.width;
    set.height = q.height;
    set.fps = q.fps;
    set.videoKbps = q.videoKbps;
    set.audioKbps = q.audioKbps;
    if (! eng->startStreaming (set, error)) return false;
    streamShot = shot->id;
    chatService = p.service;
    chatChannel = p.channel;
    chatPreset = p.id;
    syncEngine();
    updateStream();
    return true;
}

bool MainComponent::streamOn() const
{
    using State = Engine::StreamStatus::State;
    const auto s = eng->streamStatus().state;
    return s == State::connecting || s == State::live || s == State::reconnecting;
}

bool MainComponent::mayQuit()
{
    if (! recording() && ! streamOn() && ! completing) return true;
    endTextEditing();   // (its native editor would be over the question)
    if (onNeedsWindow) onNeedsWindow();
    if (! quitDialog.isVisible())
    {
        quitDialog.setBounds (getLocalBox());
        quitDialog.open (recording(), streamOn());
    }
    if (! recording() && ! streamOn())   // (only a file being completed: nothing to ask)
    {
        quitWhenDone = true;
        quitDialog.finishing();
    }
    return false;
}

void MainComponent::finishForced()
{
    quitWhenDone = false;
    if (streamOn()) stopStream();
    if (recording()) toggleRecord();
    if (completing) runMainLoopUntil ([this] { return ! completing; }, 8);
}

void MainComponent::stopAndQuit()
{
    // the recording first: its file is completed, then it quits (toggleRecord); a stream alone ends at once
    const bool file = recording() || completing;
    if (file)
    {
        quitWhenDone = true;
        quitDialog.finishing();
        if (recording()) toggleRecord();
    }
    if (streamOn()) stopStream();
    if (! file)
    {
        quitDialog.setVisible (false);
        if (onQuit) onQuit();
    }
}

void MainComponent::showChat (bool on)
{
    if (on != chat.isVisible() || (on ? ChatPanel::width + 8 : 0.f) != shotView.roomAtRight()) endTextEditing();   // (the picture moves)
    chat.setVisible (on);
    chatButton.on = on;
    chatButton.repaint();
    shotView.setRoomAtRight (on ? ChatPanel::width + 8 : 0.f);
    updatePreviewSizes();
    chatTick();
    shotView.repaint();
}

// The chat's page is a native view, always over what Wuvi draws: it goes while a dialog or a menu is open over it
void MainComponent::chatTick()
{
    if (! chatButton.isVisible()) return;
    const ui::Box at { shotView.getX() + chat.getX(), shotView.getY() + chat.getY(), chat.getWidth(), chat.getHeight() };
    auto over = [&] (const ui::Component& c, float dx, float dy)
    {
        return c.isVisible() && ! ui::Box { c.getX() + dx, c.getY() + dy, c.getWidth(), c.getHeight() }.getIntersection (at).isEmpty();
    };
    const bool covered = gallery || sourceDialog.isVisible() || shotDialogView.isVisible() || streamDialog.isVisible() || quitDialog.isVisible() || credits.isVisible()
                       || ui::anyMenuOpen() || over (shotView.layerDialog(), 0, 0)
                       || over (textPanel, shotView.getX(), shotView.getY()) || over (colourPicker, shotView.getX(), shotView.getY());
    chat.tick ({ at.x, at.y }, covered);
}

void MainComponent::stopStream()
{
    eng->stopStreaming();
    streamShot.clear();
    updateStream();
    refreshAll();
}

void MainComponent::pressStream()
{
    const auto s = eng->streamStatus();
    using State = Engine::StreamStatus::State;
    if (s.state == State::off || s.state == State::failed) { openStreamDialog(); return; }
    stopStream();
    message (s.seconds >= 1 ? "The stream stopped after " + clock (s.seconds) : std::string ("The stream stopped"));
}

// The Stream button and the dialog follow the stream; a stream that never got on air is cleared (its reason shown)
void MainComponent::updateStream()
{
    const auto s = eng->streamStatus();
    using State = Engine::StreamStatus::State;
    const bool on = s.state == State::connecting || s.state == State::live || s.state == State::reconnecting;
    std::string text;
    if (s.state == State::connecting || s.state == State::reconnecting) text = "STOP";   // (StreamHealth says which)
    else if (s.state == State::live)
    {
        const int t = (int) s.seconds;
        char b[32];
        std::snprintf (b, sizeof b, "STOP %d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
        text = b;
    }
    if (on != streamButton.live || text != streamButton.liveText)
    {
        streamButton.live = on;
        streamButton.liveText = text;
        streamButton.repaint();
    }
    // the upload, at the Stop button's left (the row's other controls move left for it)
    if (on)
    {
        if (s.dropped > streamDropped) streamDroppedAt = now();
        streamDropped = (int) s.dropped;
        const bool slow = now() - streamDroppedAt < 10;
        char mbps[32];
        std::snprintf (mbps, sizeof mbps, "%.1f Mbps", s.kbps / 1000.0);
        if (s.state == State::live)
            streamHealth.set (mbps, slow ? "Upload too slow" : s.dropped > 0 ? "OK (" + std::to_string (s.dropped) + " skipped)" : std::string ("Upload OK"), slow);
        else streamHealth.set (s.state == State::connecting ? "Connecting" : "No connection", s.state == State::connecting ? "" : "Trying again", s.state != State::connecting);
    }
    else { streamDropped = 0; streamDroppedAt = -1e9; }
    if (on != streamHealth.isVisible()) { streamHealth.setVisible (on); resized(); repaint(); }
    // the chat (the owner, 2026-12-18): from the moment the stream is live until it stops; hidden at first if there's
    // no channel to look for (its button shows it, and it asks)
    const bool chatting = chatService != streaming::Service::other && (s.state == State::live || (on && chatButton.isVisible()));
    if (chatting != chatButton.isVisible())
    {
        chatButton.setVisible (chatting);
        if (chatting) chat.start (chatService, chatChannel); else chat.stop();
        chatWanted = chatting && ! chatChannel.empty();
        showChat (chatWanted);
        resized();
        repaint();
    }
    // on air: the dialog goes by itself (the owner, 2026-12-18); what it told is in the button's tooltip
    if (s.state == State::live)
    {
        if (streamDialog.isVisible()) streamDialog.setVisible (false);
        if (! streamWasLive) message ("The stream is live. Stop (next to Record) ends it");
        else if (streamLost) message ("The stream is live again");
        streamWasLive = true;
        streamLost = false;
        char b[160];
        std::snprintf (b, sizeof b, "Stops the stream. Sending %.1f Mbps", s.kbps / 1000.0);
        streamButton.setTooltip (b + (s.dropped > 0 ? "; " + std::to_string (s.dropped) + " pictures left out: the upload is slow" : std::string()));
    }
    else if (s.state == State::reconnecting)
    {
        if (! streamLost) message ("The stream's connection was lost, trying again: " + s.message);
        streamLost = true;
        streamButton.setTooltip ("Stops the stream. The connection was lost: trying again");
    }
    else
    {
        if (! on) streamWasLive = streamLost = false;
        streamButton.setTooltip (on ? "Stops connecting" : "Streams the shot shown live (YouTube, Twitch, or another RTMP server)");
    }
    if (s.state == State::failed && ! streamDialog.isVisible())
    {
        message ("The stream didn't start: " + s.message);
        eng->stopStreaming();
    }
    if (s.state == State::off || s.state == State::failed) streamShot.clear();
    streamDialog.refreshStatus();
    // the question follows what runs; nothing any more (the stream failed): it goes
    if (quitDialog.isVisible() && ! quitDialog.isFinishing())
    {
        if (recording() || on) quitDialog.show (recording(), on);
        else quitDialog.setVisible (false);
    }
}

void MainComponent::timerCallback()
{
    // the previews every time (60 a second: the engine draws at the frame rate, so a new one shows sooner); the rest
    // every second time (30 a second, as before)
    const bool slow = (++fastTicks % 2) == 0;
    if (slow) ++ticks;
    bool currentNew = false, anyNew = false;
    for (const auto& id : shownShots())
    {
        auto& seq = sequences[id];
        eacp::Graphics::Image img;
        if (eng->takePreview (id, img, seq))
        {
            previews[id] = img;
            anyNew = true;
            if (id == current) currentNew = true;
        }
    }
    if (currentNew && ! gallery) shotView.newPreview();
    if (! slow)
    {
        if (anyNew && gallery) galleryView.repaint();
        return;
    }
    // the Look panel's thumbnails: the current shot's main camera
    if (! current.empty())
    {
        LookSource src;
        if (eng->takeLookSource (current, src, lookSequences[current])) lookPanel.setSource (src);
    }
    if (! gallery) layouts.takePictures();
    lookPanel.setMatching (eng->matching());
    if (anyNew && gallery) galleryView.repaint();
    if (anyNew && ticks % 6 == 0) list.repaint();
    if (! gallery || bigMixer.isOpen()) mixer.meters();
    if (bigMixer.isOpen()) bigMixer.content().meters();
    if (recording()) time.setText (clock (eng->recordedSeconds()));
    if (ticks % 15 == 0)
    {
        checkFrameSizes();
        if (! gallery) { sources.repaint(); pictures.repaint(); }   // (problems come and go)
    }
    if (ticks % 30 == 10) findWindows();
    // the inputs' delays the engine learned while not recording: kept in the project (alignMs), so a Record with
    // nothing to hear just before it still lines them up, and a camera's picture follows its microphone
    if (ticks % 30 == 0 && ! recording())
    {
        const auto learned = eng->learnedAlignment();
        bool any = false;
        std::string told;
        for (auto& a : proj.audio)
                if (auto it = learned.find (a.id); it != learned.end() && std::abs (it->second - a.alignMs) > 1.0)
                {
                    if (std::abs (it->second - a.alignMs) > 5.0 && it->second >= 0.5)
                        told += (told.empty() ? "" : ", ") + a.name + " " + std::to_string ((int) std::lround (it->second)) + " ms";
                    a.alignMs = it->second;
                    any = true;
                }
        if (any) changed (false);
        if (! told.empty()) message ("Lined up the inputs (from what they heard in common): " + told + " later than the earliest");
    }
    if (slow) chatTick();
    if (slow && ticks % 10 == 0) updateStream();
    if (noteUntil > 0 && now() > noteUntil) { noteUntil = 0; note.clear(); repaint(); }
    if (saveAt > 0 && now() > saveAt) save();
}

void MainComponent::findWindows()
{
    auto isWindow = [] (const VideoSource& v) { return v.kind == VideoKind::window && v.device != "self"; };
    bool any = std::any_of (proj.audio.begin(), proj.audio.end(), [] (const AudioSource& a) { return a.kind == AudioKind::app; });
    for (const auto& s : proj.shots) for (const auto& v : s.video) any = any || isWindow (v) || v.kind == VideoKind::app;
    if (! any) return;
    const auto list = eng->windowList();
    if (list.empty()) return;   // (no permission)
    bool sync = false, structural = false, noted = false;
    // an app's process now, by a window on the screen (0: not running, or hidden)
    auto processOf = [&] (const std::string& app)
    {
        for (const auto& w : list) if (w.app == app && w.onScreen) return w.pid;
        return 0;
    };
    // an app source: made anew when the app runs again as another process, or after a problem (at most every 5 s)
    auto appBack = [&] (Seen& seen, const std::string& app, bool problem)
    {
        const int pid = processOf (app);
        if (pid == 0) return false;
        const bool again = seen.pid != 0 && seen.pid != pid;
        seen.pid = pid;
        if (! again && ! (problem && now() - seen.renewedAt > 5)) return false;
        seen.renewedAt = now();
        return true;
    };
    for (auto& s : proj.shots)
        for (auto& v : s.video)
        {
            auto& seen = windowsSeen[v.id];
            const bool problem = ! eng->problem (v.id).empty();
            if (v.kind == VideoKind::app && appBack (seen, v.device, problem)) { eng->renewCapture (v.id); sync = true; }
            if (! isWindow (v)) continue;
            const auto* w = windows::current (v, list);
            if (w != nullptr && w->onScreen)
            {
                noted = windows::remember (v, *w) || noted;
                seen.toldSeveral = false;
                seen.beside.clear();
                for (const auto& o : list) if (o.app == w->app && o.id != w->id && o.onScreen) seen.beside.insert (o.id);
                // (it was hidden when its capture was made)
                if (problem && now() - seen.renewedAt > 5) { seen.renewedAt = now(); eng->renewCapture (v.id); sync = true; }
                continue;
            }
            bool several = false;
            if (const auto* found = windows::find (v, list, seen.beside, &several))
            {
                v.device = found->id;
                windows::remember (v, *found);
                structural = true;
                message ("Found \"" + v.name + "\" again");
            }
            else if (several && ! seen.toldSeveral)
            {
                seen.toldSeveral = true;
                message ("Several windows look like \"" + v.name + "\": choose the right one with its Edit button");
            }
            else if (w == nullptr && std::any_of (list.begin(), list.end(), [&] (const auto& o) { return o.id == v.device; }))
            {
                v.device = "closed";   // (its old number is another app's window now: never that one)
                structural = true;
            }
        }
    if (! recording() && streamShot.empty())
        for (auto& a : proj.audio)
            if (a.kind == AudioKind::app && appBack (windowsSeen[a.id], a.device, ! eng->problem (a.id).empty())) { eng->renewAppSound (a.device); sync = true; }
    if (structural || sync) changed (structural);
    else if (noted && saveAt <= 0) saveAt = now() + 0.5;
}

void MainComponent::save()
{
    saveAt = 0;
    if (! autosave || file.empty()) return;
    keepPluginStates();
    std::string error;
    if (! projectfile::save (proj, file, error)) message ("The project couldn't be saved: " + error);
}

// The plug-ins' own settings (changed in their windows, which tell nobody) into the project, to be saved with it
void MainComponent::keepPluginStates()
{
    auto keep = [this] (ChannelStrip& strip)
    {
        for (auto& slot : strip.plugins)
            if (auto state = eng->pluginState (slot.id); ! state.empty()) slot.state = std::move (state);
    };
    keep (proj.master.strip);
    for (auto& a : proj.audio) keep (a.strip);
}

// ------------------------------------------------------------------------------------------ recording
void MainComponent::toggleRecord()
{
    if (recording())
    {
        completing = true;
        eng->stopRecording ([this] (RecordResult r)
        {
            completing = false;
            refreshAll();
            if (! r.error.empty()) message ("Recording stopped with a problem: " + r.error);
            else
            {
                lastTake = eng->lastTake();
                std::string text = r.files.size() == 1 ? "Saved " + lastTake.filename().string()
                                                        : "Saved " + std::to_string (r.files.size()) + " files in " + lastTake.filename().string();
                if (r.droppedFrames > 0) text += " (" + std::to_string (r.droppedFrames) + " frames dropped: the encoder was busy)";
                message (text + ". Cmd-Shift-R shows it in Finder." + (r.syncNote.empty() ? std::string() : " " + r.syncNote));
            }
            if (quitWhenDone)
            {
                quitWhenDone = false;
                quitDialog.setVisible (false);
                if (r.error.empty() && onQuit) onQuit();   // (a problem with the file: Wuvi stays, and says so)
            }
        });
        refreshAll();
        return;
    }
    if (proj.activeCount() == 0) { message ("No shot is active: turn one on in the list"); return; }
    const auto base = proj.settings.folder.empty() ? naming::defaultFolder() : std::filesystem::path (proj.settings.folder);
    std::string error;
    if (! eng->startRecording (base, error)) { message ("Can't record: " + error); return; }
    lastTake = eng->lastTake();
    note.clear();
    // the delays measured between each shot's audio inputs (and taken out)
    const auto measured = eng->alignment();
    std::string lined;
    {
        for (auto& a : proj.audio)
        {
            const auto it = measured.find (a.id);
            if (it != measured.end()) a.alignMs = it->second;   // (not measured this time: the last measure stays)
            if (it != measured.end() && it->second >= 0.5)
            {
                char b[96];
                std::snprintf (b, sizeof b, "%s %.1f ms", a.name.c_str(), it->second);
                lined += (lined.empty() ? "" : ", ") + std::string (b);
            }
        }
    }
    if (! lined.empty()) message ("Lined up the audio inputs: " + lined + " earlier");
    refreshAll();
}

// ------------------------------------------------------------------------------------------ the project
bool MainComponent::setProject (Project p, std::filesystem::path f)
{
    if (recording() || completing) { message ("Stop recording to open another project"); return false; }
    if (! streamShot.empty()) { message ("Stop the stream to open another project"); return false; }
    // whatever is open belongs to the old project: its ids mean other things in the new one
    endTextEditing();
    for (Overlay* o : { (Overlay*) &sourceDialog, (Overlay*) &shotDialogView, (Overlay*) &streamDialog }) if (o->isVisible()) o->cancel();
    if (shotView.layerDialog().isVisible()) shotView.layerDialog().hide();
    if (saveAt > 0) save();
    bigMixer.content().closePlugins();   // (before the engine lets the plug-ins go)
    eng->forgetProject();
    lookSequences.clear();
    lineUpPending.clear();
    windowsSeen.clear();
    lookPanel.forget();
    layouts.forget();
    proj = std::move (p);
    file = std::move (f);
    current = proj.shots.empty() ? std::string() : proj.shots.front().id;
    previews.clear();
    sequences.clear();
    updateRates();
    syncEngine();
    refreshAll();
    if (onTitleChanged) onTitleChanged();
    if (onStateChanged) onStateChanged();
    return true;
}

bool MainComponent::openProject (const std::filesystem::path& f)
{
    Project p;
    std::string error;
    if (! projectfile::load (f, p, error)) { message ("Can't open " + f.filename().string() + ": " + error); return false; }
    return setProject (std::move (p), f);
}

std::string MainComponent::windowTitle() const
{
    return "Wuvi \xE2\x80\x94 " + (file.empty() ? std::string ("Untitled") : file.stem().string());
}

// ------------------------------------------------------------------------------------------ commands
std::vector<int> MainComponent::allCommands()
{
    return { cmd::record, cmd::newShot, cmd::newProject, cmd::open, cmd::saveAs, cmd::shotView, cmd::gallery, cmd::revealTakes };
}

void MainComponent::commandInfo (int id, ui::CommandInfo& i)
{
    const bool rec = recording();
    switch (id)
    {
        case cmd::record: i.set (rec ? "Stop Recording" : "Record", "Record"); i.addKey ('r', true); break;
        case cmd::newShot: i.set ("New Shot\xE2\x80\xA6", "File", ! rec); i.addKey ('n', true, true); break;
        case cmd::newProject: i.set ("New Project", "File", ! rec); i.addKey ('n', true); break;
        case cmd::open: i.set ("Open Project\xE2\x80\xA6", "File", ! rec); i.addKey ('o', true); break;
        case cmd::saveAs: i.set ("Save Project As\xE2\x80\xA6", "File"); i.addKey ('s', true, true); break;
        case cmd::shotView: i.set ("Shot", "View"); i.addKey ('1', true); i.ticked = ! gallery; break;
        case cmd::gallery: i.set ("Gallery", "View"); i.addKey ('2', true); i.ticked = gallery; break;
        case cmd::revealTakes: i.set ("Show the Last Recording in Finder", "Record", ! lastTake.empty()); i.addKey ('r', true, true); break;
        default: break;
    }
}

bool MainComponent::perform (int id)
{
    switch (id)
    {
        case cmd::record: toggleRecord(); return true;
        case cmd::newShot: shotDialog ({}); return true;
        case cmd::newProject:
        {
            const auto dir = file.empty() ? naming::defaultFolder() : file.parent_path();
            ui::SaveSpec spec { "New project", dir, "Untitled.wuvi", { "wuvi" } };
            ui::chooseToSave (spec, [this] (std::vector<std::filesystem::path> p)
            {
                if (p.empty()) return;
                if (setProject (projectfile::starter(), p.front())) save();
            });
            return true;
        }
        case cmd::open:
        {
            ui::OpenSpec spec;
            spec.title = "Open a Wuvi project";
            spec.extensions = { "wuvi" };
            ui::chooseToOpen (spec, [this] (std::vector<std::filesystem::path> p) { if (! p.empty()) openProject (p.front()); });
            return true;
        }
        case cmd::saveAs:
        {
            ui::SaveSpec spec { "Save the project as", file.empty() ? naming::defaultFolder() : file.parent_path(),
                                file.empty() ? "Untitled.wuvi" : file.filename().string(), { "wuvi" } };
            ui::chooseToSave (spec, [this] (std::vector<std::filesystem::path> p)
            {
                if (p.empty()) return;
                file = p.front();
                save();
                if (onTitleChanged) onTitleChanged();
                if (onStateChanged) onStateChanged();
            });
            return true;
        }
        case cmd::shotView: showGallery (false); return true;
        case cmd::gallery: showGallery (true); return true;
        case cmd::revealTakes:
            // (a lone file: shown selected in its folder; a take's folder: opened)
            if (! lastTake.empty())
                std::system (((std::filesystem::is_directory (lastTake) ? "open \"" : "open -R \"") + lastTake.string() + "\"").c_str());
            return true;
        default: return false;
    }
}

bool MainComponent::keyPressed (const ui::Key& k)
{
    if (quitDialog.isVisible()) return quitDialog.keyPressed (k);
    if (credits.isVisible() && credits.keyPressed (k)) return true;
    // 1 .. 9, 0 (the owner, 2026-12-18): the shown shot's pictures on / off, numbered as the Pictures list shows them
    // (1 = its top row, the front); as each row's M. Not while a dialog is open or a text is being written.
    if (k.key >= '0' && k.key <= '9' && ! k.mods.isAnyModifierKeyDown() && ! gallery && editingText.empty()
        && ! sourceDialog.isVisible() && ! shotDialogView.isVisible() && ! streamDialog.isVisible() && ! credits.isVisible())
    {
        auto* shot = currentShot();
        const int n = k.key == '0' ? 10 : k.key - '0';
        if (shot != nullptr && n <= (int) shot->video.size())
        {
            auto& v = shot->video[shot->video.size() - (size_t) n];
            v.layer.setMuted (v.layer.visible);
            changed (true);
            return true;
        }
    }
    return commands.keyPressed (k);
}

// ------------------------------------------------------------------------------------------ drawing and layout
ui::Box MainComponent::mainArea() const
{
    return { ShotList::width + 24, TopBar::height + 16, getWidth() - ShotList::width - 48, getHeight() - TopBar::height - 32 };
}

void MainComponent::paint (ui::Painter& g)
{
    metal::drawFrame (g, getLocalBox());
    // the left column (the shots and the shot's pictures): darker, with a seam
    g.setColour (ui::Color::black().withAlpha (0.28f));
    g.fillRect (0, TopBar::height, ShotList::width - 1, getHeight() - TopBar::height);
    g.setColour (ui::argb (0xff08090a));
    g.fillRect (ShotList::width - 1, TopBar::height, 1, getHeight() - TopBar::height);
    g.setColour (ui::Color::white().withAlpha (0.07f));
    g.fillRect (ShotList::width, TopBar::height, 1, getHeight() - TopBar::height);
    const auto a = mainArea();
    if (! gallery)
    {
        // the bottom bar is the whole project's: said above it, and framed (amber: the sound's colour)
        const float by = sources.getY();
        const float ly = by - projectLabelH - 4;
        // a message takes the rest of that line (2026-12-18: Screenshot and Stream left it no room beside Record), or
        // all of it when it's long
        const bool said = ! note.empty();
        const bool longNote = said && ui::textWidth (note, uiFont (12.5f, true)) > a.w - 430;
        if (! longNote)
        {
            drawHeading (g, "WHOLE PROJECT", { a.x + 2, ly + 3, 130, 14 }, colours::amber);
            g.setColour (colours::textSoft);
            g.setFont (uiFont (12));
            g.drawText ("Sound, mixer and look are the same in every shot", { a.x + 122, ly + 2, 400, 16 });
        }
        if (said)
        {
            const float nx = longNote ? a.x + 2 : a.x + 430;
            g.setColour (colours::amber);
            g.setFont (uiFont (12.5f, true));
            g.drawText (note, { nx, ly + 1, std::max (0.f, a.getRight() - nx), 18 }, longNote ? ui::Align::left : ui::Align::right);
        }
        else
        {
            g.setColour (colours::amber.withAlpha (0.35f));
            g.fillRect (a.x + 430, ly + 10, std::max (0.f, a.w - 430), 1);
        }
    }
    // the time: red digits in a dark well
    ui::drawWell (g, time.getBox().expanded (0, 4), 6, ui::argb (0xff121314), colours::line);
    auto* shot = const_cast<MainComponent*> (this)->currentShot();
    const float x = tabGallery.getRight() + 16;
    if (! gallery && shot != nullptr)
    {
        g.setColour (colours::text);
        g.setFont (uiFont (17, true));
        // (up to the shot count: streaming pushes it left)
        const float room = std::max (0.f, count.getX() + countW - 8 - g.textWidth (count.getText()) - 8 - x);
        const float nw = std::min ({ 360.f, room, g.textWidth (shot->name) + 1 });
        if (nw > 50 || nw > g.textWidth (shot->name)) g.drawText (shot->name, { x, a.y, nw, headerH });   // (no room: its name is in the list)
        g.setColour (colours::muted);
        g.setFont (uiFont (13));
        std::string info = sizeText (shot->width, shot->height);
        if (! shot->active) info += "  \xC2\xB7  inactive (won't record)";
        if (room - nw - 12 > 60) g.drawText (info, { x + nw + 12, a.y + 1, std::min (320.f, room - nw - 12), headerH });
    }
    else if (gallery)
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (13));
        g.drawText ("Every active shot. Each records into its own file.", { x, a.y, 420, headerH });
    }
    if (gallery && ! note.empty())
    {
        g.setColour (colours::amber);
        g.setFont (uiFont (12.5f));
        // (ends before the shot count and the Record button)
        const float right = count.getX() - 16;
        g.drawText (note, { std::max (x + 300, right - 560), a.y, std::max (0.f, std::min (560.f, right - x - 300)), headerH }, ui::Align::right);
    }
}

void PanelDivider::paint (ui::Painter& g)
{
    // three small dots in the middle; brighter while it's pointed at or held
    g.setColour (held ? colours::accentLight : hover ? colours::textSoft : colours::faint.withAlpha (0.6f));
    const float cx = getWidth() / 2, cy = getHeight() / 2;
    for (int i = -1; i <= 1; ++i) g.fillRoundedRect ({ cx - 1.5f, cy + i * 7 - 1.5f, 3, 3 }, 1.5f);
}

// The shots, then the shown shot's layouts and pictures (the shots scroll when they need more than their part)
void MainComponent::placeLeftColumn()
{
    const float colH = getHeight() - TopBar::height;
    if (gallery) { list.setBounds (0, TopBar::height, ShotList::width, colH); return; }
    const float layoutH = layouts.wantedHeight(), gap = 7;
    // the pictures' list keeps room for four rows; in a low window the shots give way first, down to two and a half
    const float listH = std::min (list.contentHeight(), std::max (colH * 0.27f, colH - layoutH - gap - 12 - 214));
    const float w = ShotList::width - 20, y = TopBar::height + listH;
    list.setBounds (0, TopBar::height, ShotList::width, listH);
    layouts.setBounds (10, y, w, layoutH);
    pictures.setBounds (10, y + layoutH + gap, w, std::max (0.f, colH - listH - layoutH - gap - 12));
}

void MainComponent::resized()
{
    // (the picture moves with the window's size: the in-place editor would be left behind)
    if ((getWidth() != lastSize.first || getHeight() != lastSize.second) && ! keepWritingOnResize) endTextEditing();
    lastSize = { getWidth(), getHeight() };
    top.setBounds (0, 0, getWidth(), TopBar::height);
    placeLeftColumn();
    const auto a = mainArea();
    tabShot.setBounds (a.x, a.y + 10, 70, 28);
    tabGallery.setBounds (a.x + 70, a.y + 10, 76, 28);
    // the right end of the shot row: "3 shots", the time, Record
    float rx = a.getRight();
    record.setBounds (rx - recordW, a.y + (headerH - recordH) / 2, recordW, recordH);
    rx -= recordW + 12;
    streamButton.setBounds (rx - recordW, a.y + (headerH - recordH) / 2, recordW, recordH);
    rx -= recordW + 12;
    if (streamHealth.isVisible())
    {
        streamHealth.setBounds (rx - healthW, a.y + (headerH - recordH) / 2, healthW, recordH);
        rx -= healthW + 14;
    }
    if (chatButton.isVisible())
    {
        chatButton.setBounds (rx - shotW, a.y + (headerH - recordH) / 2, shotW, recordH);
        rx -= shotW + 12;
    }
    shotButton.setBounds (rx - shotW, a.y + (headerH - recordH) / 2, shotW, recordH);
    rx -= shotW + 14;
    time.setBounds (rx - timeW, a.y + (headerH - 28) / 2, timeW, 28);
    rx -= timeW + 10;
    count.setBounds (rx - countW, a.y + (headerH - 20) / 2, countW, 20);
    const float bodyY = a.y + headerH + gapY;
    const float viewH = a.getBottom() - bodyY - gapY - bottomH - projectLabelH;
    shotView.setBounds (a.x, bodyY, a.w, viewH);
    chat.setBounds (a.w - ChatPanel::width - 8, 8, ChatPanel::width, std::max (0.f, viewH - 16));
    // the bottom bar: sources, the mixer, and the shot's camera look at the right; their widths dragged (kept within
    // what each needs, the mixer at least minMixer; it scrolls); the values kept as they are, so a wider window gives
    // them back
    {
        constexpr float minSources = 280, maxSources = 640, minLook = 420, maxLook = 560, minMixer = 200;
        auto& st = proj.settings;
        st.sourcesWidth = std::clamp (st.sourcesWidth, (double) minSources, (double) maxSources);
        st.lookWidth = std::clamp (st.lookWidth, (double) minLook, (double) maxLook);
        // (while one is dragged: the other stays, this one stops where the mixer would get too narrow)
        float sw = (float) st.sourcesWidth, lw = (float) st.lookWidth;
        const float room = a.w - 2 * gapY - minMixer;
        if (sw + lw > room)
        {
            if (leftDivider.isHeld()) { sw = std::max (minSources, room - lw); st.sourcesWidth = sw; }
            else if (rightDivider.isHeld()) { lw = std::max (minLook, room - sw); st.lookWidth = lw; }
            else { sw = std::max (minSources, room - lw); lw = std::max (minLook, room - sw); }
        }
        const float y = a.getBottom() - bottomH;
        sources.setBounds (a.x, y, sw, bottomH);
        leftDivider.setBounds (a.x + sw, y, gapY, bottomH);
        mixer.setBounds (a.x + sw + gapY, y, std::max (0.f, a.w - sw - lw - 2 * gapY), bottomH);
        rightDivider.setBounds (a.getRight() - lw - gapY, y, gapY, bottomH);
        lookPanel.setBounds (a.getRight() - lw, y, lw, bottomH);
    }
    galleryView.setBounds (a.x, bodyY, a.w, a.getBottom() - bodyY);
    sourceDialog.setBounds (getLocalBox());
    streamDialog.setBounds (getLocalBox());
    quitDialog.setBounds (getLocalBox());
    credits.setBounds (getLocalBox());
    shotDialogView.setBounds (getLocalBox());
    updatePreviewSizes();
    // Wuvi's own window as a source: the picture (or the gallery) is a still in it, else it would show itself
    const auto hole = gallery ? galleryView.getBox() : shotView.getBox();
    eng->setOwnWindowHole (hole.x, hole.y, hole.w, hole.h, getWidth(), getHeight());
    if (shotView.layerDialog().isVisible()) placeLayerDialog();
    updateOwnCover();
}

void MainComponent::placeLayerDialog()
{
    auto& d = shotView.layerDialog();
    const auto limits = getLocalBox().withTrimmedTop (TopBar::height).reduced (6);
    d.setLimits (limits);
    const float w = LayerDialog::width, h = std::min (LayerDialog::height, limits.h);
    float x = d.getX(), y = d.getY();
    if (! d.wasDragged())
    {
        // its right edge just left of the picture: the picture stays in view (the owner, 2026-12-15)
        const auto pic = shotView.pictureBox();
        x = shotView.getX() + pic.x - 10 - w;
        y = shotView.getY() + pic.y;
    }
    x = std::clamp (x, limits.x, std::max (limits.x, limits.getRight() - w));
    y = std::clamp (y, limits.y, std::max (limits.y, limits.getBottom() - h));
    d.setBounds (std::round (x), std::round (y), w, h);
    updateOwnCover();
}

void MainComponent::updateOwnCover()
{
    const auto& d = shotView.layerDialog();
    if (d.isVisible()) eng->setOwnWindowCover (d.getX(), d.getY(), d.getWidth(), d.getHeight(), getWidth(), getHeight());
    else eng->setOwnWindowCover (0, 0, 0, 0, getWidth(), getHeight());
}
} // namespace wuvi

namespace wuvi
{
void MainComponent::openMixer (const std::string& channelId)
{
    bigMixer.open (channelId);
}
} // namespace wuvi
