// Jung's own small test kit (1.1.0, the makeasound plan's step 4: the tests leave JUCE).
//
// A test suite is a class derived from Suite, constructed once as a static object (it registers itself):
//
//     struct SwingSuite final : jungtest::Suite
//     {
//         SwingSuite() : Suite ("Swing", "R3") {}
//         void run() override
//         {
//             section ("straight is untouched");
//             check (a == b, "what it means");
//             same (count, 12, "hats per bar");
//             near (level, -6.0, 0.1, "dB");
//             note ("level " + std::to_string (level));
//         }
//     };
//     static SwingSuite swingSuite;
//
// The runner (TestMain.cpp) runs every suite, or only the category in $JUNG_TEST_CATEGORY, prints each failure with its
// suite and section, and exits 1 if any check failed.

#pragma once

#include <cmath>
#include <cstdint>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#if defined (_WIN32)
 #include <cstdlib>
 #include <filesystem>
// POSIX setenv on Windows (1.3.0): the tests set Jung's folders this way; values are UTF-8 text or paths, set in the wide
// environment that Jung reads (jung::platform::env).
inline int setenv (const char* name, const wchar_t* value, int)
{
    std::wstring n;
    for (const char* c = name; *c != 0; ++c) n.push_back ((wchar_t) (unsigned char) *c);
    return _wputenv_s (n.c_str(), value);
}
inline int setenv (const char* name, const char* value, int overwrite)
{
    const std::string v (value);
    const auto w = std::filesystem::path (std::u8string (reinterpret_cast<const char8_t*> (v.data()), v.size())).wstring();
    return setenv (name, w.c_str(), overwrite);
}
#endif

namespace jungtest
{
class Suite
{
public:
    Suite (std::string name, std::string category);
    virtual ~Suite();
    Suite (const Suite&) = delete;
    Suite& operator= (const Suite&) = delete;

    virtual void run() = 0;

    const std::string& name() const { return suiteName; }
    const std::string& category() const { return suiteCategory; }

    static std::vector<Suite*>& all();
    // Runs the suites (category "" = all); returns the number of failed checks.
    static int runAll (const std::string& category);

protected:
    void section (const std::string& title);
    void check (bool ok, const std::string& what = {});
    template <typename A, typename B>
    void same (const A& actual, const B& expected, const std::string& what = {})
    {
        const bool ok = actual == expected;
        check (ok, ok ? what : what + " (got " + shown (actual) + ", expected " + shown (expected) + ")");
    }
    template <typename A, typename B>
    void differ (const A& actual, const B& other, const std::string& what = {})
    {
        const bool ok = ! (actual == other);
        check (ok, ok ? what : what + " (both " + shown (actual) + ")");
    }
    void near (double actual, double expected, double tolerance, const std::string& what = {});
    template <typename A, typename B> void above (const A& a, const B& b, const std::string& what = {}) { check (a > b, what + " (" + shown (a) + " > " + shown (b) + ")"); }
    template <typename A, typename B> void below (const A& a, const B& b, const std::string& what = {}) { check (a < b, what + " (" + shown (a) + " < " + shown (b) + ")"); }
    template <typename A, typename B> void atLeast (const A& a, const B& b, const std::string& what = {}) { check (a >= b, what + " (" + shown (a) + " >= " + shown (b) + ")"); }
    template <typename A, typename B> void atMost (const A& a, const B& b, const std::string& what = {}) { check (a <= b, what + " (" + shown (a) + " <= " + shown (b) + ")"); }
    void note (const std::string& text);

    // A seeded random source, the same sequence every run (reseeded for each suite)
    std::mt19937& random() { return rng; }
    int randomInt (int below) { return below <= 0 ? 0 : std::uniform_int_distribution<int> (0, below - 1) (rng); }
    float randomFloat() { return std::uniform_real_distribution<float> (0.0f, 1.0f) (rng); }
    bool randomBool() { return randomInt (2) == 1; }

    template <typename T>
    static std::string shown (const T& v)
    {
        if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
        else if constexpr (std::is_arithmetic_v<T>) { std::ostringstream s; s.precision (9); s << +v; return s.str(); }
        else if constexpr (std::is_convertible_v<T, std::string>) return "\"" + std::string (v) + "\"";
        else return "?";
    }

private:
    std::string suiteName, suiteCategory, currentSection;
    int failures = 0, checks = 0;
    std::mt19937 rng { 1234 };
};
} // namespace jungtest
