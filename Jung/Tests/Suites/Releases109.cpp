// 0.109.0 - 0.114.0: the release suites (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/BassVoice.h"
#include "../../Source/Presets.h"
#include "../../Source/SampleNames.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"
#include <SampleCore/Audio.h>
#include <SampleCore/Json.h>

using namespace jungtest;

namespace
{
namespace fs = std::filesystem;

//==============================================================================
// 0.109.0 (the user's five requests): Fretless Push -> Flats Push, Fusion menu order, Classic Jungle's ride -4 dB, brighter
// basses for three Jungle OG presets, Specta's bass EQ.
struct Release109Suite final : Suite
{
    Release109Suite() : Suite ("0.109.0: Flats Push, Fusion order, Classic Jungle ride, OG basses, Specta EQ", "R19") {}

    static float setting (const std::vector<std::pair<const char*, float>>& s, const char* id, float otherwise)
    {
        float v = otherwise;
        for (const auto& [k, x] : s)
            if (std::string_view (k) == id)
                v = x;   // the last one wins, as when applied
        return v;
    }

    void run() override
    {
        section ("Flats Push: preset 0, its kit and Groove; songs before 0.109.0 mean it by \"Fretless Push\" (and before 0.105.0 by \"Pushy\")");
        {
            same (std::string (jung::factoryPresets()[0].name), std::string ("Flats Push"));
            check (jung::presetIndex ("Fretless Push") < 0, "the old name is gone");
            same (std::string (jung::findFactoryKit ("pushy")->name), std::string ("Flats Push"));
            same (jung::findFactoryGroove ("pushy")->name, std::string ("Flats Push"));
            same (jung::presetIndexSavedBy ("Fretless Push", "0.108.0"), 0);
            same (jung::presetIndexSavedBy ("Pushy", "0.104.0"), 0, "the 0.105.0 rename, then this one");
            same (jung::presetIndexSavedBy ("Pushy", "0.108.0"), jung::presetIndex ("Pushy"));
            same (jung::presetIndexSavedBy ("Flats Push", "0.109.0"), 0);
            same (jung::presetIndexSavedBy ("Fretless Push", "0.109.0"), -1, "a newer song never says it");
            TestJung a;
            const auto blob = a.saveState();
            auto song = jung::xml::fromBinary (blob.data(), blob.size());
            check (song.has_value());
            auto* keys = song ? song->child (jung::state::presetKeysTag) : nullptr;
            check (keys != nullptr && keys->children.size() > 2, "the key table");
            if (song && keys != nullptr && keys->children.size() > 2)
            {
                song->set (jung::state::savedByAttr, "0.108.0");
                song->set (jung::state::presetNameAttr, "Pushy");
                keys->children[0].set ("preset", "Pushy");   // (a preset is on one key only)
                keys->children[2].set ("preset", "Fretless Push");
                TestJung old;
                old.loadState (jung::xml::toBinary (*song));
                same (old.engine.getPresetForKey (2), 0, "a 0.108.0 key table's Fretless Push");
                same (old.engine.currentPreset.load(), jung::presetIndex ("Pushy"));
            }
        }

        section ("1.5.4: a song whose preset and Groove this Jung doesn't have keeps the Groove it saved");
        {
            TestJung a;
            a.engine.selectProgram (jung::presetIndex ("Fretless Fusion"));
            const auto blob = a.saveState();
            auto song = jung::xml::fromBinary (blob.data(), blob.size());
            check (song.has_value());
            auto* g = song ? song->child (jung::state::grooveTag) : nullptr;
            auto* keys = song ? song->child (jung::state::presetKeysTag) : nullptr;
            check (g != nullptr && keys != nullptr && ! keys->children.empty());
            if (g != nullptr && keys != nullptr && ! keys->children.empty())
            {
                auto copy = jung::state::unpackText (g->get (jung::state::jsonGzAttr));
                copy = jung::text::replaced (copy, "\"id\": \"produce\"", "\"id\": \"gone-groove\"");
                copy = jung::text::replaced (copy, "\"name\": \"Fretless Fusion\"", "\"name\": \"Gone\"");
                g->set (jung::state::jsonGzAttr, jung::state::packText (copy));
                song->set (jung::state::presetNameAttr, "Gone");
                keys->children[0].set ("preset", "Gone");
                TestJung b;
                b.loadState (jung::xml::toBinary (*song));
                same (b.engine.getGrooves().getId(), std::string ("gone-groove"));
                same (b.engine.getGrooves().getJson(), copy, "the song's own Groove, note for note");
                same (b.engine.currentPreset.load(), -1, "no preset");
                same (b.engine.getPresetForKey (0), -1, "its key loads nothing");
                check (b.engine.getLoadReport().empty(), b.engine.getLoadReport());
                TestJung c;
                c.loadState (b.saveState());
                same (c.engine.getGrooves().getJson(), copy, "and saved again");
            }
        }

        section ("1.5.4: a song saved with the earlier names loads the renamed preset, Groove, bass and keys");
        {
            TestJung a;
            a.engine.selectProgram (jung::presetIndex ("Specta Funk"));
            const auto blob = a.saveState();
            auto song = jung::xml::fromBinary (blob.data(), blob.size());
            check (song.has_value());
            auto* g = song ? song->child (jung::state::grooveTag) : nullptr;
            auto* bass = song ? song->child (jung::state::bassTag) : nullptr;
            auto* keys = song ? song->child (jung::state::presetKeysTag) : nullptr;
            check (g != nullptr && bass != nullptr && keys != nullptr && ! keys->children.empty());
            if (g != nullptr && bass != nullptr && keys != nullptr && ! keys->children.empty())
            {
                const auto now = jung::state::unpackText (g->get (jung::state::jsonGzAttr));
                const auto then = jung::text::replaced (now, "Specta", "Spector");
                check (then != now, "the Groove names it");
                g->set (jung::state::jsonGzAttr, jung::state::packText (then));
                song->set (jung::state::presetNameAttr, "Spector Funk");
                bass->set (jung::state::sampleAttr, "factory:Bass/Bass Spector");
                keys->children[0].set ("preset", "Spector Funk");
                TestJung b;
                b.loadState (jung::xml::toBinary (*song));
                same (b.engine.currentPreset.load(), jung::presetIndex ("Specta Funk"));
                same (b.engine.getPresetForKey (0), jung::presetIndex ("Specta Funk"));
                same (b.engine.getGrooves().getJson(), now, "the Groove with its new name");
                same (jung::currentSampleId (b.engine.getSamples().getSampleId (jung::SampleManager::bassSlot)), std::string ("factory:Bass/Bass Specta"));
                same (b.engine.getBassKitId(), std::string ("bass-spector"));
                check (! b.engine.isBassKitEdited(), "not (edited)");
            }
            for (const auto& [before, now] : { std::pair { "Bass Precision Fingers", "Bass Precious Fingers" }, std::pair { "Bass Jazz AmpSim", "Bass Jazzbang AmpSim" },
                                               std::pair { "Bass Fretless Fodera Bridge", "Bass Fretless Bridge" }, std::pair { "Bass Fretless Fodera", "Bass Fretless Bridge" } })
                same (jung::currentSampleId (std::string ("factory:Bass/") + before), std::string ("factory:Bass/") + now);
        }

        section ("Fusion: Produce, Pushy, Flats Push, Fretless Fusion; the preset keyboard follows");
        {
            const jung::PresetGroup* fusion = nullptr;
            for (const auto& g : jung::presetGroups())
                if (std::string_view (g.name) == "Fusion")
                    fusion = &g;
            check (fusion != nullptr && fusion->presets.size() == (JUNG_LOCAL_PRESETS ? 4 : 2));
            if (fusion != nullptr && fusion->presets.size() == 4)
            {
#if JUNG_LOCAL_PRESETS
                same (std::string (fusion->presets[0]), std::string ("Produce"));
                same (std::string (fusion->presets[1]), std::string ("Pushy"));
                same (std::string (fusion->presets[2]), std::string ("Flats Push"));
                same (std::string (fusion->presets[3]), std::string ("Fretless Fusion"));
#endif
            }
            TestJung p;
            same (p.engine.presetForPresetKeyboardNote (48 + 6), jung::presetIndex (JUNG_LOCAL_PRESETS ? "Produce" : "Flats Push"), "after Funk's six (1.6.0: + Tin Apple)");
        }

        section ("Classic Jungle's ride -4 dB; the kits copied from its kit keep theirs");
        {
            auto rideLevel = [] (const char* kit) { return setting (jung::findFactoryKit (kit)->voices[6].settings, "level", 0.0f); };
            same (std::string (jung::factoryPresets()[(size_t) jung::presetIndex ("Classic Jungle")].kit), std::string ("jungle94-acoustic"));
            same (rideLevel ("jungle94-acoustic"), -21.0f);
            for (const auto& k : jung::factoryKits())   // 1.7.0: Shuffle, and the private pack's kits copied from it
                if (std::string_view (k.id) == "jungle94-acoustic-shuffle" || std::string_view (k.id).substr (0, 3) == "og-")
                    same (rideLevel (k.id), -17.0f, k.id);
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Classic Jungle"));
            near (p.getVoice (6, jung::id::level), -21.0f, 0.05f);
            check (! p.engine.isKitEdited());
        }

#if JUNG_LOCAL_PRESETS
#include "../../Content/Private/Tests/inc/OG109Basses.inc"
#endif
        section ("Specta: a cut of -5 dB at 200 Hz, +10 dB at 750 Hz (0.115.0: on LoMID and HiMID, LOW off)");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Specta Funk"));
            same (p.engine.getBassKitId(), std::string ("bass-spector"));
            near (p.get (jung::id::bass::lowGain), 0.0f, 0.05f);
            near (p.get (jung::id::bass::midGain), -5.0f, 0.05f);
            near (p.get (jung::id::bass::midFreq), 200.0f, 1.0f);
            near (p.get (jung::id::bass::hiMidGain), 10.0f, 0.05f);
            near (p.get (jung::id::bass::hiMidFreq), 750.0f, 2.0f);
        }
    }
};

