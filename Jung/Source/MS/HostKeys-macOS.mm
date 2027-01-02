#include "HostKeys.h"

#include <eacp/Core/Core.h>
#include <eacp/Graphics/View/View.h>
#include <eacp/Graphics/Window/KeyForwarding-macOS.h>

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

namespace jung::ms
{
struct HostKeys::Impl
{
    explicit Impl (eacp::Graphics::View& window) : forwarder (window) {}
    eacp::Graphics::EmbedderKeyForwarder forwarder;
};

namespace
{
// Cmd-. doesn't arrive as a key where the host shows the window from a helper process (Logic): macOS turns it into
// "cancel" there, and eacp's views don't know that command. It becomes the key it was, so the window gets it like every
// other one (and hands it on). As in Libs/HostKeys 1.0.1.
void cancelIsAKey (id self, SEL command, id sender)
{
    NSEvent* event = NSApp.currentEvent;
    if (event.type == NSEventTypeKeyDown && (event.modifierFlags & NSEventModifierFlagCommand) != 0)
        [(NSView*) self keyDown: event];
    else
        [[(NSView*) self nextResponder] tryToPerform: command with: sender];
}

// 1.12.0 (the owner: changing presets while playing sometimes froze Logic and Jung for a few seconds). Logic shows the window
// from a helper process. There macOS makes the window's thread wait for Logic now and then (a click, the keyboard focus), in a
// run loop mode of its own that serves nothing else. When Logic asks for Jung's settings at that moment (its autosave, every
// 30 s while something changes), each waits for the other until macOS gives up, 4 s later. With that mode among the
// common ones the request is answered during the wait. (Without a helper process, or if macOS renames the mode: no effect.)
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

HostKeys::HostKeys (eacp::Graphics::View& window) : impl (std::make_unique<Impl> (window))
{
    answerWhileWaiting();
    if (auto* view = (__bridge NSView*) window.getHandle()) // (once per class of view, which is this plug-in's own)
        class_addMethod ([view class], @selector (cancelOperation:), (IMP) cancelIsAKey, "v@:@");
}
HostKeys::~HostKeys() = default;

bool HostKeys::pass (const eacp::Graphics::KeyEvent&)
{
    // The key being dispatched is AppKit's current event: the forwarder needs the NSEvent itself to send it on
    NSEvent* event = NSApp != nil ? NSApp.currentEvent : nil;

    if (event == nil || (event.type != NSEventTypeKeyDown && event.type != NSEventTypeKeyUp))
        return false;

    impl->forwarder.forward (eacp::Graphics::nativeKeyEventFrom (event));
    return true;
}
} // namespace jung::ms
