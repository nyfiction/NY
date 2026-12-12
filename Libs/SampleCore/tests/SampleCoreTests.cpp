// SampleCore's own tests (juce::UnitTest), on generated notes with known answers. No recordings needed.
//
//   SampleCoreTests [outputDir]     (tests/run_tests.sh builds and runs it)
//     outputDir: where tests write their files (tones.wav: the generated recording, to listen to; a zone file).
// Exit code 0 and "ALL TESTS PASSED" = all passed.

#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <random>
#include <filesystem>
#include <SampleCore/SampleCore.h>
#include "TestRecording.h"

namespace
{
juce::File outputDir;

class NoteNameTests : public juce::UnitTest
{
public:
    NoteNameTests() : UnitTest ("Note names", "Core") {}

    void runTest() override
    {
        beginTest ("MIDI to name: sharps, C4 = 60");
        expectEquals (juce::String (samplecore::noteName (28).text()), juce::String ("E1"));
        expectEquals (juce::String (samplecore::noteName (60).text()), juce::String ("C4"));
        expectEquals (juce::String (samplecore::noteName (34).text()), juce::String ("A#1"));
        expectEquals (juce::String (samplecore::noteName (23).text()), juce::String ("B0"));
        expectEquals (juce::String (samplecore::noteName (0).text()), juce::String ("C-1"));

        beginTest ("Name to MIDI, round trip");
        expectEquals (samplecore::midiOf ("E1"), 28);
        expectEquals (samplecore::midiOf ("C#2"), 37);
        expectEquals (samplecore::midiOf ("Bb1"), 34);
        expectEquals (samplecore::midiOf ("C-1"), 0);
        expectEquals (samplecore::midiOf ("H2"), -1);
        expectEquals (samplecore::midiOf ("E"), -1);
        for (int m = 0; m < 128; ++m)
            expectEquals (samplecore::midiOf (samplecore::noteName (m).text()), m);
    }
};

// Jung's direct YIN difference (the double loop), to check the FFT version against.
double directCmndMin (const float* x, int length, double rate, double minHz, double maxHz, int& bestLag)
{
    const int maxLag = (int) std::ceil (rate / minHz), minLag = std::max (2, (int) std::floor (rate / maxHz));
    const int w = length - maxLag - 2;
    std::vector<double> d ((size_t) maxLag + 2, 0.0), cmnd (d.size(), 1.0);
    for (int tau = 1; tau <= maxLag + 1; ++tau)
        for (int j = 0; j < w; ++j)
            d[(size_t) tau] += ((double) x[j] - x[j + tau]) * ((double) x[j] - x[j + tau]);
    double running = 0.0;
    for (size_t tau = 1; tau < d.size(); ++tau)
    {
        running += d[tau];
        cmnd[tau] = running > 0.0 ? d[tau] * (double) tau / running : 1.0;
    }
    bestLag = minLag;
    for (int tau = minLag; tau <= maxLag; ++tau)
        if (cmnd[(size_t) tau] < 0.15)
        {
            while (tau + 1 <= maxLag && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                ++tau;
            bestLag = tau;
            return cmnd[(size_t) tau];
        }
    for (int tau = minLag; tau <= maxLag; ++tau)
        if (cmnd[(size_t) tau] < cmnd[(size_t) bestLag])
            bestLag = tau;
    return cmnd[(size_t) bestLag];
}

class PitchTests : public juce::UnitTest
{
public:
    PitchTests() : UnitTest ("YIN pitch", "Core") {}

    void runTest() override
    {
        const double rate = 48000.0;
        beginTest ("medianNote: of an even number of readings, the upper middle one (Jung's), not their mean");
        {
            // a vibrato tone: every 100 ms window reads a different pitch
            sctest::Tone v { 0.0, 1.0, 45 };
            v.vibratoCents = 40;
            v.vibratoHz = 3.0;
            auto audio = sctest::silence (1.2);
            sctest::render (audio, v);
            const auto m = audio.mono();
            for (const int to : { (int) (0.45 * rate), (int) (0.5 * rate) })   // 7 and 8 windows from 0.1 s
            {
                const int from = (int) (0.1 * rate), win = (int) (0.1 * rate), hop = (int) (0.05 * rate);
                std::vector<double> readings;
                for (int s = from; s + win <= to; s += hop)
                    if (const auto e = samplecore::pitch::yin (m.data() + s, win, rate, 25.0, 400.0); e.hz > 0.0 && e.clarity > 0.85)
                        readings.push_back (samplecore::pitch::hzToMidi (e.hz));
                std::sort (readings.begin(), readings.end());
                expect (readings.size() >= 3);
                if (readings.size() >= 3)
                    expectEquals (samplecore::pitch::medianNote (m.data(), from, to, rate, 25.0, 400.0), readings[readings.size() / 2],
                                  juce::String ((int) readings.size()) + " readings");
            }
        }

        beginTest ("FFT YIN = Jung's direct YIN");
        {
            std::mt19937 rng (7);
            std::normal_distribution<float> noise (0.0f, 0.05f);
            std::vector<float> x (4800);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (2.0 * M_PI * 73.0 * (double) i / rate) + 0.3 * std::sin (2.0 * M_PI * 146.0 * (double) i / rate)) + noise (rng);
            int lag = 0;
            const double cm = directCmndMin (x.data(), (int) x.size(), rate, 25.0, 400.0, lag);
            const auto e = samplecore::pitch::yin (x.data(), (int) x.size(), rate, 25.0, 400.0);
            expectWithinAbsoluteError (rate / e.hz, (double) lag, 0.6);   // the same dip (then interpolated)
            expectWithinAbsoluteError (e.clarity, 1.0 - cm, 0.02);
        }

        beginTest ("Known pitches within 1 cent (sines, 30-400 Hz)");
        for (double hz : { 30.87, 41.2, 55.0, 98.0, 261.63, 392.0 })
        {
            std::vector<float> x (4800);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (2.0 * M_PI * hz * (double) i / rate));
            const auto e = samplecore::pitch::yin (x.data(), (int) x.size(), rate, 25.0, 1000.0);
            expectWithinAbsoluteError (1200.0 * std::log2 (e.hz / hz), 0.0, 1.0);
            expect (e.clarity > 0.95);
        }
    }
};

class AnalysisTests : public juce::UnitTest
{
public:
    AnalysisTests() : UnitTest ("Analysis of generated notes", "Core") {}

