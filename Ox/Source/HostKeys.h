// Keys Ox's panel does not use go on to the music app (2026-12-14, the owner: the space bar must start and stop the
// transport while Ox's or OxLite's panel is open). On macOS a click makes the panel's view the window's key target,
// and eacp's native views keep every key they are handed; this hands the one being dispatched now on to the view
// that hosts the panel, up the host's responder chain (eacp's EmbedderKeyForwarder, the route its web views use).
// Elsewhere it does nothing: makeasound's Editor::forwardUnhandledKey is the route there.
#pragma once

#include <memory>

namespace eacp::Graphics
{
class View;
struct KeyEvent;
}

namespace ox::plugin
{
class HostKeys
{
public:
    explicit HostKeys (eacp::Graphics::View& panel);
    ~HostKeys();

    // True when the key went to the host (macOS, inside the panel's keyDown / keyUp).
    bool pass (const eacp::Graphics::KeyEvent& key);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace ox::plugin
