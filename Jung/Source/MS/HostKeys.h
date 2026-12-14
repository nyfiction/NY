// Keys Jung's window does not use go on to the music app (1.3.2, the owner 2026-12-14: the space bar must start and stop
// the transport while Jung's window is open). On macOS a click makes the window's view the key target, and eacp's native
// views keep every key they are handed; this hands the key being dispatched now on to the view that hosts Jung, up the
// host's responder chain (eacp's EmbedderKeyForwarder, the route its web views use). Elsewhere it does nothing:
// makeasound's Editor::forwardUnhandledKey is the route there (the VST3 on Windows).
#pragma once

#include <memory>

namespace eacp::Graphics
{
class View;
struct KeyEvent;
}

namespace jung::ms
{
class HostKeys
{
public:
    explicit HostKeys (eacp::Graphics::View& window);
    ~HostKeys();

    // True when the key went to the host (macOS, inside the view's keyDown / keyUp).
    bool pass (const eacp::Graphics::KeyEvent& key);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace jung::ms
