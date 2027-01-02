// 1.7.1: add-on packs (Source/AddOns.h): a pack beside the library adds its presets, kits and Grooves; without it nothing
// of it is there. Runs only with JUNG_TEST_ADDONS=1 (Tools/build.sh: the downloads' catalog, a test pack, and in the
// owner's builds the Jungle OG pack itself); the "without" and "after removing" cases are the Catalog suite's runs.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/AddOns.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Showoff.h"
#include "../../Source/Seq/GrooveParser.h"

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // C4

// The folder the run reads its packs from: build.sh passes it, and the Catalog run after this one reads it again once
// this suite has removed the packs (a Jung opened after the pack was removed).
fs::path packFolder()
{
    const auto env = jung::platform::env ("JUNG_ADDON_DIR");
    return env.empty() ? fs::path() : jung::platform::u8path (env);
}

// Run 1 (add-ons off, so writing the library reads only Jung's own catalog): the factory library and the packs, in one folder.
struct AddOnsSetupSuite final : Suite
{
    AddOnsSetupSuite() : Suite ("1.7.1: add-on packs: the library and the packs written", "AddOnsSetup") {}

    void run() override
    {
        if (jung::addons::allowed() || packFolder().empty())
        {
            note ("  (run with JUNG_ADDON_DIR and add-ons off: Tools/build.sh does)");
            check (true);
            return;
        }
        const auto folder = packFolder();
        std::error_code ec;
        fs::remove_all (folder, ec);
        fs::create_directories (folder, ec);
        std::string log;
        check (jung::writeFactoryLibrary (folder, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
        // a test pack made of Jung's own sounds: a Groove (Two-Step's patterns), a kit (Classic's drums), a preset
        jung::addons::Pack test;
        test.name = "Test Pack";
        test.group = "Test Pack";
        {
            std::string body;
            check (jung::platform::readText (fs::path (JUNG_SOURCE_DIR) / "Grooves" / "1_twostep.json", body), "the Two-Step Groove");
            body = jung::text::replaced (jung::text::replaced (body, "\"id\": \"twostep\"", "\"id\": \"test-addon\""), "\"name\": \"Two-Step\"", "\"name\": \"Add-on Groove\"");
            test.grooves.push_back ({ "test-addon", "Add-on Groove", body });
        }
        jung::addons::KitDef kit { "test-addon-kit", "Add-on Kit", "bass-reese", "classic", {} };
        for (size_t v = 0; v < 8; ++v)
        {
            const char* types[] { "Kick", "Snare", "Hihat Closed", "Hihat Open Pedal", "Snare Ghost", "Tom", "Ride", "Tom" };
            kit.voices[v] = { std::string ("factory:Classic/Drum ") + types[v] + " Classic", "", { { "level", -10.0f } } };
        }
        test.kits.push_back (kit);
        test.presets.push_back ({ "Add-on Test", "test-addon", "test-addon-kit", "bass-reese", "Added On!", { { "varAmount", 0.0f } }, {}, { { "v2_push", -20.0f } } });
        check (jung::platform::writeText (folder / "addon-test.json", jung::addons::toJson (test)), "the test pack written");
        // the owner's own pack, where its builder and its source breaks are here (never on GitHub's machines)
        const auto originals = fs::path (JUNG_IMPORTED_DIR).parent_path() / "JungleOG" / "originals";
        const bool og = fs::is_directory (originals) && jung::writeJungleOGPack (originals, folder, log) > 0;
        note (og ? "  with the Jungle OG pack" : "  (no Jungle OG pack here: the test pack only)");
    }
};

// Run 2 (add-ons on, the downloads' catalog): a Jung opened with the packs installed. Nothing is written before the catalog
// is read; at the end the packs are removed again (run 3, the Catalog suite on the same folder, is "after removing it").
struct AddOnsSuite final : Suite
{
    AddOnsSuite() : Suite ("1.7.1: add-on packs bring presets, kits and Grooves", "AddOns") {}

    void run() override
    {
        if (! jung::addons::allowed() || packFolder().empty())
        {
            note ("  (run with JUNG_TEST_ADDONS=1 and JUNG_ADDON_DIR: Tools/build.sh does)");
            check (true);
            return;
        }
        const auto folder = packFolder();
        std::error_code ec;
        setenv ("JUNG_SAMPLE_DIR", folder.c_str(), 1);
        const bool og = fs::is_regular_file (folder / "addon-jungle-og.json");
        note (og ? "  with the Jungle OG pack" : "  (no Jungle OG pack here: the test pack only)");

        section ("The pack's presets follow Jung's own, in their own groups; its kits and Grooves are there");
        {
            const int own = (int) jung::publicPresetNames().size();
            const int first = jung::presetIndex ("Add-on Test");
            check (first >= own, "after Jung's own presets");
            same (jung::presetGroups().back().name, std::string ("Test Pack"), "a group of its own (packs in file-name order)");
            check (jung::findFactoryKit ("test-addon-kit") != nullptr, "its kit");
            check (jung::findFactoryGroove ("test-addon") != nullptr, "its Groove");
            same (std::string (jung::factoryBassKitForKit ("test-addon-kit")), std::string ("bass-reese"), "its bass kit");
            same (jung::showoff::presetLine ("Add-on Test"), std::string ("Added On!"));
            same (jung::presetIndex ("Big Apple"), 0, "Jung's own come first");
        }

        section ("Choosing an add-on preset loads its Groove, kit and bass; a song keeps it");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Add-on Test"));
            near (p.get ("v2_push"), -20.0f, 0.01f, "1.8.0: a preset's own VELOCITY");
            near (p.get ("v1_push"), 0.0f, 0.01f, "the other voices at 0");
            check (! p.engine.isKitEdited(), "still its kit, not edited");
            same (p.engine.getGrooves().getId(), std::string ("test-addon"));
            same (p.engine.getSamples().getSampleId (0), std::string ("factory:Classic/Drum Kick Classic"));
            check (p.engine.getSamples().getStatus (0) == jung::SampleManager::Status::ok);
            same (p.engine.getBassKitId(), std::string ("bass-reese"));
            const auto song = p.saveState();
            TestJung q;
            q.loadState (song);
            same (q.engine.currentPreset.load(), jung::presetIndex ("Add-on Test"), "the song reopens on it");
        }

        if (og)
            section ("The Jungle OG pack: five presets in their group, each on its own breaks, clean at full pressure");
        if (og)
        {
            // The pack's own preset and group names, read from the installed pack (they are private).
            const jung::addons::Pack* pack = nullptr;
            for (const auto& k : jung::addons::installed())
                if (k.name != "Test Pack")   // the other pack: the one from addon-jungle-og.json
                    pack = &k;
            check (pack != nullptr && pack->presets.size() == 5, "the pack's five presets");
            std::vector<std::string> nameList;
            if (pack != nullptr)
                for (const auto& d : pack->presets)
                    nameList.push_back (d.name);
            const jung::PresetGroup* group = nullptr;
            for (const auto& g : jung::presetGroups())
                if (pack != nullptr && std::string_view (g.name) == pack->group)
                    group = &g;
            check (group != nullptr && group->presets.size() == 5, "the pack's group");
            for (const auto& nameText : nameList)
            {
                const char* name = nameText.c_str();
                const int i = jung::presetIndex (name);
                check (i >= 0, name);
                if (i < 0)
                    continue;
                const auto& pr = jung::factoryPresets()[(size_t) i];
                std::string error;
                const auto groove = jung::parseGroove (jung::findFactoryGroove (pr.groove)->json, error);
                check (groove != nullptr, error);
                if (groove == nullptr)
                    continue;
                Transport head;
                head.bpm = groove->bpm;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectProgram (i);
                for (int v : { 1, 2, 7 })   // the break's stems
                {
                    const std::string stem = jung::findFactoryKit (jung::factoryPresets()[(size_t) i].kit)->voices[(size_t) v].sample;
                    check (jung::text::startsWith (stem, "factory:JungleOG/") && partPlays (p, v, stem), std::string (name) + " part " + std::to_string (v + 1));
                }
                for (int v : { 0, 3, 4, 5, 6 })   // the kit's own drums: the downloads play the '94 drums Jung synthesized
                {
                    const auto& drum = jung::findFactoryKit (jung::factoryPresets()[(size_t) i].kit)->voices[(size_t) v];
                    check (partPlays (p, v, drum.sample) || partPlays (p, v, drum.fallback), std::string (name) + " drum " + std::to_string (v + 1));
                }
                const double bar = 4 * 60.0 / head.bpm;
                std::vector<Hit> keys { { 0.0, 40 - jung::JungEngine::firstTestNote } };
                for (int k = 0; k < jung::numPatterns; ++k)
                {
                    keys.push_back ({ k * 2 * bar, patternKeyVoice + k });
                    keys.push_back ({ k * 2 * bar + bar - 0.15, 0, 1.0f, 127 });
                    keys.push_back ({ k * 2 * bar + 1.9 * bar, 0, 1.0f, 0 });
                }
                const auto out = render (p, keys, jung::numPatterns * 2 * bar + 1.0);
                const float pk = peak (out, 0, 2);
                check (allFinite (out) && pk < 1.0f && pk > 0.05f, std::string (name) + " peak " + jung::text::fixed (pk, 3));
                note ("  " + std::string (name) + ": peak " + jung::text::fixed (pk, 3));
            }
        }

        // Removing the pack: its files go (the Catalog run that follows opens a Jung on this folder again)
        for (const auto& f : jung::platform::filesIn (folder, { "addon-*.json", "library-*.json" }))
            fs::remove (f, ec);
        fs::remove_all (folder / "JungleOG", ec);
        check (jung::platform::filesIn (folder, { "addon-*.json" }).empty(), "the packs removed");
    }
};

AddOnsSetupSuite addOnsSetupSuite;
AddOnsSuite addOnsSuite;
} // namespace
