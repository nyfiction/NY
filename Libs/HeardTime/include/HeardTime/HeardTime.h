// HeardTime (DEV/Libs/HeardTime, 1.2.0 (VST3: the host's figure too), 2026-12-20): a plug-in panel's live displays move with the sound as it is heard.
//
// A music app hands a plug-in its audio before anyone hears it, for two reasons: the blocks wait in the app's and the
// sound device's buffers, and the app holds every track back to line it up with those whose plug-ins are slower (delay
// compensation: 0.3 s in a song with one slow plug-in somewhere). The host tells an Audio Unit about the
// second and the device (its PresentationLatency property); Logic leaves out its own two blocks. Measured in Logic
// (blocks of 1024, its output recorded with time stamps): 54 ms where it said 11, 352 ms where it said 302.
//
//   the plug-in         is a ny::HostLatencyTarget: hostLatency (s) -> clock.hostSays (s)   (HostLatency.h, and
//                       cmake/HostLatency.cmake: makeasound does not pass the property on by itself)
//   audio thread        clock.rendered (frames);                  // once per process call, the host's whole block
//   panel, each tick    const auto& shown = delay.push (readNow(), clock.secondsToWait (sampleRate, tickSeconds));
//                       // readNow(): every live value, read once per tick; draw `shown`
//
// Nothing here touches the sound or its latency.
#pragma once
#include "HeardTime/HostLatency.h"
#include <algorithm>
#include <atomic>
#include <chrono>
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

// How long after a block is processed its first sample is heard. hostAhead: as hostRendersAhead(); hostSays: the
// host's own figure (below 0: it gave none)
inline double heardAfterSeconds (int blockFrames, double sampleRate, OutputDevice device, bool hostAhead, double hostSays = -1.0)
{
    if (blockFrames <= 0 || sampleRate <= 0.0) return 0.0;
    const double block = blockFrames / sampleRate;
    const double buffer = device.bufferSeconds > 0.0 ? device.bufferSeconds : block;
    // (a block larger than the device's buffer has to be ready before the device asks for its first part)
    const bool ahead = hostAhead || block > buffer * 1.01;
    // (the device's own figure where the host says less: Logic gives a smaller one until its first playback)
    return (ahead ? 2.0 * block : 0.0) + std::max (hostSays, buffer + device.latencySeconds);
}

// How long the panel holds a reading back. A sound sits in the middle of its block on average and waits half a tick to
// be read; drawing and the screen take about 20 ms more.
inline double secondsToWait (double heardAfter, double blockSeconds, double tickSeconds)
{
    return std::max (0.0, std::min (heardAfter, 5.0) + 0.5 * blockSeconds - 0.5 * tickSeconds - 0.020);
}

// (1.0.0's way, kept as it was for panels that use it: whole ticks, without the host's figure)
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
    // the host's PresentationLatency, whenever it says so (seconds; 0: none or unknown)
    void hostSays (double seconds) noexcept { said.store (seconds, std::memory_order_relaxed); }
    // (1.2.0) the same in samples (VST3's IAudioPresentationLatency); 0: none or unknown
    void hostSaysSamples (double samples) noexcept { saidSamples.store (samples, std::memory_order_relaxed); }
    // panel, once per tick. The largest block of the last second counts (a host may cut single blocks short); the
    // device is asked again once a second (the user may change it), the host's figure counts at once.
    double secondsToWait (double sampleRate, double tickSeconds)
    {
        look (tickSeconds);
        if (block == 0 || sampleRate <= 0.0) return 0.0;
        const double samples = saidSamples.load (std::memory_order_relaxed);
        const double host = std::max (said.load (std::memory_order_relaxed), samples > 0.0 ? samples / sampleRate : -1.0);
        return ny::secondsToWait (heardAfterSeconds (block, sampleRate, device, hostRendersAhead(), host),
                                  block / sampleRate, tickSeconds);
    }
    // (1.0.0's way)
    int ticksToWait (double sampleRate, double tickSeconds)
    {
        look (tickSeconds);
        if (block == 0 || sampleRate <= 0.0) return 0;
        return ny::ticksToWait (heardAfterSeconds (block, sampleRate, device, hostRendersAhead()), block / sampleRate, tickSeconds);
    }
private:
    void look (double tickSeconds)
    {
        sinceLook += tickSeconds;
        if (block != 0 && sinceLook < 1.0) return;
        sinceLook = 0.0;
        if (const int seen = largest.exchange (0, std::memory_order_relaxed); seen > 0) block = seen;
        device = outputDevice();
    }
    std::atomic<int> largest { 0 };
    std::atomic<double> said { -1.0 }, saidSamples { 0.0 };
    int block = 0;
    double sinceLook = 0.0;
    OutputDevice device;
};

// The readings on their way to the display: push this tick's, get the one to show now. Reading has
//     void absorb (const Reading& before);    // takes in the one before it when that one is passed over (peaks)
// so that a late or uneven timer loses nothing.
template <typename Reading>
class HeardDelay
{
public:
    using Time = std::chrono::steady_clock::time_point;
    const Reading& push (Reading now, double waitSeconds, Time at = std::chrono::steady_clock::now())
    {
        waiting.push_back ({ std::move (now), at });
        const auto due = at - std::chrono::duration_cast<std::chrono::steady_clock::duration> (std::chrono::duration<double> (waitSeconds));
        const auto slack = std::chrono::milliseconds (2);
        if (waiting.size() > 1 && waiting[1].at <= due + slack) waiting.pop_front();   // the next one is due
        while (waiting.size() > 1 && waiting[1].at <= due + slack)                        // and more: none is lost
        {
            waiting[1].reading.absorb (waiting[0].reading);
            waiting.pop_front();
        }
        return waiting.front().reading;
    }
    // (1.0.0's way: whole ticks; needs no absorb)
    const Reading& push (Reading now, int ticks)
    {
        waiting.push_back ({ std::move (now), {} });
        while ((int) waiting.size() > std::max (0, ticks) + 1) waiting.pop_front();
        return waiting.front().reading;
    }
private:
    struct Waiting { Reading reading; Time at; };
    std::deque<Waiting> waiting;
};
} // namespace ny
