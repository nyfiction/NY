// 1.8.0 (the owner): VELOCITY, -100..+100 on every drum voice and bass of every preset, kit and bass kit: 0 = as played, down
// softens every hit, up lifts the soft ones towards full strength. And a sample recorded at several strengths plays the
// recording that fits a hit. Runs on the whole factory library; with add-on packs allowed, on theirs too ($JUNG_ADDON_DIR).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/AddOns.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/Velocity.h"
#include "../../Source/Kits.h"
#include "../../Source/Samples/ZoneEdit.h"
#include "../../Source/Presets.h"

#include <cstdlib>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
struct VelocitySuite final : Suite
{
    VelocitySuite() : Suite ("VELOCITY works on every drum and bass", "Velocity") {}

    static constexpr float soft = 0.35f;   // a Groove's ghost note ('g')
    static constexpr int bassKey = 45;     // the audition plays it an octave down

    // The peak (dB) of one hit on voice v (8 = the bass) at a velocity, VELOCITY at `push`
    static float hitDb (TestJung& p, int v, float velocity, float push)
    {
        const bool isBass = v == 8;
        p.set (isBass ? std::string (jung::id::bass::velPush) : jung::voiceParamKey (playersOf (p, v).home, jung::id::velPush), push);
        p.engine.auditionSlot.store (isBass ? jung::SampleManager::bassSlot : -1);
        const auto out = render (p, { { 0.01, isBass ? bassKey - jung::JungEngine::firstTestNote : v, velocity } }, isBass ? 0.35 : 0.25);
        p.engine.auditionSlot.store (-1);
        return decibels (peak (out, 0, out.channels()));
    }

    void checkVoices (TestJung& p, const std::string& what, int from, int to)
    {
        std::string line;
        for (int v = from; v < to; ++v)
        {
            const std::string param = v == 8 ? std::string (jung::id::bass::velPush) : jung::voiceParamKey (playersOf (p, v).home, jung::id::velPush);
            const std::string name = what + (v == 8 ? std::string (" bass") : " voice " + std::to_string (v + 1));
            check (std::abs (p.get (param)) < 0.01f, name + ": VELOCITY starts at 0");
            const float loud = hitDb (p, v, 1.0f, 0.0f), down = hitDb (p, v, 1.0f, -100.0f);
            const float quiet = hitDb (p, v, soft, 0.0f), up = hitDb (p, v, soft, 100.0f);
            p.set (param, 0.0f);
            check (loud > -70.0f, name + " sounds (" + jung::text::fixed (loud, 1) + " dB)");
            check (loud - down > 3.0f, name + ": a full hit gets softer (" + jung::text::fixed (loud - down, 1) + " dB)");
            check (up - quiet > 1.5f, name + ": a soft hit gets louder (" + jung::text::fixed (up - quiet, 1) + " dB)");
            line += " " + jung::text::fixed (loud - down, 1) + "/" + jung::text::fixed (up - quiet, 1);
        }
        note ("  " + what + ":" + line);
    }

