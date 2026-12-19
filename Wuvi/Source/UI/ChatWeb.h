#pragma once
// The platform's own chat page beside the shot (the owner, 2026-12-18), macOS: a web view over the window, as the
// in-place text editor is. Read only in practice: nobody is signed in here (Google refuses sign-ins inside apps), so a
// link, "Sign in" or anything else leaving the chat page opens in the user's browser.
#include <functional>
#include <memory>
#include <string>

namespace wuvi
{
class ChatWeb
{
public:
    ChatWeb();
    ~ChatWeb();
    void attach (void* contentView);   // the window's content view (an NSView)
    void open (const std::string& url);
    void close();
    void place (double x, double y, double w, double h);   // in the window (points, top-left origin)
    void show (bool);
    std::function<void (std::string)> onFailed;            // the page couldn't be loaded: why

    // A page's text (status 0: no connection), on the main thread; nothing is called once this is gone
    void fetch (const std::string& url, std::function<void (int status, std::string text)> done);
    static void openInBrowser (const std::string& url);
    static inline bool onlySay = false;   // (the demo window: a link is printed, not opened)
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace wuvi
