// The worn metal behind Chop's controls (2.21.0, the owner's choice for every NY app but the Deep family: "Tarnished
// Steel", DEV/Libs/WornMetal): two seamless pictures (Resources/Metal, built into the program), repeated, never
// stretched, with the edges drawn in code. Only on the window, the modules and the panels: never under waveforms,
// lists, read-outs or text fields.
#pragma once

#include "Canvas.h"

namespace sc::metal
{
// Where in the steel's picture (1024 x 1024 points, repeated) a module starts: each at its own place, so no two show
// the same scratches, and chosen by measuring so that no rust or bright wear lies behind its captions: the small grey
// text (dimText) keeps a contrast of 3.5 or more against the brightest 5 % of the metal round it.
struct Place { float u, v; };
namespace place
{
inline constexpr Place topBar { 238, 280 }, samples { 905, 729 }, rack { 951, 523 }, detail { 42, 198 }, list { 731, 405 },
    effects { 892, 888 }, volume { 48, 778 }, envelope { 950, 26 }, keys { 718, 673 }, empty { 378, 546 },
    progress { 825, 251 }, card { 739, 825 }, about { 645, 251 }, keymap { 675, 326 }, writeSheet { 573, 540 },
    source { 567, 797 }, savesAs { 429, 206 }, waves { 595, 670 }, meter { 696, 970 }, transport { 992, 351 }, detect { 861, 382 };
}

// a module: the plate's steel, darker towards its edge, a thin light line inside it, a dark one on it
void plate (gui::Canvas&, gui::Box, float radius, Place);
// the soft shadow a module casts on what is behind it (drawn by what is behind it)
void shadow (gui::Canvas&, gui::Box, float radius);
// the window behind the modules: dark steel, its outer edge worn to the bare metal
void window (gui::Canvas&, gui::Box);
// a panel shown over the window (the Record panel): the same dark steel with a module's edge
void panel (gui::Canvas&, gui::Box, float radius);
} // namespace sc::metal
