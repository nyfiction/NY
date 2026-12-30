// M0-M1: parameters, state, the voices, routing and choke (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"

using namespace jungtest;

namespace
{
struct ParameterSuite final : Suite
{
    ParameterSuite() : Suite ("Parameters", "M0") {}

    void run() override
    {
        const auto& table = jung::params::table();
        section ("8 voices x 48 parameters + the globals and the bass, unique IDs");
        same ((int) table.size(), 24 + jung::numVoices * 48 + 37 + 9, "parameter count");
        check (jung::params::indexOf (jung::voiceParamKey (7, jung::id::click)) >= 0, "v8 click");

        // What auval does: set the default as a 0..1 value, read it back, compare.
        section ("Defaults survive auval's 0..1 round trip bit-exactly");
        TestJung p;
        for (size_t i = 0; i < table.size(); ++i)
        {
            const float def = table[i].defaultNormalised();
            p.params.setNormalised ((int) i, def);
            const float back = p.params.normalised ((int) i);
            check (back == def, table[i].id + ": " + shown (def) + " -> " + shown (back));
        }
    }
};

struct StateSuite final : Suite
{
    StateSuite() : Suite ("State", "M0") {}

    void run() override
    {
        section ("Round trip through the host's binary blob");
        {
            TestJung a;
            a.set (jung::id::masterVolume, -12.0f);
            a.setVoice (2, jung::id::decay, 777.0f);
            a.setVoice (5, jung::id::model, 2.0f);
            const auto blob = a.saveState();

            TestJung b;
            b.loadState (blob);
            near (b.get (jung::id::masterVolume), -12.0f, 0.05f, "master");
            near (b.getVoice (2, jung::id::decay), 777.0f, 0.5f, "v3 decay");
            same (b.getVoice (5, jung::id::model), 2.0f, "v6 model");

            const auto tree = jung::xml::fromBinary (blob.data(), blob.size());
            check (tree.has_value() && tree->tag == jung::state::rootTag, "root");
            same (tree ? tree->getInt (jung::state::versionAttr, -1) : -1, jung::state::schemaVersion, "schema");
        }

        section ("Missing parameters fall back to defaults; unknown ones are ignored");
        {
            TestJung p;
            p.set (jung::id::masterVolume, -30.0f);
            jung::xml::Element root (jung::state::rootTag);
            root.set (jung::state::versionAttr, 99);   // from a future version
            jung::xml::Element params (jung::state::paramsTag);
            jung::xml::Element tree (jung::state::paramsTreeTag);
            jung::xml::Element unknown (jung::state::paramTag);
            unknown.set ("id", "notAParameter");
            unknown.set ("value", "1.0");
            tree.add (unknown);
            params.add (tree);
            root.add (params);
            root.add (jung::xml::Element ("SOMETHING_NEW"));
            jung::state::Content content;
            check (jung::state::restore (root, p.params, content), "restores");
            near (p.get (jung::id::masterVolume), 0.0f, 0.05f, "master back to its default");
        }

        section ("Garbage or foreign state changes nothing and does not crash");
        {
            TestJung p;
            p.set (jung::id::masterVolume, -6.0f);
            const char junk[] = "not a plugin state at all";
            p.engine.loadState (junk, sizeof (junk));
            p.engine.loadState (nullptr, 0);
            jung::state::Content content;
            check (! jung::state::restore (jung::xml::Element ("MugSynth"), p.params, content), "foreign root refused");
            near (p.get (jung::id::masterVolume), -6.0f, 0.05f, "master unchanged");
        }
    }
};

struct VoiceSuite final : Suite
{
    VoiceSuite() : Suite ("Voices", "M1") {}

