// Small text and file-name helpers for Chop's plain C++ code (1.2.0): trimming, prefixes, number
// formatting, dates. UTF-8 std::string throughout.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

namespace sc::text
{
inline std::string trim (const std::string& s)
{
    const auto isSpace = [] (unsigned char c) { return std::isspace (c) != 0; };
    size_t a = 0, b = s.size();
    while (a < b && isSpace ((unsigned char) s[a])) ++a;
    while (b > a && isSpace ((unsigned char) s[b - 1])) --b;
    return s.substr (a, b - a);
}
inline bool startsWith (const std::string& s, const std::string& start) { return s.rfind (start, 0) == 0; }
inline bool endsWith (const std::string& s, const std::string& end) { return s.size() >= end.size() && s.compare (s.size() - end.size(), end.size(), end) == 0; }
inline std::string lower (std::string s) { for (auto& c : s) c = (char) std::tolower ((unsigned char) c); return s; }
inline bool endsWithIgnoringCase (const std::string& s, const std::string& end) { return endsWith (lower (s), lower (end)); }
inline bool digitsOnly (const std::string& s) { return ! s.empty() && std::all_of (s.begin(), s.end(), [] (unsigned char c) { return c >= '0' && c <= '9'; }); }
// The part before the first `c` (all of it if none) / after the last `c` (all of it if none)
inline std::string beforeFirst (const std::string& s, char c) { const auto at = s.find (c); return at == std::string::npos ? s : s.substr (0, at); }
inline std::string afterFirst (const std::string& s, char c) { const auto at = s.find (c); return at == std::string::npos ? std::string() : s.substr (at + 1); }
inline std::string afterLast (const std::string& s, char c) { const auto at = s.rfind (c); return at == std::string::npos ? s : s.substr (at + 1); }
inline std::string replaced (std::string s, const std::string& from, const std::string& to)
{
    for (size_t at = 0; ! from.empty() && (at = s.find (from, at)) != std::string::npos; at += to.size())
        s.replace (at, from.size(), to);
    return s;
}
// A number with `places` decimals ("48000", "1.5", "0.250")
inline std::string fixed (double v, int places)
{
    char b[64];
    std::snprintf (b, sizeof (b), "%.*f", std::max (0, places), v);
    return b;
}
inline std::string padLeft (std::string s, size_t width) { return s.size() >= width ? s : std::string (width - s.size(), ' ') + s; }
// The file's name without its extension, and its extension with the dot (".wav")
inline std::string stem (const std::filesystem::path& p) { return p.stem().string(); }
inline std::string name (const std::filesystem::path& p) { return p.filename().string(); }

// Now, local time: ISO 8601 with milliseconds and the offset ("2026-12-09T18:56:44.476-08:00") / for people ("2026-12-09 18:56:44")
std::string nowIso8601();
std::string nowReadable();
} // namespace sc::text

namespace sc::text
{
// Names in the order people expect: numbers inside them by value ("Rec 2" before "Rec 10"), letters ignoring case
inline bool naturalLess (const std::string& a, const std::string& b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        const unsigned char x = (unsigned char) a[i], y = (unsigned char) b[j];
        if (std::isdigit (x) && std::isdigit (y))
        {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && a[i2] == '0') ++i2;
            while (j2 < b.size() && b[j2] == '0') ++j2;
            size_t ie = i2, je = j2;
            while (ie < a.size() && std::isdigit ((unsigned char) a[ie])) ++ie;
            while (je < b.size() && std::isdigit ((unsigned char) b[je])) ++je;
            if (ie - i2 != je - j2) return ie - i2 < je - j2;
            const auto c = a.compare (i2, ie - i2, b, j2, je - j2);
            if (c != 0) return c < 0;
            i = ie;
            j = je;
            continue;
        }
        const int lx = std::tolower (x), ly = std::tolower (y);
        if (lx != ly) return lx < ly;
        ++i;
        ++j;
    }
    return a.size() - i < b.size() - j;
}
} // namespace sc::text
