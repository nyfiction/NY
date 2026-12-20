#include "SourcesPanel.h"
#include "Metal.h"
#include "Core/Arrange.h"
#include "Core/Geometry.h"
#include <cmath>

namespace wuvi
{
namespace
{
constexpr float rowH = 31;

std::string stemFor (VideoKind k)
{
    switch (k)
    {
        case VideoKind::display: return "Display";
        case VideoKind::app: return "App";
        case VideoKind::window: return "Window";
        case VideoKind::camera: return "Camera";
        case VideoKind::testPattern: return "Test pattern";
        case VideoKind::text: return "Text";
    }
    return "Video";
}
} // namespace

SourcesPanel::SourcesPanel (App& a, Kind k) : app (a), kind (k)
{
    plusVideo.onClick = [this] { addVideo(); };
    plusAudio.onClick = [this] { addAudio(); };
    plusVideo.setTooltip ("Add a display, an app, a window or a camera to this shot");
    plusAudio.setTooltip ("Add an audio input, the Mac's sound or one app's sound: each is its own track in the file");
    setTooltip ("Drag a picture's row up or down: the top one is in front in the shot. Its number's key (1 .. 9, 0) turns it on / off");
    plusText.onClick = [this] { addText(); };
    plusText.setTooltip ("Add a text (a title): double-click it in the picture to write it");
    for (auto* b : { &plusVideo, &plusAudio, &plusText })
    {
        b->setFont (uiFont (11.5f));
        addAndMakeVisible (*b);
    }
    plusAudio.setVisible (kind == Kind::sounds);
    plusVideo.setVisible (kind == Kind::pictures);
    plusText.setVisible (kind == Kind::pictures);
    plusAudio.setTooltip ("Add an audio input, the Mac's sound or one app's sound: every shot records it, each its own track");
    if (kind == Kind::sounds) setTooltip ("The project's sound: the same in every shot. Click a name in the mixer for the big mixer");
}

void SourcesPanel::refresh()
{
    plusAudio.setEnabled (! app.recording());   // (a file's tracks are fixed once it starts)
    repaint();
}

std::vector<SourcesPanel::Row> SourcesPanel::rows() const
{
    std::vector<Row> out;
    auto* shot = const_cast<App&> (app).currentShot();
    const float top = listTop();
    float y = top - scroll;
    auto add = [&] (const std::string& id, bool video, const std::string& name, bool text, bool muted)
    {
        Row r;
        r.id = id;
        r.video = video;
        r.text = text;
        r.muted = muted;
        r.name = name;
        r.box = { 12, y, getWidth() - 24, rowH };
        r.mute = { r.box.x + 2, y + 5, 22, 22 };
        r.remove = { r.box.getRight() - 22, y + 5, 22, 22 };
        r.edit = { r.remove.x - 6 - 44, y + 5, 44, 22 };
        out.push_back (r);
        y += rowH;
    };
    // (the list's top is the front: the shot's last video source)
    if (kind == Kind::pictures && shot != nullptr)
        {
        int key = 0;
        for (auto v = shot->video.rbegin(); v != shot->video.rend(); ++v)
        {
            add (v->id, true, v->name, v->kind == VideoKind::text, ! v->layer.visible);
            if (++key <= 10) out.back().key = key;
        }
    }
    if (kind == Kind::sounds)
        for (const auto& a : app.project().audio) add (a.id, false, a.name, false, a.mute);
    return out;
}

void SourcesPanel::paint (ui::Painter& g)
{
    const float top = listTop();
    if (kind == Kind::pictures)
    {
        // the shot's own: edged in the accent, as the shot chosen in the list above
        metal::drawPlate (g, getLocalBox().withTrimmedBottom (2), 6, colours::accent.withAlpha (0.7f));
        // its title: the shot's name (the owner, 2026-12-15)
        auto* shot = app.currentShot();
        g.setColour (colours::text);
        g.setFont (uiFont (14, true));
        g.drawText (shot != nullptr ? shot->name : "No shot", { 14, 9, getWidth() - 28, 18 });
        g.setColour (colours::accentLight);
        g.setFont (uiFont (11.5f));
        g.drawText ("Its pictures (this shot only)", { 14, 30, getWidth() - 28, 16 });
    }
    else
    {
        drawPanelCard (g, getLocalBox().withTrimmedBottom (2));
        drawHeading (g, "SOUND SOURCES", { 14, 13, 160, 14 });
    }
    metal::drawBed (g, { 7, top - 3, getWidth() - 14, getHeight() - top - 5 });   // (the list: no metal under it)
    g.save();
    g.clipTo ({ 0, top - 1, getWidth(), getHeight() - top - 9 });
    const auto list = rows();
    if (list.empty())
    {
        g.setColour (colours::faint);
        g.setFont (uiFont (12));
        g.drawText (kind == Kind::pictures ? "No pictures yet" : "No sound yet", { 14, top + 6, 200, 20 });
    }
    for (const auto& r : list)
    {
        if (dragging && r.id == dragId)
        {
            g.setColour (colours::accent.withAlpha (0.14f));
            g.fillRoundedRect (r.box.reduced (0, 1), 4);
        }
        g.setColour (colours::line);
        g.fillRect (r.box.x, r.box.y, r.box.w, 1);
        // Mute (as the mixer's M: amber when on)
        ui::drawRaised (g, r.mute, 4, r.muted ? colours::amber : colours::button, colours::border);
        g.setColour (r.muted ? colours::chrome : colours::muted);
        g.setFont (uiFont (10, true));
        g.drawText ("M", r.mute, ui::Align::centred);
        // a picture's key (the owner, 2026-12-18): 1 .. 9, 0 turn it on / off, as this M; a small number in its tag
        if (r.video && r.key > 0)
        {
            g.setColour (r.muted ? colours::faint : colours::textSoft);
            g.setFont (ui::monoFont (9.5f));
            g.drawText (std::to_string (r.key % 10), { r.mute.getRight() + 1, r.box.y + rowH / 2 - 7, 10, 14 }, ui::Align::centred);
        }
        {
            // the kind: an outlined tag in its colour
            const auto kc = r.text ? colours::textSource : r.video ? colours::accentLight : colours::amber;
            const ui::Box tag { r.mute.getRight() + (r.video ? 13 : 6), r.box.y + rowH / 2 - 9, 44, 18 };
            g.setColour (kc.withAlpha (0.12f));
            g.fillRoundedRect (tag, 4);
            g.setColour (kc.withAlpha (0.55f));
            g.drawRoundedRect (tag.reduced (0.5f), 4, 1);
            g.setColour (kc);
            g.setFont (uiFont (9.5f, true));
            g.drawText (r.text ? "TEXT" : r.video ? "VIDEO" : "AUDIO", tag, ui::Align::centred);
        }
        const bool problem = ! app.engine().problem (r.id).empty();
        float nx = r.mute.getRight() + (r.video ? 13 : 6) + 50;
        if (problem)
        {
            g.setColour (colours::danger);
            g.fillEllipse ({ nx, r.box.y + rowH / 2 - 3.5f, 7, 7 });
            nx += 13;
        }
        g.setColour (r.muted ? colours::faint : colours::text);
        g.setFont (uiFont (13, true));
        g.drawText (r.name, { nx, r.box.y, r.edit.x - nx - 8, rowH });
        // Edit, remove
        ui::drawRaised (g, r.edit, 4, colours::button, colours::border);
        ui::drawRaised (g, r.remove, 4, colours::button, colours::border);
        g.setColour (colours::textSoft);
        g.setFont (uiFont (11));
        g.drawText ("Edit", r.edit, ui::Align::centred);
        g.setColour (colours::muted);
        const auto c = r.remove.getCentre();
        g.drawLine (c.x - 4, c.y - 4, c.x + 4, c.y + 4, 1.6f);
        g.drawLine (c.x + 4, c.y - 4, c.x - 4, c.y + 4, 1.6f);
    }
    if (dragging)
    {
        // where it would go
        const float y = listTop() - scroll + dropAt * rowH;
        g.setColour (colours::accentLight);
        g.fillRoundedRect ({ 12, y - 1.5f, getWidth() - 24, 3 }, 1.5f);
    }
    g.restore();
}

void SourcesPanel::resized()
{
    plusAudio.setBounds (getWidth() - 12 - 66, 8, 66, 24);
    plusVideo.setBounds (12, 52, 70, 24);
    plusText.setBounds (12 + 70 + 6, 52, 62, 24);
}

void SourcesPanel::mouseWheelMove (const ui::Mouse& m)
{
    const float top = listTop();
    const float content = (float) rows().size() * rowH, view = getHeight() - top - 6;
    scroll = std::clamp (scroll - m.wheelY, 0.f, std::max (0.f, content - view));
    repaint();
}

void SourcesPanel::mouseDown (const ui::Mouse& m)
{
    for (const auto& r : rows())
    {
        if (r.box.y < listTop() - 1 || ! r.box.contains (m.position)) continue;
        // (a source that can't run: one click opens its dialog, which says why and can open System Settings)
        if (r.mute.contains (m.position)) { toggleMute (r.id); return; }
        const bool problem = ! app.engine().problem (r.id).empty();
        if (r.text && (r.edit.contains (m.position) || m.clicks == 2)) app.editText (r.id);
        else if (r.edit.contains (m.position) || m.clicks == 2 || (problem && ! r.remove.contains (m.position))) app.editSource (r.id);
        else if (r.remove.contains (m.position)) remove (r.id);
        else if (r.video && m.clicks == 1) { dragId = r.id; dropAt = 0; }   // (may be dragged)
        return;
    }
}

int SourcesPanel::dropPlace (float y) const
{
    auto* shot = const_cast<App&> (app).currentShot();
    const int n = shot != nullptr ? (int) shot->video.size() : 0;
    return std::clamp ((int) std::lround ((y - (listTop() - scroll)) / rowH), 0, n);
}

void SourcesPanel::mouseDrag (const ui::Mouse& m)
{
    if (dragId.empty()) return;
    if (! dragging && std::abs (m.distanceFromDragStartY()) < 4) return;
    dragging = true;
    dropAt = dropPlace (m.y());
    repaint();
}

void SourcesPanel::mouseUp (const ui::Mouse& m)
{
    if (dragging) moveVideo (dragId, dropPlace (m.y()));
    dragging = false;
    dragId.clear();
    repaint();
}

// `place`: among the picture rows as listed (0 = above the top one, the front; n = below the last, the back)
void SourcesPanel::moveVideo (const std::string& id, int place)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    std::vector<VideoSource> listed (shot->video.rbegin(), shot->video.rend());
    const auto it = std::find_if (listed.begin(), listed.end(), [&] (const VideoSource& v) { return v.id == id; });
    if (it == listed.end()) return;
    const int from = (int) (it - listed.begin());
    if (place == from || place == from + 1) return;   // (where it is)
    VideoSource moving = *it;
    listed.erase (it);
    listed.insert (listed.begin() + (place > from ? place - 1 : place), std::move (moving));
    shot->video.assign (listed.rbegin(), listed.rend());
    app.changed (true);
}

