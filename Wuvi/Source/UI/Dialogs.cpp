#include "Dialogs.h"
#include "Core/Arrange.h"
#include "Core/Geometry.h"
#include <algorithm>
#include <cmath>

namespace wuvi
{
// ------------------------------------------------------------------------------------------ shared drawing
void drawPanelCard (ui::Painter& g, ui::Box b, float radius)
{
    ui::drawCard (g, b, radius, colours::cardTop, colours::cardBottom, colours::cardBorder);
}

void drawHeading (ui::Painter& g, std::string_view text, ui::Box b, ui::Color colour)
{
    g.setColour (colour);
    g.setFont (uiFont (10.5f, true));
    // (letter-spaced by hand: eacp has no tracking)
    float x = b.x;
    for (char c : text)
    {
        const std::string s (1, c);
        g.drawText (s, { x, b.y, 20, b.h }, ui::Align::left, false);
        x += g.textWidth (s) + 1.1f;
    }
}

void drawSlidersIcon (ui::Painter& g, ui::Box b, ui::Color c)
{
    g.setColour (c);
    const float t = 1.6f;
    const float ys[3] = { b.y + b.h * 0.15f, b.y + b.h * 0.5f, b.y + b.h * 0.85f };
    const float knobs[3] = { 0.68f, 0.32f, 0.78f };
    for (int i = 0; i < 3; ++i)
    {
        g.drawLine (b.x, ys[i], b.getRight(), ys[i], t);
        const float kx = b.x + b.w * knobs[i];
        g.fillEllipse ({ kx - 2.6f, ys[i] - 2.6f, 5.2f, 5.2f });
    }
}

std::string sizeText (int w, int h) { return std::to_string (w) + " \xC3\x97 " + std::to_string (h); }

// ------------------------------------------------------------------------------------------ the overlay
ui::Box Overlay::card() const
{
    const float h = cardHeight();
    const float x = std::round ((getWidth() - cardW) / 2 + moved.x), y = std::round ((getHeight() - h) / 2.4f + moved.y);
    // (kept inside the window)
    return { std::clamp (x, 4.f, std::max (4.f, getWidth() - cardW - 4)), std::clamp (y, 4.f, std::max (4.f, getHeight() - h - 4)), cardW, h };
}

void Overlay::mouseDown (const ui::Mouse& m)
{
    grabbing = card().contains (m.position);
    movedAtGrab = moved;
}

void Overlay::mouseDrag (const ui::Mouse& m)
{
    if (! grabbing) return;
    moved = { movedAtGrab.x + m.distanceFromDragStartX(), movedAtGrab.y + m.distanceFromDragStartY() };
    resized();
    repaint();
}

void Overlay::paint (ui::Painter& g)
{
    g.fillAll (ui::Color::black().withAlpha (0.55f));
    const auto c = card();
    ui::drawCard (g, c, 12, colours::cardTop, colours::cardBottom, colours::border);
}

void Overlay::resized() { layoutCard (card()); }

bool Overlay::keyPressed (const ui::Key& k)
{
    if (k.key == ui::Key::escape) { cancel(); return true; }
    if (k.key == ui::Key::returnKey) { confirm(); return true; }
    return false;
}

void Overlay::setUpButtons()
{
    cancelButton.onClick = [this] { cancel(); };
    okButton.onClick = [this] { confirm(); };
    okButton.setColours (colours::accent, colours::accent, colours::chrome, colours::chrome);
    addAndMakeVisible (cancelButton);
    addAndMakeVisible (okButton);
}

std::optional<PrivacyPane> permissionNeeded (Engine& e, const Project& project, const Shot& shot, const std::string& sourceId)
{
    auto& s = const_cast<Shot&> (shot);
    if (const auto* v = s.findVideo (sourceId))
    {
        if (v->kind == VideoKind::camera)
            return e.cameraPermission() == Permission::granted ? std::nullopt : std::optional { PrivacyPane::camera };
        if (v->kind == VideoKind::testPattern || v->kind == VideoKind::text) return std::nullopt;
        return e.screenPermission() == Permission::granted ? std::nullopt : std::optional { PrivacyPane::screen };
    }
    if (const auto* a = project.findAudio (sourceId))
    {
        if (a->kind == AudioKind::input)
            return e.microphonePermission() == Permission::granted ? std::nullopt : std::optional { PrivacyPane::microphone };
        if (a->kind == AudioKind::testTone) return std::nullopt;
        return e.screenPermission() == Permission::granted ? std::nullopt : std::optional { PrivacyPane::screen };
    }
    return std::nullopt;
}

// ------------------------------------------------------------------------------------------ a source
SourceDialog::SourceDialog (App& a) : app (a)
{
    setUpButtons();
    for (auto* l : { &nameLabel, &modeLabel, &captureLabel, &channelsLabel, &widthLabel, &delayLabel })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (11.5f));
        addAndMakeVisible (*l);
    }
    delayNote.setColour (colours::faint);
    delayNote.setFont (uiFont (11));
    delayNote.setWrapping (true);
    delayNote.setText ("Pictures and sound are synced by when they were captured. If this picture still runs "
                       "late against the sound (some HDMI capture cards), enter how much.");
    addAndMakeVisible (delayNote);
    addAndMakeVisible (delay);
    delay.onReturnKey = [this] { confirm(); };
    measureButton.setTooltip ("Clap 5 or 6 times in front of the camera, about a second apart: Wuvi measures how much "
                              "later its picture is than its own microphone. At Record its microphone is lined up with "
                              "the other inputs, and the picture follows it.");
    measureButton.onClick = [this] { measureDelay(); };
    addChildComponent (measureButton);
    info.setColour (colours::muted);
    info.setFont (uiFont (12));
    info.setWrapping (true);
    addAndMakeVisible (info);
    addAndMakeVisible (name);
    addAndMakeVisible (capture);
    addAndMakeVisible (channels);
    addAndMakeVisible (cursor);
    capture.onChange = [this] { fillChannels(); if (video && vkind == VideoKind::camera) fillModes (0, 0); };
    cameraMode.setTooltip ("The size the camera sends. Auto: a 16:9 size first, the largest up to 4K that keeps up with the frame rate");
    sizeLabel.setColour (colours::muted);
    sizeLabel.setFont (uiFont (12));
    addAndMakeVisible (sizeLabel);
    addAndMakeVisible (cameraMode);
    sharp.setRange (0, 100, 1);
    sharp.setTextBoxWidth (56);
    sharp.textFromValue = [] (double v) { return std::to_string ((int) std::lround (v)) + " %"; };
    sharp.valueFromText = [] (const std::string& t) { try { return std::stod (t); } catch (...) { return 0.0; } };
    sharp.onValueChange = [this] { setSharpness (sharp.getValue() / 100.0); showSharpness(); };
    sharp.setTooltip ("Scaling a picture down softens it a little: this sharpens it back. 0 %: none. A picture shown at "
                      "its own size (or larger) is never sharpened");
    sharpAuto.setTooltip ("Auto: 30 % for a camera, 50 % for a screen, an app or a window");
    sharpAuto.onClick = [this] { setSharpness (-1); showSharpness(); };
    sharpLabel.setColour (colours::muted);
    sharpLabel.setFont (uiFont (12));
    for (auto* c : std::initializer_list<ui::Component*> { &sharpLabel, &sharp, &sharpAuto }) addAndMakeVisible (*c);
    stereo.addItem ("Mono", 1);
    stereo.addItem ("Stereo", 2);
    stereo.setTooltip ("Mono records one channel; stereo records a pair, always an odd channel and the next (1 + 2, 3 + 4 ...)");
    stereo.onChange = [this]
    {
        // keep the place in the list: a pair starts on its odd channel
        const int sel = channels.getSelectedId();
        fillChannelList (sel <= 0 ? 0 : (sel - (sel % 2 == 0 ? 2 : 1)) / 2);
    };
    addAndMakeVisible (stereo);
    name.onReturnKey = [this] { confirm(); };
    mode.addItem ("Desktop: a whole display", 1);
    mode.addItem ("App: one app's windows only", 2);
    mode.addItem ("Window: one window only", 3);
    mode.setTooltip ("Window: e.g. a plug-in's window in its host, without the host's window around it");
    mode.onChange = [this]
    {
        auto* shot = app.currentShot();
        const auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
        if (v == nullptr) return;
        const auto k = mode.getSelectedId() == 2 ? VideoKind::app : mode.getSelectedId() == 3 ? VideoKind::window : VideoKind::display;
        fillVideoChoices (k, *v);
        resized();
    };
    addAndMakeVisible (mode);
    settingsButton.setTooltip ("System Settings > Privacy & Security, at the switch Wuvi needs");
    settingsButton.onClick = [this]
    {
        auto* shot = app.currentShot();
        if (shot == nullptr) return;
        if (const auto pane = permissionNeeded (app.engine(), app.project(), *shot, id))
        {
            if (*pane == PrivacyPane::screen) app.engine().requestScreenPermission();
            else app.engine().openPrivacySettings (*pane);
            app.message (*pane == PrivacyPane::screen
                ? "Turn Wuvi on under Screen & System Audio Recording, then quit and open Wuvi again"
                : "Turn Wuvi on there; Wuvi picks it up right away");
        }
    };
    addChildComponent (settingsButton);
}

