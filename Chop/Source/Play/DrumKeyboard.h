// Chop's MIDI keyboard on SamplePlay's drum instrument (0.17.0): ONE of Jung's drum voices, played from keys.
//
// The takes are the voice's slices, in recording order (the included notes, processed as the General instrument's:
// tuned, levelled): key C2 (36) plays the first take, C#2 the second... (keys wrap around the takes). Like Jung's drum
// voice: one hit at a time (a new key's hit takes over, the old one fading out in 3 ms), each hit plays to its end
// (letting go of the key doesn't stop it; all notes off chokes it, 5 ms); Jung's default drum settings (velocity
// sensitivity 0.7, no attack, the whole take); no processing. A stereo take plays in stereo; one output channel gets
// (L + R) / 2.
//
// Threads: setSample from the message thread (or a worker); render on the audio thread; a new sample handed over through
// a try-lock; the old one freed by releaseRetired.

#pragma once

#include "../Core.h"
#include <SamplePlay/SamplePlay.h>
#include <SamplePlay/FromSampleCore.h>
#include <array>
#include <atomic>
#include <memory>

namespace sc
{
// The drum voice's sample: the takes in recording order, as one buffer with markers (+ each slice's analysis note).
struct PreparedDrums
{
    std::vector<std::vector<float>> channels;
    sampleplay::DrumSample sample;
    std::vector<int> noteIndex;   // per slice
};
std::shared_ptr<const PreparedDrums> drumSampleOf (const ZoneSet& takes);

class DrumKeyboard
{
public:
    static constexpr int firstKey = 36;   // C2: the first take
    DrumKeyboard();
    void prepare (double hostRate);
    void setSample (std::shared_ptr<const PreparedDrums>);
    void releaseRetired();
    bool hasZones() const { return ready.load(); }
    void render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents);
    int playingNote() const { return playing.load(); }

private:
    struct Lock
    {
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
        bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
        void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
        void unlock() { flag.clear (std::memory_order_release); }
    };
    void renderDrum (float* const* out, int numOut, int from, int numFrames);

    sampleplay::DrumInstrument drum;
    sampleplay::DrumPlaySettings settings;
    std::shared_ptr<const PreparedDrums> sample, pending, retired;
    Lock lock;
    std::atomic<bool> hasPending { false }, ready { false };
    std::atomic<double> hostRate { 48000.0 };
    double preparedRate = 0.0;
    std::atomic<int> playing { -1 };
    int lastSlice = -1;
    int64_t song = 0;
    std::array<float, 1024> left {}, right {};
};
} // namespace sc
