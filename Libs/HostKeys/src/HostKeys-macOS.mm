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

// Logic and a panel could both stop for about 4 s (first seen with Jung, 2027-01-01). In Logic's helper process macOS now
// and then makes the panel's main thread wait for Logic, in a run loop mode of its own that serves nothing else. When
// Logic asks for the plug-in's state at that moment (its autosave), each waits for the other until macOS gives up.
// With that mode among the common ones, the request is answered during the wait. Without a helper process, or if macOS
// renames the mode, this has no effect.
void answerWhileWaiting()
{
    static const bool done = []
    {
        if ([NSProcessInfo.processInfo.processName hasPrefix: @"AUHostingService"])
            CFRunLoopAddCommonMode (CFRunLoopGetMain(), CFSTR ("com.apple.run-loop-mode.view-bridge.blocks"));
        return true;
    }();
    (void) done;
}
} // namespace

HostKeys::HostKeys (eacp::Graphics::View& panel) : impl (std::make_unique<Impl> (panel))
{
    answerWhileWaiting();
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
