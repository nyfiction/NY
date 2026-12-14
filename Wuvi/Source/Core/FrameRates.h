#pragma once
// The frame rate is one setting for all of Wuvi (the owner, 2026-12-13). It offers only the rates that EVERY camera
// in the active shots supports; displays, apps and windows follow whatever rate is chosen.
#include <vector>

namespace wuvi::rates
{
// The rates Wuvi offers at all
const std::vector<int>& standard();   // 24, 25, 30, 50, 60

// One camera: the fastest rate of each of its capture modes. It supports r if a mode reaches r.
bool supports (const std::vector<double>& modeMaxRates, int r);

// The standard rates every camera supports (no cameras: all of them). Never empty: if the cameras share none, the
// slowest standard rate (the camera's nearest mode is used, frames repeated or dropped to match).
std::vector<int> common (const std::vector<std::vector<double>>& cameras);

// The rate to use now: `wanted` if offered, else the fastest offered below it, else the slowest offered
int choose (int wanted, const std::vector<int>& offered);
} // namespace wuvi::rates
