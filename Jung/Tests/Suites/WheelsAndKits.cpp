// After the first Logic test: the pitch and mod wheels, kits, gate while stopped, pressure styles, the Classic default
// kit (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/PitchDetect.h"
#include "../../Source/KitStore.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Window/JungWindow.h"
#include <SampleCore/Json.h>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

using Log = std::vector<jung::JungEngine::TriggerRecord>;

struct WheelSuite final : Suite
{
    WheelSuite() : Suite ("Pitch and mod wheels", "R5") {}

    // Two-Step Verse 1 at 120 bpm for 4 bars (as written: no variations); the pattern hits played.
    static Log groove (std::vector<Hit> events, int mode = 1, int blockSize = 512)
    {
        Transport head;
        head.bpm = 120.0;
        TestJung p;
        p.transport = &head;
        p.setLayout (false);
        p.set (jung::id::varAmount, 0.0f);
        p.set (jung::id::modWheelMode, (float) mode);
        p.engine.selectFactoryGroove ("twostep");
        Log log;
        p.engine.testTriggerLog = &log;
        events.push_back ({ 0.0, patternKeyVoice });
        render (p, events, 8.0, blockSize);
        p.engine.testTriggerLog = nullptr;
        return log;
    }
    static bool sameHits (const Log& a, const Log& b)
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].sample != b[i].sample || a[i].voice != b[i].voice || std::abs (a[i].velocity - b[i].velocity) > 1.0e-6f)
                return false;
        return true;
    }

    void run() override
    {
        section ("Pitch wheel: full up = +12 semitones by default, any range, live on a sounding hit; centred = unchanged");
        {
            TestJung a;
            setupSampleVoice (a, "factory:Test/Sine_48k");
            const auto ref = render (a, { { 0.0, 0 } }, 0.6);
            auto out = render (a, { pitchWheelAt (0.0, 16383), { 0.0, 0 } }, 0.6);
            near (crossingRate (out, 0.02, 0.2), 1760.0, 25.0);
            out = render (a, { pitchWheelAt (0.0, 8192), { 0.0, 0 } }, 0.6);
            float diff = 0.0f;
            for (int i = 0; i < ref.frames(); ++i)
                diff = std::max (diff, std::abs (ref.at (0, i) - out.at (0, i)));
            same (diff, 0.0f, "centred wheel = no bend");

            out = render (a, { pitchWheelAt (0.0, 0), { 0.0, 0 } }, 0.8);
            near (crossingRate (out, 0.05, 0.5), 440.0, 10.0);   // an octave down

            a.set (jung::id::pitchBendRange, 2.0f);   // "2 st"
            out = render (a, { pitchWheelAt (0.0, 16383), { 0.0, 0 } }, 0.6);
            near (crossingRate (out, 0.05, 0.4), 880.0 * std::pow (2.0, 2.0 / 12.0), 15.0);
            a.set (jung::id::pitchBendRange, 0.0f);   // "Off"
            out = render (a, { pitchWheelAt (0.0, 16383), { 0.0, 0 } }, 0.6);
            near (crossingRate (out, 0.05, 0.4), 880.0, 10.0);

            a.set (jung::id::pitchBendRange, 6.0f);   // live: the hit is already sounding
            out = render (a, { { 0.0, 0 }, pitchWheelAt (0.2, 16383) }, 0.6);
            const double before = crossingRate (out, 0.05, 0.19), after = crossingRate (out, 0.21, 0.3);
            note ("  live bend: " + jung::text::fixed (before, 0) + " -> " + jung::text::fixed (after, 0) + " crossings/s");
            near (before, 880.0, 15.0);
            near (after, 1760.0, 40.0);
        }

        section ("Mod wheel (0.46.0): Up only; at or below 1 % as written; an old song's Both ways plays as Up");
        {
            const auto asWritten = groove ({});
            check (sameHits (groove ({ modWheelAt (0.0, 0) }), asWritten), "bottom");
            check (sameHits (groove ({ modWheelAt (0.0, 1) }), asWritten), "1 / 127 = 0.8 %: still as written");
            const auto busy = groove ({ modWheelAt (0.0, 127) });
            const auto half = groove ({ modWheelAt (0.0, 40) });
            note ("  hits in 4 bars: wheel 0 -> " + std::to_string ((int) asWritten.size()) + ", 40 -> " + std::to_string ((int) half.size())
                  + ", 127 -> " + std::to_string ((int) busy.size()));
            check (half.size() > asWritten.size() && half.size() < busy.size());
            check (busy.size() > asWritten.size() + 8);
            check (sameHits (groove ({ modWheelAt (0.0, 0) }, 2), asWritten), "Both ways (2): the bottom no longer thins");
            check (sameHits (groove ({ modWheelAt (0.0, 64) }, 2), groove ({ modWheelAt (0.0, 64) }, 1)), "Both ways = Up");
        }

        section ("Mod wheel modes: Off ignores it; Up = busier treats the bottom as 'as written'");
        {
            const auto asWritten = groove ({});
            check (sameHits (groove ({ modWheelAt (0.0, 0) }, 0), asWritten));
            check (sameHits (groove ({ modWheelAt (0.0, 127) }, 0), asWritten));
            check (sameHits (groove ({ modWheelAt (0.0, 0) }, 1), asWritten));
            check (groove ({ modWheelAt (0.0, 127) }, 1).size() > asWritten.size() + 8);
        }

        section ("Mod wheel moves land on their sample, identically at any block size");
        {
            const std::vector<Hit> moves { modWheelAt (1.0, 0), modWheelAt (3.0, 127), modWheelAt (5.3, 40), modWheelAt (6.7, 90) };
            const auto a = groove (moves, 1, 512);
            check (sameHits (groove (moves, 1, 0), a), "random block sizes");
            check (sameHits (groove (moves, 1, 1), a), "1-sample blocks");
            check (! sameHits (a, groove ({})));
        }

        section ("The top of the mod wheel plays the pattern's rolls (x2 from 0.8, x4 from 0.95) and double-time, from the next beat");
        {
            // Two-Step pattern 11 (rolls: snares) or 12 (double-time; the places since 1.10.3), mode Up = busier; snare hits
            // (voice 2) per bar off the 16th grid, and all hits, in bars 2-4.
            auto play = [&] (int pattern, std::vector<Hit> events, int blockSize = 512)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.engine.selectFactoryGroove ("twostep");
                Log log;
                p.engine.testTriggerLog = &log;
                events.push_back ({ 0.0, patternKeyVoice + pattern - 1 });
                render (p, events, 8.0, blockSize);
                p.engine.testTriggerLog = nullptr;
                return log;
            };
            auto offGrid = [] (const Log& log, double fromBeat, double toBeat)
            {
                int n = 0;
                for (const auto& r : log)
                {
                    const double beat = (double) r.sample / 24000.0;
                    if (r.voice == 1 && beat >= fromBeat && beat < toBeat && std::abs (beat * 4.0 - std::round (beat * 4.0)) > 1.0e-3)
                        ++n;
                }
                return n;
            };
            auto inRange = [] (const Log& log, double fromBeat, double toBeat)
            {
                return (int) std::count_if (log.begin(), log.end(), [&] (const auto& r)
                                            { return r.sample >= fromBeat * 24000.0 && r.sample < toBeat * 24000.0; });
            };
            const auto below = play (11, { modWheelAt (0.0, 95) }), x2 = play (11, { modWheelAt (0.0, 105) }),
                       x4 = play (11, { modWheelAt (0.0, 127) });
            note ("  off-grid snares in bars 2-4: wheel 95 -> " + std::to_string (offGrid (below, 4, 16)) + ", 105 -> "
                  + std::to_string (offGrid (x2, 4, 16)) + ", 127 -> " + std::to_string (offGrid (x4, 4, 16)));
            same (offGrid (below, 4, 16), 0, "below 0.8: layers only, no rolls");
            check (offGrid (x2, 4, 16) > 0);
            check (offGrid (x4, 4, 16) > offGrid (x2, 4, 16), "x4 rolls more than x2");

            const auto late = play (11, { modWheelAt (1.3, 127) });
            same (offGrid (late, 0, 2), 0, "a move mid-beat waits for the next beat");
            check (offGrid (late, 2, 4) > 0);

            const auto plain = play (12, { modWheelAt (0.0, 95) }), doubled = play (12, { modWheelAt (0.0, 105) });
            check (inRange (doubled, 4, 16) > inRange (plain, 4, 16) + 8, "double-time: about twice the hits");

            const auto withPressure = play (11, { modWheelAt (0.0, 127), Hit { 0.0, 0, 1.0f, 127 } });
            int notTriplet = 0;   // polyrhythm (aftertouch) wins: snares on the big-triplet grid, no rolls
            for (const auto& r : withPressure)
            {
                const double beat = (double) r.sample / 24000.0;
                if (r.voice == 1 && beat >= 4.0 && std::abs (beat * 1.5 - std::round (beat * 1.5)) > 1.0e-3)
                    ++notTriplet;
            }
            same (notTriplet, 0);

            const std::vector<Hit> moves { modWheelAt (0.7, 127), modWheelAt (3.1, 104), modWheelAt (5.5, 20) };
            check (sameHits (play (8, moves, 0), play (8, moves, 512)), "identical at any block size");
        }

        section ("Chorus downbeat (0.51.0): a ride accent on beat 1 of the first chorus cycle after a break, and of every cycle above 20 % wheel (0.53.0)");
        {
            // Two-Step at 120 bpm (bar = 2 s): Chorus 1 (pattern 5, 4 bars since 0.52.0, ride only in its + layer),
            // Chorus 3 (pattern 7, 4 bars, ride on 8ths), Break 1 (pattern 9). A cycle = 4 bars = 8 s.
            auto play = [&] (std::vector<Hit> events, int blockSize = 512)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.engine.selectFactoryGroove ("twostep");
                Log log;
                p.engine.testTriggerLog = &log;
                render (p, events, 18.0, blockSize);
                p.engine.testTriggerLog = nullptr;
                return log;
            };
            auto accentedRides = [] (const Log& log)
            {
                std::vector<double> at;
                for (const auto& r : log)
                    if (r.voice == 6 && r.velocity >= 0.95f)
                        at.push_back ((double) r.sample / sr);
                return at;
            };
            auto ridesAt = [] (const Log& log, double seconds)
            {
                return (int) std::count_if (log.begin(), log.end(), [&] (const auto& r)
                                            { return r.voice == 6 && std::abs ((double) r.sample / sr - seconds) < 0.001; });
            };
            auto str = [] (const std::vector<double>& v)
            {
                std::string s;
                for (double x : v)
                    s += jung::text::fixed (x, 3) + " ";
                return s;
            };

            const std::vector<Hit> afterBreak { { 0.0, patternKeyVoice + 8 }, { 7.9, patternKeyVoice + 8, 0.0f }, { 7.9, patternKeyVoice + 4 } };
            const auto a = play (afterBreak);
            note ("  after a break: accented rides at " + str (accentedRides (a)));
            check (accentedRides (a) == std::vector<double> { 8.0 }, "only the first chorus cycle start after the break");
            const auto midCycle = play ({ { 0.0, patternKeyVoice + 8 }, { 3.9, patternKeyVoice + 8, 0.0f }, { 3.9, patternKeyVoice + 4 } });
            check (accentedRides (midCycle) == std::vector<double> { 4.0 }, "1.10.0: the cycle starts with the chorus, wherever in the song");
            const auto late = play ({ { 0.0, patternKeyVoice + 8 }, { 4.3, patternKeyVoice + 8, 0.0f }, { 4.3, patternKeyVoice + 4 } });
            check (accentedRides (late) == std::vector<double> { 12.0 }, "joined after its beat 1: the next cycle start");
            check (sameHits (play (afterBreak, 0), a) && sameHits (play (afterBreak, 1), a), "identical at any block size");

            const auto fromNothing = play ({ { 0.0, patternKeyVoice + 4 } });
            check (accentedRides (fromNothing).empty(), "a chorus that doesn't follow a break: no accent");
            const auto verseToChorus = play ({ { 0.0, patternKeyVoice }, { 3.9, patternKeyVoice, 0.0f }, { 3.9, patternKeyVoice + 4 } });
            check (accentedRides (verseToChorus).empty(), "verse -> chorus: no accent");

            const auto wheel = play ({ modWheelAt (0.0, 80), { 0.0, patternKeyVoice + 4 } });
            note ("  wheel 63 %: accented rides at " + str (accentedRides (wheel)));
            check (accentedRides (wheel) == std::vector<double> { 0.0, 8.0, 16.0 }, "every cycle start");
            for (double t : { 0.0, 8.0, 16.0 })
                same (ridesAt (wheel, t), 1, "one ride, not two (its + layer ride is the one accented)");
            check (accentedRides (play ({ modWheelAt (0.0, 30), { 0.0, patternKeyVoice + 4 } })) == std::vector<double> { 0.0, 8.0, 16.0 }, "24 %: every cycle start");
            check (accentedRides (play ({ modWheelAt (0.0, 22), { 0.0, patternKeyVoice + 4 } })).empty(), "17 %: none");

            const auto longChorus = play ({ modWheelAt (0.0, 80), { 0.0, patternKeyVoice + 6 } });
            note ("  4-bar chorus, wheel 63 %: accented rides at " + str (accentedRides (longChorus)));
            check (accentedRides (longChorus) == std::vector<double> { 0.0, 8.0, 16.0 }, "a 4-bar chorus: every 4 bars, the written ride raised");
            same (ridesAt (longChorus, 8.0), 1);

            const auto verseWheel = play ({ modWheelAt (0.0, 127), { 0.0, patternKeyVoice } });
            check (accentedRides (verseWheel).empty(), "verses: no accent");
        }
    }
};

