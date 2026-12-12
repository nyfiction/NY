// makeasound -> SamplePlay (1.19.0): an instrument rendered from makeasound's MIDI events (MakeASound::MIDI::Event:
// note on / off, poly and channel aftertouch, the pitch wheel, CC 123 all notes off / CC 120 all sound off), beside
// JuceMidi.h for JUCE apps. Header-only, and it includes no makeasound header: `Events` is any range of objects with
// makeasound's event interface (sampleOffset, asNoteOn() ...), so SamplePlay itself stays free of both.
//
// The NoteEvents are exactly JuceMidi.h's for the same MIDI bytes (a test compares them in Chop): makeasound gives
// 0..1 / -1..1 floats computed its own way, so the original 7-bit and 14-bit values are recovered first (exact: each
// float is one of 128 / 16384) and turned into SamplePlay's values the same way as for JUCE: velocity = byte x (1 / 127),
// pressure = byte / 127, the wheel = (raw - 8192) / 8192 below the centre, / 8191 above.

#pragma once

#include "GeneralInstrument.h"
#include <algorithm>
#include <cmath>

namespace sampleplay
{
namespace makeasoundmidi
{
    inline int byteOf (float normalized) { return std::clamp ((int) std::lround (normalized * 127.0f), 0, 127); }
    inline int wheelOf (float bend) { return std::clamp ((int) std::lround (bend * 8192.0f) + 8192, 0, 16383); }

    // One makeasound event as a NoteEvent; false for anything SamplePlay doesn't play (CCs but 120 / 123, program ...)
    template <typename Event>
    bool toNoteEvent (const Event& m, NoteEvent& e)
    {
        if (const auto* on = m.asNoteOn())
        {
            e.type = NoteEvent::on;
            e.key = on->pitch;
            e.velocity = (float) byteOf (on->velocity) * (1.0f / 127.0f);
        }
        else if (const auto* off = m.asNoteOff())
        {
            e.type = NoteEvent::off;
            e.key = off->pitch;
        }
        else if (const auto* poly = m.asPolyAftertouch())        // a key's pressure
        {
            e.type = NoteEvent::pressure;
            e.key = poly->pitch;
            e.velocity = (float) byteOf (poly->pressure) / 127.0f;
        }
        else if (const auto* pressure = m.asChannelAftertouch())  // every held key (the caller may route MPE first)
        {
            e.type = NoteEvent::pressure;
            e.key = -1;
            e.velocity = (float) byteOf (pressure->pressure) / 127.0f;
        }
        else if (const auto* bend = m.asPitchBend())               // -1..1 (8192 = centre)
        {
            e.type = NoteEvent::bend;
            const int w = wheelOf (bend->value) - 8192;
            e.velocity = (float) w / (w < 0 ? 8192.0f : 8191.0f);
        }
        else if (const auto* cc = m.asControlChange(); cc != nullptr && (cc->controller == 123 || cc->controller == 120))
            e.type = NoteEvent::allOff;
        else
            return false;
        return true;
    }
}

// Adds `num` frames into out[c] + start (c < numOut); each event's sampleOffset counts from `start`.
template <typename Instrument, typename Events>
void render (Instrument& instrument, float* const* out, int numOut, int start, int num, const Events& midi)
{
    constexpr int maxEvents = 256;
    NoteEvent events[maxEvents];
    int count = 0, done = 0;
    float* at[64];
    numOut = std::min (numOut, 64);
    auto flush = [&] (int upTo)
    {
        for (int c = 0; c < numOut; ++c)
            at[c] = out[c] + start + done;
        for (int e = 0; e < count; ++e)
            events[e].offset -= done;
        instrument.render (at, numOut, upTo - done, events, count);
        count = 0;
        done = upTo;
    };
    for (const auto& m : midi)
    {
        NoteEvent e;
        if (! makeasoundmidi::toNoteEvent (m, e))
            continue;
        e.offset = std::clamp (m.sampleOffset, 0, num);
        if (count == maxEvents)
            flush (std::max (done, e.offset));
        events[count++] = e;
    }
    flush (num);
}
} // namespace sampleplay
