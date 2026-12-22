#include "TestKit.h"
#include <chrono>
#include <cstdio>

namespace jungtest
{
Suite::Suite (std::string n, std::string c) : suiteName (std::move (n)), suiteCategory (std::move (c)) { all().push_back (this); }
Suite::~Suite() = default;

std::vector<Suite*>& Suite::all()
{
    static std::vector<Suite*> list;
    return list;
}

void Suite::section (const std::string& title)
{
    currentSection = title;
    std::printf ("  - %s\n", title.c_str());
    std::fflush (stdout);
}

void Suite::check (bool ok, const std::string& what)
{
    ++checks;
    if (ok)
        return;
    ++failures;
    std::printf ("!!! FAILED: %s / %s: %s\n", suiteName.c_str(), currentSection.c_str(), what.empty() ? "(check)" : what.c_str());
    std::fflush (stdout);
}

void Suite::near (double actual, double expected, double tolerance, const std::string& what)
{
    const bool ok = std::abs (actual - expected) <= tolerance;
    check (ok, ok ? what : what + " (got " + shown (actual) + ", expected " + shown (expected) + " +- " + shown (tolerance) + ")");
}

void Suite::note (const std::string& text)
{
    std::printf ("    %s\n", text.c_str());
    std::fflush (stdout);
}

int Suite::runAll (const std::string& category)
{
    int failed = 0, ran = 0;
    for (auto* s : all())
    {
        if (! category.empty() && s->suiteCategory != category)
            continue;
        ++ran;
        s->failures = 0;
        s->checks = 0;
        s->rng.seed (1234);
        std::printf ("Suite: %s [%s]\n", s->suiteName.c_str(), s->suiteCategory.c_str());
        std::fflush (stdout);
        const auto t0 = std::chrono::steady_clock::now();
        s->run();
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %d checks, %d failed (%.1f s)\n", s->checks, s->failures, secs);
        failed += s->failures;
    }
    std::printf ("\n%d suites, %s\n", ran, failed == 0 ? "ALL TESTS PASSED" : (std::to_string (failed) + " CHECKS FAILED").c_str());
    return failed;
}
} // namespace jungtest
