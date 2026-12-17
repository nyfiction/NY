#include <HostKeys/HostKeys.h>

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <eacp/Core/Core.h>
#include <eacp/Graphics/View/View.h>
#include <eacp/Graphics/Window/KeyForwarding-macOS.h>

#import <AppKit/AppKit.h>

namespace ny
{
struct HostKeys::Impl
{
    explicit Impl (eacp::Graphics::View& panel) : forwarder (panel) {}
    eacp::Graphics::EmbedderKeyForwarder forwarder;
};

HostKeys::HostKeys (eacp::Graphics::View& panel) : impl (std::make_unique<Impl> (panel)) {}
HostKeys::~HostKeys() = default;

bool HostKeys::pass (const eacp::Graphics::KeyEvent&)
{
    // the key being dispatched is AppKit's current event: the forwarder needs the NSEvent itself to send it on
    NSEvent* event = NSApp != nil ? NSApp.currentEvent : nil;
    if (event == nil || (event.type != NSEventTypeKeyDown && event.type != NSEventTypeKeyUp))
        return false;
    impl->forwarder.forward (eacp::Graphics::nativeKeyEventFrom (event));
    return true;
}

void HostKeys::handOn (const eacp::Graphics::KeyEvent& key, MakeASound::Editor* editor, eacp::Graphics::View& panel)
{
    if (! ((editor != nullptr && editor->forwardUnhandledKey (key)) || pass (key)))
        panel.passKeyOn();
}
} // namespace ny