    void run() override
    {
        static const char* names[] { "kick", "snare", "closed_hat", "open_hat", "ghost_snare", "tom", "ride", "sub_kick" };
        std::array<double, jung::numVoices> rate {};

        section ("Every factory voice sounds, stays below clipping, starts on time");
        for (int v = 0; v < jung::numVoices; ++v)
        {
            TestJung p;
            p.setLayout (false);
            const auto out = render (p, { { 0.1, v } }, 1.5);
            const float pk = peak (out, 0, 2);
            const double rms = std::sqrt ((energy (out, 0, 0.1, 1.5) + energy (out, 1, 0.1, 1.5)) / (2 * 1.4 * sr));
            note ("v" + std::to_string (v + 1) + " " + names[v] + ": peak " + jung::text::fixed (pk, 3) + ", rms " + jung::text::fixed (rms, 4));
            check (allFinite (out), "NaN/inf");
            check (pk > 0.05f && pk < 1.0f, std::string (names[v]) + " peak " + shown (pk));
            same (peak (out, 0, 2, 0.0, 0.1), 0.0f, "silent before the hit");
            check (peak (out, 0, 2, 1.45, 1.5) < 0.01f, "decays");
            rate[(size_t) v] = crossingRate (out, 0.1, 0.15);
            writeWav (out, "voices/v" + std::to_string (v + 1) + "_" + names[v] + ".wav");
        }

        section ("Brightness: hat > snare > kick");
        note ("zero crossings/s in the first 50 ms: kick " + jung::text::fixed (rate[0], 0) + ", snare " + jung::text::fixed (rate[1], 0)
              + ", hat " + jung::text::fixed (rate[2], 0));
        check (rate[2] > rate[1] && rate[1] > rate[0], "order");

        section ("Kick pitch envelope falls");
        {
            TestJung p;
            p.setLayout (false);
            p.setVoice (0, jung::id::click, 0.0f);
            p.setVoice (0, jung::id::noiseMix, 0.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.4);
            const double early = crossingRate (out, 0.0, 0.02), late = crossingRate (out, 0.15, 0.3);
            note ("early " + jung::text::fixed (early, 0) + "/s, late " + jung::text::fixed (late, 0) + "/s");
            check (early > 2.0 * late, "falls");
        }

        section ("Decay controls length");
        {
            auto tail = [] (float decayMs)
            {
                TestJung p;
                p.setLayout (false);
                p.setVoice (0, jung::id::decay, decayMs);
                return energy (render (p, { { 0.0, 0 } }, 1.0), 0, 0.3, 0.6);
            };
            check (tail (1000.0f) > 100.0 * tail (100.0f), "long vs short");
        }

        section ("Velocity: soft hits are quieter");
        {
            auto pk = [] (float vel)
            {
                TestJung p;
                p.setLayout (false);
                return peak (render (p, { { 0.0, 1, vel } }, 0.3), 0, 2);
            };
            const float hard = pk (1.0f), soft = pk (0.3f);
            note ("snare vel 127 peak " + jung::text::fixed (hard, 3) + ", vel 38 peak " + jung::text::fixed (soft, 3));
            check (soft < 0.5f * hard, "soft quieter");
        }

        section ("Retrigger fades the previous hit instead of clicking");
        {
            TestJung p;
            p.setLayout (false);
            for (auto [suffix, value] : { std::pair { jung::id::mode, 0.0f }, std::pair { jung::id::model, 0.0f },
                                          std::pair { jung::id::freq, 45.0f }, std::pair { jung::id::pitchEnv, 12.0f },
                                          std::pair { jung::id::pitchDecay, 80.0f }, std::pair { jung::id::decay, 900.0f },
                                          std::pair { jung::id::click, 0.0f }, std::pair { jung::id::level, 0.0f },
                                          std::pair { jung::id::noiseMix, 0.0f }, std::pair { jung::id::drive, 0.0f } })
                p.setVoice (0, suffix, value);
            const auto out = render (p, { { 0.0, 0 }, { 0.2, 0 } }, 0.4);
            float maxStep = 0.0f;
            for (int n = (int) (0.199 * sr); n < (int) (0.21 * sr); ++n)
                maxStep = std::max (maxStep, std::abs (out.at (0, n) - out.at (0, n - 1)));
            const float atRetrigger = std::abs (out.at (0, (int) (0.2 * sr) - 1));
            note ("level at retrigger " + jung::text::fixed (atRetrigger, 3) + ", largest sample step " + jung::text::fixed (maxStep, 4));
            check (atRetrigger > 0.1f, "old hit still loud at retrigger");
            check (maxStep < 0.05f, "no click");
        }

        section ("Sample-accurate trigger inside a block");
        {
            TestJung p;
            p.setLayout (false);
            const auto out = render (p, { { 1000.0 / sr, 2 } }, 0.1, 4096);   // sample 1000 of the first 4096-sample block
            same (peak (out, 0, 2, 0.0, 999.5 / sr), 0.0f, "silent before");
            check (peak (out, 0, 2, 1000.0 / sr, 1050.0 / sr) > 0.0f, "sounds from sample 1000");
        }

        section ("SAMPLE mode with no sample is silent");
        {
            TestJung p;
            p.setLayout (false);
            p.setVoice (0, jung::id::mode, 1.0f);
            same (peak (render (p, { { 0.0, 0 } }, 0.2), 0, 2), 0.0f, "silent");
        }
    }
};

struct RoutingSuite final : Suite
{
    RoutingSuite() : Suite ("Routing and choke", "M1") {}

