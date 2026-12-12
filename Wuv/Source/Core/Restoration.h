#pragma once
// Restoration (M4): noise reduction and click removal live in DEV/Libs/EffectsCore since 0.37.0 (fx); these are
// the names Wuv's code uses for them.
#include "Effects.h"

namespace wuv
{
using fx::SpectralDenoiser;
using fx::captureNoiseProfile;   // (0.40.0: Wuv's Buffer is the library's: no wrappers needed)
using fx::repairClicks;
using fx::removeMouthClicks;
} // namespace wuv
