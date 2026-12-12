// ToneCore's own tests (juce::UnitTest). tests/run_tests.sh builds and runs them; they must end with ALL TESTS PASSED.

#include <ToneCore/ToneCore.h>
#include <SampleCore/SampleCore.h>
#include "ToneGen.h"
#include <juce_core/juce_core.h>
#include <iostream>

namespace
{
juce::File outputDir;
constexpr double rate = 48000.0;

std::vector<float> sine (double hz, double amp, double seconds)
{
    std::vector<float> x ((size_t) (seconds * rate));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (amp * std::sin (2.0 * 3.14159265358979323846 * hz * (double) i / rate));
    return x;
}

double rmsDb (const std::vector<float>& x, size_t from)
{
    double s = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / (double) (x.size() - from));
}

// A good bass: the approved basses' mean shape (Targets.cpp), inside every range.
tonecore::Profile middleProfile()
{
    tonecore::Profile p;
    p.rate = rate;
    p.rmsDb = -20.0;
    p.bandDb = tonecore::targets (tonecore::Instrument::electricBass).shape;
    return tonecore::reshape (p, {});
}

tonecore::Profile bumped (const tonecore::Profile& p, double lowHz, double highHz, double db)
{
    std::array<double, tonecore::numBands> d {};
    for (int k = 0; k < tonecore::numBands; ++k)
        if (tonecore::bandCentre (k) >= lowHz && tonecore::bandCentre (k) < highHz)
            d[(size_t) k] = db;
    return tonecore::reshape (p, d);
}

// A bass line: plucked notes E1 .. E3 in a 2-octave run, each 0.5 s, mono, 48 kHz.
samplecore::Audio bassLine (double tuneCents = 0.0, double gain = 1.0)
{
    auto a = sctest::silence (11.0, rate, 1);
    double t = 0.3;
    for (int note : { 28, 31, 33, 35, 36, 38, 40, 43, 45, 47, 48, 50, 52, 40, 33, 28 })
    {
        sctest::Tone tone;
        tone.start = t;
        tone.dur = 0.5;
        tone.midi = note;
        tone.cents = tuneCents;
        sctest::render (a, tone);
        t += 0.62;
    }
    for (auto& v : a.channels[0])
        v = (float) (v * gain);
    return a;
}
}

struct EqTests final : juce::UnitTest
{
    EqTests() : juce::UnitTest ("Eq") {}
    void runTest() override
    {
        using namespace tonecore;
        beginTest ("Bands: +-12 dB at their frequency, 0 dB = untouched, the response matches what they do");
        {
            const auto x = sine (784.0, 0.1, 0.6);
            auto run = [&] (EqSettings s)
            {
                BassEq eq;
                eq.prepare();
                eq.update (s, rate);
                const auto on = BassEq::on (s);
                std::vector<float> y (x.size());
                for (size_t i = 0; i < x.size(); ++i)
                    y[i] = eq.process (x[i], on);
                return y;
            };
            const auto ref = rmsDb (x, 4800);
            EqSettings off;
            off.loMidFreqHz = 300.0f;
            expect (run (off) == x, "every band at 0 dB: the input exactly");
            EqSettings lo;
            lo.loMidGainDb = 12.0f; lo.loMidFreqHz = 784.0f;
            expectWithinAbsoluteError (rmsDb (run (lo), 4800) - ref, 12.0, 0.05);
            EqSettings hi;
            hi.hiMidGainDb = -12.0f; hi.hiMidFreqHz = 784.0f;
            expectWithinAbsoluteError (rmsDb (run (hi), 4800) - ref, -12.0, 0.05);
            EqSettings both;
            both.loMidGainDb = 4.0f; both.loMidFreqHz = 784.0f; both.hiMidGainDb = 5.0f; both.hiMidFreqHz = 784.0f;
            expectWithinAbsoluteError (rmsDb (run (both), 4800) - ref, 9.0, 0.05);
            for (auto s : { lo, hi, both })
                expectWithinAbsoluteError (BassEq::magnitudeDb (s, 784.0, rate), rmsDb (run (s), 4800) - ref, 0.05);
            EqSettings shelf;
            shelf.lowGainDb = -12.0f; shelf.lowFreqHz = 200.0f;
            const auto low = sine (41.0, 0.1, 1.0);
            BassEq eq;
            eq.prepare();
            eq.update (shelf, rate);
            std::vector<float> y (low.size());
            for (size_t i = 0; i < low.size(); ++i)
                y[i] = eq.process (low[i], BassEq::on (shelf));
            expectWithinAbsoluteError (rmsDb (y, 9600) - rmsDb (low, 9600), -12.0, 0.1);
            expectWithinAbsoluteError (BassEq::magnitudeDb (shelf, 41.0, rate), -12.0, 0.1);
        }
        beginTest ("The ladder's response: -12 dB at the cutoff (4 x -3), flat well below it");
        {
            expectWithinAbsoluteError (Ladder::magnitudeDb (1000.0, 0.0, 1000.0, rate), -12.0, 0.3);
            expectWithinAbsoluteError (Ladder::magnitudeDb (4000.0, 0.0, 100.0, rate), 0.0, 0.05);
            const auto x = sine (1000.0, 0.05, 0.5);
            Ladder l;
            l.setCoeffs (1000.0f, 0.0f, (float) rate);
            std::vector<float> y (x.size());
            for (size_t i = 0; i < x.size(); ++i)
                y[i] = l.process (x[i]);
            expectWithinAbsoluteError (rmsDb (y, 4800) - rmsDb (x, 4800), Ladder::magnitudeDb (1000.0, 0.0, 1000.0, rate), 0.2);
        }
    }
};
static EqTests eqTests;