//==============================================================================
// 0.110.0 / 0.110.1: Tower of Shower and Specta Funk play a shorter, focused kick (the first kick rang at ~86 Hz
// like a tom); 0.110.0's was too tight for the kit, 0.110.1 plays one between the two.
struct Release110Suite final : Suite
{
    Release110Suite() : Suite ("0.110.1: a shorter, focused kick in Tower of Shower and Specta Funk", "R19") {}

    void run() override
    {
        section ("Both kits play Tower/Drum Kick Tight 3 on voice 1 (the old kick its fallback); Brand New Bag keeps its own");
        for (const char* id : { "tower", "spector" })
        {
            const auto* kit = jung::findFactoryKit (id);
            check (kit != nullptr);
            if (kit == nullptr) continue;
            same (std::string (kit->voices[0].sample), std::string ("factory:Tower/Drum Kick Tight 3"), id);
            same (std::string (kit->voices[0].fallback), std::string ("factory:Tower/Drum Kick Tight"), id);
        }
        same (std::string (jung::findFactoryKit ("brandnewbag")->voices[0].sample), std::string ("factory:BrandNewBag/Drum Kick Sixties"));

        section ("The new kick dies away between the old one and 0.110.0's (the factory library's files)");
        {
            const auto dir = tempFolder ("jung110lib");
            std::string log;
            jung::writeFactoryLibrary (dir, log, fs::path (JUNG_IMPORTED_DIR));
            auto read = [&] (const char* name)
            {
                samplecore::Audio a;
                std::string error;
                samplecore::loadAudio (dir / name, a, error);
                return a;
            };
            // the time from the peak to 20 dB below it (5 ms RMS frames)
            auto t20 = [] (const samplecore::Audio& b)
            {
                const int fr = 220, n = b.frames() / fr;
                std::vector<float> e ((size_t) n);
                for (int i = 0; i < n; ++i)
                {
                    double sum = 0;
                    for (int k = 0; k < fr; ++k)
                    {
                        const float x = b.channels[0][(size_t) (i * fr + k)];
                        sum += (double) x * x;
                    }
                    e[(size_t) i] = (float) std::sqrt (sum / fr);
                }
                const auto pk = (int) (std::max_element (e.begin(), e.end()) - e.begin());
                for (int i = pk; i < n; ++i) if (e[(size_t) i] < e[(size_t) pk] * 0.1f) return (i - pk) * 5;
                return n * 5;
            };
            const auto oldKick = read ("Tower/Drum Kick Tight.wav"), tight = read ("Tower/Drum Kick Tight 2.wav"),
                       newKick = read ("Tower/Drum Kick Tight 3.wav");
            check (oldKick.frames() > 0 && tight.frames() > 0 && newKick.frames() > 0);
            if (oldKick.frames() > 0 && tight.frames() > 0 && newKick.frames() > 0)
            {
                const int to = t20 (oldKick), tt = t20 (tight), tn = t20 (newKick);
                note ("  -20 dB after the peak: old " + std::to_string (to) + " ms, 0.110.0 " + std::to_string (tt) + " ms, new " + std::to_string (tn) + " ms");
                check (tn > tt && tn < to, "between the two");
            }
            std::error_code ec;
            fs::remove_all (dir, ec);
        }
    }
};

