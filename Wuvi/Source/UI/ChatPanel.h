#pragma once
// The stream's chat, at the right of the shot (the owner, 2026-12-18): "Open in browser" on top (the place to reply),
// under it the platform's chat page (ChatWeb). YouTube gives every stream its own chat: Wuvi finds it from the
// channel's name (public streams), looking again until the stream is there; an unlisted one needs its link, pasted
// here or in the Stream dialog. Twitch's is the channel's.
#include "App.h"
#include "ChatWeb.h"
#include "Core/Streaming.h"

namespace wuvi
{
class ChatButton : public ui::Component   // (the shot row, while streaming: shows / hides the chat)
{
public:
    std::function<void()> onClick;
    bool on = false;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override { if (onClick) onClick(); }
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

class ChatPanel : public ui::Component
{
public:
    ChatPanel();
    ChatWeb& web() { return page; }
    void start (streaming::Service, const std::string& channel);
    void stop();
    void tick (ui::Point inWindow, bool covered);   // where it is in the window; covered: something of Wuvi's is over it
    void paint (ui::Painter&) override;
    void resized() override;
    std::function<void (const std::string&)> onChannel;   // a channel typed here that has a chat: kept for next time
    static constexpr float width = 320;
private:
    void go (const streaming::ChatPlace&);
    void look();
    void say (const std::string&);
    void ask (bool);   // the field shows (over a chat that's open: until Show or Back)
    std::string browserAddress() const;
    ChatWeb page;
    ui::TextButton browser { "Open in browser" }, use { "Show" }, change { "Change" };
    ui::TextField link;
    std::string text, typed, given;   // typed: what's looked for now; given: the preset's
    streaming::Service service = streaming::Service::youtube;
    streaming::ChatPlace place;
    bool running = false, loaded = false, asking = false;
    int request = 0;             // (the newest look: an older one's answer doesn't count)
    double lookAt = 0;
    int looks = 0;
    std::shared_ptr<int> here = std::make_shared<int> (0);   // (gone with this)
};
} // namespace wuvi
