// Jung's look on eacp (1.1.0, the makeasound plan's step 4): the palette, the type sizes, the knob and the titled
// section every panel draws. The same look the window has had since 0.65.0 (Mug Synth's palette and knob, a thin amber
// value ring, one hue per voice), drawn with the kit (Kit/Kit.h) in design units.

#pragma once

#include "Kit/Kit.h"

namespace jung::window
{
namespace kit = jung::kit;
using kit::Box;
using kit::Color;
using kit::Painter;

namespace colours
{
    inline Color argb (std::uint32_t c) { return Color::fromARGB (c); }
    inline const Color background = argb (0xff141617);   // steel greys (1.4.0); the metal itself: Skin.h
    inline const Color panel      = argb (0xff1b1e20);   // pads, cards and pop-ups: flat, no metal
    inline const Color panelEdge  = argb (0xff3a3e41);
    inline const Color control    = argb (0xff0e0e0d);
    inline const Color track      = argb (0xff2c2a26);
    inline const Color text       = argb (0xffece5d3);   // cream
    inline const Color dimText    = argb (0xff9d968a);
    inline const Color accent     = argb (0xfff2a33a);   // amber
    inline const Color orange     = argb (0xffff8a3d);
    inline const Color warning    = argb (0xffff5a4a);
    inline const Color playing    = argb (0xfff2a33a);   // a playing pad: lit amber
    inline const Color pending    = argb (0xffece5d3);   // waiting for its beat: a cream outline
    inline const Color black      = argb (0xff000000);
    inline const Color white      = argb (0xffffffff);
    inline const Color bass       = argb (0xff45c6cf);   // the bass voice: teal

    // One hue per voice (kick, snare, closed hat, open hat, ghost, tom, ride, break / floor tom).
    inline Color voice (int v)
    {
        static const std::uint32_t hues[] { 0xffe0583a, 0xffff8a3d, 0xffe8c25a, 0xffd9c9a0,
                                            0xff9cbf6a, 0xff6f9fd8, 0xffa99ad8, 0xffd48aa8 };
        return argb (hues[v & 7]);
    }
}

// The window's type, by its size on the layout (a line's height), in the system's interface font.
kit::Font font (float size, bool bold = false);

// A section's title on its metal plate (the plate is in the window's picture, Skin.h).
void drawSectionTitle (Painter&, const Box& area, std::string_view title, Color titleColour = colours::accent);

// A titled, rounded flat panel behind a group of controls, on the cards over the window.
void drawSection (Painter&, const Box& area, std::string_view title, Color titleColour = colours::accent);

// The knob: a black knurled skirt, a silver cap, a white pointer, 11 ticks and an amber value ring (from the centre
// when bipolar). position 0..1 sweeps from 0.8 pi before 12 o'clock to 0.8 pi after it, clockwise.
// played (0..1, < 0 = none): where a wheel takes the value while the knob stays: a cream arc from the knob to there (1.9.0).
void drawKnob (Painter&, const Box& area, float position, bool bipolar, bool enabled, float played = -1.0f);

// A meter's bed: the controls' black with their outline, so a meter's edges line up with a menu's above it (1.9.0).
void drawMeterBed (Painter&, const Box& area);

// A slider: a thin black track, amber up to a cap in the knobs' silver (1.9.0). For values that go from low to high; one
// with + and - (pan, VELOCITY) stays a knob.
void drawSlider (Painter&, const Box& area, float position);
} // namespace jung::window
