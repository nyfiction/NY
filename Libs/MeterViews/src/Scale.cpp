#include "MeterViews/Scale.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace meterviews
{
float FrequencyAxis::toX (float hz, float left, float width) const
{
    return left + width * std::log (std::max (hz, 1.0f) / lowHz) / std::log (highHz / lowHz);
}

float FrequencyAxis::toHz (float x, float left, float width) const
{
    return lowHz * std::pow (highHz / lowHz, std::clamp ((x - left) / width, 0.0f, 1.0f));
}

float DbAxis::toY (float db, float top, float height) const
{
    return top + height * (topDb - db) / (topDb - bottomDb);
}

float DbAxis::toDb (float y, float top, float height) const
{
    return topDb - (y - top) / height * (topDb - bottomDb);
}

std::string frequencyLabel (float hz)
{
    char buf[16];
    if (hz >= 1000.0f) std::snprintf (buf, sizeof (buf), "%gk", (double) (hz / 1000.0f));
    else std::snprintf (buf, sizeof (buf), "%g", (double) hz);
    return buf;
}

std::string dbLabel (float db, bool sign)
{
    char buf[16];
    std::snprintf (buf, sizeof (buf), sign && db > 0 ? "+%g" : "%g", (double) db);
    return buf;
}
} // namespace meterviews
