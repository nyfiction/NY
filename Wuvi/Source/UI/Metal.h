#pragma once
// The worn-metal look (the owner, 2026-12-19: "Tarnished Steel"): the window's background and the panels are seamless
// metal pictures (Resources/metal, built into the program), repeated, never stretched; the edges are drawn in code, so
// they follow a resized window. Only Wuvi's own window: nothing here reaches a shot's picture. No metal under pictures,
// lists, meters, graphs, text fields, the chat or the colour picker: those keep plain, dark backgrounds.
#include "Kit/Widgets.h"

namespace wuvi::metal
{
// The window's background: dark metal. `dim` darkens it (1: as it is)
void drawFrame (ui::Painter&, ui::Box, float dim = 1.f);
// A panel: a shadow, the plate (each box starts at another place of the picture), darker toward its edges, a thin
// light line inside them. `edge`: an outline (a chosen panel), else a dark line. `tint` colours the metal
void drawPlate (ui::Painter&, ui::Box, float radius = 6, std::optional<ui::Color> edge = {}, ui::Color tint = ui::Color::white());
// The top bar: a plate across the window, its lower edge against what's under it
void drawBar (ui::Painter&, ui::Box);
// A plain dark bed in a panel, for a list or small pictures
void drawBed (ui::Painter&, ui::Box);
// Both pictures could be read (the checks ask)
bool ready();
} // namespace wuvi::metal