void SourceDialog::open (const std::string& sourceId)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    centreCard();
    id = sourceId;
    auto& engine = app.engine();
    capture.clear();
    choices.clear();
    info.setColour (colours::muted);
    if (auto* v = shot->findVideo (id))
    {
        video = true;
        vkind = v->kind;
        name.setText (v->name);
        const bool screen = v->kind == VideoKind::display || v->kind == VideoKind::app || v->kind == VideoKind::window;
        mode.setVisible (screen);
        modeLabel.setVisible (screen);
        mode.setSelectedId (v->kind == VideoKind::app ? 2 : v->kind == VideoKind::window ? 3 : 1);
        fillVideoChoices (v->kind, *v);
        cursor.setToggleState (v->showCursor);
        delay.setText (std::to_string ((int) std::lround (v->delayMs)));
        for (auto* c : std::initializer_list<ui::Component*> { &delay, &delayLabel, &delayNote }) c->setVisible (true);
        const bool camera = v->kind == VideoKind::camera || v->kind == VideoKind::testPattern;
        measureButton.setVisible (camera);
        measureButton.setEnabled (! measuring);
        delayNote.setText (camera ? "How much later the picture is than the camera's own mic. Measure: clap 5 or 6 "
                                    "times in front of it."
                                  : "Pictures and sound are synced by when they were captured. If this picture still runs "
                                    "late against the sound, enter how much.");
        cursor.setVisible (v->kind == VideoKind::display || v->kind == VideoKind::app || v->kind == VideoKind::window);
        for (auto* c : std::initializer_list<ui::Component*> { &channels, &channelsLabel, &stereo, &widthLabel }) c->setVisible (false);
        fillModes (v->modeW, v->modeH);
        sharpWas = v->sharpness;
        for (auto* c : std::initializer_list<ui::Component*> { &sharpLabel, &sharp, &sharpAuto }) c->setVisible (v->kind != VideoKind::text);
        showSharpness();
        const auto size = engine.frameSize (*v);
        std::string text = size ? "Arrives at " + sizeText (size->first, size->second) : "Not running";
        if (const auto p = engine.problem (v->id); ! p.empty()) text = p;
        else text += ". Its place, size, crop and rotation: the icon on the layer in the picture.";
        info.setText (text);
    }
    else if (auto* a = app.project().findAudio (id))
    {
        video = false;
        akind = a->kind;
        for (auto* c : std::initializer_list<ui::Component*> { &delay, &delayLabel, &delayNote, &measureButton, &sharpLabel, &sharp, &sharpAuto, &sizeLabel, &cameraMode }) c->setVisible (false);
        name.setText (a->name);
        cursor.setVisible (false);
        mode.setVisible (false);
        modeLabel.setVisible (false);
        int track = 1;
        for (const auto& x : app.project().audio) { if (x.id == id) break; ++track; }
        std::string text = "Track " + std::to_string (track) + " in the file";
        // one menu for every kind of sound: a source can become any other (an input, the Mac's sound, an app's)
        captureLabel.setText ("Device");
        audioChoices.clear();
        capture.clear();
        int selected = 0;
        auto add = [&] (AudioChoice c)
        {
            audioChoices.push_back (std::move (c));
            const auto& x = audioChoices.back();
            const int itemId = (int) audioChoices.size();
            capture.addItem (x.name, itemId, x.available);
            const bool same = x.kind == a->kind && (x.kind == AudioKind::system || x.device == a->device);
            if (same && selected == 0) selected = itemId;
        };
        capture.addSectionHeading ("Audio inputs");
        const auto inputs = engine.audioInputs();
        for (const auto& d : inputs) add ({ AudioKind::input, d.name, d.name, d.channels });
        if (a->kind == AudioKind::input && std::none_of (inputs.begin(), inputs.end(), [&] (const AudioDeviceChoice& d) { return d.name == a->device; }))
            add ({ AudioKind::input, a->device, a->device + " (not connected)", {} });
        if (inputs.empty() && a->kind != AudioKind::input) capture.addItem ("No audio inputs", 10000, false);
        capture.addSectionHeading ("The Mac's sound");
        const bool screenOk = engine.screenPermission() == Permission::granted;
        add ({ AudioKind::system, {}, "System audio (everything the Mac plays, but Wuvi)", {} });
        capture.addSectionHeading ("One app's sound");
        if (screenOk)
            for (const auto& c : engine.apps()) add ({ AudioKind::app, c.id, c.name, {} });
        else capture.addItem ("(allow screen recording first: Open Privacy Settings)", 10001, false);
        if (a->kind == AudioKind::app && selected == 0)
            add ({ AudioKind::app, a->device, (a->deviceName.empty() ? a->device : a->deviceName) + " (not running)", {} });
        if (a->kind == AudioKind::testTone)
        {
            capture.addSectionHeading ("Test");
            add ({ AudioKind::testTone, a->device, "Test tone (" + a->device + ")", {} });
        }
        capture.setSelectedId (std::max (1, selected));
        capture.setVisible (true);
        fillChannels();
        if (a->kind == AudioKind::input)
        {
            text += ". macOS asks once whether Wuvi may use audio inputs.";
            if (a->alignMs >= 0.5)
            {
                char b[160];
                std::snprintf (b, sizeof b, "\nAt the last Record it arrived %.1f ms after the shot's earliest input: "
                                            "it was moved that much earlier.", a->alignMs);
                text += b;
            }
        }
        else if (a->kind == AudioKind::system) text += ". Everything the Mac plays, in stereo (Wuvi's own sound left out).";
        else if (a->kind == AudioKind::app) text += ". That app's sound alone, in stereo.";
        if (const auto p = engine.problem (a->id); ! p.empty()) text += "\n" + p;
        info.setText (text);
    }
    else return;
    settingsButton.setVisible (permissionNeeded (engine, app.project(), *shot, id).has_value());
    setVisible (true);
    toFront();
    resized();
    name.focus();
    name.selectAll();
}

