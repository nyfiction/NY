// The "Studio Hardware" look (0.29.0, the owner's pick of three designs): charcoal modules on a darker ground, an amber
// accent. 1.3.0: the window on eacp; the same colours and shapes as before. 2.21.0 (the owner): the window, the modules
// and the panels in worn steel (Metal.h); what lies on them as it was.

#pragma once

#include "Canvas.h"
#include "Metal.h"
#include "../Core.h"

namespace sc::look
{
using gui::Rgb;
using gui::Box;
using gui::Type;

inline constexpr Rgb background = Rgb::hex (0xff121314);   // the window
inline constexpr Rgb panel = Rgb::hex (0xff1b1c1f);        // a module
inline constexpr Rgb panelLine = Rgb::hex (0xff2a2c30);    // its edge
inline constexpr Rgb field = Rgb::hex (0xff141517);        // inside a module: waveforms, menus, read-outs
inline constexpr Rgb generated = Rgb::hex (0xff2b3a40);    // 2.16.0: a generated take's ground in the samples view (slate)
inline constexpr Rgb control = Rgb::hex (0xff242528);      // a button
inline constexpr Rgb controlOn = Rgb::hex (0xff34363b);    // a pressed-in segment (not amber)
inline constexpr Rgb controlLine = Rgb::hex (0xff3a3c41);
inline constexpr Rgb text = Rgb::hex (0xffe9e6df);
inline constexpr Rgb softText = Rgb::hex (0xffd3cfc6);
inline constexpr Rgb dimText = Rgb::hex (0xff8e8b84);
inline constexpr Rgb wave = Rgb::hex (0xffd8d4cb);
inline constexpr Rgb selection = Rgb::hex (0xffe9e6df);
inline constexpr Rgb playhead = Rgb::hex (0xffe5534b);
inline constexpr Rgb accent = Rgb::hex (0xfff0a43a);       // amber
inline constexpr Rgb onAccent = Rgb::hex (0xff1a1408);     // text on amber
inline constexpr Rgb record = Rgb::hex (0xffe5534b);
inline constexpr Rgb good = Rgb::hex (0xff9ad49a);
inline constexpr Rgb warn = Rgb::hex (0xffe8c468);
inline constexpr Rgb orange = Rgb::hex (0xffe8875a);
inline constexpr Rgb meterAmber = Rgb::hex (0xffe8a33a);   // Keys & Aftertouch's bars, the envelope
inline constexpr Rgb meterTrack = Rgb::hex (0xff141517);   // (2.21.0: was 2c2f35, the steel's own grey)
inline constexpr Rgb meterReleased = Rgb::hex (0xff6d6a64);

inline Type titleType() { return Type::strong (10.5f); }   // the small uppercase module titles ("OVERVIEW", "PLAY")

inline std::string upper (std::string s)
{
    for (auto& c : s)
        if (c >= 'a' && c <= 'z')
            c = (char) (c - 'a' + 'A');
    return s;
}

// 2.21.0: the modules are worn steel plates (Metal.h); `at` = the module's place in the picture
inline void module (gui::Canvas& g, Box r, metal::Place at) { metal::plate (g, r, 9.0f, at); }
inline void smallModule (gui::Canvas& g, Box r, metal::Place at) { metal::plate (g, r, 5.0f, at); }   // the side panels'

// 2.21.0: a dark, flat screen sunk into a module: what waveforms, lists and graphs lie on (no metal under them)
inline void screen (gui::Canvas& g, Box r, float radius)
{
    g.colour (field);
    g.fillRound (r, radius);
}

inline void title (gui::Canvas& g, const std::string& t, Box r)
{
    g.colour (dimText);
    g.text (upper (t), r, titleType());
}

inline Rgb labelColour (Label l)
{
    switch (l)
    {
        case Label::plain:    return Rgb::hex (0xff6fa8dc);
        case Label::vibrato:  return Rgb::hex (0xffb48ee0);
        case Label::slide:    return Rgb::hex (0xffe8c468);
        case Label::rise:     return Rgb::hex (0xffe8a8c8);
        case Label::fall:     return Rgb::hex (0xffe8875a);
        case Label::harmonic: return Rgb::hex (0xff86c98a);
        case Label::chord:    return Rgb::hex (0xff5fd0c8);
        case Label::unclear:  return Rgb::hex (0xff7b7e85);
    }
    return Rgb::hex (0xff808080);
}

inline Rgb noteColour (const Note& n) { return n.excluded ? Rgb::hex (0xff55585e) : labelColour (n.label); }

inline const char* minus() { return "\xe2\x88\x92"; }   // a true minus sign
} // namespace sc::look
