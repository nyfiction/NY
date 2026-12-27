// The bass voice (0.29.0): keys, engine, sequencer and plugin (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/BassVoice.h"
#include "../../Source/Engine/PitchDetect.h"
#include "../../Source/KitStore.h"
#include "../../Source/Presets.h"
#include "../../Source/Seq/BassKeys.h"
#include "../../Source/Seq/GrooveModel.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

#include <set>
#include <tuple>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

using Log = std::vector<jung::JungEngine::TriggerRecord>;

// A message at a time (s), for the tests that send MIDI on several channels (an MPE keyboard).
struct Ev
{
    enum Kind { on, off, pressure } kind;
    double time;
    int channel, value1, value2 = 0;   // on: note, velocity; off: note; pressure: value
};
Ev noteOnAt (double t, int ch, int note, int velocity = 100) { return { Ev::on, t, ch, note, velocity }; }
Ev noteOffAt (double t, int ch, int note) { return { Ev::off, t, ch, note }; }
Ev pressureAt (double t, int ch, int value) { return { Ev::pressure, t, ch, value }; }

// Plays `evs` in fixed 512-sample blocks for `seconds` (Stereo); `perBlock` after each block.
template <typename Fn>
void playEvents (TestJung& p, Transport& head, const std::vector<Ev>& evs, double seconds, Fn&& perBlock)
{
    p.prepare (sr, 512);
    Audio block (2, 512);
    const int total = (int) (seconds * sr);
    for (int pos = 0; pos < total; pos += 512)
    {
        Midi midi;
        for (const auto& e : evs)
            if (const int at = (int) (e.time * sr); at >= pos && at < pos + 512)
            {
                if (e.kind == Ev::on) midi.noteOn7 (e.channel, e.value1, e.value2, at - pos);
                else if (e.kind == Ev::off) midi.noteOff (e.channel, e.value1, at - pos);
                else midi.channelPressure (e.channel, e.value1, at - pos);
            }
        block.clear();
        p.process (block, midi);
        if (head.playing)
            head.sample += 512;
        perBlock();
    }
}

struct BassSuite final : Suite
{
    BassSuite() : Suite ("Bass", "0.29.0") {}

    static double pitchOf (const Audio& b, int ch, double from, double to)
    {
        return jung::pitch::medianNote (b.channel (ch), (int) (from * sr), std::min (b.frames(), (int) (to * sr)), sr);
    }