// The capture menu for a kind of video source: its displays / apps / windows / cameras; the source's own device chosen
// when it's of that kind (listed even if it's gone), else the first
void SourceDialog::fillVideoChoices (VideoKind k, const VideoSource& v)
{
    auto& engine = app.engine();
    vkind = k;
    capture.clear();
    choices.clear();
    const bool screenOk = engine.screenPermission() == Permission::granted;
    switch (k)
    {
        case VideoKind::display: choices = engine.displays(); captureLabel.setText ("Display"); break;
        case VideoKind::app: choices = engine.apps(); captureLabel.setText ("App (its windows, nothing else)"); break;
        case VideoKind::window: choices = engine.windows(); captureLabel.setText ("Window (that window alone)"); break;
        case VideoKind::camera: choices = engine.cameras(); captureLabel.setText ("Camera"); break;
        case VideoKind::testPattern: choices = { { v.device, "Test pattern", {}, v.nativeW, v.nativeH } }; captureLabel.setText ("Source"); break;
        case VideoKind::text: captureLabel.setText ("Text: double-click it in the picture to write it"); break;
    }
    bool found = false;
    for (size_t i = 0; i < choices.size(); ++i)
    {
        const auto& c = choices[i];
        capture.addItem (c.detail.empty() || k == VideoKind::window ? c.name : c.name + "   " + c.detail, (int) i + 1);
        if (k == v.kind && c.id == v.device) { capture.setSelectedId ((int) i + 1); found = true; }
    }
    if (! found && k == v.kind)
    {
        choices.push_back ({ v.device, v.deviceName.empty() ? "(not available)" : v.deviceName + " (not available)", {}, 0, 0 });
        capture.addItem (choices.back().name, (int) choices.size());
        capture.setSelectedId ((int) choices.size());
    }
    else if (! found && ! choices.empty()) capture.setSelectedId (1);
    else if (choices.empty())
    {
        // nothing to choose (no permission yet, nothing open): a note, never chosen (width -1)
        const std::string why = ! screenOk && k != VideoKind::camera ? "(allow screen recording first: Open Privacy Settings)"
                              : k == VideoKind::app ? "(no apps with windows open)" : "(none open)";
        choices.push_back ({ {}, why, {}, -1, -1 });
        capture.addItem (why, 1);
        capture.setSelectedId (1);
    }
}

