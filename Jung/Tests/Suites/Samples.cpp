// M2-M3: the sample library, sample playback and management, the mod matrix (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/DrumKit.h"
#include "../../Source/Samples/SampleLibrary.h"
#include "../../Source/Samples/SampleManager.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"

using namespace jungtest;

namespace
{
struct LibrarySuite final : Suite
{
    LibrarySuite() : Suite ("Sample library", "M2") {}

    void run() override
    {
        jung::SampleLibrary lib;

        section ("Finds every audio file, with stable relative IDs");
        check (lib.getRoot() == testLibrary(), "JUNG_SAMPLE_DIR is used");
        same ((int) lib.all().size(), 4, "files");
        const auto clicks = lib.find ("factory:Test/Clicks");
        check (clicks.has_value(), "Clicks found");
        if (clicks.has_value())
        {
            same (clicks->category, std::string ("Test"), "category");
            same (clicks->name, std::string ("Clicks"), "name");
        }
        check (! lib.find ("factory:Test/Nope").has_value(), "unknown ID");
        check (! lib.find ((testLibrary() / "Test/Clicks.wav").string()).has_value(), "absolute paths are not IDs");

        section ("library.json adds bpm, bars and sorted slice markers");
        if (const auto marked = lib.find ("factory:Breaks/Marked"))
        {
            same (marked->bpm, 170.0, "bpm");
            same (marked->bars, 2, "bars");
            check (marked->markers == std::vector<int> { 0, 1000, 5000, 20000 }, "markers");
        }
        else
            check (false, "Marked missing");

        section ("Decoding: channels, length, rate");
        std::string error;
        auto data = jung::SampleManager::load (*lib.find ("factory:Test/Sine_44k"), error);
        check (data != nullptr, error);
        if (data != nullptr)
        {
            same (data->numChannels, 1, "channels");
            same (data->numFrames, 22050, "frames");
            same (data->sampleRate, 44100.0, "rate");
            same (data->id, std::string ("factory:Test/Sine_44k"), "id");
        }

        section ("Slice regions: equal parts, markers, wrap-around");
        jung::SampleData d;
        d.numFrames = 48000;
        d.markers = { 0, 1000, 5000, 20000 };
        int a = 0, z = 0;
        d.region (0, 5, a, z);   check (a == 0 && z == 48000, "off = whole");
        d.region (16, 5, a, z);  check (a == 15000 && z == 18000, "16 parts");
        d.region (16, 21, a, z); check (a == 15000 && z == 18000, "wraps");
        d.region (-1, 2, a, z);  check (a == 5000 && z == 20000, "markers");
        d.region (-1, 3, a, z);  check (a == 20000 && z == 48000, "last marker runs to the end");
    }
};

struct SamplePlaybackSuite final : Suite
{
    SamplePlaybackSuite() : Suite ("Sample playback", "M2") {}

    void run() override
    {
        section ("Plays the sample faithfully at the host rate");
        {
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            setupSampleVoice (p, "factory:Test/Sine_48k");
            check (p.engine.getSamples().getStatus (0) == jung::SampleManager::Status::ok, "loaded");
            const auto out = render (p, { { 0.0, 0 } }, 0.8);
            const double rms = std::sqrt (energy (out, 0, 0.05, 0.45) / (0.4 * sr));
            note ("rms " + jung::text::fixed (rms, 4) + " (sine 0.5 -> 0.3536), ends at " + jung::text::fixed (lastSound (out), 3) + " s");
            near (rms, 0.3536, 0.01, "rms");
            near (crossingRate (out, 0.05, 0.45), 880.0, 10.0, "pitch");
            near (lastSound (out), 0.5, 0.005, "length");
        }

        section ("A 44.1 kHz file plays at the right pitch and length at 48 kHz");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_44k");
            const auto out = render (p, { { 0.0, 0 } }, 0.8);
            near (crossingRate (out, 0.05, 0.45), 880.0, 10.0, "pitch");
            near (lastSound (out), 0.5, 0.005, "length");
        }

        section ("Tune +12 doubles the speed");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.setVoice (0, jung::id::tune, 12.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.8);
            near (crossingRate (out, 0.02, 0.2), 1760.0, 20.0, "pitch");
            near (lastSound (out), 0.25, 0.005, "length");
        }

