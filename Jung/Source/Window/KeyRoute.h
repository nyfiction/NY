// Which keys Jung's window keeps (1.3.2, the owner 2026-12-14: with the window open the space bar must still start and
// stop the music app's transport). A key goes to the focused component (or the window when none is, or when the focused
// one is no longer showing: a closed panel), then to each of its parents, as eacp's ComponentHost offers it. True when
// one of them used it (an open menu: only the arrows, Return and Esc); the plug-in hands every other key on to the host (Source/MS/HostKeys).
#pragma once

#include <eacp/UI/UI.h>

namespace jung::window
{
bool offerKey (eacp::UI::ComponentHost& host, const eacp::Graphics::KeyEvent& key, bool down);
}
