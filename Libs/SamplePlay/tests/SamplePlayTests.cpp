// SamplePlay's own tests (juce::UnitTest), on SampleCore's generated recording (known notes). No recordings needed.
//
//   SamplePlayTests [outputDir]     (tests/run_tests.sh builds and runs it)
// Exit code 0 and "ALL TESTS PASSED" = all passed.

#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <random>
#include <set>
#include <SampleCore/SampleCore.h>
#include <SamplePlay/Sinc.h>
#include <SamplePlay/SamplePlay.h>
#include <SamplePlay/FromSampleCore.h>
#include <SamplePlay/JuceMidi.h>
#include "TestRecording.h"
#if defined (__clang__)   // Jung's header as it is (its own warnings), and this file's exact float comparisons (bit for bit)
 #pragma clang diagnostic ignored "-Wshadow"
 #pragma clang diagnostic ignored "-Wfloat-equal"
 #pragma clang diagnostic ignored "-Wunused-variable"
#endif
#include "reference/jung/BassVoice.h"   // Jung 0.100.0, verbatim: what the bass instrument must equal
#include "reference/jung/DrumVoice.h"   // and the drum instrument

namespace
{
namespace sp = sampleplay;
namespace core = samplecore;

struct Fixture
{
    core::Audio audio;
    core::Analysis analysis;
    std::shared_ptr<core::ZoneSet> zones;
    std::shared_ptr<const sp::PreparedZones> prepared;
    Fixture()
    {
        std::vector<sctest::Tone> tones;
        std::vector<sctest::Expect> expects;
        audio = sctest::testRecording (tones, expects);
        analysis = core::analyse (audio);
        zones = std::make_shared<core::ZoneSet> (core::renderTakes (audio, analysis));
        prepared = sp::prepareZones (zones);
    }
};

// in 512-frame blocks, as a host would ask
juce::AudioBuffer<float> run (sp::GeneralInstrument& p, double seconds, const juce::MidiBuffer& midi, double rate, int channels = 2)
{
    juce::AudioBuffer<float> out (channels, (int) (seconds * rate));
    out.clear();
    for (int s = 0; s < out.getNumSamples(); s += 512)
    {
        const int n = std::min (512, out.getNumSamples() - s);
        juce::MidiBuffer block;
        for (const auto m : midi)
            if (m.samplePosition >= s && m.samplePosition < s + n)
                block.addEvent (m.getMessage(), m.samplePosition - s);
        sp::render (p, out, s, n, block);
    }
    return out;
}

std::vector<float> mono (const juce::AudioBuffer<float>& b)
{
    std::vector<float> m ((size_t) b.getNumSamples());
    for (int i = 0; i < b.getNumSamples(); ++i)
        m[(size_t) i] = b.getNumChannels() > 1 ? 0.5f * (b.getSample (0, i) + b.getSample (1, i)) : b.getSample (0, i);
    return m;
}

int soundingFrames (const std::vector<float>& m)   // the last frame above -60 dB of the peak, + 1
{
    float peak = 0.0f;
    for (float v : m)
        peak = std::max (peak, std::abs (v));
    for (int i = (int) m.size() - 1; i >= 0; --i)
        if (std::abs (m[(size_t) i]) > peak * 0.001f)
            return i + 1;
    return 0;
}

float maxStep (const std::vector<float>& m, int from, int to)
{
    float s = 0.0f;
    for (int i = std::max (1, from); i < std::min ((int) m.size(), to); ++i)
        s = std::max (s, std::abs (m[(size_t) i] - m[(size_t) i - 1]));
    return s;
}

juce::MidiBuffer keys (std::initializer_list<std::tuple<int, double, double>> notes, double rate)   // key, on s, off s (< 0: held)
{
    juce::MidiBuffer m;
    for (const auto& [key, on, off] : notes)
    {
        m.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), (int) (on * rate));
        if (off >= 0.0)
            m.addEvent (juce::MidiMessage::noteOff (1, key), (int) (off * rate));
    }
    return m;
}

constexpr int longK = 0, shortK = 1, vibratoK = 2, chordK = 7;

class PickTests : public juce::UnitTest
{
public:
    PickTests() : UnitTest ("Picking a zone by kind", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const auto& v = f.prepared->view;
        beginTest ("Every included take, tagged by kind");
        expectEquals (v.count, 13);
        int counts[8] {};
        for (int z = 0; z < v.count; ++z)
            ++counts[v.tags[z]];
        expectEquals (counts[longK], 2);
        expectEquals (counts[shortK], 7);
        expectEquals (counts[vibratoK], 1);

        beginTest ("The nearest of the kind, pitch-shifted; missing only 2 octaves or more away");
        auto root = [&] (float note, int kind) { const int z = sp::pick::byKind (v, note, kind, 0); return z < 0 ? -1 : v.roots[z]; };
        expectEquals (root (28, shortK), 28);
        expectEquals (root (33, shortK), 33);
        expectEquals (root (43, shortK), 38, "G2 (only a vibrato there): the nearest short, D2, shifted up");
        expectEquals (root (30, shortK), 28);
        expectEquals (root (33, longK), 28, "A1 (only short there): the E1 long, shifted up");
        expectEquals (root (51, longK), 28, "23 semitones away: still played");
        expectEquals (root (52, longK), -1, "24 semitones (2 octaves) away: missing");
        expectEquals (root (5, longK), 28);
        expectEquals (root (4, longK), -1);
        expectEquals (root (28, vibratoK), 43);
        expectEquals (root (67, vibratoK), -1);
        expectEquals (root (40, chordK), -1, "no chords in this recording");
        {
            auto rec = sctest::silence (5.0);
            sctest::render (rec, { 0.5, 1.2, 46, -40 });   // A#2 + D#3
            sctest::render (rec, { 0.5, 1.2, 51, -40 });
            sctest::render (rec, { 2.5, 1.2, 43 });        // G2 long
            const auto cz = sp::prepareZones (std::make_shared<core::ZoneSet> (core::renderTakes (rec, core::analyse (rec))));
            const auto& c = cz->view;
            const int z1 = sp::pick::byKind (c, 46, chordK, 0);
            expect (z1 >= 0 && c.tags[z1] == chordK, "chord mode: the chord");
            const int z2 = sp::pick::byKind (c, 46, longK, 0);
            expect (z2 >= 0 && c.roots[z2] == 43, "long mode at A#2: the G2 long, not the chord");
            expect (c.chordIntervals[z1] == 5, "the chord's interval (a fourth)");
        }
        std::set<int> used;
        for (int k = 0; k < 40; ++k)
            used.insert (sp::pick::byKind (v, 28, shortK, k * 64));
        expectEquals ((int) used.size(), 3, "the three short E1 takes take turns");
    }
};

class GeneralTests : public juce::UnitTest
{
public:
    GeneralTests() : UnitTest ("The general instrument", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const auto& zs = *f.zones;
        const double rate = zs.rate;
        sp::GeneralInstrument p;
        p.prepare (rate);
        p.setZones (f.prepared);
        p.kind = shortK;

        beginTest ("A key plays its take an octave below, as written; the playing note is reported");
        {
            const auto out = run (p, 0.25, keys ({ { 40, 0.0, -1.0 } }, rate), rate);
            const int z = p.playingZone();
            expect (z >= 0 && zs.roots[(size_t) z] == 28 && zs.tags[(size_t) z] == shortK);
            if (z >= 0)
            {
                expectEquals (p.playingNote(), zs.noteIndex[(size_t) z]);
                const int a = zs.slices[(size_t) z];
                for (int i : { 0, 100, 5000 })
                    expectWithinAbsoluteError (out.getSample (0, i), zs.channels[0][(size_t) (a + i)], 1.0e-6f);
            }
        }

        beginTest ("Release fades out in 60 ms");
        {
            const auto out = run (p, 0.4, keys ({ { 45, 0.0, 0.2 } }, rate), rate);
            expect (out.getMagnitude (0, (int) (0.21 * rate), (int) (0.02 * rate)) > 0.0f);
            expectEquals (out.getMagnitude (0, (int) (0.262 * rate), (int) (0.1 * rate)), 0.0f);
        }

        beginTest ("A key between takes is pitched: F#2 plays F#1 from the E1 take");
        {
            const auto m = mono (run (p, 0.5, keys ({ { 42, 0.0, -1.0 } }, rate), rate));
            const double note = core::pitch::medianNoteOrShort (m.data(), 0, (int) m.size(), rate, 25.0, 200.0);
            expectWithinAbsoluteError (note - 12.0 * std::round ((note - 30.0) / 12.0), 30.0, 0.08);
        }

        beginTest ("Kinds: long plays the long take; a missing take stays silent and is reported; the octave");
        {
            p.kind = longK;
            run (p, 0.05, keys ({ { 40, 0.0, -1.0 } }, rate), rate);
            expect (p.playingZone() >= 0 && zs.tags[(size_t) p.playingZone()] == longK);
            const int before = p.missingCount.load();
            const auto out = run (p, 0.1, keys ({ { 64, 0.0, -1.0 } }, rate), rate);
            expectEquals (p.missingCount.load(), before + 1);
            expectEquals (p.missingNote.load(), 52);
            expectEquals (p.missingKind.load(), longK);
            expectEquals (out.getMagnitude (0, (int) (0.01 * rate), (int) (0.08 * rate)), 0.0f, "silent (mono: the E1 faded out)");
            p.kind = shortK;
            p.octave = 0;
            run (p, 0.05, keys ({ { 28, 0.0, -1.0 } }, rate), rate);
            expect (p.playingZone() >= 0 && zs.roots[(size_t) p.playingZone()] == 28);
            p.octave = -12;
            juce::MidiBuffer off;
            off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            run (p, 0.2, off, rate);
        }

        beginTest ("Mono: a new key takes over with a crossfade (no jump)");
        {
            const int at = (int) (0.15 * rate);
            const auto out = run (p, 0.3, keys ({ { 40, 0.0, -1.0 }, { 45, 0.15, -1.0 } }, rate), rate);
            float before = 0.0f, around = 0.0f;
            for (int i = at - (int) (0.05 * rate); i < at - 2; ++i)
                before = std::max (before, std::abs (out.getSample (0, i + 1) - out.getSample (0, i)));
            for (int i = at - 2; i < at + (int) (0.006 * rate); ++i)
                around = std::max (around, std::abs (out.getSample (0, i + 1) - out.getSample (0, i)));
            expect (around <= 3.0f * before + 0.01f);
        }

        beginTest ("A new zone set stops the old notes and plays the new one");
        {
            run (p, 0.05, keys ({ { 40, 0.0, -1.0 } }, rate), rate);
            p.setZones (sp::prepareZones (std::make_shared<core::ZoneSet> (core::renderTakes (f.audio, f.analysis))));
            run (p, 0.01, {}, rate);
            expectEquals (p.playingNote(), -1);
            p.releaseRetired();
            run (p, 0.05, keys ({ { 40, 0.0, -1.0 } }, rate), rate);
            expect (p.playingNote() >= 0);
        }

        beginTest ("Note events land on their frame");
        {
            sp::GeneralInstrument q;
            q.prepare (rate);
            q.setZones (f.prepared);
            q.kind = longK;
            q.octave = 0;
            std::vector<float> l (512, 0.0f), r (512, 0.0f);
            float* out[] { l.data(), r.data() };
            sp::NoteEvent e;
            e.offset = 300;
            e.key = 28;
            q.render (out, 2, 512, &e, 1);
            float before = 0.0f, after = 0.0f;
            for (int i = 0; i < 300; ++i)
                before = std::max (before, std::abs (l[(size_t) i]));
            for (int i = 300; i < 512; ++i)
                after = std::max (after, std::abs (l[(size_t) i]));
            expectEquals (before, 0.0f);
            expect (after > 0.0f);
            const int a = zs.slices[(size_t) q.playingZone()];
            expectWithinAbsoluteError (l[400], zs.channels[0][(size_t) (a + 100)], 1.0e-6f, "frame 100 of the take at frame 400");
        }
    }
};