struct KitSuite final : Suite
{
    KitSuite() : Suite ("Kits", "R4") {}

    static std::string voicesOf (TestJung& p) { return samplecore::json::toText (p.engine.captureKit()); }

    static std::string globalsOf (TestJung& p)
    {
        std::vector<std::string> out;
        const auto& table = jung::params::table();
        for (size_t i = 0; i < table.size(); ++i)
        {
            const auto& pid = table[i].id;
            if (! jung::text::startsWith (pid, "v")
                && (! jung::text::startsWith (pid, "bass_") || pid == jung::id::bass::keys))   // the bass is part of the kit (0.29.0)
                out.push_back (pid + "=" + Suite::shown (p.params.normalised ((int) i)));
        }
        return jung::text::join (out, ",");
    }

    static const jung::params::Info* voiceParam (const char* suffix)
    {
        const int i = jung::params::indexOf (jung::voiceParamKey (0, suffix));
        return i >= 0 ? &jung::params::table()[(size_t) i] : nullptr;
    }

    void run() override
    {
        section ("Factory kits: unique ids, no two identical; every preset names one");
        {
            std::vector<std::string> ids;
            for (const auto& k : jung::factoryKits())
                if (std::find (ids.begin(), ids.end(), k.id) == ids.end())
                    ids.push_back (k.id);
            same ((int) ids.size(), (int) jung::factoryKits().size());
            same ((int) ids.size(), 22);   // 1.7.1: the five Jungle OG kits come with their add-on pack   // 1.6.0: + tinapple; 0.108.0: og-funkymule removed; 0.107.0: + the six og-* kits; 0.105.0: + the Specta Funk kit; 0.100.0: + pushy2; 0.85.0: + coolcat; 0.81.0: + acoustic-jazzstep, jungle94-acoustic-shuffle; 0.66.0: + brandnewbag, metermaid; 0.33.0: + wobble, riddim; 0.53.0: + produce; 0.55.0: + bigapple, tower; 0.80.0: + classic-halftime
            for (const auto& pr : jung::factoryPresets())
                check (jung::findFactoryKit (pr.kit) != nullptr, pr.name);

            auto describe = [] (const jung::Kit& k)   // everything a kit sets
            {
                std::vector<std::string> out;
                for (const auto& v : k.voices)
                {
                    std::vector<std::string> settings;
                    for (const auto& [suffix, value] : v.settings)
                        settings.push_back (std::string (suffix) + "=" + Suite::shown (value));
                    std::sort (settings.begin(), settings.end());
                    out.push_back (std::string (v.sample != nullptr ? v.sample : "-") + "|" + std::string (v.fallback != nullptr ? v.fallback : "-")
                                   + "|" + jung::text::join (settings, ","));
                }
                return jung::text::join (out, ";");
            };
            const auto& kits = jung::factoryKits();
            for (size_t a = 0; a < kits.size(); ++a)
                for (size_t b = a + 1; b < kits.size(); ++b)
                    check (describe (kits[a]) != describe (kits[b]), std::string (kits[a].id) + " = " + kits[b].id);

            // Amino Jungle (Acoustic Kit) plays the Acoustic kit; Jazzstep its copy with a break of its own (0.81.0).
            same (std::string (jung::factoryPresets()[(size_t) jung::presetIndex ("Amino Jungle (Acoustic Kit)")].kit), std::string ("acoustic"));

            // Every setting of every factory kit names a real voice parameter (a typo would do nothing).
            for (const auto& k : kits)
                for (const auto& voice : k.voices)
                    for (const auto& [suffix, value] : voice.settings)
                    {
                        const auto* param = voiceParam (suffix);
                        check (param != nullptr, std::string (k.id) + ": " + suffix);
                        if (param != nullptr)
                            check (value >= param->range.start && value <= param->range.end,
                                   std::string (k.id) + ": " + suffix + " out of range");
                    }
        }

        section ("Choosing a kit changes only the voices: the Groove, sequencer and master stay");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Flats Push"));
            p.set (jung::id::varAmount, 0.6f);
            p.set (jung::id::masterVolume, -3.0f);
            const auto globals = globalsOf (p);
            check (p.engine.applyKit ("classic", true));
            same (p.engine.getGrooves().getId(), std::string ("pushy"));
            same (globalsOf (p), globals);
            same (p.engine.getKitId(), std::string ("classic"));
            same (p.engine.currentProgram(), jung::presetIndex ("Flats Push"));

            TestJung q;
            q.engine.selectProgram (jung::presetIndex ("Two-Step (Classic Kit)"));   // the same voices
            same (voicesOf (p), voicesOf (q));
            check (! p.engine.applyKit ("no-such-kit", true));
        }

