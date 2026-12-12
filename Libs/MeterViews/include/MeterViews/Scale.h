// Mappings shared by the displays: a log frequency axis and a linear dB axis, and the frequency labels they print.
#pragma once

#include <string>

namespace meterviews
{
struct FrequencyAxis
{
    float lowHz = 20.0f, highHz = 20000.0f;
    float toX (float hz, float left, float width) const;       // pixels
    float toHz (float x, float left, float width) const;
};

struct DbAxis
{
    float topDb = 18.0f, bottomDb = -18.0f;
    float toY (float db, float top, float height) const;
    float toDb (float y, float top, float height) const;
};

std::string frequencyLabel (float hz);   // "50", "1k", "10k"
std::string dbLabel (float db, bool sign);   // "+6", "-12", "0"
} // namespace meterviews
