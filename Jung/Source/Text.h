// Small text, number and file helpers for Jung's plain C++ code (1.0.1, as Jung moves off JUCE onto makeasound).
// UTF-8 std::string throughout; paths are std::filesystem::path.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace jung::text
{
inline bool isSpace (unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

inline std::string trim (std::string_view s)
{
    size_t a = 0, b = s.size();
    while (a < b && isSpace ((unsigned char) s[a])) ++a;
    while (b > a && isSpace ((unsigned char) s[b - 1])) --b;
    return std::string (s.substr (a, b - a));
}
inline bool startsWith (std::string_view s, std::string_view start) { return s.substr (0, start.size()) == start; }
inline bool endsWith (std::string_view s, std::string_view end) { return s.size() >= end.size() && s.substr (s.size() - end.size()) == end; }
inline bool contains (std::string_view s, std::string_view part) { return s.find (part) != std::string_view::npos; }
// `word` in `s` with no letter or digit right before or after it
inline bool containsWord (std::string_view s, std::string_view word)
{
    const auto edge = [] (char c) { return std::isalnum ((unsigned char) c) == 0 && (unsigned char) c < 0x80; };
    for (size_t at = s.find (word); ! word.empty() && at != std::string_view::npos; at = s.find (word, at + 1))
        if ((at == 0 || edge (s[at - 1])) && (at + word.size() == s.size() || edge (s[at + word.size()])))
            return true;
    return false;
}
inline std::string lower (std::string s) { for (auto& c : s) c = (char) std::tolower ((unsigned char) c); return s; }
inline std::string upper (std::string s) { for (auto& c : s) c = (char) std::toupper ((unsigned char) c); return s; }
inline bool equalIgnoringCase (std::string_view a, std::string_view b) { return lower (std::string (a)) == lower (std::string (b)); }
inline bool endsWithIgnoringCase (std::string_view s, std::string_view end) { return endsWith (lower (std::string (s)), lower (std::string (end))); }

// The part before the first `c` (all of it if none) / after the first `c` ("" if none) / before the last `c` (all if none)
inline std::string beforeFirst (std::string_view s, char c) { const auto at = s.find (c); return std::string (at == std::string_view::npos ? s : s.substr (0, at)); }
inline std::string afterFirst (std::string_view s, char c) { const auto at = s.find (c); return at == std::string_view::npos ? std::string() : std::string (s.substr (at + 1)); }
inline std::string beforeLast (std::string_view s, char c) { const auto at = s.rfind (c); return std::string (at == std::string_view::npos ? s : s.substr (0, at)); }
inline std::string afterLast (std::string_view s, char c) { const auto at = s.rfind (c); return std::string (at == std::string_view::npos ? s : s.substr (at + 1)); }

inline std::string replaced (std::string s, std::string_view from, std::string_view to)
{
    for (size_t at = 0; ! from.empty() && (at = s.find (from, at)) != std::string::npos; at += to.size())
        s.replace (at, from.size(), to);
    return s;
}
inline std::string keepOnly (std::string_view s, std::string_view allowed)
{
    std::string out;
    for (char c : s)
        if (allowed.find (c) != std::string_view::npos) out += c;
    return out;
}
inline std::string without (std::string_view s, std::string_view removed)
{
    std::string out;
    for (char c : s)
        if (removed.find (c) == std::string_view::npos) out += c;
    return out;
}
inline std::vector<std::string> split (std::string_view s, char sep)
{
    std::vector<std::string> out;
    size_t a = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep)
        {
            out.emplace_back (s.substr (a, i - a));
            a = i + 1;
        }
    return out;
}
inline std::string join (const std::vector<std::string>& parts, std::string_view sep)
{
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i)
        out += (i > 0 ? std::string (sep) : std::string()) + parts[i];
    return out;
}

