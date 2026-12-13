// 0.105.0 (renamed presets, Flats Push's open hats, Spector Funk), 0.107.0 (Jungle OG) and 0.108.0 (channels by role,
// the Jungle OG stems) (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/ZoneKinds.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Samples/SampleLibrary.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/VoiceRoles.h"

#include <SampleCore/Audio.h>
#include <SampleCore/Files.h>
#include <SampleCore/Zones.h>

#include <cstdlib>
#include <map>
#include <tuple>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

int outputOf (TestJung& p, int v) { return (int) std::lround (p.getVoice (v, jung::id::output)); }

//==============================================================================
// 0.105.0: four presets renamed (old songs keep pointing at what they meant), open hats in Flats Push, Spector Funk.
struct Release105Suite final : Suite
{
    Release105Suite() : Suite ("0.105.0: renamed presets, Flats Push's open hats, Spector Funk", "R17") {}

    void run() override
    {
        section ("The renames: Pushy -> Flats Push, Pushy II -> Pushy, Produce -> Fretless Fusion, Produce II -> Produce");
        {
            const auto& list = jung::factoryPresets();
            same (std::string (list[0].name), std::string ("Flats Push"), "preset 0 (a new Jung's) is the old Pushy");
            same (std::string (list[0].groove), std::string ("pushy"));
            same (std::string (list[(size_t) jung::presetIndex ("Pushy")].groove), std::string ("pushy2"));
            same (std::string (list[(size_t) jung::presetIndex ("Fretless Fusion")].groove), std::string ("produce"));
            same (std::string (list[(size_t) jung::presetIndex ("Produce")].groove), std::string ("produce2"));
            check (jung::presetIndex ("Pushy II") < 0 && jung::presetIndex ("Produce II") < 0, "the old II names are gone");
            check (jung::savedBefore ("0.104.0", 0, 105, 0) && jung::savedBefore ("", 0, 105, 0) && jung::savedBefore ("0.99.0", 0, 105, 0));
            check (! jung::savedBefore ("0.105.0", 0, 105, 0) && ! jung::savedBefore ("0.106.2", 0, 105, 0) && ! jung::savedBefore ("1.0.0", 0, 105, 0));
        }

        section ("A song saved before 0.105.0 means the old names (its preset and its key tables); a newer song the new ones");
        {
            TestJung a;
            const auto blob = a.saveState();
            const auto current = *jung::xml::fromBinary (blob.data(), blob.size());
            auto song = [&] (const char* savedBy)
            {
                auto t = current;
                t.set (jung::state::savedByAttr, savedBy);
                t.set (jung::state::presetNameAttr, "Pushy");
                auto* keys = t.child (jung::state::presetKeysTag);
                check (keys != nullptr && keys->children.size() >= 4);
                if (keys != nullptr && keys->children.size() >= 4)
                {
                    keys->children[0].set ("preset", "Pushy II");
                    keys->children[1].set ("preset", "Produce");
                    keys->children[2].set ("preset", "Produce II");
                    keys->children[3].set ("preset", "Pushy");
                }
                return t;
            };
            TestJung old;
            old.loadState (jung::xml::toBinary (song ("0.104.0")));
            same (old.engine.currentPreset.load(), jung::presetIndex ("Flats Push"), "an old song's \"Pushy\" is Flats Push");
            same (old.engine.getPresetForKey (0), jung::presetIndex ("Pushy"), "its \"Pushy II\" key: the new Pushy");
            same (old.engine.getPresetForKey (1), jung::presetIndex ("Fretless Fusion"));
            same (old.engine.getPresetForKey (2), jung::presetIndex ("Produce"));
            same (old.engine.getPresetForKey (3), jung::presetIndex ("Flats Push"));
            auto newer = song ("0.105.0");
            if (auto* keys = newer.child (jung::state::presetKeysTag); keys != nullptr && keys->children.size() >= 4)
            {
                keys->children[0].set ("preset", "Pushy");
                keys->children[3].set ("preset", "Fretless Push");
            }
            TestJung now;
            now.loadState (jung::xml::toBinary (newer));
            same (now.engine.currentPreset.load(), jung::presetIndex ("Pushy"), "a 0.105.0 song's \"Pushy\" is the new Pushy");
            same (now.engine.getPresetForKey (0), jung::presetIndex ("Pushy"));
            same (now.engine.getPresetForKey (3), jung::presetIndex ("Flats Push"));
            same (now.engine.getPresetForKey (1), jung::presetIndex ("Produce"), "\"Produce\" in a new song: the new Produce");
        }

        section ("0.106.0: kits and Grooves renamed like their presets; an old song's Groove copy under the old name is no edit");
        {
            same (std::string (jung::findFactoryKit ("pushy")->name), std::string ("Flats Push"));
            same (std::string (jung::findFactoryKit ("pushy2")->name), std::string ("Pushy"));
            same (std::string (jung::findFactoryKit ("produce")->name), std::string ("Fretless Fusion"));
            same (jung::findFactoryGroove ("pushy")->name, std::string ("Flats Push"));
            same (jung::findFactoryGroove ("pushy2")->name, std::string ("Pushy"));
            same (jung::findFactoryGroove ("produce")->name, std::string ("Fretless Fusion"));
            same (jung::findFactoryGroove ("produce2")->name, std::string ("Produce"));
            TestJung a;
            check (a.engine.selectFactoryGroove ("pushy2"));
            const auto blob = a.saveState();
            auto tree = *jung::xml::fromBinary (blob.data(), blob.size());
            auto* g = tree.child (jung::state::grooveTag);
            check (g != nullptr, "the Groove copy");
            if (g != nullptr)
            {
                const auto copy = jung::state::unpackText (g->get (jung::state::jsonGzAttr));
                g->set (jung::state::jsonGzAttr, jung::state::packText (jung::text::replaced (copy, "\"name\": \"Pushy\"", "\"name\": \"Pushy II\"")));
            }
            TestJung b;
            b.loadState (jung::xml::toBinary (tree));
            same (b.engine.getGrooves().getName(), std::string ("Pushy"), "the new name");
            check (! b.engine.grooveEdited.load(), "not edited");
        }

        section ("Flats Push: open hats closed by the pedal in verses 1, 3, 4 and choruses 6, 7, every meter");
        {
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, error);
            check (g != nullptr, error);
            for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
                for (int pi : { 0, 1, 2, 3, 4, 5, 6, 7 })
                {
                    const auto& pat = g->patternSet (set)[(size_t) pi];
                    int open = 0, pedal = 0;
                    for (const auto& st : pat.steps)
                        if (st.voice == 3 && st.layer == 0)
                            (st.slice == 1 ? pedal : open) += 1;
                    const auto what = std::to_string (pat.numerator) + "/4 pattern " + std::to_string (pi + 1) + " " + pat.name;
                    check (open > 0, what + ": an open hat");
                    check (pedal > 0, what + ": a pedal");
                }
        }

