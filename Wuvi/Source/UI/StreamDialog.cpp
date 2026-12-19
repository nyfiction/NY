#include "StreamDialog.h"
#include "Engine/Keychain.h"
#include <cmath>
#include <cstdlib>

namespace wuvi
{
namespace
{
using namespace streaming;
constexpr int newPresetId = 999;
const int bitrates[] = { 2500, 4500, 6000, 9000, 13000, 20000 };

std::filesystem::path presetsFile()
{
    if (StreamDialog::forChecks) return std::filesystem::temp_directory_path() / "wuvi-check-streams.json";   // (not the user's)
    const char* home = std::getenv ("HOME");
    return std::filesystem::path (home != nullptr ? home : "/tmp") / "Library" / "Application Support" / "Wuvi" / "StreamPresets.json";
}

std::string clock (double s)
{
    const int t = (int) std::max (0.0, s);
    char b[32];
    std::snprintf (b, sizeof b, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    return b;
}
} // namespace

// ------------------------------------------------------------------------------------------ the button
void StreamButton::paint (ui::Painter& g)
{
    // the Record button's shape, slate violet (named on it: the owner tells colours by lightness); live: lighter,
    // a stop square, STOP and how long (the owner, 2026-12-18: the dialog goes once live, this button stops)
    const auto b = getLocalBox().reduced (2.f, 2.f);
    const float r = 9;
    g.setColour (colours::stream.withAlpha (0.14f));
    g.fillRoundedRect (b.expanded (2.f), r + 2);
    ui::drawRaised (g, b, r, live ? ui::shade (colours::streamTop, 1.15f) : colours::stream, colours::streamEdge, over, false);
    const auto label = live ? liveText : std::string ("STREAM");
    const auto font = uiFont (live ? 15.f : 16.f, true);
    const float tw = ui::textWidth (label, font);
    if (live)
    {
        const float sq = 12, lx = std::round ((getWidth() - (sq + 9) - tw) / 2);
        g.setColour (ui::argb (0xffffffff));
        g.fillRoundedRect ({ lx, std::round ((getHeight() - sq) / 2), sq, sq }, 2);
        g.setFont (font);
        g.drawText (label, { lx + sq + 9, 0, tw + 4, getHeight() });
        return;
    }
    // the broadcast mark: a dot and two arcs
    const float d = 8, x = std::round ((getWidth() - (d + 22) - tw) / 2), cy = getHeight() / 2;
    g.setColour (ui::argb (0xffffffff));
    g.fillEllipse ({ x + 7, cy - d / 2, d, d });
    for (int k = 1; k <= 2; ++k)
    {
        ui::PathBuilder left, right;
        const float rr = 4.f + 4.f * k;
        for (int i = 0; i <= 10; ++i)
        {
            const float a = (float) (M_PI * (0.75 + 0.5 * i / 10.0));
            const ui::Point pl { x + 11 + rr * std::cos (a), cy - rr * std::sin (a) };
            const ui::Point pr { x + 11 - rr * std::cos (a), cy - rr * std::sin (a) };
            if (i == 0) { left.moveTo (pl); right.moveTo (pr); } else { left.lineTo (pl); right.lineTo (pr); }
        }
        g.strokePath (left, 1.6f);
        g.strokePath (right, 1.6f);
    }
    g.setColour (isEnabled() ? ui::argb (0xffffffff) : colours::faint);
    g.setFont (font);
    g.drawText (label, { x + d + 22, 0, tw + 4, getHeight() });
}

void StreamHealth::set (const std::string& upper, const std::string& lower, bool problem)
{
    if (upper == top && lower == bottom && problem == bad) return;
    top = upper;
    bottom = lower;
    bad = problem;
    repaint();
}

void StreamHealth::paint (ui::Painter& g)
{
    const float mid = getHeight() / 2;
    g.setColour (colours::text);
    g.setFont (uiFont (13.5f, true));
    g.drawText (top, { 0, mid - 18, getWidth(), 18 }, ui::Align::right);
    g.setColour (bad ? colours::amber : colours::muted);
    g.setFont (uiFont (11.5f, bad));
    g.drawText (bottom, { 0, mid + 1, getWidth(), 16 }, ui::Align::right);
}

void ScreenshotButton::paint (ui::Painter& g)
{
    // square, graphite, only the camera mark (the owner, 2026-12-18); the tooltip says what it does
    const auto b = getLocalBox().reduced (2.f, 2.f);
    ui::drawRaised (g, b, 9, ui::widgetColours().button, ui::shade (ui::widgetColours().button, 1.35f), over, false);
    const float bw = 20, bh = 14, x = std::round ((getWidth() - bw) / 2), cy = getHeight() / 2 + 1;
    g.setColour (isEnabled() ? ui::argb (0xffe9ecef) : colours::faint);
    g.drawRoundedRect ({ x, cy - bh / 2 + 1, bw, bh }, 3, 1.6f);
    g.drawEllipse ({ x + bw / 2 - 4, cy - 3, 8, 8 }, 1.6f);
    g.fillRoundedRect ({ x + 5, cy - bh / 2 - 2, 7, 3.5f }, 1);
}

// ------------------------------------------------------------------------------------------ the dialog
StreamDialog::StreamDialog (App& a) : app (a)
{
    setUpButtons();
    okButton.setButtonText ("Start Streaming");
    okButton.setColours (colours::stream, colours::stream, ui::argb (0xffffffff), ui::argb (0xffffffff));
    for (auto* l : { &presetLabel, &nameLabel, &serviceLabel, &serverLabel, &keyLabel, &channelLabel, &qualityLabel })
    {
        l->setColour (colours::muted);
        l->setFont (uiFont (12));
        addAndMakeVisible (*l);
    }
    keySaved.setFont (uiFont (13));
    keySaved.setColour (colours::text);
    note.setColour (colours::muted);
    note.setFont (uiFont (11.5f));
    note.setWrapping (true);
    status.setFont (uiFont (12, true));
    status.setWrapping (true);
    for (auto* c : std::initializer_list<ui::Component*> { &keySaved, &note, &status, &presetMenu, &service, &qualityMenu, &name,
                                                           &server, &key, &channel, &getKey, &changeKey, &saveButton, &deleteButton })
        addAndMakeVisible (*c);
    service.addItem (serviceName (Service::youtube), 1);
    service.addItem (serviceName (Service::twitch), 2);
    service.addItem (serviceName (Service::other), 3);
    server.setPlaceholder ("rtmp://server/app  or  rtmps://...");
    key.setPlaceholder ("Paste the stream key here");
    presetMenu.onChange = [this]
    {
        if (filling) return;
        if (presetMenu.getSelectedId() == newPresetId)
        {
            // a new one: like the chosen one, the user's own name
            Preset p = fromFields();
            int n = 1;
            for (const auto& x : presets) if (x.id.rfind ("p", 0) == 0) n = std::max (n, std::atoi (x.id.c_str() + 1) + 1);
            p.id = "p" + std::to_string (n);
            p.name = "My stream " + std::to_string (n);
            presets.push_back (p);
            savePresets();
            choosePreset ((int) presets.size() - 1);
            name.focus();
            name.selectAll();
            return;
        }
        choosePreset (presetMenu.getSelectedId() - 1);
    };
    service.onChange = [this] { if (! filling) { showFields(); edited(); } };
    qualityMenu.onChange = [this] { if (! filling) edited(); };
    name.onTextChange = [this] { if (! filling) edited(); };
    server.onTextChange = [this] { if (! filling) edited(); };
    channel.onTextChange = [this] { if (! filling) edited(); };
    key.onTextChange = [this] { if (! filling) { typedKey = key.getText(); edited(); } };
    getKey.onClick = [this]
    {
        const auto page = keyPage (serviceFrom (service.getSelectedId() == 2 ? "twitch" : service.getSelectedId() == 3 ? "other" : "youtube"));
        if (! page.empty()) std::system (("open \"" + page + "\"").c_str());
    };
    getKey.setFont (uiFont (12.5f, true));
    getKey.setColour (colours::accentLight);
    getKey.setTooltip ("Opens the page that shows your stream key (in your browser, signed in): copy it, then paste it above");
    changeKey.onClick = [this] { changingKey = true; typedKey.clear(); filling = true; key.setText (""); filling = false; showFields(); key.focus(); };
    saveButton.onClick = [this]
    {
        presets[(size_t) chosen] = fromFields();
        if (changingKey && ! typedKey.empty()) keychain::setStreamKey (presets[(size_t) chosen].id, typedKey);
        savePresets();
        choosePreset (chosen);
    };
    deleteButton.setTooltip ("Delete this preset (YouTube and Twitch stay)");
    deleteButton.onClick = [this]
    {
        if (presets[(size_t) chosen].id == "youtube" || presets[(size_t) chosen].id == "twitch") return;
        keychain::setStreamKey (presets[(size_t) chosen].id, "");
        presets.erase (presets.begin() + chosen);
        savePresets();
        choosePreset (0);
    };
}

void StreamDialog::savePresets()
{
    std::string error;
    if (! streaming::save (presets, presetsFile(), error)) app.message ("The stream presets couldn't be saved: " + error);
}

void StreamDialog::keepChannel (const std::string& presetId, const std::string& typed)
{
    auto all = streaming::load (presetsFile());
    for (auto& p : all) if (p.id == presetId) p.channel = typed;
    std::string error;
    if (! presetId.empty() && ! streaming::save (all, presetsFile(), error)) app.message ("The channel couldn't be saved: " + error);
}

void StreamDialog::open()
{
    centreCard();
    problem.clear();
    presets = streaming::load (presetsFile());
    choosePreset (std::clamp (chosen, 0, (int) presets.size() - 1));
    setVisible (true);
    refreshStatus();
}

void StreamDialog::choosePreset (int index)
{
    chosen = std::clamp (index, 0, std::max (0, (int) presets.size() - 1));
    filling = true;
    presetMenu.clear();
    for (size_t i = 0; i < presets.size(); ++i) presetMenu.addItem (presets[i].name, (int) i + 1);
    presetMenu.addSeparator();
    presetMenu.addItem ("New preset\xE2\x80\xA6", newPresetId);
    presetMenu.setSelectedId (chosen + 1);
    const auto& p = presets[(size_t) chosen];
    original = p;
    name.setText (p.name);
    service.setSelectedId (p.service == Service::youtube ? 1 : p.service == Service::twitch ? 2 : 3);
    server.setText (p.server);
    channel.setText (p.channel);
    const auto saved = keychain::savedKey (p.id);   // (not the key itself: that can make macOS ask)
    hasKey = saved.there;
    savedEnd = saved.end;
    typedKey.clear();
    key.setText ("");
    changingKey = ! hasKey;
    filling = false;
    showFields();
    edited();
}

Preset StreamDialog::fromFields() const
{
    Preset p = presets.empty() ? Preset() : presets[(size_t) chosen];
    p.name = name.getText().empty() ? p.name : name.getText();
    p.service = service.getSelectedId() == 2 ? Service::twitch : service.getSelectedId() == 3 ? Service::other : Service::youtube;
    p.server = p.service == Service::other ? server.getText() : std::string();
    p.channel = channel.getText();
    const int q = qualityMenu.getSelectedId();
    p.videoKbps = q >= 2 && q - 2 < (int) std::size (bitrates) ? bitrates[q - 2] : 0;
    return p;
}

Quality StreamDialog::quality() const
{
    const auto* shot = const_cast<App&> (app).currentShot();
    const auto p = fromFields();
    return autoQuality (p.service, shot != nullptr ? shot->width : 1920, shot != nullptr ? shot->height : 1080,
                        const_cast<App&> (app).project().settings.fps, p.videoKbps);
}

// Fields shown for the platform: the server only for another one; the key as saved (its end) or a field to paste it
void StreamDialog::showFields()
{
    const auto p = fromFields();
    const bool other = p.service == Service::other;
    server.setVisible (other);
    serverLabel.setVisible (other);
    channel.setVisible (! other);
    channelLabel.setVisible (! other);
    channel.setPlaceholder (p.service == Service::twitch ? "The channel's name" : "@name (an unlisted stream: its link, each time)");
    getKey.setVisible (! other);
    getKey.setText (p.service == Service::twitch ? "Where is my key? Open Twitch's stream settings"
                                                 : "Where is my key? Open YouTube Studio's Stream page");
    keySaved.setVisible (! changingKey);
    changeKey.setVisible (! changingKey);
    key.setVisible (changingKey);
    if (! changingKey)
        keySaved.setText ("Saved in the Mac's Keychain" + (savedEnd.empty() ? std::string() : " (ends in \xE2\x80\xA6" + savedEnd + ")"));
    // the quality: Auto (what it works out), or a bitrate
    filling = true;
    const int keep = qualityMenu.getSelectedId();
    qualityMenu.clear();
    const auto* shot = app.currentShot();
    const auto autoQ = autoQuality (p.service, shot != nullptr ? shot->width : 1920, shot != nullptr ? shot->height : 1080, app.project().settings.fps);
    qualityMenu.addItem ("Auto: " + autoQ.describe(), 1);
    for (size_t i = 0; i < std::size (bitrates); ++i)
    {
        char b[32];
        std::snprintf (b, sizeof b, "%.1f Mbps", bitrates[i] / 1000.0);
        qualityMenu.addItem (b, (int) i + 2);
    }
    int want = 1;
    const int kbps = keep > 0 ? (keep >= 2 && keep - 2 < (int) std::size (bitrates) ? bitrates[keep - 2] : 0) : original.videoKbps;
    for (size_t i = 0; i < std::size (bitrates); ++i) if (bitrates[i] == kbps) want = (int) i + 2;
    qualityMenu.setSelectedId (want);
    filling = false;
    // what streams, and where the rest is set
    std::string text = "Streams \"" + (shot != nullptr ? shot->name : std::string ("the shot shown")) + "\" (the shot shown: it stays chosen while "
                       "streaming) and the project's sound after the Master, at " + quality().describe() + ".";
    if (p.service == Service::youtube)
        text += " Title, description and privacy are set on YouTube's live page. The first time, YouTube may take up to a day to turn live streaming on for a channel.";
    else if (p.service == Service::twitch)
        text += " Title and category are set on Twitch's dashboard.";
    else text += " The server's address and the key come from your streaming service.";
    note.setText (text);
    deleteButton.setVisible (p.id != "youtube" && p.id != "twitch");
    resized();
}

bool StreamDialog::changed() const
{
    if (presets.empty()) return false;
    return ! (fromFields() == original) || (changingKey && ! typedKey.empty());
}

void StreamDialog::edited()
{
    saveButton.setEnabled (changed());
    repaint();
}

void StreamDialog::refreshStatus()
{
    if (! isVisible()) return;
    const auto s = app.engine().streamStatus();
    using State = Engine::StreamStatus::State;
    const bool on = s.state != State::off && s.state != State::failed;
    okButton.setButtonText (on ? "Stop Streaming" : "Start Streaming");
    for (auto* c : std::initializer_list<ui::Component*> { &presetMenu, &name, &service, &server, &key, &channel, &changeKey, &qualityMenu, &saveButton, &deleteButton })
        c->setEnabled (! on);
    if (! on) saveButton.setEnabled (changed());
    std::string text;
    ui::Color colour = colours::muted;
    switch (s.state)
    {
        case State::connecting: text = "Connecting\xE2\x80\xA6"; break;
        case State::live:
        {
            char b[96];
            std::snprintf (b, sizeof b, "LIVE for %s, sending %.1f Mbps", clock (s.seconds).c_str(), s.kbps / 1000.0);
            text = b;
            if (s.dropped > 0) text += " (" + std::to_string (s.dropped) + " pictures left out: the upload is slow)";
            colour = colours::accentLight;
            break;
        }
        case State::reconnecting: text = "Connection lost, trying again\xE2\x80\xA6 (" + s.message + ")"; colour = colours::amber; break;
        case State::failed: text = "Didn't start: " + s.message; colour = colours::danger; break;
        case State::off: text = problem; colour = colours::danger; break;
    }
    status.setColour (colour);
    status.setText (text);
}

float StreamDialog::cardHeight() const
{
    return 52 + 60 + 60 + 60 + (server.isVisible() ? 60 : 0) + 60 + (getKey.isVisible() ? 26 : 0) + (channel.isVisible() ? 60 : 0) + 60 + 86 + 40 + 60;
}

void StreamDialog::layoutCard (ui::Box c)
{
    const float m = 22, w = c.w - 2 * m;
    float y = c.y + 52;
    presetLabel.setBounds (c.x + m, y, w, 14);
    presetMenu.setBounds (c.x + m, y + 17, w - (deleteButton.isVisible() ? 86 : 0), 30);
    deleteButton.setBounds (c.getRight() - m - 78, y + 17, 78, 30);
    y += 60;
    nameLabel.setBounds (c.x + m, y, w, 14);
    name.setBounds (c.x + m, y + 17, w, 30);
    y += 60;
    serviceLabel.setBounds (c.x + m, y, w, 14);
    service.setBounds (c.x + m, y + 17, w, 30);
    y += 60;
    if (server.isVisible())
    {
        serverLabel.setBounds (c.x + m, y, w, 14);
        server.setBounds (c.x + m, y + 17, w, 30);
        y += 60;
    }
    keyLabel.setBounds (c.x + m, y, w, 14);
    if (changingKey) key.setBounds (c.x + m, y + 17, w, 30);
    else
    {
        keySaved.setBounds (c.x + m, y + 17, w - 82, 30);
        changeKey.setBounds (c.getRight() - m - 74, y + 17, 74, 30);
    }
    y += 52;
    if (getKey.isVisible())
    {
        getKey.setBounds (c.x + m, y, std::min (w, ui::textWidth (getKey.getText(), getKey.getFont()) + 4), 18);
        y += 26;
    }
    y += 8;
    if (channel.isVisible())
    {
        channelLabel.setBounds (c.x + m, y, w, 14);
        channel.setBounds (c.x + m, y + 17, w, 30);
        y += 60;
    }
    qualityLabel.setBounds (c.x + m, y, w, 14);
    qualityMenu.setBounds (c.x + m, y + 17, w, 30);
    y += 60;
    note.setBounds (c.x + m, y, w, 80);
    y += 86;
    status.setBounds (c.x + m, y, w, 34);
    const float by = c.getBottom() - 50;
    okButton.setBounds (c.getRight() - m - 150, by, 150, 32);
    saveButton.setBounds (c.getRight() - m - 150 - 10 - 80, by, 80, 32);
    cancelButton.setBounds (c.getRight() - m - 150 - 10 - 80 - 10 - 80, by, 80, 32);
}

void StreamDialog::paint (ui::Painter& g)
{
    Overlay::paint (g);
    const auto c = card();
    g.setColour (colours::text);
    g.setFont (uiFont (16, true));
    g.drawText ("Live stream", { c.x + 22, c.y + 18, 300, 22 });
}

// Start (with the fields as they are: kept in the preset, the key in the Keychain), or stop
void StreamDialog::confirm()
{
    const auto s = app.engine().streamStatus();
    using State = Engine::StreamStatus::State;
    if (s.state != State::off && s.state != State::failed)
    {
        if (onStop) onStop();
        refreshStatus();
        return;
    }
    if (s.state == State::failed && onStop) onStop();   // (clears the failed one)
    const auto p = fromFields();
    const std::string k = changingKey && ! typedKey.empty() ? typedKey : hasKey ? keychain::streamKey (p.id) : std::string();
    if (k.empty() && hasKey) { problem = "macOS didn't let Wuvi read the saved key: press Start again and choose Always Allow, or Change the key"; refreshStatus(); return; }
    if (k.empty()) { problem = "Paste the stream key first (the link under it shows where it is)"; refreshStatus(); return; }
    if (p.service == Service::other && p.server.empty()) { problem = "Enter the server's address first"; refreshStatus(); return; }
    // (what's set is kept: next time it's all there)
    presets[(size_t) chosen] = p;
    if (changingKey && ! typedKey.empty()) keychain::setStreamKey (p.id, typedKey);
    savePresets();
    std::string error;
    if (onStart && ! onStart (p, k, error)) { problem = error; refreshStatus(); return; }
    problem.clear();
    choosePreset (chosen);
    refreshStatus();
}
// the link: underlined, brighter while the pointer is on it
void StreamDialog::Link::paint (ui::Painter& g)
{
    ui::Label::paint (g);
    {
        g.setColour (over ? colours::accentLight : colours::accentLight.withAlpha (0.5f));
        g.drawHorizontalLine (getHeight() - 2.f, 0.f, std::min (getWidth(), ui::textWidth (getText(), getFont())));
    }
}

} // namespace wuvi

