// Keys Chop's window does not use go on to the music app (2026-12-14, the owner: the space bar must start and stop the
// host's transport while a plug-in's window is open). On macOS a click makes the window's view the key target, and
// eacp's native views keep every key they are handed; pass() hands the key being dispatched now on to the view that
// hosts the window, up the host's responder chain (eacp's EmbedderKeyForwarder, the route its web views use).
// Elsewhere it does nothing: makeasound's Editor::forwardUnhandledKey is the route there (Windows VST3).
#pragma once

#include <memory>

namespace eacp::Graphics
{
class View;
struct KeyEvent;
}

namespace sc
{
class HostKeys
{
public:
    explicit HostKeys (eacp::Graphics::View& window);
    ~HostKeys();

    // True when the key went to the host (macOS, inside the window's keyDown / keyUp).
    bool pass (const eacp::Graphics::KeyEvent& key);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace sc
