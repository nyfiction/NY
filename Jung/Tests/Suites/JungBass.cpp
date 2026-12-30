// 1.11.0 (the owner): JungBass, Jung's bass alone, played note by note, with a side chain for DUCK (Source/JungBass.cpp,
// Source/Window/BassWindow.h). The engine is Jung's own: these suites check what is JungBass's.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/PitchDetect.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/KitStore.h"
#include "../../Source/Presets.h"
#include "../../Source/Window/BassWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"
#include <ToneCore/Profile.h>
#include <set>

using namespace jungtest;
namespace fs = std::filesystem;
namespace jb = jung::id::jungbass;

namespace
{
struct EnvScope
{
    EnvScope (const char* n, const fs::path& value) : name (n), previous (jung::platform::env (n)) { setenv (n, value.c_str(), 1); }
    ~EnvScope() { setenv (name, previous.c_str(), 1); }
    const char* name;
    std::string previous;
};

using Midis = std::vector<jung::MidiEvent>;   // offset = samples from the start
constexpr double tau = 6.283185307179586;

jung::MidiEvent at (double t, int b0, int b1, int b2) { return { (int) std::lround (t * sr), jung::MidiMessage3::make (b0, b1, b2) }; }
jung::MidiEvent on (double t, int note, int velocity = 100, int channel = 1) { return at (t, 0x90 | (channel - 1), note, velocity); }
jung::MidiEvent off (double t, int note, int channel = 1) { return at (t, 0x80 | (channel - 1), note, 0); }
jung::MidiEvent wheel (double t, int value) { return at (t, 0xb0, 1, value); }

using Side = std::vector<float>;
Side tone (double hz, double gain, double from, double to, double seconds)
{
    Side s ((size_t) (seconds * sr));
    for (size_t n = 0; n < s.size(); ++n)
        if (const double t = (double) n / sr; t >= from && t < to)
            s[n] = (float) (gain * std::sin (tau * hz * t));
    return s;
}

Audio play (TestJung& p, const Midis& events, double seconds, int blockSize = 512, bool prepare = true, const Side* side = nullptr)
{
    const int total = (int) (seconds * sr);
    if (prepare) p.prepare (sr, 1024);
    Audio out (2, total), block;
    std::mt19937 rng (77);
    for (int pos = 0; pos < total;)
    {
        const int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 1024u));
        Midi midi;
        for (const auto& e : events)
            if (e.offset >= pos && e.offset < pos + n)
                midi.raw (e.message.bytes[0], e.message.bytes[1], e.message.bytes[2], 3, e.offset - pos);
        block.resize (2, n);
        block.clear();
        if (side != nullptr)
            p.engine.setSideChain (side->data() + pos, nullptr);
        p.process (block, midi);
        if (p.transport != nullptr && p.transport->playing) p.transport->sample += n;
        for (int c = 0; c < 2; ++c) std::copy (block.channel (c), block.channel (c) + n, out.channel (c) + pos);
        pos += n;
    }
    return out;
}

// A plain sine bass that sounds as long as its key
void plain (TestJung& p)
{
    p.set (jung::id::bass::mode, 0.0f);
    p.set (jung::id::bass::wave, 0.0f);
    for (const char* pid : { jung::id::bass::drive, jung::id::bass::sub, jung::id::bass::detune, jung::id::bass::glide, jung::id::bass::duck, jung::id::bass::compThreshold,
                             jung::id::bass::filterEnv, jung::id::bass::resonance, jung::id::bass::lfoPitch, jung::id::bass::lfoCutoff, jung::id::bass::vibrato, jung::id::bass::attack })
        p.set (pid, 0.0f);
    p.set (jung::id::bass::cutoff, 20000.0f);
    p.set (jung::id::bass::sustain, 1.0f);
    p.set (jung::id::bass::release, 20.0f);
    p.set (jung::id::bass::level, -6.0f);
}

