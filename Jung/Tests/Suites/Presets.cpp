// Swing (0.15.0), the factory library's determinism (0.15.1), the presets and their content, and "1st" (0.61.0), ported
// from the old test file (1.1.0). Several of these write the full factory library (Content/FactoryLibrary.h).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/DrumKit.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/SampleNames.h"
#include "../../Source/Samples/SampleLibrary.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"

#include <SampleCore/Audio.h>
#include <SampleCore/Json.h>

#include <functional>
#include <map>
#include <set>
#include <tuple>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)
constexpr int firstTestNote = jung::JungEngine::firstTestNote;
using Trigger = jung::JungEngine::TriggerRecord;

// JUNG_SAMPLE_DIR points at `folder` while this lives, then back to what it was.
struct SampleDirScope
{
    explicit SampleDirScope (const fs::path& folder) : previous (jung::platform::env ("JUNG_SAMPLE_DIR"))
    {
        setenv ("JUNG_SAMPLE_DIR", folder.c_str(), 1);
    }
    ~SampleDirScope() { setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1); }
    std::string previous;
};

samplecore::Audio readAudio (const fs::path& file)
{
    samplecore::Audio a;
    std::string error;
    samplecore::loadAudio (file, a, error);
    return a;
}

// The largest |sample| of every channel in [from, from + count)
float magnitude (const samplecore::Audio& a, int from, int count)
{
    float m = 0.0f;
    for (const auto& ch : a.channels)
        for (int i = std::max (0, from); i < std::min ((int) ch.size(), from + count); ++i)
            m = std::max (m, std::abs (ch[(size_t) i]));
    return m;
}

float channelMagnitude (const samplecore::Audio& a, int ch, int from, int count)
{
    float m = 0.0f;
    if (ch >= a.numChannels())
        return m;
    const auto& c = a.channels[(size_t) ch];
    for (int i = std::max (0, from); i < std::min ((int) c.size(), from + count); ++i)
        m = std::max (m, std::abs (c[(size_t) i]));
    return m;
}

float channelRms (const samplecore::Audio& a, int ch, int from, int count)
{
    if (ch >= a.numChannels())
        return 0.0f;
    const auto& c = a.channels[(size_t) ch];
    double sum = 0.0;
    int k = 0;
    for (int i = std::max (0, from); i < std::min ((int) c.size(), from + count); ++i, ++k)
        sum += (double) c[(size_t) i] * c[(size_t) i];
    return k > 0 ? (float) std::sqrt (sum / k) : 0.0f;
}

std::string relativeWithoutWav (const fs::path& file, const fs::path& root)
{
    auto rel = fs::relative (file, root).generic_string();
    return jung::text::endsWith (rel, ".wav") ? rel.substr (0, rel.size() - 4) : rel;
}

//==============================================================================
// Swing (0.15.0): the SWING knob moves every off-beat 16th later; 50 % = straight, untouched.
struct SwingSuite final : Suite
{
    SwingSuite() : Suite ("Swing", "R2") {}

    // 16th hats (voice 3) over 1 bar, kick on 1 and 3, and 32nd ghosts in beat 4.
    static jung::Groove swingGroove (jung::PatternRole role = jung::PatternRole::breakdown)
    {
        jung::Groove g;
        g.id = "swing";
        g.name = "Swing";
        auto& p = g.patterns[0];
        p.role = role;
        for (int i = 0; i < 16; ++i)
            p.steps.push_back ({ i * 0.25, 2, i % 2 == 0 ? 0.8f : 0.6f, -1, 0, false });
        p.steps.push_back ({ 0.0, 0, 1.0f, -1, 0, false });
        p.steps.push_back ({ 2.0, 0, 1.0f, -1, 0, false });
        for (int i = 0; i < 4; ++i)
            p.steps.push_back ({ 3.0 + i * 0.125, 4, 0.35f, -1, 0, false });
        std::stable_sort (p.steps.begin(), p.steps.end(), [] (const auto& a, const auto& b) { return a.pos < b.pos; });
        return g;
    }

    // At 120 bpm, 48 kHz (24000 samples per beat), from song bar 1. swing < 0: never set.
    static std::vector<Played> play (const jung::Groove& g, float swing, int poly = 0, int style = 0, int blockSize = 0)
    {
        jung::Clock clock;
        clock.prepare (48000.0);
        jung::Launcher launcher;
        launcher.setGroove (&g);
        if (swing >= 0.0f)
            launcher.getPlayer().setSwing (swing);
        launcher.getPlayer().setPolyLevel (poly);
        launcher.getPlayer().setStyleLevel (style);
        return runLauncher (clock, launcher, 2 * 4 * 24000, blockSize,
                            [] (int64_t s) { return playingAt ((double) s / 24000.0, 120.0, 4, 4, true); },
                            { { 0, 60 } }, [] (int64_t) {});
    }

    static std::vector<double> beats (const std::vector<Played>& v, int voice)
    {
        std::vector<double> out;
        for (const auto& e : v)
            if (e.voice == voice)
                out.push_back ((double) e.sample / 24000.0);
        return out;
    }

    void run() override
    {
        section ("50 % is straight: exactly the hits of a player that never heard of swing");
        {
            const auto g = swingGroove();
            const auto a = play (g, -1.0f), b = play (g, 0.5f);
            same ((int) b.size(), (int) a.size());
            bool identical = a.size() == b.size();
            for (size_t i = 0; identical && i < a.size(); ++i)
                identical = a[i].sample == b[i].sample && a[i].voice == b[i].voice && a[i].velocity == b[i].velocity;
            check (identical);
            check (jung::PatternPlayer::isStraight (0.5f) && ! jung::PatternPlayer::isStraight (0.51f));
        }

        section ("Swing moves the off-beat 16ths, leaves the 8ths, and 32nds move in proportion");
        {
            const auto g = swingGroove();
            const auto hats = beats (play (g, 0.66f), 2);
            same ((int) hats.size(), 32);   // 2 bars, every hat still plays
            int onEighth = 0, swung = 0;
            for (double b : hats)
            {
                const double in = std::fmod (b, 0.5);
                onEighth += in < 1.0e-3 ? 1 : 0;
                swung += std::abs (in - 0.33) < 1.0e-3 ? 1 : 0;
            }
            same (onEighth, 16);
            same (swung, 16, "the 16th lands 66 % into its 8th");
            const auto kicks = beats (play (g, 0.66f), 0);
            check (kicks.size() == 4 && std::abs (kicks[1] - 2.0) < 1.0e-6, "the backbone does not move");
            // 32nds at 3, 3.125, 3.25, 3.375 -> 3, 3 + 0.165, 3.33, 3.33 + 0.085
            const auto ghosts = beats (play (g, 0.66f), 4);
            check (ghosts.size() == 8 && std::abs (ghosts[1] - 3.165) < 1.0e-3 && std::abs (ghosts[2] - 3.33) < 1.0e-3
                       && std::abs (ghosts[3] - 3.415) < 1.0e-3,
                   "32nds in proportion, in order");
        }

        section ("Swing is the same at any block size");
        {
            const auto g = swingGroove();
            const auto a = play (g, 0.6f, 0, 0, 512), b = play (g, 0.6f, 0, 0, 1), c = play (g, 0.6f, 0, 0, 0);
            bool identical = a.size() == b.size() && a.size() == c.size();
            for (size_t i = 0; identical && i < a.size(); ++i)
                identical = a[i].sample == b[i].sample && a[i].sample == c[i].sample && a[i].voice == b[i].voice;
            check (identical);
        }

        section ("Rolls are swung after they are built: they stay inside their 8th, in order");
        {
            auto g = swingGroove();
            g.patterns[0].pressure = jung::PressureStyle::rolls;
            g.patterns[0].rollVoices = 1u << 2;   // the hats roll
            const auto hats = beats (play (g, 0.7f, 0, 1), 2);
            same ((int) hats.size(), 64);
            bool ordered = true;
            for (size_t i = 1; i < hats.size(); ++i)
                ordered = ordered && hats[i] > hats[i - 1];
            check (ordered);
        }

        section ("With polyrhythm: breaks keep their tuplet pulse, verse cymbals take the larger swing");
        {
            const auto pulse = beats (play (swingGroove(), 0.7f, 1), 2);
            same (countIn (pulse, 0.0, 4.0), 12, "3 per beat, as without swing");
            const auto verse = swingGroove (jung::PatternRole::verse);
            auto at = [&] (float swing) { return beats (play (verse, swing, 1), 2); };
            check (containsPosition (at (0.5f), 1.0 / 3.0), "straight: the polyrhythm's own triplet swing");
            check (containsPosition (at (0.6f), 1.0 / 3.0), "60 % is less than 2/3: unchanged");
            check (containsPosition (at (0.72f), 0.36), "72 %: the knob wins");
        }

        section ("In the plugin: the parameter swings the pattern, a change waits for the next beat and no hit doubles");
        {
            auto run = [] (float before, float after, double changeAt, int blockSize)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("twostep");   // Chorus 1: 16th hats
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::swing, before);
                std::vector<Trigger> log;
                p.engine.testTriggerLog = &log;
                render (p, { { 0.0, patternKeyVoice + 4 } }, changeAt, blockSize);
                p.set (jung::id::swing, after);
                render (p, {}, 4.0 - changeAt, blockSize, false);   // the key is still held
                p.engine.testTriggerLog = nullptr;
                return hatPositions (log);
            };
            const auto straight = run (0.5f, 0.5f, 1.0, 512);
            check (containsPosition (straight, 0.25) && ! containsPosition (straight, 0.29));
            const auto swung = run (0.58f, 0.58f, 1.0, 512);
            same (swung.size(), straight.size());
            check (containsPosition (swung, 0.29) && containsPosition (swung, 0.5) && ! containsPosition (swung, 0.25), "58 %: 0.25 -> 0.29");
            for (int bs : { 512, 1, 0 })
            {
                // change at beat 2.6 (1.3 s): the rest of beat 3 stays straight, swung from beat 4
                const auto changed = run (0.5f, 0.75f, 1.3, bs);
                same (changed.size(), straight.size(), "every hat once, block size " + std::to_string (bs));
                check (containsPosition (changed, 2.75) && containsPosition (changed, 3.375) && ! containsPosition (changed, 3.25),
                       "block size " + std::to_string (bs));
            }
        }

        section ("The swing is saved with the song");
        {
            TestJung p;
            p.set (jung::id::swing, 0.62f);
            const auto blob = p.saveState();
            TestJung q;
            q.loadState (blob);
            near (q.get (jung::id::swing), 0.62f, 1.0e-4f);
        }
    }
};