//==============================================================================
// 0.111.0: preset levels (the user's numbers).
struct Release111Suite final : Suite
{
    Release111Suite() : Suite ("0.111.0: Meter Maid, Specta Funk, Produce and Flats Push levels", "R19") {}
    static float level (const jung::VoicePreset& v) { float x = 0.0f; for (auto& [k, val] : v.settings) if (std::string_view (k) == "level") x = val; return x; }
    static float valueOf (const jung::VoicePreset& v, const char* id) { float x = 0.0f; for (auto& [k, val] : v.settings) if (std::string_view (k) == id) x = val; return x; }
    void run() override
    {
        section ("Hat levels: Meter Maid -3, Specta Funk -3 (Tower unchanged), Produce kit -2, Flats Push -2 (Pushy unchanged)");
        {
            auto hats = [] (const char* id) { const auto* k = jung::findFactoryKit (id); return std::pair { level (k->voices[2]), level (k->voices[3]) }; };
            check (hats ("metermaid") == std::pair { -17.0f, -18.0f });
            check (hats ("spector") == std::pair { -15.0f, -16.5f });
            check (hats ("tower") == std::pair { -15.0f, -16.5f });   // 0.112.0: Specta Funk's
            check (hats ("produce") == std::pair { -18.0f, -19.0f });
            check (hats ("pushy") == std::pair { -17.5f, -19.5f });
            check (hats ("pushy2") == std::pair { -15.5f, -17.5f });
        }
        section ("Basses: Specta -3 dB; Meter Maid's mud cut (bell -6 at 180 Hz, +8 at 1 kHz)");
        {
            same (valueOf (jung::factoryKitBass ("spector"), "bass_level"), -13.1f);
            const auto mm = jung::factoryKitBass ("metermaid");
            same (valueOf (mm, "bass_midGain"), -6.0f);   // 0.115.0: on LoMID (was a LOW bell)
            same (valueOf (mm, "bass_midFreq"), 180.0f);
            same (valueOf (mm, "bass_hiMidGain"), 8.0f);   // 0.114.0: on the HiMID band
            same (valueOf (mm, "bass_hiMidFreq"), 1000.0f);
        }
    }
};