        section ("Edited: changing a voice marks the kit edited; choosing it again restores it");
        {
            TestJung p;
            check (! p.engine.isKitEdited());
            same (p.engine.getKitId(), std::string ("pushy"));
            p.engine.applyKit ("pushy", true);   // 0.103.0: the Pushy preset sets its own bass level; the kit gives the kit's
            const auto before = voicesOf (p);
            p.setVoice (2, jung::id::level, -3.0f);
            check (p.engine.isKitEdited());
            p.engine.applyKit ("pushy", true);
            check (! p.engine.isKitEdited());
            same (voicesOf (p), before);
        }

        section ("User kits: save, list, apply in another instance, unique ids, delete");
        {
            TestJung p;
            p.engine.applyKit ("synth", true);
            p.setVoice (0, jung::id::level, -4.5f);
            p.setVoice (5, jung::id::tune, 7.0f);
            p.setVoice (3, jung::id::mode, 1.0f);
            p.engine.getSamples().setSampleSync (3, "factory:Test/Sine_48k");
            std::string error;
            const auto id = p.engine.saveKitAs ("Test Kit", error);
            same (id, std::string ("user-kit-test-kit"), error);
            same (p.engine.getKitId(), id);
            check (! p.engine.isKitEdited());
            const auto saved = voicesOf (p);

            TestJung q;
            q.engine.selectProgram (jung::presetIndex ("Flats Push"));
            check (q.engine.applyKit (id, true));
            same (voicesOf (q), saved);
            same (q.engine.getGrooves().getId(), std::string ("pushy"));
            same (q.engine.getSamples().getSampleId (3), std::string ("factory:Test/Sine_48k"));

            same (p.engine.saveKitAs ("Test Kit", error), std::string ("user-kit-test-kit-2"));
            same ((int) jung::listUserKits().size(), 2);
            check (jung::deleteUserKit ("user-kit-test-kit-2"));
            check (! jung::deleteUserKit ("classic"), "factory kits can't be deleted");
            same ((int) jung::listUserKits().size(), 1);
        }

