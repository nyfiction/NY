#pragma once
// The worn metal behind the controls (1.3.0, the owner: "Tarnished Steel" for every NY app but the Deep family).
// Two seamless pictures, repeated, never stretched: `plate` for the bars and panels, `frame` (darker) for the window
// around them. Only backgrounds: never under the waveform, meters, lists, graphs or text fields.
// Without the pictures (a tool that has no resources) the plain dark colours from before are drawn.
#include "Kit.h"
#include <filesystem>

namespace wuv::ui
{
// Reads metal-plate.jpg and metal-frame.jpg, once, when the program starts
void loadMetal (const std::filesystem::path& folder);

// `at`: the place in the picture (points) where the box's top left corner lies, so no two panels show the same wear
void paintFrameMetal (Painter&, const Box&, Point at);
// A plate: the metal, darker towards its edges, with a thin worn light line just inside them
void paintPlate (Painter&, const Box&, float radius, Point at);
// A groove between two groups of controls on a plate: a dark line with light on its right side
void paintGroove (Painter&, float x, float top, float height);
} // namespace wuv::ui
