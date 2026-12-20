// Mug Synth's voice handling (1.3.0, step 3 of the move off JUCE; before it JUCE's Synthesiser did this part):
// which voice plays which note, the block cut at each MIDI event so every note starts on its own sample, the sustain
// pedal, all-notes-off, the pitch wheel, and per-key pressure from the shared PerKeyPressure library
// (DEV/Libs/PerKeyPressure, read-only from this project).
//
// Every MIDI event passes through perkey::KeyRouter first, in time order, so note-ons, note-offs and pressure stay
// correctly interleaved within a block.
//
//   poly aftertouch (An)            -> that key's pressure
//   channel pressure (Dn), 1 key    -> that key's pressure (MPE: each key on its own channel;
//     held on the channel              also a plain keyboard with one key down)
//   channel pressure, 2+ keys held  -> shared pressure for every key held on that channel
//   channel pressure, no key held   -> remembered; notes started later on that channel begin with it
//
// The library decides WHOSE pressure it is; what pressure DOES (filter, vibrato, loudness, drive, L/R spread) stays
// in MugVoice.
//
// Choosing a voice for a new note (POLY / LOW MONO):
//   - the same key still sounding on the same channel is released first (a repeated note never doubles up);
//   - a silent voice if there is one (the first in order);
//   - otherwise a voice is taken over: the one whose note started longest ago among those already released (their key
//     is up and the pedal isn't holding them), else among those the pedal holds, else among the keys still held,
//     never the lowest held key (the bass note of a chord survives). The taken voice fades out in ~3 ms (no click).

#pragma once

