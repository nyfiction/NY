#include "TopBar.h"
#include <GuideButton/GuideButton.h>
#include "Metal.h"
#include "Core/Naming.h"
#include "Kit/FileDialogs.h"
#include <cmath>

namespace wuvi
{
namespace
{
// The format menu: container and video codec together
struct FormatItem { Container c; VideoCodec v; const char* text; };
const FormatItem formats[] = {
    { Container::mov, VideoCodec::h264, "MOV \xC2\xB7 H.264" },
    { Container::mov, VideoCodec::hevc, "MOV \xC2\xB7 HEVC" },
    { Container::mov, VideoCodec::prores422, "MOV \xC2\xB7 ProRes 422" },
    { Container::mp4, VideoCodec::h264, "MP4 \xC2\xB7 H.264" },
    { Container::mp4, VideoCodec::hevc, "MP4 \xC2\xB7 HEVC" },
};

// NY's mark: upright bold Georgia (as Chop's, Mug Synth's and Ox's titles)
ui::Font nyFont (float size)
{
    ui::Font f;
    f.family = "Georgia";
    f.pointSize = size;
    f.style = eacp::UI::FontStyle::Bold;
    return f;
}

// Vertical / horizontal corrections found by measuring the drawn title (see TopBar::paint)
// Measured 2026-12-13 (Tools/measure_title.py, 2x snapshot) before: NY's ink centre 0.25 pt above Wuvi's, RECORDER's
// 0.5 pt above, the line 0.5 pt high at both ends; gaps NY -> line -> Wuvi 12.0 / 12.0 pt. After: RECORDER and the
// line exact, NY 0.25 pt high (under half a Retina pixel: the closest the glyphs land).
// 2026-12-13 (the owner): Wuvi raised so its u and v (not its whole ink) are centred on NY: measured 2.75 pt low; NY,
// the line and RECORDER stay where they were. Now 0.25 pt off (half a Retina pixel: -3 lands 0.25 pt the other way).
struct { float ny = 0.25f, name = -2.75f, sub = 0.5f, line = 0; } titleNudge;
} // namespace

void RecordButton::paint (ui::Painter& g)
{
    const auto b = getLocalBox().reduced (2.f, 2.f);
    const float r = 9;
    // a soft red glow, then the button: red, softly raised
    g.setColour (colours::record.withAlpha (0.14f));
    g.fillRoundedRect (b.expanded (2.f), r + 2);
    ui::drawRaised (g, b, r, recording ? ui::shade (colours::recordTop, 1.20f) : colours::record, colours::recordEdge, over, false);
    const float d = 14;
    const auto label = std::string (recording ? "STOP" : "RECORD");   // (capitals: the owner's design, 2026-12-14)
    const auto font = uiFont (16, true);
    const float tw = ui::textWidth (label, font);
    const float x = std::round ((getWidth() - d - 10 - tw) / 2), y = (getHeight() - d) / 2;
    g.setColour (ui::argb (0xffffffff));
    if (recording) g.fillRoundedRect ({ x + 0.5f, y + 0.5f, d - 1, d - 1 }, 2);
    else g.fillEllipse ({ x, y, d, d });
    g.setColour (isEnabled() ? ui::argb (0xffffffff) : colours::faint);
    g.setFont (font);
    g.drawText (label, { x + d + 10, 0, tw + 4, getHeight() });
}

void GuideKey::paint (ui::Painter& g)
{
    const auto r = getLocalBox().reduced (1.0f);
    g.setColour (over ? colours::text : colours::muted);
    g.drawRoundedRect (r, r.getHeight() / 2, 1.2f);
    g.setColour (colours::text);
    g.setFont (uiFont (11.0f, true));
    g.drawText ("?", r, ui::Align::centred, false);
}
void GuideKey::mouseUp (const ui::Mouse& m) { if (getLocalBox().contains (m.position)) ny::openGuide ("Wuvi", "wuvi-releases"); }

TopBar::TopBar (App& a) : app (a)
{

    for (auto* l : { &formatLabel, &rateLabel, &audioLabel })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (12));
        l->setJustification (ui::Align::right);
        addAndMakeVisible (*l);
    }
    int id = 1;
    for (const auto& f : formats) format.addItem (f.text, id++);
    format.onChange = [this]
    {
        const int i = format.getSelectedId() - 1;
        if (i < 0 || i >= (int) std::size (formats)) return;
        auto& s = app.project().settings;
        s.container = formats[i].c;
        s.codec = formats[i].v;
        if (! fits (s.container, s.audio)) s.audio = AudioCodec::aac;
        app.changed (true);
        refresh();
    };
    format.setTooltip ("The files' format: MOV or MP4, and the video codec");
    addAndMakeVisible (format);
    rate.onChange = [this]
    {
        app.project().settings.fps = rate.getSelectedId();
        app.changed (true);
    };
    rate.setTooltip ("One frame rate for every shot. Only the rates every camera in the active shots supports are "
                     "offered; displays, apps and windows follow it.");
    addAndMakeVisible (rate);
    audio.onChange = [this]
    {
        app.project().settings.audio = audio.getSelectedId() == 1 ? AudioCodec::pcm24 : AudioCodec::aac;
        app.changed (true);
    };
    audio.setTooltip ("Each audio source is its own track in the file");
    addAndMakeVisible (audio);
    folder.onClick = [this] { chooseFolder(); };
    addAndMakeVisible (folder);
    gear.setButtonText ("\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");
    separate.setTooltip ("One track per audio source in each file (their levels: the mixer's faders)");
    mix.setTooltip ("One stereo track in each file: the sources mixed by the mixer's faders and mutes");
    separate.setConnectedEdges (ui::TextButton::right);
    mix.setConnectedEdges (ui::TextButton::left);
    auto setMix = [this] (bool m)
    {
        if (app.recording() || app.project().settings.mixdown == m) return;
        app.project().settings.mixdown = m;
        app.changed (true);
    };
    separate.onClick = [setMix] { setMix (false); };
    mix.onClick = [setMix] { setMix (true); };
    // the chosen one in the Record button's colour (the owner, 2026-12-21: which one was on wasn't clear)
    for (auto* b : { &separate, &mix })
    {
        b->setFont (uiFont (12, true));
        b->setColours ({}, colours::record, {}, ui::argb (0xffffffff));
        addAndMakeVisible (*b);
    }
    tracksLabel.setColour (colours::muted);
    tracksLabel.setFont (uiFont (12));
    addAndMakeVisible (tracksLabel);
    gear.setTooltip ("More settings: video bit rate, sample rate, lining up audio inputs, the monitor output, the recordings folder");
    gear.onClick = [this] { showMore(); };
    addAndMakeVisible (gear);
    guide.setTooltip ("The Getting Started guide");
    addAndMakeVisible (guide);
    title.onClick = [this] { app.showCredits(); };
    addAndMakeVisible (title);
    refresh();
}

