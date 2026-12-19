#include "ChatWeb.h"
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

// The web view says which Safari it is (macOS's own: the same engine): without it YouTube takes it for an old browser
// and shows no chat (tried 2026-12-19)
static NSString* safariName()
{
    NSString* safari = [NSBundle bundleWithPath: @"/Applications/Safari.app"].infoDictionary[@"CFBundleShortVersionString"] ?: @"18.0";
    return [NSString stringWithFormat: @"Version/%@ Safari/605.1.15", safari];
}

static void openOutside (NSURL* u)
{
    if (wuvi::ChatWeb::onlySay) { printf ("to the browser: %s\n", u.absoluteString.UTF8String); fflush (stdout); return; }
    if (u != nil && ([u.scheme isEqualToString: @"https"] || [u.scheme isEqualToString: @"http"])) [NSWorkspace.sharedWorkspace openURL: u];
}

@interface WuviChatDelegate : NSObject <WKNavigationDelegate, WKUIDelegate>
@property (copy) NSString* page;   // the chat's own address
@property (copy) void (^failed) (NSString*);
@end

@implementation WuviChatDelegate
- (void) webView: (WKWebView*) view decidePolicyForNavigationAction: (WKNavigationAction*) action
    decisionHandler: (void (^) (WKNavigationActionPolicy)) decide
{
    // the chat page stays; whatever else would take its place goes to the browser (a sign-in: the chat there, where the
    // user is signed in)
    NSURL* to = action.request.URL;
    NSURL* chat = [NSURL URLWithString: self.page];
    const BOOL main = action.targetFrame == nil || action.targetFrame.isMainFrame;
    if (! main || [to.scheme isEqualToString: @"about"]
        || ([to.host isEqualToString: chat.host] && [to.path isEqualToString: chat.path]))
    {
        decide (WKNavigationActionPolicyAllow);
        return;
    }
    decide (WKNavigationActionPolicyCancel);
    const BOOL signIn = [to.host hasPrefix: @"accounts."] || [to.path containsString: @"signin"] || [to.path containsString: @"login"];
    openOutside (signIn ? chat : to);
}
- (WKWebView*) webView: (WKWebView*) view createWebViewWithConfiguration: (WKWebViewConfiguration*) c
    forNavigationAction: (WKNavigationAction*) action windowFeatures: (WKWindowFeatures*) f
{
    openOutside (action.request.URL);   // (a new window: a link in a message)
    return nil;
}
- (void) webView: (WKWebView*) v didFailProvisionalNavigation: (WKNavigation*) n withError: (NSError*) e
{
    if (e.code != NSURLErrorCancelled && ! ([e.domain isEqualToString: @"WebKitErrorDomain"] && e.code == 102) && self.failed != nil)
        self.failed (e.localizedDescription);
}
- (void) webViewWebContentProcessDidTerminate: (WKWebView*) v { [v reload]; }
@end

namespace wuvi
{
struct ChatWeb::Impl
{
    NSView* host = nil;
    WKWebView* view = nil;
    WuviChatDelegate* delegate = nil;
    NSRect frame = NSZeroRect;
    bool shown = false;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

ChatWeb::ChatWeb() : impl (std::make_unique<Impl>()) {}
ChatWeb::~ChatWeb() { close(); }
void ChatWeb::attach (void* contentView) { impl->host = (__bridge NSView*) contentView; }

void ChatWeb::open (const std::string& url)
{
    close();
    if (impl->host == nil) return;
    auto* c = [WKWebViewConfiguration new];
    c.applicationNameForUserAgent = safariName();
    c.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeAll;
    // nobody can sign in here, so the page's "Sign in to chat" (YouTube) and message box (Twitch) are left out: replying
    // is in the browser (the owner, 2026-12-19: it asked to sign in though the browser was). The messages get the room
    NSString* css = @"var s=document.createElement('style');s.textContent='yt-live-chat-renderer #input-panel,.chat-input{display:none!important}';"
                     "document.documentElement.appendChild(s);";
    [c.userContentController addUserScript: [[WKUserScript alloc] initWithSource: css injectionTime: WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly: YES]];
    impl->delegate = [WuviChatDelegate new];
    impl->delegate.page = [NSString stringWithUTF8String: url.c_str()];
    std::weak_ptr<bool> alive = impl->alive;
    impl->delegate.failed = ^(NSString* why) { if (! alive.expired() && onFailed) onFailed (why.UTF8String); };
    impl->view = [[WKWebView alloc] initWithFrame: impl->frame configuration: c];
    impl->view.navigationDelegate = impl->delegate;
    impl->view.UIDelegate = impl->delegate;
    impl->view.underPageBackgroundColor = [NSColor colorWithWhite: 0.06 alpha: 1];
    impl->view.hidden = ! impl->shown;
    [impl->host addSubview: impl->view];
    [impl->view loadRequest: [NSURLRequest requestWithURL: [NSURL URLWithString: impl->delegate.page]]];
}

void ChatWeb::close()
{
    if (impl->view == nil) return;
    impl->view.navigationDelegate = nil;
    impl->view.UIDelegate = nil;
    [impl->view stopLoading];
    NSWindow* w = impl->view.window;
    const bool typing = [w.firstResponder isKindOfClass: NSView.class] && [(NSView*) w.firstResponder isDescendantOf: impl->view];
    [impl->view removeFromSuperview];
    if (typing) [w makeFirstResponder: impl->host];   // (the keys back to Wuvi)
    impl->view = nil;
    impl->delegate = nil;
}

void ChatWeb::place (double x, double y, double w, double h)
{
    if (impl->host == nil) return;
    const double top = impl->host.isFlipped ? y : impl->host.bounds.size.height - y - h;
    const NSRect f = NSMakeRect (x, top, w, h);
    if (NSEqualRects (f, impl->frame)) return;
    impl->frame = f;
    impl->view.frame = f;
}

void ChatWeb::show (bool on)
{
    if (impl->shown == on) return;
    impl->shown = on;
    impl->view.hidden = ! on;
}

void ChatWeb::fetch (const std::string& url, std::function<void (int, std::string)> done)
{
    auto* r = [NSMutableURLRequest requestWithURL: [NSURL URLWithString: [NSString stringWithUTF8String: url.c_str()]]];
    if (r.URL == nil) { done (400, {}); return; }
    r.timeoutInterval = 15;
    [r setValue: [@"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) " stringByAppendingString: safariName()]
        forHTTPHeaderField: @"User-Agent"];
    std::weak_ptr<bool> alive = impl->alive;
    auto call = std::make_shared<std::function<void (int, std::string)>> (std::move (done));
    static NSURLSession* session = [NSURLSession sessionWithConfiguration: NSURLSessionConfiguration.ephemeralSessionConfiguration];
    [[session dataTaskWithRequest: r completionHandler: ^(NSData* d, NSURLResponse* response, NSError* e) {
        auto text = std::make_shared<std::string> (d != nil ? std::string ((const char*) d.bytes, d.length) : std::string());
        const int status = e == nil && [response isKindOfClass: NSHTTPURLResponse.class] ? (int) ((NSHTTPURLResponse*) response).statusCode : 0;
        dispatch_async (dispatch_get_main_queue(), ^{ if (! alive.expired()) (*call) (status, std::move (*text)); });
    }] resume];
}

void ChatWeb::openInBrowser (const std::string& url) { openOutside ([NSURL URLWithString: [NSString stringWithUTF8String: url.c_str()]]); }
} // namespace wuvi