struct ProfileTests final : juce::UnitTest
{
    ProfileTests() : juce::UnitTest ("Profile") {}
    void runTest() override
    {
        using namespace tonecore;
        beginTest ("A sine is all in its band; loudness of a mono 1 kHz sine at -20 dB is -20 LUFS");
        {
            const auto x = sine (1000.0, 0.1, 3.0);
            const auto p = measure ({ x }, rate);
            expectWithinAbsoluteError (p.bandDb[17], 0.0, 0.1);
            expect (p.bandDb[14] < -40.0 && p.bandDb[20] < -40.0);
            expectWithinAbsoluteError (p.centroidHz, 1000.0, 15.0);
            expectWithinAbsoluteError (p.loudnessLufs, -20.0, 0.3);
            expectWithinAbsoluteError (p.regionDb (700.0, 1400.0), 0.0, 0.1);
        }
        beginTest ("Reshape: a band raised 10 dB, the rest follow so the whole stays 0 dB");
        {
            auto p = middleProfile();
            std::array<double, numBands> d {};
            d[10] = 10.0;
            const auto q = reshape (p, d);
            double total = 0.0;
            for (double b : q.bandDb)
                total += std::pow (10.0, b / 10.0);
            expectWithinAbsoluteError (10.0 * std::log10 (total), 0.0, 0.01);
            expect (q.bandDb[10] - q.bandDb[12] > p.bandDb[10] - p.bandDb[12] + 9.9);
        }
        beginTest ("Pitch clarity: a plucked note's harmonics carry its pitch; a sine has none");
        {
            auto a = bassLine();
            const auto an = samplecore::analyse (a);
            std::vector<NoteSpan> spans;
            for (const auto& n : an.notes)
                if (! n.excluded && n.root >= 0)
                    spans.push_back ({ n.root, n.attack, n.end });
            const auto p = measure (a.channels, a.rate, spans);
            expect (p.hasClarity && p.notes.size() >= 12, "notes: " + juce::String ((int) p.notes.size()));
            const auto s = sine (55.0, 0.2, 1.0);
            const auto q = measure ({ s }, rate, { { 33, 0, (int) s.size() } });
            logMessage ("  pitch clarity: plucks " + juce::String (p.clarityDb, 1) + " dB, a sine " + juce::String (q.clarityDb, 1) + " dB");
            expect (q.clarityDb < -30.0 && p.clarityDb > q.clarityDb + 20.0);
        }
    }
};
static ProfileTests profileTests;