        section ("Start offset skips into the sample");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.setVoice (0, jung::id::sampleStart, 0.5f);
            near (lastSound (render (p, { { 0.0, 0 } }, 0.8)), 0.25, 0.005, "length");
        }

        section ("Hold + decay envelope shortens the hit");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.setVoice (0, jung::id::sampleHold, 50.0f);
            p.setVoice (0, jung::id::sampleDecay, 20.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.8);
            check (peak (out, 0, 2, 0.0, 0.05) > 0.45f, "loud at first");
            check (lastSound (out) < 0.08, "gone by 80 ms: " + jung::text::fixed (lastSound (out), 3));
        }

        section ("Equal slices: slice 6 of 16 plays only that part, stereo kept");
        {
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            setupSampleVoice (p, "factory:Test/Clicks");
            p.setVoice (0, jung::id::slices, 4.0f);   // "16"
            p.setVoice (0, jung::id::slice, 6.0f);    // 1-based -> part index 5
            const auto out = render (p, { { 0.0, 0 } }, 0.5);
            const auto l = impulses (out, 0), r = impulses (out, 1);
            same ((int) l.size(), 1, "exactly one impulse");
            if (! l.empty() && ! r.empty())
            {
                check (l[0].first < 20, "at the start");
                near (l[0].second, 0.30f, 0.01f, "left");
                near (r[0].second, -0.30f, 0.01f, "right");
            }
            check (lastSound (out) < 3000.0 / sr + 0.001, "ends with the slice");
        }

        section ("Markers: slice 3 = frames 5000..20000");
        {
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            setupSampleVoice (p, "factory:Breaks/Marked");
            p.setVoice (0, jung::id::slices, 6.0f);   // "Markers"
            p.setVoice (0, jung::id::slice, 3.0f);
            const auto l = impulses (render (p, { { 0.0, 0 } }, 0.6), 0);
            // impulses at 6000, 9000, ..., 18000 -> 1000, 4000, ..., 13000 frames into the slice
            same ((int) l.size(), 5, "impulses");
            if (! l.empty())
            {
                near (l[0].first, 1000, 2, "first impulse");
                near (l[0].second, 0.15f, 0.01f, "its level");
            }
        }

        section ("Per-hit slice override (for the sequencer)");
        {
            jung::SampleLibrary lib;
            std::string error;
            auto data = jung::SampleManager::load (*lib.find ("factory:Test/Clicks"), error);
            jung::DrumKit kit;
            kit.prepare (sr);
            jung::KitSettings s;
            s[0].mode = jung::VoiceMode::sample;
            s[0].sliceCount = 16;
            s[0].cutoffHz = 20000.0f;   // low-pass wide open
            kit.setSettings (s);
            kit.setSample (0, data.get());
            kit.trigger (0, 1.0f, 9, jung::Timeline {});
            Audio out (2, 4000);
            out.clear();
            kit.renderVoice (0, out.channel (0), out.channel (1), 4000, jung::Timeline {});
            const auto l = impulses (out, 0);
            check (! l.empty() && std::abs (l[0].second - 0.5f) < 0.01f, "slice 10 has amplitude 0.5");
            same (data->playingHits.load(), 0, "hit released its sample when done");
        }

        section ("Identical output whatever the block sizes (sample voices)");
        {
            std::vector<Hit> hits;
            for (int i = 0; i < 12; ++i)
                hits.push_back ({ i * 0.05, 0, 0.5f + 0.04f * (float) i });
            TestJung a, b;
            setupSampleVoice (a, "factory:Test/Sine_44k");
            setupSampleVoice (b, "factory:Test/Sine_44k");
            const auto x = render (a, hits, 1.0, 512), y = render (b, hits, 1.0, 0);
            bool identical = true;
            for (int n = 0; n < x.frames() && identical; ++n)
                identical = x.at (0, n) == y.at (0, n);
            check (identical, "identical");
        }
    }
};

struct SampleManagementSuite final : Suite
{
    SampleManagementSuite() : Suite ("Sample management", "M2") {}

    void run() override
    {
        using Status = jung::SampleManager::Status;

        section ("A missing sample: silent voice, warning status, no crash, ID kept");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Kicks/NotInstalled");
            check (p.engine.getSamples().getStatus (0) == Status::missing, "missing");
            check (jung::text::contains (p.engine.getSamples().getError (0), "NotInstalled"), "the error names it");
            same (peak (render (p, { { 0.0, 0 } }, 0.2), 0, 2), 0.0f, "silent");

            const auto blob = p.saveState();
            TestJung q;
            q.loadState (blob);
            same (q.engine.getSamples().getSampleId (0), std::string ("factory:Kicks/NotInstalled"),
                  "the reference survives save/load on a machine without the file");
            check (q.engine.getSamples().getStatus (0) == Status::missing, "still missing");
        }

