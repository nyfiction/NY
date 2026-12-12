// JUCE -> SamplePlay: an instrument rendered into a juce::AudioBuffer from a juce::MidiBuffer (note on / off, all notes
// off, all sound off; 1.13.0: the pitch wheel = NoteEvent::bend -1..1; 1.5.0: poly aftertouch = that key's pressure, channel pressure = every held key's). Works for any instrument with render (float* const* out, int numOut, int numFrames,
// const NoteEvent*, int numEvents) (the GeneralInstrument; Sample Cutter's bass keyboard). Header-only; the rest of
// SamplePlay has no JUCE.

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "GeneralInstrument.h"

namespace sampleplay
{
// Adds `num` frames into buffer[start ...]; `midi` timestamps are frame offsets from `start`.
template <typename Instrument>
void render (Instrument& instrument, juce::AudioBuffer<float>& buffer, int start, int num, const juce::MidiBuffer& midi)
{
    constexpr int maxEvents = 256;
    NoteEvent events[maxEvents];
    int count = 0, done = 0;
    float* out[64];
    const int numOut = std::min (buffer.getNumChannels(), 64);
    auto flush = [&] (int upTo)
    {
        for (int c = 0; c < numOut; ++c)
            out[c] = buffer.getWritePointer (c, start + done);
        for (int e = 0; e < count; ++e)
            events[e].offset -= done;
        instrument.render (out, numOut, upTo - done, events, count);
        count = 0;
        done = upTo;
    };
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        NoteEvent e;
        e.offset = std::clamp (m.samplePosition, 0, num);
        if (msg.isNoteOn())
        {
            e.type = NoteEvent::on;
            e.key = msg.getNoteNumber();
            e.velocity = msg.getFloatVelocity();
        }
        else if (msg.isNoteOff())
        {
            e.type = NoteEvent::off;
            e.key = msg.getNoteNumber();
        }
        else if (msg.isAftertouch())        // 1.5.0: a key's pressure (poly aftertouch)
        {
            e.type = NoteEvent::pressure;
            e.key = msg.getNoteNumber();
            e.velocity = (float) msg.getAfterTouchValue() / 127.0f;
        }
        else if (msg.isChannelPressure())   // every held key (the caller may route MPE first: see PerKeyPressure)
        {
            e.type = NoteEvent::pressure;
            e.key = -1;
            e.velocity = (float) msg.getChannelPressureValue() / 127.0f;
        }
        else if (msg.isPitchWheel())        // 1.13.0: -1..1 (8192 = centre)
        {
            e.type = NoteEvent::bend;
            const int w = msg.getPitchWheelValue() - 8192;
            e.velocity = (float) w / (w < 0 ? 8192.0f : 8191.0f);
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            e.type = NoteEvent::allOff;
        else
            continue;
        if (count == maxEvents)
            flush (std::max (done, e.offset));
        events[count++] = e;
    }
    flush (num);
}
} // namespace sampleplay