void SourcesPanel::toggleMute (const std::string& id)
{
    auto* shot = app.currentShot();
    if (auto* v = shot != nullptr ? shot->findVideo (id) : nullptr) v->layer.visible = ! v->layer.visible;   // (the layer dialog's Hide)
    else if (auto* a = app.project().findAudio (id)) a->mute = ! a->mute;                                    // (the mixer's M)
    else return;
    app.changed (true);
    repaint();
}

void SourcesPanel::remove (const std::string& id)
{
    const bool audio = app.project().findAudio (id) != nullptr;
    if (audio && app.recording()) { app.message ("Audio sources can't be removed while recording (the file's tracks are set)"); return; }
    if (auto* shot = app.currentShot()) std::erase_if (shot->video, [&] (const VideoSource& v) { return v.id == id; });
    std::erase_if (app.project().audio, [&] (const AudioSource& a) { return a.id == id; });
    app.changed (true);
}

void SourcesPanel::addVideoSource (VideoKind kind, const Choice& c)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    VideoSource v;
    v.id = app.project().newId ('v');
    v.kind = kind;
    v.device = c.id;
    v.deviceName = c.name;
    v.name = kind == VideoKind::display || kind == VideoKind::camera ? Project::freeName (*shot, stemFor (kind))
           : c.name.substr (0, std::min<size_t> (c.name.size(), 40));
    v.nativeW = c.width;
    v.nativeH = c.height;
    if (v.nativeW <= 0 || v.nativeH <= 0) { v.nativeW = 1920; v.nativeH = 1080; }
    arrange::placeNew (v, *shot);   // (lined up with the small pictures there)
    shot->video.push_back (v);
    app.changed (true);
}