const SourceDialog::AudioChoice* SourceDialog::selectedAudio() const
{
    const int i = capture.getSelectedId() - 1;
    return i >= 0 && i < (int) audioChoices.size() ? &audioChoices[(size_t) i] : nullptr;
}

// Watches the camera for 8 s while the user claps; the result goes straight into the source and the field. What's
// happening shows in the dialog itself (the window's messages are behind it).
void SourceDialog::measureDelay()
{
    auto* shot = app.currentShot();
    if (shot == nullptr || measuring) return;
    measuring = true;
    measureButton.setEnabled (false);
    const std::string sourceId = id;
    info.setColour (colours::accentLight);
    // a countdown on the button
    auto count = std::make_shared<int> (8);
    auto tickDown = std::make_shared<std::function<void()>>();
    *tickDown = [this, count, tickDown]
    {
        if (! measuring) return;
        if (*count > 0) measureButton.setButtonText ("Clap\xE2\x80\xA6 " + std::to_string (*count));
        else measureButton.setButtonText ("Measuring\xE2\x80\xA6");
        --*count;
        if (*count >= -1) ui::callAfter (1000, *tickDown);
    };
    (*tickDown)();
    info.setText ("Listening: clap 5 or 6 times where the camera sees your hands, about a second apart.");
    app.engine().measurePictureDelay (shot->id, id, 8.0, [this, sourceId] (PictureDelayResult r)
    {
        measuring = false;
        measureButton.setEnabled (true);
        measureButton.setButtonText ("Measure\xE2\x80\xA6");
        const bool here = isVisible() && id == sourceId;
        if (! r.found)
        {
            if (here) { info.setColour (colours::amber); info.setText ("Not measured: " + r.why); }
            app.message ("Picture delay not measured: " + r.why);
            return;
        }
        const int ms = (int) std::lround (r.ms);
        // straight into the source (kept whether the dialog closes with Done or Cancel), and the field
        for (auto& sh : app.project().shots)
            if (auto* v = sh.findVideo (sourceId)) { v->delayMs = ms; app.changed (false); }
        const std::string text = "Picture delay set: the picture is " + std::to_string (ms) + " ms later than "
                               + r.reference + " (" + std::to_string (r.claps) + " claps, \xC2\xB1"
                               + std::to_string ((int) std::lround (r.spreadMs)) + " ms). At Record it also follows "
                               + r.reference + " as it's lined up with the other inputs.";
        if (here)
        {
            delay.setText (std::to_string (ms));
            info.setColour (colours::accentLight);
            info.setText (text);
        }
        app.message (text);
    });
}

// The channel menu, for an input with more than one channel: each channel alone (mono), then each stereo pair, always
// an odd channel with the next one (1 + 2, 3 + 4 ...)
void SourceDialog::fillChannels()
{
    if (video) return;
    auto* shot = app.currentShot();
    const auto* a = app.project().findAudio (id);
    const auto* d = selectedAudio();
    const bool show = d != nullptr && d->kind == AudioKind::input && d->channels.size() > 1;
    for (auto* c : std::initializer_list<ui::Component*> { &channels, &channelsLabel, &stereo, &widthLabel }) c->setVisible (show);
    channels.clear();
    if (show)
    {
        const bool same = a != nullptr && a->kind == AudioKind::input && a->device == d->device;
        stereo.setSelectedId (a != nullptr && a->channels == 2 ? 2 : 1);
        fillChannelList (same ? a->firstChannel : 0);
    }
    if (isVisible()) resized();
}

// Mono: each channel ("In 3"); stereo: each pair, an odd channel and the next ("In 3 + In 4"). Ids: mono from channel
// c -> 1 + 2c, stereo from c -> 2 + 2c.
void SourceDialog::fillChannelList (int first)
{
    const auto* d = selectedAudio();
    channels.clear();
    if (d == nullptr || d->channels.size() < 2) return;
    const auto& names = d->channels;
    const int n = (int) names.size();
    const bool pair = stereo.getSelectedId() == 2;
    first = std::clamp (first, 0, n - 1);
    if (pair)
    {
        channelsLabel.setText ("Channels (a pair)");
        for (int c = 0; c + 1 < n; c += 2) channels.addItem (names[(size_t) c] + " + " + names[(size_t) c + 1], 2 + c * 2);
        const int start = std::min (first - first % 2, (n - 2) - (n - 2) % 2);
        channels.setSelectedId (2 + start * 2);
    }
    else
    {
        channelsLabel.setText ("Channel");
        for (int c = 0; c < n; ++c) channels.addItem (names[(size_t) c], 1 + c * 2);
        channels.setSelectedId (1 + first * 2);
    }
}

// Sharpness: live in the picture (the dialog's other fields wait for Done); Cancel puts it back
void SourceDialog::setSharpness (double value)
{
    auto* shot = app.currentShot();
    auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
    if (v == nullptr || v->sharpness == value) return;
    v->sharpness = value;
    app.changed (false);
}

