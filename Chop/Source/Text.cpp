#include "Text.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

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
#if defined (_WIN32)
        localtime_s (&tm, &t);
#else
        localtime_r (&t, &tm);
#endif
        return tm;
    }

    long offsetMinutes (const std::tm& local)   // local time's distance from UTC
    {
#if defined (_WIN32)
        std::tm copy = local;
        const auto asUtc = _mkgmtime (&copy);   // the local fields read as UTC
        copy = local;
        const auto real = std::mktime (&copy);
        return (long) (asUtc - real) / 60;
#else
        return local.tm_gmtoff / 60;
#endif
    }
}

std::string nowIso8601()
{
    int ms = 0;
    const auto tm = localNow (ms);
    const long off = offsetMinutes (tm);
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