void SourcesPanel::addAudioSource (AudioSource a)
{
    a.id = app.project().newId ('a');
    app.project().audio.push_back (a);
    app.changed (true);
}

void SourcesPanel::addVideo()
{
    auto& engine = app.engine();
    ui::PopupMenu m;
    const bool screenOk = engine.screenPermission() == Permission::granted;
    auto listMenu = [&] (VideoKind kind, const std::vector<Choice>& choices, const std::string& none)
    {
        ui::PopupMenu sub;
        for (const auto& c : choices)
            sub.addItem (c.detail.empty() || kind == VideoKind::window ? c.name : c.name + "   " + c.detail,
                         [this, kind, c] { addVideoSource (kind, c); });
        if (choices.empty()) sub.addItem (none, [] {}, false);
        return sub;
    };
    // Display: three ways to show the screen (the owner, 2026-12-13): Desktop (a whole display), App (one app's
    // windows, nothing else), Window (one window, e.g. a plug-in's window in its host, without the host around it)
    ui::PopupMenu display;
    display.addSectionHeader ("Desktop: a whole display");
    const auto displays = engine.displays();
    for (const auto& c : displays)
        display.addItem (c.detail.empty() ? c.name : c.name + "   " + c.detail, [this, c] { addVideoSource (VideoKind::display, c); });
    if (displays.empty()) display.addItem ("No displays", [] {}, false);
    display.addSeparator();
    if (screenOk)
    {
        display.addSubMenu ("App: one app's windows only", listMenu (VideoKind::app, engine.apps(), "No apps with windows"));
        display.addSubMenu ("Window: one window only", listMenu (VideoKind::window, engine.windows(), "No windows"));
    }
    else
    {
        display.addItem ("App, Window: allow screen recording first\xE2\x80\xA6", [this]
        {
            app.engine().requestScreenPermission();
            app.message ("Turn Wuvi on under Screen & System Audio Recording, then quit and open Wuvi again");
        });
    }
    m.addSubMenu ("Display", display);
    if (engine.cameraPermission() == Permission::denied)
        m.addItem ("Camera: allow the camera in System Settings\xE2\x80\xA6", [this]
        {
            app.engine().openPrivacySettings (PrivacyPane::camera);
            app.message ("Turn Wuvi on under Camera, then + Video again");
        });
    else if (engine.cameraPermission() == Permission::notAsked)
        m.addItem ("Camera: allow the camera first\xE2\x80\xA6", [this]
        {
            app.engine().requestCameraAndMicrophone ([this] { app.message ("Camera access answered: + Video again to choose one"); });
        });
    else
        m.addSubMenu ("Camera", listMenu (VideoKind::camera, engine.cameras(), "No cameras"));
    m.addSeparator();
    m.addItem ("Test pattern", [this] { addVideoSource (VideoKind::testPattern, { "1920x1080", "Test pattern", {}, 1920, 1080 }); });
    m.showUnder (plusVideo);
}

