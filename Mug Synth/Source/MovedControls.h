// Which control each matrix source moves, and by how much: one table for everything that shows it (1.8.0; it was in the
// panel before): the panel's mod wheel and pressure marks (MS/MugEditorMS.cpp) and the phone / iPad page (Web/WebTouch.h).
// A new matrix destination or a new control that one moves: add it here.

#pragma once

#include "Parameters.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace mug
{
// The voice's own maths: the control's value and (source x route) -> the value it has now.
using Moved = std::function<double (double, float)>;

// Every control that `source` (mod::Src) moves: visit (parameter id, route amount x depth, moved).
// value (id) gives a parameter's plain value. Destinations with no control of their own (Pitch, Vib 2, Attack) show only in
// the matrix.
template <typename Value, typename Visit>
void eachMovedControl (int source, Value&& value, Visit&& visit)
{
    const float depth = value (mod::depthId (source));
    auto move = [&] (const char* pid, int destination, const Moved& moved)
    {
        const char* cell = mod::cellId (source, destination);
        const float route = cell != nullptr ? value (cell) * depth : 0.0f;
        if (std::abs (route) >= 0.001f) visit (pid, route, moved);
    };
    const Moved scaled = [] (double b, float g) { return b * std::max (0.0, 1.0 + g); }, added = [] (double b, float g) { return b + g; };
    const Moved faster = [] (double b, float g) { return b * std::exp2 (2.0 * g); };
    move (id::lfoPitch, mod::vib1, added);                       // LFO 1 > PITCH: +1 st
    move (id::cutoff,   mod::cutoff, [] (double b, float g) { return b * std::exp2 (3.0 * g); });
    move (id::emphasis, mod::emph,   [] (double b, float g) { return b + 0.5 * g; });
    move (id::contour,  mod::envAmt, scaled);
    move (id::drive,    mod::drive,  added);
    move (id::volume,   mod::loud,   [] (double b, float g) { return 1.0 + g > 1.0e-4 ? b + 20.0 * std::log10 (1.0 + g) : -1.0e9; });
    move (id::lfoRate,  mod::lfo1Rate, faster);
    move (id::lfo2Rate, mod::lfo2Rate, faster);
    for (const char* pid : { id::lfoPitch, id::lfoFilter, id::lfoAmp })
        if (value (pid) > 0.0f) move (pid, mod::lfo1Amt, scaled);
    if (value (id::stLink) <= 0.5f)
    {
        move (id::stDetune, mod::lr, [] (double b, float g) { return b + 30.0 * g; });
        move (id::stFilter, mod::lr, [] (double b, float g) { return b + 12.0 * g; });
    }
    move (id::mixOsc1, mod::oscMix, [] (double b, float g) { return b * std::clamp (1.0 + g, 0.0, 2.0); });
    move (id::mixOsc2, mod::oscMix, [] (double b, float g) { return b * std::clamp (1.0 - g, 0.0, 2.0); });
    const char* waveIds[]   { id::osc1Wave, id::osc2Wave, id::osc3Wave };
    const char* pwIds[]     { id::osc1Pw, id::osc2Pw, id::osc3Pw };
    const char* morphIds[]  { id::osc1Morph, id::osc2Morph, id::osc3Morph };
    const char* spreadIds[] { id::osc1Spread, id::osc2Spread, id::osc3Spread };
    for (int i = 0; i < 3; ++i)
    {
        if (std::lround (value (waveIds[i])) == (int) Wave::pulse) move (pwIds[i], mod::pw, [] (double b, float g) { return b + 40.0 * g; });
        else move (morphIds[i], mod::morph, added);
        if (value (spreadIds[i]) > 0.0f) move (spreadIds[i], mod::spread, scaled);
    }
}
} // namespace mug