class ModeTests : public juce::UnitTest
{
public:
    ModeTests() : UnitTest ("Speed / keep length, single / loop", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const auto& zs = *f.zones;
        const double rate = zs.rate;
        beginTest ("The generated E1 long take");
        const int e1 = sp::pick::byKind (f.prepared->view, 28.0f, longK, 0);
        expect (e1 >= 0);
        if (e1 < 0)
            return;
        const int len = zs.zoneEnd (e1) - zs.slices[(size_t) e1];
        auto play = [&] (int pitchMode, bool loop, int key, double hold, double seconds, double host)
        {
            sp::GeneralInstrument p;
            p.prepare (host);
            p.setZones (f.prepared);
            p.kind = longK;
            p.octave = 0;
            p.pitchMode = pitchMode;
            p.loop = loop;
            return mono (run (p, seconds, keys ({ { key, 0.0, hold } }, host), host));
        };
        auto pitchOf = [] (const std::vector<float>& m, int from, int to, double r)
        { return core::pitch::medianNote (m.data(), from, to, r, 25.0, 200.0); };

        beginTest ("Speed (the default): a fifth up is a fifth higher and 1.5 x shorter");
        {
            sp::GeneralInstrument p;
            expectEquals (p.pitchMode.load(), (int) sp::GeneralInstrument::speed);
            expect (! p.loop.load());
            expectEquals (p.voices.load(), 1);
            const auto m = play (sp::GeneralInstrument::speed, false, 35, 3.0, 2.0, rate);
            expectWithinAbsoluteError ((double) soundingFrames (m), len / std::exp2 (7.0 / 12.0), 0.02 * rate);
            expectWithinAbsoluteError (pitchOf (m, (int) (0.1 * rate), (int) (0.7 * rate), rate), 35.0, 0.1);
        }

        beginTest ("Keep length: up and down, the same length and the take's own level");
        for (const int key : { 35, 40, 21 })
        {
            const auto m = play (sp::GeneralInstrument::keepLength, false, key, 3.0, 2.0, rate);
            const auto what = "key " + juce::String (key);
            expectWithinAbsoluteError ((double) soundingFrames (m), (double) len, 0.03 * rate, what + " length");
            expectWithinAbsoluteError (pitchOf (m, (int) (0.1 * rate), (int) (0.9 * rate), rate), (double) key, 0.1, what + " pitch");
            const auto orig = play (sp::GeneralInstrument::speed, false, 28, 3.0, 2.0, rate);
            const int block = (int) (0.2 * rate);
            double worst = 0.0;
            for (int s = (int) (0.05 * rate); s + block < len - (int) (0.05 * rate); s += block)
            {
                double a = 0.0, b = 0.0;
                for (int i = s; i < s + block; ++i)
                {
                    a += (double) m[(size_t) i] * m[(size_t) i];
                    b += (double) orig[(size_t) i] * orig[(size_t) i];
                }
                worst = std::max (worst, std::abs (10.0 * std::log10 (a / b)));
            }
            expect (worst < 1.5, what + ": " + juce::String (worst, 2) + " dB off the take's own level");
        }

        beginTest ("Loop points: after the attack, inside the take, a whole number of periods");
        {
            const auto& lp = f.prepared->loops[(size_t) e1];
            expect (lp.valid());
            expect (lp.start >= (int) (0.1 * rate) && lp.end <= len && lp.end - lp.start >= (int) (0.15 * rate));
            expect (lp.fade <= lp.start && lp.fade <= (lp.end - lp.start) / 2);
            expect (lp.gainAt (lp.start) > 0.9f && lp.gainAt (lp.start) < 1.1f);
            expect (lp.gainAt (lp.end) > 1.2f);
            const double periods = (lp.end - lp.start) / f.prepared->periods[(size_t) e1];
            expect (std::abs (periods - std::round (periods)) < 0.15);
        }

        beginTest ("LoopOptions (1.15.0): the defaults give the same loops; a decaying take's options loop later and longer");
        {
            const auto& view = f.prepared->view;
            for (int z = 0; z < view.count; ++z)
            {
                const auto a = sp::findLoop (view, z), b = sp::findLoop (view, z, sp::LoopOptions {});
                expect (a.start == b.start && a.end == b.end && a.fade == b.fade && a.gain == b.gain, "zone " + juce::String (z));
                const auto& c = f.prepared->loops[(size_t) z];   // 1.17.0: prepared on every core = one by one
                expect (b.start == c.start && b.end == c.end && b.fade == c.fade && b.match == c.match && b.gain == c.gain
                        && b.level == c.level && b.steady == c.steady, "zone " + juce::String (z) + " the same in parallel");
            }
            sp::LoopOptions longer;
            longer.startAfter = 1.0;
            longer.rangeDb = 15.0;
            longer.fades[0] = 1.0; longer.fades[1] = 0.6; longer.fades[2] = 0.3;
            longer.fadeShare = 0.5;
            longer.maxGainDb = 15.0;
            const auto plain = sp::findLoop (view, e1), late = sp::findLoop (view, e1, longer);
            expect (late.valid());
            expect (late.start > plain.start, "later: " + juce::String (late.start / rate, 2) + " s vs " + juce::String (plain.start / rate, 2));
            expect (late.fade >= plain.fade, "a crossfade at least as long");
        }

        beginTest ("Loop: a held key keeps sounding, smoothly, at a steady level (both pitch modes)");
        for (const int mode : { (int) sp::GeneralInstrument::speed, (int) sp::GeneralInstrument::keepLength })
        {
            const auto what = mode == sp::GeneralInstrument::speed ? juce::String ("speed") : juce::String ("keep length");
            const auto m = play (mode, true, 28, 4.0, 4.5, rate);
            const int sounding = soundingFrames (m);
            expect (sounding > (int) (4.0 * rate) && sounding < (int) (4.1 * rate), what);
            double ss = 0.0, s0 = 0.0;
            for (int i = (int) (3.0 * rate); i < (int) (3.9 * rate); ++i)
                ss += (double) m[(size_t) i] * m[(size_t) i];
            for (int i = (int) (0.3 * rate); i < (int) (0.6 * rate); ++i)
                s0 += (double) m[(size_t) i] * m[(size_t) i];
            expect (std::abs (10.0 * std::log10 (ss / (0.9 * rate)) - 10.0 * std::log10 (s0 / (0.3 * rate))) < 3.0, what + ": the level holds");
            expect (maxStep (m, (int) (1.0 * rate), (int) (3.95 * rate)) < 1.5f * maxStep (m, (int) (0.02 * rate), (int) (1.0 * rate)), what);
            expectWithinAbsoluteError (pitchOf (m, (int) (2.0 * rate), (int) (3.5 * rate), rate), 28.0, 0.1, what + ": in tune");
        }

        beginTest ("Host rate 44.1 kHz (takes at 48 kHz): pitch and length in seconds as at 48 kHz");
        {
            const double host = 44100.0;
            const auto sp1 = play (sp::GeneralInstrument::speed, false, 28, 3.0, 2.0, host);
            expectWithinAbsoluteError (soundingFrames (sp1) / host, len / rate, 0.01, "speed: the take's own length");
            expectWithinAbsoluteError (pitchOf (sp1, (int) (0.1 * host), (int) (0.7 * host), host), 28.0, 0.05, "speed: in tune");
            const auto up = play (sp::GeneralInstrument::speed, false, 35, 3.0, 2.0, host);
            expectWithinAbsoluteError (soundingFrames (up) / host, len / rate / std::exp2 (7.0 / 12.0), 0.01);
            expectWithinAbsoluteError (pitchOf (up, (int) (0.1 * host), (int) (0.6 * host), host), 35.0, 0.1);
            const auto keep = play (sp::GeneralInstrument::keepLength, false, 35, 3.0, 2.0, host);
            expectWithinAbsoluteError (soundingFrames (keep) / host, len / rate, 0.03, "keep length: the take's own length");
            expectWithinAbsoluteError (pitchOf (keep, (int) (0.1 * host), (int) (0.9 * host), host), 35.0, 0.1, "keep length: in tune");
            const auto lp = play (sp::GeneralInstrument::keepLength, true, 33, 3.0, 3.2, host);
            expectWithinAbsoluteError (pitchOf (lp, (int) (1.5 * host), (int) (2.8 * host), host), 33.0, 0.1, "loop + keep length at 44.1");
        }
    }
};

class VoiceTests : public juce::UnitTest
{
public:
    VoiceTests() : UnitTest ("Polyphony and output channels", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        auto instrument = [&] (int voices)
        {
            auto p = std::make_unique<sp::GeneralInstrument>();
            p->prepare (rate);
            p->setZones (f.prepared);
            p->kind = vibratoK;   // one take (G2): equal takes would alternate between key presses
            p->octave = 0;
            p->voices = voices;
            return p;
        };
        auto diff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
        {
            float d = 0.0f;
            for (int c = 0; c < a.getNumChannels(); ++c)
                for (int i = from; i < to; ++i)
                    d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
            return d;
        };

        beginTest ("Three voices: three keys sound together (the sum of each alone)");
        {
            auto p = instrument (3);
            const auto all = run (*p, 1.0, keys ({ { 43, 0.0, -1.0 }, { 46, 0.1, -1.0 }, { 50, 0.2, -1.0 } }, rate), rate);
            juce::AudioBuffer<float> sum (2, all.getNumSamples());
            sum.clear();
            for (const auto& [k, at] : std::initializer_list<std::pair<int, double>> { { 43, 0.0 }, { 46, 0.1 }, { 50, 0.2 } })
            {
                auto q = instrument (3);
                const auto one = run (*q, 1.0, keys ({ { k, at, -1.0 } }, rate), rate);
                for (int c = 0; c < 2; ++c)
                    sum.addFrom (c, 0, one, c, 0, one.getNumSamples());
            }
            expect (diff (all, sum, 0, all.getNumSamples()) < 1.0e-5f, "diff " + juce::String (diff (all, sum, 0, all.getNumSamples())));
        }

        beginTest ("Two voices, three keys: the oldest fades out (5 ms), the two newest go on");
        {
            auto p = instrument (2);
            const auto three = run (*p, 0.6, keys ({ { 43, 0.0, -1.0 }, { 46, 0.1, -1.0 }, { 50, 0.2, -1.0 } }, rate), rate);
            auto q = instrument (2);
            const auto two = run (*q, 0.6, keys ({ { 46, 0.1, -1.0 }, { 50, 0.2, -1.0 } }, rate), rate);
            expect (diff (three, two, (int) (0.21 * rate), three.getNumSamples()) < 1.0e-6f, "after the fade: only the two newest");
            expect (diff (three, two, (int) (0.15 * rate), (int) (0.19 * rate)) > 1.0e-3f, "before: all three");
        }

        beginTest ("The same key again restarts it (no doubling)");
        {
            auto p = instrument (4);
            const auto twice = run (*p, 0.6, keys ({ { 43, 0.0, -1.0 }, { 43, 0.1, -1.0 } }, rate), rate);
            auto q = instrument (4);
            const auto once = run (*q, 0.6, keys ({ { 43, 0.1, -1.0 } }, rate), rate);
            expect (diff (twice, once, (int) (0.11 * rate), twice.getNumSamples()) < 1.0e-6f);
        }

        beginTest ("Releasing one key of a chord fades only that one");
        {
            auto p = instrument (3);
            const auto out = run (*p, 0.8, keys ({ { 43, 0.0, -1.0 }, { 50, 0.0, 0.3 } }, rate), rate);
            auto q = instrument (3);
            const auto alone = run (*q, 0.8, keys ({ { 43, 0.0, -1.0 } }, rate), rate);
            expect (diff (out, alone, (int) (0.37 * rate), out.getNumSamples()) < 1.0e-6f);
        }

        beginTest ("One output channel: a stereo take folded to (L + R) / 2");
        {
            auto z2 = std::make_shared<core::ZoneSet> (*f.zones);
            for (auto& v : z2->channels[1])
                v *= 0.5f;   // a stereo take whose right side differs
            const auto prep = sp::prepareZones (z2);
            sp::GeneralInstrument st, mo;
            for (auto* p : { &st, &mo })
            {
                p->prepare (rate);
                p->setZones (prep);
                p->kind = longK;
                p->octave = 0;
            }
            const auto two = run (st, 0.5, keys ({ { 30, 0.0, -1.0 } }, rate), rate, 2);
            const auto one = run (mo, 0.5, keys ({ { 30, 0.0, -1.0 } }, rate), rate, 1);
            float d = 0.0f;
            for (int i = 0; i < one.getNumSamples(); ++i)
                d = std::max (d, std::abs (one.getSample (0, i) - 0.5f * (two.getSample (0, i) + two.getSample (1, i))));
            expect (d < 1.0e-6f);
            expect (two.getMagnitude (1, 0, two.getNumSamples()) < 0.6f * two.getMagnitude (0, 0, two.getNumSamples()), "stereo kept");
        }
    }
};