    void runTest() override
    {
        using sctest::Tone;

        beginTest ("Silence has no notes");
        {
            const auto quiet = sctest::silence (2.0);
            expect (samplecore::findNotes (quiet.mono(), quiet.rate).empty());
        }

        std::vector<Tone> tones;
        std::vector<sctest::Expect> expects;
        const auto audio = sctest::testRecording (tones, expects);
        sctest::writeTestWav (audio, outputDir.getChildFile ("tones.wav"));

        const auto result = samplecore::analyse (audio);
        beginTest ("Every note found, at its onset");
        expectEquals ((int) result.notes.size(), (int) tones.size());
        if (result.notes.size() != tones.size())
        {
            for (const auto& n : result.notes)
                logMessage ("found at " + juce::String (n.onset / audio.rate, 3) + " s, " + juce::String (n.seconds, 3) + " s long");
            return;
        }
        for (size_t k = 0; k < tones.size(); ++k)
        {
            const auto& n = result.notes[k];
            const auto& e = expects[k];
            const auto name = "note " + juce::String ((int) k + 1) + " (" + juce::String (tones[k].start, 2) + " s)";
            expectWithinAbsoluteError (n.onset / audio.rate, tones[k].start, 0.01, name + " onset");
            expect (n.attack >= n.onset && n.attack - n.onset < (int) (0.006 * audio.rate), name + " attack");
            logMessage (name + ": " + (n.root >= 0 ? juce::String (samplecore::noteName (n.root).text()) : juce::String ("?"))
                        + " " + juce::String (n.cents, 1) + " c, " + samplecore::labelName (n.label) + ", " + juce::String (n.seconds, 2)
                        + " s, vib " + juce::String (n.vibratoDepth, 1) + " c " + juce::String (n.vibratoRate, 2) + " Hz, dep "
                        + juce::String (n.departure, 3) + ", purity " + juce::String (n.purity, 2)
                        + (n.reason.empty() ? juce::String() : ", " + juce::String (n.reason)));
            expectEquals (n.root, e.root, name + " root");
            expectEquals (juce::String (samplecore::labelName (n.label)), juce::String (samplecore::labelName (e.label)), name + " label");
            expect (n.isLong == e.isLong, name + " long/short");
            if (e.checkCents)
                expectWithinAbsoluteError ((double) n.cents, e.cents, 3.0, name + " cents");
            expect (n.excluded == (e.root < 0), name + " excluded");
        }

        beginTest ("Vibrato depth and rate, fall point, slide target, close notes");
        const auto& vib = result.notes[3];
        expectWithinAbsoluteError (vib.vibratoDepth, 40.0, 12.0);
        expectWithinAbsoluteError (vib.vibratoRate, 5.5, 0.8);
        expectWithinAbsoluteError ((double) std::abs (vib.cents), 0.0, 10.0);
        expectWithinAbsoluteError (result.notes[4].departure, 0.17, 0.05);
        expectEquals (result.notes[5].slideTo, 41);
        expectWithinAbsoluteError (result.notes[8].seconds, 0.2, 0.015);
        expect (result.notes[0].levelDb > -30.0f && result.notes[0].peakDb <= 0.0f);
        expect (result.notes[6].guessRoot >= 0 || result.notes[6].reason.size() > 0);

        beginTest ("Warnings: a pitch with no usable long take");
        std::vector<std::string> expected { "A1: no usable long take", "C2: no usable long take", "C3: no usable long take",
                                            "D2: no usable long take", "E2: no usable long take" };
        auto got = samplecore::warnings (result);
        std::sort (got.begin(), got.end());
        expect (got == expected, "warnings: " + juce::StringArray ([&] { juce::StringArray s; for (auto& w : got) s.add (w); return s; }()).joinIntoString ("; "));

        beginTest ("Label options (1.4.0): without harmonicsByAttack no note is a harmonic; applyLabels switches back and forth");
        {
            auto general = result;
            samplecore::applyLabels (general, { false });
            int harmonics = 0;
            for (size_t k = 0; k < result.notes.size(); ++k)
            {
                const auto& was = result.notes[k];
                const auto& now = general.notes[k];
                if (was.label == samplecore::Label::harmonic)
                {
                    ++harmonics;
                    expect (now.label == samplecore::Label::plain, "the G4 harmonic is a plain note: " + juce::String (samplecore::labelName (now.label)));
                }
                else
                    expect (now.label == was.label, "note " + juce::String ((int) k + 1) + " keeps its label");
            }
            expectEquals (harmonics, 1);
            samplecore::applyLabels (general);   // back to the default (the bass's)
            for (size_t k = 0; k < result.notes.size(); ++k)
                expect (general.notes[k].label == result.notes[k].label);
            // 1.5.0: a vibrato under the threshold is a plain note; deeper ones stay vibrato
            auto deep = result;
            samplecore::LabelOptions o;
            o.minVibratoCents = 60.0;
            samplecore::applyLabels (deep, o);
            for (size_t k = 0; k < result.notes.size(); ++k)
                if (result.notes[k].label == samplecore::Label::vibrato)
                    expect (deep.notes[k].label == (result.notes[k].vibratoDepth >= 60.0 ? samplecore::Label::vibrato : samplecore::Label::plain),
                            "the G2 vibrato (" + juce::String (result.notes[k].vibratoDepth, 1) + " c) under 60 c: plain");
            const auto direct = samplecore::analyse (audio, {}, { false });
            for (size_t k = 0; k < result.notes.size(); ++k)
                expect (direct.notes[k].label != samplecore::Label::harmonic);
        }

        beginTest ("A sung vibrato (1.3.0): scooping in from a semitone above, swinging 90 c around its pitch, no thump");
        {
            // the owner's voice: a pure, slowly decaying tone (no pluck below it, as a natural harmonic), starting a
            // semitone high and falling onto G3 at 0.3 s while a 90 c, 5 Hz vibrato swings around it; and an E4 with a
            // 70 c vibrato from the start
            auto voice = sctest::silence (6.0);
            Tone scoop { 0.5, 2.2, 55.0 };
            scoop.kind = sctest::Kind::sine;
            scoop.cents = 100.0;
            scoop.bendAt = 0.3;
            scoop.bendSemitones = -1.0;
            scoop.vibratoCents = 90.0;
            scoop.vibratoHz = 5.0;
            sctest::render (voice, scoop);
            Tone high { 3.3, 2.2, 64.0 };
            high.kind = sctest::Kind::sine;
            high.vibratoCents = 70.0;
            high.vibratoHz = 5.5;
            sctest::render (voice, high);
            const auto sung = samplecore::analyse (voice);
            expectEquals ((int) sung.notes.size(), 2);
            for (size_t k = 0; k < sung.notes.size(); ++k)
            {
                const auto& n = sung.notes[k];
                logMessage ("sung " + juce::String ((int) k + 1) + ": " + (n.root >= 0 ? juce::String (samplecore::noteName (n.root).text()) : juce::String ("?"))
                            + " " + juce::String (n.cents, 1) + " c, " + samplecore::labelName (n.label) + ", vib " + juce::String (n.vibratoDepth, 1)
                            + " c x" + juce::String (n.vibratoSwings) + ", dep " + juce::String (n.departure, 3) + ", low " + juce::String (n.attackLowDb, 1));
                expectEquals (juce::String (samplecore::labelName (n.label)), juce::String ("vibrato"));
                expectEquals (n.root, k == 0 ? 55 : 64);
                // (the E4, no scoop, is tuned as before: by its first 0.6 s, where a wide vibrato hasn't evened out yet;
                // not by the centre, which a bass vibrato bending only upwards would put 50 c sharp)
                expect (std::abs (n.cents) < (k == 0 ? 10.0f : 25.0f), "around its own pitch: " + juce::String (n.cents, 1) + " c");
                expect (n.slideTo < 0 && n.departure < 0.0, "no slide, no departure");
                expectWithinAbsoluteError (n.vibratoDepth, k == 0 ? 90.0 : 70.0, 20.0);
            }
        }

        beginTest ("1.6.0: tuneVibratoByCentre: a vibrato scooped into is tuned by what it holds");
        {
            // the owner's "G3": ~0.35 s low, then a wide vibrato around a pitch 1.5 semitones higher (A3 here)
            auto voice = sctest::silence (2.0);
            Tone t { 0.3, 1.0, 55.5 };
            t.kind = sctest::Kind::sine;
            t.bendAt = 0.3;
            t.bendSemitones = 1.5;
            t.vibratoCents = 55.0;
            t.vibratoHz = 4.5;
            sctest::render (voice, t);
            samplecore::LabelOptions general;
            general.harmonicsByAttack = false;
            general.minVibratoCents = 40.0;
            auto a = samplecore::analyse (voice, {}, general);
            expectEquals ((int) a.notes.size(), 1);
            if (a.notes.size() == 1)
            {
                const auto before = a.notes[0];
                logMessage ("as measured: " + juce::String (samplecore::noteName (before.root).text()) + " " + juce::String (before.cents, 1) + " c, "
                            + samplecore::labelName (before.label));
                general.tuneVibratoByCentre = true;
                samplecore::applyLabels (a, general);
                const auto& n = a.notes[0];
                logMessage ("by its held centre: " + juce::String (samplecore::noteName (n.root).text()) + " " + juce::String (n.cents, 1) + " c");
                if (n.label == samplecore::Label::vibrato)
                {
                    expectEquals (n.root, 57, "A3");
                    expect (std::abs (n.cents) < 15.0f, juce::String (n.cents, 1) + " c");
                }
                else
                    expect (false, "a vibrato: " + juce::String (samplecore::labelName (n.label)));
                samplecore::applyLabels (a, {});   // back: the tuning as measured
                expectEquals (a.notes[0].tunedNote, before.measuredNote);
                // 2.4.0: a vibrato under a raised minVibratoCents is plain - and still tuned by its centre
                general.minVibratoCents = 200.0;
                samplecore::applyLabels (a, general);
                expect (a.notes[0].label == samplecore::Label::plain, "plain under a raised threshold");
                expectEquals (a.notes[0].root, 57, "still A3: its centre");
            }
        }

        beginTest ("2.1.0: departByCentre: a scooped, wobbling sung note is long; a slide from a held note stays a slide");
        {
            auto rec = sctest::silence (6.0);
            Tone sung { 0.3, 0.8, 47.4 };   // scooped up 0.8 semitone, then a slow wide wobble (the owner's sung notes)
            sung.kind = sctest::Kind::sine;
            sung.bendAt = 0.08;
            sung.bendSemitones = 0.8;
            sung.vibratoCents = 55.0;
            sung.vibratoHz = 2.5;
            sctest::render (rec, sung);
            Tone slide { 2.5, 1.5, 50.0 };   // D3 held 0.4 s, then up a whole tone, held
            slide.kind = sctest::Kind::sine;
            slide.bendAt = 0.4;
            slide.bendSemitones = 2.0;
            sctest::render (rec, slide);
            samplecore::LabelOptions general;
            general.harmonicsByAttack = false;
            general.minVibratoCents = 40.0;
            general.tuneVibratoByCentre = true;
            auto a = samplecore::analyse (rec, {}, general);
            expectEquals ((int) a.notes.size(), 2);
            if (a.notes.size() == 2)
            {
                logMessage (juce::String ("as measured: ") + samplecore::labelName (a.notes[0].label) + ", " + samplecore::labelName (a.notes[1].label));
                const auto slideBefore = a.notes[1];
                general.departByCentre = true;
                samplecore::applyLabels (a, general);
                const auto& n = a.notes[0];
                logMessage (juce::String ("by the centre: ") + samplecore::labelName (n.label) + " " + samplecore::noteName (n.root).text()
                            + " " + juce::String (n.cents, 1) + " c; " + samplecore::labelName (a.notes[1].label));
                expect (n.label == samplecore::Label::plain || n.label == samplecore::Label::vibrato, "long, not leaving its note");
                expect (n.departure < 0.0 && n.slideTo < 0, "no departure left");
                expect (a.notes[1].label == slideBefore.label, "the slide from a held D3 unchanged");
                expectEquals (a.notes[1].slideTo, slideBefore.slideTo);
                samplecore::applyLabels (a, {});   // back: as measured
                expectEquals (a.notes[0].departure, a.notes[0].measuredDeparture);
            }
        }

        beginTest ("2.3.0: a sung note with a weak fundamental is one note, not the fifth of its 2nd and 3rd partials");
        {
            // the owner's sung A#4 read "A#5 + F6": its fundamental ~20 dB under a strong 2nd partial, the 3rd at half
            auto rec = sctest::silence (2.0);
            const double rate = rec.rate, f = 466.16;
            const double amps[] { 0.09, 1.0, 0.45, 0.05, 0.0, 0.02 };
            for (int k = (int) (0.3 * rate); k < (int) (1.5 * rate); ++k)
            {
                const double t = k / rate - 0.3;
                const double env = std::min (1.0, t / 0.04) * std::min (1.0, (1.2 - t) / 0.1);
                const double phase = 2.0 * juce::MathConstants<double>::pi * f * (t - 0.0014 * std::cos (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
                double v = 0.0;
                for (int h = 0; h < 6; ++h)
                    v += amps[h] * std::sin ((h + 1) * phase);
                for (auto& c : rec.channels)
                    c[(size_t) k] += (float) (0.25 * env * v);
            }
            const auto a = samplecore::analyse (rec);
            expectEquals ((int) a.notes.size(), 1);
            if (a.notes.size() == 1)
            {
                const auto& n = a.notes[0];
                logMessage (juce::String ("read: ") + samplecore::noteText (n) + ", " + samplecore::labelName (n.label));
                expect (n.label != samplecore::Label::chord && n.chordNotes.empty(), "not a chord");
                expectEquals (n.root, 70, "A#4");
            }
        }

        beginTest ("Kinds: a rise, chords (fifths, fourths in and out of tune, major thirds), kind names");
        {
            using sctest::Tone;
            auto rec = sctest::silence (12.5);
            Tone r { 0.5, 0.32, 43 };   // G2 short, rises a semitone as it ends
            r.bendAt = 0.17;
            r.bendSemitones = 1.0;
            sctest::render (rec, r);
            sctest::render (rec, { 1.6, 1.0, 40 });   // E2 + B2 (a fifth) at once (a lower fifth splits: see CLAUDE.md)
            sctest::render (rec, { 1.6, 1.0, 47 });
            sctest::render (rec, { 3.3, 1.0, 33 });   // A1 + C#2 (a major third) at once
            sctest::render (rec, { 3.3, 1.0, 37 });
            sctest::render (rec, { 4.8, 0.3, 40 });   // E2 alone: not a chord
            sctest::render (rec, { 5.6, 1.2, 49 });   // C#3 + F#3 (a fourth: one series at F#1, as the fretless double stops;
            sctest::render (rec, { 5.6, 1.2, 54 });   // a generated low F#2 + B2 splits, see CLAUDE.md)
            sctest::render (rec, { 7.3, 1.2, 46, -40 });   // A#2 + D#3, both 40 c flat (the fretless's)
            sctest::render (rec, { 7.3, 1.2, 51, -40 });
            sctest::render (rec, { 9.0, 1.2, 49 });        // C#3 + F#3 with the F#3 35 c sharp (a fretless fourth out of
            sctest::render (rec, { 9.0, 1.2, 54, 35 });    // true, as the Boutique's): one zone, retuned by the mean
            sctest::render (rec, { 10.7, 0.9, 45 });       // A2 + C#3: a low major third (its common series, 27.5 Hz,
            sctest::render (rec, { 10.7, 0.9, 49 });       // is under the single-series search's 28 Hz)
            const auto k = samplecore::analyse (rec);
            expectEquals ((int) k.notes.size(), 8);
            if (k.notes.size() != 8)
                for (const auto& n : k.notes)
                    logMessage ("  at " + juce::String (n.onset / rec.rate, 3) + " s, " + juce::String (n.seconds, 3) + " s, "
                                + juce::String (samplecore::noteText (n)) + " " + juce::String (samplecore::typeOf (n)));
            if (k.notes.size() == 8)
            {
                for (const auto& n : k.notes)
                    logMessage ("  " + juce::String (samplecore::noteText (n)) + " " + juce::String (samplecore::typeOf (n)) + ", dep "
                                + juce::String (n.departureCents, 0) + " c");
                expect (k.notes[0].label == samplecore::Label::rise && k.notes[0].root == 43 && k.notes[0].departureCents > 70.0);
                expectEquals (juce::String (samplecore::typeOf (k.notes[0])), juce::String ("short rise"));
                expect (k.notes[1].label == samplecore::Label::chord && k.notes[1].chordNotes == std::vector<int> { 40, 47 });
                expectEquals (juce::String (samplecore::noteText (k.notes[1])), juce::String ("E2+B2"));
                expectEquals (juce::String (samplecore::kindOf (k.notes[1])), juce::String ("chord"));
                expect (! k.notes[1].excluded && k.notes[1].root == 40 && std::abs (k.notes[1].cents) < 5.0f);
                expect (k.notes[2].label == samplecore::Label::chord && k.notes[2].chordNotes == std::vector<int> { 33, 37 });
                expect (k.notes[3].label == samplecore::Label::plain && k.notes[3].chordNotes.empty());
                expectEquals (juce::String (samplecore::kindOf (k.notes[3])), juce::String ("short"));
                expectEquals (juce::String (samplecore::noteText (k.notes[4])), juce::String ("C#3+F#3"), "a fourth");
                expectEquals (juce::String (samplecore::typeOf (k.notes[4])), juce::String ("long chord"));
                expectEquals (juce::String (samplecore::noteText (k.notes[5])), juce::String ("A#2+D#3"), "a flat fourth");
                expectWithinAbsoluteError ((double) k.notes[5].cents, -40.0, 8.0);
                expectEquals (juce::String (samplecore::noteText (k.notes[6])), juce::String ("C#3+F#3"), "an out-of-tune fourth");
                expect (k.notes[6].chordCents.size() == 2);
                if (k.notes[6].chordCents.size() == 2)
                {
                    expectWithinAbsoluteError ((double) k.notes[6].chordCents[0], 0.0, 6.0);
                    expectWithinAbsoluteError ((double) k.notes[6].chordCents[1], 35.0, 6.0);
                    expectWithinAbsoluteError ((double) k.notes[6].cents, 17.5, 5.0, "retuned by the mean");
                }
                expectEquals (juce::String (samplecore::noteText (k.notes[7])), juce::String ("A2+C#3"), "a low major third");
            }
            for (const auto& n : result.notes)
                expect (n.label != samplecore::Label::chord, "no chord among the single notes");
        }

        beginTest ("A low chord's beats don't split it; a re-plucked chord stays two");
        {
            auto rec = sctest::silence (6.0);
            sctest::render (rec, { 0.5, 1.4, 42 });    // F#2 + B2: beats every ~32 ms (it used to split at 0.77 s)
            sctest::render (rec, { 0.5, 1.4, 47 });
            sctest::render (rec, { 2.5, 1.2, 43 });    // G2 + C3 ...
            sctest::render (rec, { 2.5, 1.2, 48 });
            sctest::render (rec, { 3.5, 1.2, 43 });    // ... re-plucked 1 s later, still ringing
            sctest::render (rec, { 3.5, 1.2, 48 });
            const auto k = samplecore::analyse (rec);
            for (const auto& n : k.notes)
                logMessage ("  " + juce::String (n.onset / rec.rate, 3) + " s " + juce::String (n.seconds, 2) + " s " + juce::String (samplecore::noteText (n))
                            + " " + juce::String (samplecore::typeOf (n)));
            expectEquals ((int) k.notes.size(), 3);
            if (k.notes.size() == 3)
            {
                expectEquals (juce::String (samplecore::noteText (k.notes[0])), juce::String ("F#2+B2"));
                expectWithinAbsoluteError (k.notes[0].seconds, 1.4, 0.05, "one note, its whole length");
                expectEquals (juce::String (samplecore::noteText (k.notes[1])), juce::String ("G2+C3"));
                expectEquals (juce::String (samplecore::noteText (k.notes[2])), juce::String ("G2+C3"));
            }
        }

        beginTest ("Cancelling stops the analysis");
        int calls = 0;
        const auto cancelled = samplecore::analyse (audio, [&] (float) { return ++calls < 3; });
        expect (cancelled.cancelled);
        expectEquals (calls, 3);
    }

};

class ZoneTests : public juce::UnitTest
{
public:
    ZoneTests() : UnitTest ("The zone set and the zone file", "Zones") {}

    void runTest() override
    {
        using namespace samplecore;
        std::vector<sctest::Tone> tones;
        std::vector<sctest::Expect> expects;
        const auto in = sctest::testRecording (tones, expects);
        const auto an = analyse (in);
        expectEquals ((int) an.notes.size(), 14);
        const auto zs = renderZones (in, an, HeldChoice::vibratoElseLongPlain);
        const double rate = zs.rate;

        beginTest ("Every included take, by root, kind, time; held tags and kinds");
        {
            expectEquals (zs.zones(), 13);
            juce::StringArray order, kinds;
            for (int z = 0; z < zs.zones(); ++z)
            {
                order.add (juce::String (zs.roots[(size_t) z]) + "/" + juce::String (zs.tags[(size_t) z]));
                kinds.add (allKinds[zs.kinds[(size_t) z]]);
            }
            expectEquals (order.joinIntoString (" "), juce::String ("28/1 28/1 28/0 28/0 28/0 33/0 36/0 36/0 38/0 40/0 43/1 48/0 67/0"));
            expectEquals (kinds.joinIntoString (" "), juce::String ("long long short short short short short short short slide vibrato fall harmonic"));
            expect (zs.tagged);
        }

        std::vector<float> mono ((size_t) zs.frames());
        for (size_t i = 0; i < mono.size(); ++i)
            mono[i] = 0.5f * (zs.channels[0][i] + zs.channels[1][i]);
        auto zonePitch = [&] (int z, int from, int to)
        {
            const double hz = pitch::midiToHz (zs.roots[(size_t) z]);
            return pitch::medianNoteOrShort (mono.data(), from, to, rate, std::max (25.0, hz / 2.5), hz * 1.5);
        };

        beginTest ("Each zone in tune (5 c), equally loud (0.5 dB), starting from silence; the whole at -1 dBFS");
        {
            float peak = 0.0f;
            for (const auto& c : zs.channels)
                for (float v : c)
                    peak = std::max (peak, std::abs (v));
            expectWithinAbsoluteError (20.0f * std::log10 (peak), -1.0f, 0.01f);
            std::vector<double> levels;
            for (int z = 0; z < zs.zones(); ++z)
            {
                const int a = zs.slices[(size_t) z], e = zs.zoneEnd (z), root = zs.roots[(size_t) z];
                expectEquals (mono[(size_t) a], 0.0f, "zone " + juce::String (z) + " starts at silence (fade-in)");
                // a whole slide / rise / fall: in tune before it moves
                const auto& n = an.notes[(size_t) zs.noteIndex[(size_t) z]];
                const int until = keptWhole (n) && n.departure >= 0.0
                                    ? a + (int) ((n.onset - n.attack + n.departure * rate) / std::exp2 ((n.root - n.tunedNote) / 12.0))
                                    : a + (int) (0.6 * rate);
                const double note = zonePitch (z, a, std::min (e, until));
                expect (note > 0.0, "zone " + juce::String (z) + " has a pitch");
                if (note > 0.0)
                    expectWithinAbsoluteError ((note - 12.0 * std::round ((note - root) / 12.0) - root) * 100.0, 0.0, 5.0,
                                               "zone " + juce::String (z) + " in tune");
                double ss = 0.0;
                const int m = std::min (e - a, (int) (0.3 * rate));
                for (const auto& c : zs.channels)
                    for (int i = a; i < a + m; ++i)
                        ss += (double) c[(size_t) i] * c[(size_t) i];
                levels.push_back (10.0 * std::log10 (ss / (2.0 * m)));
            }
            for (double l : levels)
                expectWithinAbsoluteError (l, levels[0], 0.5, "equal loudness");
        }

        beginTest ("A fall and a slide are kept whole, the slide ending on its new note");
        {
            const int fallZone = 11, slideZone = 9;
            const auto& fall = an.notes[(size_t) zs.noteIndex[fallZone]];
            const auto& slide = an.notes[(size_t) zs.noteIndex[slideZone]];
            expectEquals ((int) fall.label, (int) Label::fall);
            expectEquals ((int) slide.label, (int) Label::slide);
            const double fallRatio = std::exp2 ((fall.root - fall.tunedNote) / 12.0);
            const int fallWhole = (int) ((fall.end - fall.attack + 0.002 * rate) / fallRatio);
            const int fallLen = zs.zoneEnd (fallZone) - zs.slices[fallZone];
            expect (std::abs (fallLen - fallWhole) < 8, "the fall is whole: " + juce::String (fallLen) + " vs " + juce::String (fallWhole));
            const double ratio = std::exp2 ((slide.root - slide.tunedNote) / 12.0);
            const int whole = (int) ((slide.end - slide.attack + 0.002 * rate) / ratio);
            const int len = zs.zoneEnd (slideZone) - zs.slices[slideZone];
            expect (std::abs (len - whole) < 8, "the slide is whole: " + juce::String (len) + " vs " + juce::String (whole));
            const int a = zs.slices[slideZone];
            const double before = zonePitch (slideZone, a, a + (int) (0.4 * rate));
            const double after = zonePitch (slideZone, a + (int) (0.6 * rate), zs.zoneEnd (slideZone));
            expectWithinAbsoluteError (before, (double) slide.root, 0.05, "starts on its root");
            expectWithinAbsoluteError (after, (double) slide.root + 1.0, 0.1, "ends a semitone up (F2)");
            expect (keptWhole (slide) && keptWhole (fall));
            auto rise = fall;
            rise.label = Label::rise;
            auto released = slide;   // a long plain note leaving as it is released: still trimmed
            released.label = Label::plain;
            expect (keptWhole (rise) && ! keptWhole (released));
        }

        beginTest ("Held choice: the take a choice passes over stays in, as 0");
        {
            const auto vib = zoneTags (an, HeldChoice::vibratoElseLongPlain);
            const auto plain = zoneTags (an, HeldChoice::longPlainOnly);
            expectEquals (vib[3], 1);
            expectEquals (plain[3], 1);
            expectEquals (vib[0], 1);
            expectEquals (vib[6], -1);   // the unclear clang
            expectEquals (vib[1], 0);
            auto both = an;
            both.notes[0].label = Label::vibrato;   // E1: now a vibrato (note 1) and a long plain (note 11)
            const auto v2 = zoneTags (both, HeldChoice::vibratoElseLongPlain);
            const auto p2 = zoneTags (both, HeldChoice::longPlainOnly);
            expectEquals (v2[0], 1);
            expectEquals (v2[10], 0);
            expectEquals (p2[0], 0);
            expectEquals (p2[10], 1);
            expectEquals (renderZones (in, both, HeldChoice::vibratoElseLongPlain).zones(), 13);
        }

        beginTest ("renderTakes: every take, by kind, tag = the kind");
        {
            const auto takes = renderTakes (in, an);
            expectEquals (takes.zones(), 13);
            for (int z = 0; z < takes.zones(); ++z)
            {
                expectEquals (takes.tags[(size_t) z], takes.kinds[(size_t) z]);
                if (z > 0)
                    expect (takes.kinds[(size_t) z] >= takes.kinds[(size_t) z - 1]);
            }
        }

        beginTest ("Zone file: written and read back (scheme 2)");
        {
            const auto dir = outputDir.getChildFile ("zones");
            dir.deleteRecursively();
            dir.createDirectory();
            const auto wav = dir.getChildFile ("Test Tones Multi.wav");
            juce::String error;
            expect (writeZoneFile (zs, wav, HeldChoice::longPlainOnly, 16, false, error), error);
            const auto json = juce::JSON::parse (wav.withFileExtension ("json"));
            expectEquals (json["file"].toString(), wav.getFileName());
            expectEquals ((int) json["zoneScheme"], 2);
            expectEquals (json["heldChoice"].toString(), juce::String ("plain"));
            expectEquals (dir.getNumberOfChildFiles (juce::File::findFiles, "*.tmp*"), 0, "no temp files left");
            ZoneFile back;
            expect (readZoneFile (wav.withFileExtension ("json"), back, error), error);
            expectEquals (back.scheme, 2);
            expect (back.held == HeldChoice::longPlainOnly);
            expectEquals (back.bits, 24, "24-bit at least");
            expect (back.zones.slices == zs.slices && back.zones.roots == zs.roots && back.zones.tags == zs.tags
                    && back.zones.kinds == zs.kinds && back.zones.chordNotes == zs.chordNotes && back.zones.tagged);
            expectEquals (back.zones.frames(), zs.frames());
            float worst = 0.0f;
            for (size_t c = 0; c < zs.channels.size(); ++c)
                for (size_t i = 0; i < zs.channels[c].size(); ++i)
                    worst = std::max (worst, std::abs (back.zones.channels[c][i] - zs.channels[c][i]));
            expect (worst < 2.0e-7f, "samples within 24-bit rounding: " + juce::String (worst));
            ZoneFile none;
            expect (! readZoneFile (dir.getChildFile ("missing.json"), none, error));
            expect (! json.getDynamicObject()->hasProperty ("generated"), "2.5.0: no generated zones, no \"generated\" key");
            expect (std::all_of (back.zones.generated.begin(), back.zones.generated.end(), [] (int g) { return g == 0; })
                    && (int) back.zones.generated.size() == zs.zones(), "read back: every zone recorded");
            {   // 2.5.0: a generated zone (a note made by shifting another) is marked, and read back so
                auto withGenerated = zs;
                withGenerated.generated.assign ((size_t) zs.zones(), 0);
                withGenerated.generated[1] = 5;
                withGenerated.generated[2] = -5;
                const auto wav2 = dir.getChildFile ("Generated Multi.wav");
                expect (writeZoneFile (withGenerated, wav2, HeldChoice::longPlainOnly, 16, false, error), error);
                const auto json2 = juce::JSON::parse (wav2.withFileExtension ("json"));
                expect (json2["generated"].isArray() && (int) json2["generated"][1] == 5 && (int) json2["generated"][2] == -5);
                ZoneFile back2;
                expect (readZoneFile (wav2.withFileExtension ("json"), back2, error), error);
                expect (back2.zones.generated == withGenerated.generated, "the shifts read back");
            }

            // 1.7.0: the zones read back as `processed` notes (a Chop preset): rendered again, the same zones
            Audio doc;
            doc.rate = back.zones.rate;
            doc.channels = back.zones.channels;
            Analysis notes;
            notes.rate = doc.rate;
            for (int z = 0; z < back.zones.zones(); ++z)
            {
                Note n;
                n.onset = back.zones.slices[(size_t) z];
                n.attack = n.onset + (int) std::lround (0.002 * doc.rate);
                n.end = back.zones.zoneEnd (z);
                n.root = back.zones.roots[(size_t) z];
                n.tunedNote = n.root;
                n.processed = true;
                const juce::String k = allKinds[back.zones.kinds[(size_t) z]];
                n.label = k == "vibrato" ? Label::vibrato : k == "slide" ? Label::slide : k == "fall" ? Label::fall
                        : k == "harmonic" ? Label::harmonic : Label::plain;
                n.isLong = k == "long" || k == "vibrato" || k == "slide" || k == "harmonic";
                if (k == "slide")
                    n.slideTo = n.root + 1;
                if (k == "fall")
                    n.departure = 0.1;   // (kept whole: a processed note is never trimmed again either)
                notes.notes.push_back (n);
            }
            const auto again = renderZones (doc, notes, HeldChoice::longPlainOnly);
            expect (again.slices == back.zones.slices && again.roots == back.zones.roots && again.kinds == back.zones.kinds,
                    "the same zones, in the same order");
            float diff = 0.0f;
            for (size_t c = 0; c < again.channels.size(); ++c)
                for (size_t i = 0; i < std::min (again.channels[c].size(), back.zones.channels[c].size()); ++i)
                    diff = std::max (diff, std::abs (again.channels[c][i] - back.zones.channels[c][i]));
            expect (diff < 1.0e-6f, "copied as they are (only the -1 dBFS scaling again): " + juce::String (diff));
        }

        beginTest ("An end click is found within 4 ms");
        {
            auto clicky = sctest::silence (2.5);
            sctest::render (clicky, { 0.5, 1.2, 28 });
            const int at = (int) (1.6 * clicky.rate);   // 1.1 s into the note, a 0.2 ms finger click
            for (int i = 0; i < 10; ++i)
                for (auto& c : clicky.channels)
                    c[(size_t) (at + i)] += (i % 2 == 0 ? 0.25f : -0.25f);
            const auto ca = analyse (clicky);
            expectEquals ((int) ca.notes.size(), 1);
            if (ca.notes.size() == 1)
                expect (ca.notes[0].endClick > at - (int) (0.004 * clicky.rate) && ca.notes[0].endClick <= at);
            for (const auto& n : an.notes)
                expectEquals (n.endClick, -1, "clean note at " + juce::String (n.onset / in.rate, 2) + " s");
        }

        beginTest ("High-pass at 20 Hz: 5 Hz down 24 dB+, 100 Hz within 0.2 dB");
        {
            auto level = [] (double hz)
            {
                std::vector<float> x (96000);
                for (size_t i = 0; i < x.size(); ++i)
                    x[i] = (float) std::sin (2.0 * M_PI * hz * (double) i / 48000.0);
                dsp::highPass (x, 48000.0, 20.0);
                double ss = 0.0;
                for (size_t i = 48000; i < x.size(); ++i)
                    ss += (double) x[i] * x[i];
                return 10.0 * std::log10 (ss / 48000.0 / 0.5);
            };
            expect (level (5.0) < -24.0);
            expectWithinAbsoluteError (level (100.0), 0.0, 0.2);
        }
    }
};

// 1.8.0: chords (Chop's Chords instrument)
class ChordTests : public juce::UnitTest
{
public:
    ChordTests() : juce::UnitTest ("Chords", "SampleCore") {}

    // a strummed chord: each string a plucked tone `gap` seconds after the last
    static void strum (samplecore::Audio& a, double start, std::initializer_list<int> notes, double gap, double dur = 2.0)
    {
        double t = start;
        for (int m : notes)
        {
            sctest::Tone tone;
            tone.start = t;
            tone.dur = dur - (t - start);
            tone.midi = m;
            sctest::render (a, tone);
            t += gap;
        }
    }

    void runTest() override
    {
        using namespace samplecore;
        beginTest ("Qualities, names, distances");
        {
            ChordInfo c;
            c.root = 0;
            c.quality = chordQualityIndex ("maj7");
            c.bass = 52;   // E3
            expect (chordName (c) == "Cmaj7/E", chordName (c));
            expectEquals (chordQualityDistance (chordQualityIndex ("maj"), chordQualityIndex ("maj7")), 1);
            expectEquals (chordQualityDistance (chordQualityIndex ("maj"), chordQualityIndex ("min")), 2);
            expectEquals (chordQualityDistance (chordQualityIndex ("min7"), chordQualityIndex ("min7")), 0);
        }

        beginTest ("Keys: one key = its major chord; triads, sevenths, inversions, sus, power chords");
        {
            auto read = [] (std::vector<int> keys) { ChordInfo c; identifyChord (keys, c); return c; };
            auto c = read ({ 62 });
            expect (chordName (c) == "D" && c.rootNote == 62 && c.inversion == 0, chordName (c));
            c = read ({ 60, 64, 67 });
            expect (chordName (c) == "C" && c.rootNote == 60, chordName (c));
            c = read ({ 64, 67, 72 });   // C first inversion
            expect (chordName (c) == "C/E" && c.inversion == 1 && c.rootNote == 60, juce::String (chordName (c)) + " " + juce::String (c.rootNote));
            c = read ({ 57, 60, 64, 67 });
            expect (chordName (c) == "Am7", chordName (c));
            c = read ({ 60, 64, 67, 69 });   // the same notes from C: Am7 over C (1.10.0: the commoner chord, as charts name it)
            expect (chordName (c) == "Am7/C", chordName (c));
            c = read ({ 57, 59, 64 });       // A B E: Esus4 over A, not Asus2 (1.10.0)
            expect (chordName (c) == "Esus4/A", chordName (c));
            c = read ({ 48, 51, 55, 59 });   // 1.10.0: minor-major seventh
            expect (chordName (c) == "CmMaj7", chordName (c));
            c = read ({ 55, 60, 62 });
            expect (chordName (c) == "Gsus4", chordName (c));
            c = read ({ 45, 52 });
            expect (chordName (c) == "A5", chordName (c));
            c = read ({ 60, 63, 67, 70 });
            expect (chordName (c) == "Cm7", chordName (c));
            c = read ({ 60, 64 });   // a third alone: the major chord it belongs to
            expect (chordName (c) == "C", chordName (c));
        }

        beginTest ("A double stop whose upper note has a weak fundamental (1.11.0): A#2 + C#3 is a chord, not A#1");
        {
            // steady partials at the levels measured in the owner's take (power, dB under the strongest): A#2's series
            // 0 -2 -9 -15 -21 -21, C#3's -13 -11 -14 -19 -26 (its fundamental 2.5 % of the energy, its own partials 9 %)
            auto audio = sctest::silence (3.6, 48000.0, 1);
            const double lowHz = 440.0 * std::exp2 ((46 - 69) / 12.0), highHz = 440.0 * std::exp2 ((49 - 69) / 12.0);
            const double lowDb[] { 0, -2, -9, -15, -21, -21 }, highDb[] { -13, -11, -14, -19, -26 };
            auto& x = audio.channels[0];
            for (size_t i = (size_t) (0.3 * 48000); i < (size_t) (3.3 * 48000); ++i)
            {
                const double t = (double) i / 48000.0, env = std::min ({ 1.0, (t - 0.3) / 0.005, (3.3 - t) / 0.05 }) * std::exp (-(t - 0.3) / 2.5);
                double v = 0.0;
                for (int k = 0; k < 6; ++k)
                    v += std::pow (10.0, lowDb[k] / 20.0) * std::sin (2.0 * M_PI * lowHz * (k + 1) * t);
                for (int k = 0; k < 5; ++k)
                    v += std::pow (10.0, highDb[k] / 20.0) * std::sin (2.0 * M_PI * highHz * (k + 1) * t + 0.7 * k);
                x[i] += (float) (0.2 * env * v);
            }
            const auto a = analyse (audio);
            expect (a.notes.size() == 1 && a.notes[0].label == Label::chord && a.notes[0].chordNotes == std::vector<int> { 46, 49 },
                    a.notes.empty() ? juce::String ("no note") : juce::String (noteText (a.notes[0])) + " " + labelName (a.notes[0].label));
        }

        beginTest ("Strummed takes read as chords (root, quality, bass, inversion, position); a strum at 0 s; a slow strum is one take");
        {
            auto audio = sctest::silence (14.0, 48000.0, 1);
            strum (audio, 0.0, { 48, 52, 55, 60, 64 }, 0.03);         // C (C3 E3 G3 C4 E4), from the very start
            strum (audio, 2.5, { 45, 52, 55, 60, 64 }, 0.03);         // Am7 (A2 E3 G3 C4 E4)
            strum (audio, 5.0, { 43, 50, 55, 60 }, 0.03);             // Gsus4 (G2 D3 G3 C4)
            strum (audio, 7.5, { 40, 48, 55, 60, 64 }, 0.09);         // C/E (E2 C3 G3 C4 E4), a slow strum (0.36 s)
            strum (audio, 10.0, { 60, 64, 67, 71 }, 0.03);            // Cmaj7, higher
            const auto a = chordAnalysis (audio, analyse (audio));
            expect (a.chordMode);
            const char* want[] { "C", "Am7", "Gsus4", "C/E", "Cmaj7" };
            const int bass[] { 48, 45, 43, 40, 60 }, inversion[] { 0, 0, 0, 1, 0 }, rootNote[] { 48, 45, 43, 36, 60 };
            int found = 0;
            for (const auto& n : a.notes)
                if (! n.excluded)
                    ++found;
            expectEquals (found, 5);
            for (int k = 0, i = 0; k < (int) a.notes.size() && i < 5; ++k)
            {
                const auto& n = a.notes[(size_t) k];
                if (n.excluded)
                    continue;
                expect (chordName (n.chord) == want[i], juce::String (want[i]) + " read " + juce::String (chordName (n.chord)));
                expectEquals (n.chord.bass, bass[i]);
                expectEquals (n.chord.inversion, inversion[i]);
                expectEquals (n.chord.rootNote, rootNote[i]);
                expectEquals (n.root, rootNote[i]);
                expect (n.label == Label::chord && kindOf (n) == "chord" && typeOf (n) == "chord");
                expect (std::abs (n.cents) < 5.0f, "in tune: " + juce::String (n.cents, 1));
                expect (std::abs (n.onset / a.rate - 2.5 * i) < 0.03, "at its strum: " + juce::String (n.onset / a.rate, 3));
                ++i;
            }
            for (const auto& n : a.notes)   // 1.9.0: a chord is several series: none explains most, two notes or more off the lowest's partials
                if (! n.excluded)
                    expect (n.chord.foreignNotes >= 1 && n.chord.allNotes > 0.9f, chordName (n.chord) + ": foreign "
                            + std::to_string (n.chord.foreignNotes) + ", all " + std::to_string (n.chord.allNotes));
            {   // and a single plucked note is one series, nothing foreign
                auto one = sctest::silence (3.0, 48000.0, 1);
                sctest::Tone t;
                t.start = 0.2;
                t.dur = 2.0;
                t.midi = 40;
                sctest::render (one, t);
                ChordInfo c;
                expect (detectChordInfo (one.mono(), (int) (0.2 * one.rate), (int) (2.2 * one.rate), one.rate, c));
                expect (c.oneSeries > 0.9f && c.foreignNotes == 0, "a single E2: one series " + std::to_string (c.oneSeries)
                        + ", foreign " + std::to_string (c.foreignNotes));
            }
            const auto& high = a.notes.back(), low = a.notes.front();
            expect (high.chord.position > low.chord.position + 8.0, "the higher chord's position is higher");
            expect (warnings (a).empty());

            // the zone file keeps each chord (and a file without chords has no "chords" entry)
            const auto zs = renderZones (audio, a, HeldChoice::vibratoElseLongPlain);
            juce::String error;
            const auto wav = outputDir.getChildFile ("Chords Multi.wav");
            expect (writeZoneFile (zs, wav, HeldChoice::vibratoElseLongPlain, 24, false, error), error);
            expect (juce::JSON::parse (wav.withFileExtension ("json"))["chords"].isArray());
            ZoneFile back;
            expect (readZoneFile (wav.withFileExtension ("json"), back, error), error);
            expectEquals (back.zones.zones(), 5);
            for (int z = 0; z < back.zones.zones(); ++z)
            {
                const auto& c = back.zones.chordInfo[(size_t) z];
                const auto& orig = zs.chordInfo[(size_t) z];
                expect (c.valid() && chordName (c) == chordName (orig) && c.rootNote == orig.rootNote && c.bass == orig.bass
                        && c.inversion == orig.inversion && c.notes == orig.notes && std::abs (c.position - orig.position) < 0.01);
                expectEquals (back.zones.kinds[(size_t) z], kindIndex (a.notes[0]));
            }
        }
    }
};


// 1.12.0: sung phrases kept whole (joinPhrases)
class PhraseTests : public juce::UnitTest
{
public:
    PhraseTests() : juce::UnitTest ("Phrases", "SampleCore") {}

    // "ma ma ma ma ma": 5 syllables of 0.3 s, each an "m" (60 ms, 12 dB down) then an "a" rising in 10 ms
    static void phrase (samplecore::Audio& a, double start, double hz)
    {
        auto& x = a.channels[0];
        for (int s = 0; s < 5; ++s)
            for (int i = 0; i < (int) (0.3 * a.rate); ++i)
            {
                const double t = i / a.rate, at = start + s * 0.3 + t;
                const int k = (int) (at * a.rate);
                if (k >= (int) x.size())
                    return;
                const double level = t < 0.06 ? 0.25 : t < 0.07 ? 0.25 + 0.75 * (t - 0.06) / 0.01 : 1.0;
                double v = 0.0;
                for (int h = 1; h <= 5; ++h)
                    v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * h * at) / h;
                x[(size_t) k] += (float) (0.2 * level * v * (1.0 + 0.02 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * at)));
            }
    }