struct SuggestTests final : juce::UnitTest
{
    SuggestTests() : juce::UnitTest ("Suggest") {}
    void runTest() override
    {
        using namespace tonecore;
        const auto mid = middleProfile();
        ToneSettings flat;
        beginTest ("Each kind of bass: its approved basses' mean is inside every one of its ranges, and nothing to change");
        for (auto inst : allInstruments)
        {
            Profile p;
            p.rate = rate;
            p.rmsDb = -20.0;
            p.bandDb = targets (inst).shape;
            p = reshape (p, {});
            for (const auto& r : check (p, inst))
                expect (r.status == Status::ok, juce::String (instrumentName (inst)) + ": " + juce::String (r.name) + " " + juce::String (r.db, 1));
            expect (! suggest (p, flat, inst).changed, instrumentName (inst));
        }
        beginTest ("Guessing the kind from a name");
        {
            expect (guessInstrument ("Bass Fretless Flats Extra") == Instrument::fretlessBass);
            expect (guessInstrument ("My UPRIGHT take.wav") == Instrument::uprightBass);
            expect (guessInstrument ("Double Bass Pizz") == Instrument::uprightBass);
            expect (guessInstrument ("PBass Fingers Samples") == Instrument::electricBass);
        }
        beginTest ("The approved basses' mean: inside every range, nothing to change");
        {
            for (const auto& r : check (mid, Instrument::electricBass))
                expect (r.status == Status::ok, juce::String (r.name) + " " + juce::String (r.db, 1));
            const auto s = suggest (mid, flat, Instrument::electricBass);
            expect (! s.changed, s.reasons.empty() ? "" : juce::String (s.reasons.front()));
        }
        beginTest ("Mud (+8 dB at 140-330 Hz) -> a LoMID cut there; it lands the mud back in range");
        {
            const auto s = suggest (bumped (mid, 140.0, 330.0, 8.0), flat, Instrument::electricBass);
            expect (s.after.eq.loMidGainDb <= -2.0f, juce::String (s.after.eq.loMidGainDb));
            expect (s.after.eq.loMidFreqHz >= 150.0f && s.after.eq.loMidFreqHz <= 330.0f, juce::String (s.after.eq.loMidFreqHz));
            expect (s.after.eq.lowGainDb == 0.0f && s.after.eq.hiMidGainDb == 0.0f, "nothing else");
            for (const auto& r : s.checkAfter)
                if (r.id == RegionId::mud)
                    expect (r.offBy < 1.01, "mud after: " + juce::String (r.offBy, 1));
            expect (! s.reasons.empty() && juce::String (s.reasons[0]).contains ("Mud"));
        }
        beginTest ("Too much sub (+9 dB under 45 Hz) -> a LOW shelf cut");
        {
            const auto pb = bumped (mid, 0.0, 45.0, 9.0);
            const auto s = suggest (pb, flat, Instrument::electricBass);
            logMessage ("  sub region " + juce::String (pb.regionDb (17.0, 45.0), 1) + " bass " + juce::String (pb.regionDb (45.0, 140.0), 1)
                        + " (mid profile: " + juce::String (mid.regionDb (17.0, 45.0), 1) + ")");
            expect (s.after.eq.lowGainDb <= -3.0f && ! s.after.eq.lowBell, juce::String (s.after.eq.lowGainDb));
            expect (s.after.eq.lowFreqHz <= 100.0f);
        }
        beginTest ("A boomy band (+9 dB at 80 Hz alone) -> a LOW bell there, at most -6 dB");
        {
            const auto s = suggest (bumped (mid, 75.0, 85.0, 9.0), flat, Instrument::electricBass);
            expect (s.after.eq.lowGainDb >= -6.0f);
            expect (s.after.eq.lowGainDb <= -3.0f && s.after.eq.lowBell, juce::String (s.after.eq.lowGainDb));
            expect (s.after.eq.lowFreqHz >= 60.0f && s.after.eq.lowFreqHz <= 130.0f, juce::String (s.after.eq.lowFreqHz));
        }
        beginTest ("Too little twang (-15 dB at 1.4-3.6 kHz) -> a HiMID boost in the upper mids");
        {
            const auto s = suggest (bumped (mid, 1400.0, 3600.0, -15.0), flat, Instrument::electricBass);
            expect (s.after.eq.hiMidGainDb >= 3.0f, juce::String (s.after.eq.hiMidGainDb));
            expect (s.after.eq.hiMidFreqHz >= 1000.0f && s.after.eq.hiMidFreqHz <= 2500.0f, juce::String (s.after.eq.hiMidFreqHz));
        }
        beginTest ("A cutoff hiding the twang is opened first");
        {
            ToneSettings closed;
            closed.cutoffHz = 1200.0f;
            const auto p = reshape (mid, responseChange (flat, closed, rate));   // what a 1.2 kHz low-pass does to it
            const auto s = suggest (p, closed, Instrument::electricBass);
            expect (s.after.cutoffHz >= 5000.0f, juce::String (s.after.cutoffHz));
        }
        beginTest ("Too much top (+15 dB above 3.6 kHz) -> the cutoff lowered, not below 3 kHz");
        {
            const auto s = suggest (bumped (mid, 3600.0, 20000.0, 15.0), flat, Instrument::electricBass);
            expect (s.after.cutoffHz < 19999.0f && s.after.cutoffHz >= 3000.0f, juce::String (s.after.cutoffHz));
        }
        beginTest ("An existing LoMID boost elsewhere is replaced only with a note saying so");
        {
            ToneSettings used;
            used.eq.loMidGainDb = 4.0f;
            used.eq.loMidFreqHz = 900.0f;
            const auto p = reshape (bumped (mid, 140.0, 330.0, 8.0), responseChange (flat, used, rate));
            const auto s = suggest (p, used, Instrument::electricBass);
            expect (s.after.eq.loMidGainDb < 0.0f);
            bool noted = false;
            for (const auto& n : s.notes)
                noted = noted || juce::String (n).contains ("LoMID was");
            expect (noted);
        }
        beginTest ("Measured from audio: a bass line EQ'd with +9 dB at 250 Hz, matched to itself before: a LoMID cut near 250 Hz");
        {
            auto a = bassLine();
            const auto base = measure (a.channels, a.rate);
            ToneSettings muddy;
            muddy.eq.loMidGainDb = 9.0f;
            muddy.eq.loMidFreqHz = 250.0f;
            auto b = a;
            BassEq eq;
            eq.prepare();
            eq.update (muddy.eq, rate);
            for (auto& v : b.channels[0])
                v = eq.process (v, BassEq::on (muddy.eq));
            const auto pm = measure (b.channels, b.rate);
            const auto like = targetsAround (base, Instrument::electricBass);
            const auto s0 = suggest (base, flat, like, Instrument::electricBass), s1 = suggest (pm, flat, like, Instrument::electricBass);
            logMessage ("  mud of the plain line " + juce::String (base.regionDb (140, 450), 1) + " dB, EQ'd " + juce::String (pm.regionDb (140, 450), 1)
                        + "; LoMID suggested " + juce::String (s0.after.eq.loMidGainDb, 1) + " / " + juce::String (s1.after.eq.loMidGainDb, 1)
                        + " at " + juce::String (s1.after.eq.loMidFreqHz, 0) + " Hz");
            expect (! s0.changed, "the line matched to itself: nothing");
            expect (s1.after.eq.loMidGainDb <= -2.0f);
            expect (s1.after.eq.loMidFreqHz >= 180.0f && s1.after.eq.loMidFreqHz <= 350.0f, juce::String (s1.after.eq.loMidFreqHz));
            for (const auto& r : s1.checkAfter)
                if (r.id == RegionId::mud)
                    expect (r.offBy < 1.01, "mud after: " + juce::String (r.offBy, 1));
        }
    }
};
static SuggestTests suggestTests;

