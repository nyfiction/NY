// 1.11.0 (the owner): NOTES mode. Every key plays one drum by the General MIDI drum map with the keys Logic's own kits add; the
// bass rests; no key starts a pattern or loads a preset. Source/NoteKeys.h, NotesPanel.h.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Engine/PitchDetect.h"
#include "../../Source/Kits.h"
#include "../../Source/NoteKeys.h"
#include "../../Source/Presets.h"
#include "../../Source/ToneCheck.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;
namespace nk = jung::notekeys;

namespace
{
using Log = std::vector<jung::JungEngine::TriggerRecord>;
using Midis = std::vector<jung::MidiEvent>;   // offset = samples from the start

struct NotesModeSuite final : Suite
{
    NotesModeSuite() : Suite ("NOTES mode", "R33") {}

    static jung::MidiEvent at (double t, int b0, int b1, int b2) { return { (int) std::lround (t * sr), jung::MidiMessage3::make (b0, b1, b2) }; }
    static jung::MidiEvent on (double t, int note, int velocity = 100, int channel = 1) { return at (t, 0x90 | (channel - 1), note, velocity); }
    static jung::MidiEvent off (double t, int note, int channel = 1) { return at (t, 0x80 | (channel - 1), note, 0); }
    static jung::MidiEvent cc (double t, int number, int value) { return at (t, 0xb0, number, value); }