//==============================================================================
// The factory library must be the same bytes every time it is written (0.15.1). Buffers that were
// lengthened without clearing kept leftover memory in the last frames of the breaks, so the
// Pushy and Jungle '94 breaks (and, through normalizing, their level) changed from run to run.
struct FactoryLibraryDeterminismSuite final : Suite
{
    FactoryLibraryDeterminismSuite() : Suite ("Factory library is deterministic", "R2") {}

    // Leaves freed blocks of break-buffer sizes full of `value`, so memory reused without
    // clearing shows up as a difference.
    static void poisonHeap (float value)
    {
        std::vector<std::vector<float>> blocks;
        for (int k = 0; k < 48; ++k)
            for (int ch = 0; ch < 2; ++ch)
                blocks.emplace_back ((size_t) (80000 + k * 2000), value);
    }

    static std::map<std::string, std::vector<std::uint8_t>> write (const std::string& name, float poison)
    {
        const auto dir = tempFolder (name);
        poisonHeap (poison);
        std::string log;
        jung::writeFactoryLibrary (dir, log, fs::path (JUNG_IMPORTED_DIR));
        std::map<std::string, std::vector<std::uint8_t>> files;
        for (const auto& f : jung::platform::filesIn (dir, { "*" }, true))
        {
            std::vector<std::uint8_t> data;
            jung::platform::readBytes (f, data);
            files[fs::relative (f, dir).generic_string()] = data;
        }
        return files;
    }

    void run() override
    {
        section ("Written twice over different leftover memory: identical files, and the breaks end in silence");
        const auto a = write ("JungLibDeterminismA", 0.9f);
        const auto b = write ("JungLibDeterminismB", -0.4f);
        check (a.size() > 70, "files: " + std::to_string (a.size()));
        same ((int) b.size(), (int) a.size());
        for (const auto& [path, data] : a)
        {
            const auto it = b.find (path);
            check (it != b.end() && it->second == data, path);
        }

        // The last frames of every break: no leftover values (a break ends quietly).
        const auto dir = tempRoot() / "JungTestsPlain" / "JungLibDeterminismA";
        for (const auto& f : jung::platform::filesIn (dir / "Breaks", { "*.wav" }, false))
        {
            const auto audio = readAudio (f);
            const float end = magnitude (audio, audio.frames() - 8, 8);
            check (end < 0.05f, f.filename().string() + " ends at " + jung::text::fixed (end, 3));
        }

        // 0.16.0: the hats-only Pushy break is the full break without its drums. On beat 2 (the
        // snare) the full break is far louder; the hats keep the full break's level (same gain).
        auto rmsAt = [&] (const std::string& name, double from, double to)
        {
            const auto file = dir / "Breaks" / (name + ".wav");
            const auto audio = readAudio (file);
            check (audio.frames() > 0, name);
            if (audio.frames() == 0)
                return 0.0f;
            const int s0 = (int) (from * audio.rate), n = (int) ((to - from) * audio.rate);
            return channelRms (audio, 0, s0, n);
        };
        const double beat = 60.0 / 180.0;
        const float fullSnare = rmsAt ("Drum Break Funky 1", beat, beat + 0.04);
        const float hatsSnare = rmsAt ("Drum Break Hihat Funky", beat, beat + 0.04);
        check (fullSnare > 4.0f * hatsSnare, "beat 2: full " + jung::text::fixed (fullSnare, 4) + ", hats " + jung::text::fixed (hatsSnare, 4));
        check (hatsSnare > 0.0005f, "the hats are there");
        std::error_code ec;
        fs::remove_all (tempRoot() / "JungTestsPlain" / "JungLibDeterminismA", ec);
        fs::remove_all (tempRoot() / "JungTestsPlain" / "JungLibDeterminismB", ec);
    }
};

//==============================================================================
struct PresetSuite final : Suite
{
    PresetSuite() : Suite ("Presets", "R2") {}

