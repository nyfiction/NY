#include "TimeFormat.h"
#include "Text.h"
#include <cmath>
#include <cstdlib>

namespace wuv
{
std::string formatTime (int64 sample, double sampleRate, TimeUnit unit)
{
    if (unit == TimeUnit::samples)
        return std::to_string (sample);
    const bool negative = sample < 0;
    const auto ms = (int64) std::llround (std::abs ((double) sample) / std::max (1.0, sampleRate) * 1000.0);
    const auto h = ms / 3600000, m = (ms / 60000) % 60, s = (ms / 1000) % 60, frac = ms % 1000;
    std::string out;
    if (h > 0) out = std::to_string (h) + ":";
    out += text::padLeft (std::to_string (m), '0', 2) + ":" + text::padLeft (std::to_string (s), '0', 2) + "."
         + text::padLeft (std::to_string (frac), '0', 3);
    return negative ? "-" + out : out;
}

std::string formatRulerTime (double seconds, double step)
{
    const int decimals = step >= 1.0 ? 0 : step >= 0.1 ? 1 : step >= 0.01 ? 2 : 3;
    const auto total = std::abs (seconds);
    const auto h = (int) (total / 3600.0), m = (int) (std::fmod (total, 3600.0) / 60.0);
    const double s = std::fmod (total, 60.0);
    std::string sec = decimals == 0 ? std::to_string ((int) std::floor (s + 1e-9)) : text::fixed (s, decimals);
    if (s < 10.0 - 0.5 * std::pow (10.0, -decimals))
        sec = "0" + sec;
    const std::string out = h > 0 ? std::to_string (h) + ":" + text::padLeft (std::to_string (m), '0', 2) + ":" + sec
                                  : std::to_string (m) + ":" + sec;
    return seconds < 0 ? "-" + out : out;
}

int64 parseTime (const std::string& input, double sampleRate, TimeUnit unit)
{
    const auto t = text::trim (input);
    if (t.empty())
        return -1;
    if (unit == TimeUnit::samples)
        return text::onlyOf (t, "0123456789") ? std::strtoll (t.c_str(), nullptr, 10) : -1;
    if (! text::onlyOf (t, "0123456789:."))
        return -1;
    const auto parts = text::split (t, ':');
    if (parts.size() > 3)
        return -1;
    double seconds = 0.0;
    for (const auto& p : parts)
        seconds = seconds * 60.0 + std::strtod (p.c_str(), nullptr);
    return (int64) std::llround (seconds * sampleRate);
}

std::string formatBytes (int64 bytes)
{
    if (bytes >= (int64) 1 << 30) return text::fixed ((double) bytes / (1 << 30), 2) + " GB";
    if (bytes >= 1 << 20)         return text::fixed ((double) bytes / (1 << 20), 1) + " MB";
    if (bytes >= 1 << 10)         return std::to_string ((int) std::lround ((double) bytes / (1 << 10))) + " KB";
    return std::to_string (bytes) + " bytes";
}
} // namespace wuv