void SourceDialog::showSharpness()
{
    auto* shot = app.currentShot();
    const auto* v = shot != nullptr ? shot->findVideo (id) : nullptr;
    if (v == nullptr) return;
    sharp.setDefault (autoSharpness (v->kind) * 100);
    sharp.setValue (sharpnessOf (*v) * 100, false);
    sharpAuto.setEnabled (v->sharpness >= 0);
    sharpLabel.setText (v->sharpness < 0 ? "Sharpness (when the picture is made smaller): Auto"
                                         : "Sharpness (when the picture is made smaller)");
}

void SourceDialog::cancelled()
{
    if (video) setSharpness (sharpWas);
}

// A camera's sizes (shown when it has more than one): "Auto (1920 x 1080)", then each, largest first
void SourceDialog::fillModes (int keepW, int keepH)
{
    cameraMode.clear();
    modeList.clear();
    const int i = capture.getSelectedId() - 1;
    const bool camera = video && vkind == VideoKind::camera && i >= 0 && i < (int) choices.size() && choices[(size_t) i].width >= 0;
    if (camera) modeList = app.engine().cameraModes (choices[(size_t) i].id);
    const bool show = modeList.size() > 1;
    sizeLabel.setVisible (show);
    cameraMode.setVisible (show);
    if (show)
    {
        const auto [aw, ah] = app.engine().cameraAutoMode (choices[(size_t) i].id);
        cameraMode.addItem (aw > 0 ? "Auto (" + sizeText (aw, ah) + ")" : "Auto", 1);
        cameraMode.setSelectedId (1);
        for (size_t k = 0; k < modeList.size(); ++k)
        {
            const auto& md = modeList[k];
            const auto rate = std::to_string ((int) std::lround (md.maxRate));
            cameraMode.addItem (sizeText (md.width, md.height) + "   up to " + rate + " fps", (int) k + 2);
            if (md.width == keepW && md.height == keepH) cameraMode.setSelectedId ((int) k + 2);
        }
    }
    resized();
}

float SourceDialog::cardHeight() const
{
    return 52 + 60 + (mode.isVisible() ? 60 : 0) + (cameraMode.isVisible() ? 60 : 0) + (capture.isVisible() ? 60 : 30) + (channels.isVisible() ? 58 : 0) + (cursor.isVisible() ? 34 : 0)
         + (delay.isVisible() ? 64 : 0) + (sharp.isVisible() ? 60 : 0) + (measureButton.isVisible() ? 92 : 56) + 60;   // (a camera: room for a measurement's report)
}

void SourceDialog::layoutCard (ui::Box c)
{
    const float m = 22, w = c.w - 2 * m;
    float y = c.y + 52;
    nameLabel.setBounds (c.x + m, y, w, 14);
    name.setBounds (c.x + m, y + 17, w, 30);
    y += 60;
    if (mode.isVisible())
    {
        modeLabel.setBounds (c.x + m, y, w, 14);
        mode.setBounds (c.x + m, y + 17, w, 30);
        y += 60;
    }
    captureLabel.setBounds (c.x + m, y, w, 14);
    capture.setBounds (c.x + m, y + 17, w, 30);
    y += capture.isVisible() ? 60 : 30;
    if (cameraMode.isVisible())
    {
        sizeLabel.setBounds (c.x + m, y, w, 14);
        cameraMode.setBounds (c.x + m, y + 17, w, 30);
        y += 60;
    }
    if (channels.isVisible())
    {
        // mono / stereo first, then which channel (or pair)
        const float sw = 130;
        widthLabel.setBounds (c.x + m, y, sw, 14);
        stereo.setBounds (c.x + m, y + 17, sw, 30);
        channelsLabel.setBounds (c.x + m + sw + 12, y, w - sw - 12, 14);
        channels.setBounds (c.x + m + sw + 12, y + 17, w - sw - 12, 30);
        y += 58;
    }
    if (cursor.isVisible())
    {
        cursor.setBounds (c.x + m, y, w, 24);
        y += 34;
    }
    if (delay.isVisible())
    {
        delayLabel.setBounds (c.x + m, y, 140, 14);
        delay.setBounds (c.x + m, y + 17, 80, 30);
        float nx = c.x + m + 92;
        if (measureButton.isVisible())
        {
            measureButton.setBounds (nx, y + 17, 96, 30);
            nx += 108;
        }
        delayNote.setBounds (nx, y + 12, c.getRight() - m - nx, 44);
        y += 64;
    }
    if (sharp.isVisible())
    {
        sharpLabel.setBounds (c.x + m, y, w, 14);
        sharp.setBounds (c.x + m, y + 17, w - 76, 30);
        sharpAuto.setBounds (c.getRight() - m - 66, y + 17, 66, 30);
        y += 60;
    }
    info.setBounds (c.x + m, y, w, c.getBottom() - 60 - y);
    settingsButton.setBounds (c.x + m, c.getBottom() - 50, 180, 32);
    okButton.setBounds (c.getRight() - m - 90, c.getBottom() - 50, 90, 32);
    cancelButton.setBounds (c.getRight() - m - 90 - 10 - 90, c.getBottom() - 50, 90, 32);
}

void SourceDialog::paint (ui::Painter& g)
{
    Overlay::paint (g);
    const auto c = card();
    g.setColour (video ? colours::accentLight : colours::amber);
    g.setFont (uiFont (10.5f, true));
    g.drawText (video ? "VIDEO" : "AUDIO", { c.x + 22, c.y + 20, 50, 18 });
    g.setColour (colours::text);
    g.setFont (uiFont (16, true));
    g.drawText ("Edit source", { c.x + 72, c.y + 18, 300, 22 });
}