    // 1.10.2: how a hi-hat answers a g, o, x and X: each clearly louder than the one before, a soft closed hit rings shorter
    // than an accent, and two hits alike are not the same sound (recorded hats; a synth one answers in level)
    void checkHats (TestJung& p, const std::string& what)
    {
        for (int v : { 2, 3, 6 })   // closed, open, ride
        {
            const auto players = playersOf (p, v);
            const auto sample = players.samples.front();
            const bool recorded = p.get (jung::voiceParamKey (v, jung::id::mode)) > 0.5f && (sample.find ("/Drum Hihat ") != std::string::npos || sample.find ("/Drum Ride ") != std::string::npos);
            if (! recorded && p.get (jung::voiceParamKey (v, jung::id::mode)) > 0.5f)
                continue;   // a recorded break's cymbals
            const auto a = render (p, { { 0.1, v, 0.35f }, { 1.6, v, 0.6f }, { 3.1, v, 0.8f }, { 4.6, v, 1.0f }, { 6.1, v, 1.0f } }, 7.6);
            auto power = [&a] (double from, double to) { return energy (a, 0, from, to) + energy (a, 1, from, to); };
            std::array<double, 4> level {}, ring {};
            for (int k = 0; k < 4; ++k)
            {
                const double at = 0.1 + 1.5 * k, all = std::max (1.0e-15, power (at, at + 1.4));
                level[(size_t) k] = 10.0 * std::log10 (std::max (1.0e-15, power (at, at + 0.05)));
                while (ring[(size_t) k] < 1.3 && power (at + ring[(size_t) k], at + 1.4) > 0.003 * all)
                    ring[(size_t) k] += 0.001;
            }
            double diff = 0.0;
            for (int i = 0; i < (int) (0.05 * sr); ++i)
                diff += std::pow ((double) a.at (0, (int) (4.6 * sr) + i) - a.at (0, (int) (6.1 * sr) + i), 2.0);
            diff /= std::max (1.0e-15, energy (a, 0, 4.6, 4.65));
            const std::string name = what + (v == 2 ? " closed hat" : v == 3 ? " open hat" : " ride");
            std::string line = "    " + name + (recorded ? "" : " (synth)") + ": g o x under X";
            for (int k = 0; k < 3; ++k) line += " " + jung::text::fixed (level[3] - level[(size_t) k], 1);
            note (line + " dB, ring g / X " + jung::text::fixed (ring[0] * 1000.0, 0) + " / " + jung::text::fixed (ring[3] * 1000.0, 0)
                  + " ms, two hits differ " + jung::text::fixed (diff, 2));
            check (level[0] < level[3] - 7.0, name + ": a ghost is far softer than an accent");
            if (! recorded)
                continue;   // (some synth hats drift on a slow LFO, so single hits differ anyway)
            check (level[0] < level[1] - 1.5 && level[1] < level[2] - 1.0 && level[2] < level[3] - 1.0, name + ": each strength is clearly louder than the one before");
            check (level[0] < level[3] - 8.0, name + ": a ghost is far softer than an accent");
            if (recorded)
            {
                check (diff > 0.0005, name + ": no two hits quite alike");
                if (v == 2 && sample.find ("Strengths") == std::string::npos)   // (else its recordings do it)
                    check (ring[0] < ring[3] * 0.93, name + ": a soft hit rings shorter");
            }
        }
    }

    void rules()
    {
        section ("The rule: 0 changes nothing, soft hits stay softer than loud ones, nothing above full strength");
        for (int push = -100; push <= 100; push += 10)
        {
            float last = -1.0f;
            for (float v : { 0.1f, 0.35f, 0.6f, 0.8f, 1.0f })
            {
                const float x = jung::velocity::pushed (v, (float) push);
                if (push == 0) check (x == v, "0 is exact");
                check (x > last && x > 0.0f && x <= 1.0f, "in order at " + std::to_string (push));
                check (push < 0 ? x < v : x >= v, "the right way at " + std::to_string (push));
                last = x;
            }
        }
        section ("Which recording a hit plays");
        {
            const std::vector<float> s { 0.35f, 0.35f, 0.6f, 0.6f, 0.8f, 0.8f, 1.0f, 1.0f };
            using jung::velocity::strokeFor;
            for (int slice = 0; slice < 8; ++slice)
                same (strokeFor (s, s[(size_t) slice], s[(size_t) slice], slice, 0), slice, "the pattern's own choice stays");
            same (strokeFor (s, 0.8f, 0.8f, 7, 0), 7, "also one that differs from its strength");
            same (strokeFor (s, 1.0f, 0.65f, 7, 0), 3, "played softer: the same take of the softer stroke");
            same (strokeFor (s, 0.3f, 0.3f, -1, 0), 0, "a soft key: a ghost");
            same (strokeFor (s, 0.3f, 0.3f, -1, 1), 1, "the next one: its other take");
            same (strokeFor (s, 1.0f, 1.0f, -1, 2), 6, "a hard key: a hard stroke");
            same (strokeFor ({}, 1.0f, 0.3f, 5, 0), 5, "no strengths: untouched");
        }
    }