// A whole number read from the start of `s` (leading spaces and a sign allowed; 0 if none)
inline int toInt (std::string_view s) { return (int) std::strtol (std::string (s).c_str(), nullptr, 10); }
inline double toDouble (std::string_view s) { return std::strtod (std::string (s).c_str(), nullptr); }
// A number with `places` decimals ("48000", "1.5", "0.250")
inline std::string fixed (double v, int places)
{
    char b[64];
    std::snprintf (b, sizeof (b), "%.*f", std::max (0, places), v);
    return b;
}
inline std::string hex64 (std::uint64_t v)
{
    char b[32];
    std::snprintf (b, sizeof (b), "%llx", (unsigned long long) v);
    return b;
}

// Names in the order people expect (menus, lists): letters compared without case, runs of digits by their value
// ("Kit 2" before "Kit 10"), spaces skipped, and punctuation before letters and digits. Checked against the order
// Jung's menus had before 1.0.1 (the tests compare every factory and user name).
int compareNatural (std::string_view a, std::string_view b);
inline bool naturalLess (std::string_view a, std::string_view b) { return compareNatural (a, b) < 0; }

// A name safe as a file name: no characters the Finder or the shell treat specially, no leading / trailing dots or
// spaces, at most 128 bytes (the extension kept).
std::string legalFileName (std::string_view name);

// "C#3" style note names: MIDI 60 = C3 (Logic's names) with octaveOfMiddleC 3, = C4 with 4 (scientific: 28 = E1).
std::string noteName (int midi, int octaveOfMiddleC);
} // namespace jung::text

namespace jung::platform
{
// $NAME, or "" when not set (UTF-8; Windows reads the wide environment)
std::string env (const char* name);

// Paths and UTF-8 text (Windows 1.3.0): a std::filesystem::path made from a plain std::string, or turned back with
// .string(), uses Windows' ANSI code page, not UTF-8 (and .string() throws on a name that code page can't hold). Jung's
// strings are UTF-8 everywhere, so every crossing goes through these two. On the Mac they are the plain conversions.
inline std::filesystem::path u8path (std::string_view utf8)
{
    return std::filesystem::path (std::u8string (reinterpret_cast<const char8_t*> (utf8.data()), utf8.size()));
}
inline std::string utf8 (const std::filesystem::path& p)
{
    const auto s = p.u8string();
    return std::string (reinterpret_cast<const char*> (s.data()), s.size());
}

// the same with '/' between folders on every system (sample IDs, library.json entries)
inline std::string utf8Generic (const std::filesystem::path& p)
{
    const auto s = p.generic_u8string();
    return std::string (reinterpret_cast<const char*> (s.data()), s.size());
}

// The user's home folder ($HOME; Windows: the profile folder)
std::filesystem::path home();
// Jung's folders: the user's own (Mac ~/Library/Application Support/NY/Jung, Windows %APPDATA%\NY\Jung) and the one
// for all users that the installer fills (Mac /Library/Application Support/NY/Jung, Windows %PROGRAMDATA%\NY\Jung).
std::filesystem::path userDataFolder();
std::filesystem::path sharedDataFolder();
std::filesystem::path musicFolder();
std::filesystem::path desktopFolder();
// $NAME as a folder if it is set and absolute, else `fallback`
inline std::filesystem::path folderFromEnv (const char* name, const std::filesystem::path& fallback)
{
    const auto v = env (name);
    if (v.empty())
        return fallback;
    const auto p = u8path (v);
    return p.is_absolute() ? p : fallback;
}

// Moves a file or folder to the Finder's Trash (it can be put back).
bool moveToTrash (const std::filesystem::path&);

// Whole files as text / bytes; writing goes through a temporary file beside the target, then a rename.
bool readText (const std::filesystem::path&, std::string& out);
bool writeText (const std::filesystem::path&, std::string_view text);
bool readBytes (const std::filesystem::path&, std::vector<std::uint8_t>& out);
bool writeBytes (const std::filesystem::path&, const void* data, size_t size);

// Files in a folder (not below it) whose names match one of the patterns ("*.json", "library-*.json"); sorted by name.
std::vector<std::filesystem::path> filesIn (const std::filesystem::path& folder, const std::vector<std::string>& patterns, bool recursive = false);
bool matchesPattern (std::string_view name, std::string_view pattern);   // '*' and '?' wildcards, case ignored

// A 64-bit random number from the system
std::uint64_t randomBits();
} // namespace jung::platform