double pitchIn (const Audio& a, double from, double to) { return jung::pitch::medianNote (a.channel (0), (int) (from * sr), (int) (to * sr), sr); }
double level (const Audio& a, double from, double to) { return decibels ((float) a.rms (0, (int) (from * sr), (int) ((to - from) * sr))); }

struct JungBassSuite final : Suite
{
    JungBassSuite() : Suite ("JungBass", "R34") {}

    void parameters()
    {
        section ("What each plug-in shows its host");
        int jungs = 0, basses = 0, shared = 0;
        for (const auto& info : jung::params::table())
        {
            const bool a = jung::params::isForHost (info, false), b = jung::params::isForHost (info, true);
            jungs += a; basses += b; shared += a && b;
            check (a || b, info.id + " belongs to one");
        }
        same (jungs, 24 + jung::numVoices * 48 + 37, "Jung: its own");
        same (basses, 35 + 9, "JungBass: the bass's sound (without Latch and the wheel's switch) and how it is played");
        same (shared, 35, "both: the bass's sound");
    }

    void presets()
    {
        section ("Its presets are Jung's bass kits, each once, as Jung has them, not \"(edited)\"; no drum sample loaded");
        TestJung jung, bass (true);
        const auto& kits = jung::bassKitsByCategory();
        same (bass.engine.numPrograms(), (int) kits.size(), "one for each bass kit");
        same (bass.engine.getBassKitId(), std::string (kits.front()->id), "a new one plays the first");
        same (kits.size(), jung::factoryBassKits().size(), "all of them");
        std::string order;
        for (const auto* k : kits)
        {
            const std::string c = jung::bassCategory (*k);
            if (order.size() < c.size() || order.substr (order.size() - c.size()) != c) order += (order.empty() ? "" : " ") + c;
            if (std::string (k->id) == "bass-upright-jazz") same (c, std::string ("Upright"));
            if (std::string (k->id) == "bass-spector" || std::string (k->id) == "bass-precision-fingers") same (c, std::string ("Fretted"));
            if (std::string (k->id) == "bass-fretless-flats-steady") same (c, std::string ("Fretless"));
            if (std::string (k->id) == "bass-reese") same (c, std::string ("Synth"));
        }
        same (order, std::string ("Fretted Fretless Upright Synth"), "in four groups");
        std::set<std::string> names;
        for (int i = (int) kits.size() - 1; i >= 0; --i)
        {
            const std::string name = kits[(size_t) i]->name;
            same (bass.engine.programName (i), name);
            check (names.insert (name).second, name + " once");
            jung.engine.applyBassKit (kits[(size_t) i]->id);
            bass.engine.selectProgram (i);
            same (bass.engine.currentProgram(), i, name);
            for (const auto& info : jung::params::table())
                if (jung::params::isBassParam (info) && info.id != jung::id::bass::level)
                    same (bass.get (info.id), jung.get (info.id), name + ": " + info.id);
            const int level = jung::params::indexOf (jung::id::bass::level);
            near (bass.params.real (level), jung.params.real (level) + jung::jungBassTrim (kits[(size_t) i]->id), 0.01f, name + ": its level, evened out");
            near (bass.params.real (jung::params::indexOf (jung::id::masterVolume)), 0.0f, 0.001f, name + ": no MASTER of its own");
            same (bass.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), jung.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), name + ": its sample");
            same (bass.engine.getBassKitId(), std::string (kits[(size_t) i]->id), name + ": its id");
            check (! bass.engine.isBassKitEdited(), name + ": as Jung has it");
            for (int v = 0; v < jung::numVoices; ++v)
                check (bass.engine.getSamples().getForAudio (v) == nullptr, name + ": no drum in memory");
        }
        same (bass.engine.programName ((int) kits.size()), std::string(), "none past the last");
        bass.set (jb::octave, 2.0f);
        bass.set (jb::wheel, 3.0f);
        bass.engine.selectProgram (1);
        same (bass.get (jb::octave), 2.0f, "a bass kit leaves how it is played");
        same (bass.get (jb::wheel), 3.0f, "and the wheel");
        bass.set (jung::id::bass::cutoff, 777.0f);
        bass.engine.selectProgram (1);
        near (bass.get (jung::id::bass::cutoff), 777.0f, 1.0f, "the host choosing the same one again resets nothing");
        TestJung again (true);
        again.loadState (bass.saveState());
        same (again.get (jb::octave), 2.0f, "saved with the song");
        same (again.engine.currentProgram(), 1, "its bass kit");
        near (again.get (jung::id::bass::cutoff), 777.0f, 1.0f, "its sound");
    }

    void playing()
    {
        section ("Every key where a bass is written (E1, MIDI 40 = the low E, 41 Hz), as long as it is held; no pattern, no drum, no preset from any key");
        TestJung p (true);
        plain (p);
        const int preset = p.engine.currentPreset.load();
        for (int n : { 36, 40, 45, 48, 60, 72, 77, 84, 96 })
        {
            const auto a = play (p, { on (0.0, n), off (0.8, n) }, 1.2);
            p.tick();
            near ((float) pitchIn (a, 0.1, 0.7), (float) (n - 12), 0.06f, jung::window::NotesPanel::keyName (n));
            check (peak (a, 0, 2, 0.6, 0.79) > 0.05f, "sounds");
            check (peak (a, 0, 2, 1.0, 1.2) < 0.001f, "and ends with the key");
            same (p.engine.playingPattern.load(), -1, "no pattern");
        }
        same (p.engine.currentPreset.load(), preset, "no preset");
        for (int v = 0; v < jung::numVoices; ++v)
            same ((int) p.engine.voiceTriggers[(size_t) v].load(), 0, "no drum");
        p.set (jb::octave, -1.0f);
        near ((float) pitchIn (play (p, { on (0.0, 57) }, 0.8), 0.1, 0.7), 33.0f, 0.06f, "OCTAVE -1");
        p.set (jb::octave, 0.0f);
        const auto all = play (p, { on (0.0, 52), at (0.3, 0xb0, 123, 0) }, 0.8);
        check (peak (all, 0, 2, 0.6, 0.8) < 0.001f, "the host's all-notes-off");

        section ("A key over a held one: slides there and back, or two new notes");
        for (const bool slides : { true, false })
        {
            TestJung q (true);
            plain (q);
            q.set (jb::overlap, slides ? 0.0f : 1.0f);
            std::vector<jung::JungEngine::TriggerRecord> log;
            q.engine.testTriggerLog = &log;
            const auto a = play (q, { on (0.0, 52), on (0.4, 57), off (0.8, 57), off (1.2, 52) }, 1.6);
            q.engine.testTriggerLog = nullptr;
            same ((int) log.size(), 3, "E, A, back to E");
            if (log.size() == 3)
                for (size_t i = 0; i < 3; ++i)
                {
                    same (log[i].note, i == 1 ? 45 : 40, "note");
                    same (log[i].slice, i > 0 && slides ? 1 : 0, "slides");
                }
            near ((float) pitchIn (a, 0.5, 0.75), 45.0f, 0.06f, "A");
            near ((float) pitchIn (a, 0.9, 1.15), 40.0f, 0.06f, "E again");
            check (peak (a, 0, 2, 1.4, 1.6) < 0.001f, "silent when the last key is let go");
            // the key underneath let go first changes nothing
            check (peak (play (q, { on (0.0, 52), on (0.2, 57), off (0.4, 52) }, 0.8), 0, 2, 0.6, 0.8) > 0.05f, "the top key goes on");
        }

        section ("The transport: stopping it ends the note; starting it does not");
        {
            TestJung q (true);
            plain (q);
            Transport t;
            t.playing = false;
            q.transport = &t;
            t.sample = 48000 * 300;
            play (q, { on (0.0, 52) }, 0.3);
            t.playing = true;
            check (peak (play (q, {}, 0.4, 512, false), 0, 2, 0.2, 0.4) > 0.05f, "it goes on when the song starts");
            t.playing = false;
            check (peak (play (q, {}, 0.4, 512, false), 0, 2, 0.2, 0.4) < 0.001f, "and ends when it stops");
        }

        section ("The window's keys, and the name's click");
        p.engine.playNoteKey (53);
        near ((float) pitchIn (play (p, {}, 0.5), 0.05, 0.45), 41.0f, 0.06f, "a key clicked");
        same (p.engine.lastNoteKey.load(), 53);
        p.engine.previewVoice (jung::SampleManager::bassSlot);
        check (peak (play (p, {}, 0.4), 0, 2) > 0.05f, "the name");
    }

    void takes()
    {
        section ("Held takes / short takes");
        TestJung p (true);
        const auto lib = tempFolder ("JungBassTakes");
        std::vector<std::vector<float>> wav (1, std::vector<float> (96000));   // two E1s: a sine (short), a much quieter one (held)
        for (int n = 0; n < 96000; ++n)
            wav[0][(size_t) n] = (float) ((n < 48000 ? 0.8 : 0.1) * std::sin (tau * 41.2034 * (n % 48000) / 48000.0));
        writeTestWav (lib / "Bass/Pair.wav", wav, 48000.0);
        jung::platform::writeText (lib / "library.json", R"({ "version": 1, "samples": [ { "file": "Bass/Pair.wav", "slices": [0, 48000], "roots": [28, 28], "articulations": [0, 1] } ] })");
        EnvScope sampleDir ("JUNG_SAMPLE_DIR", lib);
        TestJung q (true);
        plain (q);
        q.set (jung::id::bass::mode, 1.0f);
        q.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, "factory:Bass/Pair");
        const double held = level (play (q, { on (0.0, 40) }, 0.5), 0.1, 0.4);
        q.set (jb::takes, 1.0f);
        const double shorter = level (play (q, { on (0.0, 40) }, 0.5), 0.1, 0.4);
        near ((float) (shorter - held), 18.06f, 0.6f, "the other take");
    }

    static double spread (const Audio& a, double from, double to)   // the pitch's range, in cents, from the rising zero crossings
    {
        double lo = 1.0e9, hi = -1.0e9, before = -1.0;
        for (int n = (int) (from * sr) + 1; n < (int) (to * sr); ++n)
        {
            const float x = a.at (0, n - 1), y = a.at (0, n);
            if (! (x < 0.0f && y >= 0.0f))
                continue;
            const double pos = n - 1 + (double) x / (x - y);
            if (before >= 0.0)
            {
                const double cents = -1200.0 * std::log2 (pos - before);
                lo = std::min (lo, cents);
                hi = std::max (hi, cents);
            }
            before = pos;
        }
        return hi - lo;
    }

    void expression()
    {
        section ("Aftertouch: vibrato, brightness, loudness; a key's own (poly, MPE) or the channel's; the mod wheel");
        auto fresh = [] (float vib, float bright, float loud, float wheelDoes, bool saw = false)
        {
            auto p = std::make_unique<TestJung> (true);
            plain (*p);
            p->set (jb::pressVib, vib); p->set (jb::pressBright, bright); p->set (jb::pressLoud, loud); p->set (jb::wheel, wheelDoes);
            if (saw) { p->set (jung::id::bass::wave, 2.0f); p->set (jung::id::bass::cutoff, 300.0f); }
            return p;
        };
        const auto poly = at (0.2, 0xa0, 69, 127), channel = at (0.2, 0xd0, 127, 0);
        check (spread (play (*fresh (1, 0, 0, 0), { on (0.0, 69) }, 1.2), 0.4, 1.2) < 1.0, "no pressure: a steady note");
        for (const auto& press : { poly, channel })
            near ((float) spread (play (*fresh (1, 0, 0, 0), { on (0.0, 69), press }, 1.2), 0.4, 1.2), 100.0f, 8.0f, "full pressure: 50 cents up and down");
        near ((float) spread (play (*fresh (0, 0, 0, 1), { on (0.0, 69), wheel (0.2, 127) }, 1.2), 0.4, 1.2), 100.0f, 8.0f, "so does the mod wheel");
        check (spread (play (*fresh (0, 0, 0, 0), { on (0.0, 69), poly, wheel (0.2, 127) }, 1.2), 0.4, 1.2) < 1.0, "both off");
        // MPE: pressure on another key's channel doesn't reach the sounding one
        check (spread (play (*fresh (1, 0, 0, 0), { on (0.0, 57, 100, 2), on (0.05, 69, 100, 3), at (0.2, 0xd1, 127, 0) }, 1.2), 0.5, 1.2) < 1.0, "MPE: the key underneath pressed");
        near ((float) spread (play (*fresh (1, 0, 0, 0), { on (0.0, 57, 100, 2), on (0.05, 69, 100, 3), at (0.2, 0xd2, 127, 0) }, 1.2), 0.5, 1.2), 100.0f, 8.0f, "MPE: the key that sounds");

        const auto quiet = play (*fresh (0, 0, 1, 0), { on (0.0, 69) }, 1.0), loud = play (*fresh (0, 0, 1, 0), { on (0.0, 69), poly }, 1.0);
        near ((float) (level (loud, 0.5, 1.0) - level (quiet, 0.5, 1.0)), 6.0f, 0.1f, "Loudness: 6 dB");
        auto highs = [] (const Audio& a)   // the first difference: how much treble
        {
            double d = 0.0, e = 0.0;
            for (int n = (int) (0.5 * sr); n < (int) sr; ++n) { d += std::pow (a.at (0, n) - a.at (0, n - 1), 2); e += std::pow (a.at (0, n), 2); }
            return d / e;
        };
        const auto dull = play (*fresh (0, 1, 0, 0, true), { on (0.0, 57) }, 1.0), bright = play (*fresh (0, 1, 0, 0, true), { on (0.0, 57), at (0.2, 0xa0, 57, 127) }, 1.0);
        check (highs (bright) > 4.0 * highs (dull), "Brightness");
        const auto let = play (*fresh (0, 0, 1, 0), { on (0.0, 69), poly, at (0.4, 0xa0, 69, 0) }, 1.0);
        near ((float) (level (let, 0.6, 1.0) - level (quiet, 0.6, 1.0)), 0.0f, 0.1f, "let up: as before");

        section ("The pitch wheel's range");
        auto p = fresh (0, 0, 0, 0);
        near ((float) pitchIn (play (*p, { on (0.0, 57), at (0.1, 0xe0, 127, 127) }, 0.8), 0.3, 0.7), 47.0f, 0.06f, "2 semitones to begin with");
        p->set (jb::bend, 6.0f);
        near ((float) pitchIn (play (*p, { on (0.0, 57), at (0.0, 0xe0, 0, 0) }, 0.8), 0.3, 0.7), 33.0f, 0.06f, "an octave down");
    }

    void duck()
    {
        section ("DUCK by the side chain: Kick hears only its lows, All everything; none = nothing");
        auto make = [] (float amount, float key)
        {
            auto p = std::make_unique<TestJung> (true);
            plain (*p);
            p->set (jung::id::bass::duck, amount);
            p->set (jb::duckKey, key);
            return p;
        };
        const Midis key { on (0.0, 69) };
        const auto lows = tone (60.0, 0.6, 0.5, 1.0, 1.5), highs = tone (4000.0, 0.6, 0.5, 1.0, 1.5), silence = Side ((size_t) (1.5 * sr));
        const auto bare = play (*make (0.5f, 0), key, 1.5);
        auto drop = [&] (const Audio& a, double from, double to) { return (float) (level (a, from, to) - level (bare, from, to)); };
        {
            auto p = make (0.5f, 0);
            const auto a = play (*p, key, 1.5, 512, true, &lows);
            near (drop (a, 0.6, 0.95), -10.0f, 0.6f, "a kick's lows at DUCK 50 %: 10 dB down");
            near (drop (a, 0.1, 0.45), 0.0f, 0.01f, "before it: untouched");
            near (drop (a, 1.35, 1.5), 0.0f, 0.3f, "back within a third of a second");
            check (level (a, 0.52, 0.53) < level (bare, 0.52, 0.53) - 5.0, "down within 20 ms");
        }
        near (drop (play (*make (1.0f, 0), key, 1.5, 512, true, &lows), 0.6, 0.95), -20.0f, 1.2f, "100 %: 20 dB");
        near (drop (play (*make (0.5f, 0), key, 1.5, 512, true, &highs), 0.6, 0.95), 0.0f, 0.1f, "Kick doesn't hear a hi-hat");
        near (drop (play (*make (0.5f, 1), key, 1.5, 512, true, &highs), 0.6, 0.95), -10.0f, 0.6f, "All does");
        check (buffersIdentical (play (*make (0.0f, 1), key, 1.5, 512, true, &lows), play (*make (0.0f, 1), key, 1.5)), "DUCK 0: nothing");
        check (buffersIdentical (play (*make (0.5f, 1), key, 1.5, 512, true, &silence), bare), "a silent side chain: nothing");
        {
            auto p = make (0.5f, 1);
            play (*p, key, 0.8, 512, true, &lows);
            check (p->engine.sideChainLevel.load() > 0.9f, "the light");
            play (*p, {}, 0.05, 512, false);
            check (p->engine.sideChainLevel.load() == 0.0f, "dark without a side chain");
        }
    }

    void together()
    {
        section ("The same sound at any block size, every bass kit clean");
        const Midis part { on (0.0, 52), at (0.1, 0xa0, 52, 90), wheel (0.15, 80), on (0.31, 59), at (0.4, 0xe0, 0, 90), off (0.5, 59), at (0.55, 0xd0, 60, 0), off (0.7, 52), on (0.8, 45, 60), off (1.1, 45) };
        const auto side = tone (55.0, 0.5, 0.2, 0.9, 1.4);
        auto render = [&] (int size)
        {
            TestJung p (true);
            p.set (jb::pressBright, 1.0f);
            p.set (jb::pressLoud, 1.0f);
            p.set (jung::id::bass::duck, 0.4f);
            return play (p, part, 1.4, size, true, &side);
        };
        const auto a = render (512), b = render (-1), c = render (64);
        check (buffersIdentical (a, b) && buffersIdentical (a, c), "sample for sample");
        float most = 0.0f;
        for (int i = 0; i < (int) jung::factoryBassKits().size(); ++i)
        {
            TestJung p (true);
            p.engine.selectProgram (i);
            const auto x = play (p, part, 1.4);
            most = std::max (most, peak (x, 0, 2));
            check (allFinite (x) && peak (x, 0, 2) < 1.0f && peak (x, 0, 2) > 0.005f, p.engine.programName (i) + ": peak " + std::to_string (peak (x, 0, 2)));
        }
        this->note ("the loudest bass kit's peak " + std::to_string (most));
    }

    void sharing()
    {
        section ("SHARE: a bass from JungBass opens in Jung and in JungBass; JungBass takes the bass of a kit and a preset");
        const auto tmp = tempFolder ("JungBassShare");
        EnvScope kits ("JUNG_USER_KIT_DIR", tmp / "Kits"), bassKits ("JUNG_USER_BASS_KIT_DIR", tmp / "Bass Kits"), grooves ("JUNG_USER_GROOVE_DIR", tmp / "Grooves");
        std::string error, report;
        TestJung a (true);
        a.set (jung::id::bass::cutoff, 777.0f);
        check (a.engine.exportBundle (tmp / "Mine.jung", false, error), error);
        TestJung b (true), j;
        check (b.engine.importBundle (tmp / "Mine.jung", report, error), error);
        near (b.get (jung::id::bass::cutoff), 777.0f, 1.0f, "in JungBass");
        const float kick = j.getVoice (0, jung::id::level);
        check (j.engine.importBundle (tmp / "Mine.jung", report, error), error);
        near (j.get (jung::id::bass::cutoff), 777.0f, 1.0f, "in Jung");
        same (j.getVoice (0, jung::id::level), kick, "its drums stay");
        same ((int) jung::listUserBassKits().size(), 2, "saved as user bass kits");
        j.set (jung::id::bass::cutoff, 555.0f);
        for (const bool preset : { false, true })
        {
            check (j.engine.exportBundle (tmp / "Whole.jung", preset, error), error);
            TestJung c (true);
            check (c.engine.importBundle (tmp / "Whole.jung", report, error), error);
            near (c.get (jung::id::bass::cutoff), 555.0f, 1.0f, preset ? "a preset's bass" : "a kit's bass");
        }
        check (jung::listUserKits().empty(), "no drum kit saved by JungBass");
    }

    static void shot (jung::kit::Component& c, const std::string& relativePath)
    {
        if (outputFolder().empty()) return;
        const auto file = outputFolder() / relativePath;
        std::error_code ec;
        fs::create_directories (file.parent_path(), ec);
        jung::kit::snapshot (c, file, 2.0f);
    }

    void window()
    {
        section ("The window: every control its host knows, all inside, nothing over anything else");
        TestJung p (true);
        p.prepare();
        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::BassWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, w.width, w.height });
        w.refreshNow();
        for (const auto& info : jung::params::table())
            same ((int) w.getBindings().count (info.id), jung::params::isForHost (info, true) ? 1 : 0, info.id);
        auto& keys = w.getNotesPanel();
        for (int n = keys.firstKey; n <= keys.lastKey; ++n)
        {
            const auto b = keys.keys().bounds (n);
            check (b.x >= -0.5f && b.getRight() <= keys.getWidth() + 0.5f, "inside");
            same (keys.keys().at ({ b.x + b.w * 0.5f, b.getBottom() - 3.0f }), n, "key");
        }

        section ("Its controls");
        keys.getOverlap().getButton (1).click();
        same (p.get (jb::overlap), 1.0f, "Starts a new note");
        keys.getTakes().getButton (1).click();
        same (p.get (jb::takes), 1.0f, "Short takes");
        keys.getOctave().step (1);
        same (p.get (jb::octave), 1.0f, "OCTAVE +");
        keys.getOctave().step (-1);
        keys.getPressure (1).button.click();
        check (p.get (jb::pressVib) == 1.0f && p.get (jb::pressBright) == 1.0f, "Vibrato and Brightness together");
        check (w.getBassPanel().getDuckKey() != nullptr, "Kick / All");
        if (auto* k = w.getBassPanel().getDuckKey()) { k->getButton (1).click(); same (p.get (jb::duckKey), 1.0f, "All"); k->getButton (0).click(); }

        section ("A key: played, lit, named; the light and the side chain's light");
        jung::kit::Mouse m;
        const auto b = keys.keys().bounds (45);
        m.position = { b.x + b.w * 0.5f, b.getBottom() - 3.0f };
        keys.mouseDown (m);
        play (p, {}, 0.05, 512, false);
        w.refreshNow();
        check (keys.isLit (45), "lit");
        same (w.getLastNoteText(), std::string ("A1   55 Hz"), "LAST NOTE");
        p.set (jung::id::bass::duck, 0.5f);
        const auto side = tone (60.0, 0.7, 0.0, 0.3, 0.3);
        play (p, { on (0.0, 52), on (0.0, 57) }, 0.3, 512, false, &side);
        w.refreshNow();
        check (w.getBassPanel().isDuckLit(), "the duck's light");
        shot (w, "jungbass_window.png");

        section ("BASS KIT: every kit of Jung's once, no preset; the same one again undoes changes");
        for (int i = 0; i < 6; ++i)   // (the menu's text follows every sixth look, 5 times a second)
            w.refreshNow();
        same ((int) w.getBassKitBox().getNumItems(), (int) (jung::factoryBassKits().size() + jung::listUserBassKits().size()), "nothing else in the menu");
        same (w.getBassKitBox().getText(), std::string (jung::bassKitsByCategory().front()->name) + " (edited)", "edited by the lines above");
        w.getBassKitBox().setSelectedId (1, true);
        check (! p.engine.isBassKitEdited(), "as it came");
        w.getBassKitBox().setSelectedId (2 + 1, true);
        same (p.engine.getBassKitId(), std::string (jung::bassKitsByCategory()[2]->id), "a bass kit from the menu");
        same (w.getBassKitBox().getText(), std::string (jung::bassKitsByCategory()[2]->name));

        section ("Its cards fit: the sample editor, IMPORT SAMPLES, SUGGEST EQ, About");
        w.getAboutCard().show();
        shot (w, "jungbass_about.png");
        w.getAboutCard().hide();
        w.getImportPanel().open();
        shot (w, "jungbass_import.png");
        w.getImportPanel().keyPressed ({ jung::kit::Key::escape });
        check (! w.getImportPanel().isVisible(), "Esc closes it");
    }

    void run() override
    {
        parameters();
        presets();
        playing();
        takes();
        expression();
        duck();
        together();
        sharing();
        window();
    }
};

