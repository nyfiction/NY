#pragma once
// Times shown and typed in Wuv: "m:ss.mmm" (or "h:mm:ss.mmm" past an hour), or plain sample numbers.
#include "EditOps.h"
#include <string>

namespace wuv
{
enum class TimeUnit { time, samples };

std::string formatTime (int64 sample, double sampleRate, TimeUnit unit = TimeUnit::time);
// Short form for the ruler: "1:12.5", "0:03", "1:00:00" (decimals as many as the step needs)
std::string formatRulerTime (double seconds, double step);
// Reads "1:23.456", "83.456", "1:02:03.5" (time) or "123456" (samples); -1 if it can't
int64 parseTime (const std::string& text, double sampleRate, TimeUnit unit = TimeUnit::time);
// "3.2 MB", "1.4 GB"
std::string formatBytes (int64 bytes);
} // namespace wuv
