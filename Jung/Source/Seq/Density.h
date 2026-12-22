// Aftertouch -> a pressure level (M7, reworked in 0.9.0; since 0.38.0 the shared PerKeyPressure
// library's perkey::PressureLevels, in DEV/Libs/PerKeyPressure, extracted from this file).
//
//   input      : per-key pressure (poly aftertouch, or MPE channel pressure the processor's
//                perkey::KeyRouter attributed to a key) and/or shared channel pressure, chosen by the
//                "Pattern Pressure" source parameter
//   smoothing  : one-pole, 60 ms time constant, computed in closed form from the song position
//                of each pressure event - so it does not depend on host block sizes
//   levels     : 1 from LEVEL 1 (patATThresh), 2 from LEVEL 2 (patATPoly), 0.1 hysteresis
//   timing     : the level is evaluated only on beat boundaries (the processor asks at each beat)
//
// Jung has two: the drums' (polyrhythm) and the bass's (variations, 0.35.0).

#pragma once

#include "PerKeyPressure.h"

namespace jung
{
using DensityControl = perkey::PressureLevels;
} // namespace jung
