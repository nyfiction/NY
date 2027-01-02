// 1.12.0 (the owner): several kinds of sample in one voice (Source/Sounds.h). Kits without sounds are untouched (KitPrints).
#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../Support/OneStroke.h"
#include "../../Source/Seq/GrooveParser.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Presets.h"
#include "../../Source/Sounds.h"
#include "../../Source/Window/JungWindow.h"
#include <SampleCore/Files.h>
#include <cstdlib>

using namespace jungtest;

namespace
{
namespace fs = std::filesystem;
using jung::Sound;
using jung::SoundStops;

// A library of steady tones, each at its own pitch, so a test can hear which recording plays
void writeTones (const fs::path& lib)
{
    std::string entries;
    auto add = [&] (const std::string& name, const std::vector<std::pair<double, float>>& zones, double seconds = 0.4)
    {
        std::vector<float> x;
        std::string slices, strengths;
        for (const auto& [hz, strength] : zones)
        {
            slices += (slices.empty() ? "" : ",") + std::to_string (x.size());
            if (strength > 0.0f) strengths += (strengths.empty() ? "" : ",") + jung::text::fixed (strength, 2);
            for (int n = 0; n < (int) (seconds * sr); ++n)
                x.push_back (0.4f * std::sin (2.0f * 3.14159265f * (float) (hz * n / sr)));
        }
        writeTestWav (lib / "T" / (name + ".wav"), { x }, sr);
        entries += std::string (entries.empty() ? "" : ",") + "{ \"file\": \"T/" + name + ".wav\", \"slices\": [" + slices + "]"
                 + (strengths.empty() ? "" : ", \"strengths\": [" + strengths + "]") + " }";
    };
    add ("Drum Kick A", { { 110, 0.0f } });
    add ("Drum Snare A", { { 300, 1.0f }, { 400, 0.6f } });
    add ("Drum Snare Ghosts A", { { 500, 0.35f } });
    add ("Drum Snare Rimshots A", { { 700, 0.8f }, { 900, 1.0f } });
    add ("Drum Hihat Closed A", { { 1500, 0.0f } }, 0.1);
    add ("Drum Hihat Half Open A", { { 1700, 0.0f } }, 1.0);
    add ("Drum Hihat Open A", { { 2000, 0.0f } }, 1.5);
    add ("Drum Hihat Pedal A", { { 2500, 0.0f } }, 0.1);
    add ("Drum Ride A", { { 3000, 0.0f } });
    add ("Drum Crash A", { { 3500, 0.0f } }, 1.0);
    add ("Drum Tom A", { { 200, 0.0f } });
    add ("Drum Tom Floor A", { { 150, 0.0f } });
    jung::platform::writeText (lib / "library.json", "{ \"version\": 1, \"samples\": [" + entries + "] }");
}

Sound sound (const char* name, int voice, int part, SoundStops stops, int from = 0, float above = 0.0f)
{
    auto s = jung::makeSound (std::string ("factory:T/") + name, voice);
    s.part = part;
    s.from = from;
    s.above = above;
    s.stops = stops;
    s.settings = {};
    return s;
}

std::vector<Sound> kitOfSounds()
{
    auto tom = sound ("Drum Tom A", 5, 5, SoundStops::drum), low = sound ("Drum Tom Floor A", 5, 7, SoundStops::drum);
    tom.settings.pan = -1.0f;
    low.settings.pan = 1.0f;
    return { sound ("Drum Kick A", 0, 0, SoundStops::itself), sound ("Drum Snare A", 1, 1, SoundStops::drum),
             sound ("Drum Snare Ghosts A", 1, 4, SoundStops::drum), sound ("Drum Snare Rimshots A", 1, 4, SoundStops::drum, 2, 0.58f),
             sound ("Drum Hihat Closed A", 2, 2, SoundStops::voice), sound ("Drum Hihat Half Open A", 2, -1, SoundStops::voice),
             sound ("Drum Hihat Open A", 2, 3, SoundStops::voice), sound ("Drum Hihat Pedal A", 2, 3, SoundStops::voice, 1, 2.0f),
             sound ("Drum Ride A", 3, 6, SoundStops::drum), sound ("Drum Crash A", 4, -1, SoundStops::drum), tom, low };
}

void plain (TestJung& p)   // every voice a clean sample voice with nothing of its own
{
    for (int v = 0; v < jung::numVoices; ++v)
    {
        setupSampleVoice (p, {}, v);
        p.setVoice (v, jung::id::choke, 0.0f);
        for (int m = 0; m < jung::numModSlots; ++m)
            p.set (jung::modParamKey (v, m, jung::id::modSource), 0.0f);
    }
}

double tone (const Audio& a, int ch, double hz, double from, double to)   // the level of one pitch (Goertzel)
{
    const int i0 = (int) (from * sr), i1 = (int) (to * sr);
    double re = 0.0, im = 0.0;
    for (int i = i0; i < i1; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * (i - i0) / (i1 - i0)), ph = 2.0 * 3.14159265358979 * hz * i / sr;
        re += w * a.at (ch, i) * std::cos (ph);
        im += w * a.at (ch, i) * std::sin (ph);
    }
    return 4.0 * std::sqrt (re * re + im * im) / (i1 - i0);
}

