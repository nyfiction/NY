// HostKeys: a plug-in panel's keys it does not use go on to the music app (the owner's rule for every NY plug-in,
// 2026-12-14 for Ox, made general 2026-12-16: the space bar must start and stop the transport while a panel is open).
//
// On macOS a click makes the panel's view the window's key target, and eacp's native views keep every key they are
// handed. pass() hands the key being dispatched now on to the view that hosts the panel, up the host's responder
// chain, or to the host's main window when the panel is a window of its own (eacp's EmbedderKeyForwarder, the route
// its web views use). Elsewhere it does nothing: makeasound's Editor::forwardUnhandledKey is the route there.
//
// Use, in the panel's root view (an eacp View / ComponentHost):
//     MakeASound::Editor* editor = nullptr;   // set by the Editor that shows the view
//     ny::HostKeys hostKeys { *this };
//     void keyDown (const KeyEvent& k) override { if (! (typing && ...)) hostKeys.handOn (k, editor, *this); }
//     void keyUp   (const KeyEvent& k) override { ... the same ... }
#pragma once

#include <memory>

namespace eacp::Graphics
{
class View;
struct KeyEvent;
}
namespace MakeASound
{
class Editor;
}

namespace ny
{
class HostKeys
{
public:
    explicit HostKeys (eacp::Graphics::View& panel);
    ~HostKeys();

    // True when the key went to the host (macOS, inside the panel's keyDown / keyUp).
    bool pass (const eacp::Graphics::KeyEvent& key);

    // The whole route for a key the panel does not use: the format's host first (Windows), then pass(), and failing
    // both eacp's own passKeyOn().
    void handOn (const eacp::Graphics::KeyEvent& key, MakeASound::Editor* editor, eacp::Graphics::View& panel);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace ny