    void run() override
    {
        section ("Presets are the plugin's programs; 0 is Pushy");
        {
            TestJung p;
            same (p.engine.numPrograms(), (int) jung::factoryPresets().size());
            same (p.engine.programName (0), std::string ("Flats Push"));
            same (p.engine.currentProgram(), 0);
            same (p.engine.getGrooves().getId(), std::string ("pushy"));
            same (jung::presetIndex ("no such preset"), -1);
            // the order the user asked for (0.12.0); n = the number of presets with the five
            // presets of the private pack before it (1.7.0: only the owner's builds have them)
            const int og = 5;   // 1.7.1: the five Jungle OG presets come with their add-on pack only
            const int n = (int) jung::factoryPresets().size() + og;
            const int localPresets = JUNG_LOCAL_PRESETS ? 2 : 0;       // 1.5.4: Produce and Pushy, only in the owner's builds
            same (jung::presetIndex ("Amino Jungle (Acoustic Kit)"), 1);
            same (jung::presetIndex ("Two-Step (Classic Kit)"), 2);
            same (jung::presetIndex ("Shuffle Jungle"), n - 15 - localPresets);
            same (jung::presetIndex ("Wobble Dubstep (Synth)"), n - 14 - localPresets, "0.33.0: the dubstep presets are appended");
            same (jung::presetIndex ("Riddim Dubstep (Synth)"), n - 13 - localPresets);
            same (jung::presetIndex ("Fretless Fusion"), n - 12 - localPresets, "0.53.0: appended");
            same (jung::presetIndex ("Big Apple"), n - 11 - localPresets, "0.55.0: appended");
            same (jung::presetIndex ("Tower of Shower"), n - 10 - localPresets);
            same (jung::presetIndex ("Brand New Bag"), n - 9 - localPresets, "0.66.0: appended");
            same (jung::presetIndex ("Meter Maid"), n - 8 - localPresets);
            same (jung::presetIndex ("Cool Cat"), n - 7 - localPresets, "0.85.0: appended");
#if JUNG_LOCAL_PRESETS
            same (jung::presetIndex ("Produce"), n - 8, "0.97.0: appended");
            same (jung::presetIndex ("Pushy"), n - 7, "0.100.0: appended");
#else
            check (jung::presetIndex ("Produce") < 0 && jung::presetIndex ("Pushy") < 0, "1.5.4: not in the downloads");
#endif
            same (jung::presetIndex ("Specta Funk"), n - 6, "0.105.0: appended");
            same (jung::presetIndex ("P34"), -1, "0.25.0: P34 and P54 are gone (every Groove has 3/4, 5/4, 7/4)");
            same (jung::presetIndex ("P54"), -1);
            for (const auto& pr : jung::factoryPresets())
                check (jung::findFactoryGroove (pr.groove) != nullptr, std::string ("groove of ") + pr.name);
        }

        section ("Swing (0.15.0): the presets from before stay straight, the two swung ones are swung");
        {
            TestJung p;
            for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            {
                p.engine.selectProgram (i);
                const std::string name (jung::factoryPresets()[(size_t) i].name);
                const bool swung = name == "Jazzstep (Acoustic Kit)" || name == "Shuffle Jungle" || name == "Big Apple"
                                   || name == "Meter Maid" || name == "Specta Funk";   // 0.55.0: Big Apple swings 56 %; 0.66.0: Meter Maid 56 %; 0.105.0: Specta Funk 54 %
                if (swung)
                    check (p.get (jung::id::swing) > 0.535f, name);   // 0.105.0: Specta Funk's light 54 %
                else
                    check (p.get (jung::id::swing) == 0.5f, name + " is straight");
            }
            check (jung::presetIndex ("Jazzstep (Acoustic Kit)") >= 0 && jung::presetIndex ("Shuffle Jungle") >= 0);
            p.engine.selectProgram (jung::presetIndex ("Shuffle Jungle"));
            p.engine.selectProgram (jung::presetIndex ("Flats Push"));
            check (p.get (jung::id::swing) == 0.5f, "a preset resets the swing");
        }

        section ("A song remembers its preset by name (the list may grow in the middle)");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Jazzstep (Acoustic Kit)"));
            const auto blob = p.saveState();
            auto tree = jung::xml::fromBinary (blob.data(), blob.size());
            check (tree.has_value());
            if (tree.has_value())
            {
                same (tree->get (jung::state::presetNameAttr), std::string ("Jazzstep (Acoustic Kit)"));
                auto moved = *tree;
                moved.set (jung::state::presetAttr, 3);   // an older number for it
                TestJung q;
                q.loadState (jung::xml::toBinary (moved));
                same (q.engine.currentProgram(), jung::presetIndex ("Jazzstep (Acoustic Kit)"), "the name wins over the number");
                auto& attrs = moved.attributes;   // a song from before 0.15.0: no presetName
                attrs.erase (std::remove_if (attrs.begin(), attrs.end(), [] (const auto& a) { return a.first == jung::state::presetNameAttr; }),
                             attrs.end());
                TestJung r;
                r.loadState (jung::xml::toBinary (moved));
                same (r.engine.currentProgram(), 3);
            }
        }

        section ("Choosing a program sets its Groove and kit, and the song remembers it");
        {
            TestJung p;   // test library: no factory samples -> sample voices fall back to synth
            p.setVoice (2, jung::id::level, 3.0f);
            const int synthTwoStep = jung::presetIndex ("Two-Step (Synth Kit)");
            p.engine.selectProgram (synthTwoStep);
            same (p.engine.currentProgram(), synthTwoStep);
            same (p.engine.getGrooves().getId(), std::string ("twostep"));
            same (p.getVoice (0, jung::id::mode), 0.0f);
            same (p.getVoice (2, jung::id::level), -10.0f, "settings reset first, then the preset's");

            const auto blob = p.saveState();
            TestJung q;
            q.loadState (blob);
            same (q.engine.currentProgram(), synthTwoStep);
            same (q.engine.getGrooves().getId(), std::string ("twostep"));
        }

