// Plays a stretch of a recording as it is (Sample Cutter's note preview: the Play buttons, Space), at the host rate.
//
// 1 ms fade-in, 5 ms fade-out (of the recording's frames); output channel c plays the recording's channel c (the last
// one repeated); a single output channel gets a stereo recording folded to (L + R) / 2. At the recording's own rate the
// frames are copied as they are; at another host rate they are read band-limited (Sinc.h; 4-point Hermite before 1.21.0).
// Threads as GeneralInstrument: setRecording / play / stop from any non-audio thread, render on the audio thread.
// 1.20.0: stopping, or playing another stretch while one plays, fades the sounding one out over 10 ms (it was cut off
// at once: a click) while the new one starts; a stretch played to its end is as before, sample for sample.

#pragma once

#include <atomic>
#include <memory>
#include <vector>

namespace sampleplay
{
struct Recording
{
    std::vector<const float*> channels;   // numFrames floats each
    int numFrames = 0;
    double rate = 48000.0;
    std::shared_ptr<const void> owner;    // keeps the audio alive
};

class RegionPlayer
{
public:
    void prepare (double hostRate);
    void setRecording (std::shared_ptr<const Recording>);   // stops playing
    void releaseRetired();
    void play (int fromFrame, int toFrame);
    void stop();   // fades out over 10 ms (isPlaying() is false at once)
    bool isPlaying() const { return playing.load(); }
    int position() const { return isPlaying() ? (int) pos.load() : -1; }   // the recording's frame
    void render (float* const* out, int numOut, int numFrames);            // adds; audio thread

private:
    struct Lock
    {
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
        bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
        void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
        void unlock() { flag.clear (std::memory_order_release); }
    };
    std::shared_ptr<const Recording> recording, pending, retired;
    std::atomic<bool> hasPending { false };
    Lock lock;
    struct Command { bool play = false; int start = 0, end = 0; };   // the newest play / stop (an older one is moot)
    struct Voice { bool on = false; int start = 0, end = 0; double pos = 0.0; int fadeLeft = -1, fadeLength = 1; };
    void renderVoice (Voice&, const Recording&, float* const* out, int numOut, int numFrames);
    void fadeOut (Voice&);
    Command command;                       // under `lock`
    std::atomic<int> commandSeq { 0 };
    int seenSeq = 0;                       // the audio thread's
    Voice voices[2];                       // the audio thread's: the current one, and one fading out
    int current = 0;
    std::atomic<double> host { 48000.0 }, pos { 0.0 };
    std::atomic<int> frames { 0 };
    std::atomic<bool> playing { false };
};
} // namespace sampleplay