class RegionTests : public juce::UnitTest
{
public:
    RegionTests() : UnitTest ("The note preview", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        auto shared = std::make_shared<const core::Audio> (f.audio);
        const auto rec = sp::recordingOf (shared);
        const double rate = f.audio.rate;
        const auto& n = f.analysis.notes[0];
        auto play = [&] (double host, int channels)
        {
            sp::RegionPlayer p;
            p.prepare (host);
            p.setRecording (rec);
            p.play (n.onset, n.end);
            juce::AudioBuffer<float> out (channels, (int) (1.5 * host));
            out.clear();
            float* ptr[2];
            for (int s = 0; s < out.getNumSamples(); s += 512)
            {
                const int k = std::min (512, out.getNumSamples() - s);
                for (int c = 0; c < channels; ++c)
                    ptr[c] = out.getWritePointer (c, s);
                p.render (ptr, channels, k);
            }
            expect (! p.isPlaying(), "stopped at the end");
            return out;
        };

        beginTest ("At the recording's rate: its frames, 1 ms in, 5 ms out");
        {
            const auto out = play (rate, 2);
            expectEquals (out.getSample (0, 0), 0.0f);
            const int mid = (int) (0.3 * rate);
            expectEquals (out.getSample (0, mid), f.audio.channels[0][(size_t) (n.onset + mid)]);
            expectEquals (out.getSample (1, mid), f.audio.channels[1][(size_t) (n.onset + mid)]);
            expect (soundingFrames (mono (out)) <= n.end - n.onset);
            expectEquals (out.getMagnitude (0, n.end - n.onset, (int) (0.1 * rate)), 0.0f);
        }

        beginTest ("At 44.1 kHz: the same length in seconds");
        {
            const auto out = play (44100.0, 2);
            const double secs = soundingFrames (mono (out)) / 44100.0;
            expectWithinAbsoluteError (secs, (n.end - n.onset) / rate, 0.01);
        }

        beginTest ("One output channel: folded");
        {
            const auto out = play (rate, 1);
            const int mid = (int) (0.3 * rate);
            expectWithinAbsoluteError (out.getSample (0, mid), 0.5f * (f.audio.channels[0][(size_t) (n.onset + mid)]
                                                                     + f.audio.channels[1][(size_t) (n.onset + mid)]), 1.0e-7f);
        }

        // 1.20.0 (Chop's owner: Space while a note plays clicked): stop / play mid-note fade the sounding one out
        auto largestStep = [] (const juce::AudioBuffer<float>& b, int from, int to)
        {
            float m = 0.0f;
            for (int i = std::max (from, 1); i < to; ++i)
                m = std::max (m, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
            return m;
        };
        auto renderInto = [] (sp::RegionPlayer& p, juce::AudioBuffer<float>& out, int from, int num)
        {
            float* ptr[2] { out.getWritePointer (0, from), out.getWritePointer (1, from) };
            p.render (ptr, 2, num);
        };
        const int at = (int) (0.3 * rate), fade = (int) (0.010 * rate), len = (int) (1.0 * rate);
        const float ownSteps = [&]
        {
            float m = 0.0f;
            for (int i = n.onset + 1; i < n.end; ++i)
                m = std::max (m, std::abs (f.audio.channels[0][(size_t) i] - f.audio.channels[0][(size_t) i - 1]));
            return m;
        }();

        beginTest ("Stopped mid-note: a 10 ms fade, not a cut");
        {
            sp::RegionPlayer p;
            p.prepare (rate);
            p.setRecording (rec);
            p.play (n.onset, n.end);
            juce::AudioBuffer<float> out (2, len);
            out.clear();
            renderInto (p, out, 0, at);
            const float before = std::abs (out.getSample (0, at - 1));
            expect (before > 1.0e-3f, "sounding when stopped");
            p.stop();
            expect (! p.isPlaying(), "not playing at once");
            renderInto (p, out, at, len - at);
            expect (std::abs (out.getSample (0, at)) > 0.5f * before, "no cut: the next sample still sounds");
            expectEquals (out.getMagnitude (0, at + fade, len - at - fade), 0.0f, "silent after 10 ms");
            expect (largestStep (out, at - 10, at + fade + 10) <= ownSteps * 1.01f, "no step bigger than the note's own");
        }

        beginTest ("Played again mid-note: the old one fades while the new one starts");
        {
            sp::RegionPlayer p, alone;
            for (auto* q : { &p, &alone })
            {
                q->prepare (rate);
                q->setRecording (rec);
            }
            p.play (n.onset, n.end);
            juce::AudioBuffer<float> out (2, len), ref (2, len);
            out.clear();
            ref.clear();
            renderInto (p, out, 0, at);
            p.stop();   // as Chop's Engine::playNote: stop, then play
            p.play (n.onset, n.end);
            expect (p.isPlaying());
            renderInto (p, out, at, len - at);
            alone.play (n.onset, n.end);
            renderInto (alone, ref, at, len - at);
            // after the fade: exactly the new one alone
            float d = 0.0f;
            for (int i = at + fade; i < len; ++i)
                d = std::max (d, std::abs (out.getSample (0, i) - ref.getSample (0, i)));
            expectEquals (d, 0.0f, "after 10 ms: only the new one");
            float old = 0.0f;   // during it: the old one, fading
            for (int i = at; i < at + fade; ++i)
                old = std::max (old, std::abs (out.getSample (0, i) - ref.getSample (0, i)));
            expect (old > 1.0e-3f, "the old one fades out (not cut)");
            expect (std::abs (out.getSample (0, at) - ref.getSample (0, at)) > 0.5f * std::abs (out.getSample (0, at - 1)),
                    "no cut at the restart");
        }
    }
};


// The bass instrument against Jung's BassVoice (a verbatim copy, tests/reference/jung) with its processing off: drive 0,
// the filter open, no EQ / compressor / duck, level 0 dB, centre pan. Jung's output is then the instrument's x a
// constant pan gain; it must be equal bit for bit, for random notes, settings, rates and block sizes.
class BassTests : public juce::UnitTest
{
public:
    BassTests() : UnitTest ("The bass instrument = Jung's bass voice (sample mode, no processing)", "SamplePlay") {}

    struct Pair   // one sample in both shapes
    {
        jung::SampleData jung;
        sp::BassSample play;
    };
    static std::unique_ptr<Pair> pairOf (const core::ZoneSet& zs, int heldChoice, bool withKinds, float reach, float rightScale)
    {
        auto p = std::make_unique<Pair>();
        auto& j = p->jung;
        j.numChannels = std::min (2, (int) zs.channels.size());
        for (int c = 0; c < j.numChannels; ++c)
        {
            j.channels[c] = zs.channels[(size_t) c];
            if (c == 1)
                for (auto& v : j.channels[1])
                    v *= rightScale;   // a right side that differs (the mono fold)
        }
        j.numFrames = zs.frames();
        j.sampleRate = zs.rate;
        j.markers = zs.slices;
        j.roots = zs.roots;
        j.articulationReach = reach;
        if (withKinds)
        {
            j.zoneScheme = 2;
            j.kinds = zs.kinds;
            for (const auto& cn : zs.chordNotes)
                j.chordNotes.push_back (cn.size() == 2 ? std::array<int, 2> { cn[0], cn[1] } : std::array<int, 2> { -1, -1 });
            j.heldChoice = heldChoice;
            j.articulations = jung::zonekind::heldTags (j.roots, j.kinds, heldChoice);
        }
        else
            j.articulations = zs.tags;   // zone scheme 1: the held tags only
        auto& s = p->play;
        s.numChannels = j.numChannels;
        for (int c = 0; c < j.numChannels; ++c)
            s.channels[c] = j.channels[c].data();
        s.numFrames = j.numFrames;
        s.sampleRate = j.sampleRate;
        s.markers = j.markers;
        s.roots = j.roots;
        s.articulations = j.articulations;
        s.articulationReach = j.articulationReach;
        s.kinds = j.kinds;
        s.chordNotes = j.chordNotes;
        return p;
    }