    void run() override
    {
        section ("Voices land on their own output bus (Multi Output)");
        {
            TestJung p;
            p.setLayout (true);
            p.setVoice (2, jung::id::output, 2.0f);   // closed hat -> Out 3 (channels 4/5)
            p.setVoice (3, jung::id::output, 3.0f);   // open hat   -> Out 4 (channels 6/7)
            const auto out = render (p, { { 0.0, 3 }, { 0.1, 2 } }, 0.5);
            same (out.channels(), 2 * jung::numOutputBuses, "channels");
            same (peak (out, 0, 2), 0.0f, "Main silent");
            check (peak (out, 4, 2) > 0.05f, "Out 3 has the closed hat");
            check (peak (out, 6, 2, 0.0, 0.1) > 0.05f, "Out 4 has the open hat");

            section ("Closed hat chokes the open hat (choke group A)");
            check (peak (out, 6, 2, 0.11, 0.5) < 1.0e-6f, "open hat cut within 10 ms");
            TestJung q;   // the same, without the closed hat: the open hat rings on
            q.setLayout (true);
            q.setVoice (3, jung::id::output, 3.0f);
            check (peak (render (q, { { 0.0, 3 } }, 0.5), 6, 2, 0.11, 0.5) > 0.01f, "rings on");
        }

        section ("A disabled bus falls back to Main");
        {
            TestJung p;
            p.setLayout (false);
            p.setVoice (1, jung::id::output, 4.0f);   // snare -> Out 5, which is disabled
            check (peak (render (p, { { 0.0, 1 } }, 0.3), 0, 2) > 0.1f, "on Main");
        }

        section ("Identical output whatever the host's block sizes (offline bounce)");
        {
            std::vector<Hit> beat;
            for (int i = 0; i < 16; ++i)
                beat.push_back ({ i * 0.0882, i % 8, 0.3f + 0.04f * (float) i });
            TestJung a, b;
            a.setLayout (true);
            b.setLayout (true);
            const auto x = render (a, beat, 2.0, 512);
            const auto y = render (b, beat, 2.0, 0);
            bool identical = true;
            for (int ch = 0; ch < x.channels() && identical; ++ch)
                for (int n = 0; n < x.frames(); ++n)
                    if (x.at (ch, n) != y.at (ch, n))
                    {
                        identical = false;
                        note ("first difference: channel " + std::to_string (ch) + ", sample " + std::to_string (n));
                        break;
                    }
            check (identical, "identical");
        }

        section ("Demo beat (170 bpm two-step) renders cleanly");
        {
            const double step = 60.0 / 170.0 / 4.0;
            std::vector<Hit> beat;
            for (int bar = 0; bar < 4; ++bar)
            {
                const double b0 = bar * 16 * step;
                auto at = [&] (int s, int v, float vel) { beat.push_back ({ b0 + s * step, v, vel }); };
                at (0, 0, 1.0f); at (10, 0, 0.9f);
                at (4, 1, 1.0f); at (12, 1, 1.0f);
                at (7, 4, 0.35f); at (9, 4, 0.3f); at (15, 4, 0.4f);
                for (int s = 0; s < 16; s += 2)
                    at (s, s == 14 ? 3 : 2, s % 4 == 0 ? 0.85f : 0.55f);
                at (2, 6, 0.5f);
                if (bar == 3) { at (13, 5, 0.8f); at (14, 5, 0.7f); at (15, 5, 0.9f); }
            }
            TestJung p;
            p.setLayout (false);
            const auto out = render (p, beat, 4 * 16 * step + 1.0);
            const float pk = peak (out, 0, 2);
            note ("demo peak " + jung::text::fixed (pk, 3));
            check (allFinite (out) && pk < 1.0f && pk > 0.2f, "clean");
            writeWav (out, "m1_demo_170bpm.wav");
        }
    }
};

ParameterSuite parameterSuite;
StateSuite stateSuite;
VoiceSuite voiceSuite;
RoutingSuite routingSuite;
} // namespace