        section ("Spector Funk: the Funk group, its kit (Tower's drums + a tambourine), the bass kit Spector, the Groove");
        {
            const int i = jung::presetIndex ("Spector Funk");
            check (i == (int) jung::factoryPresets().size() - 6, "appended (before the five Jungle OG presets, 0.107.0 / 0.108.0)");
            const auto& pr = jung::factoryPresets()[(size_t) i];
            same (std::string (pr.groove), std::string ("spector"));
            same (std::string (pr.kit), std::string ("spector"));
            bool inFunk = false;
            for (const auto& grp : jung::presetGroups())
                if (std::string (grp.name) == "Funk")
                    for (const char* n : grp.presets)
                        inFunk = inFunk || std::string (n) == "Spector Funk";
            check (inFunk, "in the Funk group");
            const auto* kit = jung::findFactoryKit ("spector");
            const auto* tower = jung::findFactoryKit ("tower");
            check (kit != nullptr && tower != nullptr);
            if (kit != nullptr && tower != nullptr)
            {
                for (int v = 0; v < 7; ++v)
                    same (std::string (kit->voices[(size_t) v].sample), std::string (tower->voices[(size_t) v].sample), "Tower's drums");
                same (std::string (kit->voices[7].sample), std::string ("factory:BrandNewBag/Drum Tambourine Sixties"));
            }
            const auto* bk = jung::findFactoryBassKit ("bass-spector");
            check (bk != nullptr && std::string (bk->name) == "Spector" && std::string (jung::factoryBassKitForKit ("spector")) == "bass-spector");
            same (std::string (jung::factoryKitBass ("spector").sample), std::string ("factory:Bass/Bass Spector"));
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("spector")->json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                same (g->bpm, 100.0);
                same ((int) g->otherMeters.size(), 3, "3/4, 5/4, 7/4");
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                {
                    bool ride = false;
                    for (int pi = 4; pi < 8; ++pi)
                        for (const auto& st : g->patternSet (set)[(size_t) pi].steps)
                            ride = ride || (st.voice == 6 && st.layer == 0);
                    check (ride, "a chorus with the ride");
                    for (int pi = 0; pi < 12; ++pi)
                        check (! g->patternSet (set)[(size_t) pi].bass.empty(), "every pattern has a bass line");
                }
            }
        }

        section ("The Spector recording through Jung's import: 23 takes E1..D#4 (long, vibrato, a harmonic), every one in its zone file");
        {
            samplecore::ZoneFile zf;
            std::string error;
            check (samplecore::readZoneFile (std::filesystem::path (JUNG_IMPORTED_DIR) / "Bass Spector Multi (source).json", zf, error), error);
            same (zf.zones.zones(), 23);
            int lo = 127, hi = 0, harmonics = 0;
            for (int z = 0; z < zf.zones.zones(); ++z)
            {
                lo = std::min (lo, zf.zones.roots[(size_t) z]);
                hi = std::max (hi, zf.zones.roots[(size_t) z]);
                harmonics += zf.zones.kinds[(size_t) z] == jung::zonekind::harmonic;
            }
            same (lo, 28);
            same (harmonics, 1);
            note ("  Spector zones " + std::to_string (lo) + ".." + std::to_string (hi));
        }
    }
};