struct IssueTests final : juce::UnitTest
{
    IssueTests() : juce::UnitTest ("Issues") {}
    static bool has (const std::vector<tonecore::Issue>& v, tonecore::IssueKind k)
    {
        for (const auto& i : v)
            if (i.kind == k)
                return true;
        return false;
    }
    static juce::String list (const std::vector<tonecore::Issue>& v)
    {
        juce::StringArray s;
        for (const auto& i : v)
            s.add (juce::String (i.title) + " (" + juce::String (i.detail) + ")");
        return s.joinIntoString ("; ");
    }
    void runTest() override
    {
        using namespace tonecore;
        using K = IssueKind;
        auto run = [] (const samplecore::Audio& a)
        {
            const auto an = samplecore::analyse (a);
            return findIssues (a, &an, Instrument::electricBass);
        };
        beginTest ("A clean recording: no issues");
        {
            {
                const auto a = bassLine();
                const auto p = measure (a.channels, a.rate);
                juce::String b;
                for (int k = 0; k < 8; ++k)
                    b << juce::String (bandCentre (k), 0) << ":" << juce::String (p.bandDb[(size_t) k], 1) << " ";
                logMessage ("  low bands of the clean line: " + b);
            }
            const auto v = run (bassLine());
            expect (v.empty(), list (v));
        }
        beginTest ("Each planted fault is found");
        {
            {
                auto a = bassLine (0.0, 6.0);
                for (auto& x : a.channels[0]) x = std::clamp (x, -1.0f, 1.0f);
                expect (has (run (a), K::clipping), "clipping");
            }
            {
                auto a = bassLine();
                for (auto& x : a.channels[0]) x += 0.01f;
                expect (has (run (a), K::dcOffset), "DC");
            }
            {
                auto a = bassLine();
                const auto r = sine (12.0, 0.06, 11.0);
                for (size_t i = 0; i < a.channels[0].size() && i < r.size(); ++i) a.channels[0][i] += r[i];
                expect (has (run (a), K::rumble), "rumble: " + list (run (a)));
            }
            {
                auto a = bassLine();
                const auto h = sine (50.0, 0.002, 11.0);
                for (size_t i = 0; i < a.channels[0].size() && i < h.size(); ++i) a.channels[0][i] += h[i];
                expect (has (run (a), K::hum), "hum: " + list (run (a)));
            }
            {
                auto a = bassLine();
                uint32_t seed = 7;
                for (auto& x : a.channels[0])
                {
                    seed = seed * 1664525u + 1013904223u;
                    x += 0.004f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
                }
                expect (has (run (a), K::noiseFloor), "noise: " + list (run (a)));
            }
            {
                expect (has (run (bassLine (35.0)), K::outOfTune), "out of tune");
            }
            {
                auto a = bassLine();
                a.channels.push_back (a.channels[0]);
                for (auto& x : a.channels[1]) x = -x;
                expect (has (run (a), K::phase), "phase");
            }
            {
                auto a = bassLine();
                a.channels[0].resize ((size_t) (1.78 * rate));   // ends in the middle of the 3rd note (0.24 s into it)
                expect (has (run (a), K::cutTails), "cut tail: " + list (run (a)));
            }
            {
                auto a = bassLine();
                // every other note 18 dB down (but not so quiet it is left out)
                const double t0 = 0.3;
                for (int k = 1; k < 16; k += 2)
                    for (int i = (int) ((t0 + k * 0.62) * rate); i < (int) ((t0 + k * 0.62 + 0.6) * rate) && i < (int) a.channels[0].size(); ++i)
                        a.channels[0][(size_t) i] *= 0.15f;
                expect (has (run (a), K::unevenLevels), "uneven: " + list (run (a)));
            }
        }
    }
};
static IssueTests issueTests;

int main (int argc, char** argv)
{
    std::cout << "ToneCore " << tonecore::version << std::endl;
    outputDir = argc > 1 ? juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]))
                         : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ToneCoreTests");
    outputDir.createDirectory();
    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runAllTests();
    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
