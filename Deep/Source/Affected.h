// Which frequencies a knob changes: what SPECTRUM lights up while it is turned (the owner, 2026-12-18). The knobs of BASS
// work on the note being played, so theirs move with it.
#pragma once

#include "Chain.h"
#include <string>
#include <utility>
#include <vector>

namespace deep
{
struct Affected
{
    std::vector<std::pair<float, float>> ranges;   // Hz, low to high; none: nothing lights
    std::string text;                              // "MUD  around 420 Hz"
};
// path: the parameter ("Bass/Sub"); noteHz: the note now or the last one (0: none heard yet); direction: which way
// TONE is being turned (-1 to the bass, +1 to the mids, 0 not turned yet)
Affected affectedBy (const std::string& path, const Settings&, float noteHz, int direction);
} // namespace deep