    // a tone (5 harmonics) between two times, its level held
    static void tone (samplecore::Audio& a, double from, double to, double hz, double amp = 0.2)
    {
        auto& x = a.channels[0];
        for (int k = (int) (from * a.rate); k < (int) (to * a.rate) && k < (int) x.size(); ++k)
        {
            const double at = k / a.rate;
            double v = 0.0;
            for (int h = 1; h <= 5; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * h * at) / h;
            x[(size_t) k] += (float) (amp * v);
        }
    }

    void runTest() override
    {
        using namespace samplecore;
        Audio a;
        a.rate = 48000.0;
        a.channels.assign (1, std::vector<float> ((size_t) (8.0 * a.rate)));
        juce::Random rnd (11);
        for (int i = (int) (0.2 * a.rate); i < (int) (0.45 * a.rate); ++i)   // a breath, ~-50 dBFS
            a.channels[0][(size_t) i] = 0.004f * (rnd.nextFloat() * 2.0f - 1.0f);
        phrase (a, 0.5, 392.0);        // G4 "ma" x5, 0.5-2.0 s
        phrase (a, 2.0, 523.25);       // C5 "ma" x5 right after it, 2.0-3.5 s (no silence: the same sample, 1.13.0)
        tone (a, 4.0, 4.4, 330.0);     // E4 "ta", 50 ms closure ("g"), E4 "ga"...: one sample
        tone (a, 4.45, 4.8, 330.0);
        tone (a, 4.85, 5.3, 330.0);
        tone (a, 5.5, 6.0, 330.0);     // 200 ms of silence before it: a new sample

        auto near = [&] (const Note& n, double s) { return std::abs (n.onset / a.rate - s) < 0.04; };
        const auto base = analyse (a);
        int pieces = 0;
        for (const auto& n : base.notes)
            pieces += n.onset >= (int) (0.45 * a.rate) && n.onset < (int) (3.45 * a.rate);
        logMessage ("analyse: " + juce::String ((int) base.notes.size()) + " notes, " + juce::String (pieces) + " in the two phrases");

        beginTest ("Joined until 150 ms of silence: the high \"ma\"s, a phrase at another pitch right after, a closure");
        expect (pieces >= 3, "the onset rule cuts the phrases (else this test shows nothing)");
        const auto joined = joinPhrases (a, base);
        juce::StringArray seen;
        for (const auto& n : joined.notes)
            seen.add (juce::String (n.onset / a.rate, 2) + "-" + juce::String (n.end / a.rate, 2));
        logMessage ("joined: " + seen.joinIntoString (", "));
        const Note* phrases = nullptr;
        const Note* tag = nullptr;
        const Note* after = nullptr;
        int breath = 0;
        for (const auto& n : joined.notes)
        {
            if (near (n, 0.5))
                phrases = &n;
            if (near (n, 4.0))
                tag = &n;
            if (near (n, 5.5))
                after = &n;
            breath += n.onset < (int) (0.45 * a.rate);
        }
        expect (phrases != nullptr && std::abs (phrases->end / a.rate - 3.5) < 0.06, "G4 + C5 phrases: one sample, 0.5-3.5 s");
        expect (tag != nullptr && std::abs (tag->end / a.rate - 5.3) < 0.06, "the 50 ms closures inside: one sample, 4.0-5.3 s");
        expect (after != nullptr, "200 ms of silence: a new sample at 5.5 s");
        expect (breath <= 1, "the breath before it is not the phrase's start (on its own, if found at all)");
        if (phrases != nullptr)
            expect (std::abs (phrases->onset / a.rate - 0.5) < 0.03, "the phrase starts at its own start: " + juce::String (phrases->onset / a.rate, 3));

        beginTest ("1.13.1: a sample starts at its attack, not at a noise before it; a soft first syllable stays");
        {
            Audio b;
            b.rate = 48000.0;
            b.channels.assign (1, std::vector<float> ((size_t) (4.0 * b.rate)));
            juce::Random r2 (5);
            // a lip noise 0.40-0.50 s (~28 dB under the phrase, no pitch), then "ta" (0.50-0.80), a closure, "ga" (0.83-1.20)
            for (int k = (int) (0.40 * b.rate); k < (int) (0.50 * b.rate); ++k)
                b.channels[0][(size_t) k] = 0.012f * (r2.nextFloat() * 2.0f - 1.0f);
            tone (b, 0.50, 0.80, 220.0);
            tone (b, 0.83, 1.20, 220.0);
            // a soft first syllable 2.0-2.3 s (22 dB under the phrase's loudest, a clear pitch), louder ones 2.33-2.9 s
            // (-12 dB), the loudest 2.93-3.5 s
            tone (b, 2.0, 2.3, 330.0, 0.0159);
            tone (b, 2.33, 2.9, 330.0, 0.05);
            tone (b, 2.93, 3.5, 330.0);
            const auto jb = joinPhrases (b, analyse (b));
            const Note* first = nullptr;
            const Note* second = nullptr;
            for (const auto& n : jb.notes)
            {
                if (n.end / b.rate > 1.1 && n.onset / b.rate < 0.6)
                    first = &n;
                if (n.end / b.rate > 3.4 && n.onset / b.rate < 2.4)
                    second = &n;
            }
            expect (first != nullptr && std::abs (first->onset / b.rate - 0.50) < 0.012,
                    "starts at the \"ta\", not the noise: " + juce::String (first != nullptr ? first->onset / b.rate : -1.0, 3));
            expect (second != nullptr && std::abs (second->onset / b.rate - 2.0) < 0.012,
                    "starts at the soft syllable: " + juce::String (second != nullptr ? second->onset / b.rate : -1.0, 3));
        }

        beginTest ("Left alone: zone-file notes; chords apart with keepChordsApart");
        {
            Analysis doc = base;
            for (auto& n : doc.notes)
                n.processed = true;
            expectEquals ((int) joinPhrases (a, doc).notes.size(), (int) base.notes.size());
            Analysis chorded = base;
            for (auto& n : chorded.notes)
                n.label = Label::chord;
            expectEquals ((int) joinPhrases (a, chorded).notes.size(), (int) base.notes.size(), "kept apart");
            JoinOptions o;
            o.keepChordsApart = false;
            expect ((int) joinPhrases (a, chorded, o).notes.size() < (int) base.notes.size(), "joined when asked");
        }
    }
};