        section ("Pushy: its Groove has a 32nd-note grid (machine-gun snare edits)");
        {
            const auto& list = jung::factoryPresets();
            same (std::string (list[0].name), std::string ("Flats Push"));
            same (std::string (list[0].groove), std::string ("pushy"));
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                const auto& p = g->patterns[9];   // "Edit - Machine-Gun Snare" (pattern 10 since 1.10.3)
                std::vector<double> snare;
                for (const auto& st : p.steps)
                    if (st.voice == 1 && st.layer == 0)
                        snare.push_back (st.pos);
                int thirtySeconds = 0;
                for (size_t i = 1; i < snare.size(); ++i)
                    thirtySeconds += std::abs (snare[i] - snare[i - 1] - 0.125) < 1.0e-9 ? 1 : 0;
                check (thirtySeconds >= 6, "consecutive 32nds: " + std::to_string (thirtySeconds));
            }
        }

        section ("0.16.0: the Pushy Grooves play the break's kicks, snares and ghosts on the kit voices");
        {
            // The Pushy kit's voice 8 is the break's hats only; its drums are on voices 1, 2, 5.
            const auto* kit = jung::findFactoryKit ("pushy");
            check (kit != nullptr);
            if (kit != nullptr)
                same (std::string (kit->voices[7].sample), std::string ("factory:Breaks/Drum Break Hihat Funky 2"));

            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                // Pattern 1 "Theme - Break": the break's backbeat snares (beats 2 and 4 of both bars),
                // its ghosts and its offbeat kicks are now kit hits.
                const auto& p = g->patterns[0];
                auto has = [&] (int voice, double pos)
                {
                    for (const auto& st : p.steps)
                        if (st.layer == 0 && st.voice == voice && std::abs (st.pos - pos) < 1.0e-9)
                            return true;
                    return false;
                };
                for (double beat : { 1.0, 3.0, 5.0, 7.0 })
                    check (has (1, beat), "snare at " + jung::text::fixed (beat, 0));
                check (has (4, 0.5), "ghost at 0.5");
                check (has (0, 1.75), "the break's kick at 1.75");
            }
            // Every Pushy pattern that plays the break also plays kit snares, in every meter.
            const auto gg = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, error);
            check (gg != nullptr, error);
            for (int set = -1; gg != nullptr && set < (int) gg->otherMeters.size(); ++set)
            {
                const auto id = "pushy " + std::to_string (gg->patternSet (set)[0].numerator) + "/4";
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    bool chops = false, snares = false;
                    for (const auto& st : gg->patternSet (set)[(size_t) i].steps)
                        if (st.layer == 0)
                        {
                            chops = chops || st.voice == 7;
                            snares = snares || st.voice == 1 || st.voice == 4;
                        }
                    check (! chops || snares, id + " pattern " + std::to_string (i + 1));
                }
            }
        }

        section ("Pressure adds kicks and snares to every Classic Jungle and Pushy pattern, off the backbeats");
        {
            for (const char* grooveId : { "classic-jungle", "pushy" })
            {
                std::string error;
                const auto g = jung::parseGroove (jung::findFactoryGroove (grooveId)->json, error);
                check (g != nullptr, error);
                if (g == nullptr)
                    continue;
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                    for (int i = 0; i < jung::numPatterns; ++i)
                    {
                        const auto& p = g->patternSet (set)[(size_t) i];
                        const auto id = std::string (grooveId) + " " + std::to_string (p.numerator) + "/4";
                        int kicks[3] {}, snares[3] {};
                        std::vector<double> backbeats;
                        for (const auto& st : p.steps)
                        {
                            if (st.voice == 0) ++kicks[st.layer];
                            if (st.voice == 1 || st.voice == 5) ++snares[st.layer];
                            if (st.layer == 0 && st.voice == 1 && st.velocity >= 0.8f
                                && std::abs (st.pos - std::round (st.pos)) < 1.0e-9)
                                backbeats.push_back (st.pos);
                        }
                        const auto name = id + " pattern " + std::to_string (i + 1);
                        check (kicks[1] + snares[1] > 0, name + ": level 1 adds kicks or snares");
                        check (snares[1] + snares[2] > 0, name + ": pressure adds snares");
                        for (const auto& st : p.steps)
                            if (st.layer == 1 && (st.voice == 0 || st.voice == 1))
                                for (double b : backbeats)
                                    check (std::abs (st.pos - b) > 0.25 + 1.0e-9 || std::abs (st.pos - b) < 1.0e-9,
                                           name + ": a level-1 hit crowds the backbeat at " + jung::text::fixed (b, 2));
                    }
            }
        }

        section ("0.25.0: every preset's Groove has 4/4, 3/4, 5/4 and 7/4 versions; PLAY AT shows the tempo");
        {
            TestJung p;
            for (const auto& pr : jung::factoryPresets())
            {
                std::string error;
                const auto g = jung::parseGroove (jung::findFactoryGroove (pr.groove)->json, error);
                check (g != nullptr, error);
                if (g == nullptr)
                    continue;
                for (int num : { 4, 3, 5, 7 })
                {
                    const int set = g->meterSetFor (num, 4);
                    check (num == 4 ? set == -1 : set >= 0, std::string (pr.name) + " has " + std::to_string (num) + "/4");
                    for (const auto& pat : g->patternSet (set))
                    {
                        same (pat.barLength(), (double) num);
                        check (! pat.steps.empty(), std::string (pr.name) + " " + std::to_string (num) + "/4 " + pat.name);
                    }
                }
            }
            p.engine.selectProgram (jung::presetIndex ("Flats Push"));
            same (p.engine.getGrooves().getTempo().bpm, 180.0);
            p.engine.selectProgram (jung::presetIndex ("Classic Jungle"));
            same (p.engine.getGrooves().getTempo().bpm, 166.0);
        }

        section ("Without the imported kits installed, presets use their fallback samples");
        {
            const auto lib = tempFolder ("JungFactoryLibraryNoImports");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log) > 30, log);
            check (! fs::exists (lib / "Pushy") && ! fs::exists (lib / "Acoustic"));
            {
                SampleDirScope dir (lib);
                TestJung p;
                p.engine.selectProgram (jung::presetIndex ("Classic Jungle"));
                same (p.engine.getSamples().getSampleId (0), std::string ("factory:Jungle94/Drum Kick Lo-Fi"));
                same (p.engine.getSamples().getSampleId (7), std::string ("factory:Breaks/Drum Break Jungle 5"));
                same (p.getVoice (0, jung::id::mode), 1.0f);
                p.engine.selectProgram (jung::presetIndex ("Flats Push"));
                check (partPlays (p, 1, "factory:Classic/Drum Snare Classic"), "the Classic snare");
                check (partPlays (p, 3, "factory:Classic/Drum Hihat Open Pedal Classic"), "the Classic open hi-hat and pedal");
            }
            std::error_code ec;
            fs::remove_all (lib, ec);
        }

        section ("Sample names (0.47.0): Instrument Type Character [Number]; old ids translate; old songs load the new files");
        {
            const auto lib = tempFolder ("JungNamesLibrary");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
            int n = 0;
            const auto* table = jung::legacySampleNames (n);
            same (n, 99);   // 1.5.4: + 4 renamed basses; 1.2.0: + 9 removed basses mapped to replacements; 0.67.0: + the two 0.66.0 basses, replaced by the owner's; 0.91.0: + 4 "Fretless Flats"
            std::set<std::string> targets, olds;
            for (int i = 0; i < n; ++i)
            {
                const std::string oldPath (table[i].first), newPath (table[i].second);
                targets.insert (newPath);
                olds.insert (oldPath);
                check (fs::is_regular_file (lib / (newPath + ".wav")), "written: " + newPath);
                check (! fs::exists (lib / (oldPath + ".wav")), "old name gone: " + oldPath);
                same (jung::currentSampleId ("factory:" + oldPath), "factory:" + newPath);
                same (jung::currentSampleId ("factory:" + newPath), "factory:" + newPath, "a new id stays");
            }
            same ((int) olds.size(), n, "every old name listed once (0.91.0: a sample renamed twice has two old names)");
            int files = 0, pairs = 0, newer = 0, newerInTable = 0;
            for (const auto& f : jung::platform::filesIn (lib, { "*.wav" }, true))
            {
                ++files;
                // 0.91.0: a newer file may also be a rename's target (the "Fretless Flats" renames)
                const bool inTable = targets.count (relativeWithoutWav (f, lib)) == 1;
                const auto name = f.stem().string();
                const auto folder = f.parent_path().filename().string();
                check (jung::text::startsWith (name, "Drum ") || jung::text::startsWith (name, "Bass "), name);
                if (jung::text::startsWith (name, "Drum Hihat Open Pedal ") || jung::text::startsWith (name, "Drum Hihat Foot "))   // 1.12.0: the pedal alone too
                    ++pairs;   // 0.48.0: new files, not renamed ones
                else if (folder == "Produce"
                         || folder == "BigApple" || folder == "Tower"
                         || folder == "BrandNewBag" || folder == "MeterMaid" || folder == "CoolCat"   // 0.86.0
                         || name == "Bass Upright Jazz" || jung::text::startsWith (name, "Bass Jazzbang AmpSim")   // 1.2.0: 7 basses no longer built
                         || name == "Bass Fretless Flats Multi Steady"   // (0.67.0: Precious / Jazz Fingers are table targets)
                         || name == "Drum Break Two-Step 3" || name == "Drum Break Halftime 3" || name == "Drum Break Jungle 6"
                         || name == "Drum Break Jungle 7" || name == "Drum Break Jazzstep" || name == "Drum Break Hihat Funky 2"   // 0.81.0
                         || name == "Drum Break Cool Cat"   // 0.85.0
                         || name == "Bass Fretless Flats Extra"   // 0.90.0 (0.91.0: Flats)
                         || name == "Bass Fretless Bridge"   // 0.95.0
                         || name == "Drum Break Hihat Funky 3"   // 0.100.0
                         || name == "Drum Break Jungle 6 Kick" || name == "Drum Break Jungle 6 Snare" || name == "Drum Break Jungle 6 Hats"   // 0.108.0: its stems
                         || name == "Bass Specta")   // 0.105.0
                {
                    ++newer;   // 0.53.0 / 0.55.0: new files, named in the scheme from the start
                    newerInTable += inTable ? 1 : 0;
                }
                else
                    check (inTable, "in the table: " + name);
            }
            same (pairs, 20);   // 0.55.0: + Big Apple, Tower of Shower; 0.66.0: + Brand New Bag, Meter Maid
            check (newer >= 8 + 4 * 8 + 2 + 4, "the Produce, Big Apple and Tower of Shower kits, their basses, the fretless multi-sample (0.63.0)");
            same (files, (int) targets.size() - newerInTable + pairs + newer, "every file once: a rename's target, a pair or a newer file");
            // (0.54.0's check of the downloaded fretless's plucks went with that sample, 1.2.0)
            same (jung::currentSampleId ("factory:Test/Sine_48k"), std::string ("factory:Test/Sine_48k"));
            same (jung::currentSampleId ("user:Pushy/Kick"), std::string ("user:Pushy/Kick"));

            // A song saved before 0.47.0 (old ids) loads the renamed files and saves the new ids.
            {
                SampleDirScope dir (lib);
                TestJung a;
                a.engine.selectProgram (jung::presetIndex ("Flats Push"));
                a.engine.setSounds ({});   // such a song has one sample in each voice
                for (int v = 0; v < jung::numVoices; ++v)
                    a.engine.getSamples().setSampleSync (v, jung::findFactoryKit ("pushy")->voices[(size_t) v].sample);
                const auto blob = a.saveState();
                auto xml = jung::xml::fromBinary (blob.data(), blob.size());
                check (xml.has_value());
                int replaced = 0;
                std::function<void (jung::xml::Element&)> toOld = [&] (jung::xml::Element& e)
                {
                    if (e.has ("sample"))
                        for (int i = 0; i < n; ++i)
                            if (e.get ("sample") == std::string ("factory:") + table[i].second)
                            {
                                e.set ("sample", std::string ("factory:") + table[i].first);
                                ++replaced;
                                break;
                            }
                    for (auto& c : e.children)
                        toOld (c);
                };
                if (xml.has_value())
                    toOld (*xml);
                check (replaced >= 6, "voices written with old ids (voice 4's open+pedal file is new in 0.48.0; 0.63.0: the bass's multi-sample, 0.81.0: voice 8's straight hats break have no old name): " + std::to_string (replaced));
                TestJung b;
                if (xml.has_value())
                    b.loadState (jung::xml::toBinary (*xml));
                for (int v = 0; v < jung::numVoices; ++v)
                {
                    same (b.engine.getSamples().getSampleId (v), a.engine.getSamples().getSampleId (v));
                    if (! a.engine.getSamples().getSampleId (v).empty())
                        check (b.engine.getSamples().getStatus (v) == jung::SampleManager::Status::ok);
                }
                same (b.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), a.engine.getSamples().getSampleId (jung::SampleManager::bassSlot));
                check (b.engine.getLoadReport().empty(), b.engine.getLoadReport());
            }
            std::error_code ec;
            fs::remove_all (lib, ec);
        }

        section ("Pedal hi-hat (0.48.0): open + pedal files, zone 1 = the open hat exactly; Pushy's pedal steps; synth pedal");
        {
            const auto lib = tempFolder ("JungPedalLibrary");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
            jung::SampleLibrary library (lib);
            const char* kits[][2] { { "Classic/Drum Hihat Open Classic", "Classic/Drum Hihat Open Pedal Classic" },
                                    { "Jungle94/Drum Hihat Open Lo-Fi", "Jungle94/Drum Hihat Open Pedal Lo-Fi" },
                                    { "Acoustic/Drum Hihat Open Acoustic", "Acoustic/Drum Hihat Open Pedal Acoustic" },
                                    { "Jungle94_Acoustic/Drum Hihat Open Jungle", "Jungle94_Acoustic/Drum Hihat Open Pedal Jungle" },
                                    { "Pushy/Drum Hihat Open Funky", "Pushy/Drum Hihat Open Pedal Funky" } };
            for (const auto& k : kits)
            {
                const auto open = readAudio (lib / (std::string (k[0]) + ".wav"));
                const auto pair = readAudio (lib / (std::string (k[1]) + ".wav"));
                const auto info = library.find (std::string ("factory:") + k[1]);
                check (info.has_value() && info->markers.size() == 2, k[1]);
                if (! info.has_value() || info->markers.size() != 2 || open.frames() == 0 || pair.frames() == 0)
                    continue;
                const int split = info->markers[1];
                same (split, open.frames(), "zone 1 is the open hat's length");
                float diff = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto& pc = pair.channels[(size_t) std::min (ch, pair.numChannels() - 1)];
                    const auto& oc = open.channels[(size_t) std::min (ch, open.numChannels() - 1)];
                    for (int i = 0; i < split; ++i)
                        diff = std::max (diff, std::abs (pc[(size_t) i] - oc[(size_t) i]));
                }
                same (diff, 0.0f, std::string (k[1]) + ": zone 1 = the open hat, sample for sample");
                const float openPeak = magnitude (pair, 0, split), pedalPeak = magnitude (pair, split, pair.frames() - split);
                const float pedalPeak0 = channelMagnitude (pair, 0, split, pair.frames() - split);
                int lastLoud = split;   // the chink itself: until it falls 30 dB below its peak (the room tail after it is quiet)
                for (int i = split; i < pair.frames(); ++i)
                    if (std::abs (pair.channels[0][(size_t) i]) > pedalPeak0 * 0.0316f)
                        lastLoud = i;
                const float pedalSeconds = (float) (lastLoud - split) / 44100.0f;
                note (std::string ("  ") + k[1] + ": pedal " + jung::text::fixed (decibels (pedalPeak / openPeak), 1) + " dB, "
                      + jung::text::fixed (pedalSeconds * 1000.0f, 0) + " ms");
                near (decibels (pedalPeak / openPeak), -6.0f, 0.5f);
                {   // 1.12.0: the pedal's own file is zone 2, sample for sample
                    const auto foot = readAudio (lib / (jung::openAndFoot (k[1])[1] + ".wav"));
                    same (foot.frames(), pair.frames() - split, "the pedal alone: its length");
                    float off = 0.0f;
                    for (int ch = 0; ch < std::min (foot.numChannels(), pair.numChannels()); ++ch)
                        for (int i = 0; i < foot.frames() && split + i < pair.frames(); ++i)
                            off = std::max (off, std::abs (foot.channels[(size_t) ch][(size_t) i] - pair.channels[(size_t) ch][(size_t) (split + i)]));
                    same (off, 0.0f, "the pedal alone = zone 2");
                }
                check (pedalSeconds > 0.01f && pedalSeconds < 0.25f, std::string (k[1]) + ": a short chink (to -30 dB)");
            }

            // Pushy plays its pedal steps (voice 4, slice 1) and its open hats (slice 0), in every meter.
            {
                SampleDirScope dir (lib);
                for (int num : { 4, 3, 5, 7 })
                {
                    Transport head;
                    head.bpm = 180.0;
                    head.numerator = num;
                    TestJung p;
                    p.transport = &head;
                    p.setLayout (false);
                    p.engine.selectProgram (jung::presetIndex ("Flats Push"));
                    p.set (jung::id::varAmount, 0.0f);
                    check (partPlays (p, 3, "factory:Pushy/Drum Hihat Open Pedal Funky"));
                    std::vector<Trigger> trig;
                    p.engine.testTriggerLog = &trig;
                    render (p, { { 0.0, patternKeyVoice + 4 } }, 4 * num * 60.0 / 180.0);   // Theme - Ride (pattern 5 since 0.50.0), 4 bars
                    p.engine.testTriggerLog = nullptr;
                    int pedals = 0, opens = 0;
                    for (const auto& r : trig)
                        if (r.voice == 3)
                            (r.slice == 1 ? pedals : opens) += 1;
                    note ("  Pushy Theme - Ride in " + std::to_string (num) + "/4, 4 bars: " + std::to_string (pedals) + " pedal, "
                          + std::to_string (opens) + " open");
                    check (pedals >= 4 && opens >= 2);
                }
            }
            std::error_code ec;
            fs::remove_all (lib, ec);

            // A synth open hat asked for the pedal (zone 2) plays short and quieter; other voices ignore it.
            auto synthHit = [] (int voice, int slice)
            {
                jung::DrumKit kit;
                kit.prepare (44100.0);
                jung::KitSettings ks;
                for (int v = 0; v < jung::numVoices; ++v)
                {
                    ks[(size_t) v] = jung::defaultVoice (v);
                    ks[(size_t) v].mode = jung::VoiceMode::synth;
                }
                kit.setSettings (ks);
                kit.trigger (voice, 1.0f, slice, jung::Timeline {});
                Audio out (2, 44100);
                kit.renderVoice (voice, out.channel (0), out.channel (1), out.frames(), jung::Timeline {});
                return out;
            };
            auto lengthMs = [] (const Audio& b)
            {
                const float pk = b.peak (0, 0, b.frames());
                int last = 0;
                for (int i = 0; i < b.frames(); ++i)
                    if (std::abs (b.at (0, i)) > pk * 0.01f)
                        last = i;
                return 1000.0f * (float) last / 44100.0f;
            };
            const auto open = synthHit (3, 0), pedal = synthHit (3, 1);
            const double openRms = open.rms (0, 0, 2205), pedalRms = pedal.rms (0, 0, 2205);
            note ("  synth open hat " + jung::text::fixed (lengthMs (open), 0) + " ms, pedal " + jung::text::fixed (lengthMs (pedal), 0) + " ms, "
                  + jung::text::fixed (decibels ((float) (pedalRms / openRms)), 1) + " dB");
            check (lengthMs (pedal) < lengthMs (open) * 0.3f);
            check (pedalRms < openRms * 0.7);
            const auto closedA = synthHit (2, 0), closedB = synthHit (2, 1);
            float d = 0.0f;
            for (int i = 0; i < closedA.frames(); ++i)
                d = std::max (d, std::abs (closedA.at (0, i) - closedB.at (0, i)));
            same (d, 0.0f, "the closed hat (voice 3) ignores a slice in synth mode");
        }

        section ("Pedal hi-hat in the factory Grooves (0.49.0): sparing, only in the chosen patterns, every meter");
        {
            // pattern numbers (1-based) that may hold pedals; Rollers has none (its hats are closed by the sticks on every 16th)
            const std::map<std::string, std::set<int>> allowed {
                { "pushy", { 1, 2, 3, 4, 5, 6, 7, 8, 12 } },   // 0.105.0: open hats closed by the pedal in verses 1, 3, 4 and choruses 6, 7
                { "classic-jungle", { 8 } }, { "jungle", { 6, 8 } }, { "twostep", { 8 } },   // (0.107.0: these were hidden in the comment above since 0.105.0)
                { "halftime", { 8 } }, { "dubstep", { 8 } }, { "riddim", { 8 } }, { "rollers", {} },
                { "produce", { 5, 7, 8, 9, 12 } },   // 0.53.0: pedals on the backbeats under the ride, and the stops
                { "bigapple", { 5, 7, 8, 11, 12 } }, { "tower", { 5, 7, 8, 11, 12 } },   // 0.55.0: the same idea
                { "brandnewbag", { 2, 5, 11, 12 } }, { "metermaid", { 1, 5, 7, 12 } },   // 0.66.0
                { "coolcat", { 7, 8, 12 } },   // 0.85.0; 0.88.0: + 8 (Chorus 4)
#if JUNG_LOCAL_PRESETS
                { "produce2", { 1, 2, 3, 4, 5, 7, 8 } }, { "pushy2", { 3, 8 } },
#endif
                { "spector", { 1, 2, 5, 7, 11, 12 } },   // 0.97.0; 0.105.0: Specta Funk
            };
            for (const auto& [id, pats] : allowed)
            {
                std::string error;
                const auto* factory = jung::findFactoryGroove (id);
                check (factory != nullptr, id);
                if (factory == nullptr)
                    continue;
                const auto g = jung::parseGroove (factory->json, error);
                check (g != nullptr, error);
                if (g == nullptr)
                    continue;
                int total = 0;
                for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                    for (int pi = 0; pi < jung::numPatterns; ++pi)
                    {
                        int pedals = 0;
                        for (const auto& st : g->patternSet (set)[(size_t) pi].steps)
                            if (st.voice == 3 && st.slice == 1)
                                ++pedals;
                            else if (st.voice == 3)
                                check (st.slice <= 0, id + ": voice 4 plays only open (0) or pedal (1)");
                        if (pedals > 0)
                            check (pats.count (pi + 1) == 1, id + " pattern " + std::to_string (pi + 1) + " has pedals");
                        total += pedals;
                    }
                note ("  " + id + ": " + std::to_string (total) + " pedal steps in all meters");
                check (pats.empty() ? total == 0 : total > 0, id);
            }
        }

        section ("Pushy's order (0.50.0): ride patterns are the choruses; the breaks end with hi-hat barks; a verse ends open -> pedal");
        {
            std::string error;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, error);
            check (g != nullptr, error);
            const char* order[] { "Theme - Break", "Theme - Kit", "Theme - Kit + Break", "Edit - Kick Scatter",
                                  "Theme - Ride", "Phrase - 4 Bars + Fill", "Phrase - Break + Ride", "Ride Fusion",
                                  "Edit - Stutter Break", "Edit - Machine-Gun Snare", "Edit - Reverse Order", "Double-Time Rush" };
            for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
            {
                const auto& ps = g->patternSet (set);
                for (int i = 0; i < jung::numPatterns; ++i)
                {
                    const auto& p = ps[(size_t) i];
                    same (std::string (p.name), std::string (order[i]));
                    // rides in the pattern's first bar (base layer): the choruses have one on every beat, the verses don't
                    const double barQ = p.barLength();
                    const jung::BeatGrid grid (p);   // (7/8: 2 + 3 + 2 eighths, 5/8: 3 + 2)
                    std::set<int> rideBeats;
                    for (const auto& st : p.steps)
                        if (st.voice == 6 && st.layer == 0 && st.pos < barQ - 1.0e-9 && grid.onBeat (st.pos))
                            rideBeats.insert (grid.beatAt (st.pos));
                    const bool ridesEveryBeat = (int) rideBeats.size() == grid.count;
                    if (i >= 4 && i < 8)
                        check (ridesEveryBeat, std::string ("chorus with a ride on every beat: ") + order[i]);
                    if (i < 4)
                        check (! ridesEveryBeat, std::string ("verse without a ride on every beat: ") + order[i]);
                }
                int barks = 0, kitPedal = 0;
                for (const auto& st : ps[11].steps)
                    barks += st.voice == 3 && st.slice == 1 ? 1 : 0;
                for (const auto& st : ps[1].steps)
                    kitPedal += st.voice == 3 && st.slice == 1 ? 1 : 0;
                check (barks >= 1, "Double-Time Rush: hi-hat barks (one per bar in 3/4, two in 4/4)");
                check (kitPedal >= 1, "Theme - Kit: open hat closed by the pedal at the end of the cycle");
            }
        }

        section ("No 1-bar verses or choruses (0.52.0): the former ones are 4 bars, bars 1-3 alike, bar 4 slightly varied");
        {
            for (const auto& f : jung::factoryGrooves())
            {
                std::string error;
                const auto g = jung::parseGroove (f.json, error);
                for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
                    for (int i = 0; i < 8; ++i)
                    {
                        const auto& p = g->patternSet (set)[(size_t) i];
                        check (p.bars >= 2, f.id + " " + p.name + " is longer than 1 bar");
                        const bool former = (f.id == "twostep" || f.id == "halftime" || f.id == "rollers") && (i == 0 || i == 4);
                        if (! former)
                            continue;
                        same (p.bars, 4);
                        const double bar = p.barLength();
                        auto barHits = [&] (int b)
                        {
                            std::vector<std::tuple<double, int, float, int, int>> hits;
                            for (const auto& st : p.steps)
                                if (st.pos >= b * bar - 1.0e-9 && st.pos < (b + 1) * bar - 1.0e-9)
                                    hits.emplace_back (std::round ((st.pos - b * bar) * 1000.0) / 1000.0, st.voice,
                                                       st.voice == 2 || st.voice == 3 || st.voice == 6 ? 0.0f : st.velocity, st.slice, st.layer);   // 1.10.2: the hats' and rides' strengths vary
                            return hits;
                        };
                        check (barHits (1) == barHits (0) && barHits (2) == barHits (0), f.id + " " + p.name + ": bars 1-3 alike");
                        const auto b0 = barHits (0), b3 = barHits (3);
                        int diff = 0;
                        for (const auto& h : b3)
                            diff += std::find (b0.begin(), b0.end(), h) == b0.end() ? 1 : 0;
                        check (diff >= 1 && diff <= 4, f.id + " " + p.name + ": bar 4 differs slightly (" + std::to_string (diff) + ")");
                    }
            }
        }

        section ("With the factory library: every preset loads all its samples and plays clean");
        {
            const auto lib = tempFolder ("JungFactoryLibrary");
            std::string log;
            jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR));
            // 0.107.0: the Jungle OG pack, when its downloaded breaks are on this Mac (they are not in git)
            const auto ogOriginals = fs::path (JUNG_IMPORTED_DIR).parent_path() / "JungleOG" / "originals";
            const bool havePack = fs::is_directory (ogOriginals) && jung::writeJungleOGPack (ogOriginals, lib, log) > 0;
            SampleDirScope dir (lib);
            for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            {
                const auto& pr = jung::factoryPresets()[(size_t) i];
                Transport head;
                std::string error;
                const auto groove = jung::parseGroove (jung::findFactoryGroove (pr.groove)->json, error);
                head.bpm = groove != nullptr ? groove->bpm : 170.0;   // each Groove at its own tempo and meter
                head.numerator = groove != nullptr ? groove->patterns[0].numerator : 4;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectProgram (i);
                for (int v = 0; v < jung::numVoices; ++v)
                    if (jung::findFactoryKit (pr.kit)->voices[(size_t) v].sample != nullptr)
                    {
                        const auto& vp = jung::findFactoryKit (pr.kit)->voices[(size_t) v];
                        const bool pack = jung::text::startsWith (vp.sample, "factory:JungleOG/");
                        check (partPlays (p, v, pack && ! havePack ? vp.fallback : vp.sample), std::string (pr.name) + " part " + std::to_string (v + 1)
                               + (pack && ! havePack ? ": the pack is missing: its fallback" : ": its sample, not the fallback"));
                    }
                if (const auto bass = jung::factoryBassKitPreset (*jung::findFactoryBassKit (pr.bassKit)); bass.sample != nullptr)   // 0.53.0: the kit's own bass sample, too (0.113.0: the preset's bass kit)
                {
                    same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string (bass.sample), std::string (pr.name) + " bass, not the fallback");
                    check (p.engine.getSamples().getStatus (jung::SampleManager::bassSlot) == jung::SampleManager::Status::ok);
                }
                {   // a dump of everything the preset set (to compare across refactors)
                    std::vector<std::string> lines;
                    const auto& table = jung::params::table();
                    for (size_t k = 0; k < table.size(); ++k)
                        lines.push_back (table[k].id + "=" + jung::text::fixed (p.params.normalised ((int) k), 6));
                    for (int v = 0; v < jung::numVoices; ++v)
                        lines.push_back ("sample" + std::to_string (v) + "=" + p.engine.getSamples().getSampleId (v));
                    lines.push_back ("groove=" + p.engine.getGrooves().getId());
                    std::sort (lines.begin(), lines.end());
                    if (! outputFolder().empty())
                    {
                        std::error_code ec;
                        fs::create_directories (outputFolder() / "presets", ec);
                        jung::platform::writeText (outputFolder() / "presets" / (std::to_string (i) + "_state.txt"), jung::text::join (lines, "\n"));
                    }
                }
                const double bar = head.numerator * 60.0 / head.bpm;
                p.set (jung::id::varFills, 1.0f);   // 1.10.0
                std::vector<Hit> keys { { 0.0, 40 - firstTestNote } };   // each pattern for 4 bars: as written, polyrhythm, extra polyrhythm, the same with a fill (and the bass on E, 0.29.0)
                for (int k = 0; k < jung::numPatterns; ++k)
                {
                    keys.push_back ({ k * 4 * bar, patternKeyVoice + k });
                    keys.push_back ({ k * 4 * bar + bar - 0.15, 0, 1.0f, 76 });        // level 1 (0.6, LEVEL 1 at 40 %) by bar 2
                    keys.push_back ({ k * 4 * bar + 2 * bar - 0.15, 0, 1.0f, 127 });
                    keys.push_back ({ k * 4 * bar + 3.9 * bar, 0, 1.0f, 0 });
                }
                const auto out = render (p, keys, jung::numPatterns * 4 * bar + 1.0);
                const float pk = peak (out, 0, 2);
                check (allFinite (out) && pk < 1.0f && pk > 0.05f, std::string (pr.name) + " peak " + jung::text::fixed (pk, 3));
                note ("  " + std::string (pr.name) + ": peak " + jung::text::fixed (pk, 3));
                {   // 0.29.0: the bass against the kick (Multi: the kick alone on Main, the bass alone on Out 9)
                    TestJung m;
                    Transport h2 = head;
                    h2.sample = 0;
                    m.transport = &h2;
                    m.setLayout (true);
                    m.engine.selectProgram (i);
                    m.set (jung::id::varAmount, 0.0f);
                    const auto multi = render (m, { { 0.0, 40 - firstTestNote }, { 0.0, patternKeyVoice + 4 } }, 4 * bar);
                    const double kickRms = rmsOf (multi, 0, 0.0, 4 * bar), bassRms = rmsOf (multi, 16, 0.0, 4 * bar);
                    const float bassPeak = peak (multi, 16, 2);
                    check (bassPeak < 0.9f && bassRms > 0.005, std::string (pr.name) + " bass peak " + jung::text::fixed (bassPeak, 3));
                    double drumSum = 0.0;   // 0.107.0: the whole kit (buses 1-8, both channels summed per side), for the bass balance
                    for (int side = 0; side < 2; ++side)
                        for (int s = 0; s < multi.frames(); ++s)
                        {
                            double v = 0.0;
                            for (int b = 0; b < 8; ++b)
                                v += multi.at (2 * b + side, s);
                            drumSum += v * v;
                        }
                    const double drumsRms = std::sqrt (drumSum / (2.0 * multi.frames()));
                    note ("    bass " + jung::text::fixed (decibels ((float) bassRms), 1) + " dB rms, kick "
                          + jung::text::fixed (decibels ((float) kickRms), 1) + " dB rms, drums "
                          + jung::text::fixed (decibels ((float) drumsRms), 1) + " dB rms, bass peak " + jung::text::fixed (bassPeak, 3));
                }
                const auto safeName = jung::text::replaced (jung::text::keepOnly (pr.name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ()-"), " ", "_");
                writeWav (out, "presets/" + std::to_string (i) + "_" + safeName + "_patterns_1-12.wav");
            }

            // 0.54.0: the Produce bass alone (Out 9), each pattern's first 2 bars: every note is heard when it starts (the
            // downloaded takes had up to 220 ms of string noise before the pluck, so notes sounded late), every bar's
            // beat 1 too. 0.55.0: the same for Big Apple's upright and Tower of Shower's electric bass.
            for (const auto& [presetName, bpm] : { std::pair<const char*, double> { "Fretless Fusion", 132.0 },
                                                   std::pair<const char*, double> { "Big Apple", 98.0 },
                                                   std::pair<const char*, double> { "Tower of Shower", 104.0 },
                                                   std::pair<const char*, double> { "Brand New Bag", 108.0 },   // 0.66.0
                                                   std::pair<const char*, double> { "Meter Maid", 94.0 } })
            {
                const int pi = jung::presetIndex (presetName);
                const std::string name (presetName);
                for (int k = 0; k < jung::numPatterns; ++k)
                {
                    Transport head;
                    head.bpm = bpm;
                    TestJung m;
                    m.transport = &head;
                    m.setLayout (true);
                    m.engine.selectProgram (pi);
                    m.set (jung::id::varAmount, 0.0f);
                    std::vector<Trigger> trig;
                    m.engine.testTriggerLog = &trig;
                    const double beat = 60.0 / bpm;
                    const auto out = render (m, { { 0.0, 40 - firstTestNote }, { 0.0, patternKeyVoice + k } }, 8 * beat + 0.2);
                    m.engine.testTriggerLog = nullptr;
                    int notes = 0;
                    double quietest = 0.0;
                    for (const auto& r : trig)
                        if (r.voice == 8 && r.sample < 48000 * 8 * beat)
                        {
                            const double t = (double) r.sample / 48000.0;
                            const double db = decibels ((float) rmsOf (out, 16, t + 0.003, t + 0.03));
                            quietest = std::min (quietest, db);
                            check (db > -40.0, name + " " + std::to_string (k + 1) + ": the note at " + jung::text::fixed (t, 3) + " s is heard ("
                                                   + jung::text::fixed (db, 1) + " dB)");
                            ++notes;
                        }
                    for (int bar = 0; bar < 2; ++bar)
                        check (decibels ((float) rmsOf (out, 16, bar * 4 * beat + 0.003, bar * 4 * beat + 0.05)) > -35.0f,
                               name + " " + std::to_string (k + 1) + ": beat 1 of bar " + std::to_string (bar + 1));
                    note ("  " + name + " " + std::to_string (k + 1) + ": " + std::to_string (notes) + " bass notes, the quietest onset "
                          + jung::text::fixed (quietest, 1) + " dB");
                }
            }
        }
    }
};

