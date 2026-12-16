#pragma once
// One running audio stream (an interface's inputs, the system's sound, one app's sound, a test tone) as a ring of
// planar float samples: one writer (its audio thread) and any number of readers (each recording track keeps its own
// position). The writer never waits; a reader that falls more than the ring's length behind loses the oldest.
// Peaks per channel for the meters.
#include <mach/mach_time.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace wuvi
{
// The Mac's host clock in seconds (mach_absolute_time: the clock Core Audio, AVFoundation and ScreenCaptureKit
// stamp their buffers with)
inline double hostNow()
{
    static const double toSeconds = []
    {
        mach_timebase_info_data_t tb;
        mach_timebase_info (&tb);
        return (double) tb.numer / (double) tb.denom / 1e9;
    }();
    return (double) mach_absolute_time() * toSeconds;
}

class AudioRing
{
public:
    AudioRing (int numChannels, double sampleRate, double seconds = 8.0)
        : capacity (std::max<std::int64_t> (4096, (std::int64_t) (sampleRate * seconds))),
          rate_ (sampleRate),
          data ((size_t) std::max (1, numChannels), std::vector<float> ((size_t) capacity, 0.0f)),
          peaks ((size_t) std::max (1, numChannels))
    {
        for (auto& p : peaks) p = std::make_unique<std::atomic<float>> (0.0f);
    }

    int channels() const { return (int) data.size(); }
    double rate() const { return rate_.load(); }
    void setRate (double r) { rate_.store (r); }
    std::int64_t written() const { return count.load (std::memory_order_acquire); }
    std::int64_t oldest() const { return std::max<std::int64_t> (0, written() - capacity + 1024); }
    bool running() const { return live.load(); }
    void setRunning (bool r) { live.store (r); }

    // The writer: planar channels (a missing channel is written as silence). `captured`: when the block's first
    // sample was captured (host seconds), if known: it keeps the ring's clock (see timeOf).
    void push (const float* const* in, int numIn, int n, double captured = 0)
    {
        auto start = count.load (std::memory_order_relaxed);
        if (captured > 0) stamp (start, captured);
        for (int c = 0; c < channels(); ++c)
        {
            auto& d = data[(size_t) c];
            float peak = 0.0f;
            const float* src = c < numIn ? in[c] : nullptr;
            for (int i = 0; i < n; ++i)
            {
                const float v = src != nullptr ? src[i] : 0.0f;
                d[(size_t) ((start + i) % capacity)] = v;
                peak = std::max (peak, std::abs (v));
            }
            auto& p = *peaks[(size_t) c];
            if (peak > p.load (std::memory_order_relaxed)) p.store (peak, std::memory_order_relaxed);
        }
        count.store (start + n, std::memory_order_release);
    }
    // The writer: the next sample written will be `index` (a channel stage keeping its ring in step with its
    // source's; what's in between is old)
    void moveTo (std::int64_t index) { count.store (index, std::memory_order_release); }
    // Interleaved (ScreenCaptureKit's packed audio)
    void pushInterleaved (const float* in, int numIn, int n, double captured = 0)
    {
        scratch.resize ((size_t) channels());
        for (auto& s : scratch) s.resize ((size_t) n);
        for (int c = 0; c < channels(); ++c)
            for (int i = 0; i < n; ++i)
                scratch[(size_t) c][(size_t) i] = c < numIn ? in[(size_t) i * (size_t) numIn + (size_t) c] : 0.0f;
        ptrs.resize ((size_t) channels());
        for (int c = 0; c < channels(); ++c) ptrs[(size_t) c] = scratch[(size_t) c].data();
        push (ptrs.data(), channels(), n, captured);
    }

    // The ring's clock: when sample `index` was captured (host seconds), and the sample captured at a host time.
    // Kept from the blocks' stamps as their earliest (a block that arrives late says nothing new), drifting up
    // slowly so it follows a device whose clock runs slower than the host's.
    bool hasClock() const { return origin.load() > -1e17; }
    double timeOf (std::int64_t index) const { return origin.load() + (double) index / rate(); }
    std::int64_t indexAt (double host) const { return (std::int64_t) std::llround ((host - origin.load()) * rate()); }
    void stamp (std::int64_t index, double captured)
    {
        const double o = captured - (double) index / rate();
        const double old = origin.load (std::memory_order_relaxed);
        origin.store (old < -1e17 ? o : std::min (o, old + 2e-5), std::memory_order_relaxed);
    }

    // A reader: channel c's samples [from, from + n) into dst; a sample no longer held (or not yet written) is 0
    void read (int c, std::int64_t from, int n, float* dst) const
    {
        const auto end = written(), first = end - capacity;
        if (c < 0 || c >= channels()) { std::fill (dst, dst + n, 0.0f); return; }
        const auto& d = data[(size_t) c];
        for (int i = 0; i < n; ++i)
        {
            const auto k = from + i;
            dst[i] = (k >= first && k < end && k >= 0) ? d[(size_t) (k % capacity)] : 0.0f;
        }
    }

    float takePeak (int c)
    {
        if (c < 0 || c >= channels()) return 0.0f;
        return peaks[(size_t) c]->exchange (0.0f);
    }

private:
    std::int64_t capacity;
    std::atomic<double> rate_;
    std::vector<std::vector<float>> data;
    std::vector<std::unique_ptr<std::atomic<float>>> peaks;
    std::atomic<std::int64_t> count { 0 };
    std::atomic<bool> live { false };
    std::atomic<double> origin { -1e18 };   // host time of sample 0 (none yet: -1e18)
    std::vector<std::vector<float>> scratch;   // (the writer's)
    std::vector<float*> ptrs;
};
} // namespace wuvi