    // Plays notes on a bass voice: (time s, note, length s, glide).
    struct Note { double time; float note; double length; bool glide; };
    static Audio playVoice (const jung::BassSettings& s, const std::vector<Note>& notes, double seconds, int blockSize,
                            const jung::SampleData* sample = nullptr)
    {
        jung::BassVoice v;
        v.prepare ((float) sr);
        v.setSettings (s);
        v.setSample (sample);
        const int total = (int) (seconds * sr);
        Audio out (2, total);
        std::mt19937 rng (77);
        size_t next = 0;
        for (int pos = 0; pos < total;)
        {
            int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 700u));
            while (next < notes.size() && (int) (notes[next].time * sr) <= pos)
            {
                jung::Timeline tl;
                tl.sample = pos;
                tl.sampleRate = sr;
                v.noteOn (notes[next].note, 1.0f, (int) (notes[next].length * sr), notes[next].glide, tl);
                ++next;
            }
            if (next < notes.size())
                n = std::min (n, std::max (1, (int) (notes[next].time * sr) - pos));
            jung::Timeline tl;
            tl.sample = pos;
            tl.sampleRate = sr;
            v.render (out.channel (0) + pos, out.channel (1) + pos, n, tl);
            pos += n;
        }
        return out;
    }

    static jung::BassTonality keysTonality (std::initializer_list<int> notes)
    {
        jung::BassKeys k;
        jung::BlockTime stopped;   // no clock: the change is immediate
        for (int n : notes)
            k.noteOn (n, 0.0, stopped);
        return k.current();
    }

    static std::string str (double x, int places) { return jung::text::fixed (x, places); }

    void run() override
    {
        section ("Notes: a degree follows the root and the scale; the pattern's register sets the octave");
        {
            jung::BassStep b;
            same (jung::bassNoteFor (b, 4, jung::Scale::minor, 28), 28, "E in register 28 = E1");
            same (jung::bassNoteFor (b, 0, jung::Scale::minor, 28), 36, "C: the lowest C at or above 28");
            same (jung::bassNoteFor (b, 3, jung::Scale::minor, 28), 39);
            b.degree = 2;
            same (jung::bassNoteFor (b, 4, jung::Scale::minor, 28), 31, "minor third");
            same (jung::bassNoteFor (b, 4, jung::Scale::major, 28), 32, "major third");
            b.octave = -1;
            same (jung::bassNoteFor (b, 4, jung::Scale::major, 28), 32, "0.41.0: below the floor (E1) -> an octave up");
            same (jung::bassNoteFor (b, 0, jung::Scale::major, 28), 28, "from C2 the third below (E1) is above the floor: stays below the root");
            b = {};
            b.degree = 4;   // the fifth below
            b.octave = -1;
            same (jung::bassNoteFor (b, 11, jung::Scale::minor, 26), 30, "drop-D: B1's fifth below (F#1) stays below it");
            same (jung::bassNoteFor (b, 2, jung::Scale::minor, 26), 33, "drop-D: D1's fifth below (A0) is played an octave up (A1)");
            b = {};
            b.degree = 0;
            b.accidental = -1;
            same (jung::bassNoteFor (b, 9, jung::Scale::minor, 28), 32, "a chromatic approach note");
        }

        section ("Bass keys: the lowest key is the root, the others choose the scale");
        {
            auto checkKeys = [&] (std::initializer_list<int> keys, int root, jung::Scale scale, const std::string& what)
            {
                const auto t = keysTonality (keys);
                check (t.active && ! t.usePatternScale, what);
                same (t.root, root, what);
                same ((int) t.scale, (int) scale, what);
            };
            checkKeys ({ 36, 40, 43 }, 0, jung::Scale::major, "C E G = C major");
            checkKeys ({ 36, 39, 43 }, 0, jung::Scale::minor, "C Eb G = C natural minor");
            checkKeys ({ 36, 39, 43, 37 }, 0, jung::Scale::phrygian, "+ Db = Phrygian");
            checkKeys ({ 36, 39, 43, 45 }, 0, jung::Scale::dorian, "+ A = Dorian");
            checkKeys ({ 36, 40, 43, 46 }, 0, jung::Scale::mixolydian, "C E G Bb = Mixolydian");
            checkKeys ({ 36, 40, 43, 42 }, 0, jung::Scale::lydian, "C E G F# = Lydian");
            checkKeys ({ 36, 39, 43, 47 }, 0, jung::Scale::harmonicMinor, "C Eb G B = harmonic minor");
            checkKeys ({ 36, 39, 42 }, 0, jung::Scale::locrian, "C Eb Gb = Locrian");
            checkKeys ({ 40, 48, 55 }, 4, jung::Scale::minor, "E1 C2 G2: E is the root (E minor, its 6th and 3rd)");
            checkKeys ({ 45, 48, 52 }, 9, jung::Scale::minor, "A1 C2 E2 = A minor (two octaves of keys)");
            const auto single = keysTonality ({ 40 });
            check (single.active && single.usePatternScale && single.root == 4, "one key: the root, the pattern's scale");
            const auto fifth = keysTonality ({ 36, 43 });
            check (fifth.active && fifth.usePatternScale, "root and fifth: the pattern's scale");
            check (jung::BassKeys::isBassKey (36) && jung::BassKeys::isBassKey (59) && ! jung::BassKeys::isBassKey (35)
                   && ! jung::BassKeys::isBassKey (60), "C1..B2");
        }

        section ("Latch (the default) and Hold; a change waits for the next beat");
        {
            jung::BassKeys k;
            jung::BlockTime t;
            t.running = true;
            t.beatLengthPpq = 1.0;
            t.barLengthPpq = 4.0;
            check (! k.current().active, "Latch: silent until the first key");
            k.noteOn (45, 0.5, t);
            check (! k.update (0.99) && ! k.current().active, "not before the next beat");
            k.update (1.0);
            check (k.current().active && k.current().root == 9, "A from beat 2");
            k.noteOff (45, 1.2, t);
            k.update (2.0);
            check (k.current().active, "Latch: the key's release changes nothing");
            k.noteOn (48, 2.2, t);   // none held: a new set
            k.noteOn (52, 2.3, t);   // joins it
            k.update (3.0);
            check (k.current().root == 0 && ! k.current().usePatternScale && k.current().scale == jung::Scale::major, "C E");
            k.noteOff (48, 3.1, t);
            k.noteOff (52, 3.2, t);
            k.setHoldMode (true);
            k.noteOn (50, 3.5, t);
            k.update (4.0);
            check (k.current().active && k.current().root == 2, "Hold: D while held");
            k.noteOff (50, 4.5, t);
            check (k.update (5.0) && ! k.current().active, "Hold: silent from the next beat after the release");
        }

        section ("Latch stop (0.31.0): the latched lowest key again, with the drums held, turns the bass off");
        {
            jung::BassKeys k;
            jung::BlockTime t;
            t.running = true;
            t.beatLengthPpq = 1.0;
            t.barLengthPpq = 4.0;
            k.noteOn (40, 0.5, t);   // E, no pattern key: an ordinary set
            k.update (1.0);
            k.noteOff (40, 1.2, t);
            k.update (2.0);
            check (k.current().active && ! k.isSilenced(), "E latched");
            k.noteOn (40, 2.2, t, true);   // again, alone, drums held: the stop press
            k.update (3.0);
            check (k.current().active && k.current().root == 4, "holding it still plays the bass, in E");
            k.noteOff (40, 3.4, t);
            check (! k.update (3.99) && k.current().active, "not before the next beat");
            check (k.update (4.0) && ! k.current().active && k.isSilenced(), "off from the next beat after the release");
            k.noteOn (40, 4.5, t, true);   // the same key again: back
            k.update (5.0);
            check (k.current().active && k.current().root == 4 && ! k.isSilenced(), "the next bass key brings it back");
            k.noteOff (40, 5.2, t);

            k.noteOn (52, 5.5, t, true);   // not the latched lowest key: a new set
            k.update (6.0);
            check (k.current().active && k.current().root == 4, "another key is an ordinary change");
            k.noteOff (52, 6.1, t);
            k.noteOn (48, 6.2, t, true);   // C E G with the drums held: a chord, not a stop
            k.noteOn (52, 6.2, t, true);
            k.noteOn (55, 6.2, t, true);
            k.noteOff (48, 6.5, t);
            k.noteOff (52, 6.5, t);
            k.noteOff (55, 6.5, t);
            k.update (7.0);
            check (k.current().active && k.current().root == 0 && k.current().scale == jung::Scale::major, "C major latched");
            k.noteOn (52, 7.2, t, true);   // E (in the chord, not its lowest): a new set
            k.update (8.0);
            check (k.current().active && k.current().root == 4, "a chord's other key starts a new set");
            k.noteOff (52, 8.1, t);
            k.noteOn (48, 8.2, t, false);  // C E G again, no drums
            k.noteOn (52, 8.2, t, false);
            k.noteOn (55, 8.2, t, false);
            k.noteOff (48, 8.4, t);
            k.noteOff (52, 8.4, t);
            k.noteOff (55, 8.4, t);
            k.noteOn (48, 8.6, t, true);   // the chord's lowest key, alone, drums held: stop
            k.update (9.0);
            check (k.current().active && k.current().scale == jung::Scale::major, "held: still C major");
            k.noteOff (48, 9.3, t);
            check (k.update (10.0) && ! k.current().active && k.isSilenced(), "a chord's lowest key stops it");

            k.noteOn (48, 10.2, t, true);  // C with the drums: back (a new set, C alone)
            k.noteOn (52, 10.3, t, true);  // E joins while C is held: an ordinary chord
            k.noteOff (48, 10.5, t);
            k.noteOff (52, 10.5, t);
            k.update (11.0);
            check (k.current().active && ! k.isSilenced() && k.current().scale == jung::Scale::major, "C E");
            k.noteOn (48, 11.2, t, true);  // stop press ...
            k.noteOn (55, 11.3, t, true);  // ... but G joins: an ordinary set change, no stop
            k.noteOff (48, 11.5, t);
            k.noteOff (55, 11.5, t);
            k.update (12.0);
            check (k.current().active && ! k.isSilenced(), "a key joining the stop press cancels the stop");

            // 0.40.0: releasing some keys of a held set: the keys still held are the set from the next beat.
            jung::BassKeys c;
            c.noteOn (48, 0.2, t);
            c.noteOn (52, 0.3, t);
            c.update (1.0);
            check (c.current().root == 0 && c.current().scale == jung::Scale::major, "C E: C major");
            c.noteOff (48, 1.2, t);
            check (! c.update (1.9) && c.current().root == 0, "not before the next beat");
            c.update (2.0);
            check (c.current().root == 4 && c.current().usePatternScale, "C released, E held: E alone from the beat");
            c.noteOff (52, 2.5, t);
            c.update (3.0);
            check (c.current().active && c.current().root == 4, "and E stays latched after its release");
            c.noteOn (48, 3.2, t);   // a chord let go within one beat stays whole
            c.noteOn (52, 3.2, t);
            c.noteOn (55, 3.2, t);
            c.update (4.0);
            c.noteOff (52, 4.1, t);
            c.noteOff (48, 4.2, t);
            c.noteOff (55, 4.3, t);
            c.update (5.0);
            check (c.current().root == 0 && c.current().scale == jung::Scale::major && ! c.current().usePatternScale,
                   "C E G let go within a beat: C major stays");
            c.noteOn (48, 5.2, t);   // C E held, C released, then A pressed: the keys held now (E A) are the set
            c.noteOn (52, 5.2, t);
            c.update (6.0);
            c.noteOff (48, 6.1, t);
            c.noteOn (57, 6.3, t);
            c.update (7.0);
            check (c.current().root == 4, "E + A after C's release: root E (C is no longer in the set)");

            jung::BassKeys h;
            h.setHoldMode (true);
            h.noteOn (40, 0.5, t, true);
            h.update (1.0);
            h.noteOff (40, 1.2, t);
            h.update (2.0);
            h.noteOn (40, 2.2, t, true);
            h.update (3.0);
            check (h.current().active && ! h.isSilenced(), "Hold: no stop key, the key plays while held");
        }

        section ("The bass voice: in tune (synth waves and sample), glides, releases, the same at any block size");
        {
            jung::BassSettings s;
            s.levelDb = -6.0f;
            s.sustain = 1.0f;
            s.releaseMs = 40.0f;
            s.glideMs = 30.0f;
            for (auto wave : { jung::BassWave::sine, jung::BassWave::triangle, jung::BassWave::saw, jung::BassWave::square })
            {
                s.wave = wave;
                const auto out = playVoice (s, { { 0.0, 45.0f, 1.0, false } }, 1.4, 512);
                near (pitchOf (out, 0, 0.1, 0.9), 45.0, 0.05, "A2, wave " + std::to_string ((int) wave));
                check (rmsOf (out, 0, 0.2, 0.8) > 0.05, "audible");
                check (rmsOf (out, 0, 1.25, 1.4) < 1.0e-4, "released after its length");
            }
            s.wave = jung::BassWave::sine;
            const auto glide = playVoice (s, { { 0.0, 45.0f, 2.0, false }, { 0.5, 57.0f, 1.0, true } }, 1.6, 512);
            near (pitchOf (glide, 0, 0.1, 0.45), 45.0, 0.05);
            near (pitchOf (glide, 0, 0.8, 1.4), 57.0, 0.05, "slid an octave up");
            s.detuneCents = 15.0f;
            s.subLevel = 0.5f;
            s.cutoffHz = 600.0f;
            s.resonance = 0.3f;
            s.filterEnvOct = 2.0f;
            s.lfoSyncBeats = 0.0f;
            s.lfoToCutoff = 1.0f;
            s.drive = 0.4f;
            const std::vector<Note> riff { { 0.0, 33.0f, 0.3, false }, { 0.37, 40.0f, 0.2, false }, { 0.61, 45.0f, 0.4, true }, { 0.9, 28.0f, 0.5, false } };
            const auto a = playVoice (s, riff, 1.6, 512), b = playVoice (s, riff, 1.6, 0), c = playVoice (s, riff, 1.6, 1);
            bool identical = true;
            for (int n = 0; n < a.frames(); ++n)
                identical = identical && a.at (0, n) == b.at (0, n) && a.at (0, n) == c.at (0, n);
            check (identical, "identical at block sizes 512, random, 1");
            check (allFinite (a) && peak (a, 0, 2) < 1.0f);

            // A sample: a C2 sine (65.41 Hz) as two zones with root 36.
            jung::SampleData data;
            data.numChannels = 1;
            data.sampleRate = 44100.0;
            data.numFrames = 88200;
            data.channels[0].resize ((size_t) data.numFrames);
            for (int n = 0; n < data.numFrames; ++n)
                data.channels[0][(size_t) n] = 0.5f * std::sin (2.0f * (float) M_PI * 65.406f * (float) (n % 44100) / 44100.0f);
            data.markers = { 0, 44100 };
            data.roots = { 36, 36 };
            jung::BassSettings sampled;
            sampled.mode = jung::VoiceMode::sample;
            sampled.sustain = 1.0f;
            const auto played = playVoice (sampled, { { 0.0, 43.0f, 0.6, false }, { 0.7, 36.0f, 0.5, false } }, 1.3, 512, &data);
            near (pitchOf (played, 0, 0.1, 0.55), 43.0, 0.05, "G2 from a C2 sample");
            near (pitchOf (played, 0, 0.8, 1.15), 36.0, 0.05, "C2");
            same (data.playingHits.load(), 0, "the sample is released");
        }

        section ("Bass lanes in a Groove: notes, holds, degrees, octaves, slides, the kick/snare lock, errors");
        {
            const std::string json = R"({ "id": "b", "name": "B", "bpm": 120, "patterns": [
                { "name": "P", "bars": 1, "bassScale": "dorian", "bassLow": 31, "lanes": {
                    "1":  "X.........x.....",
                    "2":  "....X.......X...",
                    "B":  "X---x.S-..x---.g",
                    "B+": "..o.............",
                    "Bn": "1...3.5...7....2",
                    "Bo": "....+.-.........",
                    "Ba": "...............b" } } ] })";
            std::string error;
            const auto g = jung::parseGroove (json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                const auto& p = g->patterns[0];
                check (p.bassScale == jung::Scale::dorian && p.bassLow == 31);
                same ((int) p.bass.size(), 6);
                const auto& n0 = p.bass[0];
                check (n0.length == 1.0 && n0.degree == 0 && n0.lockVoice == 0 && n0.velocity == 1.0f, "4 steps, on the kick");
                const auto& n1 = p.bass[1];
                check (std::abs (n1.pos - 0.5) < 1.0e-9 && n1.layer == 1 && n1.degree == 0, "the + note");
                const auto& n2 = p.bass[2];
                check (n2.degree == 2 && n2.octave == 1 && n2.lockVoice == 1 && std::abs (n2.lockVelocity - 1.0f) < 1.0e-6f, "on the snare");
                const auto& n3 = p.bass[3];
                check (n3.glide && n3.octave == -1 && n3.degree == 4 && n3.lockVoice < 0, "a slide");
                const auto& n4 = p.bass[4];
                check (n4.degree == 6 && n4.lockVoice == 0 && std::abs (n4.length - 1.0) < 1.0e-9, "7th on the 2nd kick, 4 steps");
                const auto& n5 = p.bass[5];
                check (n5.accidental == -1 && n5.degree == 1 && n5.velocity < 0.4f);
            }
            for (const std::string bad : { R"("B": "X..Z............")", R"("B": "X...")", R"("Bq": "................")",
                                           R"("B": "X...............", "Bn": "9...............")" })
            {
                const auto broken = std::string (R"({ "id": "b", "name": "B", "patterns": [ { "name": "P", "lanes": { )") + bad + " } } ] }";
                check (jung::parseGroove (broken, error) == nullptr, bad);
            }
            const std::string badScale = R"({ "id": "b", "name": "B", "patterns": [ { "name": "P", "bassScale": "blues", "lanes": { } } ] })";
            check (jung::parseGroove (badScale, error) == nullptr && jung::text::contains (error, "bassScale"));
            // The model keeps the bass lanes, and edits them.
            auto m = jung::GrooveModel::fromJson (json, error);
            check (m.has_value(), error);
            if (m)
            {
                const auto again = jung::parseGroove (m->toJson(), error);
                check (again != nullptr && again->patterns[0].bass.size() == 6, "round trip");
                auto note = m->bassNoteAt (0, 0, 2);
                check (note.start == 0 && note.length == 4);
                note.start = 2;
                note.length = 6;
                note.degree = 3;
                m->setBassNote (0, 0, note);   // cuts the first note short, replaces the one at 4
                same (m->patterns[0].bass[0], std::string ("X-X-----..x---.g"));
                m->removeBassNote (0, 0, 5);
                same (m->patterns[0].bass[0], std::string ("X-........x---.g"));
            }
        }

        // (The old suite also checked the JUCE shell's bus count (9) and bus 9's name "Out 9" here: a shell check.)
        section ("Through the plugin: the bass keys (C1..B2) set the line's root; Latch waits for a key; Out 9 in Multi");
        {
            Transport head;
            head.bpm = 120.0;
            TestJung p;
            p.transport = &head;
            p.setLayout (true);
            check (p.engine.selectFactoryGroove ("twostep"));
            p.set (jung::id::varAmount, 0.0f);
            Log log;
            p.engine.testTriggerLog = &log;
            auto bassNotes = [&] { std::vector<int> n; for (const auto& r : log) if (r.voice == 8) n.push_back (r.note); return n; };

            render (p, { { 0.0, patternKeyVoice } }, 2.0);
            check (bassNotes().empty(), "Latch: silent before the first bass key");
            log.clear();
            head.sample = 0;
            const auto out = render (p, { { 0.0, patternKeyVoice }, { 0.0, 45 - jung::JungEngine::firstTestNote } }, 4.0);
            const auto notes = bassNotes();
            check (notes.size() >= 4, "notes: " + std::to_string (notes.size()));
            if (notes.size() >= 2)
            {
                same (notes[0], 33, "A1: the root in the register");
                same (notes[1], 28, "the 5th below: E1");
            }
            check (rmsOf (out, 16, 0.05, 1.9) > 0.01, "the bass on Out 9");
            p.engine.testTriggerLog = nullptr;

            p.setLayout (false);
            head.sample = 0;
            const auto stereo = render (p, { { 0.0, patternKeyVoice } }, 1.0);   // the latched A goes on
            check (rmsOf (stereo, 0, 0.05, 0.9) > 0.01, "Stereo: the bass on Main");
        }

        section ("Dynamics (0.34.0): compressor and kick duck; off = untouched; the same at any block size");
        {
            struct DNote { double time; float note; float velocity; double length; };
            struct DKick { double time; float velocity; };
            auto play = [] (const jung::BassSettings& st, const std::vector<DNote>& notes, const std::vector<DKick>& kicks,
                            double seconds, int blockSize)
            {
                jung::BassVoice v;
                v.prepare ((float) sr);
                v.setSettings (st);
                const int total = (int) (seconds * sr);
                Audio out (2, total);
                std::mt19937 rng (5);
                size_t nn = 0, nk = 0;
                for (int pos = 0; pos < total;)
                {
                    jung::Timeline tl;
                    tl.sample = pos;
                    tl.sampleRate = sr;
                    while (nn < notes.size() && (int) (notes[nn].time * sr) <= pos)
                    {
                        v.noteOn (notes[nn].note, notes[nn].velocity, (int) (notes[nn].length * sr), false, tl);
                        ++nn;
                    }
                    while (nk < kicks.size() && (int) (kicks[nk].time * sr) <= pos)
                    {
                        v.kickAt (pos, kicks[nk].velocity);
                        ++nk;
                    }
                    int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 700u));
                    if (nn < notes.size()) n = std::min (n, std::max (1, (int) (notes[nn].time * sr) - pos));
                    if (nk < kicks.size()) n = std::min (n, std::max (1, (int) (kicks[nk].time * sr) - pos));
                    v.render (out.channel (0) + pos, out.channel (1) + pos, n, tl);
                    pos += n;
                }
                return out;
            };
            auto db = [] (double x) { return 20.0 * std::log10 (std::max (1.0e-9, x)); };
            auto identical = [] (const Audio& a, const Audio& b)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < a.frames(); ++i)
                        if (a.at (c, i) != b.at (c, i))
                            return false;
                return true;
            };
            jung::BassSettings st;
            st.wave = jung::BassWave::sine;
            st.sustain = 1.0f;
            st.velSens = 1.0f;
            st.levelDb = -6.0f;

            // Off, and a duck amount with no kick: exactly the plain voice.
            const std::vector<DNote> line { { 0.0, 81.0f, 1.0f, 0.6 }, { 0.6, 45.0f, 0.5f, 0.6 } };
            const auto plain = play (st, line, {}, 1.3, 512);
            auto noKick = st;
            noKick.duckAmount = 0.5f;
            check (identical (plain, play (noKick, line, {}, 1.3, 512)), "a duck without kicks changes nothing");

            // The compressor brings a loud and a soft note closer (velocity 1 vs 0.5 = 12 dB apart).
            auto loudSoft = [&] (const jung::BassSettings& s)
            {
                const auto o = play (s, { { 0.0, 57.0f, 1.0f, 0.5 }, { 0.6, 57.0f, 0.5f, 0.5 } }, {}, 1.2, 512);
                return std::pair<double, double> { db (rmsOf (o, 0, 0.2, 0.45)), db (rmsOf (o, 0, 0.8, 1.05)) };
            };
            const auto [loud0, soft0] = loudSoft (st);
            auto comp = st;
            comp.compThresholdDb = -30.0f;
            const auto [loud1, soft1] = loudSoft (comp);
            near (loud0 - soft0, 12.0, 0.5, "uncompressed: 12 dB apart");
            check (loud1 - soft1 < 6.0, "compressed: closer: " + str (loud1 - soft1, 1) + " dB");
            check (loud1 > loud0 - 1.0 && loud1 < loud0 + 1.0, "make-up gain keeps the loud note's level: " + str (loud1 - loud0, 1) + " dB");

            // The duck: amount 0.5 = 10 dB at full kick velocity, half that at 0.5; back after ~150 ms.
            auto duckAt = [&] (float amount, float kickVelocity)
            {
                auto d = st;
                d.duckAmount = amount;
                const auto o = play (d, { { 0.0, 81.0f, 1.0f, 1.0 } }, { { 0.5, kickVelocity } }, 1.0, 512);
                const double before = db (rmsOf (o, 0, 0.40, 0.48));
                return std::tuple<double, double, double> { db (rmsOf (o, 0, 0.5035, 0.5075)) - before,
                                                            db (rmsOf (o, 0, 0.75, 0.8)) - before, before };
            };
            const auto [deep, back, lvl] = duckAt (0.5f, 1.0f);
            (void) lvl;
            near (deep, -10.0, 1.5, "ducked about 10 dB right after the kick");
            check (back > -0.5, "back after 250 ms: " + str (back, 2));
            near (std::get<0> (duckAt (0.5f, 0.5f)), -5.0, 1.0, "a softer kick ducks less");
            near (std::get<0> (duckAt (1.0f, 1.0f)), -20.0, 2.0, "full amount: about 20 dB");

            // Both on, notes and kicks at odd places: identical at block sizes 512, 1 and random.
            auto both = st;
            both.compThresholdDb = -24.0f;
            both.duckAmount = 0.6f;
            const std::vector<DNote> notes { { 0.0, 40.0f, 1.0f, 0.3 }, { 0.31, 47.0f, 0.7f, 0.2 }, { 0.55, 43.0f, 0.9f, 0.4 } };
            const std::vector<DKick> kicks { { 0.0, 1.0f }, { 0.2501, 0.6f }, { 0.55, 0.9f }, { 0.7, 1.0f } };
            const auto ref = play (both, notes, kicks, 1.0, 512);
            check (identical (ref, play (both, notes, kicks, 1.0, 1)), "block size 1");
            check (identical (ref, play (both, notes, kicks, 1.0, 0)), "random block sizes");
        }

        section ("Through the plugin (0.34.0): every kick (voice 1) ducks the bass; DUCK 0 doesn't");
        {
            auto runDuck = [&] (float duck, std::vector<int64_t>& kicks)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (true);
                p.engine.selectFactoryGroove ("twostep");
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::bass::mode, 0.0f);
                p.set (jung::id::bass::wave, 0.0f);
                p.set (jung::id::bass::duck, duck);
                Log log;
                p.engine.testTriggerLog = &log;
                auto out = render (p, { { 0.0, patternKeyVoice }, { 0.0, 45 - jung::JungEngine::firstTestNote } }, 3.0);
                p.engine.testTriggerLog = nullptr;
                for (const auto& r : log)
                    if (r.voice == 0) kicks.push_back (r.sample);
                return out;
            };
            std::vector<int64_t> kicksOff, kicksOn;
            const auto off = runDuck (0.0f, kicksOff), on = runDuck (1.0f, kicksOn);
            check (kicksOff == kicksOn && kicksOn.size() >= 3, "the same kicks");
            int ducked = 0;
            for (auto k : kicksOn)
            {
                const double t = (double) k / sr;
                if (t + 0.03 > 2.9 || rmsOf (off, 16, t + 0.004, t + 0.024) < 1.0e-3)
                    continue;   // no bass there
                const double drop = 20.0 * std::log10 (rmsOf (on, 16, t + 0.004, t + 0.024) / rmsOf (off, 16, t + 0.004, t + 0.024));
                check (drop < -8.0, "ducked after the kick at " + str (t, 3) + " s: " + str (drop, 1) + " dB");
                ++ducked;
            }
            check (ducked >= 2, "kicks under the bass: " + std::to_string (ducked));
            const auto& table = jung::params::table();
            check (table[(size_t) jung::params::indexOf (jung::id::bass::duck)].defaultNormalised() < 0.001f, "DUCK off by default (kits set it)");
            check (table[(size_t) jung::params::indexOf (jung::id::bass::compThreshold)].defaultNormalised() > 0.999f, "COMP off by default");
        }

        section ("Through the plugin (0.35.0): poly pressure on the bass keys varies the bass line; the drums are untouched");
        {
            const int a1 = 45 - jung::JungEngine::firstTestNote;
            struct Take { std::vector<int64_t> drums; std::vector<std::pair<int64_t, int>> bass; int level = 0; };
            auto take = [&] (const std::string& groove, std::vector<Hit> extra, int blockSize, bool sourceOff = false)
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = true;
                TestJung p;
                p.transport = &head;
                p.setLayout (true);
                p.engine.selectFactoryGroove (groove);
                p.set (jung::id::pressIntensity, 0.0f);   // Triplets alone (1.10.0)
                p.set (jung::id::varAmount, 0.0f);
                if (sourceOff)
                    p.set (jung::id::patPressure, 0.0f);
                Log log;
                p.engine.testTriggerLog = &log;
                std::vector<Hit> hits { { 0.0, patternKeyVoice }, { 0.0, a1 } };
                hits.insert (hits.end(), extra.begin(), extra.end());
                render (p, hits, 8.0, blockSize);
                p.engine.testTriggerLog = nullptr;
                Take r;
                for (const auto& h : log)
                    if (h.voice == 8) r.bass.push_back ({ h.sample, h.note });
                    else r.drums.push_back (h.sample);
                r.level = p.engine.bassPressureLevel.load();
                return r;
            };
            auto poly = [&] (double t, int value) { return Hit { t, a1, 1.0f, value, true }; };
            for (const std::string groove : { "twostep", "pushy", "riddim", "dubstep" })
            {
                const auto ref = take (groove, {}, 512);
                const auto human = take (groove, { poly (0.0, 76) }, 512);    // 60 %: level 1 (LEVEL 1 at 40 %)
                const auto roll = take (groove, { poly (0.0, 120) }, 512);    // 94 %: level 2 (LEVEL 2 at 80 %)
                check (! ref.bass.empty(), groove + ": a bass line");
                // The first 2 bars at each level as "16th:note" (120 bpm: 6000 samples a 16th), for reading.
                auto show = [&] (const Take& tk)
                {
                    std::string line;
                    for (const auto& [smp, n] : tk.bass)
                        if (smp < (int64_t) (4.0 * sr))
                            line += std::to_string (smp / 6000) + (smp % 6000 != 0 ? "~" : "") + ":" + std::to_string (n) + " ";
                    return line;
                };
                note ("  " + groove + " L0: " + show (ref));
                note ("  " + groove + " L1: " + show (human));
                note ("  " + groove + " L2: " + show (roll));
                same (human.level, 1, groove);
                same (roll.level, 2, groove);
                check (human.drums == ref.drums && roll.drums == ref.drums, groove + ": the drums are untouched");
                auto contains = [] (const Take& big, const Take& small)
                {
                    for (const auto& n : small.bass)
                        if (std::find (big.bass.begin(), big.bass.end(), n) == big.bass.end())
                            return false;
                    return true;
                };
                check (contains (human, ref), groove + ": level 1 keeps every written note (place and pitch)");
                check (groove == "dubstep" || groove == "pushy" ? human.bass.size() >= ref.bass.size()   // Wobble: 3 notes in 2 bars;
                                                                : human.bass.size() > ref.bass.size(),   // Pushy: unbroken 16ths, no gap
                       groove + ": level 1 adds notes: " + std::to_string (ref.bass.size()) + " -> " + std::to_string (human.bass.size()));
                check (roll.bass.size() > human.bass.size(), groove + ": level 2 adds more: " + std::to_string (roll.bass.size()));
                // Deterministic: the same at any block size.
                const auto human1 = take (groove, { poly (0.0, 76) }, 1);
                const auto roll0 = take (groove, { poly (0.0, 120) }, 0);
                check (human1.bass == human.bass && roll0.bass == roll.bass, groove + ": the same at block sizes 1 / random");
            }
            // Only poly pressure on the bass keys: channel pressure stays the drums' (the bass line as written), the
            // pressure SOURCE Off turns it off, and releasing the key ends it on the next beat.
            const auto ref = take ("twostep", {}, 512);
            const auto channel = take ("twostep", { Hit { 0.0, 0, 1.0f, 120, false } }, 512);
            check (channel.bass.size() == ref.bass.size() && channel.level == 0,
                   "channel pressure: no bass variation (its polyrhythm only moves the notes locked to kicks / snares)");
            const auto off = take ("twostep", { poly (0.0, 120) }, 512, true);
            check (off.bass == ref.bass, "SOURCE Off: no bass variation");
            const auto released = take ("twostep", { poly (0.0, 120), { 2.0, a1, 0.0f } }, 512);
            same (released.level, 0, "the bass key's release ends the variation");
        }

        // (The old suite's last check here, that the JUCE shell tells the host it supports MPE, is a shell check.)
        section ("Through the plugin (0.36.0): MPE keyboards (one channel per key, channel pressure): per-key pressure");
        {
            // As an MPE keyboard sends it: each key on its own channel, its pressure as channel pressure there.
            auto runMpe = [&] (const std::vector<Ev>& evs, float& drums, float& bassP, int& drumLevel, int& bassLevel)
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = true;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("twostep");
                playEvents (p, head, evs, 3.0, [] {});
                drums = p.engine.patternPressure.load();
                bassP = p.engine.bassPressure.load();
                drumLevel = p.engine.densityLevel.load();
                bassLevel = p.engine.bassPressureLevel.load();
            };
            const int c4 = 72, e1 = 40;
            float d = 0, b = 0;
            int dl = 0, bl = 0;
            // Pattern key on channel 2, bass key on channel 3; press only the bass key hard.
            runMpe ({ noteOnAt (0.0, 2, c4), noteOnAt (0.0, 3, e1), pressureAt (0.5, 3, 120), pressureAt (0.5, 2, 5) }, d, b, dl, bl);
            check (b > 0.8f && bl == 2, "bass key pressed hard: the bass meter and level 2: " + str (b, 2));
            check (d < 0.1f && dl == 0, "the drums don't follow the bass key's pressure: " + str (d, 2));
            // Now only the pattern key hard.
            runMpe ({ noteOnAt (0.0, 2, c4), noteOnAt (0.0, 3, e1), pressureAt (0.5, 2, 120), pressureAt (0.5, 3, 5) }, d, b, dl, bl);
            check (d > 0.8f && dl == 2, "pattern key pressed hard: the drums' polyrhythm level 2");
            check (b < 0.1f && bl == 0, "the bass doesn't follow the pattern key's pressure");
            // A plain keyboard: both keys on one channel: channel pressure is shared, as before (the drums', SOURCE
            // Channel + Poly), and reaches no bass variation.
            runMpe ({ noteOnAt (0.0, 1, c4), noteOnAt (0.0, 1, e1), pressureAt (0.5, 1, 120) }, d, b, dl, bl);
            check (d > 0.8f && dl == 2 && bl == 0, "one channel, two keys: channel pressure drives the drums only");
            // 0.37.1: one channel (Logic's MIDI Out Channel = 1), the bass key pressed first, the pattern key after;
            // the PATTERN key is released: the pressure of the key still held (the bass key) is the bass's.
            runMpe ({ noteOnAt (0.0, 1, e1), noteOnAt (0.1, 1, c4), noteOffAt (0.4, 1, c4), pressureAt (0.6, 1, 120) }, d, b, dl, bl);
            check (b > 0.8f && bl == 2 && d < 0.1f, "after releasing the later key, the pressure belongs to the key still held");
            // ... and the bass key released instead: the pressure is the pattern key's.
            runMpe ({ noteOnAt (0.0, 1, c4), noteOnAt (0.1, 1, e1), noteOffAt (0.4, 1, e1), pressureAt (0.6, 1, 120) }, d, b, dl, bl);
            check (d > 0.8f && dl == 2 && b < 0.1f, "the bass key released: the pressure is the pattern key's, not the bass's");
        }

        section ("Through the plugin (0.40.0): Latch, two bass keys, one released: the key still held becomes the root; a chord let go stays");
        {
            // tonality code: root * 16 + scale; E (4) + G = E minor (scale 0).
            auto tonalityAfter = [&] (const std::vector<Ev>& evs, bool hostPlaying)
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = hostPlaying;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("twostep");
                std::vector<int> seen;
                playEvents (p, head, evs, 4.0, [&]
                {
                    if (seen.empty() || seen.back() != p.engine.bassTonality.load())
                        seen.push_back (p.engine.bassTonality.load());
                });
                std::string trace;
                for (int c : seen) trace += std::to_string (c) + " ";
                return std::pair<int, std::string> { p.engine.bassTonality.load(), trace };
            };
            const int eMinor = 4 * 16 + 0, eAlone = 4 * 16 + 15, gAlone = 7 * 16 + 15;   // 15 = the pattern's scale
            for (int playing = 0; playing < 2; ++playing)
                for (int drums = 0; drums < 2; ++drums)
                    for (int mpe = 0; mpe < 2; ++mpe)
                        for (int releaseLow = 0; releaseLow < 2; ++releaseLow)
                        {
                            const int ch1 = mpe ? 3 : 1, ch2 = mpe ? 4 : 1;
                            std::vector<Ev> evs;
                            if (drums) evs.push_back (noteOnAt (0.0, 2, 72));
                            evs.push_back (noteOnAt (0.5, ch1, 40));
                            evs.push_back (noteOnAt (0.503, ch2, 43));
                            evs.push_back (releaseLow ? noteOffAt (1.7, ch1, 40) : noteOffAt (1.7, ch2, 43));
                            evs.push_back (releaseLow ? noteOffAt (3.0, ch2, 43) : noteOffAt (3.0, ch1, 40));
                            const auto [code, trace] = tonalityAfter (evs, playing == 1);
                            // Both let go within one beat (2.10 / 2.15 s at 120 bpm): the chord stays.
                            std::vector<Ev> chord (evs.begin(), evs.end() - 2);
                            chord.push_back (noteOffAt (2.10, ch1, 40));
                            chord.push_back (noteOffAt (2.15, ch2, 43));
                            same (tonalityAfter (chord, playing == 1).first, eMinor, "a chord let go within a beat stays latched");
                            same (code, releaseLow ? gAlone : eAlone, std::string (playing ? "playing" : "stopped") + (drums ? ", drums" : ", bass alone")
                                  + (mpe ? ", MPE" : ", one channel") + (releaseLow ? ", low key released first" : ", high key released first")
                                  + ": tonality codes " + trace);
                        }
        }

        section ("Through the plugin (0.42.0): a pattern change keeps the bass going: the note sounding at the join starts there");
        {
            for (int playing = 0; playing < 2; ++playing)
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = playing == 1;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("dubstep");   // Wobble: long bass notes
                p.set (jung::id::varAmount, 0.0f);
                Log log;
                p.engine.testTriggerLog = &log;
                // Pattern 1 from 0, bass key E1; pattern 2 pressed at 0.3 s -> it joins on beat 2 (0.5 s), where its
                // first note (8 16ths from beat 1) is still sounding; its next note starts on beat 3 (1.0 s).
                render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote },
                             { 0.3, patternKeyVoice, 0.0f }, { 0.3, patternKeyVoice + 1 } }, 2.0);
                p.engine.testTriggerLog = nullptr;
                bool atJoin = false;
                for (const auto& r : log)
                    if (r.voice == 8)
                        atJoin = atJoin || r.sample == (int64_t) (0.5 * sr);
                check (atJoin, std::string (playing ? "playing" : "stopped") + ": the bass plays on the beat the new pattern joins");
                same (p.engine.playingPattern.load(), 1);
            }
        }

        section ("Through the plugin (0.43.0): keys released just before beat 1, a new one just after: the downbeat still plays");
        {
            for (int playing = 0; playing < 2; ++playing)
                for (const std::string groove : { "dubstep", "twostep", "pushy" })
                    for (int k = 1; k <= 8; ++k)
                    {
                        const double press = 2.0 + k * 0.005;   // bar 2 starts at 2.0 s (120 bpm 4/4)
                        Transport head;
                        head.bpm = 120.0;
                        head.playing = playing == 1;
                        TestJung p;
                        p.transport = &head;
                        p.setLayout (false);
                        p.engine.selectFactoryGroove (groove);
                        p.set (jung::id::varAmount, 0.0f);
                        Log log;
                        p.engine.testTriggerLog = &log;
                        // Bass key tapped (Latch), pattern 1 held, released 40 ms before pattern 2 is pressed.
                        render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote },
                                     { 0.05, 40 - jung::JungEngine::firstTestNote, 0.0f },
                                     { press - 0.04, patternKeyVoice, 0.0f }, { press, patternKeyVoice + 1 } }, 3.2, 0);
                        p.engine.testTriggerLog = nullptr;
                        const int64_t beat1 = (int64_t) (2.0 * sr), pressed = (int64_t) std::lround (press * sr);
                        bool bass1 = false, drums1 = false, bassAtPress = false;
                        for (const auto& r : log)
                        {
                            bass1 = bass1 || (r.voice == 8 && r.sample == beat1);
                            drums1 = drums1 || (r.voice != 8 && r.sample == beat1);
                            bassAtPress = bassAtPress || (r.voice == 8 && r.sample == pressed);
                        }
                        const std::string what = groove + (playing ? ", playing" : ", stopped") + ", +" + std::to_string (k * 5) + " ms";
                        check (bass1 && drums1, what + ": beat 1 plays (bass and drums)");
                        check (bassAtPress, what + ": 0.44.0 late catch: the new pattern's beat-1 bass note at the key press");
                        same (p.engine.playingPattern.load(), 1, what);
                    }
            // A plain stop just before beat 1: the downbeat plays, nothing from beat 2.
            Transport head;
            head.bpm = 120.0;
            head.playing = true;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.engine.selectFactoryGroove ("twostep");
            p.set (jung::id::varAmount, 0.0f);
            Log log;
            p.engine.testTriggerLog = &log;
            render (p, { { 0.0, patternKeyVoice }, { 1.98, patternKeyVoice, 0.0f } }, 3.2);
            p.engine.testTriggerLog = nullptr;
            bool downbeat = false, after = false;
            for (const auto& r : log)
            {
                downbeat = downbeat || r.sample == (int64_t) (2.0 * sr);
                after = after || r.sample >= (int64_t) (2.5 * sr);
            }
            check (downbeat && ! after, "released just before beat 1: it ends with the downbeat (stops on beat 2)");
        }

        section ("Through the plugin (0.44.0): the late catch: a key just after beat 1 counts as on beat 1");
        {
            auto runCatch = [&] (double press, Log& log, int& pattern)
            {
                Transport head;
                head.bpm = 120.0;
                head.playing = true;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("dubstep");
                p.set (jung::id::varAmount, 0.0f);
                p.engine.testTriggerLog = &log;
                // Pattern 1 held throughout (legato), bass key tapped; pattern 2 pressed at `press`, pattern 1 let go after.
                render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote }, { 0.05, 40 - jung::JungEngine::firstTestNote, 0.0f },
                             { press, patternKeyVoice + 1 }, { press + 0.01, patternKeyVoice, 0.0f } }, 3.2);
                p.engine.testTriggerLog = nullptr;
                pattern = p.engine.playingPattern.load();
            };
            for (double late : { 0.005, 0.03, 0.07 })
            {
                Log log;
                int pattern = -1;
                const double press = 2.0 + late;
                runCatch (press, log, pattern);
                const int64_t pressed = (int64_t) std::lround (press * sr), beat1 = (int64_t) (2.0 * sr);
                int kicks = 0;
                bool bassAtPress = false;
                for (const auto& r : log)
                {
                    bassAtPress = bassAtPress || (r.voice == 8 && r.sample == pressed);
                    if (r.voice == 0 && r.sample >= beat1 && r.sample <= pressed) ++kicks;
                }
                const std::string what = "+" + std::to_string ((int) std::lround (late * 1000)) + " ms";
                check (bassAtPress, what + ": the new pattern's beat-1 bass plays at the press");
                same (kicks, 1, what + ": the downbeat kick is not doubled");
                same (pattern, 1, what);
            }
            {
                // Too late (100 ms): the exact rule, beat 2.
                Log log;
                int pattern = -1;
                runCatch (2.1, log, pattern);
                bool early = false;
                for (const auto& r : log)
                    early = early || (r.voice == 8 && r.sample > (int64_t) (2.0 * sr) && r.sample < (int64_t) (2.5 * sr));
                check (! early, "100 ms late: no catch, the new pattern starts on beat 2");
            }
            {
                // Just after beat 2 (not a downbeat): the exact rule, beat 3.
                Log log;
                int pattern = -1;
                runCatch (2.52, log, pattern);
                bool atPress = false;
                for (const auto& r : log)
                    atPress = atPress || (r.voice == 8 && r.sample == (int64_t) std::lround (2.52 * sr));
                check (! atPress, "20 ms after beat 2: no catch (only beat 1 catches)");
            }
        }

        section ("Through the plugin (0.45.0): a pattern change releases the old bass note ONCE, never the new pattern's first note");
        {
            // The user's capture: every switch released twice (at the switch, then again at the next block's start),
            // cutting the new first note off. Switches at many places inside and on the edge of blocks.
            for (int playing = 0; playing < 2; ++playing)
                for (int blockSize : { 512, 256, 64, 0 })
                    for (double press : { 0.3, 0.71, 1.23, 1.9, 2.1 })
                    {
                        Transport head;
                        head.bpm = 120.0;
                        head.playing = playing == 1;
                        TestJung p;
                        p.transport = &head;
                        p.setLayout (false);
                        p.engine.selectFactoryGroove ("pushy");
                        p.set (jung::id::varAmount, 0.0f);
                        Log log;
                        std::vector<int64_t> releases;
                        p.engine.testTriggerLog = &log;
                        p.engine.testBassReleaseLog = &releases;
                        render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote },
                                     { press, patternKeyVoice + 1 }, { press + 0.01, patternKeyVoice, 0.0f } }, 3.0, blockSize);
                        p.engine.testTriggerLog = nullptr;
                        p.engine.testBassReleaseLog = nullptr;
                        const std::string what = std::string (playing ? "playing" : "stopped") + ", block " + std::to_string (blockSize)
                                                 + ", key at " + str (press, 2) + " s";
                        same ((int) releases.size(), 1, what + ": one release");
                        if (releases.size() == 1)
                        {
                            bool noteAtSwitch = false;
                            for (const auto& r : log)
                                noteAtSwitch = noteAtSwitch || (r.voice == 8 && r.sample == releases[0]);
                            check (noteAtSwitch, what + ": the new pattern's note starts on the switch, after the release");
                        }
                    }
        }

        section ("Through the plugin (0.33.0): PB on the bass strip: the pitch wheel bends the bass, or only the drums");
        {
            auto bassPitch = [&] (bool wheelOnBass, bool presetAfter)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (true);
                p.engine.selectFactoryGroove ("twostep");
                p.set (jung::id::varAmount, 0.0f);
                p.set (jung::id::bass::mode, 0.0f);   // synth sine: clean to measure
                p.set (jung::id::bass::wave, 0.0f);
                p.set (jung::id::bass::detune, 0.0f);
                p.set (jung::id::bass::sub, 0.0f);
                p.set (jung::id::bass::pitchWheel, wheelOnBass ? 1.0f : 0.0f);
                if (presetAfter)
                    p.engine.selectProgram (jung::presetIndex ("Techstep (Synth)"));   // a preset keeps PB
                check ((p.normalised (jung::id::bass::pitchWheel) > 0.5f) == wheelOnBass, "PB kept");
                if (presetAfter)
                    return 0.0;
                const auto out = render (p, { pitchWheelAt (0.0, 16383), { 0.0, 45 - jung::JungEngine::firstTestNote } }, 0.5);
                return pitchOf (out, 16, 0.05, 0.4);
            };
            {
                TestJung fresh;
                check (fresh.normalised (jung::id::bass::pitchWheel) > 0.5f, "on by default");
            }
            const double bent = bassPitch (true, false), straight = bassPitch (false, false);
            near (straight, 33.0, 0.1, "off: the bass stays on A1 with the wheel up");
            near (bent, 45.0, 0.15, "on: the wheel bends the bass an octave (range 12)");
            bassPitch (false, true);
            bassPitch (true, true);
        }

        section ("Through the plugin (Stereo): a bass key pressed while a pattern plays keeps the drums and starts the bass");
        {
            // As played: the pattern key held, then a bass key pressed and released mid-pattern.
            // Logic stopped (Jung's own clock) and playing; buses as Logic gives them (all enabled,
            // OUTPUTS = Stereo) and Main only.
            for (int hostPlaying = 0; hostPlaying < 2; ++hostPlaying)
                for (int allBuses = 0; allBuses < 2; ++allBuses)
                {
                    Transport head;
                    head.bpm = 120.0;
                    head.playing = hostPlaying == 1;
                    TestJung p;   // a new Jung: preset 0 (Pushy), OUTPUTS Stereo
                    p.transport = &head;
                    p.setLayout (allBuses == 1);
                    if (allBuses == 1)
                        p.set (jung::id::outputMode, 0.0f);
                    Log log;
                    p.engine.testTriggerLog = &log;
                    const int e1 = 40 - jung::JungEngine::firstTestNote;
                    const auto out = render (p, { { 0.0, patternKeyVoice }, { 2.3, e1 }, { 2.6, e1, 0.0f } }, 6.0);
                    p.engine.testTriggerLog = nullptr;
                    int drumsBefore = 0, drumsAfter = 0, bass = 0;
                    for (const auto& r : log)
                    {
                        const double t = (double) r.sample / sr;
                        if (r.voice < 8) (t < 2.3 ? drumsBefore : drumsAfter) += (t > 2.6 ? 1 : 0) + (t < 2.3 ? 1 : 0);
                        if (r.voice == 8) ++bass;
                    }
                    const std::string what = std::string (hostPlaying ? "Logic playing" : "Logic stopped")
                                           + (allBuses ? ", all buses" : ", Main only");
                    check (drumsBefore > 10, what + ": drums before: " + std::to_string (drumsBefore));
                    check (drumsAfter > 10, what + ": drums after the bass key: " + std::to_string (drumsAfter));
                    check (bass >= 3, what + ": bass notes: " + std::to_string (bass));
                    check (rmsOf (out, 0, 3.0, 5.9) > 0.01, what + ": sound on Main after the bass key");
                    same (p.engine.playingPattern.load(), 0, what + ": pattern 1 still playing");
                }
        }

        section ("Through the plugin (0.30.0): bass keys play the bass line alone; drums and bass join each other in time");
        {
            for (int multi = 0; multi < 2; ++multi)
                for (int hostPlaying = 0; hostPlaying < 2; ++hostPlaying)
                {
                    const std::string what = std::string (multi ? "Multi" : "Stereo") + (hostPlaying ? ", Logic playing" : ", Logic stopped");
                    const int e1 = 40 - jung::JungEngine::firstTestNote;
                    const int beat = (int) (0.5 * sr);   // 120 bpm
                    // Runs one take; returns its hits (voice 8 = bass) and audio.
                    auto take = [&] (const std::vector<Hit>& hits, double seconds, Audio* audio = nullptr,
                                     int* pattern = nullptr, bool* drumsNow = nullptr)
                    {
                        Transport head;
                        head.bpm = 120.0;
                        head.playing = hostPlaying == 1;
                        TestJung p;
                        p.transport = &head;
                        p.setLayout (multi == 1);
                        p.engine.selectFactoryGroove ("twostep");
                        p.set (jung::id::varAmount, 0.0f);
                        p.set (jung::id::endOnOne, 0.0f);   // 0.61.0: stops on the next beat, as these checks expect
                        Log log;
                        p.engine.testTriggerLog = &log;
                        auto out = render (p, hits, seconds);
                        p.engine.testTriggerLog = nullptr;
                        if (audio != nullptr) *audio = out;
                        if (pattern != nullptr) *pattern = p.engine.playingPattern.load();
                        if (drumsNow != nullptr) *drumsNow = p.engine.drumsPlaying.load();
                        return log;
                    };
                    auto split = [] (const Log& log, std::vector<int64_t>& drums, std::vector<int64_t>& bass)
                    {
                        for (const auto& r : log)
                            (r.voice == 8 ? bass : drums).push_back (r.sample);
                    };

                    // 1. A bass key alone: the bass line of pattern 1, no drums.
                    {
                        Audio audio;
                        int pattern = -2;
                        bool drumsNow = true;
                        std::vector<int64_t> drums, bass;
                        split (take ({ { 0.0, e1 } }, 4.0, &audio, &pattern, &drumsNow), drums, bass);
                        check (drums.empty(), what + ": bass alone plays no drums");
                        check (bass.size() >= 4, what + ": bass alone plays its line: " + std::to_string (bass.size()));
                        same (pattern, 0, what + ": pattern 1's line");
                        check (! drumsNow, what + ": the UI knows only the bass plays");
                        check (rmsOf (audio, multi ? 16 : 0, 0.05, 3.9) > 0.01, what + ": the bass is heard (Main / Out 9)");
                        if (multi)
                            check (rmsOf (audio, 0, 0.05, 3.9) < 1.0e-6, what + ": nothing on Main");
                    }

                    // 2. Both from the start (the reference), bass first with the drums joining at 2.1 s,
                    //    and drums first with the bass key at 2.1 s: the same notes on the same samples.
                    std::vector<int64_t> refDrums, refBass;
                    split (take ({ { 0.0, patternKeyVoice }, { 0.0, e1 } }, 6.0), refDrums, refBass);
                    check (! refDrums.empty() && ! refBass.empty(), what + ": both at once play together");
                    if (! refBass.empty())
                        same (refBass.front(), (int64_t) 0, what + ": both at once start on the same sample");
                    const int64_t join = 5 * beat;   // the next beat after 2.1 s
                    auto after = [&] (const std::vector<int64_t>& v, int64_t from)
                    {
                        std::vector<int64_t> r;
                        for (auto x : v) if (x >= from) r.push_back (x);
                        return r;
                    };
                    {
                        std::vector<int64_t> drums, bass;
                        split (take ({ { 0.0, e1 }, { 2.1, patternKeyVoice } }, 6.0), drums, bass);
                        check (! drums.empty() && drums.front() >= join, what + ": the drums start on the next beat");
                        // 1.10.0: while Logic plays the pattern key (nearest bar: 2 s) counts the bars anew, drums and bass
                        // together; on Jung's own clock nothing changes for the bass line.
                        const int64_t anew = hostPlaying ? 4 * beat : 0;
                        auto moved = [&] (std::vector<int64_t> v)
                        {
                            for (auto& x : v) x += anew;
                            v = after (v, join);
                            v.erase (std::remove_if (v.begin(), v.end(), [] (int64_t x) { return x >= (int64_t) (6.0 * sr); }), v.end());
                            return v;
                        };
                        check (drums == moved (refDrums), what + ": the drums land on the count's bars");
                        if (anew == 0)
                            check (bass == refBass, what + ": drums joining don't disturb the bass line");
                        else
                        {
                            auto now = after (bass, join);
                            const auto want = moved (refBass);
                            if (now.size() == want.size() + 1 && now.front() == join)
                                now.erase (now.begin());   // the note the line would be holding there
                            check (now == want, what + ": the bass goes on with the drums' bars");
                        }
                    }
                    {
                        std::vector<int64_t> drums, bass;
                        split (take ({ { 0.0, patternKeyVoice }, { 2.1, e1 } }, 6.0), drums, bass);
                        check (drums == refDrums, what + ": a bass key doesn't disturb the drums");
                        check (! bass.empty() && bass.front() >= join, what + ": the bass starts on the next beat");
                        check (bass == after (refBass, join), what + ": the bass lands where it would have");
                    }

                    // 3. Releasing: the pattern key (bass key still held) takes only the drums out on
                    //    the next beat; then releasing the bass key stops the bass on the next beat.
                    {
                        std::vector<int64_t> drums, bass;
                        split (take ({ { 0.0, patternKeyVoice }, { 0.0, e1 }, { 2.1, patternKeyVoice, 0.0f }, { 4.1, e1, 0.0f } }, 6.0),
                               drums, bass);
                        check (! drums.empty() && drums.back() < join, what + ": the drums stop on the next beat");
                        std::vector<int64_t> middle;
                        for (auto x : bass) if (x >= join && x < 9 * beat) middle.push_back (x);
                        std::vector<int64_t> refMiddle;
                        for (auto x : refBass) if (x >= join && x < 9 * beat) refMiddle.push_back (x);
                        check (! middle.empty() && middle == refMiddle, what + ": the bass goes on without the drums");
                        check (! bass.empty() && bass.back() < 9 * beat, what + ": the bass stops on the next beat after its key");
                    }

                    // 4. The last pattern: D4 (pattern 3) played and released, then a bass key alone.
                    {
                        int pattern = -2;
                        take ({ { 0.0, patternKeyVoice + 2 }, { 1.0, patternKeyVoice + 2, 0.0f }, { 2.5, e1 } }, 4.0, nullptr, &pattern);
                        same (pattern, 2, what + ": bass alone plays the last pattern's line");
                    }
                }
        }

        section ("Through the plugin (0.31.0): the latched lowest key again stops the bass, the drums go on");
        {
            for (int hostPlaying = 0; hostPlaying < 2; ++hostPlaying)
            {
                const std::string what = hostPlaying ? "Logic playing" : "Logic stopped";
                const int e1 = 40 - jung::JungEngine::firstTestNote;
                const int64_t beat = (int64_t) (0.5 * sr);   // 120 bpm
                auto take = [&] (const std::vector<Hit>& hits, std::vector<int64_t>& drums, std::vector<int64_t>& bass, int* tonality = nullptr)
                {
                    Transport head;
                    head.bpm = 120.0;
                    head.playing = hostPlaying == 1;
                    TestJung p;
                    p.transport = &head;
                    p.setLayout (false);
                    p.engine.selectFactoryGroove ("twostep");
                    p.set (jung::id::varAmount, 0.0f);
                    Log log;
                    p.engine.testTriggerLog = &log;
                    render (p, hits, 7.0);
                    p.engine.testTriggerLog = nullptr;
                    for (const auto& r : log)
                        (r.voice == 8 ? bass : drums).push_back (r.sample);
                    if (tonality != nullptr)
                        *tonality = p.engine.bassTonality.load();
                };
                auto within = [] (const std::vector<int64_t>& v, int64_t from, int64_t to)
                {
                    std::vector<int64_t> r;
                    for (auto x : v) if (x >= from && x < to) r.push_back (x);
                    return r;
                };
                std::vector<int64_t> refDrums, refBass;
                take ({ { 0.0, patternKeyVoice }, { 0.0, e1 }, { 1.0, e1, 0.0f } }, refDrums, refBass);
                check (! refBass.empty() && refBass.back() > 10 * beat, what + ": latched, the bass plays on with the drums");

                // A tap at 2.1 s: off from 2.5 s; a tap at 4.1 s: back from 4.5 s.
                {
                    std::vector<int64_t> drums, bass;
                    int tonality = 0;
                    take ({ { 0.0, patternKeyVoice }, { 0.0, e1 }, { 1.0, e1, 0.0f }, { 2.1, e1 }, { 2.3, e1, 0.0f } }, drums, bass, &tonality);
                    check (drums == refDrums, what + ": the drums go on untouched");
                    check (within (bass, 0, 5 * beat) == within (refBass, 0, 5 * beat), what + ": the bass plays until the beat");
                    check (within (bass, 5 * beat, 14 * beat).empty(), what + ": then the bass is off");
                    same (tonality, -2, what + ": the strip shows off");
                    std::vector<int64_t> drums2, bass2;
                    take ({ { 0.0, patternKeyVoice }, { 0.0, e1 }, { 1.0, e1, 0.0f }, { 2.1, e1 }, { 2.3, e1, 0.0f },
                            { 4.1, e1 }, { 4.2, e1, 0.0f } }, drums2, bass2, &tonality);
                    check (within (bass2, 5 * beat, 9 * beat).empty(), what + ": off between the taps");
                    check (! within (bass2, 9 * beat, 14 * beat).empty()
                           && within (bass2, 9 * beat, 14 * beat) == within (refBass, 9 * beat, 14 * beat), what + ": back in time from 4.5 s");
                    check (tonality == 4 * 16 + 15, what + ": the strip shows E again");
                }
                // Held long: the bass plays while it is held, off on the beat after the release.
                {
                    std::vector<int64_t> drums, bass;
                    take ({ { 0.0, patternKeyVoice }, { 0.0, e1 }, { 1.0, e1, 0.0f }, { 2.1, e1 }, { 3.6, e1, 0.0f } }, drums, bass);
                    check (within (bass, 0, 8 * beat) == within (refBass, 0, 8 * beat), what + ": held, the bass plays");
                    check (within (bass, 8 * beat, 14 * beat).empty(), what + ": off from the beat after the release");
                }
                // No pattern key: the same key again just plays the bass line (0.30.0, unchanged).
                {
                    std::vector<int64_t> drums, bass;
                    int tonality = 0;
                    take ({ { 0.0, e1 }, { 1.0, e1, 0.0f }, { 2.1, e1 }, { 2.3, e1, 0.0f }, { 3.1, patternKeyVoice } }, drums, bass, &tonality);
                    check (! within (bass, 7 * beat, 14 * beat).empty(), what + ": without drums it is no stop key: the drums bring the bass");
                    check (tonality != -2, what + ": not off");
                }
            }
        }

        section ("Through the plugin: chords choose the scale; Hold; keys below C4 don't launch patterns");
        {
            auto thirdOf = [] (std::vector<int> keys, bool hold)
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("pushy");   // pattern 1 (Dorian): 1, then the 3rd on beat 2's "and" (0.83.0)
                p.set (jung::id::varAmount, 0.0f);
                if (hold)
                    p.set (jung::id::bass::keys, 1.0f);
                Log log;
                p.engine.testTriggerLog = &log;
                std::vector<Hit> hits { { 0.0, patternKeyVoice } };
                for (int k : keys)
                    hits.push_back ({ 0.0, k - jung::JungEngine::firstTestNote });
                if (hold)
                    for (int k : keys)
                        hits.push_back ({ 1.05, k - jung::JungEngine::firstTestNote, 0.0f });   // released after 1.05 s
                render (p, hits, 2.0);
                p.engine.testTriggerLog = nullptr;
                std::vector<std::pair<int64_t, int>> bass;
                for (const auto& r : log)
                    if (r.voice == 8)
                        bass.push_back ({ r.sample, r.note });
                return bass;
            };
            const auto major = thirdOf ({ 36, 40, 43 }, false), minor = thirdOf ({ 36, 39, 43 }, false), single = thirdOf ({ 36 }, false);
            check (major.size() > 2 && minor.size() > 2 && single.size() > 2);
            if (major.size() > 2 && minor.size() > 2 && single.size() > 2)
            {
                // Pushy's line (0.30.0) runs through the scale: which third it uses tells the scale.
                auto has = [] (const std::vector<std::pair<int64_t, int>>& v, int n)
                { return std::any_of (v.begin(), v.end(), [n] (const auto& b) { return b.second == n; }); };
                same (major[0].second, 36, "C in register 29");
                check (has (major, 40) && ! has (major, 39), "C E G: the major third");
                check (has (minor, 39) && ! has (minor, 40), "C Eb G: the minor third");
                check (has (single, 39) && ! has (single, 40), "one key: the pattern's Dorian");
                // 0.83.0: 8ths with a 16th run at the phrase's end (was 16ths and 32nds): still a line, never a 32nd
                check (major.size() >= 6, "Pushy's bass: " + std::to_string (major.size()) + " notes");
                for (size_t i = 1; i < major.size(); ++i)
                    check (major[i].first - major[i - 1].first >= (int64_t) (0.9 * sr * 60.0 / 180.0 / 4.0),
                           "no note closer than a 16th at 180 bpm (" + std::to_string (major[i].first - major[i - 1].first) + " samples)");
            }
            const auto held = thirdOf ({ 41 }, true);
            check (! held.empty() && std::all_of (held.begin(), held.end(), [] (const auto& b) { return b.first < (int64_t) (1.5 * sr); }),
                   "Hold: no note after the beat that follows the release");
            check (! held.empty() && held.front().second == 29, "F: F1 in Pushy's register (29)");

            TestJung p;
            render (p, { { 0.0, 45 - jung::JungEngine::firstTestNote } }, 0.3);
            same (p.engine.playingPattern.load(), 0, "a bass key alone plays pattern 1's bass line (0.30.0)");
            check (! p.engine.drumsPlaying.load(), "... without its drums");
            p.engine.release();
            render (p, { { 0.0, 72 + 2 - jung::JungEngine::firstTestNote } }, 0.3);
            same (p.engine.playingPattern.load(), 2, "D4 launches pattern 3");
            same ((int) p.get (jung::id::patternKeyLow), 72, "FROM KEY defaults to C4");
        }

        section ("Through the plugin: under polyrhythm the bass moves with its kicks; swing moves the bass too");
        {
            for (int pressure : { 0, 30, 127 })
            {
                Transport head;
                head.bpm = 120.0;
                TestJung p;
                p.transport = &head;
                p.setLayout (false);
                p.engine.selectFactoryGroove ("twostep");   // Verse 1: the bass on the kicks
                p.set (jung::id::varAmount, 0.0f);
                Log log;
                p.engine.testTriggerLog = &log;
                render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote }, { 0.1, 0, 1.0f, pressure } }, 6.0);
                p.engine.testTriggerLog = nullptr;
                std::set<int64_t> kicks;
                int bassCount = 0, onKick = 0;
                for (const auto& r : log)
                    if (r.voice == 0) kicks.insert (r.sample);
                for (const auto& r : log)
                    if (r.voice == 8 && r.sample > (int64_t) (2.0 * sr))   // from bar 2 (the pressure is on)
                    {
                        ++bassCount;
                        onKick += kicks.count (r.sample) > 0 ? 1 : 0;
                    }
                check (bassCount >= 3 && onKick == bassCount,
                       "pressure " + std::to_string (pressure) + ": " + std::to_string (onKick) + " of " + std::to_string (bassCount) + " notes with a kick");
            }
            Transport head;
            head.bpm = 120.0;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            std::string error;
            check (p.engine.applyGrooveEdit (R"({ "id": "s", "name": "S", "bpm": 120, "patterns": [ { "name": "P", "bars": 1, "lanes": {
                "1": "X...............", "B": ".x..............", "Bn": ".1.............." } } ] })", -1, error), error);
            p.set (jung::id::swing, 0.58f);
            Log log;
            p.engine.testTriggerLog = &log;
            render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote } }, 1.0);
            p.engine.testTriggerLog = nullptr;
            const auto it = std::find_if (log.begin(), log.end(), [] (const auto& r) { return r.voice == 8; });
            check (it != log.end() && std::abs (it->sample - (int64_t) std::lround (0.29 * 24000)) <= 1, "the 16th swung to 0.29");
        }

        section ("Kits set the bass; songs and user kits keep it");
        {
            TestJung p;
            check (p.engine.applyKit ("synth", true));
            same (p.get (jung::id::bass::wave), 3.0f, "Synth: a square");
            check (p.engine.applyKit ("classic", true));
            same (p.get (jung::id::bass::wave), 2.0f, "Classic: a saw Reese");
            same (p.get (jung::id::bass::detune), 16.0f);
            for (const auto& k : jung::factoryKits())
            {
                check (p.engine.applyKit (k.id, true));
                for (const auto& [pid, value] : jung::factoryKitBass (k.id).settings)
                    check (jung::params::indexOf (pid) >= 0, std::string (k.id) + ": " + pid);
            }
            p.set (jung::id::bass::keys, 1.0f);
            p.engine.applyPreset (jung::presetIndex ("Halftime (Classic Kit)"));
            same (p.get (jung::id::bass::keys), 1.0f, "a preset keeps Latch / Hold");

            p.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, "factory:Test/Sine_48k");
            p.set (jung::id::bass::cutoff, 777.0f);
            const auto song = p.saveState();
            TestJung q;
            q.loadState (song);
            same (q.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("factory:Test/Sine_48k"));
            near (q.get (jung::id::bass::cutoff), 777.0f, 1.0f);
            auto tree = jung::xml::fromBinary (song.data(), song.size());
            check (tree.has_value());
            if (tree)
            {
                tree->removeChildren (jung::state::bassTag);
                TestJung r;
                r.loadState (jung::xml::toBinary (*tree));
                same (r.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string(), "a song from before 0.29.0: no bass sample");
            }

            std::string error;
            const auto id = p.engine.saveKitAs ("Bass Test", error);
            check (! id.empty(), error);
            TestJung s;
            check (s.engine.applyKit (id, true));
            near (s.get (jung::id::bass::cutoff), 777.0f, 1.0f, "the user kit has the bass");
            same (s.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("factory:Test/Sine_48k"));
            jung::deleteUserKit (id);
        }

        section ("The window: the bass strip and panel; the Groove editor's bass row");
        {
            Transport head;
            head.bpm = 120.0;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            auto& strip = w.getBassStrip();
            w.refreshNow();
            same (strip.getTonalityText(), std::string ("no key"));
            render (p, { { 0.0, patternKeyVoice }, { 0.0, 40 - jung::JungEngine::firstTestNote }, { 0.0, 43 - jung::JungEngine::firstTestNote } }, 0.5);
            w.refreshNow();
            same (strip.getTonalityText(), std::string ("E minor"));
            same (jung::window::BassStrip::tonalityText (9 * 16 + 15), std::string ("A"), "one key: the pattern's scale");
            strip.getKeysButton().click();   // Latch -> Hold
            same (p.get (jung::id::bass::keys), 1.0f, "KEYS: Hold");
            w.selectVoice (jung::numVoices);
            check (w.isShowingBassPanel() && p.engine.selectedVoice.load() == jung::numVoices, "the bass panel");
            p.set (jung::id::bass::mode, 1.0f);
            w.refreshNow();
            check (w.isShowingSampleControls(), "sample mode shows the sample menu");
            w.selectVoice (2);
            check (! w.isShowingBassPanel());
            w.selectVoice (jung::numVoices);
            if (! outputFolder().empty())
                check (jung::kit::snapshot (w, outputFolder() / "jung_gui_bass.png", 2.0f), "jung_gui_bass.png");

            w.showGrooveEditor (true);
            auto& ge = w.getGrooveEditor();
            ge.selectPattern (0);
            ge.clearPattern();
            ge.clickBass (2, false);   // a note: the root, one step
            auto n = ge.getModel().bassNoteAt (0, 0, 2);
            check (n.start == 2 && n.length == 1 && n.degree == 0);
            n.length = 4;
            n.degree = 4;
            n.octave = -1;
            ge.setBassNote (n);
            check (ge.getModel().bassNoteAt (0, 0, 5).start == 2, "4 steps long");
            ge.clickBass (4, false);   // inside: ends there
            same (ge.getModel().bassNoteAt (0, 0, 2).length, 2);
            ge.clickBass (2, true);    // shift-click: velocity X -> x ...
            check (ge.getModel().bassNoteAt (0, 0, 2).velocity == 'o', "x -> o");
            ge.setBassScale (3);
            ge.setBassLow (31);
            const auto* playing = p.engine.getGrooves().getForAudio();
            check (playing != nullptr && playing->patterns[0].bassScale == jung::Scale::phrygian && playing->patterns[0].bassLow == 31
                   && playing->patterns[0].bass.size() == 1, "the edit plays");
            ge.clickBass (2, false);   // remove
            check (ge.getModel().bassNoteAt (0, 0, 2).start < 0);
            ge.undo();
            check (ge.getModel().bassNoteAt (0, 0, 2).start == 2, "undo");
        }
    }
};

BassSuite bassSuite;
} // namespace