NoteNameTests noteNameTests;
PhraseTests phraseTests;
PitchTests pitchTests;
AnalysisTests analysisTests;
ZoneTests zoneTests;
ChordTests chordTests;
} // namespace

int main (int argc, char** argv)
{
    std::cout << "SampleCore " << samplecore::version << std::endl;
    outputDir = argc > 1 ? juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]))
                         : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SampleCoreTests");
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

// 1.14.0: drum hits found against the recording's own noise
class DrumHitTests : public juce::UnitTest
{
public:
    DrumHitTests() : juce::UnitTest ("Drum hits against the noise", "SampleCore") {}

    // 6 hits (decaying noise bursts with a click, -8 dBFS) at known times, over background noise of `noise` (0 = clean)
    static samplecore::Audio kit (float noise, const std::vector<double>& at)
    {
        samplecore::Audio a;
        a.rate = 48000.0;
        a.channels.assign (1, std::vector<float> ((size_t) (5.0 * a.rate)));
        juce::Random rnd (3);
        auto& x = a.channels[0];
        for (auto& v : x)   // noise that wanders (it swells and dips by ~10 dB, as a room through a computer mic)
            v = noise * (rnd.nextFloat() * 2.0f - 1.0f);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] *= (float) (1.0 + 0.7 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.1 * (double) i / a.rate));
        for (double t : at)
            for (int k = 0; k < (int) (0.3 * a.rate); ++k)
            {
                const size_t i = (size_t) (t * a.rate) + (size_t) k;
                if (i < x.size())
                    x[i] += (float) (0.4 * std::exp (-(double) k / a.rate * 25.0) * (rnd.nextFloat() * 2.0f - 1.0f));
            }
        return a;
    }

    void runTest() override
    {
        using namespace samplecore;
        const std::vector<double> at { 0.7, 1.4, 2.05, 2.6, 3.3, 4.2 };
        for (float noise : { 0.003f, 0.0f })
        {
            beginTest (noise > 0.0f ? "A noisy room (~-50 dBFS, wandering): the hits, at their starts, and no noise kept"
                                    : "A clean recording: the same hits");
            const auto a = kit (noise, at);
            NoiseFloor nf;
            const auto hits = drumAnalysis (a, analyse (a), &nf);
            juce::StringArray found;
            for (const auto& n : hits.notes)
                found.add (juce::String (n.onset / a.rate, 3));
            logMessage ("noise " + juce::String (nf.levelDb, 1) + " / " + juce::String (nf.ceilingDb, 1) + " dBFS; hits " + found.joinIntoString (" "));
            expectEquals ((int) hits.notes.size(), (int) at.size());
            for (size_t k = 0; k < std::min (at.size(), hits.notes.size()); ++k)
                expect (std::abs (hits.notes[k].onset / a.rate - at[k]) <= 0.006, "hit " + juce::String ((int) k + 1) + " at its start");
            if (noise > 0.0f)
            {
                expect (nf.fromStart && nf.ceilingDb > -60.0 && nf.ceilingDb < -40.0, "the noise measured at the start");
                int plain = 0;   // (what analyse alone finds there: more "notes" than hits)
                for (const auto& n : analyse (a).notes)
                    plain += 1;
                logMessage ("analyse alone: " + juce::String (plain) + " notes");
            }
        }
    }
};
DrumHitTests drumHitTests;