//==============================================================================
// 0.112.0: presets name their bass kit; choosing a drum kit leaves the bass kit as it is.
struct Release112Suite final : Suite
{
    Release112Suite() : Suite ("0.112.0: presets name their bass kit; a drum kit choice keeps the bass", "R19") {}
    void run() override
    {
        section ("Every preset names a factory bass kit: its drum kit's former default (no preset's sound changed)");
        for (const auto& pr : jung::factoryPresets())
        {
            check (pr.bassKit != nullptr && jung::findFactoryBassKit (pr.bassKit) != nullptr, pr.name);
            if (std::string_view (pr.name) != "Tower of Shower")   // 0.113.0: the P-Bass, not its kit's bass
                same (std::string (pr.bassKit != nullptr ? pr.bassKit : ""), std::string (jung::factoryBassKitForKit (pr.kit)), pr.name);
        }
        section ("A preset loads its bass kit; another drum kit afterwards keeps it; Kit's own bass = the chosen kit's");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Specta Funk"));
            same (p.engine.getBassKitId(), std::string ("bass-spector"));
            const auto bassBefore = samplecore::json::toText (p.engine.captureBass());
            check (p.engine.applyKit ("tower"));
            same (p.engine.getKitId(), std::string ("tower"));
            same (p.engine.getBassKitId(), std::string ("bass-spector"), "the bass kit stays");
            same (samplecore::json::toText (p.engine.captureBass()), bassBefore, "the bass's settings stay");
            check (! p.engine.isBassKitEdited());
            same (p.engine.getKitBassKitId(), std::string ("bass-precision-fingers"));   // 1.2.0: was the Electric Funk
            check (p.engine.applyBassKit ({}));   // "Kit's own bass"
            same (p.engine.getBassKitId(), std::string ("bass-precision-fingers"));
            check (p.engine.applyKit ("synth", true));   // withBass (an imported kit bundle)
            same (p.engine.getBassKitId(), std::string ("bass-acid-square"));
        }
        section ("Tower of Shower's hats = Specta Funk's");
        {
            const auto* t = jung::findFactoryKit ("tower");
            const auto* sp = jung::findFactoryKit ("spector");
            for (int v : { 2, 3 })
                check (t->voices[(size_t) v].settings == sp->voices[(size_t) v].settings);
        }
    }
};