void TopBar::refresh()
{
    const auto& s = app.project().settings;
    for (int i = 0; i < (int) std::size (formats); ++i)
        if (formats[i].c == s.container && formats[i].v == s.codec) format.setSelectedId (i + 1);
    audio.clear();
    audio.addItem (describe (AudioCodec::pcm24), 1, fits (s.container, AudioCodec::pcm24));
    audio.addItem (describe (AudioCodec::aac), 2);
    audio.setSelectedId (effectiveAudio (s) == AudioCodec::pcm24 ? 1 : 2);
    const auto f = s.folder.empty() ? naming::defaultFolder() : std::filesystem::path (s.folder);
    folder.setButtonText (f.parent_path().filename().string() + "/" + f.filename().string());
    folder.setTooltip ("Recordings go to " + f.string() + " (one folder per take). Click to choose another.");
    for (auto* c : std::initializer_list<ui::Component*> { &format, &rate, &audio, &folder, &gear, &separate, &mix })
        c->setEnabled (! app.recording());
    separate.setToggleState (! s.mixdown);
    mix.setToggleState (s.mixdown);
    resized();
}

void TopBar::setRates (const std::vector<int>& o)
{
    if (o == offered) { rate.setSelectedId (app.project().settings.fps); return; }
    offered = o;
    rate.clear();
    for (int r : offered) rate.addItem (std::to_string (r) + " fps", r);
    rate.setSelectedId (app.project().settings.fps);
}


void TopBar::chooseFolder()
{
    ui::OpenSpec spec;
    spec.title = "Where should recordings go?";
    spec.folders = true;
    const auto& cur = app.project().settings.folder;
    spec.startIn = cur.empty() ? naming::defaultFolder() : std::filesystem::path (cur);
    ui::chooseToOpen (spec, [this] (std::vector<std::filesystem::path> paths)
    {
        if (paths.empty()) return;
        app.project().settings.folder = paths.front().string();
        app.changed (false);
        refresh();
    });
}