void SourceDialog::confirm()
{
    auto* shot = app.currentShot();
    if (shot == nullptr) { cancel(); return; }
    const auto n = name.getText();
    if (auto* v = shot->findVideo (id))
    {
        const int i = capture.getSelectedId() - 1;
        const bool pick = i >= 0 && i < (int) choices.size() && choices[(size_t) i].width >= 0;
        const bool typed = ! n.empty() && n != v->name;   // the user gave it a new name
        if (pick && (choices[(size_t) i].id != v->device || vkind != v->kind))
        {
            const auto& ch = choices[(size_t) i];
            // a name the user didn't choose ("Display 2", or the old app's / window's) follows the new capture
            const bool givenName = v->name.rfind ("Display ", 0) == 0
                                || v->name == v->deviceName.substr (0, std::min<size_t> (v->deviceName.size(), 40));
            v->kind = vkind;
            v->device = ch.id;
            v->deviceName = ch.name;
            if (givenName && ! typed)
                v->name = vkind != VideoKind::display ? ch.name.substr (0, std::min<size_t> (ch.name.size(), 40))
                        : v->name.rfind ("Display ", 0) == 0 ? v->name : Project::freeName (*shot, "Display");
            if (ch.width > 0 && ch.height > 0) geometry::setNativeSize (*v, ch.width, ch.height);
            app.sourceChanged (v->id);   // (lined up with the shot's small pictures)
        }
        if (typed) v->name = n;
        // the camera's mode (Auto: 0 x 0); its picture's real size follows once it arrives (checkFrameSizes)
        if (v->kind == VideoKind::camera && cameraMode.isVisible())
        {
            const int k = cameraMode.getSelectedId() - 2;
            const int mw = k >= 0 && k < (int) modeList.size() ? modeList[(size_t) k].width : 0;
            const int mh = k >= 0 && k < (int) modeList.size() ? modeList[(size_t) k].height : 0;
            if (mw != v->modeW || mh != v->modeH)
            {
                v->modeW = mw;
                v->modeH = mh;
                app.sourceChanged (v->id);
            }
        }
        v->showCursor = cursor.getToggleState();
        try { v->delayMs = std::clamp (std::stod (delay.getText()), -1000.0, 2000.0); } catch (...) {}
    }
    else if (auto* a = app.project().findAudio (id))
    {
        const bool typed = ! n.empty() && n != a->name;
        if (const auto* d = selectedAudio(); d != nullptr && d->available)
        {
            // what it becomes: the device, mono / stereo, the first channel
            int count = 2, first = 0;
            if (d->kind == AudioKind::input)
            {
                if (d->channels.size() > 1)
                {
                    const int sel = std::max (1, channels.getSelectedId());
                    count = stereo.getSelectedId() == 2 ? 2 : 1;
                    first = (sel - (sel % 2 == 0 ? 2 : 1)) / 2;
                }
                else if (d->channels.size() == 1) count = 1;
                else { count = a->channels; first = a->firstChannel; }   // (not connected: as it was)
            }
            else if (d->kind == AudioKind::testTone) { count = a->channels; }
            const bool changes = d->kind != a->kind || d->device != a->device || count != a->channels || first != a->firstChannel;
            if (changes && app.recording() && count != a->channels)
                app.message ("Mono / stereo can't change while recording (the file's tracks are set)");
            else if (changes)
            {
                // a name Wuvi gave (not one typed) follows the new sound
                const bool givenName = a->name == "System audio" || a->name == "Test tone" || a->name.rfind ("Mic ", 0) == 0
                                    || a->name.rfind ("Input ", 0) == 0
                                    || (! a->deviceName.empty() && a->name == a->deviceName.substr (0, std::min<size_t> (a->deviceName.size(), 30)));
                const bool kindChanged = d->kind != a->kind || count != a->channels;
                a->kind = d->kind;
                a->device = d->kind == AudioKind::system ? std::string() : d->device;
                a->deviceName = d->kind == AudioKind::system ? std::string() : d->kind == AudioKind::input ? d->device : d->name;
                a->channels = count;
                a->firstChannel = first;
                if (givenName && ! typed && kindChanged)
                {
                    if (d->kind == AudioKind::system) a->name = "System audio";
                    else if (d->kind == AudioKind::app) a->name = d->name.substr (0, std::min<size_t> (d->name.size(), 30));
                    else if (d->kind == AudioKind::input) a->name = Project::freeName (*shot, count == 2 ? "Input" : "Mic");
                }
                else if (givenName && ! typed && d->kind == AudioKind::app)
                    a->name = d->name.substr (0, std::min<size_t> (d->name.size(), 30));
            }
        }
        if (typed) a->name = n;
    }
    setVisible (false);
    app.changed (true);
}

// ------------------------------------------------------------------------------------------ a shot
namespace
{
const std::pair<int, int> shotSizes[] = { { 1920, 1080 }, { 1280, 720 }, { 2560, 1440 }, { 3840, 2160 },
                                          { 1080, 1920 }, { 1080, 1350 }, { 1080, 1080 } };
const char* shotSizeNames[] = { "HD", "720p", "1440p", "4K UHD", "Vertical (9:16)", "Portrait (4:5)", "Square" };
} // namespace

QuitDialog::QuitDialog()
{
    setUpButtons();
    okButton.setColours (colours::record, colours::record, ui::argb (0xffffffff), ui::argb (0xffffffff));
    text.setFont (uiFont (13));
    text.setColour (colours::textSoft);
    text.setWrapping (true);
    addAndMakeVisible (text);
}