//==============================================================================
// 0.107.0: Jungle OG - the pack's index file, the group, the kits and their fallback, the Grooves' chops.
struct Release107Suite final : Suite
{
    Release107Suite() : Suite ("0.107.0: Jungle OG (pack index, group, kits, Grooves)", "R17") {}

    void run() override
    {
        section ("A pack's library-*.json is read beside library.json");
        {
            const auto dir = tempFolder ("JungPackIndexTest");
            std::vector<float> b (4410, 0.0f);
            b[10] = 0.5f;
            for (const auto* name : { "Pack/Loop.wav", "Plain.wav" })
            {
                std::error_code ec;
                std::filesystem::create_directories ((dir / name).parent_path(), ec);
                std::string error;
                check (samplecore::writeWav (dir / name, { b }, 44100.0, 16, false, error), error);
            }
            jung::platform::writeText (dir / "library.json", R"({ "samples": [ { "file": "Plain.wav", "bpm": 120 } ] })");
            jung::platform::writeText (dir / "library-test.json", R"({ "samples": [ { "file": "Pack/Loop.wav", "bpm": 160, "bars": 1, "slices": [0, 1000, 2000] } ] })");
            const auto all = jung::SampleLibrary::scan (dir, "factory:");
            int found = 0;
            for (const auto& info : all)
            {
                if (info.id == "factory:Pack/Loop")
                {
                    ++found;
                    same (info.bpm, 160.0);
                    check (info.markers == std::vector<int> { 0, 1000, 2000 }, "the pack's markers");
                }
                if (info.id == "factory:Plain")
                {
                    ++found;
                    same (info.bpm, 120.0, "library.json still read");
                }
            }
            same (found, 2);
            std::error_code ec;
            std::filesystem::remove_all (dir, ec);
        }

        section ("The Jungle OG group, its presets, kits, bass kits and Grooves");
        {
            const char* names[] = { "OG Amen", "OG Think", "OG Apache", "OG Hot Pants", "OG Sesame Street" };   // 0.108.0: no Funky Mule
            const char* ids[] = { "og-amen", "og-think", "og-apache", "og-hotpants", "og-sesame" };
            const int bpms[] = { 165, 160, 155, 156, 160 };
            const auto& groups = jung::presetGroups();
            same (std::string (groups.back().name), std::string ("Jungle OG"), "the last group");
            same ((int) groups.back().presets.size(), 5);
            for (int k = 0; k < 5; ++k)
            {
                const int i = jung::presetIndex (names[k]);
                check (i >= 0, names[k]);
                if (i < 0)
                    continue;
                const auto& pr = jung::factoryPresets()[(size_t) i];
                same (std::string (pr.groove), std::string (ids[k]));
                same (std::string (pr.kit), std::string (ids[k]));
                const auto* kit = jung::findFactoryKit (ids[k]);
                check (kit != nullptr);
                if (kit == nullptr)
                    continue;
                check (jung::text::startsWith (kit->voices[7].sample, "factory:JungleOG/Drum Break "), "voice 8 = the pack's break");
                same (std::string (kit->voices[7].fallback), std::string ("factory:Breaks/Drum Break Jungle 6 Kick"), "Jung's own break's kick stem without the pack (0.108.0)");
                bool listed = false;
                for (const auto& bk : jung::factoryBassKits())
                    for (const auto* kid : bk.kits)
                        listed = listed || std::string (kid) == ids[k];
                check (listed, std::string (ids[k]) + ": a bass kit points to it");
                std::string error;
                const auto g = jung::parseGroove (jung::findFactoryGroove (ids[k])->json, error);
                check (g != nullptr, error);
                if (g == nullptr)
                    continue;
                same ((int) std::lround (g->bpm), bpms[k], "the break's tempo");
                same ((int) g->otherMeters.size(), 3, "3/4, 5/4, 7/4");
                // the chop rule (4/4): every break hit on beats 2 and 4 plays a backbeat slice (8th 2 or 6 of a break bar)
                int backbeats = 0, wrong = 0;
                for (int pi = 0; pi < jung::numPatterns; ++pi)
                    for (const auto& st : g->patterns[(size_t) pi].steps)
                        if (pi != 9 && st.voice == 7 && st.layer == 0 && st.slice >= 0)   // (Break - Halftime: its snare is on 3)
                        {
                            const double inBar = std::fmod (st.pos, 4.0);
                            if (std::abs (inBar - 1.0) < 1e-6 || std::abs (inBar - 3.0) < 1e-6)
                            {
                                ++backbeats;
                                wrong += (st.slice % 8 != 2 && st.slice % 8 != 6) ? 1 : 0;
                            }
                        }
                check (backbeats > 50, std::string (ids[k]) + " backbeat chops " + std::to_string (backbeats));
                same (wrong, 0, std::string (ids[k]) + ": a backbeat plays a snare slice");
            }
        }

        section ("Without the pack, an OG preset plays Jung's own break on voice 8");
        {
            TestJung p;   // the test library has no JungleOG folder
            p.engine.selectProgram (jung::presetIndex ("OG Amen"));
            const auto id = p.engine.getSamples().getSampleId (7);
            check (! jung::text::startsWith (id, "factory:JungleOG/"), id);
        }
    }
};

