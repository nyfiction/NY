#include "Text.h"
#include <chrono>

namespace sc::text
{
namespace
{
    std::tm localNow (int& millis)
    {
        const auto now = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t (now);
        millis = (int) (std::chrono::duration_cast<std::chrono::milliseconds> (now.time_since_epoch()).count() % 1000);
        std::tm tm {};
        localtime_r (&t, &tm);
        return tm;
    }
}

std::string nowIso8601()
{
    int ms = 0;
    const auto tm = localNow (ms);
    const long off = tm.tm_gmtoff / 60;
    char b[64];
    std::snprintf (b, sizeof (b), "%04d-%02d-%02dT%02d:%02d:%02d.%03d%c%02ld:%02ld", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                   tm.tm_hour, tm.tm_min, tm.tm_sec, ms, off < 0 ? '-' : '+', std::labs (off) / 60, std::labs (off) % 60);
    return b;
}

std::string nowReadable()
{
    int ms = 0;
    const auto tm = localNow (ms);
    char b[64];
    std::strftime (b, sizeof (b), "%Y-%m-%d %H:%M:%S", &tm);
    return b;
}
} // namespace sc::text
