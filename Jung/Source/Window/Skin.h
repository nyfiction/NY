// The window's metal (1.4.0): NY's Tarnished Steel, one baked picture per layout of the window (Skin/*.jpg: the window's
// background, the outside frame, every section plate), drawn first, under everything. Made by Skin/make_skin.sh; made
// again when a section, a strip or a label moves (the wear fades out round every knob and letter).

#pragma once

#include "Look.h"
#include <optional>

namespace jung::window::skin
{
enum class Layout { drums, bass, groove, jungbass };   // what is under the voice strips: a drum voice, the bass, the Groove editor; JungBass's window

void draw (Painter&, const Box& window, Layout);

// Only for making the pictures (JungShot --mattes): the window on one flat colour, no metal.
inline std::optional<Color> matte;
} // namespace jung::window::skin