//==============================================================================
// 0.113.0: Tower of Shower plays the owner's P-Bass (fingers), EQ'd for its busy 16ths.
struct Release113Suite final : Suite
{
    Release113Suite() : Suite ("0.113.0: Tower of Shower's P-Bass", "R19") {}
    void run() override
    {
        section ("Tower of Shower loads the Precious Fingers bass kit with its own level and EQ, not \"(edited)\" (0.114.0: LOW 0 dB)");
        TestJung p;
        p.engine.selectProgram (jung::presetIndex ("Tower of Shower"));
        same (p.engine.getBassKitId(), std::string ("bass-precision-fingers"));
        check (! p.engine.isBassKitEdited());
        same (p.engine.getKitBassKitId(), std::string ("bass-precision-fingers"), "the tower kit's own bass (1.2.0: the P-Bass)");
        near (p.get (jung::id::bass::level), -14.5f, 0.05f);
        near (p.get (jung::id::bass::lowShape), 0.0f, 0.01f);
        near (p.get (jung::id::bass::lowGain), 0.0f, 0.05f);   // 0.114.0: the user's 0 dB (was -6)
        near (p.get (jung::id::bass::lowFreq), 70.0f, 1.0f);
        near (p.get (jung::id::bass::midGain), 7.0f, 0.05f);
        near (p.get (jung::id::bass::midFreq), 800.0f, 2.0f);
        near (p.get (jung::id::bass::cutoff), 4000.0f, 5.0f);
        p.engine.selectProgram (jung::presetIndex ("Brand New Bag"));
        near (p.get (jung::id::bass::midGain), 3.0f, 0.05f, "Brand New Bag's bass unchanged");
        near (p.get (jung::id::bass::lowGain), 0.0f, 0.05f);
    }
};

//==============================================================================
// 0.114.0: the bass EQ's second mid band (HiMID), the panel's new layout, the factory MIDs on LoMID / HiMID.
struct Release114Suite final : Suite
{
    Release114Suite() : Suite ("0.114.0: bass LoMID / HiMID", "R19") {}

