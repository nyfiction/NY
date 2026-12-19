#include "ChatPanel.h"
#include <chrono>
#include <cmath>

namespace wuvi
{
using namespace streaming;
namespace { double clockNow() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); } }

void ChatButton::paint (ui::Painter& g)
{
    // the screenshot button's square, a speech bubble on it: filled when the chat shows, outlined when hidden
    const auto b = getLocalBox().reduced (2.f, 2.f);
    const auto base = ui::widgetColours().button;
    ui::drawRaised (g, b, 9, base, ui::shade (base, 1.35f), over, false);
    const float w = 20, h = 13, x = std::round ((getWidth() - w) / 2), y = std::round (getHeight() / 2 - 9);
    const auto ink = ui::argb (0xffe9ecef);
    g.setColour (ink);
    if (on) g.fillRoundedRect ({ x, y, w, h }, 4);
    else g.drawRoundedRect ({ x, y, w, h }, 4, 1.6f);
    g.drawPolyline ({ { x + 5, y + h }, { x + 5, y + h + 5 }, { x + 10, y + h } }, 1.6f);
    g.setColour (on ? base : ink);
    for (int i = 0; i < 3; ++i) g.fillEllipse ({ x + 4.5f + i * 4.5f, y + h / 2 - 1, 2, 2 });
}

ChatPanel::ChatPanel()
{
    browser.setTooltip ("Opens the chat in your browser, where you're signed in: reply there");
    browser.onClick = [this] { ChatWeb::openInBrowser (browserAddress()); };
    addAndMakeVisible (browser);
    link.onReturnKey = [this] { use.click(); };
    use.onClick = [this]
    {
        const auto p = chatPlace (service, link.getText());
        if (p.kind == ChatPlace::Kind::none) { say ("That isn't a channel's name or a stream's link."); return; }
        typed = link.getText();
        go (p);
    };
    change.setTooltip ("Another channel, or a stream's link");
    change.onClick = [this] { ask (! asking); };
    addChildComponent (link);
    addChildComponent (use);
    addChildComponent (change);
    ask (true);
    page.onFailed = [this] (std::string why)
    {
        loaded = false;
        ask (true);
        say ("The chat couldn't be opened: " + why);
        ui::callAsync ([this, alive = std::weak_ptr<int> (here)] { if (! alive.expired() && ! loaded) page.close(); });
    };
}

void ChatPanel::start (Service s, const std::string& channel)
{
    service = s;
    running = true;
    typed = given = channel;
    link.setText (channel);
    link.setPlaceholder (s == Service::twitch ? "Your channel's name" : "@name, or a link");
    const auto p = chatPlace (s, channel);
    if (p.kind != ChatPlace::Kind::none) { go (p); return; }
    place = {};
    loaded = false;
    ask (true);
    say (s == Service::twitch ? "Enter your channel's name to see the chat here."
                              : "Enter your channel's name (@...) to see the chat here. An unlisted stream: paste its link.");
}

void ChatPanel::stop()
{
    running = loaded = false;
    lookAt = 0;
    ++request;
    place = {};
    page.show (false);
    page.close();
}

void ChatPanel::go (const ChatPlace& p)
{
    place = p;
    loaded = false;
    looks = 0;
    lookAt = 0;
    ++request;
    page.close();
    if (p.kind == ChatPlace::Kind::youtubeChannel)
    {
        ask (true);   // (it can be corrected while it's looked for: the owner, 2026-12-19, had to wait after a wrong name)
        say ("Looking for the live stream of " + p.id + "\xE2\x80\xA6");
        look();
        return;
    }
    page.open (chatAddress (p));
    loaded = true;
    say ({});
    ask (false);
    if (p.kind == ChatPlace::Kind::twitchChannel && typed != given && onChannel) { given = typed; onChannel (typed); }
}

// YouTube: is there a live stream on the channel now? If not, again in 15 s (it takes a while to appear)
void ChatPanel::look()
{
    lookAt = 0;
    const auto asked = place;
    const int mine = ++request;
    page.fetch (channelLivePage (asked), [this, asked, mine] (int status, std::string html)
    {
        if (! running || mine != request) return;   // (stopped, or another name since)
        if (const auto id = liveVideoId (html); ! id.empty())
        {
            if (link.hasFocus() && link.getText() != typed) { lookAt = clockNow() + 5; return; }   // (another name is being typed)
            if (typed != given && onChannel) { given = typed; onChannel (typed); }
            go ({ ChatPlace::Kind::youtubeVideo, id });
            return;
        }
        ++looks;
        if (status == 404) { say ("YouTube has no channel called " + asked.id + "."); return; }
        say (status == 0 ? std::string ("No answer from YouTube, trying again\xE2\x80\xA6")
             : looks < 3 ? "No live stream on " + asked.id + " yet. It can take a minute to appear: still looking\xE2\x80\xA6"
                         : "No public live stream on " + asked.id + " yet (still looking). If yours is unlisted, paste its link. A private "
                           "stream's chat shows only in your browser.");
        lookAt = clockNow() + 15;
    });
}

void ChatPanel::say (const std::string& t) { text = t; repaint(); }

void ChatPanel::ask (bool on)
{
    asking = on;
    if (on && loaded) { text = "Another channel, or a stream's link:"; link.setText (typed); }
    else if (loaded) text.clear();
    link.setVisible (on);
    use.setVisible (on);
    change.setVisible (loaded);
    change.setButtonText (on ? "Back" : "Change");
    resized();
    repaint();
}

std::string ChatPanel::browserAddress() const
{
    if (place.kind == ChatPlace::Kind::youtubeVideo || place.kind == ChatPlace::Kind::twitchChannel) return chatAddress (place, true);
    return service == Service::twitch ? "https://dashboard.twitch.tv/stream-manager" : keyPage (Service::youtube);   // (the live control room has its chat)
}

void ChatPanel::tick (ui::Point at, bool covered)
{
    if (running && lookAt > 0 && clockNow() > lookAt) look();
    page.place (at.x + 1, at.y + 44, getWidth() - 2, getHeight() - 45);
    page.show (running && loaded && ! asking && isVisible() && ! covered);
}

void ChatPanel::resized()
{
    const float w = getWidth();
    browser.setBounds (w - 8 - 128, 8, 128, 28);
    change.setBounds (w - 8 - 128 - 6 - 72, 8, 72, 28);
    link.setBounds (14, 170, w - 28 - 72, 30);
    use.setBounds (w - 14 - 64, 170, 64, 30);
}

void ChatPanel::paint (ui::Painter& g)
{
    ui::drawCard (g, getLocalBox(), 8, colours::cardTop, colours::cardBottom, colours::border);
    drawHeading (g, "CHAT", { 14, 15, 80, 14 });
    g.setColour (colours::textSoft);
    g.setFont (uiFont (13));
    g.drawWrapped (text, { 14, 62, getWidth() - 28, 100 });
}
} // namespace wuvi