//==============================================================================
// 0.108.0: Multi-Output channels by role; the Jungle OG breaks as kick / snare / cymbal stems.
struct Release108Suite final : Suite
{
    Release108Suite() : Suite ("0.108.0: channels by role, Jungle OG stems", "R18") {}

    void run() override
    {
        using jung::VoiceRole;
        section ("The role of a voice, from its sample's name or (synth) its slot");
        {
            struct C { const char* id; int voice; VoiceRole role; };
            for (const auto& c : { C { "factory:Pushy/Drum Kick Funky", 0, VoiceRole::kick }, C { "factory:Pushy/Drum Snare Ghost Funky", 4, VoiceRole::snare },
                                   C { "factory:Jungle94_Acoustic/Drum Snare Jungle", 5, VoiceRole::snare },
                                   C { "factory:Classic/Drum Hihat Open Pedal Classic", 3, VoiceRole::hats }, C { "factory:Acoustic/Drum Ride Acoustic", 6, VoiceRole::cymbal },
                                   C { "factory:Produce/Drum Tom Floor Fusion", 7, VoiceRole::tom }, C { "factory:Produce/Drum Tom Fusion", 5, VoiceRole::tom },
                                   C { "factory:Breaks/Drum Break Jungle 3", 7, VoiceRole::other }, C { "factory:Breaks/Drum Break Hihat Funky 2", 7, VoiceRole::hats },
                                   C { "factory:JungleOG/Drum Break Amen OG Kick", 7, VoiceRole::kick }, C { "factory:JungleOG/Drum Break Amen OG Snare", 1, VoiceRole::snare },
                                   C { "factory:JungleOG/Drum Break Amen OG Ride", 2, VoiceRole::cymbal }, C { "factory:JungleOG/Drum Break Think OG Hats", 2, VoiceRole::hats },
                                   C { "factory:BrandNewBag/Drum Tambourine Sixties", 7, VoiceRole::other }, C { "factory:MeterMaid/Drum Cowbell Strut", 7, VoiceRole::other } })
                check (jung::voiceRole (c.voice, c.id) == c.role, c.id);
            const VoiceRole slots[] { VoiceRole::kick, VoiceRole::snare, VoiceRole::hats, VoiceRole::hats, VoiceRole::snare, VoiceRole::tom, VoiceRole::cymbal, VoiceRole::other };
            for (int v = 0; v < 8; ++v)
                check (jung::voiceRole (v, std::string()) == slots[v], "synth slot " + std::to_string (v + 1));
            same (jung::roleOutput (VoiceRole::kick, 7), 0);
            same (jung::roleOutput (VoiceRole::snare, 4), 1);
            same (jung::roleOutput (VoiceRole::hats, 3), 2);
            same (jung::roleOutput (VoiceRole::cymbal, 6), 3);
            same (jung::roleOutput (VoiceRole::tom, 7), 5);
            same (jung::roleOutput (VoiceRole::other, 7), 7);
        }

        // the factory library (and the Jungle OG pack when its downloads are on this Mac), as the installer makes them
        const auto lib = tempFolder ("JungRelease108Library");
        std::string log;
        jung::writeFactoryLibrary (lib, log, std::filesystem::path (JUNG_IMPORTED_DIR));
        const auto ogOriginals = std::filesystem::path (JUNG_IMPORTED_DIR).parent_path() / "JungleOG" / "originals";
        const bool havePack = std::filesystem::is_directory (ogOriginals) && jung::writeJungleOGPack (ogOriginals, lib, log) > 0;
        const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);