    void runTest() override
    {
        Fixture f;
        // a recording with chords too (fourths and a third) for the special kinds and chord intervals
        auto rec = sctest::silence (9.0);
        sctest::render (rec, { 0.5, 1.2, 46, -40 });   // A#2 + D#3
        sctest::render (rec, { 0.5, 1.2, 51, -40 });
        sctest::render (rec, { 2.5, 1.2, 43 });        // G2 long
        sctest::render (rec, { 4.5, 1.2, 45 });        // A2 + C#3
        sctest::render (rec, { 4.5, 1.2, 49 });
        sctest::render (rec, { 6.5, 0.3, 40 });        // E2 short
        const auto chordZones = core::renderZones (rec, core::analyse (rec), core::HeldChoice::vibratoElseLongPlain);
        const auto mainZones = core::renderZones (f.audio, f.analysis, core::HeldChoice::vibratoElseLongPlain);
        expect (std::count (chordZones.kinds.begin(), chordZones.kinds.end(), 7) >= 2, "the chord recording has chords");

        std::mt19937 rng (20261202);
        auto uni = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        auto chance = [&] (double p) { return uni (0.0, 1.0) < p; };

        beginTest ("Picking: pick::jungBass = BassVoice::pickZone");
        {
            int checked = 0, differ = 0;
            for (int set = 0; set < 8; ++set)
            {
                const auto pr = pairOf (set % 2 == 0 ? mainZones : chordZones, set % 4 < 2 ? 0 : 1, set < 6, set == 3 ? 5.0f : 0.0f, 1.0f);
                for (int i = 0; i < 3000; ++i)
                {
                    const float note = (float) uni (10.0, 80.0);
                    const bool sustained = chance (0.5);
                    const int64_t when = (int64_t) uni (0.0, 1.0e7);
                    const int kind = chance (0.4) ? (int) uni (3.0, 8.0) : -1;
                    const int interval = kind == 7 && chance (0.6) ? std::array<int, 4> { 3, 4, 5, 7 }[(size_t) uni (0.0, 3.99)] : 0;
                    differ += jung::BassVoice::pickZone (pr->jung, note, sustained, when, kind, interval)
                              != sp::pick::jungBass (pr->play, note, sustained, when, kind, interval);
                    ++checked;
                }
            }
            expectEquals (differ, 0, juce::String (checked) + " picks");
        }

        beginTest ("Playing: bit for bit with Jung's BassVoice (random notes, settings, rates, block sizes)");
        int scenarios = 0, compared = 0, mismatched = 0, starts = 0, legatos = 0, afterStop = 0;
        float worst = 0.0f;
        for (int scenario = 0; scenario < 24; ++scenario)
        {
            const bool chords = scenario % 3 == 2;
            const auto pr = pairOf (chords ? chordZones : mainZones, scenario % 2, scenario % 5 != 4, scenario % 7 == 3 ? 4.0f : 0.0f,
                                    scenario % 4 == 1 ? 0.6f : 1.0f);
            const float host = scenario % 3 == 1 ? 44100.0f : 48000.0f;

            jung::BassSettings js;
            js.mode = jung::VoiceMode::sample;
            js.levelDb = 0.0f;
            js.pan = 0.0f;
            js.drive = 0.0f;
            js.cutoffHz = 20000.0f;
            js.resonance = 0.0f;
            js.filterEnvOct = 0.0f;
            js.lfoToCutoff = 0.0f;
            js.compThresholdDb = 0.0f;
            js.duckAmount = 0.0f;
            js.midGainDb = 0.0f;
            js.lowGainDb = 0.0f;
            js.tuneSemis = chance (0.3) ? (float) uni (-2.0, 2.0) : 0.0f;
            js.glideMs = chance (0.2) ? 0.0f : (float) uni (5.0, 200.0);
            js.velSens = (float) uni (0.0, 1.0);
            js.attackMs = (float) uni (0.5, 30.0);
            js.decayMs = (float) uni (30.0, 1500.0);
            js.sustain = (float) uni (0.0, 1.0);
            js.releaseMs = (float) uni (5.0, 600.0);
            js.lfoShape = (jung::LfoShape) (int) uni (0.0, 4.99);
            js.lfoRateHz = (float) uni (0.3, 9.0);
            js.lfoSyncBeats = chance (0.3) ? std::array<float, 3> { 0.5f, 1.0f, 4.0f }[(size_t) uni (0.0, 2.99)] : 0.0f;
            js.lfoToPitch = chance (0.5) ? (float) uni (0.0, 1.5) : 0.0f;
            js.vibratoCents = chance (0.5) ? (float) uni (10.0, 45.0) : 0.0f;
            sp::BassPlaySettings ps;
            ps.bandLimited = false;   // 1.21.0: Jung's reading, to compare with his voice
            ps.tuneSemis = js.tuneSemis;
            ps.glideMs = js.glideMs;
            ps.velSens = js.velSens;
            ps.attackMs = js.attackMs;
            ps.decayMs = js.decayMs;
            ps.sustain = js.sustain;
            ps.releaseMs = js.releaseMs;
            ps.lfoShape = (sp::LfoShape) (int) js.lfoShape;
            ps.lfoRateHz = js.lfoRateHz;
            ps.lfoSyncBeats = js.lfoSyncBeats;
            ps.lfoToPitch = js.lfoToPitch;
            ps.vibratoCents = js.vibratoCents;

            jung::BassVoice ref;
            sp::BassInstrument ins;
            ref.prepare (host);
            ins.prepare (host);
            ref.setSettings (js);
            ins.setSettings (ps);
            ref.setSample (&pr->jung);
            ins.setSample (&pr->play);
            const float angle = (0.0f + 1.0f) * 0.25f * jung::dsp::pi;   // Jung's pan gains at level 0 dB, centre
            const float gL = 1.0f * std::cos (angle) * 1.41421356f, gR = 1.0f * std::sin (angle) * 1.41421356f;

            const int total = (int) (6.0 * host);
            const double bpm = uni (70.0, 180.0);
            std::vector<float> l ((size_t) total, 0.0f), r ((size_t) total, 0.0f), m ((size_t) total, 0.0f);
            int next = 0;
            for (int s = 0; s < total;)
            {
                const int n = std::min (total - s, chance (0.2) ? 1 + (int) uni (0.0, 16.0) : 1 + (int) uni (0.0, 1024.0));
                jung::Timeline jt { s, s / (double) host * bpm / 60.0, bpm, host };
                sp::Timeline pt { s, jt.ppq, bpm, host };
                if (s >= next)   // something happens at the start of this block
                {
                    next = s + (int) uni (0.02 * host, 0.7 * host);
                    const double what = uni (0.0, 1.0);
                    const float note = (float) uni (24.0, 64.0), vel = (float) uni (0.05, 1.0);
                    const int len = (int) uni (0.03 * host, 1.5 * host);
                    if (what < 0.62)
                    {
                        const bool glide = chance (0.3), sustained = chance (0.5);
                        const int kind = chance (0.25) ? (int) uni (3.0, 7.99) : -1;
                        const int interval = kind == 7 && chance (0.5) ? std::array<int, 4> { 3, 4, 5, 7 }[(size_t) uni (0.0, 3.99)] : 0;
                        const int forced = chance (0.05) ? (int) uni (0.0, (double) pr->play.markers.size() - 0.01) : -1;
                        const bool wasCurrent = ins.isCurrentActive();
                        const float wasPitch = ins.currentPitch();
                        ref.noteOn (note, vel, len, glide, jt, sustained, forced, kind, interval);
                        const bool started = ins.noteOn (note, vel, len, glide, pt, sustained, forced, kind, interval);
                        // 1.2.0: true = a new note sounds now; false = legato (the note slides on) or nothing played
                        if (started)
                            starts += ins.isCurrentActive() ? 1 : 1000;
                        else if (wasCurrent && ins.isCurrentActive() && ins.currentPitch() == wasPitch && glide)
                            ++legatos;
                    }
                    else if (what < 0.74)
                        expect (ref.takeOver (note, vel, len) == ins.takeOver (note, vel, len), "takeOver agrees");
                    else if (what < 0.86)
                    {
                        ref.release();
                        ins.release();
                    }
                    else if (what < 0.9)
                    {
                        ref.stopNow();
                        ins.stopNow();
                    }
                    else
                    {
                        const float bend = (float) uni (-2.0, 2.0);
                        ref.setPitchBend (bend);
                        ins.setPitchBend (bend);
                    }
                }
                const bool wasActive = ins.isActive();
                ref.render (l.data() + s, r.data() + s, n, jt);
                const int done = ins.render (m.data() + s, n, pt);
                expect (ref.isActive() == ins.isActive());
                // 1.2.0: the frames rendered: all, or up to where it fell silent (nothing after), 0 if silent at the start
                if (! wasActive)
                    expectEquals (done, 0);
                else if (done < n)
                {
                    expect (done > 0 && ! ins.isActive(), "stopped inside the block");
                    for (int i = s + done; i < s + n; ++i)
                        if (l[(size_t) i] != 0.0f || m[(size_t) i] != 0.0f)
                            ++afterStop;
                }
                else
                    expectEquals (done, n);
                s += n;
            }
            for (int i = 0; i < total; ++i)
            {
                ++compared;
                const float a = m[(size_t) i] * gL, b = m[(size_t) i] * gR;
                if (a != l[(size_t) i] || b != r[(size_t) i])
                {
                    ++mismatched;
                    worst = std::max (worst, std::abs (a - l[(size_t) i]));
                }
            }
            ++scenarios;
        }
        expectEquals (mismatched, 0, juce::String (scenarios) + " scenarios, " + juce::String (compared) + " frames, worst "
                                         + juce::String (worst));
        expect (starts > 100 && starts < 1000, "noteOn true = a new note sounds (" + juce::String (starts) + ")");
        expect (legatos > 10, "legato notes reported false (" + juce::String (legatos) + ")");
        expectEquals (afterStop, 0, "nothing after the frame where it fell silent");

        beginTest ("Notes count up and down a sample's playing hits (Jung frees samples by it)");
        {
            const auto pr = pairOf (mainZones, 0, true, 0.0f, 1.0f);
            std::atomic<int> hits { 0 };
            pr->play.playingHits = &hits;
            sp::BassPlaySettings ps;
            sp::BassInstrument ins;
            ins.prepare (48000.0f);
            ins.setSettings (ps);
            ins.setSample (&pr->play);
            std::vector<float> out (48000, 0.0f);
            ins.noteOn (28, 1.0f, 4800, false, { 0, 0.0, 120.0, 48000.0 });
            expectEquals (hits.load(), 1);
            ins.noteOn (40, 1.0f, 4800, false, { 0, 0.0, 120.0, 48000.0 });
            ins.render (out.data(), 48000, { 0, 0.0, 120.0, 48000.0 });
            expect (! ins.isActive());
            expectEquals (hits.load(), 0, "every note let go of it");
        }
    }
};


// The drum instrument against Jung's DrumVoice (a verbatim copy) with its processing off (drive 0, the filter and the
// sample's low-pass open) but level and pan ON and modulated: Jung's level / pan gains are rebuilt from the instrument's
// control ticks (TickListener) exactly as Jung's voice computes them; the result must equal Jung's bit for bit.
class DrumTests : public juce::UnitTest
{
public:
    DrumTests() : UnitTest ("The drum instrument = Jung's drum voice (sample mode, no processing)", "SamplePlay") {}

    // Jung's level / pan, as its voice computes them (the caller's processing, rebuilt from the ticks)
    struct Gains : sp::DrumInstrument::TickListener
    {
        float levelDb = 0.0f, pan = 0.0f;
        int64_t callStart = 0;                  // the song position of this render call's first frame
        std::vector<std::pair<int, std::array<float, 2>>> ticks;   // per tick: offset, targets (or the step's "snap")
        std::vector<int> snaps;
        float gainL = 1.0f, gainR = 1.0f, stepL = 0.0f, stepR = 0.0f;
        void controlTick (int offset, const sp::mod::Values& m, bool snap) override
        {
            const float level = jung::dsp::dbToGain (levelDb) * std::clamp (1.0f + m.level, 0.0f, 2.0f);
            const float p = std::clamp (pan + m.pan, -1.0f, 1.0f);
            const float angle = (p + 1.0f) * 0.25f * jung::dsp::pi;
            ticks.push_back ({ offset, { level * std::cos (angle) * 1.41421356f, level * std::sin (angle) * 1.41421356f } });
            snaps.push_back (snap ? 1 : 0);
        }
        // applies the gains to frames [0, n) of this call (as Jung's render: the step added before each frame)
        void apply (float* l, float* r, int n)
        {
            size_t k = 0;
            for (int i = 0; i < n; ++i)
            {
                while (k < ticks.size() && ticks[k].first == i)
                {
                    const auto& tg = ticks[k].second;
                    if (snaps[k] != 0)
                    {
                        gainL = tg[0];
                        gainR = tg[1];
                        stepL = stepR = 0.0f;
                    }
                    else
                    {
                        const int64_t t = callStart + i;
                        const int64_t phase = ((t % 32) + 32) % 32;
                        const float steps = (float) (32 - phase);
                        stepL = (tg[0] - gainL) / steps;
                        stepR = (tg[1] - gainR) / steps;
                    }
                    ++k;
                }
                gainL += stepL;
                gainR += stepR;
                l[i] *= gainL;
                r[i] *= gainR;
            }
            ticks.clear();
            snaps.clear();
        }
    };

