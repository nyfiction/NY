// 0.105.0 (renamed presets, Flats Push's open hats, Specta Funk), 0.107.0 (Jungle OG) and 0.108.0 (channels by role,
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
// 0.105.0: four presets renamed (old songs keep pointing at what they meant), open hats in Flats Push, Specta Funk.
struct Release105Suite final : Suite
{
    Release105Suite() : Suite ("0.105.0: renamed presets, Flats Push's open hats, Specta Funk", "R17") {}

    void run() override
    {
        section ("The renames: Pushy -> Flats Push, Pushy II -> Pushy, Produce -> Fretless Fusion, Produce II -> Produce");
        {
            const auto& list = jung::factoryPresets();
            same (std::string (list[0].name), std::string ("Flats Push"), "preset 0 (a new Jung's) is the old Pushy");
            same (std::string (list[0].groove), std::string ("pushy"));
#if JUNG_LOCAL_PRESETS
            same (std::string (list[(size_t) jung::presetIndex ("Pushy")].groove), std::string ("pushy2"));
#endif
            same (std::string (list[(size_t) jung::presetIndex ("Fretless Fusion")].groove), std::string ("produce"));
#if JUNG_LOCAL_PRESETS
            same (std::string (list[(size_t) jung::presetIndex ("Produce")].groove), std::string ("produce2"));
#endif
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
            same (jung::findFactoryGroove ("produce")->name, std::string ("Fretless Fusion"));
#if JUNG_LOCAL_PRESETS
            same (jung::findFactoryGroove ("pushy2")->name, std::string ("Pushy"));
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
#endif
        }

        section ("1.7.2: Amen renamed Amino; a song saved with the old preset, key table and Groove names opens as before");
        {
            check (jung::presetIndex ("Amino Jungle (Synth Kit)") >= 0);
            same (jung::presetIndex ("Amen Jungle (Synth Kit)"), -1);
            same (jung::presetIndexSavedBy ("Amen Jungle (Synth Kit)", "1.7.1"), jung::presetIndex ("Amino Jungle (Synth Kit)"));
            same (jung::presetIndexSavedBy ("Amen Jungle (Acoustic Kit)", "1.7.1"), jung::presetIndex ("Amino Jungle (Acoustic Kit)"));
            same (jung::findFactoryGroove ("jungle")->name, std::string ("Amino Jungle"));
            check (jung::findFactoryGroove ("jungle")->json.find ("Amen") == std::string::npos, "no old name left in the Groove");
            TestJung a;
            a.engine.applyPreset (jung::presetIndex ("Amino Jungle (Synth Kit)"));
            const auto blob = a.saveState();
            auto tree = *jung::xml::fromBinary (blob.data(), blob.size());
            tree.set (jung::state::savedByAttr, "1.7.1");
            tree.set (jung::state::presetNameAttr, "Amen Jungle (Synth Kit)");
            if (auto* keys = tree.child (jung::state::presetKeysTag); keys != nullptr && ! keys->children.empty())
                keys->children[0].set ("preset", "Amen Jungle (Synth Kit)");
            auto* g = tree.child (jung::state::grooveTag);
            check (g != nullptr, "the Groove copy");
            if (g != nullptr)
            {
                // The copy as 1.7.1 saved it: the old Groove and pattern names.
                auto copy = jung::state::unpackText (g->get (jung::state::jsonGzAttr));
                copy = jung::text::replaced (copy, "\"Amino Jungle\"", "\"Jungle (Amen-style)\"");
                copy = jung::text::replaced (copy, "Amino", "Amen");
                copy = jung::text::replaced (copy, "Amen Chops", "Amino Chops");   // 1.10.3's new pattern never had an old name
                check (copy.find ("Verse 1 - Amen") != std::string::npos);
                g->set (jung::state::jsonGzAttr, jung::state::packText (copy));
            }
            TestJung b;
            b.loadState (jung::xml::toBinary (tree));
            same (b.engine.currentPreset.load(), jung::presetIndex ("Amino Jungle (Synth Kit)"), "the old preset name");
            same (b.engine.getPresetForKey (0), jung::presetIndex ("Amino Jungle (Synth Kit)"), "the old name in the key table");
            same (b.engine.getGrooves().getName(), std::string ("Amino Jungle"), "the new Groove name");
            check (! b.engine.grooveEdited.load(), "not edited");

            // A pattern name the user typed keeps its words: only the factory names are translated.
            if (g != nullptr)
            {
                auto copy = jung::state::unpackText (g->get (jung::state::jsonGzAttr));
                copy = jung::text::replaced (copy, "\"Verse 3 - Amen + Hats\"", "\"My Amen Fill\"");
                g->set (jung::state::jsonGzAttr, jung::state::packText (copy));
            }
            TestJung c;
            c.loadState (jung::xml::toBinary (tree));
            check (c.engine.getGrooves().getJson().find ("\"My Amen Fill\"") != std::string::npos, "the user's own name kept");
            check (c.engine.getGrooves().getJson().find ("\"Verse 1 - Amino\"") != std::string::npos, "the factory names translated");
            check (c.engine.grooveEdited.load(), "a renamed pattern is an edit");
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

        section ("Specta Funk: the Funk group, its kit (Tower's drums + a tambourine), the bass kit Specta, the Groove");
        {
            const int i = jung::presetIndex ("Specta Funk");
            same (i, (int) jung::factoryPresets().size() - 1, "appended");
            const auto& pr = jung::factoryPresets()[(size_t) i];
            same (std::string (pr.groove), std::string ("spector"));
            same (std::string (pr.kit), std::string ("spector"));
            bool inFunk = false;
            for (const auto& grp : jung::presetGroups())
                if (std::string (grp.name) == "Funk")
                    for (const char* n : grp.presets)
                        inFunk = inFunk || std::string (n) == "Specta Funk";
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
            check (bk != nullptr && std::string (bk->name) == "Specta" && std::string (jung::factoryBassKitForKit ("spector")) == "bass-spector");
            same (std::string (jung::factoryKitBass ("spector").sample), std::string ("factory:Bass/Bass Specta"));
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("spector")->json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                same (g->bpm, 100.0);
                same ((int) g->otherMeters.size(), 5, "3/4, 5/4, 7/4, 7/8, 5/8");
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

        section ("The Specta recording through Jung's import: 23 takes E1..D#4 (long, vibrato, a harmonic), every one in its zone file");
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
            note ("  Specta zones " + std::to_string (lo) + ".." + std::to_string (hi));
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
#if JUNG_LOCAL_PRESETS
#include "../../Content/Private/Tests/inc/OGRoleCases.inc"
#endif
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
                    const auto id = sampleInVoice (p, v);
                    const auto role = jung::voiceRole (v, id);
                    same (outputOf (p, v), jung::roleOutput (role, v), std::string (k.id) + " voice " + std::to_string (v + 1));
                    line += " " + std::to_string (v + 1) + ">" + std::to_string (outputOf (p, v) + 1);
                    if (role == VoiceRole::tom && ! id.empty())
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
                {   // 1.12.0: two toms are two sounds of voice 6
                    float high = 0.0f, low = 0.0f;
                    int both = 0;
                    for (const auto& s : p.engine.getSounds())
                        if (s.kind == "tomHigh" || s.kind == "tomLow") { ++both; (s.kind == "tomHigh" ? high : low) = s.settings.pan; same (s.voice, 5, "a tom in voice 6"); }
                    if (both > 1)
                        check (high < -0.05f && low > 0.05f, std::string (k.id) + ": the high tom left, the floor tom right");
                }
                note ("  " + line);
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

        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
        std::error_code ec;
        std::filesystem::remove_all (lib, ec);
    }
};

Release105Suite release105Suite;
Release108Suite release108Suite;
} // namespace
