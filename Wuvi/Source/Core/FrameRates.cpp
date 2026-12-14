#include "FrameRates.h"
#include <algorithm>

namespace wuvi::rates
{
const std::vector<int>& standard()
{
    static const std::vector<int> r { 24, 25, 30, 50, 60 };
    return r;
}

bool supports (const std::vector<double>& modes, int r)
{
    // 29.97 counts as 30, 59.94 as 60
    return std::any_of (modes.begin(), modes.end(), [r] (double m) { return m >= r - 0.1; });
}

std::vector<int> common (const std::vector<std::vector<double>>& cameras)
{
    std::vector<int> out;
    for (int r : standard())
        if (std::all_of (cameras.begin(), cameras.end(), [r] (const auto& c) { return c.empty() || supports (c, r); }))
            out.push_back (r);
    if (out.empty()) out.push_back (standard().front());
    return out;
}

int choose (int wanted, const std::vector<int>& offered)
{
    if (offered.empty()) return wanted;
    if (std::find (offered.begin(), offered.end(), wanted) != offered.end()) return wanted;
    int best = 0;
    for (int r : offered) if (r < wanted) best = std::max (best, r);
    return best > 0 ? best : *std::min_element (offered.begin(), offered.end());
}
} // namespace wuvi::rates