    void runTest() override
    {
        Fixture f;
        const auto zones = core::renderZones (f.audio, f.analysis, core::HeldChoice::vibratoElseLongPlain);
        std::mt19937 rng (20261203);
        auto uni = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        auto chance = [&] (double p) { return uni (0.0, 1.0) < p; };

        beginTest ("Playing: bit for bit with Jung's DrumVoice, level and pan from the ticks");
        int scenarios = 0, mismatched = 0, compared = 0;
        float worst = 0.0f;
        for (int scenario = 0; scenario < 32; ++scenario)
        {
            // the sample: the zone file's audio, stereo (a right side that differs sometimes) or mono
            jung::SampleData js;
            const bool mono = scenario % 5 == 3;
            js.numChannels = mono ? 1 : 2;
            for (int c = 0; c < js.numChannels; ++c)
            {
                js.channels[c] = zones.channels[(size_t) c];
                if (c == 1 && scenario % 3 == 1)
                    for (auto& v : js.channels[1])
                        v *= 0.55f;
            }
            js.numFrames = zones.frames();
            js.sampleRate = scenario % 4 == 2 ? 44100.0 : zones.rate;   // a sample at another rate than the host's
            js.markers = zones.slices;
            sp::DrumSample ps;
            ps.numChannels = js.numChannels;
            for (int c = 0; c < js.numChannels; ++c)
                ps.channels[c] = js.channels[c].data();
            ps.numFrames = js.numFrames;
            ps.sampleRate = js.sampleRate;
            ps.markers = js.markers;
            const float host = scenario % 3 == 2 ? 44100.0f : 48000.0f;

            jung::VoiceSettings vs;
            vs.mode = jung::VoiceMode::sample;
            vs.drive = 0.0f;
            vs.filterType = jung::FilterType::lowPass;
            vs.cutoffHz = 20000.0f;
            vs.resonance = 0.0f;
            vs.sampleLpHz = 20000.0f;
            vs.sampleLpRes = 0.0f;
            vs.levelDb = (float) uni (-12.0, 6.0);
            vs.pan = chance (0.5) ? (float) uni (-1.0, 1.0) : 0.0f;
            vs.tuneSemis = chance (0.4) ? (float) uni (-12.0, 12.0) : 0.0f;
            vs.velSens = (float) uni (0.0, 1.0);
            vs.sampleStart = chance (0.4) ? (float) uni (0.0, 0.6) : 0.0f;
            vs.sampleAttackMs = chance (0.4) ? (float) uni (0.0, 40.0) : 0.0f;
            vs.sampleHoldMs = chance (0.3) ? jung::sampleHoldInfinite + 1.0f : (float) uni (0.0, 800.0);
            vs.sampleDecayMs = (float) uni (20.0, 2000.0);
            vs.sliceCount = std::array<int, 5> { 0, -1, -1, 4, 16 }[(size_t) uni (0.0, 4.99)];
            vs.slice = (int) uni (0.0, 20.0);
            vs.samplePitchSemis = chance (0.3) ? (float) uni (-5.0, 5.0) : 0.0f;
            vs.lfoShape = (jung::LfoShape) (int) uni (0.0, 4.99);
            vs.lfoRateHz = (float) uni (0.3, 12.0);
            vs.lfoSyncBeats = chance (0.3) ? std::array<float, 3> { 0.25f, 1.0f, 2.0f }[(size_t) uni (0.0, 2.99)] : 0.0f;
            vs.lfoRetrigger = chance (0.4);
            vs.modEnvAttackMs = (float) uni (0.0, 50.0);
            vs.modEnvDecayMs = (float) uni (20.0, 800.0);
            for (auto& slot : vs.mods)   // every source; every destination but cutoff (the filter: processing)
            {
                slot.source = chance (0.35) ? jung::ModSource::off : (jung::ModSource) (int) uni (1.0, 5.99);
                slot.dest = std::array<jung::ModDest, 5> { jung::ModDest::pitch, jung::ModDest::level, jung::ModDest::pan,
                                                           jung::ModDest::decay, jung::ModDest::start }[(size_t) uni (0.0, 4.99)];
                slot.amount = chance (0.15) ? 0.0f : (float) uni (-1.0, 1.0);
            }
            sp::DrumPlaySettings pset;
            pset.bandLimited = false;   // 1.21.0: Jung's reading, to compare with his voice
            pset.tuneSemis = vs.tuneSemis;
            pset.velSens = vs.velSens;
            pset.sampleStart = vs.sampleStart;
            pset.sampleAttackMs = vs.sampleAttackMs;
            pset.sampleHoldMs = vs.sampleHoldMs;
            pset.sampleDecayMs = vs.sampleDecayMs;
            pset.sliceCount = vs.sliceCount;
            pset.slice = vs.slice;
            pset.samplePitchSemis = vs.samplePitchSemis;
            pset.lfoShape = (sp::LfoShape) (int) vs.lfoShape;
            pset.lfoRateHz = vs.lfoRateHz;
            pset.lfoSyncBeats = vs.lfoSyncBeats;
            pset.lfoRetrigger = vs.lfoRetrigger;
            pset.modEnvAttackMs = vs.modEnvAttackMs;
            pset.modEnvDecayMs = vs.modEnvDecayMs;
            for (size_t k = 0; k < vs.mods.size(); ++k)
                pset.mods[k] = { (sp::ModSource) (int) vs.mods[k].source, (sp::ModDest) (int) vs.mods[k].dest, vs.mods[k].amount };

            const int voice = (int) uni (0.0, 7.99);
            jung::DrumVoice ref;
            sp::DrumInstrument ins;
            Gains gains;
            gains.levelDb = vs.levelDb;
            gains.pan = vs.pan;
            ref.prepare (host, 12345u, voice);
            ins.prepare (host, voice);
            ref.setSettings (vs);
            ins.setSettings (pset);
            ref.setSample (&js);
            ins.setSample (&ps);
            ins.setTickListener (&gains);

            const int total = (int) (5.0 * host);
            const double bpm = uni (70.0, 180.0);
            std::vector<float> rl ((size_t) total, 0.0f), rr ((size_t) total, 0.0f), il ((size_t) total, 0.0f), ir ((size_t) total, 0.0f);
            int next = 0;
            for (int s = 0; s < total;)
            {
                const int n = std::min (total - s, chance (0.2) ? 1 + (int) uni (0.0, 16.0) : 1 + (int) uni (0.0, 1024.0));
                jung::Timeline jt { s, s / (double) host * bpm / 60.0, bpm, host };
                sp::Timeline pt { s, jt.ppq, bpm, host };
                if (s >= next)
                {
                    next = s + (int) uni (0.01 * host, 0.5 * host);
                    const double what = uni (0.0, 1.0);
                    if (what < 0.65)
                    {
                        const float vel = (float) uni (0.05, 1.0);
                        const int slice = chance (0.3) ? (int) uni (0.0, 12.0) : -1;
                        ref.trigger (vel, slice, jt);
                        ins.trigger (vel, slice, pt);
                    }
                    else if (what < 0.75)
                    {
                        ref.choke();
                        ins.choke();
                    }
                    else if (what < 0.85)
                    {
                        const float a = (float) uni (0.0, 1.0), b = chance (0.5) ? (float) uni (0.0, 1.0) : 0.0f;
                        ref.setChannelPressure (a);
                        ins.setChannelPressure (a);
                        ref.setPolyPressure (b);
                        ins.setPolyPressure (b);
                    }
                    else
                    {
                        const float bend = chance (0.3) ? 0.0f : (float) uni (-2.0, 2.0);
                        ref.setPitchBend (bend);
                        ins.setPitchBend (bend);
                    }
                }
                ref.render (rl.data() + s, rr.data() + s, n, jt);
                gains.callStart = s;
                const int done = ins.render (il.data() + s, ir.data() + s, n, pt);
                gains.apply (il.data() + s, ir.data() + s, done);
                expect (ref.isActive() == ins.isActive());
                s += n;
            }
            for (int i = 0; i < total; ++i)
            {
                ++compared;
                if (std::abs (il[(size_t) i] - rl[(size_t) i]) > 0.0f || std::abs (ir[(size_t) i] - rr[(size_t) i]) > 0.0f)
                {
                    ++mismatched;
                    worst = std::max (worst, std::abs (il[(size_t) i] - rl[(size_t) i]));
                }
            }
            ++scenarios;
        }
        expectEquals (mismatched, 0, juce::String (scenarios) + " scenarios, " + juce::String (compared) + " frames, worst "
                                         + juce::String (worst));

        beginTest ("Hits count up and down a sample's playing hits");
        {
            sp::DrumSample ps;
            ps.numChannels = 2;
            ps.channels[0] = zones.channels[0].data();
            ps.channels[1] = zones.channels[1].data();
            ps.numFrames = zones.frames();
            ps.sampleRate = zones.rate;
            ps.markers = zones.slices;
            std::atomic<int> hits { 0 };
            ps.playingHits = &hits;
            sp::DrumPlaySettings st;
            st.sliceCount = -1;
            st.sampleHoldMs = 0.0f;
            st.sampleDecayMs = 50.0f;
            sp::DrumInstrument ins;
            ins.prepare (48000.0f, 0);
            ins.setSettings (st);
            ins.setSample (&ps);
            std::vector<float> l (48000, 0.0f), r (48000, 0.0f);
            expect (ins.trigger (1.0f, 2, { 0, 0.0, 120.0, 48000.0 }));
            expectEquals (hits.load(), 1);
            ins.trigger (1.0f, 3, { 0, 0.0, 120.0, 48000.0 });
            const int done = ins.render (l.data(), r.data(), 48000, { 0, 0.0, 120.0, 48000.0 });
            expect (done < 48000 && ! ins.isActive(), "fell silent (a 50 ms decay) and stopped there");
            expectEquals (hits.load(), 0);
        }

        beginTest ("fadeOut: the newest hit fades out over 3 ms (144 / 144 down to 0 at 48 kHz), then silence");
        {
            sp::DrumSample ps;
            ps.numChannels = 1;
            std::vector<float> ones (48000, 0.5f);
            ps.channels[0] = ones.data();
            ps.numFrames = 48000;
            ps.sampleRate = 48000.0;
            sp::DrumPlaySettings st;
            st.velSens = 0.0f;
            sp::DrumInstrument ins;
            ins.prepare (48000.0f, 0);
            ins.setSettings (st);
            ins.setSample (&ps);
            std::vector<float> l (2000, 0.0f), r (2000, 0.0f);
            expect (ins.trigger (1.0f, -1, { 0, 0.0, 120.0, 48000.0 }));
            ins.render (l.data(), r.data(), 100, { 0, 0.0, 120.0, 48000.0 });
            ins.fadeOut();
            const int done = ins.render (l.data() + 100, r.data() + 100, 1900, { 100, 0.0, 120.0, 48000.0 });
            expectEquals (done, 145, "the 3 ms fade (144 / 144 down to 0 / 144), then it stops");
            expectEquals (l[100 + 144], 0.0f);
            expect (! ins.isActive());
            expectWithinAbsoluteError (l[100], 0.5f * 144.0f / 144.0f, 1.0e-6f);
            expectWithinAbsoluteError (l[100 + 72], 0.5f * 72.0f / 144.0f, 1.0e-6f);
        }
    }
};

// 1.21.0 (Chop's owner: "a lot of aliasing" when a note plays high above its take): band-limited reading. A 15 kHz
// tone an octave up would be 30 kHz, above 48 kHz audio's 24: it must vanish, not fold back to 18 kHz; a 5 kHz tone an
// octave up (10 kHz) must come through whole; Hermite (Jung's reading, bandLimited off) shows what it was.
class AliasTests : public juce::UnitTest
{
public:
    AliasTests() : UnitTest ("Band-limited reading: no aliasing above the take's pitch", "SamplePlay") {}

    static std::vector<float> tone (double hz, double rate, int frames)
    {
        std::vector<float> x ((size_t) frames);
        for (int i = 0; i < frames; ++i)
            x[(size_t) i] = 0.5f * (float) std::sin (2.0 * 3.14159265358979323846 * hz * i / rate);
        return x;
    }
    static double rmsDb (const float* x, int from, int to)
    {
        double s = 0.0;
        for (int i = from; i < to; ++i)
            s += (double) x[i] * x[i];
        return 10.0 * std::log10 (std::max (s / std::max (1, to - from), 1.0e-30)) - 20.0 * std::log10 (0.5 / std::sqrt (2.0));
    }

