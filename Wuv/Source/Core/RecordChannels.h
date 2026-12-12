// 0.34.0 (the owner): the Record window's Mono / Stereo choice. Stereo is always a proper pair: left = an odd input,
// right = the even one after it (1+2, 3+4 ...), never 2+3 or 2+1. Channels are 0-based here (input 1 = 0).
#pragma once

#include <vector>

namespace recordchannels
{
// The pair an input belongs to: {0, 1} for input 1 or 2, {2, 3} for 3 or 4 ...; {} when the device has no partner for it.
inline std::vector<int> pairOf (int channel, int numChannels)
{
    const int left = channel - channel % 2;
    if (channel < 0 || left + 1 >= numChannels) return {};
    return { left, left + 1 };
}

// What to select after switching to `stereo` (or mono), starting from the current / remembered channels: stereo = the
// proper pair of the first channel; mono = the first channel (the left of a pair). {} when nothing fits.
inline std::vector<int> forMode (const std::vector<int>& current, bool stereo, int numChannels)
{
    const int first = current.empty() ? 0 : current.front();
    if (stereo) return pairOf (first, numChannels);
    if (first < 0 || first >= numChannels) return numChannels > 0 ? std::vector<int> { 0 } : std::vector<int> {};
    return { first };
}

// Stereo needs at least two inputs; the remembered channels say which mode was last used (none: stereo when possible).
inline bool startsStereo (const std::vector<int>& remembered, int numChannels)
{
    if (numChannels < 2) return false;
    return remembered.empty() || remembered.size() == 2;
}
} // namespace recordchannels