        section ("Every factory kit in Multi-Output: kicks 1, snares 2, hi-hats 3, cymbals 4, toms 6, the rest its own");
        {
            TestJung p;
            p.setLayout (true);
            for (const auto& k : jung::factoryKits())
            {
                check (p.engine.applyKit (k.id, true));
                std::string line = std::string (k.id) + ":";
                int toms = 0;
                for (int v = 0; v < jung::numVoices; ++v)
                {
                    const bool sample = (int) std::lround (p.getVoice (v, jung::id::mode)) == (int) jung::VoiceMode::sample;
                    const auto id = sample ? p.engine.getSamples().getSampleId (v) : std::string();
                    const auto role = jung::voiceRole (v, id);
                    same (outputOf (p, v), jung::roleOutput (role, v), std::string (k.id) + " voice " + std::to_string (v + 1));
                    line += " " + std::to_string (v + 1) + ">" + std::to_string (outputOf (p, v) + 1);
                    if (role == VoiceRole::tom && sample)
                        ++toms;
                }
                if (toms > 1)   // the owner's rule: more than one tom -> all on 6, the high tom left, the low (floor) tom right
                    for (int v = 0; v < jung::numVoices; ++v)
                    {
                        const auto id = p.engine.getSamples().getSampleId (v);
                        if (jung::voiceRole (v, id) != VoiceRole::tom)
                            continue;
                        const float pan = p.getVoice (v, jung::id::pan);
                        if (jung::text::contains (id, "Tom Floor"))
                            check (pan > 0.05f, std::string (k.id) + ": the floor tom right");
                        else
                            check (pan < -0.05f, std::string (k.id) + ": the high tom left");
                    }
                note ("  " + line);
            }
        }