        section ("User kit files are never trusted: bad sample IDs dropped, junk values default, invalid files skipped");
        {
            const auto folder = jung::userKitFolder();
            std::error_code ec;
            std::filesystem::create_directories (folder, ec);
            jung::platform::writeText (folder / "junk.json", "{ not json");
            jung::platform::writeText (folder / "user-kit-short.json", R"({ "format": "jung-kit", "id": "user-kit-short", "voices": [] })");
            auto voices = samplecore::json::Value::list();
            for (int v = 0; v < jung::numVoices; ++v)
            {
                auto params = samplecore::json::Value::object();
                params.set ("level", v == 0 ? samplecore::json::Value ("abc") : samplecore::json::Value (1.0e9));
                auto voice = samplecore::json::Value::object();
                voice.set ("sample", v == 1 ? "factory:../../etc/passwd" : "");
                voice.set ("params", params);
                voices.add (voice);
            }
            std::string error;
            const auto id = jung::saveUserKit ("Bad", voices, error);
            int listed = 0;
            for (const auto& k : jung::listUserKits())
                listed += k.id == id ? 1 : 0;
            same (listed, 1);
            for (const auto& k : jung::listUserKits())
                check (k.id != "user-kit-short");
            TestJung p;
            check (p.engine.applyKit (id, true));
            same (p.engine.getSamples().getSampleId (1), std::string());
            const auto level0 = jung::voiceParamKey (0, jung::id::level);
            same (p.normalised (level0), voiceParam (jung::id::level)->defaultNormalised(), "non-number -> default");
            same (p.get (jung::voiceParamKey (2, jung::id::level)), 6.0f, "clamped to the range");
            jung::deleteUserKit (id);
            std::filesystem::remove (folder / "junk.json", ec);
            std::filesystem::remove (folder / "user-kit-short.json", ec);
        }

