#include <HostKeys/HostKeys.h>

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <eacp/Core/Core.h>
#include <eacp/Graphics/View/View.h>
#include <eacp/Graphics/Window/KeyForwarding-macOS.h>

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

namespace ny
{
struct HostKeys::Impl
{
    explicit Impl (eacp::Graphics::View& panel) : forwarder (panel) {}
    eacp::Graphics::EmbedderKeyForwarder forwarder;
};

namespace
{
// Cmd-. doesn't arrive as a key where the host shows the panel from a helper process (Logic): macOS turns it into
// "cancel" there, and eacp's views don't know that command. It becomes the key it was, so the panel gets it like every
// other one (and hands it on).
void cancelIsAKey (id self, SEL command, id sender)
{
    NSEvent* event = NSApp.currentEvent;
    if (event.type == NSEventTypeKeyDown && (event.modifierFlags & NSEventModifierFlagCommand) != 0)
        [(NSView*) self keyDown: event];
    else
        [[(NSView*) self nextResponder] tryToPerform: command with: sender];
}
} // namespace

HostKeys::HostKeys (eacp::Graphics::View& panel) : impl (std::make_unique<Impl> (panel))
{
    if (auto* view = (__bridge NSView*) panel.getHandle())      // (once per class of view, which is this plug-in's own)
        class_addMethod ([view class], @selector (cancelOperation:), (IMP) cancelIsAKey, "v@:@");
}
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
