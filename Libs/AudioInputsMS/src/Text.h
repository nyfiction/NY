// Small text helpers (what juce::String gave the JUCE AudioInputs). Internal: not in the include folder.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace audioinputs::ms::text
{
inline std::string lower (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return s;
}

inline bool contains (std::string_view s, std::string_view part) { return s.find (part) != std::string_view::npos; }
inline bool startsWith (std::string_view s, std::string_view p) { return s.substr (0, p.size()) == p; }
inline bool endsWith (std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr (s.size() - p.size()) == p; }

inline std::string trim (std::string_view s, std::string_view chars = " \t\r\n")
{
    const auto a = s.find_first_not_of (chars);
    if (a == std::string_view::npos) return {};
    const auto b = s.find_last_not_of (chars);
    return std::string (s.substr (a, b - a + 1));
}

inline std::string trimEnd (std::string_view s, std::string_view chars)
{
    const auto b = s.find_last_not_of (chars);
    return b == std::string_view::npos ? std::string() : std::string (s.substr (0, b + 1));
}

inline std::string trimStart (std::string_view s, std::string_view chars)
{
    const auto a = s.find_first_not_of (chars);
    return a == std::string_view::npos ? std::string() : std::string (s.substr (a));
}

inline std::vector<std::string> split (std::string_view s, char by)
{
    std::vector<std::string> out;
    size_t from = 0;
    while (from <= s.size())
    {
        const auto at = s.find (by, from);
        const auto piece = s.substr (from, at == std::string_view::npos ? std::string_view::npos : at - from);
        if (! piece.empty()) out.emplace_back (piece);
        if (at == std::string_view::npos) break;
        from = at + 1;
    }
    return out;
}
} // namespace audioinputs::ms::text
