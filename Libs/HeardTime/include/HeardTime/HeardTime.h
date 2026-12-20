// HeardTime (DEV/Libs/HeardTime, 1.0.0, 2026-12-20): a plug-in panel's live displays move with the sound as it is heard.
//
// A music app hands a plug-in its audio before anyone hears it: the block waits in the app's own buffers, then in the
// sound device's. A display that draws the newest samples at once is early. Measured in Logic (48 kHz, blocks of 1024,
// a device buffer of 512, its output recorded with time stamps): a block's first sample reaches the device's output
// 54 ms after the plug-in has it, 2 x 1024 + 512 samples and the device's own latency; the same on tracks, buses and
// the main output. Logic tells Audio Units only the device's part (their PresentationLatency property: 11 ms of
// those 54), so the delay is worked out from the block's size and the device.
//
//   audio thread        clock.rendered (frames);                      // once per process call, the host's whole block
//   panel, each tick    const auto& shown = delay.push (readNow(), clock.ticksToWait (sampleRate, tickSeconds));
//                       // readNow(): every live value, read once per tick; draw `shown`
//
// Not covered: what the host adds after this track to line it up with slower tracks (its delay compensation): no
// plug-in is told. Nothing here touches the sound or its latency.
#pragma once
#include <algorithm>
#include <atomic>
#include <deque>
#include <utility>

namespace ny
{
// The sound device this process plays to (else the system's default output): its buffer, and its latency after that.
// 0 where unknown (not macOS). Message thread; asks the system.
struct OutputDevice { double bufferSeconds = 0.0, latencySeconds = 0.0; };
OutputDevice outputDevice();
// Whether the host is one that fills whole blocks two ahead of the device's own buffer (Logic, GarageBand, MainStage)
bool hostRendersAhead();

// How long after a block is processed its first sample is heard. hostAhead: as hostRendersAhead()
inline double heardAfterSeconds (int blockFrames, double sampleRate, OutputDevice device, bool hostAhead)
{
    if (blockFrames <= 0 || sampleRate <= 0.0) return 0.0;
    const double block = blockFrames / sampleRate;
    const double buffer = device.bufferSeconds > 0.0 ? device.bufferSeconds : block;
    // (a block larger than the device's buffer has to be ready before the device asks for its first part)
    const bool ahead = hostAhead || block > buffer * 1.01;
    return (ahead ? 2.0 * block : 0.0) + buffer + device.latencySeconds;
}

// Whole panel ticks to hold a reading back. A sound sits in the middle of its block on average and waits half a tick to
// be read; drawing and the screen take about 20 ms more.
inline int ticksToWait (double heardAfter, double blockSeconds, double tickSeconds)
{
    if (tickSeconds <= 0.0) return 0;
    const double early = std::min (heardAfter, 1.0) + 0.5 * blockSeconds - 0.5 * tickSeconds - 0.020;
    return std::max (0, (int) (early / tickSeconds + 0.5));
}

class HeardClock
{
public:
    // audio thread: the host's block, before any splitting
    void rendered (int frames) noexcept
    {
        int seen = largest.load (std::memory_order_relaxed);
        while (frames > seen && ! largest.compare_exchange_weak (seen, frames, std::memory_order_relaxed)) {}
    }
    // panel, once per tick. The largest block of the last second counts (a host may cut single blocks short); the
    // device is asked again once a second (the user may change it).
    int ticksToWait (double sampleRate, double tickSeconds)
    {
        sinceLook += tickSeconds;
        if (block == 0 || sinceLook >= 1.0)
        {
            sinceLook = 0.0;
            if (const int seen = largest.exchange (0, std::memory_order_relaxed); seen > 0) block = seen;
            ticks = block == 0 || sampleRate <= 0.0 ? 0
                  : ny::ticksToWait (heardAfterSeconds (block, sampleRate, outputDevice(), hostRendersAhead()),
                                     block / sampleRate, tickSeconds);
        }
        return ticks;
    }
private:
    std::atomic<int> largest { 0 };
    int block = 0, ticks = 0;
    double sinceLook = 0.0;
};

// The readings on their way to the display: push this tick's, get the one to show now
template <typename Reading>
class HeardDelay
{
public:
    const Reading& push (Reading now, int ticks)
    {
        waiting.push_back (std::move (now));
        while ((int) waiting.size() > std::max (0, ticks) + 1) waiting.pop_front();
        return waiting.front();
    }
private:
    std::deque<Reading> waiting;
};
} // namespace ny