void TopBar::showMore()
{
    ui::PopupMenu m;
    auto& s = app.project().settings;
    m.addSectionHeader ("Video bit rate (H.264, HEVC)");
    for (int mbps : { 0, 8, 16, 25, 40, 60, 100 })
        m.addItem (mbps == 0 ? std::string ("Automatic (by size and rate)") : std::to_string (mbps) + " Mbit/s",
                   [this, mbps] { app.project().settings.videoMbps = mbps; app.changed (false); },
                   s.codec != VideoCodec::prores422, s.videoMbps == mbps);
    m.addSectionHeader ("Sample rate");
    for (int r : { 48000, 44100 })
        m.addItem (r == 48000 ? "48 kHz" : "44.1 kHz", [this, r] { app.project().settings.sampleRate = r; app.changed (true); },
                   true, s.sampleRate == r);
    m.addSectionHeader ("Audio");
    m.addItem ("Line up the audio inputs before recording", [this]
    {
        auto& st = app.project().settings;
        st.alignAudio = ! st.alignAudio;
        app.changed (false);
    }, true, s.alignAudio);
    ui::PopupMenu outputs;
    outputs.addItem ("The Mac's default output", [this] { app.project().settings.monitorDevice.clear(); app.changed (true); },
                     true, s.monitorDevice.empty());
    for (const auto& d : app.engine().outputDevices())
        outputs.addItem (d, [this, d] { app.project().settings.monitorDevice = d; app.changed (true); }, true, s.monitorDevice == d);
    m.addSubMenu ("Monitor output", outputs);
    m.addSeparator();
    m.addItem ("Show the recordings folder", [this]
    {
        const auto& cur = app.project().settings.folder;
        const auto f = cur.empty() ? naming::defaultFolder() : std::filesystem::path (cur);
        std::error_code ec;
        std::filesystem::create_directories (f, ec);
        std::system (("open \"" + f.string() + "\"").c_str());
    });
    m.showUnder (gear);
}

void TopBar::paint (ui::Painter& g)
{
    metal::drawBar (g, getLocalBox());

    // The NY | Wuvi lockup (the NY title rule): NY and RECORDER centred on Wuvi's ink, the line midway between NY's
    // last ink and Wuvi's first. Measured from a snapshot (Tools/measure_title.py); see the numbers there.
    const float cy = getHeight() / 2;
    const float x0 = 20;
    g.setColour (colours::text);
    g.setFont (nyFont (18));
    const float nyW = g.textWidth ("NY");
    g.drawText ("NY", { x0, cy - 12 + titleNudge.ny, nyW + 4, 24 }, ui::Align::left, false);
    g.setFont (uiFont (24, true));
    const float gap = 12;
    const float nameX = x0 + nyW + gap * 2 + 1;
    g.drawText ("wuvi", { nameX, cy - 15 + titleNudge.name, 80, 30 }, ui::Align::left, false);
    g.setColour (colours::faint);
    g.fillRect (x0 + nyW + gap + titleNudge.line, cy - 8.5f, 1, 18);
    const float nameW = ui::textWidth ("wuvi", uiFont (24, true));
    g.setColour (colours::muted);
    g.setFont (uiFont (11, true));
    g.drawText ("RECORDER", { nameX + nameW + 10, cy - 7 + titleNudge.sub, 90, 14 }, ui::Align::left, false);
}

void TopBar::resized()
{
    const float h = getHeight();
    float right = getWidth() - 16;
    auto placeRight = [&] (ui::Component& c, float w, float ch = 30)
    {
        right -= w;
        c.setBounds (right, std::round ((h - ch) / 2), w, ch);
        right -= 8;
    };
    placeRight (guide, 18, 18);
    placeRight (gear, 36);
    placeRight (folder, std::min (150.f, ui::textWidth (folder.getButtonText(), uiFont (13)) + 26));
    placeRight (mix, 50);
    right += 8;   // (the two halves touch)
    placeRight (separate, 76);
    placeRight (tracksLabel, ui::textWidth ("Tracks", uiFont (12)) + 2, 20);
    right -= 6;
    placeRight (audio, 150);
    placeRight (audioLabel, ui::textWidth ("Audio", uiFont (12)) + 2, 20);
    placeRight (rate, 84);
    placeRight (rateLabel, ui::textWidth ("Frame rate", uiFont (12)) + 2, 20);
    placeRight (format, 150);
    placeRight (formatLabel, ui::textWidth ("Format", uiFont (12)) + 2, 20);
    // the title as TopBar::paint draws it (in a narrow window: only up to the Format menu)
    const float titleW = 20 + ui::textWidth ("NY", nyFont (18)) + 25 + ui::textWidth ("wuvi", uiFont (24, true)) + 10
                       + ui::textWidth ("RECORDER", uiFont (11, true)) - 4;
    title.setBounds (12, std::round (h / 2) - 18, std::min (titleW, format.getX() - 16), 36);
}
} // namespace wuvi