    void runTest() override
    {
        const double rate = 48000.0;
        const int frames = (int) rate;
        auto general = [&] (double hz, int shift, bool limited)
        {
            auto zs = std::make_shared<core::ZoneSet>();
            zs->rate = rate;
            zs->channels = { tone (hz, rate, frames) };
            zs->slices = { 0 };
            zs->roots = { 60 };
            zs->tags = { 0 };
            zs->noteIndex = { 0 };
            zs->kinds = { 0 };
            zs->chordNotes = { {} };
            sp::GeneralInstrument p;
            p.prepare (rate);
            p.setZones (sp::prepareZones (zs));
            p.kind = 0;
            p.octave = 0;
            p.pitchMode = sp::GeneralInstrument::speed;
            p.loop = false;
            p.bandLimited = limited;
            const auto out = run (p, 0.4, keys ({ { 60 + shift, 0.0, -1.0 } }, rate), rate, 1);
            return rmsDb (out.getReadPointer (0), (int) (0.05 * rate), (int) (0.35 * rate));
        };

        beginTest ("General: a 15 kHz tone an octave up is gone (it folded back with Hermite)");
        {
            const double sincDb = general (15000.0, 12, true), hermiteDb = general (15000.0, 12, false), passDb = general (5000.0, 12, true);
            logMessage ("    15 kHz, octave up: band-limited " + juce::String (sincDb, 1) + " dB, Hermite " + juce::String (hermiteDb, 1)
                        + " dB; 5 kHz octave up " + juce::String (passDb, 1) + " dB (vs the take)");
            expect (hermiteDb > -30.0, "Hermite folds it back (the test can see aliasing)");
            expect (sincDb < -60.0, "band-limited: gone");
            expect (passDb - general (5000.0, 0, true) > -1.0, "a tone that fits comes through whole");
        }

        beginTest ("General: at the take's own pitch, its frames as they are; a fifth down, in band");
        {
            expect (std::abs (general (15000.0, 0, true) - general (15000.0, 0, false)) < 0.01, "own pitch: the same as before");
            expect (general (15000.0, -7, true) > -1.5, "a fifth down: 10 kHz, kept");
        }

        beginTest ("The kernel: a whole frame at the full band is itself; inside the band its gain is 1");
        {
            const auto x = tone (1000.0, rate, 4000);
            auto at = [&] (int k) { return x[(size_t) k]; };
            float worst = 0.0f;
            for (int k = 100; k < 200; ++k)
                worst = std::max (worst, std::abs (sp::sinc::read (at, 0, 4000, (double) k, 1.0) - x[(size_t) k]));
            expectEquals (worst, 0.0f, "exact at whole frames");
            double e = 0.0;
            for (int k = 100; k < 2000; ++k)
            {
                const double p = k + 0.37, want = 0.5 * std::sin (2.0 * 3.14159265358979323846 * 1000.0 * p / rate);
                e = std::max (e, std::abs (sp::sinc::read (at, 0, 4000, p, 1.0) - want));
            }
            expect (e < 2.0e-4, "between frames, within -68 dB of the true wave (" + juce::String (e, 6) + ")");
        }

        beginTest ("Drums: a 15 kHz hit an octave up is gone");
        {
            auto drum = [&] (bool limited)
            {
                auto x = tone (15000.0, rate, frames);
                sp::DrumSample ps;
                ps.numChannels = 1;
                ps.channels[0] = x.data();
                ps.numFrames = frames;
                ps.sampleRate = rate;
                sp::DrumPlaySettings st;
                st.velSens = 0.0f;
                st.tuneSemis = 12.0f;
                st.bandLimited = limited;
                sp::DrumInstrument ins;
                ins.prepare ((float) rate, 0);
                ins.setSettings (st);
                ins.setSample (&ps);
                std::vector<float> l ((size_t) (0.3 * rate), 0.0f), r (l.size(), 0.0f);
                ins.trigger (1.0f, -1, { 0, 0.0, 120.0, rate });
                ins.render (l.data(), r.data(), (int) l.size(), { 0, 0.0, 120.0, rate });
                return rmsDb (l.data(), (int) (0.02 * rate), (int) (0.2 * rate));
            };
            const double sincDb = drum (true), hermiteDb = drum (false);
            logMessage ("    drums: band-limited " + juce::String (sincDb, 1) + " dB, Hermite " + juce::String (hermiteDb, 1) + " dB");
            expect (hermiteDb > -30.0);
            expect (sincDb < -60.0);
        }
    }
};

class DynamicTests : public juce::UnitTest
{
public:
    DynamicTests() : UnitTest ("Dynamic: the take by each key's pressure", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        auto instrument = [&] (int kind, int voices = 10)
        {
            auto p = std::make_unique<sp::GeneralInstrument>();
            p->prepare (rate);
            p->setZones (f.prepared);
            p->kind = kind;
            p->octave = 0;
            p->voices = voices;
            return p;
        };
        auto diff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
        {
            float d = 0.0f;
            for (int c = 0; c < a.getNumChannels(); ++c)
                for (int i = from; i < std::min (to, a.getNumSamples()); ++i)
                    d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
            return d;
        };
        auto press = [&] (juce::MidiBuffer m, int key, std::initializer_list<std::pair<double, float>> values)
        {
            for (const auto& [at, v] : values)
                m.addEvent (key < 0 ? juce::MidiMessage::channelPressureChange (1, juce::roundToInt (v * 127.0f))
                                    : juce::MidiMessage::aftertouchChange (1, key, juce::roundToInt (v * 127.0f)),
                            (int) (at * rate));
            return m;
        };
        const int key = 36;   // C2: the vibrato take (G2) pitched down, the long one (E1) up: both long enough
        const auto held = keys ({ { key, 0.0, -1.0 } }, rate);

        beginTest ("No pressure: the long take, exactly as Play long");
        {
            auto d = instrument (sp::GeneralInstrument::dynamicKind);
            auto l = instrument (longK);
            const auto a = run (*d, 1.2, held, rate), b = run (*l, 1.2, held, rate);
            expectEquals (diff (a, b, 0, a.getNumSamples()), 0.0f);
            expect (a.getMagnitude (0, a.getNumSamples()) > 0.05f);
        }

        beginTest ("10 % and more: the vibrato take, joined in phase at its level; under 8 %: back to the long one, smoothly");
        {
            // (looping, so both takes last: the change takes 400 ms each way, 1.8.0)
            auto looping = [&] (int kind) { auto p = instrument (kind); p->loop = true; return p; };
            auto d = looping (sp::GeneralInstrument::dynamicKind);
            const auto a = mono (run (*d, 1.5, press (held, key, { { 0.1, 0.5f }, { 0.7, 0.0f } }), rate));
            auto v = looping (vibratoK);
            const auto vib = mono (run (*v, 1.5, held, rate));
            auto l = looping (longK);
            const auto lng = mono (run (*l, 1.5, held, rate));
            float before = 0.0f;
            for (int i = 0; i < (int) (0.1 * rate); ++i)
                before = std::max (before, std::abs (a[(size_t) i] - lng[(size_t) i]));
            expectEquals (before, 0.0f, "the long take until the pressure");
            // which take it plays: the best normalised correlation within +-1 period (the new take joins in phase)
            auto alike = [&] (const std::vector<float>& x, const std::vector<float>& y, double from, double to)
            {
                double best = -1.0;
                const int f = (int) (from * rate), t = (int) (to * rate), lag = (int) (rate / 65.4);   // C2's period
                for (int k = -lag; k <= lag; ++k)
                {
                    double xy = 0.0, xx = 0.0, yy = 0.0;
                    for (int i = f; i < t; ++i)
                    {
                        const double p = x[(size_t) i], q = y[(size_t) std::clamp (i + k, 0, (int) y.size() - 1)];
                        xy += p * q; xx += p * p; yy += q * q;
                    }
                    best = std::max (best, xx > 0.0 && yy > 0.0 ? xy / std::sqrt (xx * yy) : -1.0);
                }
                return best;
            };
            const double onVib = alike (a, vib, 0.56, 0.68), onLong = alike (a, lng, 0.56, 0.68);
            expect (onVib > 0.95 && onVib > onLong, "then the vibrato take: " + juce::String (onVib) + " (long " + juce::String (onLong) + ")");
            const double back = alike (a, lng, 1.2, 1.4);
            expect (back > 0.95, "back on the long take: " + juce::String (back));
            // the level through both changes: 20 ms steps no bigger than the takes' own (+ 0.5 dB)
            auto steps = [&] (const std::vector<float>& x)
            {
                float worst = 0.0f, prev = 0.0f;
                const int n = (int) (0.02 * rate);
                for (int f = (int) (0.06 * rate), k = 0; f + n < (int) (1.45 * rate); f += n, ++k)
                {
                    double ss = 0.0;
                    for (int i = f; i < f + n; ++i)
                        ss += (double) x[(size_t) i] * x[(size_t) i];
                    const float db = (float) (10.0 * std::log10 (ss / n + 1.0e-20));
                    if (k > 0)
                        worst = std::max (worst, std::abs (db - prev));
                    prev = db;
                }
                return worst;
            };
            const float own = std::max (steps (vib), steps (lng)), got = steps (a);
            expect (got < own + 0.5f, "level steps " + juce::String (got, 2) + " dB (the takes' own " + juce::String (own, 2) + ")");
            const float jumps = maxStep (a, (int) (0.1 * rate), (int) (1.3 * rate));
            const float ownJumps = std::max (maxStep (vib, (int) (0.1 * rate), (int) (1.3 * rate)), maxStep (lng, (int) (0.1 * rate), (int) (1.3 * rate)));
            expect (jumps < 1.2f * ownJumps, "no jump at the crossfades: " + juce::String (jumps) + " vs " + juce::String (ownJumps));
        }

        beginTest ("keyViews: every sounding key, its pressure and take (a display)");
        {
            auto d = instrument (sp::GeneralInstrument::dynamicKind);
            run (*d, 0.5, press (keys ({ { key, 0.0, -1.0 }, { 31, 0.0, -1.0 } }, rate), key, { { 0.1, 0.7f } }), rate);
            sp::GeneralInstrument::KeyView v[16];
            const int n = d->keyViews (v, 16);
            expectEquals (n, 2);
            for (int i = 0; i < n; ++i)
            {
                expect (v[i].held);
                expect (v[i].zone >= 0 && v[i].root >= 0, "1.14.0: the zone it plays and its root");
                if (v[i].zone >= 0 && v[i].root >= 0)
                    expect (std::abs (v[i].root - v[i].key) <= 24, "a zone near the key");
                if (v[i].key == key)
                {
                    expectWithinAbsoluteError (v[i].pressure, 0.7f, 0.01f);
                    expectEquals (v[i].tag, vibratoK);
                    expect (v[i].vibratoCents > 1.0f, "the played vibrato from 60 %");
                }
                else
                {
                    expectEquals (v[i].key, 31);
                    expectEquals (v[i].pressure, 0.0f);
                    expectEquals (v[i].tag, longK);
                }
            }
        }

        beginTest ("1.8.0: pressing and letting go within the 400 ms change: no step bigger than the takes' own");
        {
            auto looping = [&] (int kind) { auto p = instrument (kind); p->loop = true; return p; };
            auto d = looping (sp::GeneralInstrument::dynamicKind);
            const auto a = mono (run (*d, 1.6, press (held, key, { { 0.1, 0.5f }, { 0.25, 0.0f }, { 0.3, 0.7f }, { 0.35, 0.0f } }), rate));
            auto v = looping (vibratoK);
            auto l = looping (longK);
            const auto vib = mono (run (*v, 1.6, held, rate)), lng = mono (run (*l, 1.6, held, rate));
            auto steps = [&] (const std::vector<float>& x)
            {
                float worst = 0.0f, prev = 0.0f;
                const int n = (int) (0.02 * rate);
                for (int f = (int) (0.06 * rate), k = 0; f + n < (int) (1.55 * rate); f += n, ++k)
                {
                    double ss = 0.0;
                    for (int i = f; i < f + n; ++i)
                        ss += (double) x[(size_t) i] * x[(size_t) i];
                    const float db = (float) (10.0 * std::log10 (ss / n + 1.0e-20));
                    if (k > 0)
                        worst = std::max (worst, std::abs (db - prev));
                    prev = db;
                }
                return worst;
            };
            const float own = std::max (steps (vib), steps (lng)), got = steps (a);
            expect (got < own + 0.5f, "level steps " + juce::String (got, 2) + " dB (the takes' own " + juce::String (own, 2) + ")");
            expect (maxStep (a, (int) (0.1 * rate), (int) (1.5 * rate)) < 1.2f * std::max (maxStep (vib, (int) (0.1 * rate), (int) (1.5 * rate)), maxStep (lng, (int) (0.1 * rate), (int) (1.5 * rate))));
        }

        beginTest ("Channel pressure: every held key; a key pressed later starts with it");
        {
            auto d = instrument (sp::GeneralInstrument::dynamicKind);
            const auto later = keys ({ { key, 0.05, -1.0 } }, rate);
            const auto a = run (*d, 0.8, press (later, -1, { { 0.0, 0.5f } }), rate);
            auto v = instrument (vibratoK);
            const auto vib = run (*v, 0.8, later, rate);
            expect (diff (a, vib, 0, a.getNumSamples()) < 1.0e-6f, "the vibrato take from the start");
        }

        beginTest ("Per key: one key's aftertouch moves only that key");
        {
            // what the aftertouch changes with G1 held too = what it changes on C2 alone (G1 untouched)
            const auto two = keys ({ { key, 0.0, -1.0 }, { 31, 0.0, -1.0 } }, rate);
            const auto one = keys ({ { key, 0.0, -1.0 } }, rate);
            auto play = [&] (const juce::MidiBuffer& m)
            {
                auto d = instrument (sp::GeneralInstrument::dynamicKind);
                return run (*d, 0.6, m, rate);
            };
            auto a = play (press (two, key, { { 0.1, 0.6f } }));
            const auto b = play (two);
            auto c = play (press (one, key, { { 0.1, 0.6f } }));
            const auto d = play (one);
            for (int ch = 0; ch < 2; ++ch)
            {
                a.addFrom (ch, 0, b, ch, 0, b.getNumSamples(), -1.0f);
                c.addFrom (ch, 0, d, ch, 0, d.getNumSamples(), -1.0f);
            }
            const float dd = diff (a, c, 0, a.getNumSamples());
            expect (dd < 1.0e-4f, "only C2 changes: " + juce::String (dd));
            expect (a.getMagnitude (0, a.getNumSamples()) > 1.0e-2f, "and it does change");
        }

        beginTest ("1.11.0: vibratoReach: no vibrato take farther than the reach from the long one; the played vibrato instead");
        {
            // C2 (36): the long take is an E1 (28), the nearest vibrato take a G2 (43), 15 semitones apart
            auto withReach = [&] (int reach)
            {
                auto d = instrument (sp::GeneralInstrument::dynamicKind);
                d->vibratoReach = reach;
                d->loop = true;
                run (*d, 0.8, press (held, key, { { 0.1, 0.5f } }), rate);
                return d;
            };
            auto far = withReach (2);
            expect (far->playingZone() >= 0 && f.zones->tags[(size_t) far->playingZone()] == longK, "the long take stays");
            sp::GeneralInstrument::KeyView v[4];
            expect (far->keyViews (v, 4) == 1 && v[0].vibratoCents > 1.0f, "with the played vibrato (from 10 %)");
            auto any = withReach (-1);
            expect (any->playingZone() >= 0 && f.zones->tags[(size_t) any->playingZone()] == vibratoK, "no limit: the vibrato take");
            auto wide = withReach (15);
            expect (wide->playingZone() >= 0 && f.zones->tags[(size_t) wide->playingZone()] == vibratoK, "within the reach: the vibrato take");
        }

        beginTest ("1.10.0: the played vibrato swings the same interval on low and high keys, equally up and down; wider above 60 %");
        {
            // (no vibrato take: the long one, the played vibrato from 10 %). The pitch every 5 ms in 40 ms windows (two
            // periods of G1; they average a 5.5 Hz swing a little: ~0.92 of it)
            auto readings = [&] (int k, float pressure)
            {
                auto d = instrument (sp::GeneralInstrument::dynamicKind);
                d->dynamicVibrato = 99;
                d->loop = true;   // (the short E1 take, pitched up, lasts)
                const auto out = mono (run (*d, 1.4, press (keys ({ { k, 0.0, -1.0 } }, rate), k, { { 0.0, pressure } }), rate));
                const double f0 = 440.0 * std::exp2 ((k - 69.0) / 12.0);
                const int w = (int) (0.055 * rate);   // (two periods of 40 Hz: G1 searched from 41 Hz)
                std::vector<double> c;
                for (int at = (int) (0.4 * rate); at + w < (int) (1.2 * rate); at += (int) (0.005 * rate))
                    if (const auto e = core::pitch::yin (out.data() + at, w, rate, f0 / 1.2, f0 * 1.2); e.hz > 0.0 && e.clarity > 0.8)
                        c.push_back (1200.0 * std::log2 (e.hz / f0));
                std::sort (c.begin(), c.end());
                return c;
            };
            auto swing = [&] (int k, float pressure, double& up, double& down)
            {
                const auto still = readings (k, 0.0f), c = readings (k, pressure);
                const double centre = still.empty() ? 0.0 : still[still.size() / 2];   // the key's own pitch, no vibrato
                up = c.empty() ? 0.0 : c[c.size() * 97 / 100] - centre;
                down = c.empty() ? 0.0 : centre - c[c.size() * 3 / 100];
            };
            for (const auto& [pressure, cents] : { std::pair<float, double> { 0.4f, 50.0 }, std::pair<float, double> { 1.0f, 100.0 } })
            {
                double upLow, downLow, upHigh, downHigh;
                swing (31, pressure, upLow, downLow);    // G1 (the E1 take, up 3)
                swing (50, pressure, upHigh, downHigh);  // D3 (the E1 take, up 22)
                logMessage (juce::String (juce::roundToInt (pressure * 100)) + " %: G1 +" + juce::String (upLow, 0) + " / -" + juce::String (downLow, 0)
                            + " c, D3 +" + juce::String (upHigh, 0) + " / -" + juce::String (downHigh, 0) + " c (set +-" + juce::String (cents, 0) + ")");
                for (const double v : { upLow, downLow, upHigh, downHigh })
                    expect (v > 0.75 * cents && v < 1.1 * cents, juce::String (v, 1) + " c of +-" + juce::String (cents, 0));
                expect (std::abs (upLow - downLow) < 0.12 * cents && std::abs (upHigh - downHigh) < 0.12 * cents, "equally up and down");
                expect (std::abs (upLow + downLow - upHigh - downHigh) < 0.15 * cents, "the same on a low and a high key");
            }
            expectEquals (sp::GeneralInstrument::playedVibratoDepth (0.5f, true), 0.0, "with a vibrato take: none under 60 %");
            expectEquals (sp::GeneralInstrument::playedVibratoDepth (0.8f, true), 75.0);
        }

        beginTest ("Loops (1.6.0): every take's seam matches closely, the vibrato take's in step with its vibrato");
        {
            const auto& zs = *f.zones;
            for (int z = 0; z < zs.zones(); ++z)
            {
                const auto& lp = f.prepared->loops[(size_t) z];
                if (! lp.valid() || zs.kinds[(size_t) z] == 7 || zs.kinds[(size_t) z] == 5 || zs.kinds[(size_t) z] == 3)
                    continue;   // (a chord's, a slide's, a fall's own changes aside)
                expect (lp.match > 0.9f, "take " + juce::String (z) + " (" + core::allKinds[zs.kinds[(size_t) z]] + "): match " + juce::String (lp.match, 3));
                expect (lp.start >= lp.fade && lp.end > lp.start + 2 * lp.fade);
                expectEquals ((int) lp.level.size(), (int) lp.gain.size());
            }
        }

        beginTest ("Loops (1.7.0): a wide sung vibrato loops over whole cycles (two or more), in step");
        {
            auto voice = sctest::silence (3.5);
            sctest::Tone t { 0.2, 3.0, 48.0 };
            t.kind = sctest::Kind::sine;
            t.vibratoCents = 100.0;
            t.vibratoHz = 5.0;
            sctest::render (voice, t);
            const auto an = core::analyse (voice, {}, { false });
            auto zs = std::make_shared<core::ZoneSet> (core::renderTakes (voice, an));
            // the take is retuned (resampled) by its measured cents: its vibrato is 5 Hz x 2^(-cents / 1200) in it
            const double hz = an.notes.empty() ? 5.0 : 5.0 * std::exp2 (-an.notes[0].cents / 1200.0);
            expectEquals (zs->zones(), 1);
            if (zs->zones() == 1)
            {
                const auto prep = sp::prepareZones (zs);
                const auto& lp = prep->loops[0];
                const double seconds = (lp.end - lp.start) / zs->rate, cycles = seconds * hz;
                logMessage ("vibrato loop " + juce::String (lp.start / zs->rate, 3) + "-" + juce::String (lp.end / zs->rate, 3) + " s ("
                            + juce::String (cycles, 2) + " cycles), fade " + juce::String (lp.fade / zs->rate, 3) + " s, match " + juce::String (lp.match, 2));
                expect (lp.valid());
                expect (cycles >= 1.95, "two cycles or more");
                expect (std::abs (cycles - std::round (cycles)) < 0.1, "whole cycles: " + juce::String (cycles, 2));
                expect (lp.match > 0.8f);
            }
        }

        beginTest ("Mono with Dynamic: a new key still takes over cleanly after a change of take");
        {
            auto d = instrument (sp::GeneralInstrument::dynamicKind, 1);
            const auto a = run (*d, 1.0, press (keys ({ { key, 0.0, 0.6 }, { 31, 0.5, -1.0 } }, rate), key, { { 0.2, 0.6f } }), rate);
            auto l = instrument (longK, 1);   // the same presses (equal takes go in turn)
            const auto g1 = run (*l, 1.0, keys ({ { key, 0.0, 0.6 }, { 31, 0.5, -1.0 } }, rate), rate);
            expect (diff (a, g1, (int) (0.52 * rate), a.getNumSamples()) < 1.0e-6f, "then only G1");
        }
    }
};

class EnvelopeTests : public juce::UnitTest
{
public:
    EnvelopeTests() : UnitTest ("The envelope (General + Loop)", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        const int key = 28;   // E1: its own long take, at its pitch
        auto instrument = [&] (bool env, float a, float d, float sus, float r)
        {
            auto p = std::make_unique<sp::GeneralInstrument>();
            p->prepare (rate);
            p->setZones (f.prepared);
            p->kind = longK;
            p->octave = 0;
            p->loop = true;
            p->envelope = env;
            p->envAttack = a;
            p->envDecay = d;
            p->envSustain = sus;
            p->envRelease = r;
            return p;
        };
        auto rms = [&] (const std::vector<float>& x, double from, double to)
        {
            double ss = 0.0;
            const int a = (int) (from * rate), b = std::min ((int) x.size(), (int) (to * rate));
            for (int i = a; i < b; ++i)
                ss += (double) x[(size_t) i] * x[(size_t) i];
            return std::sqrt (ss / std::max (1, b - a));
        };
        // which zone plays, and where its sound settles
        auto probe = instrument (false, 0, 0, 1, 0);
        run (*probe, 0.05, keys ({ { key, 0.0, -1.0 } }, rate), rate);
        const int z = probe->playingZone();
        expect (z >= 0);
        if (z < 0)
            return;
        const int steady = f.prepared->loops[(size_t) z].steady;
        logMessage ("the E1 long take settles " + juce::String (steady / rate, 3) + " s in");
        expect (steady > (int) (0.02 * rate) && steady < (int) (0.5 * rate));

        beginTest ("Off: exactly as before");
        {
            auto off = instrument (false, 0.5f, 0.5f, 0.2f, 1.0f), plain = instrument (false, 0.08f, 0.3f, 0.85f, 0.4f);
            const auto a = run (*off, 1.0, keys ({ { key, 0.0, 0.6 } }, rate), rate), b = run (*plain, 1.0, keys ({ { key, 0.0, 0.6 } }, rate), rate);
            float d = 0.0f;
            for (int i = 0; i < a.getNumSamples(); ++i)
                d = std::max (d, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            expectEquals (d, 0.0f);
        }

        beginTest ("On: the take starts where it has settled (its attack skipped)");
        {
            auto on = instrument (true, 0.001f, 0.01f, 1.0f, 0.5f), plain = instrument (false, 0, 0, 1, 0);
            const auto a = mono (run (*on, 0.4, keys ({ { key, 0.0, -1.0 } }, rate), rate));
            const auto b = mono (run (*plain, 0.8, keys ({ { key, 0.0, -1.0 } }, rate), rate));
            float d = 0.0f;
            for (int i = 100; i < (int) (0.2 * rate); ++i)
                d = std::max (d, std::abs (a[(size_t) i] - b[(size_t) (i + steady)]));
            expect (d < 1.0e-5f, "the take from its steady point: " + juce::String (d));
        }

        beginTest ("ADSR: the attack rises, decays to the sustain, holds; the release follows the key up");
        {
            auto on = instrument (true, 0.2f, 0.2f, 0.5f, 0.3f), full = instrument (true, 0.001f, 0.01f, 1.0f, 0.3f);
            const auto a = mono (run (*on, 2.0, keys ({ { key, 0.0, 1.2 } }, rate), rate));
            const auto b = mono (run (*full, 2.0, keys ({ { key, 0.0, 1.2 } }, rate), rate));
            const double early = rms (a, 0.04, 0.06) / rms (b, 0.04, 0.06), top = rms (a, 0.19, 0.21) / rms (b, 0.19, 0.21);
            const double held = rms (a, 0.8, 1.1) / rms (b, 0.8, 1.1);
            logMessage ("attack at 50 ms " + juce::String (early, 2) + ", at 200 ms " + juce::String (top, 2) + ", sustain " + juce::String (held, 2));
            expectWithinAbsoluteError (early, 0.25, 0.06);
            expectWithinAbsoluteError (top, 1.0, 0.08);
            expectWithinAbsoluteError (held, 0.5, 0.03);
            expect (rms (a, 1.25, 1.3) > 0.2 * rms (a, 1.0, 1.15), "still sounding 50-100 ms into a 300 ms release");
            expect (rms (a, 1.45, 1.5) < 0.05 * rms (a, 1.0, 1.15), "nearly silent at its end");
            expectEquals (rms (a, 1.85, 2.0), 0.0, "and then stopped (at -80 dB, about twice the release time)");
            expect (maxStep (a, (int) (1.15 * rate), (int) (1.6 * rate)) <= maxStep (a, (int) (0.5 * rate), (int) (1.15 * rate)), "no click at the key up");
        }

        beginTest ("Dynamic with the envelope: a change of take keeps the envelope going");
        {
            auto d = instrument (true, 0.3f, 0.2f, 0.7f, 0.3f);
            d->kind = sp::GeneralInstrument::dynamicKind;
            juce::MidiBuffer m = keys ({ { 36, 0.0, -1.0 } }, rate);
            m.addEvent (juce::MidiMessage::aftertouchChange (1, 36, 80), (int) (0.6 * rate));
            const auto a = mono (run (*d, 1.5, m, rate));
            float worst = 0.0f, prev = 0.0f;
            const int n = (int) (0.02 * rate);
            for (int fr = (int) (0.5 * rate), k = 0; fr + n < (int) (1.4 * rate); fr += n, ++k)
            {
                double ss = 0.0;
                for (int i = fr; i < fr + n; ++i)
                    ss += (double) a[(size_t) i] * a[(size_t) i];
                const float db = (float) (10.0 * std::log10 (ss / n + 1.0e-20));
                if (k > 0)
                    worst = std::max (worst, std::abs (db - prev));
                prev = db;
            }
            expect (worst < 3.0f, "level steps through the change " + juce::String (worst, 2) + " dB");
            expect (rms (a, 1.2, 1.4) > 0.01, "still sounding");
        }
    }
};

// 1.12.0: the bass's optional loop (BassPlaySettings::loop + BassSample::loops); off = unchanged (Jung's sound)
class BassLoopTests : public juce::UnitTest
{
public:
    BassLoopTests() : UnitTest ("Bass: single / loop (1.12.0)", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        const auto withLoops = sp::bassSampleOf (f.zones, core::HeldChoice::vibratoElseLongPlain, true);
        const auto noLoops = sp::bassSampleOf (f.zones, core::HeldChoice::vibratoElseLongPlain, false);
        auto play = [&] (const sp::BassSample& smp, bool loop, int key, double hold, double seconds)
        {
            sp::BassPlaySettings ps;
            ps.loop = loop;
            sp::BassInstrument ins;
            ins.prepare ((float) rate);
            ins.setSettings (ps);
            ins.setSample (&smp);
            std::vector<float> out ((size_t) (seconds * rate), 0.0f);
            const sp::Timeline tl { 0, 0.0, 120.0, rate };
            ins.noteOn ((float) key, 1.0f, (int) (hold * rate), false, tl, true);
            ins.render (out.data(), (int) out.size(), tl);
            return out;
        };
        auto same = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i] != b[i])
                    return false;
            return true;
        };

