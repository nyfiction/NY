// 1.10.3 (the owner): at least three of every preset's four breaks play through, without long silences, in every meter.

#include "../Support/BreakHoles.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include <cstdlib>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
struct SampleDirScope
{
    explicit SampleDirScope (const fs::path& folder) : previous (jung::platform::env ("JUNG_SAMPLE_DIR"))
    {
        setenv ("JUNG_SAMPLE_DIR", folder.c_str(), 1);
    }
    ~SampleDirScope() { setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1); }
    std::string previous;
};

struct BreakHolesSuite final : Suite
{
    BreakHolesSuite() : Suite ("Breaks without long silences", "R32") {}

    void run() override
    {
        section ("The break that stops is on B; from A# down to G# emptiest to busiest, the same in every meter");
        for (const auto& f : jung::factoryGrooves())
        {
            std::string error;
            const auto g = jung::parseGroove (f.json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                const auto wrong = wrongBreakOrder (*g);
                check (wrong.empty(), f.id + wrong);
            }
        }

        const auto lib = tempFolder ("JungBreakHoles");
        std::string log;
        jung::writeFactoryLibrary (lib, log, std::filesystem::path (JUNG_IMPORTED_DIR));
        SampleDirScope dir (lib);
        section ("Three of four breaks: no hole over 3/4 of a beat, drums alone and with the bass");
        for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            for (const auto& [num, den] : { std::pair { 4, 4 }, { 3, 4 }, { 5, 4 }, { 7, 4 }, { 7, 8 }, { 5, 8 } })
            {
                const auto wrong = tooManyHoles (i, num, den);
                check (wrong.empty(), std::string (jung::factoryPresets()[(size_t) i].name) + " " + wrong);
            }
    }
};

BreakHolesSuite breakHolesSuite;
} // namespace
