#include "MacWindow.h"
#import <AppKit/AppKit.h>

namespace wuvi
{
void letWindowsBelowKeepDrawing (void* handle)
{
    NSWindow* w = (__bridge NSWindow*) handle;
    if (w == nil || ! [w isKindOfClass: NSWindow.class]) return;
    w.opaque = NO;
    // (its own colour, nearly solid: the content draws over it anyway)
    w.backgroundColor = [NSColor colorWithSRGBRed: 0.106 green: 0.114 blue: 0.133 alpha: 0.999];
}
} // namespace wuvi
