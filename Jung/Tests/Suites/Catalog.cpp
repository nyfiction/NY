// 1.7.0 (the owner): the downloads' catalog, as shipped: only the presets in publicPresetNames(), their kits and Grooves,
// and a factory library with only what those play. Runs only with JUNG_TEST_CATALOG=public (Tools/build.sh runs it after
// the other suites, which test the whole catalog).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Catalog.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/SampleNames.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/Seq/GrooveParser.h"
#include <map>
#include <set>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // C4

struct SampleDirScope
{
    explicit SampleDirScope (const fs::path& folder) : previous (jung::platform::env ("JUNG_SAMPLE_DIR")) { setenv ("JUNG_SAMPLE_DIR", folder.c_str(), 1); }
    ~SampleDirScope() { setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1); }
    std::string previous;
};

struct CatalogSuite final : Suite
{
    CatalogSuite() : Suite ("1.7.0: the downloads' catalog (10 presets, their kits, Grooves and samples)", "Catalog") {}

    void run() override
    {
        if (! jung::catalog::publicOnly())
        {
            note ("  (run with JUNG_TEST_CATALOG=public: Tools/build.sh does)");
            check (true);
            return;
        }

        section ("The ten presets, Big Apple first; a new Jung opens on it");
        {
            std::vector<std::string> names;
            for (const auto& p : jung::factoryPresets())
                names.push_back (p.name);
            std::vector<std::string> expected (jung::publicPresetNames().begin(), jung::publicPresetNames().end());
            check (names == expected, "exactly publicPresetNames, in that order");
            same ((int) names.size(), 10);
            TestJung p;
            same (p.engine.numPrograms(), 10);
            same (p.engine.programName (0), std::string ("Big Apple"));
            same (p.engine.currentProgram(), 0);
            same (p.engine.getGrooves().getId(), std::string ("bigapple"));
            for (const char* gone : { "Flats Push", "Tin Apple", "Tower of Shower", "Specta Funk", "Cool Cat", "Classic Jungle" })
                same (jung::presetIndex (gone), -1, gone);
        }

        section ("Only their kits and Grooves; every preset's kit, bass kit and Groove is there");
        {
            std::set<std::string> kits, grooves;
            for (const auto& k : jung::factoryKits())
                kits.insert (k.id);
            for (const auto& g : jung::factoryGrooves())
                grooves.insert (g.id);
            check (kits == std::set<std::string> { "bigapple", "classic", "classic-halftime", "synth", "techstep", "neuro", "wobble", "riddim", "jungle94" },
                   "the nine kits");
            check (grooves == std::set<std::string> { "bigapple", "twostep", "jungle", "halftime", "rollers", "dubstep", "riddim" }, "the seven Grooves");
            for (const auto& p : jung::factoryPresets())
            {
                check (jung::findFactoryKit (p.kit) != nullptr, std::string ("kit of ") + p.name);
                check (jung::findFactoryGroove (p.groove) != nullptr, std::string ("Groove of ") + p.name);
                check (jung::findFactoryBassKit (p.bassKit) != nullptr, std::string ("bass kit of ") + p.name);
            }
        }

        section ("Menus: every preset in one group (1 to 6), the SWITCHING keys C3..A3");
        {
            std::map<std::string, int> seen;
            for (const auto& g : jung::presetGroups())
            {
                check (! g.presets.empty() && g.presets.size() <= 6, g.name);
                for (const char* n : g.presets)
                    ++seen[n];
            }
            for (const auto& p : jung::factoryPresets())
                same (seen[p.name], 1, p.name);
            const auto& keys = jung::defaultPresetKeyOrder();
            for (int k = 0; k < 12; ++k)
                same (keys[(size_t) k], k < 10 ? k : -1, "key " + std::to_string (k));
        }

        section ("The library: only allowed samples, and every sample a kit or bass kit names (fallbacks too) is in it");
        {
            const auto lib = tempFolder ("JungCatalogLibrary");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
            same ((int) jung::samplesNotAllowed (lib).size(), 0, "nothing else");
            std::set<std::string> folders;
            for (const auto& d : fs::directory_iterator (lib))
                if (d.is_directory())
                    folders.insert (d.path().filename().string());
            check (folders == std::set<std::string> { "Bass", "BigApple", "Breaks", "Classic", "Hats", "Jungle94", "Kicks", "Percussion", "Snares" },
                   "folders: " + jung::text::join (std::vector<std::string> (folders.begin(), folders.end()), ", "));
            auto present = [&lib] (const char* id)
            {
                return id == nullptr || std::string_view (id).substr (0, 8) != "factory:" || fs::is_regular_file (lib / (std::string (id + 8) + ".wav"));
            };
            for (const auto& k : jung::factoryKits())
            {
                for (const auto& v : k.voices)
                {
                    check (present (v.sample), std::string (k.id) + ": " + (v.sample != nullptr ? v.sample : ""));
                    check (present (v.fallback), std::string (k.id) + " fallback: " + (v.fallback != nullptr ? v.fallback : ""));
                }
            }
            for (const auto& bk : jung::factoryBassKits())
            {
                const auto b = jung::factoryBassKitPreset (bk);
                check (present (b.sample), std::string (bk.id) + ": " + (b.sample != nullptr ? b.sample : ""));
                check (present (b.fallback), std::string (bk.id) + " fallback");
            }

            SampleDirScope dir (lib);
            for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            {
                const auto& pr = jung::factoryPresets()[(size_t) i];
                std::string error;
                const auto groove = jung::parseGroove (jung::findFactoryGroove (pr.groove)->json, error);
                Transport head;
                head.bpm = groove->bpm;
                head.numerator = 4;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectProgram (i);
                for (int v = 0; v < jung::numVoices; ++v)
                    if (const auto& vp = jung::findFactoryKit (pr.kit)->voices[(size_t) v]; vp.sample != nullptr)
                    {
                        same (p.engine.getSamples().getSampleId (v), std::string (vp.sample), std::string (pr.name) + ": not the fallback");
                        check (p.engine.getSamples().getStatus (v) == jung::SampleManager::Status::ok, std::string (pr.name) + " voice " + std::to_string (v + 1));
                    }
                const double bar = 4 * 60.0 / head.bpm;
                std::vector<Hit> keys { { 0.0, 40 - jung::JungEngine::firstTestNote } };
                for (int k = 0; k < jung::numPatterns; ++k)
                {
                    keys.push_back ({ k * 3 * bar, patternKeyVoice + k });
                    keys.push_back ({ k * 3 * bar + 2 * bar - 0.15, 0, 1.0f, 127 });
                    keys.push_back ({ k * 3 * bar + 2.9 * bar, 0, 1.0f, 0 });
                }
                const auto out = render (p, keys, jung::numPatterns * 3 * bar + 1.0);
                const float pk = peak (out, 0, 2);
                check (allFinite (out) && pk < 1.0f && pk > 0.05f, std::string (pr.name) + " peak " + jung::text::fixed (pk, 3));
                note ("  " + std::string (pr.name) + ": peak " + jung::text::fixed (pk, 3));
            }
        }

        section ("A song made with a preset that isn't in the downloads opens (its sounds missing, nothing else)");
        {
            TestJung a;
            a.engine.selectProgram (0);
            const auto blob = a.saveState();
            auto song = jung::xml::fromBinary (blob.data(), blob.size());
            check (song.has_value());
            if (song)
            {
                song->set (jung::state::presetNameAttr, "Flats Push");
                song->set ("kit", "pushy");
                if (auto* voices = song->child (jung::state::voicesTag))
                    for (auto& v : voices->children)
                        v.set (jung::state::sampleAttr, "factory:Pushy/Drum Kick Funky");
                if (auto* g = song->child (jung::state::grooveTag))
                {
                    g->set ("id", "pushy");
                    g->set (jung::state::jsonGzAttr, "");
                }
                TestJung b;
                b.loadState (jung::xml::toBinary (*song));
                check (jung::findFactoryGroove (b.engine.getGrooves().getId()) != nullptr, "a Groove of the downloads plays");
                check (b.engine.getSamples().getStatus (0) != jung::SampleManager::Status::ok, "the missing sample shows as missing");
                Audio buffer (b.outputChannels(), 512);
                b.prepare (sr, 512);
                for (int k = 0; k < 40; ++k)
                {
                    Midi midi;
                    if (k == 0) midi.noteOn (1, 72, 0.8f, 0);
                    b.process (buffer, midi);
                }
                check (true, "it plays without a crash");
            }
        }
    }
};

CatalogSuite catalogSuite;
} // namespace