        section ("Jungle OG kits: voices 8 / 2 / 3 = the break's kick / snare / cymbal stems, with the break voice's settings");
        {
            for (const char* kid : { "og-amen", "og-think", "og-apache", "og-hotpants", "og-sesame" })
            {
                const auto* kit = jung::findFactoryKit (kid);
                check (kit != nullptr, kid);
                if (kit == nullptr)
                    continue;
                check (jung::text::endsWith (kit->voices[7].sample, " OG Kick"));
                check (jung::text::endsWith (kit->voices[1].sample, " OG Snare"));
                check (jung::text::endsWith (kit->voices[2].sample, std::string (kid) == "og-amen" ? " OG Ride" : " OG Hats"));
                same (std::string (kit->voices[1].fallback), std::string ("factory:Breaks/Drum Break Jungle 6 Snare"));
                TestJung p;
                p.setLayout (true);
                check (p.engine.applyKit (kid, true));
                for (const char* suffix : { "level", "pan", "velSens", "choke", "sSlices", "sDecay", "sAttack", "sHold", "tune" })
                    for (int v : { 1, 2 })
                        same (p.getVoice (v, suffix), p.getVoice (7, suffix), std::string (kid) + " " + suffix);
                same (outputOf (p, 7), 0, "the kick stem on 1");
                same (outputOf (p, 1), 1, "the snare stem on 2");
                // the Amen's ride stem goes to Out 4 (a ride); without the Jungle OG pack (never on the GitHub machines) voice 3
                // plays the fallback, Jung's own hats stem, which goes to Out 3 like the other kits' hats
                const bool amenRide = jung::text::endsWith (p.engine.getSamples().getSampleId (2), " OG Ride");
                same (outputOf (p, 2), amenRide ? 3 : 2, "the cymbal stem on 3 (the Amen's ride on 4)");
            }
        }

        section ("Jungle OG Grooves: every break chop plays on voices 2 and 3 too (same step, velocity, slice), every meter");
        {
            for (const char* gid : { "og-amen", "og-think", "og-apache", "og-hotpants", "og-sesame" })
            {
                std::string error;
                const auto g = jung::parseGroove (jung::findFactoryGroove (gid)->json, error);
                check (g != nullptr, error);
                if (g == nullptr)
                    continue;
                int chops = 0;
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                    for (const auto& pat : g->patternSet (set))
                    {
                        std::map<std::tuple<double, int, int>, std::array<int, 3>> seen;   // (pos, layer, slice) -> hits on 8 / 2 / 3
                        for (const auto& st : pat.steps)
                        {
                            const int lane = st.voice == 7 ? 0 : st.voice == 1 ? 1 : st.voice == 2 ? 2 : -1;
                            if (lane >= 0 && st.slice >= 0)
                                ++seen[{ std::round (st.pos * 1000.0) / 1000.0, st.layer, st.slice }][(size_t) lane];
                        }
                        for (const auto& [key, n] : seen)
                        {
                            check (n[0] == 1 && n[1] == 1 && n[2] == 1, std::string (gid) + " " + pat.name);
                            ++chops;
                        }
                    }
                check (chops > 200, std::string (gid) + " chops " + std::to_string (chops));
            }
        }

