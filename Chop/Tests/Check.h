// Chop's own small test runner (1.3.0: the tests without JUCE).
//
//   static check::Group writer ("Writing Cut Notes", [] { check::section ("..."); check::that (ok, "why"); ... });
//   check::that (bool, what)          one check
//   check::same (got, wanted, what)   equal (both printed when they aren't)
//   check::near (got, wanted, within, what)
//   check::note (text)                printed (a measurement worth seeing)
//   check::runAll (only)              every group (or the one named), prints and returns the failures

#pragma once
#include <exception>

#include <cmath>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace check
{
struct Entry
{
    std::string name;
    std::function<void()> body;
};

inline std::vector<Entry>& all()
{
    static std::vector<Entry> list;
    return list;
}

struct Group
{
    Group (std::string name, std::function<void()> body) { all().push_back ({ std::move (name), std::move (body) }); }
};

inline int& failures() { static int n = 0; return n; }
inline std::string& current() { static std::string s; return s; }
inline int& checks() { static int n = 0; return n; }

inline void section (const std::string& s)
{
    current() = s;
    std::cout << "  " << s << std::endl;
}

inline void that (bool ok, const std::string& what = {})
{
    ++checks();
    if (ok)
        return;
    ++failures();
    std::cout << "    FAILED: " << current() << (what.empty() ? "" : " - " + what) << std::endl;
}

template <typename T>
std::string shown (const T& v)
{
    std::ostringstream o;
    o.precision (9);
    o << v;
    return o.str();
}

template <typename A, typename B>
void same (const A& got, const B& wanted, const std::string& what = {})
{
    const bool ok = got == wanted;
    that (ok, ok ? std::string() : (what.empty() ? "" : what + ": ") + "got " + shown (got) + ", wanted " + shown (wanted));
}

inline void near (double got, double wanted, double within, const std::string& what = {})
{
    const bool ok = std::abs (got - wanted) <= within;
    that (ok, ok ? std::string() : (what.empty() ? "" : what + ": ") + "got " + shown (got) + ", wanted " + shown (wanted) + " +- " + shown (within));
}

inline void note (const std::string& text) { std::cout << "    " << text << std::endl; }

inline int runAll (const std::string& only = {})
{
    for (const auto& g : all())
        if (only.empty() || g.name == only)
        {
            std::cout << g.name << std::endl;
            current() = g.name;
            try
            {
                g.body();
            }
            catch (const std::exception& e)   // (2.20.0: a group that throws fails, and the rest still run)
            {
                that (false, std::string ("threw: ") + e.what());
            }
        }
    return failures();
}
} // namespace check