// A title: "Title" (white, bold, 120 px), at its natural size, in the middle of the shot, in front
void SourcesPanel::addText()
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    VideoSource v;
    v.id = app.project().newId ('v');
    v.kind = VideoKind::text;
    v.name = Project::freeName (*shot, "Text");
    v.richText = defaultTitleRtf();
    v.font = defaultTitleFont();
    v.showCursor = false;
    const auto [w, h] = app.textSize (v);
    v.nativeW = w;
    v.nativeH = h;
    v.layer.w = w;
    v.layer.h = h;
    geometry::centre (v, shot->width, shot->height);
    shot->video.push_back (v);
    app.changed (true);
}

void SourcesPanel::addAudio()
{
    auto& engine = app.engine();
    ui::PopupMenu m;
    m.addSectionHeader ("Audio inputs");
    const auto inputs = engine.audioInputs();
    for (const auto& d : inputs)
    {
        ui::PopupMenu sub;
        const int n = (int) d.channels.size();
        for (int c = 0; c < n; ++c)
        {
            sub.addItem (d.channels[(size_t) c] + " (mono)", [this, d, c]
            {
                AudioSource a;
                a.kind = AudioKind::input;
                a.device = d.name;
                a.deviceName = d.name;
                a.firstChannel = c;
                a.channels = 1;
                a.name = app.project().freeAudioName ("Mic");
                addAudioSource (a);
            });
        }
        if (n >= 2)
        {
            sub.addSeparator();
            for (int c = 0; c + 1 < n; c += 2)
                sub.addItem (d.channels[(size_t) c] + " + " + d.channels[(size_t) c + 1] + " (stereo)", [this, d, c]
                {
                    AudioSource a;
                    a.kind = AudioKind::input;
                    a.device = d.name;
                    a.deviceName = d.name;
                    a.firstChannel = c;
                    a.channels = 2;
                    a.name = app.project().freeAudioName ("Input");
                    addAudioSource (a);
                });
        }
        m.addSubMenu (d.name, sub);
    }
    if (inputs.empty()) m.addItem ("No audio inputs", [] {}, false);
    m.addSectionHeader ("The Mac's sound");
    const bool screenOk = engine.screenPermission() == Permission::granted;
    m.addItem (screenOk ? "System audio (everything the Mac plays)" : "System audio: allow screen & system audio recording first\xE2\x80\xA6", [this, screenOk]
    {
        if (! screenOk)
        {
            app.engine().requestScreenPermission();
            app.message ("Turn Wuvi on under Screen & System Audio Recording, then quit and open Wuvi again");
            return;
        }
        AudioSource a;
        a.kind = AudioKind::system;
        a.name = "System audio";
        a.channels = 2;
        addAudioSource (a);
    });
    if (screenOk)
    {
        ui::PopupMenu apps;
        for (const auto& c : engine.apps())
            apps.addItem (c.name, [this, c]
            {
                AudioSource a;
                a.kind = AudioKind::app;
                a.device = c.id;
                a.deviceName = c.name;
                a.name = c.name.substr (0, std::min<size_t> (c.name.size(), 30));
                a.channels = 2;
                addAudioSource (a);
            });
        m.addSubMenu ("One app's sound", apps);
    }
    m.addSeparator();
    m.addItem ("Test tone (440 Hz)", [this]
    {
        AudioSource a;
        a.kind = AudioKind::testTone;
        a.device = "440";
        a.name = "Test tone";
        addAudioSource (a);
    });
    m.showUnder (plusAudio);
}
} // namespace wuvi