#include "Voice.h"
#include "PerKeyPressure.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace mug
{
// One short MIDI message at a sample position within the block (channel messages only: up to 3 bytes).
struct MidiEvent
{
    int offset = 0;
    uint8_t data[3] {};
    int size = 0;
};

class Polyphony
{
public:
    Polyphony (Globals& g, const Settings& settings, int numVoices) : globals (g)
    {
        for (int i = 0; i < numVoices; ++i)
            voices.push_back (std::make_unique<MugVoice> (settings, globals, 0x9E3779B9u * (uint32_t) (i + 1)));
    }

    void setSampleRate (double rate)
    {
        for (auto& v : voices) v->setSampleRate (rate);
    }

    // Before playing: nothing held, no pressure, no bend, no pedal.
    void reset()
    {
        router.reset();
        globals.sharedPressure.fill (0.0f);
        globals.bend.fill (0.0f);
        globals.lastBend = 0.0f;
        pedalDown.fill (false);
        numHeld = 0;
        keysDown.fill (0);
        globals.scale = {};
        globals.scaleMask = globals.scale.mask();
        globals.chordMask = scales::defaultChord;
    }

    int numVoices() const { return (int) voices.size(); }
    MugVoice& voice (int i) { return *voices[(size_t) i]; }
    const MugVoice& voice (int i) const { return *voices[(size_t) i]; }

    // Smoothed pressure of the key-down voice playing `note` (any channel), or -1 if none. For tests.
    float pressureForNote (int note) const
    {
        for (const auto& v : voices)
            if (v->isActive() && v->keyDown() && v->note() == note)
                return v->getPressure();
        return -1.0f;
    }

    // Adds numSamples of every voice to outL / outR, handling each event (in time order) on its own sample.
    void render (float* outL, float* outR, int numSamples, const MidiEvent* events, int numEvents)
    {
        int pos = 0;
        for (int e = 0; e < numEvents; ++e)
        {
            const int at = std::clamp (events[e].offset, pos, numSamples);
            if (at > pos)
            {
                renderVoices (outL, outR, pos, at - pos);
                pos = at;
            }
            handle (events[e]);
        }
        if (pos < numSamples)
            renderVoices (outL, outR, pos, numSamples - pos);
    }

private:
    void renderVoices (float* outL, float* outR, int start, int n)
    {
        for (auto& v : voices)
            v->render (outL, outR, start, n);
    }

    void handle (const MidiEvent& m)
    {
        if (m.size < 1)
            return;
        const int kind = m.data[0] & 0xF0;
        const int ch = (m.data[0] & 0x0F) + 1;   // 1..16
        const int d1 = m.size > 1 ? m.data[1] : 0, d2 = m.size > 2 ? m.data[2] : 0;

        switch (kind)
        {
            case 0x90:
                if (d2 > 0)
                {
                    router.noteOn (ch, d1);
                    keyChord (ch, d1, true);
                    noteOn (ch, d1, (float) d2 / 127.0f);
                    return;
                }
                [[fallthrough]];   // a note-on with velocity 0 is a note-off
            case 0x80:
                router.noteOff (ch, d1);
                keyChord (ch, d1, false);
                noteOff (ch, d1, true);
                return;

            case 0xB0:
                if (d1 == 64)                      // sustain pedal
                    setPedal (ch, d2 >= 64);
                else if (d1 == 120 || d1 == 123)   // all sound off / all notes off: that channel, with their releases
                    allNotesOff (ch);
                return;

            case 0xA0:   // poly aftertouch
            case 0xD0:   // channel pressure
            {
                const auto e = kind == 0xA0 ? router.polyPressure (ch, d1, d2) : router.channelPressure (ch, d1);
                using Kind = perkey::KeyRouter::Event::Kind;
                const float value = (float) e.value / 127.0f;
                if (e.kind == Kind::keyPressure)
                {
                    for (auto& v : voices)   // the held key's voice(s) only, not release tails
                        if (v->isActive() && v->keyDown() && v->note() == e.note && v->channel() == e.channel)
                            v->setPressure (value);
                }
                else if (e.kind == Kind::sharedPressure)
                {
                    globals.sharedPressure[(size_t) e.channel] = value;
                    for (auto& v : voices)   // every key held on that channel
                        if (v->isActive() && v->keyDown() && v->channel() == e.channel)
                            v->setPressure (value);
                }
                return;
            }

            case 0xE0:
            {
                // Pitch wheel (0.15.0), MPE-style: channel 1's wheel bends every note, another channel's bend only
                // that channel's notes (voices read Globals::bend).
                const float b = std::clamp ((float) ((d1 | (d2 << 7)) - 8192) / 8192.0f, -1.0f, 1.0f);
                globals.bend[(size_t) ch] = b;
                globals.lastBend = b;
                return;
            }

            default:
                return;   // controllers 1 and 9 are read by the engine; nothing else is used
        }
    }

    // 1.4.15: the keys held down (one bit per MIDI channel), and the scale of the last chord: whenever a key goes
    // down while 3 or more different notes (pitch classes) are held, the pitch wheel's SCALE mode takes the chord's
    // scale (Scales.h) and its ARP mode the chord's notes. Released keys and the sustain pedal don't count: the scale stays until the next chord.
    void keyChord (int channel, int note, bool down)
    {
        auto& k = keysDown[(size_t) (note & 127)];
        k = (uint16_t) (down ? (k | (1u << (channel - 1))) : (k & ~(1u << (channel - 1))));
        if (! down)
            return;
        uint16_t pcs = 0;
        int bass = -1;
        for (int n = 0; n < 128; ++n)
            if (keysDown[(size_t) n] != 0)
            {
                pcs = (uint16_t) (pcs | (1u << (n % 12)));
                if (bass < 0) bass = n % 12;
            }
        int count = 0;
        for (int pc = 0; pc < 12; ++pc)
            count += (pcs >> pc) & 1;
        if (count < 3)
            return;
        globals.scale = scales::detect (pcs, bass);
        globals.scaleMask = globals.scale.mask();
        globals.chordMask = pcs;
    }

    // VOICE MODE (0.21.0):
    //   POLY:     each note its own voice (see the top of this file).
    //   MONO:     one voice (voice 0); a new note re-starts it without a click (contours from their current level,
    //             glide from the current pitch); releasing the newest note returns to the most recent key still held.
    //   LEGATO:   the same, but while a key is held the contours are not re-started: overlapping notes only slide.
    //   LOW MONO: polyphonic, but only the lowest held note plays the 32' / 16' oscillators' low end.
    void noteOn (int channel, int note, float velocity)
    {
        const int mode = voiceMode();
        if (mode == 1 || mode == 2)
        {
            removeHeld (channel, note);
            if (numHeld < (int) held.size())
                held[(size_t) numHeld++] = { channel, note, velocity };
            playMono (channel, note, velocity, mode == 2);
            return;
        }

        for (auto& v : voices)   // the same key still sounding: release it first
            if (v->isActive() && v->note() == note && v->channel() == channel)
            {
                v->setKeyDown (false);
                v->pedalHeld = false;
                v->end (true);
            }
        startVoice (pickVoice(), channel, note, velocity);
        updateLowOwner (mode);
    }

    void noteOff (int channel, int note, bool withRelease)
    {
        const int mode = voiceMode();
        if (mode == 1 || mode == 2)
        {
            removeHeld (channel, note);
            auto& v = *voices[0];
            if (v.isActive() && v.note() == note && v.channel() == channel && numHeld > 0 && withRelease)
            {
                const auto& back = held[(size_t) (numHeld - 1)];   // back to the newest key still held
                playMono (back.channel, back.note, back.velocity, mode == 2);
                return;
            }
            if (! withRelease)
                numHeld = 0;   // a hard stop forgets every held key
        }
        for (auto& v : voices)
            if (v->isActive() && v->keyDown() && v->note() == note && v->channel() == channel)
            {
                v->setKeyDown (false);
                if (withRelease && pedalIsDown())
                    v->pedalHeld = true;            // keeps sounding until the pedal goes up
                else
                    v->end (withRelease);
            }
        updateLowOwner (mode);
    }

    // Sustain pedal (CC 64), one pedal for the whole instrument (1.4.6): a pedal on ANY channel holds every note,
    // whatever channel it plays on. Why: in MPE / "all channels" mode a host spreads the notes over channels 2..16 while
    // the keyboard's pedal arrives on channel 1, so a per-channel pedal (until 1.4.5) held nothing there (the pitch
    // wheel had the same problem, 0.15.0). Each channel's state is kept, and the notes are let go once no channel's
    // pedal is down any more.
    bool pedalIsDown() const
    {
        for (bool d : pedalDown)
            if (d)
                return true;
        return false;
    }

    void releasePedalNotes()
    {
        for (auto& v : voices)
            if (v->pedalHeld)
            {
                v->pedalHeld = false;
                if (v->isActive() && ! v->keyDown())
                    v->end (true);
            }
        updateLowOwner (voiceMode());
    }

    void setPedal (int channel, bool down)
    {
        pedalDown[(size_t) channel] = down;
        if (! down && ! pedalIsDown())
            releasePedalNotes();
    }

    void allNotesOff (int channel)
    {
        for (auto& k : keysDown)
            k = (uint16_t) (k & ~(1u << (channel - 1)));
        for (int n = 0; n < 128; ++n)   // forget that channel's keys only
        {
            router.noteOff (channel, n);
            removeHeld (channel, n);    // and the MONO / LEGATO key stack's
        }
        pedalDown[(size_t) channel] = false;
        for (auto& v : voices)
            if (v->isActive() && v->channel() == channel)
            {
                v->setKeyDown (false);
                v->pedalHeld = false;
                v->end (true);
            }
        if (! pedalIsDown())
            releasePedalNotes();   // that was the last pedal down: other channels' held notes go too
        else
            updateLowOwner (voiceMode());
    }

    // A silent voice, or one to take over (see the top of this file).
    MugVoice* pickVoice()
    {
        for (auto& v : voices)
            if (! v->isActive())
                return v.get();

        MugVoice* lowestHeld = nullptr;
        for (auto& v : voices)
            if (v->keyDown() && (lowestHeld == nullptr || v->note() < lowestHeld->note()))
                lowestHeld = v.get();

        auto oldest = [this] (auto accept) -> MugVoice*
        {
            MugVoice* best = nullptr;
            for (auto& v : voices)
                if (accept (*v) && (best == nullptr || v->getStartOrder() < best->getStartOrder()))
                    best = v.get();
            return best;
        };
        if (auto* v = oldest ([] (const MugVoice& x) { return ! x.keyDown() && ! x.pedalHeld; })) return v;
        if (auto* v = oldest ([] (const MugVoice& x) { return ! x.keyDown() && x.pedalHeld; }))   return v;
        if (auto* v = oldest ([lowestHeld] (const MugVoice& x) { return &x != lowestHeld; }))       return v;
        return voices[0].get();
    }

    // A voice still sounding is stopped at once (it fades in ~3 ms) unless MONO / LEGATO marked it for a soft re-start.
    void startVoice (MugVoice* v, int channel, int note, float velocity)
    {
        if (v->isActive())
            v->end (false);
        v->setKeyDown (true);
        v->pedalHeld = false;
        v->begin (note, velocity, channel);
    }

    struct HeldKey { int channel = 0, note = -1; float velocity = 0; };
    std::array<HeldKey, 128> held {};   // MONO / LEGATO key stack, oldest first (no allocation)
    int numHeld = 0;

    int voiceMode() const { return voices.empty() ? 0 : voices[0]->getSettings().voiceMode; }

    void removeHeld (int channel, int note)
    {
        int w = 0;
        for (int r = 0; r < numHeld; ++r)
            if (! (held[(size_t) r].channel == channel && held[(size_t) r].note == note))
                held[(size_t) w++] = held[(size_t) r];
        numHeld = w;
    }

    // Voice 0 plays every note in MONO / LEGATO. If it is still sounding (a held note or a release tail), it is
    // re-started softly instead of cut; LEGATO keeps its contours while a key is down.
    void playMono (int channel, int note, float velocity, bool legato)
    {
        auto* v = voices[0].get();
        if (v->isActive())
            v->prepareRetrigger (legato && v->keyDown());
        startVoice (v, channel, note, velocity);
    }

    // LOW MONO: the owner of the low oscillators is the LOWEST key-down voice (low-note priority, since 0.22.0), the
    // newest of them on a tie; with no key down, the newest sounding voice (its release tail). So a held bass / drone
    // note keeps its low end under anything played above it, a chord gives it to its lowest note, and a lower note
    // takes it over. Outside LOW MONO every voice owns them.
    void updateLowOwner (int mode)
    {
        MugVoice* owner = nullptr;
        if (mode == 3)
        {
            for (bool keyDownOnly : { true, false })
            {
                for (auto& vp : voices)
                {
                    auto* v = vp.get();
                    if (v->isActive() && (! keyDownOnly || v->keyDown()))
                    {
                        const bool better = owner == nullptr
                            || (keyDownOnly && v->note() < owner->note())
                            || ((! keyDownOnly || v->note() == owner->note()) && v->getStartOrder() > owner->getStartOrder());
                        if (better)
                            owner = v;
                    }
                }
                if (owner != nullptr)
                    break;
            }
        }
        for (auto& v : voices)
            v->setLowOwner (mode != 3 || v.get() == owner);
    }

    Globals& globals;
    std::vector<std::unique_ptr<MugVoice>> voices;
    perkey::KeyRouter router;
    std::array<bool, 17> pedalDown {};   // per MIDI channel 1..16
    std::array<uint16_t, 128> keysDown {};   // 1.4.15: per key, a bit per MIDI channel holding it down
};

} // namespace mug