struct Lib
{
    std::string was = jung::platform::env ("JUNG_SAMPLE_DIR");
    explicit Lib (const fs::path& f) { setenv ("JUNG_SAMPLE_DIR", f.c_str(), 1); }
    ~Lib() { setenv ("JUNG_SAMPLE_DIR", was.c_str(), 1); }
};

struct SoundsSuite final : Suite
{
    SoundsSuite() : Suite ("Several sounds in one voice", "R36") {}

    void run() override
    {
        section ("NOTES: the loudness goes evenly from one recorded strength to the next");
        {
            const std::vector<float> strengths { 0.35f, 0.6f, 0.6f, 0.8f, 1.0f }, loud { -10.0f, -14.0f, -12.0f, -15.0f, -11.0f };
            auto heard = [&] (float v, int turn)
            {
                const int k = jung::velocity::strokeFor (strengths, v, v, -1, turn);
                return loud[(size_t) k] + 20.0 * std::log10 (1.0 - 0.9 * (1.0 - v * v)) + 20.0 * std::log10 (jung::velocity::evenGain (strengths, loud, 0.9f, v, k));
            };
            double before = -1000.0, step = 0.0;
            bool up = true, same = true;
            for (int v = 30; v <= 127; ++v)
            {
                const double a = heard ((float) v / 127.0f, 0), b = heard ((float) v / 127.0f, 1);
                up = up && a >= before - 1.0e-3;
                same = same && std::abs (a - b) < 1.0e-3;
                if (before > -999.0) step = std::max (step, a - before);
                before = a;
            }
            check (up && same && step < 1.0, "no harder hit is softer, two takes are alike, no jump (" + std::to_string (step) + " dB)");
            check (std::abs (heard (1.0f, 0) + 11.0) < 1.0e-3, "a full hit as it was");
            check (jung::velocity::evenGain ({}, {}, 0.9f, 0.5f, 0) == 1.0f, "one recording: untouched");
        }
        const auto folder = tempFolder ("Sounds");
        writeTones (folder / "lib");
        Lib lib (folder / "lib");

        section ("Who plays a part");
        {
            TestJung p;
            plain (p);
            p.engine.setSounds (kitOfSounds());
            same ((int) p.engine.getSounds().size(), 12, "sounds");
            const auto a = render (p, { { 0.0, 0 }, { 0.5, 1, 1.0f }, { 1.0, 1, 0.6f }, { 1.5, 4, 0.35f }, { 2.0, 4, 0.8f }, { 2.5, 4, 1.0f },
                                        { 3.0, 2 }, { 3.5, 6 }, { 4.0, 5 }, { 4.5, 7 } }, 5.0);
            const double hz[] { 110, 300, 400, 500, 700, 900, 1500, 3000, 200, 150 };
            for (int i = 0; i < 10; ++i)
            {
                const int ch = i == 9 ? 1 : 0;
                check (tone (a, ch, hz[i], 0.5 * i + 0.01, 0.5 * i + 0.09) > 0.02, "hit " + std::to_string (i) + " plays its recording");
            }
            check (tone (a, 1, 200, 4.05, 4.3) < 0.01 && tone (a, 0, 150, 4.55, 4.8) < 0.01, "two toms in one voice, one left, one right");
            check (p.engine.voiceTriggers[1].load() == 5 && p.engine.voiceTriggers[4].load() == 0, "the light is the voice's the sound lives in");
            check (p.engine.partTriggers[4].load() == 3 && p.engine.partTriggers[6].load() == 1, "what was hit, for Showoff");
        }

        section ("What a new hit stops");
        {
            TestJung p;
            plain (p);
            p.engine.setSounds (kitOfSounds());
            const auto a = render (p, { { 0.0, 3 }, { 0.3, 2 }, { 1.0, 1, 1.0f }, { 1.1, 4, 0.35f }, { 1.2, 1, 0.6f }, { 2.0, 5 }, { 2.05, 7 } }, 3.0);
            check (tone (a, 0, 2000, 0.1, 0.28) > 0.2 && tone (a, 0, 2000, 0.35, 0.6) < 0.002, "the closed hi-hat stops the open one");
            check (tone (a, 0, 300, 1.05, 1.09) > 0.2 && tone (a, 0, 300, 1.155, 1.19) < 0.01 && tone (a, 0, 500, 1.155, 1.19) > 0.02, "a ghost note: the snare fades away under it");
            check (tone (a, 0, 500, 1.255, 1.38) < 0.01, "and the ghost under the next snare");
            check (tone (a, 0, 200, 2.15, 2.35) > 0.2, "the floor tom leaves the tom ringing");

            // Two strokes of one drum at one moment: only the harder one, whichever comes first (the owner: nobody plays a snare and a ghost at once)
            for (const bool ghostFirst : { false, true })
            {
                TestJung q;
                plain (q);
                q.engine.setSounds (kitOfSounds());
                const double g = ghostFirst ? 0.1 : 0.101, s = ghostFirst ? 0.101 : 0.1;
                std::vector<Hit> hits { { g, 4, 0.35f }, { s, 1, 1.0f } };
                std::sort (hits.begin(), hits.end(), [] (const auto& x, const auto& y) { return x.time < y.time; });
                const auto b = render (q, hits, 0.5);
                check (tone (b, 0, 300, 0.12, 0.3) > 0.2 && tone (b, 0, 500, 0.12, 0.3) < 0.005, ghostFirst ? "ghost and snare together: the snare" : "snare and ghost together: the snare");
            }
            {   // a snare and a ride at one moment are two hands
                TestJung q;
                plain (q);
                q.engine.setSounds (kitOfSounds());
                const auto b = render (q, { { 0.1, 1, 1.0f }, { 0.1, 6, 0.5f }, { 0.1, 5, 0.9f }, { 0.1, 7, 0.9f } }, 0.5);
                check (tone (b, 0, 300, 0.12, 0.3) > 0.2 && tone (b, 0, 3000, 0.12, 0.3) > 0.02 && tone (b, 0, 200, 0.12, 0.3) > 0.1 && tone (b, 1, 150, 0.12, 0.3) > 0.1, "other drums play together");
            }
            using namespace jung::drums;
            for (const auto& [kind, drum] : std::initializer_list<std::pair<const char*, int>> { { "snare", snare }, { "ghost", snare }, { "sideStick", snare }, { "rimshot", snare }, { "roll", snare },
                     { "sweep", own }, { "ride", ride }, { "rideBell", ride }, { "crash", crash }, { "splash", splash }, { "tomHigh", tomHigh }, { "tomLow", tomLow }, { "hatHalf", hat }, { "cowbell", own } })
                same (ofKind (kind), drum, std::string (kind) + ": whose sound");
        }

        section ("No pattern has two strokes of one drum at once");
        for (const auto& f : jung::factoryGrooves())
        {
            std::string why, where;
            const auto g = jung::parseGroove (f.json, why);
            const int n = g != nullptr ? twoStrokesAtOnce (*g, f.id, &where) : -1;
            same (n, 0, f.id + ": " + where);
        }

        section ("The voice's controls act on all its sounds");
        {
            TestJung p;
            plain (p);
            p.engine.setSounds (kitOfSounds());
            const std::vector<Hit> hits { { 0.0, 5 }, { 0.5, 7 }, { 1.0, 1 } };
            const auto a = render (p, hits, 1.5);
            p.setVoice (5, jung::id::level, -20.0f);
            p.setVoice (5, jung::id::tune, 12.0f);
            const auto b = render (p, hits, 1.5);
            near (20.0 * std::log10 (tone (b, 0, 400, 0.05, 0.18) / tone (a, 0, 200, 0.05, 0.18)), -20.0, 0.3, "the tom 20 dB down, an octave up");
            near (20.0 * std::log10 (tone (b, 1, 300, 0.55, 0.68) / tone (a, 1, 150, 0.55, 0.68)), -20.0, 0.3, "the floor tom as well");
            near (tone (b, 0, 300, 1.05, 1.3), tone (a, 0, 300, 1.05, 1.3), 1.0e-4, "the snare stays");
            p.setVoice (5, jung::id::mode, 0.0f);
            const auto c = render (p, { { 0.0, 7 } }, 0.5);
            check (tone (c, 1, 150, 0.05, 0.3) < 0.002, "a voice switched to SYNTH: its sounds are silent");
        }

        section ("The same at any block size");
        {
            auto at = [] (int block)
            {
                TestJung p;
                plain (p);
                auto list = kitOfSounds();
                for (auto& s : list) { s.settings.humanCents = 20.0f; s.settings.lowPassHz = 8000.0f; s.settings.openWithStrength = 0.1f; }
                p.engine.setSounds (list);
                return render (p, { { 0.0, 1, 1.0f }, { 0.11, 1, 0.6f }, { 0.2, 3 }, { 0.333, 2 }, { 0.4, 5 }, { 0.47, 5 } }, 1.0, block);
            };
            const auto a = at (512), b = at (1), c = at (0);
            bool ok = true;
            for (int i = 0; i < a.frames(); ++i)
                ok = ok && a.at (0, i) == b.at (0, i) && a.at (0, i) == c.at (0, i) && a.at (1, i) == c.at (1, i);
            check (ok, "bit for bit");
        }

        section ("NOTES: the keys");
        {
            TestJung p;
            plain (p);
            p.engine.setSounds (kitOfSounds());
            p.set (jung::id::playMode, 1.0f);
            p.engine.updateNoteMap();
            auto key = [&] (int n) { const auto k = p.engine.noteKey (n); return k.voice < jung::firstSound ? std::string ("-") : p.engine.getSounds()[(size_t) (k.voice - jung::firstSound)].kind; };
            const std::pair<int, const char*> want[] { { 36, "kick" }, { 38, "snare" }, { 34, "snare" }, { 40, "snare" }, { 37, "sideStick" }, { 42, "hatClosed" }, { 44, "hatPedal" },
                                                       { 46, "hatOpen" }, { 51, "ride" }, { 53, "ride" }, { 49, "crash" }, { 48, "tomHigh" }, { 41, "tomLow" } };
            for (const auto& [n, kind] : want)
                same (key (n), std::string (kind), "key " + std::to_string (n));
            check (! p.engine.noteKey (49).has (jung::notekeys::Key::standIn), "a crash of its own");
            auto k = [] (int n) { return n - jung::JungEngine::firstTestNote; };
            const auto a = render (p, { { 0.0, k (42) }, modWheelAt (0.4, 64), { 0.5, k (42) }, modWheelAt (1.3, 120), { 1.4, k (42) }, modWheelAt (2.2, 0) }, 2.6);
            check (tone (a, 0, 1500, 0.01, 0.09) > 0.1, "closed");
            check (tone (a, 0, 1700, 0.6, 1.2) > 0.1, "the wheel half way: the half-open recording, whole");
            check (tone (a, 0, 2000, 1.5, 2.1) > 0.1, "the wheel up: the open one");
            check (tone (a, 0, 2000, 2.25, 2.5) < 0.002, "the wheel back down closes it");
            p.engine.setNoteOverride (60, { jung::firstSound + 9, -1, 0 });
            same (key (60), std::string ("crash"), "a key the player gave a sound");
            TestJung q;
            q.loadState (p.saveState());
            same ((int) q.engine.noteKey (60).voice, jung::firstSound + 9, "and the song keeps it");
        }

        section ("Multi-Output");
        {
            TestJung p;
            p.setLayout (true);
            plain (p);
            p.setLayout (true);
            p.engine.setSounds (kitOfSounds());
            const int want[] { 0, 1, 2, 3, 4, 5 };
            for (int v = 0; v < 6; ++v)
                same (p.engine.autoOutputFor (v), want[v], "voice " + std::to_string (v + 1));
        }

        section ("Songs, kits, bundles");
        {
            setenv ("JUNG_USER_KIT_DIR", (folder / "kits").c_str(), 1);
            TestJung p;
            plain (p);
            auto list = kitOfSounds();
            list[2].name = "Ghosts \xc3\xa9";
            list[2].settings = { -3.5f, 0.25f, 1.5f, 320.0f, 9000.0f, 0.2f, 0.6f, 12.0f, 0.15f, 0.1f };
            p.engine.setSounds (list);
            TestJung q;
            q.loadState (p.saveState());
            check (q.engine.getSounds() == list, "a song keeps every sound");
            std::string error, report;
            const auto id = p.engine.saveKitAs ("Sounds", error);
            check (! p.engine.isKitEdited(), "as saved");
            list[2].settings.levelDb = -6.0f;
            p.engine.setSounds (list);
            check (p.engine.isKitEdited(), "a sound's knob moved: the kit is edited");
            TestJung r;
            r.engine.applyPreset (0);
            check (r.engine.applyKit (id), "the kit");
            list[2].settings.levelDb = -3.5f;
            check (r.engine.getSounds() == list, "a user kit keeps every sound");
            r.engine.applyPreset (1);
            check (r.engine.getSounds().empty(), "another kit has none");

            // a bundle carries the user samples of the sounds
            setenv ("JUNG_USER_SAMPLE_DIR", (folder / "macA").c_str(), 1);
            fs::create_directories (folder / "macA/Mine");
            fs::copy_file (folder / "lib/T/Drum Crash A.wav", folder / "macA/Mine/My Crash.wav");
            TestJung a;
            plain (a);
            list[9].sample = "user:Mine/My Crash";
            a.engine.setSounds (list);
            check (a.engine.exportBundle (folder / "Kit.jung", false, error), error);
            check (a.engine.exportBundle (folder / "Preset.jung", true, error), error);
            for (const auto* file : { "Kit.jung", "Preset.jung" })
            {
                const auto mac = folder / (std::string ("mac-") + file);
                fs::create_directories (mac / "Mine");
                fs::copy_file (folder / "lib/T/Drum Ride A.wav", mac / "Mine/My Crash.wav");   // another sample of that name
                setenv ("JUNG_USER_SAMPLE_DIR", mac.c_str(), 1);
                TestJung b;
                check (b.engine.importBundle (folder / file, report, error), std::string (file) + ": " + error);
                const auto got = b.engine.getSounds();
                check (got.size() == list.size() && got[9].sample == "user:Mine/My Crash 2", std::string (file) + ": the sample came along, renamed");
                check (b.engine.getSamples().getStatus (jung::JungEngine::slotOfSound (9)) == jung::SampleManager::Status::ok, "and plays");
            }
            check (jung::soundsFromText ("junk").empty() && jung::soundsFromText ("[{\"sample\":\"/etc/x\",\"voice\":1},{\"voice\":99,\"sample\":\"factory:T/Drum Kick A\"}]").empty(), "nonsense is left out");
            setenv ("JUNG_USER_SAMPLE_DIR", (tempRoot() / "JungTestUserSamples").c_str(), 1);
            setenv ("JUNG_USER_KIT_DIR", (tempRoot() / "JungTestUserKits").c_str(), 1);
        }

        section ("The SOUNDS page");
        {
            TestJung p;
            plain (p);
            p.prepare();
            const auto list = kitOfSounds();
            p.engine.setSounds (list);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            const auto mine = p.engine.soundsOfVoice (list[1].voice);
            auto& page = w.getSoundsPanel();
            check (! page.isVisible(), "closed to begin with");
            w.openSounds (list[1].voice);
            check (page.isVisible() && page.getSelected() == mine.front(), "opens on the voice's first sound");
            jung::kit::Mouse m;
            const auto card = page.cardArea (1);
            m.position = { card.x + 20.0f, card.y + 10.0f };
            page.mouseDown (m);
            same (page.getSelected(), mine[1], "a click on a sound chooses it");
            render (p, {}, 0.1, 512, false);
            check (p.engine.soundTriggers[(size_t) mine[1]].load() > 0, "and plays it");

            const auto before = p.engine.getSounds();
            page.getKnob (1).dragBy (-50.0f);
            check (p.engine.getSounds()[(size_t) mine[1]].settings.pan < -0.3f && p.engine.getSounds()[(size_t) mine[0]].settings.pan == before[(size_t) mine[0]].settings.pan, "PAN moves this sound only");
            page.undo();
            check (p.engine.getSounds() == before, "Undo");
            page.redo();
            check (p.engine.getSounds() != before, "Redo");
            page.revert();
            check (p.engine.getSounds() == before, "Revert");

            page.select (mine[0]);
            const auto count = page.getRecordings().size();
            std::string error;
            check (page.addRecording (folder / "lib/T/Drum Tom A.wav", 1, error), error);
            check (page.getRecordings().size() == count + 1 && p.engine.getSounds()[(size_t) mine[0]].sample.rfind ("user:Sounds/", 0) == 0, "a recording added, in a sample of the player's own");
            check (p.engine.getSamples().getStatus (jung::JungEngine::slotOfSound (mine[0])) == jung::SampleManager::Status::ok, "which plays");
            check (page.setRecordingRow (page.getChosenZone(), 3), "moved to the ghosts");
            same ((int) std::count_if (page.getRecordings().begin(), page.getRecordings().end(), [] (const auto& r) { return r.row == 3; }), 1, "there it is");
            check (page.removeRecording ((int) count), "removed");
            same ((int) page.getRecordings().size(), (int) count, "as many as before");
            const auto used = p.engine.getSounds()[(size_t) mine[0]].sample;
            page.revert();

            page.getPartBox().setSelectedId (7, true);
            same (p.engine.getSounds()[(size_t) mine[0]].part, 4, "played as the soft snare");
            page.getStopsBox().setSelectedId (3, true);
            check (p.engine.getSounds()[(size_t) mine[0]].stops == SoundStops::voice, "stops its voice");
            page.revert();
            check (page.addSound ("factory:T/Drum Crash A"), "another sound");
            same ((int) p.engine.soundsOfVoice (page.getVoice()).size(), (int) mine.size() + 1, "in this voice");
            page.removeSelected();
            check (p.engine.getSounds() == before, "and out again");
            page.moveTo (7);
            check (page.getVoice() == 7 && p.engine.voiceHasSounds (7), "moved to voice 8");
            page.revert();
            check (p.engine.getSounds() == before, "and back");
            page.close();
            check (! page.isVisible() && ! p.engine.getLibrary().find (used), "closed; the samples nothing uses are gone");

            TestJung q;   // an ordinary voice
            plain (q);
            q.prepare();
            q.engine.getSamples().setSampleSync (1, "factory:T/Drum Snare A");
            jung::window::JungWindow v (q.engine, edits);
            v.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            v.openSounds (1);
            check (v.getSoundsPanel().isVisible() && q.engine.voiceHasSounds (1), "Several sounds in this voice: its sample is the first");
            v.getSoundsPanel().removeSelected();
            check (! q.engine.voiceHasSounds (1) && q.engine.getSamples().getSampleId (1) == "factory:T/Drum Snare A", "Back to one sample");
            v.openSounds (6);
            check (! v.getSoundsPanel().isVisible() || q.engine.voiceHasSounds (6), "no sample, no page");
        }

        section ("Every kit of recorded drums is arranged as several sounds in a voice when it loads (the owner, 2027-01-01)");
        {
            const auto full = folder / "factory all";
            std::string log;
            jung::writeFactoryLibrary (full, log, fs::path (JUNG_IMPORTED_DIR));
            Lib whole (full);
            int arranged = 0, synth = 0;
            for (const auto& k : jung::factoryKits())
            {
                TestJung p;
                check (p.engine.applyKit (k.id, true));
                const auto list = p.engine.getSounds();
                const std::string id (k.id);
                if (k.voices[1].sample == nullptr) { ++synth; check (list.empty(), id + ": synth drums stay one in each voice"); continue; }
                ++arranged;
                check (! p.engine.isKitEdited(), id + ": not edited");
                std::array<int, jung::numVoices> in {};
                for (const auto& s : list)
                {
                    ++in[(size_t) s.voice];
                    const int home = s.part == 1 || s.part == 4 || s.kind == "roll" ? 1 : s.part == 2 || s.part == 3 ? 2 : s.part == 6 ? 3 : s.part == 5 || s.part == 7 ? 5 : s.part;
                    same (s.voice, home, id + ": " + s.name);
                    check (s.written && s.stops != SoundStops::itself, id + ": " + s.name + ": one sound of its drum at a time");
                }
                same (in[1], 2 + (jung::text::contains (k.voices[5].sample, "Snare") ? 1 : 0), id + ": snare, ghosts (and the roll snare) in voice 2");
                same (in[2], 3, id + ": hi-hat closed, open and by foot in voice 3");
                same (in[3], 1, id + ": the ride in voice 4");
                for (int part = 0; part < 8; ++part)
                    check (partPlays (p, part, k.voices[(size_t) part].sample), id + ": part " + std::to_string (part + 1) + " plays its recording");
                for (int v = 1; v < jung::numVoices; ++v)
                    check (p.getVoice (v, jung::id::choke) < 0.5f || (v == 7 && in[7] == 0), id + ": voice " + std::to_string (v + 1) + " stops no other");
                const auto j = p.engine.captureKit();   // a user's copy of it, its song: the same sounds
                check (jung::soundsOfVoices (j) == list, id + ": saved and read again");
            }
            note ("  " + std::to_string (arranged) + " arranged, " + std::to_string (synth) + " synth");
            check (arranged >= 4 && synth == 5, "every recorded kit");
        }

        section ("A voice's own sample becomes its first sound, and back");
        {
            const auto full = folder / "factory";
            std::string log;
            jung::writeFactoryLibrary (full, log, fs::path (JUNG_IMPORTED_DIR));
            Lib whole (full);
            auto song = [] (TestJung& p)
            {
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::varFills, 0.0f);
                std::vector<Hit> h { { 0.0, 72 - 24 }, { 3.0, 72 - 24, 0.0f }, { 3.0, 78 - 24 }, { 6.0, 78 - 24, 0.0f } };
                return render (p, h, 6.5);
            };
            for (const auto* name : { "Two-Step (Classic Kit)", "Meter Maid", "Big Apple" })
            {
                Transport head;
                TestJung p, q, r;
                for (auto* x : { &p, &q, &r })
                {
                    x->transport = nullptr;
                    x->engine.applyPreset (jung::presetIndex (name));
                    x->engine.setSounds ({});   // the kit as eight voices, one drum each (Jung arranges it when it loads it: Arrange.h)
                    const auto* kit = jung::findFactoryKit (jung::factoryPresets()[(size_t) jung::presetIndex (name)].kit);
                    for (int v = 0; v < jung::numVoices; ++v)
                    {
                        const auto d = jung::defaultVoice (v);
                        x->setVoice (v, jung::id::level, d.levelDb);
                        x->setVoice (v, jung::id::pan, d.pan);
                        x->setVoice (v, jung::id::choke, (float) d.chokeGroup);
                        for (const auto& [suffix, value] : kit->voices[(size_t) v].settings)
                            x->setVoice (v, suffix, value);
                        x->engine.getSamples().setSampleSync (v, kit->voices[(size_t) v].sample);
                    }
                    for (int v = 0; v < jung::numVoices; ++v)   // the random pitch of a hit is the voice's own
                        for (int m = 0; m < jung::numModSlots; ++m)
                            if (std::lround (x->get (jung::modParamKey (v, m, jung::id::modSource))) == (int) jung::ModSource::random)
                                x->set (jung::modParamKey (v, m, jung::id::modSource), 0.0f);
                }
                int given = 0;
                for (int v = 0; v < jung::numVoices; ++v)
                {
                    given += q.engine.giveVoiceSounds (v) ? 1 : 0;
                    r.engine.giveVoiceSounds (v);
                    r.engine.takeVoiceSounds (v);
                }
                const auto a = song (p), b = song (q), c = song (r);
                double most = 0.0, back = 0.0, top = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < a.frames(); ++i)
                    {
                        top = std::max (top, (double) std::abs (a.at (ch, i)));
                        most = std::max (most, (double) std::abs (a.at (ch, i) - b.at (ch, i)));
                        back = std::max (back, (double) std::abs (a.at (ch, i) - c.at (ch, i)));
                    }
                note (std::string ("  ") + name + ": " + std::to_string (given) + " voices, difference " + jung::text::fixed (20.0 * std::log10 (std::max (most, 1.0e-9) / top), 1)
                      + " dB, there and back " + jung::text::fixed (20.0 * std::log10 (std::max (back, 1.0e-9) / top), 1) + " dB");
                check (given >= 7 && most < 1.0e-5 * top && back < 1.0e-5 * top, std::string (name) + " sounds the same");
            }
        }
    }
};
SoundsSuite soundsSuite;
} // namespace