// 1.15.0: the noise as a safety net (General, Chords, Bass)
class NoiseCleanTests : public juce::UnitTest
{
public:
    NoiseCleanTests() : juce::UnitTest ("Notes checked against the noise", "SampleCore") {}

    // A3 tones of `amp` at `at` (each `len` s, 5 ms fades) over wandering noise of `noise` (0 = clean)
    static samplecore::Audio take (float noise, float amp, const std::vector<double>& at, double len, bool wander = true)
    {
        samplecore::Audio a;
        a.rate = 48000.0;
        a.channels.assign (1, std::vector<float> ((size_t) (5.0 * a.rate)));
        juce::Random rnd (5);
        auto& x = a.channels[0];
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = noise * (rnd.nextFloat() * 2.0f - 1.0f) * (float) (wander ? 1.0 + 0.7 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.1 * (double) i / a.rate) : 1.0);
        for (double t : at)
            for (int k = 0; k < (int) (len * a.rate); ++k)
            {
                const size_t i = (size_t) (t * a.rate) + (size_t) k;
                const double fade = std::min ({ 1.0, k / (0.005 * a.rate), (len * a.rate - k) / (0.005 * a.rate) });
                if (i < x.size())
                    x[i] += (float) (amp * fade * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * k / a.rate));
            }
        return a;
    }
    static juce::String list (const samplecore::Analysis& an)
    {
        juce::StringArray s;
        for (const auto& n : an.notes)
            s.add (juce::String (n.onset / an.rate, 3) + "+" + juce::String (n.seconds, 2) + (n.excluded ? "x" : ""));
        return s.joinIntoString (" ");
    }
    static int kept (const samplecore::Analysis& an)
    {
        int n = 0;
        for (const auto& note : an.notes)
            n += note.excluded ? 0 : 1;
        return n;
    }

    void runTest() override
    {
        using namespace samplecore;
        beginTest ("A clean recording: nothing changes");
        {
            const auto a = take (0.0f, 0.3f, { 0.5, 1.5, 2.5 }, 0.6);
            const auto base = analyse (a);
            const auto nf = measureNoise (a);
            const auto c = cleanAgainstNoise (a, base, nf);
            expect (nf.ceilingDb <= noiseActiveDb);
            expectEquals ((int) c.notes.size(), (int) base.notes.size());
            for (size_t k = 0; k < std::min (c.notes.size(), base.notes.size()); ++k)
                expect (c.notes[k].onset == base.notes[k].onset && c.notes[k].excluded == base.notes[k].excluded);
            JoinOptions o;
            o.noiseCeilingDb = steadyNoiseCeilingDb (nf);
            expectEquals ((int) joinPhrases (a, base, o).notes.size(), (int) joinPhrases (a, base).notes.size());
        }
        beginTest ("A noisy room: the tones kept at their starts, nothing as quiet as the noise kept");
        {
            const std::vector<double> at { 0.7, 1.9, 3.1 };
            auto a = take (0.003f, 0.25f, at, 0.3);
            for (int k = 0; k < (int) (0.25 * a.rate); ++k)   // and a faint sound at 4.2 s, hardly over the noise
                a.channels[0][(size_t) (4.2 * a.rate) + (size_t) k] += 0.011f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * k / a.rate);
            const auto nf = measureNoise (a);
            const auto base = analyse (a);
            const auto c = cleanAgainstNoise (a, base, nf);
            logMessage ("noise ceiling " + juce::String (nf.ceilingDb, 1) + " dBFS; analyse " + juce::String (kept (base))
                        + " kept of " + juce::String ((int) base.notes.size()) + ", cleaned " + juce::String (kept (c)));
            logMessage ("  analyse " + list (base) + " | cleaned " + list (c));
            expect (nf.ceilingDb > noiseActiveDb);
            const auto env = envelope (a.mono(), a.rate);
            const float heard = (float) std::pow (10.0, (nf.ceilingDb + 10.0) / 20.0);
            int tones = 0;
            for (const auto& n : c.notes)
            {
                if (n.excluded)
                    continue;
                float pk = 0.0f;
                for (int f = n.onset / 240; f < std::min ((int) env.size(), n.end / 240); ++f)
                    pk = std::max (pk, env[(size_t) f]);
                expect (pk >= heard, "a kept note is 10 dB over the noise");
                for (double t : at)
                    if (std::abs (n.onset / a.rate - t) <= 0.012)
                        ++tones;
            }
            expectEquals (tones, (int) at.size());
            for (const auto& n : c.notes)   // the 0.3 s tones end within 30 ms of their ends (not in the noise after them)
                if (! n.excluded)
                    expect (n.seconds < 0.4, "a tone ends where it ends: " + juce::String (n.seconds, 2) + " s");
        }
        beginTest ("Quiet phrases in a noisy room: the noise between them is silence");
        {
            const auto a = take (0.0015f, 0.008f, { 0.8, 1.65 }, 0.6, false);   // 0.25 s of steady noise between them
            const auto nf = measureNoise (a);
            const auto base = analyse (a);
            JoinOptions o;
            o.noiseCeilingDb = steadyNoiseCeilingDb (nf);
            const auto plain = joinPhrases (a, base), withNoise = joinPhrases (a, base, o);
            logMessage ("noise ceiling " + juce::String (nf.ceilingDb, 1) + " dBFS; notes " + juce::String ((int) base.notes.size())
                        + ", joined " + juce::String ((int) plain.notes.size()) + ", with the noise " + juce::String ((int) withNoise.notes.size()));
            logMessage ("  analyse " + list (base) + " | joined " + list (plain) + " | with the noise " + list (withNoise));
            auto phrases = [] (const Analysis& an) { int p = 0; for (const auto& n : an.notes) p += n.seconds >= 0.4 && ! n.excluded ? 1 : 0; return p; };
            expect (phrases (plain) < 2, "(without the noise they run together: the noise is within 20 dB of these quiet phrases)");
            expectEquals (phrases (withNoise), 2);
        }
    }
};
NoiseCleanTests noiseCleanTests;