void QuitDialog::open (bool recording, bool streaming)
{
    centreCard();
    waiting = false;
    cancelButton.setEnabled (true);
    okButton.setEnabled (true);
    show (recording, streaming);
    setVisible (true);
    toFront();
    resized();
}

void QuitDialog::show (bool recording, bool streaming)
{
    if (waiting) return;
    title = recording && streaming ? "Wuvi is recording and streaming" : recording ? "Wuvi is recording" : "Wuvi is streaming";
    text.setText (recording && streaming ? "Are you sure you want to quit? The recording will be saved, and the stream will end for its viewers."
                  : recording            ? "Are you sure you want to quit? What was recorded so far will be saved."
                                         : "Are you sure you want to quit? The stream will end for its viewers.");
    okButton.setButtonText (recording && streaming ? "Stop recording, streaming and quit" : recording ? "Stop recording and quit" : "Stop streaming and quit");
    resized();
    repaint();
}

void QuitDialog::finishing()
{
    waiting = true;
    title = "Saving the recording\xE2\x80\xA6";
    text.setText ("Wuvi quits as soon as the file is complete.");
    cancelButton.setEnabled (false);
    okButton.setEnabled (false);
    repaint();
}

void QuitDialog::layoutCard (ui::Box c)
{
    const float m = 22, w = std::min (c.w - 2 * m - 90, ui::textWidth (okButton.getButtonText(), uiFont (13, true)) + 36);
    text.setBounds (c.x + m, c.y + 52, c.w - 2 * m, 44);
    okButton.setBounds (c.getRight() - m - w, c.getBottom() - 50, w, 32);
    cancelButton.setBounds (c.getRight() - m - w - 10 - 80, c.getBottom() - 50, 80, 32);
}

void QuitDialog::paint (ui::Painter& g)
{
    Overlay::paint (g);
    const auto c = card();
    g.setColour (colours::text);
    g.setFont (uiFont (16, true));
    g.drawText (title, { c.x + 22, c.y + 18, c.w - 44, 22 });
}

bool QuitDialog::keyPressed (const ui::Key& k)
{
    if (k.key == ui::Key::escape && ! waiting) cancel();
    return true;
}

ShotDialog::ShotDialog (App& a) : app (a)
{
    setUpButtons();
    for (auto* l : { &presetLabel, &nameLabel, &sizeLabel, &timesLabel })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (11.5f));
        addAndMakeVisible (*l);
    }
    timesLabel.setJustification (ui::Align::centred);
    for (auto* f : { &name, &width, &height }) addAndMakeVisible (*f);
    int i = 1;
    for (const auto& [w, h] : shotSizes)
    {
        presets.addItem (std::string (shotSizeNames[i - 1]) + "   " + sizeText (w, h), i);
        ++i;
    }
    presets.setTextWhenNothingSelected ("Custom");
    presets.onChange = [this]
    {
        const int k = presets.getSelectedId() - 1;
        if (k < 0) return;
        width.setText (std::to_string (shotSizes[k].first));
        height.setText (std::to_string (shotSizes[k].second));
    };
    addAndMakeVisible (presets);
    i = 1;
    for (const auto& p : arrange::presets())
    {
        std::string text = p.name;
        if (p.preset != arrange::Preset::empty)
            text += p.camera ? "   display, camera, mic, Mac sound" : "   display, mic, Mac sound";
        shotPreset.addItem (text, i++);
    }
    shotPreset.onChange = [this] { presetChosen(); };
    addAndMakeVisible (shotPreset);
    name.onReturnKey = [this] { confirm(); };
}

std::string ShotDialog::freeShotName (const std::string& stem) const
{
    const auto& shots = app.project().shots;
    auto taken = [&] (const std::string& n)
    {
        return std::any_of (shots.begin(), shots.end(), [&] (const Shot& x) { return x.name == n; });
    };
    if (stem != "Shot" && ! taken (stem)) return stem;
    for (int k = stem == "Shot" ? 1 : 2;; ++k)
        if (const auto n = stem + " " + std::to_string (k); ! taken (n)) return n;
}

void ShotDialog::presetChosen()
{
    const int k = shotPreset.getSelectedId() - 1;
    if (k < 0 || k >= (int) arrange::presets().size()) return;
    const auto& p = arrange::presets()[(size_t) k];
    if (name.getText() == autoName)
    {
        autoName = freeShotName ("Shot");   // (the owner, 2026-12-15: a new shot is "Shot N", whatever it starts from)
        name.setText (autoName);
    }
    if (p.preset == arrange::Preset::empty) return;
    const int w = p.vertical ? 1080 : 1920, h = p.vertical ? 1920 : 1080;
    width.setText (std::to_string (w));
    height.setText (std::to_string (h));
    for (int j = 0; j < (int) std::size (shotSizes); ++j)
        if (shotSizes[j].first == w && shotSizes[j].second == h) presets.setSelectedId (j + 1);
}

void ShotDialog::open (const std::string& shotId)
{
    centreCard();
    id = shotId;
    const Shot* s = id.empty() ? nullptr : app.project().findShot (id);
    if (s == nullptr) id.clear();
    autoName = s != nullptr ? std::string() : freeShotName ("Shot");
    name.setText (s != nullptr ? s->name : autoName);
    const int w = s != nullptr ? s->width : 1920, h = s != nullptr ? s->height : 1080;
    width.setText (std::to_string (w));
    height.setText (std::to_string (h));
    presets.setSelectedId (0);
    for (int k = 0; k < (int) std::size (shotSizes); ++k)
        if (shotSizes[k].first == w && shotSizes[k].second == h) presets.setSelectedId (k + 1);
    shotPreset.setSelectedId (1);
    presetLabel.setVisible (s == nullptr);
    shotPreset.setVisible (s == nullptr);
    okButton.setButtonText (s != nullptr ? "Done" : "Create");
    const bool locked = s != nullptr && app.recording();
    width.setReadOnly (locked);
    height.setReadOnly (locked);
    presets.setEnabled (! locked);
    setVisible (true);
    toFront();
    resized();
    name.focus();
    name.selectAll();
}

