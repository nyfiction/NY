#pragma once
// Text helpers for Wuv's core (0.41.0: the core speaks std::string; the interface converts at its edge).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace wuv::text
{
// a number with a fixed count of decimals ("%.1f")
inline std::string fixed (double v, int decimals)
{
    char buf[64];
    std::snprintf (buf, sizeof (buf), "%.*f", std::max (0, decimals), v);
    return buf;
}
inline std::string padLeft (std::string s, char with, size_t width) { if (s.size() < width) s.insert (0, width - s.size(), with); return s; }
inline std::string trim (std::string_view s)
{
    const auto a = s.find_first_not_of (" \t\r\n");
    if (a == std::string_view::npos) return {};
    return std::string (s.substr (a, s.find_last_not_of (" \t\r\n") - a + 1));
}
inline std::string lower (std::string s) { std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); }); return s; }
inline bool contains (std::string_view s, std::string_view part) { return s.find (part) != std::string_view::npos; }
inline bool startsWith (std::string_view s, std::string_view p) { return s.substr (0, p.size()) == p; }
inline bool endsWith (std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr (s.size() - p.size()) == p; }
inline bool onlyOf (std::string_view s, std::string_view allowed) { return s.find_first_not_of (allowed) == std::string_view::npos; }
// pieces between `by` (empty pieces dropped)
inline std::vector<std::string> split (std::string_view s, char by)
{
    std::vector<std::string> out;
    size_t from = 0;
    for (;;)
    {
        const auto at = s.find (by, from);
        const auto piece = s.substr (from, at == std::string_view::npos ? std::string_view::npos : at - from);
        if (! piece.empty()) out.emplace_back (piece);
        if (at == std::string_view::npos) return out;
        from = at + 1;
    }
}
// Natural order: letters ignoring case, runs of digits by their value ("Preset 9" < "Preset 10"); < 0, 0, > 0
inline int compareNatural (std::string_view a, std::string_view b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        if (std::isdigit ((unsigned char) a[i]) && std::isdigit ((unsigned char) b[j]))
        {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && a[i2] == '0') ++i2;
            while (j2 < b.size() && b[j2] == '0') ++j2;
            size_t ie = i2, je = j2;
            while (ie < a.size() && std::isdigit ((unsigned char) a[ie])) ++ie;
            while (je < b.size() && std::isdigit ((unsigned char) b[je])) ++je;
            if (ie - i2 != je - j2) return ie - i2 < je - j2 ? -1 : 1;   // more digits = larger
            if (const int c = a.substr (i2, ie - i2).compare (b.substr (j2, je - j2)); c != 0) return c < 0 ? -1 : 1;
            i = ie; j = je;
            continue;
        }
        const int ca = std::tolower ((unsigned char) a[i]), cb = std::tolower ((unsigned char) b[j]);
        if (ca != cb) return ca < cb ? -1 : 1;
        ++i; ++j;
    }
    return a.size() - i == b.size() - j ? 0 : (a.size() - i < b.size() - j ? -1 : 1);
}
inline bool containsIgnoringCase (std::string_view s, std::string_view part) { return lower (std::string (s)).find (lower (std::string (part))) != std::string::npos; }

inline std::string join (const std::vector<std::string>& parts, std::string_view with)
{
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) { if (i > 0) out += with; out += parts[i]; }
    return out;
}

// A name safe as a file name on macOS, Windows and in the browser: drops the characters those reserve or treat
// specially ("#@,;:<>*^|?\\/ and control characters), trims spaces, at most 128 bytes (never splitting a character)
inline std::string legalFileName (std::string_view name)
{
    std::string out;
    for (const char c : name)
        if ((unsigned char) c >= 32 && std::string_view ("\"#@,;:<>*^|?\\/").find (c) == std::string_view::npos) out += c;
    out = trim (out);
    if (out.size() > 128)
    {
        std::size_t n = 128;
        while (n > 0 && ((unsigned char) out[n] & 0xc0) == 0x80) --n;
        out = trim (out.substr (0, n));
    }
    return out;
}
} // namespace wuv::text

namespace wuv
{
// Appending to a std::string with << (as report texts are written): strings, characters and whole numbers
inline std::string& operator<< (std::string& s, const std::string& v) { return s += v; }
inline std::string& operator<< (std::string& s, const char* v) { return s += v; }
inline std::string& operator<< (std::string& s, char v) { return s += v; }
template <typename T, typename = std::enable_if_t<std::is_integral_v<T> && ! std::is_same_v<T, bool> && ! std::is_same_v<T, char>>>
inline std::string& operator<< (std::string& s, T v) { return s += std::to_string (v); }
} // namespace wuv