        beginTest ("Off by default; off, or a sample without loops: exactly as before");
        {
            expect (! sp::BassPlaySettings().loop);
            expect (noLoops->sample.loops.empty());
            expectEquals ((int) withLoops->sample.loops.size(), f.zones->zones());
            for (const int key : { 28, 33, 40, 48 })
            {
                const auto before = play (noLoops->sample, false, key, 4.0, 4.5);
                expect (same (play (withLoops->sample, false, key, 4.0, 4.5), before), "loops given, loop off: key " + juce::String (key));
                expect (same (play (noLoops->sample, true, key, 4.0, 4.5), before), "loop on, no loops: key " + juce::String (key));
            }
        }

        beginTest ("Loop: a held E1 keeps sounding, smoothly, in tune, at a steady level; single ends with the take");
        {
            const auto single = play (withLoops->sample, false, 28, 4.0, 4.5);
            const auto m = play (withLoops->sample, true, 28, 4.0, 4.5);
            expect (soundingFrames (single) < (int) (3.0 * rate), "single: the take's length");
            const int sounding = soundingFrames (m);
            expect (sounding > (int) (4.0 * rate) && sounding < (int) (4.15 * rate), "loop: until the release");
            double ss = 0.0, s0 = 0.0;
            for (int i = (int) (3.0 * rate); i < (int) (3.9 * rate); ++i)
                ss += (double) m[(size_t) i] * m[(size_t) i];
            for (int i = (int) (0.5 * rate); i < (int) (0.8 * rate); ++i)
                s0 += (double) m[(size_t) i] * m[(size_t) i];
            const double drop = 10.0 * std::log10 (ss / (0.9 * rate)) - 10.0 * std::log10 (s0 / (0.3 * rate));
            logMessage ("bass loop: 3.0-3.9 s vs 0.5-0.8 s " + juce::String (drop, 2) + " dB");
            expect (std::abs (drop) < 3.0, "the level holds");
            expect (maxStep (m, (int) (1.0 * rate), (int) (3.95 * rate)) < 1.5f * maxStep (m, (int) (0.05 * rate), (int) (1.0 * rate)), "no jumps at the seams");
            expectWithinAbsoluteError (core::pitch::medianNote (m.data(), (int) (2.0 * rate), (int) (3.5 * rate), rate, 25.0, 200.0), 28.0, 0.1, "in tune");
            expect (same (std::vector<float> (m.begin(), m.begin() + (int) (0.1 * rate)),
                          std::vector<float> (single.begin(), single.begin() + (int) (0.1 * rate))), "the attack as single");
        }
    }
};