    static Audio play (TestJung& p, const Midis& events, double seconds, int blockSize = 512, bool prepare = true)
    {
        const int total = (int) (seconds * sr), channels = p.busEnabled (1) ? p.outputChannels() : 2;
        if (prepare) p.prepare (sr, 1024);
        Audio out (channels, total), block;
        std::mt19937 rng (77);
        for (int pos = 0; pos < total;)
        {
            const int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 1024u));
            Midi midi;
            for (const auto& e : events)
                if (e.offset >= pos && e.offset < pos + n)
                    midi.events.push_back ({ e.offset - pos, e.message });
            block.resize (channels, n);
            p.process (block, midi);
            if (p.transport != nullptr && p.transport->playing) p.transport->sample += n;
            for (int c = 0; c < channels; ++c) std::copy (block.channel (c), block.channel (c) + n, out.channel (c) + pos);
            pos += n;
        }
        return out;
    }

    static void notes (TestJung& p)
    {
        p.set (jung::id::playMode, 1.0f);
        p.engine.updateNoteMap();
    }

    static std::array<nk::Source, 8> kitOf (std::array<const char*, 8> names)
    {
        std::array<nk::Source, 8> s;
        for (size_t i = 0; i < 8; ++i)
            s[i] = { names[i][0] == 0 ? std::string() : std::string ("factory:X/") + names[i], i == 0 || i == 5 ? 0 : i == 1 || i == 4 ? 1 : 2 };
        return s;
    }

    void map()
    {
        const auto big = nk::drumsOf (kitOf ({ "Drum Kick Bold", "Drum Snare Bold", "Drum Hihat Closed Bold", "Drum Hihat Open Pedal Bold", "Drum Snare Ghost Bold",
                                               "Drum Tom Bold", "Drum Ride Bold", "Drum Tom Floor Bold" }));
        auto key = [&] (int n, bool shank = false) { return nk::standardKey (n, big, shank); };
        auto voice = [&] (int n) { return (int) key (n).voice; };
        section ("The map: General MIDI's drums on a full acoustic kit");
        for (auto [note, v] : { std::pair { 35, 0 }, { 36, 0 }, { 38, 1 }, { 42, 2 }, { 46, 3 }, { 44, 3 }, { 41, 7 }, { 43, 7 }, { 45, 5 }, { 47, 5 }, { 48, 5 }, { 50, 5 }, { 51, 6 }, { 59, 6 } })
        {
            same (voice (note), v, jung::window::NotesPanel::keyName (note) + " " + nk::nameOf (note).full);
            check (! key (note).has (nk::Key::standIn), "the kit's own");
        }
        same ((int) key (46).slice, 0, "open = the pair's first part");
        same ((int) key (44).slice, 1, "pedal = its second");
        check (key (41).tune < key (43).tune && key (45).tune < key (47).tune && key (47).tune < key (48).tune && key (48).tune < key (50).tune, "the toms rise with the keys");
        section ("What the kit hasn't got: its nearest drum, marked, or nothing");
        for (auto [note, v] : { std::pair { 37, 4 }, { 39, 1 }, { 40, 1 }, { 49, 6 }, { 57, 6 }, { 53, 6 }, { 55, 6 }, { 63, 5 } })
        {
            same (voice (note), v, nk::nameOf (note).full);
            check (key (note).has (nk::Key::standIn), "a stand-in");
        }
        for (int note : { 54, 56, 58, 67, 68, 70, 71 }) same (voice (note), -1, std::string (nk::nameOf (note).full) + ": silent");
        section ("Logic's keys");
        for (int n = 0; n < 28; ++n) same (voice (n), -1, "below E0: nothing");
        same ((int) key (32, false).voice, 1, "G#0 rimshot edge");
        same ((int) key (34, false).voice, 1, "A#0 snare edge: the snare itself (1.11.1: Logic's drummer plays ghost notes there and on D1 by turns)");
        same ((int) key (33, false).voice, 3, "A0 pedal");
        same ((int) key (31, false).voice, 3, "G0 foot splash");
        check (key (28, false).has (nk::Key::stopsVoice) && key (28, false).voice == 6, "E0 stops the crash");
        same ((int) key (44, true).voice, 2, "G#1 as Logic's shank: the closed hi-hat");
        same (std::string (nk::nameOf (41).full), std::string ("Low tom"));

        section ("Other kits: strengths, a crash, a kit without toms, breaks split into drums, synths");
        const auto adi = nk::drumsOf (kitOf ({ "Drum Kick Strengths A", "Drum Snare Strengths A", "Drum Hihat Strengths A", "Drum Hihat Open A", "Drum Snare Ghosts Rimshots A",
                                               "Drum Tom Low A", "Drum Ride A", "Drum Crash A" }));
        same (adi.crash, 7); same (adi.tomLow, 5); same (adi.tomHigh, -1); same (adi.hatClosed, 2);
        same ((int) nk::standardKey (49, adi, false).voice, 7, "a real crash");
        check (! nk::standardKey (49, adi, false).has (nk::Key::standIn), "no stand-in");
        same ((int) nk::standardKey (37, adi, false).voice, 4, "strokes on the rim among the ghosts: the side stick plays them");
        check (nk::standardKey (37, adi, false).slice == 2 && nk::standardKey (37, adi, false).has (nk::Key::rimTakes), "its takes in turn");
        same ((int) nk::standardKey (40, adi, false).voice, 1, "the rimshot: a whole snare, not a click on the rim (1.11.1)");
        same ((int) nk::standardKey (34, adi, false).voice, 1, "the snare's edge: the snare");
        same ((int) nk::standardKey (44, adi, false).voice, 2, "no pedal sound: the closed hi-hat");
        const auto push = nk::drumsOf (kitOf ({ "Drum Kick F", "Drum Snare F", "Drum Hihat Closed F", "Drum Hihat Open Pedal F", "Drum Snare Ghost F", "Drum Snare Roll F", "Drum Ride F",
                                                "Drum Break Hihat F 2" }));
        same (push.tomHigh, -1); same (push.snare, 1);
        same ((int) nk::standardKey (48, push, false).voice, 0, "no toms: the kick tuned up");
        for (int n = 24; n <= 82; ++n) check (nk::standardKey (n, push, false).voice != 7, "a break belongs to no key");
        const auto og = nk::drumsOf (kitOf ({ "Drum Kick J", "Drum Break X Snare", "Drum Break X Hats", "Drum Hihat Open Pedal J", "Drum Snare Ghost J", "Drum Snare J", "Drum Ride J", "Drum Break X Kick" }));
        same (og.kick, 0); same (og.snare, 1); same (og.hatClosed, 2);
        const auto synth = nk::drumsOf (kitOf ({ "", "", "", "", "", "", "", "" }));
        same (synth.kick, 0); same (synth.snare, 1); same (synth.hatClosed, 2); same (synth.hatOpen, 3); same (synth.ghost, 4); same (synth.tomHigh, 5); same (synth.ride, 6); same (synth.shaker, 7);
        check (synth.pedalZone, "a synth hat has its pedal");

        section ("Every kit: kick, snare, closed and open hi-hat and ride keys all play");
        for (const auto& k : jung::factoryKits())
        {
            std::array<nk::Source, 8> s;
            for (size_t v = 0; v < 8; ++v)
                s[v].sample = k.voices[v].sample == nullptr ? std::string() : std::string (k.voices[v].sample);
            const auto d = nk::drumsOf (s);
            for (int n : { 36, 38, 42, 46, 44, 51, 49, 41, 48 })
                check (nk::standardKey (n, d, false).voice >= 0, std::string (k.id) + ": " + nk::nameOf (n).full);
        }
    }

    static std::array<uint32_t, 8> hitsOf (TestJung& p)
    {
        std::array<uint32_t, 8> h {};
        for (size_t v = 0; v < 8; ++v) h[v] = p.engine.voiceTriggers[v].load();
        return h;
    }

    void engine()
    {
        section ("Each key one hit of its voice; its release does nothing; no pattern, no preset");
        TestJung p;
        p.engine.allowDeviceListening = false;
        p.setLayout (false);
        notes (p);
        const int preset = p.engine.currentPreset.load();
        for (int n = 35; n <= 82; ++n)
        {
            const auto before = hitsOf (p);
            play (p, { on (0.01, n), off (0.05, n) }, 0.1, 512, n == 35);
            p.tick();
            const auto after = hitsOf (p);
            const auto k = p.engine.noteKey (n);
            for (int v = 0; v < 8; ++v)
                same ((int) (after[(size_t) v] - before[(size_t) v]), v == k.voice ? 1 : 0, jung::window::NotesPanel::keyName (n) + ", voice " + std::to_string (v + 1));
            same (p.engine.playingPattern.load(), -1, "no pattern");
        }
        same (p.engine.currentPreset.load(), preset, "C3..B3 load no preset, though SWITCHING is on");
        same ((int) p.engine.noteKeyCount.load(), 48, "every key counted for the window");
        check (p.engine.noteKeysHeld[0].load() == 0 && p.engine.noteKeysHeld[1].load() == 0, "none held at the end");
        p.engine.setSecondKeyboard (true);
        play (p, { on (0.01, 62) }, 0.05);
        p.tick();
        same (p.engine.currentPreset.load(), preset, "nor with KBD 2 on");
        p.engine.setSecondKeyboard (false);

        section ("The bass rests: no key plays it, not even one still held from GROOVE; keys below E0 do nothing");
        p.engine.applyKit ("synth", true);
        p.engine.updateNoteMap();
        const auto bassNotes = p.engine.bassTriggers.load();
        for (int n = 20; n <= 82; ++n)
            play (p, { on (0.0, n), off (0.03, n) }, 0.05);
        same ((int) (p.engine.bassTriggers.load() - bassNotes), 0, "no bass note");
        for (int n : { 24, 27 })
        {
            const auto before = hitsOf (p);
            check (peak (play (p, { on (0.0, n) }, 0.2), 0, 2) < 1.0e-6f && hitsOf (p) == before, jung::window::NotesPanel::keyName (n) + ": silence");
        }
        p.set (jung::id::playMode, 0.0f);
        play (p, { on (0.0, 40) }, 0.6);
        check (p.engine.bassTriggers.load() > bassNotes, "in GROOVE the bass plays");
        p.set (jung::id::playMode, 1.0f);
        p.engine.updateNoteMap();
        play (p, {}, 1.0, 512, false);
        check (peak (play (p, { off (0.0, 40) }, 0.4, 512, false), 0, 2) < 1.0e-4f, "NOTES: it ends");
    }

    void hiHat()
    {
        section ("The mod wheel opens the closed hi-hat; closing it stops the ring");
        float openedBy = 1.0f;
        auto fresh = [&] (const Midis& events)   // a new Jung each time: nothing still rings from the last one
        {
            TestJung p;
            p.setLayout (false);
            p.engine.applyKit ("synth");
            p.set (jung::id::noteHat, openedBy);
            notes (p);
            return play (p, events, 0.8);
        };
        auto tail = [&] (int wheel, int key = 42) { return energy (fresh ({ cc (0.0, 1, wheel), on (0.01, key) }), 0, 0.12, 0.8); };
        const double closed = tail (0), half = tail (64), open = tail (127), openKey = tail (0, 46);
        check (closed < half && half < open, "the ring grows with the wheel");
        near ((float) (open / openKey), 1.0f, 1.0e-6f, "all the way up = the open hi-hat");
        const auto choked = fresh ({ cc (0.0, 1, 127), on (0.01, 42), cc (0.2, 1, 0) });
        check (energy (choked, 0, 0.23, 0.8) < 0.02 * energy (fresh ({ cc (0.0, 1, 127), on (0.01, 42) }), 0, 0.23, 0.8), "closed again: silent");
        check (energy (fresh ({ on (0.01, 46), on (0.2, 42) }), 0, 0.3, 0.8) < 0.05 * energy (fresh ({ on (0.01, 46) }), 0, 0.3, 0.8), "a closed hit cuts the open one");
        openedBy = 0.0f;
        near ((float) (tail (127) - closed), 0.0f, 1.0e-6f, "opened by nothing: the wheel does nothing");
        openedBy = 2.0f;
        auto pedal = [&] (int value) { return energy (fresh ({ cc (0.0, 4, value), on (0.01, 42) }), 0, 0.12, 0.8); };
        near ((float) (pedal (127) - closed), 0.0f, 1.0e-6f, "a foot pedal pressed down: closed");
        near ((float) (pedal (0) / openKey), 1.0f, 1.0e-6f, "let up: open");

        section ("A drum has one sound at a time: a cymbal, tom or snare fades away under its next hit, a kick or hi-hat is cut by it");
        for (const auto& [key, fade] : std::initializer_list<std::pair<int, double>> { { 51, 0.2 }, { 38, 0.05 }, { 48, 0.1 }, { 36, 0.0 }, { 42, 0.0 } })
        {   // a hard hit, then a very soft one
            TestJung a, b, c;
            for (auto* p : { &a, &b, &c }) { notes (*p); for (int v = 0; v < jung::numVoices; ++v) for (const char* slot : { "m1Amt", "m2Amt", "m3Amt", "m4Amt" }) p->setVoice (v, slot, 0.0f); }
            const auto both = play (a, { on (0.0, key, 120), on (0.02, key, 10) }, 0.6), first = play (b, { on (0.0, key, 120) }, 0.6), second = play (c, { on (0.02, key, 10) }, 0.6);
            auto differ = [&] (double from, double to, double was)   // from the soft hit + `was` x the hard one
            {
                double most = 0.0, sum = 0.0;
                for (int n = (int) (from * sr); n < (int) (to * sr); ++n)
                {
                    most = std::max (most, (double) std::abs (both.at (0, n) - was * first.at (0, n) - second.at (0, n)));
                    sum = std::max (sum, (double) std::abs (first.at (0, n)));
                }
                check (sum > 1.0e-6, "it still sounds");
                return most / sum;
            };
            const auto name = "key " + std::to_string (key);
            if (fade > 0.0)
            {
                check (differ (0.02 + 0.5 * fade, 0.02 + 0.5 * fade + 0.0005, 0.5) < 0.05, name + ": half gone halfway");
                check (differ (0.02, 0.022, 1.0) < 0.06, name + ": no jump at the new hit");
            }
            if (key == 42)   // (the closed hi-hat is over by then, and no two soft ones are the same sound: their levels)
            {
                check (peak (both, 0, 2, 0.026, 0.07) < 1.3f * peak (second, 0, 2, 0.026, 0.07), name + ": no louder than the new hit");
                continue;
            }
            const double left = differ (0.02 + fade + 0.006, 0.02 + fade + 0.05, 0.0);
            check (left < 0.01, name + ": then only the new hit sounds (" + std::to_string (left) + ")");
        }
        {   // a crash stop and a new kit's notes still silence every ringing hit
            TestJung a;
            notes (a);
            check (peak (play (a, { on (0.0, 51), on (0.1, 51), on (0.2, 51), on (0.3, 28) }, 0.8), 0, 2, 0.4, 0.8) < 1.0e-5f, "Stop crash: all of them");
        }

        section ("Stop crash");
        TestJung c;
        c.setLayout (false);
        c.engine.applyKit ("synth");
        notes (c);
        const double rung = energy (play (c, { on (0.0, 49) }, 0.8), 0, 0.2, 0.8);
        check (energy (play (c, { on (0.0, 49), on (0.15, 28) }, 0.8), 0, 0.2, 0.8) < 0.01 * rung, "E0 silences a ringing crash");
    }

    void keysOfOnesOwn()
    {
        section ("A key's own sound and tuning");
        TestJung p;
        p.setLayout (false);
        setupSampleVoice (p, "factory:Test/Sine_48k", 7);
        notes (p);
        p.engine.setNoteOverride (56, { 7, -1, 0 });
        near (0.5f * (float) crossingRate (play (p, { on (0.0, 56) }, 0.4), 0.05, 0.35), 440.0f, 3.0f, "the cowbell's key plays voice 8");
        p.engine.setNoteOverride (56, { 7, -1, 12 });
        near (0.5f * (float) crossingRate (play (p, { on (0.0, 56) }, 0.2), 0.02, 0.18), 880.0f, 6.0f, "an octave up");
        p.engine.setNoteOverride (58, { 7, -1, 0 });
        near (0.5f * (float) crossingRate (play (p, { on (0.0, 56), on (0.1, 58) }, 0.4), 0.12, 0.35), 440.0f, 3.0f, "the next key has its own tuning again");
        p.engine.setNoteOverride (38, { nk::silent, -1, 0 });
        check (peak (play (p, { on (0.0, 38) }, 0.2), 0, 2) < 1.0e-6f, "a key set to nothing");

        section ("Saved with the song; presets leave them; Standard keys forgets them");
        p.set (jung::id::noteShank, 1.0f);
        p.set (jung::id::noteHat, 2.0f);
        const auto song = p.saveState();
        TestJung q;
        q.loadState (song);
        same (q.get (jung::id::playMode), 1.0f, "NOTES");
        same (q.get (jung::id::noteShank), 1.0f, "Shank");
        same (q.engine.getNoteOverride (56).voice, 7, "a key's sound");
        same (q.engine.getNoteOverride (56).tune, 12, "its tuning");
        same (q.engine.getNoteOverride (38).voice, nk::silent, "a silent key");
        same ((int) q.engine.noteKey (56).voice, 7, "in the map at once");
        q.engine.applyPreset (1);
        same (q.get (jung::id::playMode), 1.0f, "a preset leaves NOTES");
        same (q.engine.getNoteOverride (56).voice, 7, "and the keys");
        check (! q.engine.isKitEdited(), "the kit isn't edited by them");
        q.engine.clearNoteOverrides();
        check (! q.engine.hasNoteOverrides() && q.engine.noteKey (38).voice >= 0, "Standard keys");
        TestJung fresh;
        same (fresh.get (jung::id::playMode), 0.0f, "a new Jung is in GROOVE");
        q.loadState (fresh.saveState());
        same (q.get (jung::id::playMode), 0.0f, "a GROOVE song brings GROOVE back");
    }

    void together()
    {
        section ("The same sound at any block size");
        const Midis part { on (0.0, 36), on (0.013, 42), cc (0.1, 1, 70), on (0.2, 42), on (0.31, 38, 60), on (0.4, 32), on (0.52, 45), on (0.6, 31 + 2), cc (0.7, 1, 0),
                           off (0.75, 33), on (0.8, 49), on (0.9, 60), at (0.95, 0xe0, 0, 96), off (1.0, 32), on (1.1, 48) };
        auto render = [&] (int size) { TestJung p; p.setLayout (false); p.engine.applyKit ("synth", true); notes (p); return play (p, part, 1.5, size); };
        const auto a = render (512), b = render (-1), c = render (64);
        check (buffersIdentical (a, b) && buffersIdentical (a, c), "sample for sample");
        check (peak (a, 0, 2) < 1.0f && allFinite (a), "clean");

        section ("Logic playing: still only the keys; changing the mode ends what the other one played");
        TestJung p;
        p.setLayout (false);
        Transport t;
        t.bpm = 120.0;
        p.transport = &t;
        play (p, { on (0.0, 72), on (0.0, 40) }, 1.0);
        check (p.engine.playingPattern.load() == 0, "a pattern plays in GROOVE");
        p.set (jung::id::playMode, 1.0f);
        p.engine.updateNoteMap();
        const auto hits = hitsOf (p);
        play (p, {}, 2.0, 512, false);
        same (p.engine.playingPattern.load(), -1, "NOTES: it ends");
        check (hitsOf (p) == hits, "no more hits");
        play (p, { off (0.0, 72), off (0.0, 40), on (0.1, 30) }, 0.3, 512, false);
        p.set (jung::id::playMode, 0.0f);
        const auto rest = play (p, {}, 2.0, 512, false);
        check (peak (rest, 0, 2, 1.0, 2.0) < 1.0e-3f, "back in GROOVE nothing hangs, not even a low key held meanwhile");
        play (p, { off (0.0, 30), on (0.1, 73) }, 1.0, 512, false);
        same (p.engine.playingPattern.load(), 1, "and patterns play again");

        section ("Aftertouch: each key's own reaches its voice, also from an MPE keyboard");
        for (const bool mpe : { false, true })
        {
            TestJung q;
            q.setLayout (false);
            setupSampleVoice (q, "factory:Test/Sine_48k", 1);
            setMod (q, 1, 0, jung::ModSource::aftertouch, jung::ModDest::pitch, 0.5f);   // full pressure: an octave
            notes (q);
            q.engine.setNoteOverride (38, { 1, -1, 0 });
            const auto press = mpe ? at (0.05, 0xd2, 127, 0) : at (0.05, 0xa2, 38, 127);
            near (0.5f * (float) crossingRate (play (q, { on (0.0, 38, 100, 3), press }, 0.24), 0.15, 0.24), 880.0f, 14.0f, mpe ? "MPE: channel pressure on the key's channel" : "poly aftertouch");
        }

        section ("SUGGEST EQ listens to patterns, also in NOTES");
        TestJung n;
        n.engine.applyKit ("synth", true);
        n.set (jung::id::playMode, 1.0f);
        auto listener = jung::tone::makeListener (n.saveState());
        const auto heard = jung::tone::render (listener->engine);
        same (listener->engine.getParams().real (jung::id::playMode), 0.0f, "its copy is in GROOVE");
        float most = 0.0f;
        for (const auto& ch : heard.bass) for (float x : ch) most = std::max (most, std::abs (x));
        check (most > 0.01f, "the bass line is heard");
    }

    void window()
    {
        section ("The window: GROOVE / NOTES");
        TestJung p;
        p.engine.allowDeviceListening = false;
        p.setLayout (false);
        p.prepare();
        jung::kit::setDesignScale (1.0f);
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
        auto& panel = w.getNotesPanel();
        check (! w.isShowingNotes() && w.getSequencer().isVisible() && w.getEndOnOneButton().isEnabled(), "GROOVE to begin with");
        w.showGrooveEditor (true);
        w.getModeButtons().getButton (1).click();
        w.refreshNow();
        same (p.get (jung::id::playMode), 1.0f, "a click on NOTES");
        check (w.isShowingNotes() && ! w.getSequencer().isVisible() && ! w.isShowingGrooveEditor(), "the keys in the patterns' place, the Groove editor closed");
        check (! w.getSwitchPresetButton().isEnabled() && ! w.getPresetKeysEditButton().isEnabled() && ! w.getKeyboardsButton().isEnabled(), "SWITCHING, Edit and KBD 2 disabled");
        check (w.getStandardKeysButton().isVisible(), "Standard keys");
        for (const char* pid : { jung::id::playMode, jung::id::noteHat, jung::id::noteShank })
            check (w.getBindings().count (pid) == 1, std::string (pid) + " has its control");

        section ("The keys: all there, none over another of its colour, a click plays and selects");
        for (int n = panel.firstKey; n <= panel.lastKey; ++n)
        {
            const auto b = panel.keyBounds (n);
            check (b.x >= -0.5f && b.getRight() <= panel.getWidth() + 0.5f && b.getBottom() <= panel.getHeight() + 0.5f, "inside");
            same (panel.keyAt ({ b.x + b.w * 0.5f, b.getBottom() - 3.0f }), n, panel.keyName (n));
        }
        const auto count = p.engine.voiceTriggers[2].load();
        const auto b = panel.keyBounds (42);
        jung::kit::Mouse m;
        m.position = { b.x + b.w * 0.5f, b.y + 5.0f };
        panel.mouseDown (m);
        play (p, {}, 0.05, 512, false);
        w.refreshNow();
        same (panel.getSelectedKey(), 42, "F#1 selected");
        same ((int) (p.engine.voiceTriggers[2].load() - count), 1, "and heard");
        check (panel.isLit (42), "and lit");

        section ("PLAYS and TUNE");
        panel.selectKey (56);
        panel.getPlays().setSelectedId (jung::window::NotesPanel::itemFor (6, -1), true);
        same ((int) p.engine.noteKey (56).voice, 6, "the cowbell's key plays the ride");
        panel.getTuneButton (true).click();
        panel.getTuneButton (true).click();
        same (p.engine.getNoteOverride (56).tune, 2, "+ + ");
        panel.getPlays().setSelectedId (2, true);
        same ((int) p.engine.noteKey (56).voice, -1, "Nothing");
        w.getStandardKeysButton().click();
        check (! p.engine.hasNoteOverrides(), "Standard keys");
        same (panel.getPlays().getSelectedId(), 1, "shown");
        same (panel.firstKey, 28, "the keys begin at E0");
        panel.getShank().getButton (1).click();
        p.tick();
        same ((int) p.engine.noteKey (44).voice, 2, "Shank");

        section ("Back to GROOVE");
        w.getModeButtons().getButton (0).click();
        w.refreshNow();
        check (! w.isShowingNotes() && w.getSequencer().isVisible() && w.getSwitchPresetButton().isEnabled() && w.getKeyboardsButton().isEnabled(), "everything as before");

        section ("A second Jung window opened in NOTES; SHOWOFF 2 plays along");
        p.set (jung::id::playMode, 1.0f);
        jung::window::JungWindow again (p.engine, edits);
        again.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        again.refreshNow();
        check (again.isShowingNotes(), "opens in NOTES");
        play (p, { on (0.0, 38), on (0.0, 30) }, 0.05, 512, false);
        again.refreshNow();
        const auto stage = again.showoffStageInput();
        check (stage.drums && ! stage.bass, "the drummer moves while keys are played, the bassist rests");
    }

    void run() override
    {
        map();
        engine();
        hiHat();
        keysOfOnesOwn();
        together();
        window();
    }
};

NotesModeSuite notesModeSuite;
} // namespace