// 2.0.0: SampleCore's own files (no JUCE) must be exactly what JUCE made before: the same JSON text, the same WAV
// bytes, the same samples read from WAV / AIFF / FLAC. Each is compared here with JUCE's own reader or writer.
class PlainFilesTests : public juce::UnitTest
{
public:
    PlainFilesTests() : UnitTest ("Plain files = JUCE's (2.0.0)", "Core") {}

    static juce::var toVar (const samplecore::json::Value& v)
    {
        if (v.isFlag()) return v.flag();
        if (v.isWhole()) return (juce::int64) v.whole();
        if (v.isReal()) return v.number();
        if (v.isText()) return juce::String::fromUTF8 (v.text().c_str());
        if (v.isList())
        {
            juce::Array<juce::var> a;
            for (const auto& i : v.items()) a.add (toVar (i));
            return a;
        }
        if (v.isObject())
        {
            auto* o = new juce::DynamicObject();
            for (const auto& [k, m] : v.members()) o->setProperty (juce::Identifier (juce::String::fromUTF8 (k.c_str())), toVar (m));
            return juce::var (o);
        }
        return {};
    }
    static juce::String unix (juce::String s) { return s.replace ("\r\n", "\n"); }
    static std::filesystem::path pathOf (const juce::File& f) { return std::filesystem::path (f.getFullPathName().toStdString()); }