// The bass kits as shipped, each about as loud as the others (the owner, 2026-12-30)
struct JungBassLevelsSuite final : Suite
{
    JungBassLevelsSuite() : Suite ("JungBass levels", "R35") {}

    void run() override
    {
        section ("Every bass kit within 1 dB of -21 LUFS on the same notes; none clips when played hard");
        const auto lib = tempFolder ("JungBassLevels");
        std::string log;
        jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR));
        EnvScope sampleDir ("JUNG_SAMPLE_DIR", lib);
        const auto phrase = [] (std::vector<int> keys, double step, double length, int velocity)
        {
            Midis m;
            for (size_t i = 0; i < keys.size(); ++i) { m.push_back (on (0.1 + (double) i * step, keys[i], velocity)); m.push_back (off (0.1 + (double) i * step + length, keys[i])); }
            return m;
        };
        const std::vector<int> low { 40, 43, 45, 47, 48, 45, 43, 40 }, mid { 50, 52, 53, 55, 57, 59, 60, 57 };
        for (int i = 0; i < (int) jung::bassKitsByCategory().size(); ++i)
        {
            TestJung p (true);
            p.engine.selectProgram (i);
            double sum = 0.0;
            for (const auto& keys : { low, mid })
                for (const bool held : { true, false })
                {
                    const auto a = play (p, phrase (keys, held ? 0.6 : 0.3, held ? 0.55 : 0.14, 100), held ? 5.2 : 2.8);
                    sum += tonecore::loudness ({ { a.channel (0), a.channel (0) + a.frames() }, { a.channel (1), a.channel (1) + a.frames() } }, sr) / 4.0;
                }
            near ((float) sum, -21.0f, 1.0f, p.engine.programName (i));
            const float hard = std::max (peak (play (p, phrase (low, 0.3, 0.25, 127), 2.8), 0, 2), peak (play (p, phrase (mid, 0.3, 0.25, 127), 2.8), 0, 2));
            check (hard < 1.0f, p.engine.programName (i) + " played hard: peak " + std::to_string (hard));
            this->note (p.engine.programName (i) + ": " + jung::text::fixed (sum, 1) + " LUFS, hard peak " + jung::text::fixed (hard, 2));
        }
    }
};

JungBassSuite jungBassSuite;
JungBassLevelsSuite jungBassLevelsSuite;
} // namespace