        section ("The stems add up to their break (the Jungle 6 fallback; the pack's when installed)");
        {
            auto read = [] (const std::filesystem::path& f)
            {
                samplecore::Audio a;
                std::string error;
                if (! samplecore::loadAudio (f, a, error))
                    a = {};
                return a;
            };
            std::vector<std::pair<std::string, std::string>> breaks { { "Breaks/Drum Break Jungle 6", "Hats" } };
            if (havePack)
                for (const auto& br : jung::jungleOGBreaks())
                    breaks.push_back ({ "JungleOG/" + std::string (br.name), br.cymbal });
            for (const auto& [base, cym] : breaks)
            {
                const auto full = read (lib / (base + ".wav"));
                const auto k = read (lib / (base + " Kick.wav")), sn = read (lib / (base + " Snare.wav")),
                           c = read (lib / (base + " " + cym + ".wav"));
                check (full.frames() > 0 && k.frames() == full.frames() && sn.frames() == full.frames() && c.frames() == full.frames(), base);
                if (k.frames() != full.frames() || sn.frames() != full.frames() || c.frames() != full.frames()
                    || k.numChannels() < full.numChannels() || sn.numChannels() < full.numChannels() || c.numChannels() < full.numChannels())
                    continue;
                float worst = 0.0f;
                double eK = 0, eS = 0, eC = 0;
                for (int ch = 0; ch < full.numChannels(); ++ch)
                    for (int i = 0; i < full.frames(); ++i)
                    {
                        const float kv = k.channels[(size_t) ch][(size_t) i], sv = sn.channels[(size_t) ch][(size_t) i],
                                    cv = c.channels[(size_t) ch][(size_t) i];
                        worst = std::max (worst, std::abs (full.channels[(size_t) ch][(size_t) i] - kv - sv - cv));
                        eK += kv * kv;
                        eS += sv * sv;
                        eC += cv * cv;
                    }
                check (worst < 1.0e-5f, base + ": sum error " + shown (worst));
                check (eK > 0 && eS > 0 && eC > 0, base + ": no empty stem");
                note ("  " + base + ": sum error " + jung::text::fixed (worst, 8));
            }
        }

        section ("Stereo: an OG preset's three stems sound as the one break did");
        {
            const char* preset = "OG Amen";
            auto run = [&] (bool asOneBreak)
            {
                Transport head;
                head.bpm = 165.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectProgram (jung::presetIndex (preset));
                p.set (jung::id::varAmount, 0.0f);
                if (asOneBreak)
                {
                    const auto kickId = p.engine.getSamples().getSampleId (7);
                    p.engine.getSamples().setSampleSync (7, jung::text::beforeLast (kickId, ' '));   // the whole break
                    p.engine.getSamples().setSampleSync (1, {});
                    p.engine.getSamples().setSampleSync (2, {});
                }
                const double bar = 4 * 60.0 / 165.0;
                std::vector<Hit> keys;
                for (int k = 0; k < jung::numPatterns; ++k)
                    keys.push_back ({ k * 2 * bar, patternKeyVoice + k });
                return render (p, keys, jung::numPatterns * 2 * bar);
            };
            const auto stems = run (false), one = run (true);
            double diff = 0, sig = 0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < stems.frames(); ++i)
                {
                    const double d = stems.at (ch, i) - one.at (ch, i);
                    diff += d * d;
                    sig += (double) one.at (ch, i) * one.at (ch, i);
                }
            const double db = 10.0 * std::log10 ((diff + 1e-30) / (sig + 1e-30));
            check (sig > 0 && db < -80.0, "stems vs the one break: " + jung::text::fixed (db, 1) + " dB");
            note ("  OG Amen, 12 patterns: stems vs one break " + jung::text::fixed (db, 1) + " dB");
        }

        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
        std::error_code ec;
        std::filesystem::remove_all (lib, ec);
    }
};

Release105Suite release105Suite;
Release107Suite release107Suite;
Release108Suite release108Suite;
} // namespace