    static Audio play (float note, float loDb, float loHz, float hiDb, float hiHz, int blockSize = 512)
    {
        jung::BassSettings st;
        st.wave = jung::BassWave::sine;
        st.sustain = 1.0f;
        st.levelDb = -12.0f;
        st.midGainDb = loDb;
        st.midFreqHz = loHz;
        st.hiMidGainDb = hiDb;
        st.hiMidFreqHz = hiHz;
        jung::BassVoice v;
        v.prepare ((float) sr);
        v.setSettings (st);
        const int total = (int) (0.6 * sr);
        Audio out (2, total);
        std::mt19937 rng (9);
        for (int pos = 0; pos < total;)
        {
            const int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 700u));
            jung::Timeline tl;
            tl.sample = pos;
            tl.sampleRate = sr;
            if (pos == 0)
                v.noteOn (note, 1.0f, (int) (0.55 * sr), false, tl);
            v.render (out.channel (0) + pos, out.channel (1) + pos, n, tl);
            pos += n;
        }
        return out;
    }
    static double db (const Audio& b)
    {
        const double rms = b.rms (0, (int) (0.2 * sr), (int) (0.3 * sr));
        return rms > 0.0 ? std::max (-100.0, 20.0 * std::log10 (rms)) : -100.0;
    }
    static bool identical (const Audio& a, const Audio& b)
    {
        for (int i = 0; i < a.frames(); ++i)
            if (a.at (0, i) != b.at (0, i) || a.at (1, i) != b.at (1, i))
                return false;
        return true;
    }
    static float setting (const jung::VoicePreset& v, const char* key, float otherwise)
    {
        float r = otherwise;
        for (const auto& [k, x] : v.settings)
            if (std::string_view (k) == key)
                r = x;
        return r;
    }

    void run() override
    {
        section ("HiMID: off = untouched, alone = the LoMID band exactly, +-12 dB at its frequency, the two bands add, any block size");
        {
            const auto ref = play (79.0f, 0.0f, 800.0f, 0.0f, 1500.0f);
            check (identical (ref, play (79.0f, 0.0f, 800.0f, 0.0f, 300.0f)), "0 dB: skipped (bit-identical, whatever FREQ)");
            check (identical (play (79.0f, 0.0f, 800.0f, 7.0f, 784.0f), play (79.0f, 7.0f, 784.0f, 0.0f, 1500.0f)), "the same filter as LoMID");
            const double boost = db (play (79.0f, 0.0f, 800.0f, 12.0f, 784.0f)) - db (ref);
            const double cut = db (play (79.0f, 0.0f, 800.0f, -12.0f, 784.0f)) - db (ref);
            const double both = db (play (79.0f, 4.0f, 784.0f, 5.0f, 784.0f)) - db (ref);
            note ("  HiMID +12 / -12 at 784 Hz: " + jung::text::fixed (boost, 2) + " / " + jung::text::fixed (cut, 2)
                  + " dB; LoMID +4 and HiMID +5 there: " + jung::text::fixed (both, 2) + " dB");
            near (boost, 12.0, 0.6);
            near (cut, -12.0, 0.6);
            near (both, 9.0, 0.6);
            const auto a = play (60.0f, 3.0f, 300.0f, 6.0f, 1200.0f, 512), b1 = play (60.0f, 3.0f, 300.0f, 6.0f, 1200.0f, 1),
                       r = play (60.0f, 3.0f, 300.0f, 6.0f, 1200.0f, 0);
            check (identical (a, b1) && identical (a, r), "512 / 1 / random block sizes: identical");
        }

        section ("Parameters: HiMID's range is LoMID's, defaults 0 dB / 1.5 kHz; LoMID keeps its ID and default");
        {
            const auto& table = jung::params::table();
            const int iLo = jung::params::indexOf (jung::id::bass::midFreq), iHi = jung::params::indexOf (jung::id::bass::hiMidFreq),
                      iHiG = jung::params::indexOf (jung::id::bass::hiMidGain);
            check (iLo >= 0 && iHi >= 0 && iHiG >= 0);
            if (iLo >= 0 && iHi >= 0 && iHiG >= 0)
            {
                const auto& lo = table[(size_t) iLo];
                const auto& hi = table[(size_t) iHi];
                const auto& hiG = table[(size_t) iHiG];
                same (hi.range.start, lo.range.start);
                same (hi.range.end, lo.range.end);
                same (hi.range.skew, lo.range.skew);
                near (hiG.range.start, -12.0f, 0.001f);
                near (hiG.range.end, 12.0f, 0.001f);
                near (hi.fromNormalised (hi.defaultNormalised()), 1500.0f, 2.0f);
                near (lo.fromNormalised (lo.defaultNormalised()), 800.0f, 2.0f);
                near (hiG.fromNormalised (hiG.defaultNormalised()), 0.0f, 0.02f);
            }
        }

        section ("Every factory bass and preset: a mid at 1 kHz or above is on HiMID, below it on LoMID (Meter Maid moved; 0.115.0: Specta's 750 Hz on HiMID)");
        {
            auto checkMids = [this] (const std::vector<std::pair<const char*, float>>& s, const std::string& what)
            {
                jung::VoicePreset v { nullptr, s, nullptr };
                const float lo = setting (v, "bass_midGain", 0.0f), loHz = setting (v, "bass_midFreq", 800.0f);
                const float hi = setting (v, "bass_hiMidGain", 0.0f), hiHz = setting (v, "bass_hiMidFreq", 1500.0f);
                if (lo != 0.0f)
                    check (loHz < 1000.0f, what + ": LoMID at " + jung::text::fixed (loHz, 0));
                if (hi != 0.0f && lo == 0.0f)   // 0.115.0: a LoMID moved up to make room for a LOW bell may sit lower (Specta)
                    check (hiHz >= 1000.0f, what + ": HiMID at " + jung::text::fixed (hiHz, 0));
            };
            for (const auto& b : jung::factoryBassKits())
                checkMids (jung::factoryBassKitPreset (b).settings, b.id);
            for (const auto& pr : jung::factoryPresets())
                checkMids (pr.bassSettings, pr.name);
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Meter Maid"));
            near (p.get (jung::id::bass::midGain), -6.0f, 0.05f);   // 0.115.0: its LOW bell's cut
            near (p.get (jung::id::bass::hiMidGain), 8.0f, 0.05f);
            near (p.get (jung::id::bass::hiMidFreq), 1000.0f, 2.0f);
            check (! p.engine.isBassKitEdited());
            p.engine.selectProgram (jung::presetIndex ("Brand New Bag"));   // another bass: HiMID back to off
            near (p.get (jung::id::bass::hiMidGain), 0.0f, 0.05f);
            near (p.get (jung::id::bass::midGain), 3.0f, 0.05f);
        }

        section ("The bass panel: SOURCE and EQ 200 wide, DETUNE / SUB beside DRIVE, ZONES under the menu's right edge, nothing overlaps");
        {
            TestJung p;
            p.setLayout (false);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            w.selectVoice (jung::numVoices);
            auto& panel = w.getBassPanel();
            auto boxText = [] (const jung::kit::Box& b)
            {
                return jung::text::fixed (b.x, 1) + " " + jung::text::fixed (b.y, 1) + " " + jung::text::fixed (b.w, 1) + "x" + jung::text::fixed (b.h, 1);
            };
            for (int mode : { 0, 1 })
            {
                p.set (jung::id::bass::mode, (float) mode);
                w.refreshNow();
                std::vector<jung::kit::Component*> shown;
                jung::kit::ComboBox* menu = nullptr;
                for (auto* c : panel.getChildren())
                    if (c->isVisible())
                        if (auto* k = dynamic_cast<jung::kit::Component*> (c))
                        {
                            shown.push_back (k);
                            if (auto* cb = dynamic_cast<jung::kit::ComboBox*> (k))
                                menu = cb;
                        }
                const std::string m (mode == 0 ? "synth" : "sample");
                const auto inside = panel.getLocalBox();
                for (size_t i = 0; i < shown.size(); ++i)
                {
                    const auto bi = shown[i]->getBox();
                    check (bi.x >= inside.x && bi.y >= inside.y && bi.getRight() <= inside.getRight() && bi.getBottom() <= inside.getBottom(),
                           m + ": inside the panel (" + boxText (bi) + ")");
                    for (size_t j = i + 1; j < shown.size(); ++j)
                        check (! bi.intersects (shown[j]->getBox()), m + ": " + boxText (bi) + " / " + boxText (shown[j]->getBox()));
                }
                if (mode == 1)
                {
                    check (menu != nullptr);
                    auto& zones = panel.getZonesButton();
                    if (menu != nullptr)
                    {
                        same (zones.getRight(), menu->getRight(), "ZONES' right edge = the menu's");
                        check (zones.getY() > menu->getBottom(), "ZONES below the menu (DRIVE's row)");
                    }
                }
                if (! outputFolder().empty())
                    jung::kit::snapshot (w, outputFolder() / ("jung_gui_bass_" + m + ".png"), 2.0f);
            }
        }
    }
};

Release109Suite release109Suite;
Release110Suite release110Suite;
Release111Suite release111Suite;
Release112Suite release112Suite;
Release113Suite release113Suite;
Release114Suite release114Suite;
} // namespace