        section ("The song remembers its kit; a reopened song is not 'edited'");
        {
            TestJung p;
            p.engine.applyKit ("acoustic", true);
            p.setVoice (1, jung::id::pan, 0.5f);
            const auto blob = p.saveState();
            TestJung q;
            q.loadState (blob);
            same (q.engine.getKitId(), std::string ("acoustic"));
            check (! q.engine.isKitEdited());
            same (voicesOf (q), voicesOf (p));
        }

        section ("The window's KIT menu applies a kit without touching the Groove");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Flats Push"));
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            for (int i = 0; i < 6; ++i)
                w.refreshNow();   // a slow tick
            auto& box = w.getKitBox();
            same (box.getText(), std::string ("Flats Push"));   // the KIT menu: the kit's name (0.106.0: renamed)
            check (box.getNumItems() >= (int) jung::factoryKits().size());
            box.setSelectedId (2, true);   // the second factory kit: Classic
            same (p.engine.getKitId(), std::string ("classic"));
            same (p.engine.getGrooves().getId(), std::string ("pushy"));
            p.setVoice (0, jung::id::level, -2.0f);
            for (int i = 0; i < 6; ++i)
                w.refreshNow();
            same (box.getText(), std::string ("Classic (edited)"));
            jung::deleteUserKit ("user-kit-test-kit");
        }
    }
};

