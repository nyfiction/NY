#pragma once
// Live streaming (the owner, 2026-12-18): the Stream button (left of Record, the same shape, violet) and its dialog.
// The dialog, top to bottom: the preset (YouTube, Twitch, the user's own; "New preset..."), its name, the platform, the
// server (only for another RTMP server), the stream key (pasted once, then kept in the Mac's Keychain and shown only by
// its last characters; a link under it opens the platform's page where it is), the quality (Auto: worked out
// from the shot and the platform, or a bitrate), a note on what streams; then Cancel, Save (only when something
// changed) and Start Streaming. While streaming it shows how it goes, and Stop Streaming.
#include "Dialogs.h"
#include "Core/Streaming.h"

namespace wuvi
{
class StreamButton : public ui::Component
{
public:
    std::function<void()> onClick;
    bool live = false;           // streaming (or connecting): lighter, "STOP 0:12:34": a click stops it
    std::string liveText;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override { if (isEnabled() && onClick) onClick(); }
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

// What matters while streaming, at the Stop button's left (the owner, 2026-12-18), only while a stream runs: the
// upload's speed, and how it goes (said in words: OK, slow, trying again)
class StreamHealth : public ui::Component
{
public:
    StreamHealth() { setVisible (false); }
    void set (const std::string& upper, const std::string& lower, bool problem);
    void paint (ui::Painter&) override;
private:
    std::string top, bottom;
    bool bad = false;
};

// The Screenshot button (left of Stream, square, graphite, only a camera mark): the shot shown saved as a PNG
class ScreenshotButton : public ui::Component
{
public:
    std::function<void()> onClick;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override { if (isEnabled() && onClick) onClick(); }
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

class StreamDialog : public Overlay
{
public:
    explicit StreamDialog (App&);
    static inline bool forChecks = false;   // (snapshots: never the user's presets)
    static inline std::string checkServer;  // (the demo window: every stream goes here, whatever the platform)
    void open();
    void keepChannel (const std::string& presetId, const std::string& channel);   // (corrected in the chat)
    void paint (ui::Painter&) override;
    void refreshStatus();        // while open (the window's timer): connecting, live, failed
    // Asks the window to start (preset, key) or stop
    std::function<bool (const streaming::Preset&, const std::string& key, std::string& error)> onStart;
    std::function<void()> onStop;

private:
    float cardHeight() const override;
    void layoutCard (ui::Box) override;
    void confirm() override;
    void choosePreset (int index);
    void showFields();
    void edited();
    bool changed() const;
    void savePresets();
    streaming::Preset fromFields() const;
    streaming::Quality quality() const;
    App& app;
    std::vector<streaming::Preset> presets;
    int chosen = 0;
    streaming::Preset original;          // the chosen preset as saved
    bool hasKey = false;                 // a key is in the Keychain (read only when starting)
    std::string savedEnd, typedKey;      // its last characters, and one being pasted
    bool changingKey = false;
    std::string problem;                 // the last start's error
    ui::Label presetLabel { "Preset" }, nameLabel { "Name" }, serviceLabel { "Platform" }, serverLabel { "Server address" },
              keyLabel { "Stream key" }, keySaved, channelLabel { "Your channel, for the chat (optional)" }, qualityLabel { "Quality" }, note, status;
    ui::ComboBox presetMenu, service, qualityMenu;
    ui::TextField name, server, key, channel;
    // a link under the stream key: the platform's page that shows it
    struct Link : ui::Label
    {
        Link() { setInterceptsMouseClicks (true); setMouseCursor (eacp::Graphics::MouseCursor::PointingHand); }   // (a Label ignores the mouse)
        std::function<void()> onClick;
        bool over = false;
        void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
        void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
        void mouseUp (const ui::Mouse&) override { if (onClick) onClick(); }
        void paint (ui::Painter&) override;
    } getKey;
    ui::TextButton changeKey { "Change" }, saveButton { "Save" }, deleteButton { "Delete" };
    bool filling = false;
};
} // namespace wuvi