void ShotDialog::layoutCard (ui::Box c)
{
    const float m = 22, w = c.w - 2 * m;
    float y = c.y + 52;
    if (id.empty())
    {
        presetLabel.setBounds (c.x + m, y, w, 14);
        shotPreset.setBounds (c.x + m, y + 17, w, 30);
        y += 60;
    }
    nameLabel.setBounds (c.x + m, y, w, 14);
    name.setBounds (c.x + m, y + 17, w, 30);
    y += 60;
    sizeLabel.setBounds (c.x + m, y, w, 14);
    presets.setBounds (c.x + m, y + 17, 200, 30);
    width.setBounds (c.x + m + 212, y + 17, 84, 30);
    timesLabel.setBounds (c.x + m + 296, y + 17, 18, 30);
    height.setBounds (c.x + m + 314, y + 17, w - 314, 30);
    noteY = y + 68 - c.y;
    okButton.setBounds (c.getRight() - m - 90, c.getBottom() - 50, 90, 32);
    cancelButton.setBounds (c.getRight() - m - 90 - 10 - 90, c.getBottom() - 50, 90, 32);
}

void ShotDialog::paint (ui::Painter& g)
{
    Overlay::paint (g);
    const auto c = card();
    g.setColour (colours::text);
    g.setFont (uiFont (16, true));
    g.drawText (id.empty() ? "New shot" : "Shot", { c.x + 22, c.y + 18, 300, 22 });
    g.setColour (colours::muted);
    g.setFont (uiFont (11.5f));
    g.drawText ("Each shot records its own file at this size.", { c.x + 22, c.y + noteY, c.w - 44, 16 });
}

// The preset's sources: the main display, the first camera, the default input and the Mac's sound. What macOS hasn't
// allowed yet is asked for; a camera found only after that is filled in then.
void ShotDialog::addPresetSources (Shot& shot, int presetIndex)
{
    if (presetIndex < 0 || presetIndex >= (int) arrange::presets().size()) return;
    const auto& p = arrange::presets()[(size_t) presetIndex];
    if (p.preset == arrange::Preset::empty) return;
    auto& engine = app.engine();
    arrange::PresetDevices d;
    if (const auto displays = engine.displays(); ! displays.empty())
    {
        d.displayId = displays.front().id;
        d.displayName = displays.front().name;
        d.displayW = displays.front().width;
        d.displayH = displays.front().height;
    }
    if (p.camera)
        if (const auto cams = engine.cameras(); ! cams.empty())
        {
            d.cameraId = cams.front().id;
            d.cameraName = cams.front().name;
            d.cameraW = cams.front().width;
            d.cameraH = cams.front().height;
        }
    d.micDevice = engine.defaultAudioInput();
    arrange::applyPreset (app.project(), shot, p.preset, d);

    std::string ask;
    if (engine.screenPermission() != Permission::granted)
    {
        engine.requestScreenPermission();
        ask = "Turn Wuvi on under Screen & System Audio Recording, then quit and open Wuvi again";
    }
    const bool askCamera = p.camera && engine.cameraPermission() == Permission::notAsked;
    if (askCamera || engine.microphonePermission() == Permission::notAsked)
    {
        const std::string shotId = shot.id;
        engine.requestCameraAndMicrophone ([this, shotId]
        {
            auto* s = app.project().findShot (shotId);
            if (s == nullptr) return;
            const auto cams = app.engine().cameras();
            bool filled = false;
            for (auto& v : s->video)
                if (v.kind == VideoKind::camera && v.device.empty() && ! cams.empty())
                {
                    v.device = cams.front().id;
                    v.deviceName = cams.front().name;
                    if (cams.front().width > 0) { v.nativeW = cams.front().width; v.nativeH = cams.front().height; }
                    filled = true;
                }
            if (filled) arrange::apply (*s, std::max (0, s->arrangement));
            app.changed (true);
        });
    }
    if (! ask.empty()) app.message (ask);
}

void ShotDialog::confirm()
{
    auto& p = app.project();
    auto toInt = [] (const std::string& s, int fallback)
    {
        try { return std::clamp ((int) std::stol (s), 16, 8192); } catch (...) { return fallback; }
    };
    const int w = toInt (width.getText(), 1920) & ~1, h = toInt (height.getText(), 1080) & ~1;
    auto n = name.getText();
    if (id.empty())
    {
        auto& s = p.addShot (n, w, h);
        addPresetSources (s, shotPreset.getSelectedId() - 1);
        const auto newId = s.id;
        setVisible (false);
        app.changed (true);
        app.selectShot (newId);
        return;
    }
    if (auto* s = p.findShot (id))
    {
        if (! n.empty()) s->name = n;
        if (! app.recording() && (s->width != w || s->height != h))
        {
            const double kx = (double) w / s->width, ky = (double) h / s->height, k = std::min (kx, ky);
            for (auto& v : s->video)
            {
                const double cx = (v.layer.x + v.layer.w / 2) * kx, cy = (v.layer.y + v.layer.h / 2) * ky;
                v.layer.w *= k; v.layer.h *= k;
                v.layer.x = cx - v.layer.w / 2; v.layer.y = cy - v.layer.h / 2;
            }
            s->width = w;
            s->height = h;
        }
    }
    setVisible (false);
    app.changed (true);
}
} // namespace wuvi