struct LogicFeedbackSuite final : Suite
{
    LogicFeedbackSuite() : Suite ("Logic test feedback", "R1") {}

    // Two-voice test pattern: snare (voice 2) on 4 sixteenths, hats (voice 3) on 8ths.
    static jung::Groove styleGroove (jung::PressureStyle style)
    {
        jung::Groove g;
        g.id = "styles";
        g.name = "Styles";
        auto& p = g.patterns[0];
        p.pressure = style;
        for (int i = 0; i < 4; ++i)
            p.steps.push_back ({ i * 1.0 + 0.25, 1, 0.8f, -1, 0, false });
        for (int i = 0; i < 8; ++i)
            p.steps.push_back ({ i * 0.5, 2, 0.6f, -1, 0, false });
        std::stable_sort (p.steps.begin(), p.steps.end(), [] (const auto& a, const auto& b) { return a.pos < b.pos; });
        return g;
    }

    // At 120 bpm, 48 kHz (24000 samples per beat), from song bar 1, in `numerator`/4.
    static std::vector<Played> playOneBar (const jung::Groove& g, int level, int poly = 0, int bars = 1, int numerator = 4, int key = 60)
    {
        jung::Clock clock;
        clock.prepare (48000.0);
        jung::Launcher launcher;
        launcher.setGroove (&g);
        launcher.getPlayer().setDensityLevel (level);
        launcher.getPlayer().setPolyLevel (poly);
        return runLauncher (clock, launcher, (int64_t) bars * numerator * 24000, 0,
                            [numerator] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, numerator, 4, true); },
                            { { 0, key } }, [] (int64_t) {});
    }

    static int voiceCount (const std::vector<Played>& v, int voice)
    {
        return (int) std::count_if (v.begin(), v.end(), [voice] (const Played& p) { return p.voice == voice; });
    }

    void run() override
    {
        section ("Logic stopped: releasing the pattern key stops the pattern on the next beat");
        {
            jung::Clock clock;
            clock.prepare (sr);
            jung::Launcher launcher;
            const auto g = testGroove();
            launcher.setGroove (g.get());   // the host is stopped
            const auto played = runLauncher (clock, launcher, 96000, 512, [] (int64_t) { return jung::HostInfo {}; },
                                             { { 1000, 60 }, { 30000, 60, false } }, [] (int64_t) {});
            // internal clock: beats at 1000 + 24000 k; released at 30000 -> stops at 49000
            same ((int) played.size(), 8);
            check (! played.empty() && played.back().sample == 1000 + 7 * 6000);
        }

        section ("Pressure style 'rolls': roll voices repeat as 32nds (level 1) and 64ths (level 2), others don't");
        {
            const auto g = styleGroove (jung::PressureStyle::rolls);
            const auto l0 = playOneBar (g, 0), l1 = playOneBar (g, 1), l2 = playOneBar (g, 2);
            same (voiceCount (l0, 1), 4);
            same (voiceCount (l1, 1), 8);
            same (voiceCount (l2, 1), 16);
            same (voiceCount (l2, 2), 8, "hats are not a roll voice");
            bool sorted = true;
            for (size_t i = 1; i < l2.size(); ++i)
                sorted = sorted && l2[i - 1].sample <= l2[i].sample;
            check (sorted, "played in time order");
            // the 32nd repeat of the first snare (at 0.25 quarter notes = 6000 samples) lands at 9000
            check (std::any_of (l1.begin(), l1.end(), [] (const Played& p) { return p.voice == 1 && p.sample == 9000; }));
        }

        section ("Pressure style 'double': the bar plays twice as fast");
        {
            const auto g = styleGroove (jung::PressureStyle::doubleTime);
            const auto l0 = playOneBar (g, 0), l1 = playOneBar (g, 1);
            same ((int) l1.size(), 2 * (int) l0.size());
            check (std::any_of (l1.begin(), l1.end(), [] (const Played& p) { return p.voice == 2 && p.sample == 12000; }),
                   "the 8th-note hats are now 16ths");
        }

        section ("Pressure style 'busy' (factory Two-Step Verse 1): pressure adds kicks and ghost snares, not only hats");
        {
            const auto g = factoryGroove ("twostep");
            const auto l0 = playOneBar (*g, 0), l2 = playOneBar (*g, 2);
            check (voiceCount (l2, 0) > voiceCount (l0, 0), "more kicks");
            check (voiceCount (l2, 4) > voiceCount (l0, 4), "more ghost snares");
            check (voiceCount (l2, 1) > voiceCount (l0, 1), "a snare roll");
        }

        section ("Every factory pattern has a pressure style; voice 8 is the break lane (sliced)");
        {
            int styles[3] {};
            int sliced = 0;
            for (const auto& f : jung::factoryGrooves())
            {
                std::string error;
                const auto g = jung::parseGroove (f.json, error);
                for (const auto& p : g->patterns)
                {
                    ++styles[(int) p.pressure];
                    for (const auto& s : p.steps)
                        sliced += s.voice == 7 && s.slice >= 0 ? 1 : 0;
                }
            }
            note ("  styles: busy " + std::to_string (styles[0]) + ", rolls " + std::to_string (styles[1])
                  + ", double " + std::to_string (styles[2]) + "; sliced break hits " + std::to_string (sliced));
            check (styles[0] > 0 && styles[1] >= 8 && styles[2] >= 8);
            check (sliced > 200);
        }

        section ("Without the Classic samples installed, a new Jung falls back to its synth voices");
        {
            TestJung p;   // the test library has no Classic folder
            for (int v = 0; v < jung::numVoices; ++v)
                same (p.getVoice (v, jung::id::mode), 0.0f);
        }

        section ("The default preset (Pushy): a new Jung plays its samples; every factory pattern is clean");
        {
            const auto lib = tempRoot() / "JungFactoryLibrary";
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, std::filesystem::path (JUNG_IMPORTED_DIR)) > 30, log);
            note ("  " + log);
            // (0.29.0's 2-zone "Bass Fretless Flats C" is no longer built, 1.2.0; its check went with it)
            // 0.63.0: the owner's fretless as a multi-sample, each zone in tune and starting at its pluck. 0.83.0: the owner's
            // new recording, E1..C4, short takes (tag 0) and held takes (tag 1: vibrato where the note has one); the
            // Acoustic kit's Steady copy and the P-bass (Brand New Bag) likewise; logged: the pitch spread per zone.
            for (const char* sampleName : { "Bass Fretless Flats Multi Steady", "Bass Precious Fingers" })   // 1.2.0: Flats Multi gone
            {
                const bool pbass = std::string (sampleName) == "Bass Precious Fingers";
                jung::SampleLibrary library (lib);
                const auto info = library.find ("factory:Bass/" + std::string (sampleName));
                const size_t zones = info.has_value() ? info->markers.size() : 0;
                check (zones >= 55 && info->roots.size() == zones && info->articulations.size() == zones,
                       std::string (sampleName) + ": " + std::to_string ((int) zones) + " tagged zones");
                note (std::string (sampleName) + ": " + std::to_string ((int) zones) + " zones");
                std::string error;
                if (info.has_value() && zones >= 55 && info->articulations.size() == zones)
                    if (auto data = jung::SampleManager::load (*info, error))
                    {
                        int plain = 0, vibrato = 0;
                        for (size_t z = 0; z < data->markers.size(); ++z)
                        {
                            const int a = data->markers[z], e = z + 1 < data->markers.size() ? data->markers[z + 1] : data->numFrames;
                            const int root = data->roots[z];
                            const bool vib = data->articulations[z] == 1;
                            (vib ? vibrato : plain)++;
                            const double noteNum = jung::pitch::noteNear (data->channels[0].data(), a, std::min (e, a + (int) (0.6 * data->sampleRate)),
                                                                          data->sampleRate, root, 30.0, 300.0);
                            // a short take's pitch moves within its 0.3 s (a fretless's finger): 0.2 st; held takes 0.15
                            near (noteNum, (double) root, vib ? 0.15 : 0.2, "zone " + std::to_string ((int) z + 1) + " root " + std::to_string (root));
                            float pk = 0.0f;
                            for (int i = a; i < e; ++i) pk = std::max (pk, std::abs (data->channels[0][(size_t) i]));
                            int attack = a;
                            while (attack < e && std::abs (data->channels[0][(size_t) attack]) < pk * 0.0316f) ++attack;
                            check ((attack - a) / data->sampleRate < 0.015, "zone " + std::to_string ((int) z + 1) + " starts at its pluck");
                            // the wobble: the spread of 50 ms pitch readings between 0.1 and 0.45 s, in cents
                            double lo = 1.0e9, hi = -1.0e9;
                            for (double t = 0.1; t + 0.05 <= 0.45 && a + (int) ((t + 0.1) * data->sampleRate) < e; t += 0.025)
                            {
                                const auto est = jung::pitch::yin (data->channels[0].data(), a + (int) (t * data->sampleRate), (int) (0.1 * data->sampleRate),
                                                                   data->sampleRate, 30.0, 300.0);
                                if (est.hz > 0.0 && est.clarity > 0.85)
                                {
                                    const double c = 100.0 * jung::pitch::hzToMidi (est.hz);
                                    lo = std::min (lo, c);
                                    hi = std::max (hi, c);
                                }
                            }
                            if (hi > lo)
                                note ("    zone " + std::to_string ((int) z + 1) + " root " + std::to_string (root) + (vib ? " held" : " short")
                                      + ": pitch spread " + jung::text::fixed (hi - lo, 0) + " cents");
                        }
                        check (plain >= 40 && vibrato >= 12, "short " + std::to_string (plain) + ", held " + std::to_string (vibrato));
                        same (data->roots.front(), 28, "lowest E1");
                        same (data->roots.back(), pbass ? 59 : 60, pbass ? "highest B3" : "highest C4");
                    }
            }
            const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
            setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);
            {
                TestJung fresh;
                same (fresh.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("factory:Bass/Bass Fretless Flats Extra"), "Pushy's fretless (0.90.0: Fretless 5 Flats Extra)");
                check (fresh.engine.getSamples().getStatus (jung::SampleManager::bassSlot) == jung::SampleManager::Status::ok);
                same (fresh.get (jung::id::bass::mode), 1.0f);
                for (int v = 0; v < jung::numVoices; ++v)
                {
                    check (fresh.engine.getSamples().getStatus (v) == jung::SampleManager::Status::ok, "voice " + std::to_string (v + 1));
                    same (fresh.engine.getSamples().getSampleId (v), std::string (jung::findFactoryKit (jung::factoryPresets()[0].kit)->voices[(size_t) v].sample));
                    same (fresh.getVoice (v, jung::id::mode), 1.0f);
                }
                same (fresh.getVoice (7, jung::id::slices), 6.0f, "voice 8 sliced at its markers");

                for (const auto& f : jung::factoryGrooves())
                for (auto [num, den] : { std::pair { 4, 4 }, std::pair { 3, 4 }, std::pair { 5, 4 }, std::pair { 7, 4 }, std::pair { 7, 8 }, std::pair { 5, 8 } })
                {
                    Transport head;
                    head.bpm = 174.0;
                    head.numerator = num;
                    head.denominator = den;
                    const std::string id = f.id + (num == 4 && den == 4 ? std::string() : "_" + std::to_string (num) + "-" + std::to_string (den));
                    TestJung p;
                    p.transport = &head;
                    p.setLayout (false);
                    p.set (jung::id::varAmount, 0.3f);
                    // 0.60.0: the Pushy preset's own +4 dB master is for its own Groove; here the default KIT plays every
                    // Groove, so at 0 dB (the guide says to lower MASTER when Pushy's kit plays a busier Groove).
                    p.set (jung::id::masterVolume, 0.0f);
                    check (p.engine.selectFactoryGroove (f.id));
                    const double bar = num * 4.0 / den * 60.0 / 174.0;
                    std::vector<Hit> keys { { 0.0, 40 - jung::JungEngine::firstTestNote } };   // the bass on E (0.29.0)
                    for (int i = 0; i < jung::numPatterns; ++i)
                    {
                        keys.push_back ({ i * 2 * bar, patternKeyVoice + i });
                        keys.push_back ({ i * 2 * bar + bar, 0, 1.0f, 127 });        // full pressure in each 2nd bar
                        keys.push_back ({ i * 2 * bar + 1.9 * bar, 0, 1.0f, 0 });
                    }
                    const auto out = render (p, keys, jung::numPatterns * 2 * bar + 1.0);
                    const float pk = peak (out, 0, 2);
                    check (allFinite (out) && pk < 1.0f, id + " peak " + jung::text::fixed (pk, 3));
                    for (int i = 0; i < jung::numPatterns; ++i)
                        check (rmsOf (out, 0, i * 2 * bar + 0.05, (i + 1) * 2 * bar) > 0.005,
                               id + " pattern " + std::to_string (i + 1) + " is audible");
                    note ("  " + id + " (default kit): peak " + jung::text::fixed (pk, 3));
                    writeWav (out, "grooves_classic/" + id + "_patterns_1-12_pressure_in_bar_2.wav");
                }
            }
            setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
        }
    }
};

WheelSuite wheelSuite;
KitSuite kitSuite;
LogicFeedbackSuite logicFeedbackSuite;
} // namespace