// 1.13.0: the pitch wheel (NoteEvent::bend) on the general instrument
class WheelTests : public juce::UnitTest
{
public:
    WheelTests() : UnitTest ("The pitch wheel (1.13.0)", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        auto pitchOf = [&] (const std::vector<float>& m, double from, double to)
        { return core::pitch::medianNote (m.data(), (int) (from * rate), (int) (to * rate), rate, 25.0, 200.0); };
        auto play = [&] (int mode, bool loop, juce::MidiBuffer midi, double seconds, int voices = 1)
        {
            sp::GeneralInstrument p;
            p.prepare (rate);
            p.setZones (f.prepared);
            p.kind = longK;
            p.octave = 0;
            p.pitchMode = mode;
            p.loop = loop;
            p.voices = voices;
            return mono (run (p, seconds, midi, rate));
        };
        auto wheel = [&] (juce::MidiBuffer m, double at, int value) { m.addEvent (juce::MidiMessage::pitchWheel (1, value), (int) (at * rate)); return m; };

        beginTest ("MIDI: 0 = -1, 8192 = centre, 16383 = +1");
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::pitchWheel (1, 0), 0);
            m.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 1);
            m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 2);
            struct Catch
            {
                std::vector<sp::NoteEvent> got;
                void render (float* const*, int, int, const sp::NoteEvent* e, int n) { got.insert (got.end(), e, e + n); }
            } c;
            juce::AudioBuffer<float> b (2, 16);
            sp::render (c, b, 0, 16, m);
            expectEquals ((int) c.got.size(), 3);
            if (c.got.size() == 3)
            {
                expect (c.got[0].type == sp::NoteEvent::bend && c.got[0].velocity == -1.0f);
                expectEquals (c.got[1].velocity, 0.0f);
                expectEquals (c.got[2].velocity, 1.0f);
            }
        }

        beginTest ("Centred (or moved and back before the key): exactly as without the wheel");
        {
            const auto plain = play (sp::GeneralInstrument::speed, false, keys ({ { 28, 0.1, 1.0 } }, rate), 1.5);
            const auto centred = play (sp::GeneralInstrument::speed, false, wheel (keys ({ { 28, 0.1, 1.0 } }, rate), 0.0, 8192), 1.5);
            expect (plain == centred);
            const auto keep = play (sp::GeneralInstrument::keepLength, true, keys ({ { 33, 0.1, 1.0 } }, rate), 1.5);
            expect (keep == play (sp::GeneralInstrument::keepLength, true, wheel (keys ({ { 33, 0.1, 1.0 } }, rate), 0.05, 8192), 1.5));
        }

        beginTest ("Up a whole tone and back, on a sounding note and on a new one (speed, keep length, loop, chords)");
        for (const int mode : { (int) sp::GeneralInstrument::speed, (int) sp::GeneralInstrument::keepLength })
            for (const bool loop : { false, true })
            {
                const auto what = juce::String (mode == 0 ? "speed" : "keep length") + (loop ? " loop" : " single");
                auto midi = wheel (wheel (keys ({ { 33, 0.0, 2.5 } }, rate), 0.4, 16383), 0.75, 8192);
                const auto m = play (mode, loop, midi, 2.0);
                expectWithinAbsoluteError (pitchOf (m, 0.05, 0.39), 33.0, 0.1, what + ": before");
                expectWithinAbsoluteError (pitchOf (m, 0.42, 0.74), 35.0, 0.1, what + ": bent");
                if (loop || mode == 1)   // (speed single: the take has run out by then)
                    expectWithinAbsoluteError (pitchOf (m, 0.8, 1.15), 33.0, 0.1, what + ": back");
                expect (maxStep (m, (int) (0.38 * rate), (int) (0.5 * rate)) < 1.5f * maxStep (m, (int) (0.15 * rate), (int) (0.38 * rate)), what + ": no step");
                const auto late = play (mode, loop, wheel (keys ({ { 33, 0.3, 2.5 } }, rate), 0.0, 0), 1.2);
                expectWithinAbsoluteError (pitchOf (late, 0.4, 0.7), 31.0, 0.1, what + ": a key pressed with the wheel down");
            }
    }
};

PickTests pickTests;
WheelTests wheelTests;
BassLoopTests bassLoopTests;
GeneralTests generalTests;
ModeTests modeTests;
VoiceTests voiceTests;
DynamicTests dynamicTests;
EnvelopeTests envelopeTests;
RegionTests regionTests;
AliasTests aliasTests;
BassTests bassTests;
DrumTests drumTests;
} // namespace

int main (int argc, char** argv)
{
    std::cout << "SamplePlay " << sampleplay::version << std::endl;
    juce::ignoreUnused (argc, argv);
    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runAllTests();
    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}

// 1.18.0: aftertouch's played vibrato with any kind (pressureVibrato), and Dynamic with no long / vibrato take
class PressureVibratoTests : public juce::UnitTest
{
public:
    PressureVibratoTests() : UnitTest ("Aftertouch in every kind (pressureVibrato)", "SamplePlay") {}
    void runTest() override
    {
        Fixture f;
        const double rate = f.zones->rate;
        auto instrument = [&] (int kind, bool on)
        {
            auto p = std::make_unique<sp::GeneralInstrument>();
            p->prepare (rate);
            p->setZones (f.prepared);
            p->kind = kind;
            p->octave = 0;
            p->voices = 10;
            p->loop = true;
            p->pressureVibrato = on;
            return p;
        };
        auto maxDiff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
        {
            float d = 0.0f;
            for (int c = 0; c < a.getNumChannels(); ++c)
                for (int i = from; i < std::min (to, a.getNumSamples()); ++i)
                    d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
            return d;
        };
        const int key = 36;
        const auto held = keys ({ { key, 0.0, -1.0 } }, rate);
        auto pressed = held;
        pressed.addEvent (juce::MidiMessage::aftertouchChange (1, key, 102), (int) (0.3 * rate));   // 80 % from 0.3 s

        beginTest ("No pressure: exactly as before, in every kind");
        for (int kind : { longK, shortK, vibratoK })
        {
            auto off = instrument (kind, false), on = instrument (kind, true);
            const auto a = run (*off, 1.2, held, rate), b = run (*on, 1.2, held, rate);
            expectEquals (maxDiff (a, b, 0, a.getNumSamples()), 0.0f);
        }

        beginTest ("With pressure: the played vibrato in a plain kind (off: pressure does nothing there, as before)");
        {
            auto off = instrument (longK, false), on = instrument (longK, true);
            const auto plain = run (*off, 1.6, held, rate);
            const auto offPressed = run (*instrument (longK, false), 1.6, pressed, rate);
            const auto onPressed = run (*on, 1.6, pressed, rate);
            expectEquals (maxDiff (plain, offPressed, 0, plain.getNumSamples()), 0.0f, "off: as before");
            expectEquals (maxDiff (plain, onPressed, 0, (int) (0.3 * rate)), 0.0f, "on: the same until the pressure");
            expect (maxDiff (plain, onPressed, (int) (0.8 * rate), plain.getNumSamples()) > 0.01f, "then the vibrato moves it");
        }

        beginTest ("Dynamic with neither a long nor a vibrato take: the nearest take of any kind, not silence");
        {
            auto d = instrument (sp::GeneralInstrument::dynamicKind, true);
            d->dynamicLong = 98;      // (kinds this zone set doesn't have)
            d->dynamicVibrato = 99;
            const auto a = run (*d, 1.0, held, rate);
            expect (a.getMagnitude (0, a.getNumSamples()) > 0.05f, "it sounds");
        }
    }
};
PressureVibratoTests pressureVibratoTests;