    // A sample with strengths: through a file, the library, the engine's keys and the patterns
    void strokes()
    {
        section ("Keys, clicks and patterns play the recording that fits");
        jung::SampleData d;
        d.numChannels = 1;
        d.numFrames = 4 * 8000;
        d.sampleRate = 44100.0;
        d.channels[0].resize ((size_t) d.numFrames);
        const double freqs[] { 200.0, 400.0, 800.0, 1600.0 };   // each stroke its own pitch
        for (int i = 0; i < d.numFrames; ++i)
            d.channels[0][(size_t) i] = 0.5f * (float) std::sin (2.0 * M_PI * freqs[i / 8000] * i / 44100.0);
        d.markers = { 0, 8000, 16000, 24000 };
        d.strengths = { 0.35f, 0.6f, 0.8f, 1.0f };
        TestJung p;
        p.setLayout (false);
        std::string id, error;
        const auto edited = jung::renderEdit (d, jung::editStateFrom (d, false, -1), {});
        check (edited->strengths == d.strengths, "the sample editor keeps the strengths");
        check (jung::writeUserSample (*edited, p.engine.getLibrary().getUserRoot(), "Drums", "Four Strokes", 0.0, id, error), error);
        p.engine.rescanUserSamples();
        const auto info = p.engine.getLibrary().find (id);
        check (info.has_value() && info->strengths == d.strengths, "library.json keeps the strengths");
        p.engine.getSamples().setSampleSync (1, id);
        p.set ("v2_mode", 1.0f);
        p.set ("v2_sSlices", 6.0f);
        p.set ("v2_sSlice", 4.0f);
        auto pitchOf = [&] (float velocity, float push)
        {
            p.set ("v2_push", push);
            const auto out = render (p, { { 0.01, 1, velocity } }, 0.2);
            int crossings = 0;
            const int from = (int) (0.03 * sr), to = (int) (0.13 * sr);
            for (int i = from; i < to; ++i)
                if (out.at (0, i) < 0.0f && out.at (0, i + 1) >= 0.0f) ++crossings;
            return crossings * 10;
        };
        near ((float) pitchOf (0.3f, 0.0f), 200.0f, 21.0f, "a soft key: the ghost");
        near ((float) pitchOf (0.6f, 0.0f), 400.0f, 21.0f, "harder: the soft stroke");
        near ((float) pitchOf (1.0f, 0.0f), 1600.0f, 31.0f, "a hard key: the hard stroke");
        near ((float) pitchOf (1.0f, -50.0f), 400.0f, 21.0f, "VELOCITY -50: a softer stroke");
        near ((float) pitchOf (0.4f, 100.0f), 800.0f, 21.0f, "VELOCITY +100: a harder one");
        p.set ("v2_push", 0.0f);
    }

    void run() override
    {
        rules();
        strokes();
        const auto previous = jung::platform::env ("JUNG_SAMPLE_DIR");
        fs::path lib;
        if (jung::addons::allowed())
            lib = jung::platform::env ("JUNG_ADDON_DIR");
        else
        {
            lib = tempFolder ("velocity-library");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
        }
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);

        TestJung p;
        p.setLayout (false);
        section ("Every preset: a full hit at -100 / a soft hit at +100, voices 1-8 and the bass (dB softer / louder)");
        for (size_t i = 0; i < jung::factoryPresets().size(); ++i)
        {
            p.engine.selectProgram ((int) i);
            checkVoices (p, jung::factoryPresets()[i].name, 0, 9);
        }
        section ("Every kit");
        for (const auto& k : jung::factoryKits())
        {
            p.engine.applyKit (k.id, true);
            checkVoices (p, std::string ("kit ") + k.name, 0, 9);
            checkHats (p, std::string ("kit ") + k.name);
        }
        section ("Every bass kit");
        for (const auto& k : jung::factoryBassKits())
        {
            p.engine.applyBassKit (k.id);
            checkVoices (p, std::string ("bass kit ") + k.name, 8, 9);
        }
        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
    }
};

VelocitySuite velocitySuite;
} // namespace
