#pragma once
// Pictures of a component with no window at all (tests, JungShot, the guide's and the release's screenshots).
#include "Kit.h"
#include <filesystem>

namespace jung::kit
{
// Draws `component` at its current size into a PNG (scale 2 = Retina pixels); nothing appears on screen.
// It is placed in a host of its own for the duration and put back where it was after.
bool snapshot (Component&, const std::filesystem::path& png, float scale = 2.0f);

// The same, into an image (for composing several into one picture)
eacp::Graphics::Image renderImage (Component&, float scale = 2.0f);
} // namespace jung::kit