    void runTest() override
    {
        namespace json = samplecore::json;
        juce::Random rng (20261209);
        const auto dir = outputDir.getChildFile ("plain-files");
        dir.deleteRecursively();
        dir.createDirectory();

        beginTest ("JSON text: numbers, text, lists and objects as JUCE writes them");
        {
            auto numbers = json::Value::list();
            for (double d : { 0.0, -0.0, 1.0, -1.0, 0.5, 1e-5, 1e-6, 1.25e-6, 2.5e-5, 5e-5, 4.999e-5, 1e6, 999999.5, 1000000.5,
                              999999.99999, 99999.99999, 9.99999, 1.99995, 123456789.0, 1e300, 1e-300, 0.1, 0.30000000000000004,
                              48000.0, 44100.5, -2.5e-5, 9.99995e5, 9.99995e-6, 1e15, 1e16, 1e-4, 1.5e-4 })
                numbers.add (d);
            for (int i = 0; i < 200000; ++i)
            {
                const double mag = std::pow (10.0, rng.nextDouble() * 24.0 - 12.0);
                numbers.add ((rng.nextBool() ? -1.0 : 1.0) * mag * (rng.nextInt (4) == 0 ? std::round (rng.nextDouble() * 1000.0) / 1000.0 : rng.nextDouble()));
            }
            for (int i = 0; i < 2000; ++i)
                numbers.add ((juce::int64) rng.nextInt64() / (1 + rng.nextInt (1000000)));
            auto all = json::Value::object();
            all.set ("numbers", numbers);
            std::string controls;
            for (int c = 1; c < 32; ++c) controls += (char) c;
            controls += "\x7f \" \\ / é תו \xf0\x9f\x8e\xb8";
            all.set ("text", controls);
            all.set ("empty object", json::Value::object());
            all.set ("empty list", json::Value::list());
            auto nested = json::Value::list();
            nested.add (json::Value::object());
            nested.add (json::Value::object().set ("x", 1.5).set ("y", json::Value::list()));
            nested.add (json::Value::list().add (1).add (2));
            nested.add (true);
            nested.add (false);
            nested.add (json::Value());
            all.set ("nested", nested);
            const auto mine = samplecore::toJson (all);
            const auto theirs = unix (juce::JSON::toString (toVar (all), juce::JSON::FormatOptions{}.withMaxDecimalPlaces (4))).toStdString();
            size_t firstDiff = 0;
            while (firstDiff < mine.size() && firstDiff < theirs.size() && mine[firstDiff] == theirs[firstDiff])
                ++firstDiff;
            const size_t from = firstDiff > 40 ? firstDiff - 40 : 0;
            expect (mine == theirs, "the same JSON text (first difference at " + juce::String ((int) firstDiff) + ": \""
                    + juce::String::fromUTF8 (mine.substr (from, 80).c_str()) + "\" vs \"" + juce::String::fromUTF8 (theirs.substr (from, 80).c_str()) + "\")");
            // read back: the same value again, numbers keeping whole / real
            const auto back = json::parse (mine);
            {   // (one round can still move a number: 999999.99999 is written "1000000.0", which reads back as 1e6 and is
                // then written "1.0e6", as JUCE does too; after that the text holds)
                const auto again = back ? samplecore::toJson (*back) : std::string();
                const auto third = json::parse (again);
                expect (back.has_value() && third.has_value() && samplecore::toJson (*third) == again, "parse -> write is stable");
            }
            const auto juceBack = juce::JSON::parse (juce::String::fromUTF8 (theirs.c_str()));
            expect (back && back->get ("numbers").size() == (size_t) juceBack["numbers"].size());
            int kindMismatch = 0;
            for (int i = 0; back && i < juceBack["numbers"].size(); ++i)
                kindMismatch += back->get ("numbers").at ((size_t) i).isWhole() != juceBack["numbers"][i].isInt64() && ! juceBack["numbers"][i].isInt();
            expectEquals (kindMismatch, 0, "whole / real as JUCE reads them");
            expect (! json::parse ("{\"a\": 1,").has_value() && ! json::parse ("").has_value(), "not JSON: nothing");
            expect (json::parse ("{\"e\": \"\\u00e9\\n\\ud83c\\udfb8\"}")->get ("e").text() == "\xc3\xa9\n\xf0\x9f\x8e\xb8", "escapes");
        }

        beginTest ("WAV: the same bytes as JUCE's writer (16 / 24 / 32-bit, float; 1-8 channels)");
        {
            std::vector<float> values;
            for (float v : { 0.0f, -0.0f, 1.0f, -1.0f, 1.5f, -1.5f, 0.5f, -0.5f, 0.99999994f, -0.99999994f, 1e-9f, -1e-9f })
                values.push_back (v);
            for (int k = -40; k <= 40; ++k)   // around every rounding edge of 16 / 24-bit
                for (float off : { -0.5f, -0.49f, 0.0f, 0.49f, 0.5f })
                {
                    values.push_back (((float) k + off) / 8388608.0f);
                    values.push_back (((float) k + off) / 32768.0f);
                }
            for (int i = 0; i < 300000; ++i)
                values.push_back ((float) (rng.nextDouble() * 2.4 - 1.2) * (rng.nextInt (3) == 0 ? 1e-3f : 1.0f));
            int compared = 0, different = 0;
            for (int channels : { 1, 2, 3, 4, 5, 6, 7, 8 })
                for (auto [bits, isFloat] : std::vector<std::pair<int, bool>> { { 16, false }, { 24, false }, { 32, false }, { 32, true } })
                    for (double rate : { 48000.0, 44100.0, 96000.0 })
                    {
                        samplecore::Channels ch ((size_t) channels);
                        for (int c = 0; c < channels; ++c)
                        {
                            ch[(size_t) c] = values;
                            std::rotate (ch[(size_t) c].begin(), ch[(size_t) c].begin() + c * 7, ch[(size_t) c].end());
                        }
                        if (channels > 2) for (auto& c : ch) c.resize (4000);   // (the many-channel headers)
                        const auto a = dir.getChildFile ("plain.wav"), b = dir.getChildFile ("juce.wav");
                        std::string e1;
                        juce::String e2;
                        const bool ok1 = samplecore::writeWav (pathOf (a), ch, rate, bits, isFloat, e1);
                        const bool ok2 = samplecore::writeWav (b, ch, rate, bits, isFloat, e2);
                        juce::MemoryBlock ma, mb;
                        a.loadFileAsData (ma);
                        b.loadFileAsData (mb);
                        ++compared;
                        if (! (ok1 && ok2 && ma == mb))
                        {
                            ++different;
                            logMessage ("  differs: " + juce::String (channels) + " ch, " + juce::String (bits) + (isFloat ? "f" : "i")
                                        + " @ " + juce::String (rate) + " (" + juce::String ((int) ma.getSize()) + " / " + juce::String ((int) mb.getSize()) + " bytes)");
                        }
                    }
            expectEquals (different, 0, juce::String (compared) + " WAV files compared");
        }

        beginTest ("Text files: the same bytes (\\r\\n line endings, UTF-8)");
        {
            const std::string text = "a\nb\r\nc\n\nd é\n";
            std::string e1;
            juce::String e2;
            const auto a = dir.getChildFile ("plain.txt"), b = dir.getChildFile ("juce.txt");
            expect (samplecore::writeText (pathOf (a), text, e1) && samplecore::writeText (b, juce::String::fromUTF8 (text.c_str()), e2));
            juce::MemoryBlock ma, mb;
            a.loadFileAsData (ma);
            b.loadFileAsData (mb);
            expect (ma == mb, "same bytes");
        }

        beginTest ("Reading: every sample as JUCE reads it (WAV / AIFF, 8-32 bit, float; FLAC)");
        {
            std::vector<float> values;
            for (int i = 0; i < 48000; ++i)
                values.push_back ((float) (std::sin (i * 0.0123) * 0.9 + (rng.nextDouble() - 0.5) * 0.2));
            values[10] = 1.0f; values[11] = -1.0f; values[12] = 0.0f;
            int compared = 0, different = 0;
            auto check = [&] (juce::AudioFormat& format, const juce::String& ext, int bits, bool isFloat, int channels)
            {
                const auto f = dir.getChildFile ("read " + juce::String (bits) + (isFloat ? "f " : " ") + juce::String (channels) + "ch." + ext);
                f.deleteFile();
                {
                    std::unique_ptr<juce::OutputStream> s (f.createOutputStream());
                    using SF = juce::AudioFormatWriterOptions::SampleFormat;
                    auto w = format.createWriterFor (s, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (channels)
                                                            .withBitsPerSample (bits).withSampleFormat (isFloat ? SF::floatingPoint : SF::integral));
                    if (w == nullptr) return;   // (a combination the format doesn't write)
                    std::vector<const float*> p ((size_t) channels, values.data());
                    w->writeFromFloatArrays (p.data(), channels, (int) values.size());
                }
                samplecore::Audio x, y;
                std::string e1;
                juce::String e2;
                const bool ok1 = samplecore::loadAudio (pathOf (f), x, e1), ok2 = samplecore::loadAudio (f, y, e2);
                ++compared;
                const bool same = ok1 && ok2 && x.rate == y.rate && x.bits == y.bits && x.isFloat == y.isFloat && x.channels == y.channels;
                if (! same)
                {
                    ++different;
                    logMessage ("  differs: " + f.getFileName() + " (" + juce::String (e1) + " / " + e2 + ", bits " + juce::String (x.bits) + " / " + juce::String (y.bits) + ")");
                }
            };
            juce::WavAudioFormat wav;
            juce::AiffAudioFormat aiff;
            for (int channels : { 1, 2, 3 })
            {
                for (int bits : { 8, 16, 24, 32 }) check (wav, "wav", bits, false, channels);
                check (wav, "wav", 32, true, channels);
                for (int bits : { 8, 16, 24, 32 }) check (aiff, "aif", bits, false, channels);
            }
           #if SAMPLECORE_TEST_FLAC
            juce::FlacAudioFormat flac;
            for (int channels : { 1, 2 })
                for (int bits : { 16, 24 }) check (flac, "flac", bits, false, channels);
           #else
            logMessage ("  (no miniaudio: FLAC not compared)");
           #endif
            expectEquals (different, 0, juce::String (compared) + " files read both ways");
            samplecore::Audio none;
            std::string e;
            dir.getChildFile ("not audio.wav").replaceWithText ("hello");
            expect (! samplecore::loadAudio (pathOf (dir.getChildFile ("not audio.wav")), none, e) && e.find ("not a WAV") != std::string::npos);
        }
    }
};
PlainFilesTests plainFilesTests;
