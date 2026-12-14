#pragma once
// The main window, macOS: marked not opaque (the owner, 2026-12-13: a captured window must keep moving even when
// Wuvi's window covers it). macOS tells an app its window is hidden when OPAQUE windows cover it, and many apps
// (music apps among them) stop drawing then: Wuvi's own window would freeze what it records. A window that isn't opaque
// covers nothing as far as that goes; it still looks the same.
namespace wuvi
{
void letWindowsBelowKeepDrawing (void* nsWindow);
}