        section ("State saves sample IDs (not paths) and reloads them before returning");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k", 3);
            const auto blob = p.saveState();
            const auto tree = jung::xml::fromBinary (blob.data(), blob.size());
            const auto xml = tree ? jung::xml::write (*tree) : std::string();
            check (jung::text::contains (xml, "factory:Test/Sine_48k"), "the ID");
            check (! jung::text::contains (xml, testLibrary().string()), "no absolute path in the state");

            TestJung q;
            q.loadState (blob);
            check (q.engine.getSamples().getStatus (3) == Status::ok, "loaded synchronously");
            check (peak (render (q, { { 0.0, 3 } }, 0.3), 0, 2) > 0.4f, "plays");
        }

        section ("Asynchronous load from the UI happens off the calling thread");
        {
            TestJung p;
            p.setLayout (false);
            p.setVoice (0, jung::id::mode, 1.0f);
            p.engine.getSamples().setSampleAsync (0, "factory:Test/Sine_48k");
            same (p.engine.getSamples().getSampleId (0), std::string ("factory:Test/Sine_48k"), "ID at once");
            check (p.engine.getSamples().waitUntilIdle (5000), "idle");
            check (p.engine.getSamples().getStatus (0) == Status::ok, "loaded");
            check (peak (render (p, { { 0.0, 0 } }, 0.2), 0, 2) > 0.05f, "plays (voice 1 keeps its kick level and filter)");
        }

        section ("Swapping a playing sample: the old one is freed only after its hit ends");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            render (p, { { 0.0, 0 } }, 0.1);                       // hit is playing (0.5 s long)
            p.engine.getSamples().setSampleSync (0, "factory:Test/Clicks");
            same (p.engine.getSamples().collectGarbage(), 1, "old sample kept while playing");
            render (p, {}, 0.6, 512, false);                       // hit runs out
            same (p.engine.getSamples().collectGarbage(), 0, "then freed");
        }

        section ("Choosing (none) clears the voice");
        {
            TestJung p;
            setupSampleVoice (p, "factory:Test/Sine_48k");
            p.engine.getSamples().setSampleSync (0, {});
            check (p.engine.getSamples().getStatus (0) == Status::empty, "empty");
            same (peak (render (p, { { 0.0, 0 } }, 0.2), 0, 2), 0.0f, "silent");
        }
    }
};

//==============================================================================
// M3: mod matrix. Most tests play the 0.5 s, 440 Hz, amplitude 0.5 sine through a transparent voice, so every effect of
// a modulation is measurable.
struct ModMatrixSuite final : Suite
{
    ModMatrixSuite() : Suite ("Mod matrix", "M3") {}