//==============================================================================
// "1st" (0.61.0): releasing the keys plays to the next bar's beat 1 and ends there with kick + ride (+ the bass's root).
struct EndOnOneSuite final : Suite
{
    EndOnOneSuite() : Suite ("Stop on 1st beat", "R7") {}

    static std::vector<Trigger> play (bool on, const std::vector<Hit>& keys, double seconds, bool playing = true, int blockSize = 512)
    {
        Transport head;   // 120 bpm, 4/4: a bar is 2 s
        head.bpm = 120.0;
        head.playing = playing;
        TestJung p;
        p.transport = &head;
        p.setLayout (false);
        p.set (jung::id::varAmount, 0.0f);
        p.set (jung::id::endOnOne, on ? 1.0f : 0.0f);
        std::vector<Trigger> log;
        p.engine.testTriggerLog = &log;
        render (p, keys, seconds, blockSize);
        p.engine.testTriggerLog = nullptr;
        return log;
    }

    void run() override
    {
        const double bar = 2.0;
        constexpr int presetKeyLow = jung::JungEngine::presetKeyLow;

        section ("On by default in a new Jung; presets keep it; old songs open with it off");
        {
            TestJung p;
            same (p.get (jung::id::endOnOne), 1.0f, "on by default");
            p.set (jung::id::endOnOne, 0.0f);
            p.engine.selectProgram (jung::presetIndex ("Tower of Shower"));
            same (p.get (jung::id::endOnOne), 0.0f, "a preset leaves it alone");

            const auto song = p.saveState();
            TestJung q;
            q.loadState (song);
            same (q.get (jung::id::endOnOne), 0.0f, "a song keeps its own setting");

            // A song from before 0.61.0: no endOnOne in its parameters.
            p.set (jung::id::endOnOne, 1.0f);
            auto tree = jung::state::build (p.params, {});
            int removed = 0;
            if (auto* params = tree.child (jung::state::paramsTag); params != nullptr && ! params->children.empty())
            {
                auto& list = params->children[0].children;
                for (size_t i = list.size(); i-- > 0;)
                    if (list[i].get ("id") == jung::id::endOnOne)
                    {
                        list.erase (list.begin() + (std::ptrdiff_t) i);
                        ++removed;
                    }
            }
            same (removed, 1, "the parameter is in a saved song");
            TestJung r;
            r.loadState (jung::xml::toBinary (tree));
            same (r.get (jung::id::endOnOne), 0.0f, "an older song ends as it always did");
        }

        section ("Off: the next beat, as before. On: the pattern plays to the next bar, then kick + ride together, then silence");
        for (bool playing : { true, false })
        {
            // Pattern key at 0.1 s (Logic stopped: Jung's clock starts there), released at 1.3 s (bar 1, beat 3.4).
            const double t0 = playing ? 0.0 : 0.1;
            const std::vector<Hit> keys { { 0.1, patternKeyVoice }, { 1.3, patternKeyVoice, 0.0f } };
            const auto off = play (false, keys, 5.0, playing);
            const auto on = play (true, keys, 5.0, playing);
            const int nextBeat = (int) std::lround ((t0 + 1.5) * sr);   // beat 4 of bar 1
            const int end = (int) std::lround ((t0 + bar) * sr);
            int offAfter = 0, onBefore = 0, onAt = 0, onAfter = 0;
            bool kick = false, ride = false;
            for (const auto& r : off)
                if (r.sample >= nextBeat) ++offAfter;
            for (const auto& r : on)
            {
                if (r.sample > nextBeat && r.sample < end) ++onBefore;
                if (r.sample == end)
                {
                    ++onAt;
                    kick = kick || (r.voice == 0 && r.velocity >= 0.99f);
                    ride = ride || (r.voice == 6 && r.velocity >= 0.99f);
                }
                if (r.sample > end) ++onAfter;
            }
            const std::string what = playing ? "Logic playing" : "Logic stopped";
            same (offAfter, 0, "off: nothing from the next beat: " + what);
            check (onBefore > 0, "on: the bar plays to its end: " + what);
            check (kick && ride, "on: an accented kick and ride on beat 1: " + what);
            same (onAt, 2, "on: only the ending on beat 1 (not the pattern's own hits): " + what);
            same (onAfter, 0, "on: silence after it: " + what);
        }

        section ("On: pressing the key again before beat 1 cancels the ending; another key switches as usual");
        {
            const auto again = play (true, { { 0.0, patternKeyVoice }, { 1.3, patternKeyVoice, 0.0f }, { 1.7, patternKeyVoice } }, 5.0);
            int after = 0, endings = 0;
            for (const auto& r : again)
            {
                if (r.sample > (int) std::lround (2.1 * sr)) ++after;
                if (r.sample == (int) std::lround (2.0 * sr) && r.velocity >= 0.99f && (r.voice == 0 || r.voice == 6)) ++endings;
            }
            check (after > 4, "keeps playing after the bar");
            (void) endings;
            const auto other = play (true, { { 0.0, patternKeyVoice }, { 1.3, patternKeyVoice, 0.0f }, { 1.4, patternKeyVoice + 2 } }, 5.0);
            int otherAfter = 0;
            for (const auto& r : other)
                if (r.sample > (int) std::lround (2.1 * sr)) ++otherAfter;
            check (otherAfter > 4, "another key: plays on (switched)");
        }

        section ("On: the bass ends on its root with the kick; the bass alone ends on its root only");
        {
            const int e = 40 - firstTestNote;   // the bass key E (Latch)
            const auto both = play (true, { { 0.0, e }, { 0.05, e, 0.0f }, { 0.0, patternKeyVoice }, { 1.3, patternKeyVoice, 0.0f } }, 5.0);
            const int end = (int) std::lround (2.0 * sr);
            int bassAt = -1, after = 0;
            for (const auto& r : both)
            {
                if (r.voice == 8 && r.sample == end) bassAt = r.note;
                if (r.sample > end) ++after;
            }
            same (bassAt, 28, "the root E1 on beat 1");
            same (after, 0, "nothing after");
            // Bass keys alone (no pattern key): the line plays while the key is held; the release ends on the root.
            const auto alone = play (true, { { 0.0, e }, { 1.3, e, 0.0f } }, 5.0);
            int drumsAt = 0;
            bassAt = -1;
            for (const auto& r : alone)
            {
                if (r.voice == 8 && r.sample == end) bassAt = r.note;
                if (r.voice != 8 && r.sample >= end) ++drumsAt;
            }
            same (bassAt, 28, "the bass alone: its root on beat 1");
            same (drumsAt, 0, "the bass alone: no kick or ride");
        }

        section ("0.62.0: hands off, a preset key, then a pattern key: the new pattern starts on bar 1, beat 1 (Logic stopped)");
        for (bool on : { true, false })
            for (double gap : { 0.2, 0.5, 1.0 })   // from the preset key's release to the pattern key
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = false;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::endOnOne, on ? 1.0f : 0.0f);
                std::vector<Trigger> log;
                p.engine.testTriggerLog = &log;
                const int presetKey = presetKeyLow + 1 - firstTestNote;   // C#3: the 2nd preset
                render (p, { { 0.0, patternKeyVoice }, { 1.0, patternKeyVoice, 0.0f } }, 2.4);   // hands off at 1.0 s
                render (p, { { 0.0, presetKey }, { 0.15, presetKey, 0.0f } }, 0.15 + gap, 512, false);
                p.engine.applyPendingPresetKey();   // the 30 Hz tick, on the message thread
                same (p.engine.currentPreset.load(), 1, "the preset key loaded the 2nd preset");
                const double keyAt = 2.4 + 0.15 + gap;
                log.clear();
                render (p, { { 0.0, patternKeyVoice } }, 1.0, 512, false);
                p.engine.testTriggerLog = nullptr;
                const std::string what = std::string (on ? "1st on" : "1st off") + ", " + jung::text::fixed (gap, 1) + " s after the preset key";
                check (! log.empty(), "the pattern plays: " + what);
                if (! log.empty())
                    near ((double) log.front().sample / sr, keyAt, 1.5 / sr, "starts on the key (bar 1, beat 1): " + what);
            }

        section ("0.62.0: within 0.6 s of lifting the hands, after a preset change with nothing playing, still bar 1, beat 1");
        {
            Transport head;
            head.bpm = 120.0;
            head.playing = false;
            std::vector<Trigger> log;
            {
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::endOnOne, 0.0f);   // stops on the next beat (1.5 s)
                p.engine.testTriggerLog = &log;
                const int presetKey = presetKeyLow + 1 - firstTestNote;
                render (p, { { 0.0, patternKeyVoice }, { 1.4, patternKeyVoice, 0.0f } }, 1.6);    // stopped at 1.5 s
                render (p, { { 0.0, presetKey }, { 0.05, presetKey, 0.0f } }, 0.1, 512, false);    // 1.6 .. 1.7 s
                p.engine.applyPendingPresetKey();
                log.clear();
                render (p, { { 0.1, patternKeyVoice } }, 1.0, 512, false);                          // 1.8 s: 0.4 s after the release
                p.engine.testTriggerLog = nullptr;
                check (! log.empty());
                if (! log.empty())
                    near ((double) log.front().sample / sr, 1.8, 1.5 / sr, "starts on the key");
            }

            // Without a preset change the 0.19.0 rule stands: a key 0.4 s after the hands lift joins the running clock.
            TestJung q;
            q.transport = &head;
            q.setLayout (false);
            q.set (jung::id::varAmount, 0.0f);
            q.set (jung::id::endOnOne, 0.0f);
            q.engine.testTriggerLog = &log;
            render (q, { { 0.0, patternKeyVoice }, { 1.4, patternKeyVoice, 0.0f } }, 1.8);
            log.clear();
            render (q, { { 0.0, patternKeyVoice } }, 1.0, 512, false);                          // 1.8 s
            q.engine.testTriggerLog = nullptr;
            check (! log.empty());
            if (! log.empty())
                near ((double) log.front().sample / sr, 2.0, 1.5 / sr, "no preset change: the next beat of the running clock");
        }

        section ("On: identical at any block size");
        {
            const std::vector<Hit> keys { { 0.0, patternKeyVoice }, { 1.3, patternKeyVoice, 0.0f } };
            const auto a = play (true, keys, 4.0, true, 512), b = play (true, keys, 4.0, true, 1), c = play (true, keys, 4.0, true, 0);
            auto sameLog = [] (const auto& x, const auto& y)
            {
                if (x.size() != y.size()) return false;
                for (size_t i = 0; i < x.size(); ++i)
                    if (x[i].sample != y[i].sample || x[i].voice != y[i].voice || std::abs (x[i].velocity - y[i].velocity) > 1.0e-6f)
                        return false;
                return true;
            };
            check (sameLog (a, b) && sameLog (a, c), "512 / 1 / random");
        }
    }
};

SwingSuite swingSuite;
FactoryLibraryDeterminismSuite factoryLibraryDeterminismSuite;
PresetSuite presetSuite;
EndOnOneSuite endOnOneSuite;
} // namespace
