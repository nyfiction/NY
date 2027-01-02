// 1.12.0 (the owner: "issues with changing ride volume while playing patterns"): a voice's LEVEL moves its drum and nothing else,
// also while it rings; a little harder is a little louder, without a jump; a soft ride stroke doesn't make the wash drop.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Presets.h"
#include "../../Source/Content/FactoryLibrary.h"
#include <filesystem>

using namespace jungtest;

namespace
{
struct LevelsSuite final : Suite
{
    LevelsSuite() : Suite ("Levels of the drums", "R38") {}

    static double db (const Audio& a, double from, double to, int bus = -1)
    {
        double e = 0;
        for (int c = bus < 0 ? 0 : 2 * bus; c < (bus < 0 ? 16 : 2 * bus + 2); ++c)
            e += energy (a, c, from, to);
        return 10.0 * std::log10 (e + 1e-20);
    }

    static void make (TestJung& p, int preset)
    {
        p.setLayout (true);
        p.engine.applyPreset (preset);
        auto list = p.engine.getSounds();
        for (auto& s : list)
            s.settings.humanCents = 0.0f;
        p.engine.setSounds (list);
        for (int v = 0; v < jung::numVoices; ++v)
            for (int m = 0; m < jung::numModSlots; ++m)
                if (std::lround (p.get (jung::modParamKey (v, m, jung::id::modSource))) == (int) jung::ModSource::random)
                    p.set (jung::modParamKey (v, m, jung::id::modSource), 0.0f);
    }

    void run() override
    {
        const auto lib = tempFolder ("JungLevels");   // the factory samples
        std::string log;
        jung::writeFactoryLibrary (lib, log, std::filesystem::path (JUNG_IMPORTED_DIR));
        const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);

        section ("LEVEL moves its own drum by what it says, also while it rings; SOUNDS' level too");
        for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
        {
            const std::string name = jung::factoryPresets()[(size_t) i].name;
            for (int part : { 0, 1, 2, 3, 5, 6 })
            {
                auto play = [&] (int how)
                {
                    TestJung p;
                    make (p, i);
                    auto list = p.engine.getSounds();
                    int home = part, sound = -1;
                    for (size_t n = 0; n < list.size() && sound < 0; ++n)
                        if (list[n].part == part && list[n].from == 0)
                            home = list[n].voice, sound = (int) n;
                    render (p, { { 0.0, part, 0.8f } }, 0.06);
                    for (int v = 0; v < jung::numVoices; ++v)
                        if ((how == 1 && v == home) || (how == 3 && v != home))
                            p.set (jung::voiceParamKey (v, "level"), p.get (jung::voiceParamKey (v, "level")) - 6.0f);
                    if (how == 2)
                    {
                        if (sound >= 0) list[(size_t) sound].settings.levelDb -= 6.0f;
                        else p.set (jung::voiceParamKey (home, "level"), p.get (jung::voiceParamKey (home, "level")) - 6.0f);
                        p.engine.setSounds (list);
                    }
                    const auto ringing = render (p, {}, 0.05, 512, false), next = render (p, { { 0.0, part, 0.8f } }, 0.1, 512, false);
                    return std::pair<double, double> { db (ringing, 0.02, 0.05), db (next, 0.0, 0.1) };
                };
                const auto as = play (0), knob = play (1), own = play (2), others = play (3);
                const bool rings = as.first > -60.0;
                check (std::abs (knob.second - as.second + 6.0) < 0.2 && (! rings || std::abs (knob.first - as.first + 6.0) < 0.2), name + ", part " + std::to_string (part + 1) + ": LEVEL");
                check (std::abs (own.second - as.second + 6.0) < 0.2 && (! rings || std::abs (own.first - as.first + 6.0) < 0.2), name + ", part " + std::to_string (part + 1) + ": its sound's level");
                check (std::abs (others.second - as.second) < 0.01, name + ", part " + std::to_string (part + 1) + ": another voice's LEVEL moved it");
            }
        }

        section ("A little harder is a little louder: no jump (hi-hats, toms, rides)");
        for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            for (int part : { 2, 3, 5, 6 })
            {
                double before = 0, worst = 0;
                for (int k = 0; k < 7; ++k)
                {
                    TestJung p;
                    make (p, i);
                    const double now = db (render (p, { { 0.0, part, 0.7f + 0.05f * (float) k } }, 0.12), 0.0, 0.1);
                    if (k > 0) worst = std::max (worst, std::abs (now - before));
                    before = now;
                }
                check (worst < 1.6, std::string (jung::factoryPresets()[(size_t) i].name) + ", part " + std::to_string (part + 1) + ": a step of " + jung::text::fixed (worst, 1) + " dB");
            }

        section ("A soft stroke doesn't pull down a loud ride's wash; one as hard takes over");
        check (jung::drums::fadeMs (jung::drums::ride, 0.8f, 0.8f) == 200.0f && jung::drums::fadeMs (jung::drums::ride, 0.6f, 1.0f) == 200.0f
                   && jung::drums::fadeMs (jung::drums::ride, 0.8f, 0.35f) > 900.0f && jung::drums::fadeMs (jung::drums::snare, 1.0f, 0.3f) == 50.0f, "how long a drum takes to go");
        for (const char* name : { "Classic Jungle", "Shuffle Jungle", "Amino Jungle (Acoustic Kit)" })
        {
            const int i = jung::presetIndex (name);
            if (i < 0)
                continue;   // not in the downloads
            TestJung p;
            make (p, i);
            const auto a = render (p, { { 0.0, 6, 0.8f }, { 0.18, 6, 0.8f }, { 0.36, 6, 0.35f }, { 0.54, 6, 0.8f } }, 0.8);
            const double was = db (a, 0.31, 0.355), is = db (a, 0.49, 0.535);
            note (std::string (name) + ": the wash falls " + jung::text::fixed (was - is, 1) + " dB under a soft stroke");
            check (was - is < 4.0, name);
        }
        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
    }
};
LevelsSuite levelsSuite;
} // namespace