    void run() override
    {
        using S = jung::ModSource;
        using D = jung::ModDest;
        const std::string sine = "factory:Test/Sine_48k";

        section ("Velocity -> Pitch: +12 st at full velocity, about +6 st at half");
        {
            auto rate = [&] (float vel)
            {
                TestJung p;
                setupSampleVoice (p, sine);
                setMod (p, 0, 0, S::velocity, D::pitch, 0.5f);
                return crossingRate (render (p, { { 0.0, 0, vel } }, 0.3), 0.01, 0.2);
            };
            const double full = rate (1.0f), half = rate (0.5f);
            note ("vel 127: " + jung::text::fixed (full, 0) + "/s, vel 64: " + jung::text::fixed (half, 0) + "/s");
            near (full, 1760.0, 20.0, "full");
            near (half, 880.0 * std::exp2 (24.0 * 0.5 * (64.0 / 127.0) / 12.0), 25.0, "half");
        }

        section ("Velocity -> Start skips into the sample");
        {
            TestJung p;
            setupSampleVoice (p, sine);
            setMod (p, 0, 0, S::velocity, D::start, 0.5f);
            near (lastSound (render (p, { { 0.0, 0 } }, 0.8)), 0.25, 0.005, "length");
        }

        section ("Velocity -> Decay lengthens the tail");
        {
            auto tail = [&] (float amount)
            {
                TestJung p;
                setupSampleVoice (p, sine);
                p.setVoice (0, jung::id::sampleHold, 50.0f);
                p.setVoice (0, jung::id::sampleDecay, 20.0f);
                setMod (p, 0, 0, S::velocity, D::decay, amount);
                return rmsOf (render (p, { { 0.0, 0 } }, 0.5), 0, 0.08, 0.15);
            };
            check (tail (1.0f) > 20.0 * tail (0.0f), "longer");
        }

        section ("LFO (square, 4 Hz, free) -> Level: silent, then doubled");
        {
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            setupSampleVoice (p, sine);
            p.setVoice (0, jung::id::lfoShape, 3.0f);
            p.setVoice (0, jung::id::lfoRate, 4.0f);
            setMod (p, 0, 0, S::lfo, D::level, -1.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.5);
            note ("rms first half-cycle " + jung::text::fixed (rmsOf (out, 0, 0.01, 0.12), 4)
                  + ", second " + jung::text::fixed (rmsOf (out, 0, 0.13, 0.24), 4));
            check (rmsOf (out, 0, 0.01, 0.12) < 0.001, "silent");
            near (rmsOf (out, 0, 0.13, 0.24), 0.707, 0.02, "doubled");
        }

        section ("LFO synced to 1/4 at 120 bpm = 0.5 s per cycle");
        {
            TestJung p;
            setupSampleVoice (p, sine);
            p.setVoice (0, jung::id::lfoShape, 3.0f);
            p.setVoice (0, jung::id::lfoSync, 5.0f);   // "1/4"
            setMod (p, 0, 0, S::lfo, D::level, -1.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.6);
            check (rmsOf (out, 0, 0.01, 0.24) < 0.001, "silent");
            check (rmsOf (out, 0, 0.26, 0.49) > 0.6, "loud");
        }

        section ("LFO retrigger restarts the cycle on each hit");
        {
            auto quietAfterHit = [&] (bool retrig)
            {
                TestJung p;
                setupSampleVoice (p, sine);
                p.setVoice (0, jung::id::lfoShape, 3.0f);
                p.setVoice (0, jung::id::lfoRate, 4.0f);
                p.setVoice (0, jung::id::lfoRetrig, retrig ? 1.0f : 0.0f);
                setMod (p, 0, 0, S::lfo, D::level, -1.0f);
                return rmsOf (render (p, { { 0.3, 0 } }, 0.8), 0, 0.385, 0.42);
            };
            // free: the cycle that began at 0.25 s turns loud at 0.375 s; retriggered: silent until 0.425 s
            check (quietAfterHit (false) > 0.5, "free");
            check (quietAfterHit (true) < 0.001, "retriggered");
        }

        section ("LFO -> Pan swings between the sides");
        {
            TestJung p;
            setupSampleVoice (p, sine);
            p.setVoice (0, jung::id::lfoShape, 3.0f);
            p.setVoice (0, jung::id::lfoRate, 4.0f);
            setMod (p, 0, 0, S::lfo, D::pan, 1.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.5);
            check (rmsOf (out, 0, 0.01, 0.12) < 0.001 && rmsOf (out, 1, 0.01, 0.12) > 0.4, "first half right");
            check (rmsOf (out, 1, 0.13, 0.24) < 0.001 && rmsOf (out, 0, 0.13, 0.24) > 0.4, "then left");
        }

        section ("Mod envelope -> Cutoff opens the filter at the start of the hit");
        {
            TestJung p;
            setupSampleVoice (p, sine);
            p.setVoice (0, jung::id::cutoff, 100.0f);
            p.setVoice (0, jung::id::modEnvDecay, 40.0f);
            setMod (p, 0, 0, S::envelope, D::cutoff, 1.0f);
            const auto out = render (p, { { 0.0, 0 } }, 0.5);
            const double early = rmsOf (out, 0, 0.002, 0.015), late = rmsOf (out, 0, 0.2, 0.4);
            note ("rms early " + jung::text::fixed (early, 4) + ", late " + jung::text::fixed (late, 4));
            check (early > 3.0 * late, "opens early");
        }

        section ("Random -> Pitch: differs per hit position, identical for the same position");
        {
            auto rate = [&] (double hitTime)
            {
                TestJung p;
                setupSampleVoice (p, sine);
                setMod (p, 0, 0, S::random, D::pitch, 0.25f);   // up to +-6 st
                return crossingRate (render (p, { { hitTime, 0 } }, hitTime + 0.3), hitTime + 0.01, hitTime + 0.2);
            };
            const double a = rate (0.0), b = rate (0.05), c = rate (0.1), again = rate (0.05);
            note ("rates " + jung::text::fixed (a, 0) + ", " + jung::text::fixed (b, 0) + ", " + jung::text::fixed (c, 0));
            check (std::abs (a - b) > 10.0 || std::abs (b - c) > 10.0, "hits differ");
            same (again, b, "same song position -> same random value");
            for (double r : { a, b, c })
                check (r > 880.0 * std::exp2 (-0.5) - 10.0 && r < 880.0 * std::exp2 (0.5) + 10.0, "within +-6 st");
        }

        section ("Channel aftertouch -> Level, smoothed");
        {
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            setupSampleVoice (p, sine);
            setMod (p, 0, 0, S::aftertouch, D::level, 1.0f);
            const auto out = render (p, { { 0.0, 0 }, { 0.1, 0, 1.0f, 127 } }, 0.5);
            near (rmsOf (out, 0, 0.02, 0.09), 0.354, 0.01, "before");
            near (rmsOf (out, 0, 0.2, 0.45), 0.707, 0.02, "pressed");
            // Smoothing (~15 ms): no jump in the first millisecond after the pressure arrives.
            check (rmsOf (out, 0, 0.1, 0.101) < 0.42, "rises gradually: " + jung::text::fixed (rmsOf (out, 0, 0.1, 0.101), 3));
        }

        section ("Poly aftertouch reaches only the voice of that note");
        {
            auto level = [&] (int pressedVoice)
            {
                TestJung p;
                p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
                setupSampleVoice (p, sine);
                setMod (p, 0, 0, S::aftertouch, D::level, 1.0f);
                return rmsOf (render (p, { { 0.0, 0 }, { 0.05, pressedVoice, 1.0f, 127, true } }, 0.4), 0, 0.15, 0.4);
            };
            near (level (0), 0.707, 0.02, "its own note");
            near (level (1), 0.354, 0.01, "another note");
        }

        section ("Modulated voices: identical output whatever the block sizes");
        {
            auto setup = [&] (TestJung& p)
            {
                p.setLayout (false);
                setupSampleVoice (p, sine, 2);
                p.setVoice (2, jung::id::lfoShape, 4.0f);              // S&H
                p.setVoice (2, jung::id::lfoSync, 7.0f);               // 1/16
                setMod (p, 2, 0, S::lfo, D::cutoff, -0.5f);
                setMod (p, 2, 1, S::random, D::pitch, 0.2f);
                setMod (p, 2, 2, S::aftertouch, D::level, 0.8f);
                setMod (p, 0, 0, S::envelope, D::pitch, 0.3f);        // synth kick
                setMod (p, 0, 1, S::lfo, D::pan, 0.7f);
                setMod (p, 1, 0, S::random, D::decay, 0.5f);          // synth snare
            };
            std::vector<Hit> hits;
            for (int i = 0; i < 24; ++i)
                hits.push_back ({ i * 0.0613, i % 3, 0.4f + 0.025f * (float) i });
            hits.push_back ({ 0.3, 0, 1.0f, 90 });
            hits.push_back ({ 0.9, 0, 1.0f, 20 });
            TestJung a, b;
            setup (a);
            setup (b);
            const auto x = render (a, hits, 2.0, 512), y = render (b, hits, 2.0, 0);
            bool identical = true;
            for (int ch = 0; ch < 2 && identical; ++ch)
                for (int n = 0; n < x.frames() && identical; ++n)
                    identical = x.at (ch, n) == y.at (ch, n);
            check (identical, "identical");
            check (peak (x, 0, 2) > 0.1f, "sounds");
        }

        section ("Bouncing from mid-song gives the same samples as playing from the start");
        {
            // Random pitch + free LFO on cutoff follow the host's song position, so a render that starts at 0.9 s
            // reproduces exactly what a render from 0 s produced there.
            auto setup = [&] (TestJung& p)
            {
                setupSampleVoice (p, sine);
                p.setVoice (0, jung::id::cutoff, 2000.0f);
                p.setVoice (0, jung::id::lfoRate, 3.0f);
                setMod (p, 0, 0, S::lfo, D::cutoff, 0.6f);
                setMod (p, 0, 1, S::random, D::pitch, 0.3f);
            };
            Transport headA, headB;
            TestJung a, b;
            a.transport = &headA;
            b.transport = &headB;
            setup (a);
            setup (b);
            const auto full = render (a, { { 1.0, 0 } }, 1.6);
            headB.sample = (int64_t) (0.9 * sr);
            const auto part = render (b, { { 0.1, 0 } }, 0.7, 333);
            bool identical = true;
            for (int n = 0; n < part.frames() && identical; ++n)
                identical = part.at (0, n) == full.at (0, n + (int) (0.9 * sr));
            check (identical, "identical");
            check (peak (part, 0, 2) > 0.1f, "sounds");
        }
    }
};

LibrarySuite librarySuite;
SamplePlaybackSuite samplePlaybackSuite;
SampleManagementSuite sampleManagementSuite;
ModMatrixSuite modMatrixSuite;
} // namespace
