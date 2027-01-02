// Kit prints (1.12.0): one fingerprint of the audio of every preset, in GROOVE (its 12 patterns, mod wheel and pressure moving)
// and in NOTES (every key at three strengths), all 18 output channels. Category "KitPrints": runs only when $JUNG_PRINTS names
// the file to write. Two builds with the same library ($JUNG_PRINTS_LIB, packs included) must write the same file where no
// sound was meant to change. $JUNG_PRINTS_DUMP "<preset>": only that one, its stereo sum written as raw floats beside the file
// (<file>.GROOVE / .NOTES), without the random pitch of each hit, to compare a kit whose voices were arranged anew. $JUNG_PRINTS_PART "i/n" renders every n-th preset, so several runs can share the work.
#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Presets.h"
#include <cstdio>
#include <cstdlib>

using namespace jungtest;

namespace
{
struct KitPrintsSuite final : Suite
{
    KitPrintsSuite() : Suite ("Kit prints", "KitPrints") {}

    static std::string print (const Audio& a)
    {
        uint64_t h = 1469598103934665603ull;
        float top = 0.0f;
        for (int c = 0; c < a.channels(); ++c)
        {
            const auto* b = reinterpret_cast<const unsigned char*> (a.channel (c));
            for (size_t i = 0; i < sizeof (float) * (size_t) a.frames(); ++i)
                h = (h ^ b[i]) * 1099511628211ull;
            top = std::max (top, a.peak (c, 0, a.frames()));
        }
        char text[64];
        std::snprintf (text, sizeof (text), "%016llx peak %.3f", (unsigned long long) h, (double) top);
        return text;
    }

    void run() override
    {
        const auto out = jung::platform::env ("JUNG_PRINTS"), lib = jung::platform::env ("JUNG_PRINTS_LIB");
        if (out.empty() || lib.empty())
        {
            note ("  (skipped: JUNG_PRINTS not set)");
            return;
        }
        int part = 0, parts = 1;
        if (const auto p = jung::platform::env ("JUNG_PRINTS_PART"); ! p.empty())
            std::sscanf (p.c_str(), "%d/%d", &part, &parts);
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);
        section ("Every preset");
        std::string lines;
        const auto& presets = jung::factoryPresets();
        for (size_t i = (size_t) part; i < presets.size(); i += (size_t) parts)
        {
            const std::string name = presets[i].name;
            const auto dump = jung::platform::env ("JUNG_PRINTS_DUMP");
            if (! dump.empty() && dump != name)
                continue;
            for (const bool notes : { false, true })
            {
                Transport head;
                head.bpm = 150.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (true);
                p.engine.applyPreset ((int) i);
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::varFills, 0.0f);
                p.set (jung::id::playMode, notes ? 1.0f : 0.0f);
                p.set (jung::id::swing, p.get (jung::id::swing));
                if (! dump.empty())
                {
                    for (int v = 0; v < jung::numVoices; ++v)
                        for (int m = 0; m < jung::numModSlots; ++m)
                            if (std::lround (p.get (jung::modParamKey (v, m, jung::id::modSource))) == (int) jung::ModSource::random)
                                p.set (jung::modParamKey (v, m, jung::id::modSource), 0.0f);
                    auto list = p.engine.getSounds();
                    for (auto& s : list) s.settings.humanCents = 0.0f;
                    p.engine.setSounds (list);
                }
                auto key = [] (int n) { return n - jung::JungEngine::firstTestNote; };
                std::vector<Hit> hits;
                double end = 0.0;
                if (! notes)
                {
                    hits.push_back ({ 0.0, key (40) });
                    for (int pattern = 0; pattern < 12; ++pattern)
                    {
                        const double t = 1.6 * pattern;
                        hits.push_back ({ t, key (72 + pattern) });
                        hits.push_back ({ t + 1.55, key (72 + pattern), 0.0f });
                        if (pattern % 4 == 2) hits.push_back (modWheelAt (t, 127));
                        if (pattern % 4 == 3) hits.push_back (modWheelAt (t, 0));
                        if (pattern == 5) hits.push_back ({ t + 0.2, 0, 1.0f, 100 });
                        if (pattern == 6) hits.push_back ({ t + 0.2, 0, 1.0f, 0 });
                    }
                    for (int v = 0; v < 8; ++v)
                        for (int k = 0; k < 3; ++k)
                            hits.push_back ({ 19.3 + 0.1 * (v * 3 + k), v, k == 0 ? 0.35f : k == 1 ? 0.7f : 1.0f });
                    end = 22.5;
                }
                else
                {
                    for (int n = 28; n <= 82; ++n)
                        for (int k = 0; k < 4; ++k)
                            hits.push_back ({ 0.07 * ((n - 28) * 4 + k), key (n), k == 0 ? 0.3f : k == 1 ? 0.6f : k == 2 ? 0.8f : 1.0f });
                    end = 0.07 * 55 * 4 + 1.0;
                    hits.push_back (modWheelAt (end - 0.99, 70));
                    hits.push_back ({ end - 0.9, key (42), 0.9f });
                    hits.push_back (modWheelAt (end - 0.6, 0));
                }
                std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.time < b.time; });
                const auto audio = render (p, hits, end, 0);
                lines += name + (notes ? " | NOTES | " : " | GROOVE | ") + print (audio) + "\n";
                if (! dump.empty())
                {
                    std::vector<float> sum ((size_t) audio.frames() * 2, 0.0f);
                    for (int c = 0; c < audio.channels(); ++c)
                        for (int n = 0; n < audio.frames(); ++n)
                            sum[(size_t) n * 2 + (size_t) (c & 1)] += audio.at (c, n);
                    jung::platform::writeBytes (out + (notes ? ".NOTES" : ".GROOVE"), reinterpret_cast<const char*> (sum.data()), sum.size() * sizeof (float));
                }
            }
        }
        check (jung::platform::writeBytes (out, lines.data(), lines.size()), "the prints are written");
    }
};
KitPrintsSuite kitPrintsSuite;
} // namespace
