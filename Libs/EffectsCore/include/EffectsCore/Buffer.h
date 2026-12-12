// fx::Buffer: planar float audio (one array per channel). It either owns its samples or refers to an app's own
// arrays (or part of them), so an app hands its audio to the effects without copying it. Copies always own.
// A view of up to 16 channels allocates nothing (1.7.0): a plug-in can wrap the host's audio on the audio thread.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace fx
{
class Buffer
{
public:
    Buffer() = default;
    // owning, silent
    Buffer (int channels, int frames) { resize (channels, frames); }
    // referring to `frames` frames of the arrays `data` points to, from `first` on (nothing copied: they must outlive it)
    Buffer (float* const* data, int channels, int frames) : Buffer (data, channels, 0, frames) {}
    Buffer (float* const* data, int channels, int first, int frames) : chans (std::max (0, channels)), length (frames)
    {
        if (chans > inlineHeads) many.resize ((size_t) chans);
        for (int c = 0; c < chans; ++c) heads()[c] = data[c] + first;
    }
    Buffer (const Buffer& other) { *this = other; }
    Buffer& operator= (const Buffer& other)
    {
        if (this == &other) return *this;
        resize (other.chans, other.length);
        for (int c = 0; c < chans; ++c) std::copy_n (other.heads()[c], length, heads()[c]);
        return *this;
    }
    Buffer (Buffer&& other) noexcept { *this = std::move (other); }
    Buffer& operator= (Buffer&& other) noexcept
    {
        store = std::move (other.store);
        few = other.few;
        many = std::move (other.many);
        chans = other.chans;
        length = other.length;
        other.chans = other.length = 0;
        other.many.clear();
        return *this;
    }

    int numChannels() const noexcept { return chans; }
    int numFrames() const noexcept { return length; }
    bool owns() const noexcept { return ! store.empty() || chans == 0; }

    const float* readChannel (int c, int from = 0) const noexcept { return heads()[c] + from; }
    float* writeChannel (int c, int from = 0) noexcept { return heads()[c] + from; }
    float* const* channelPointers() noexcept { return heads(); }
    const float* const* constChannelPointers() const noexcept { return const_cast<const float* const*> (heads()); }
    float sampleAt (int c, int i) const noexcept { return heads()[c][i]; }
    void setSampleAt (int c, int i, float v) noexcept { heads()[c][i] = v; }

    // A new shape, owning (keep: the frames that still fit stay; everything else is silence)
    void resize (int channels, int frames, bool keep = false)
    {
        channels = std::max (0, channels);
        frames = std::max (0, frames);
        if (keep && channels == chans && frames <= length && owns())
        {
            length = frames;   // shorter, same channels: the samples stay where they are (no new memory)
            return;
        }
        std::vector<float> fresh ((size_t) channels * (size_t) frames, 0.0f);
        if (keep)
            for (int c = 0; c < std::min (channels, chans); ++c)
                std::copy_n (heads()[c], std::min (frames, length), fresh.data() + (size_t) c * (size_t) frames);
        store = std::move (fresh);
        chans = channels;
        length = frames;
        if (chans > inlineHeads) many.resize ((size_t) chans);
        for (int c = 0; c < channels; ++c) heads()[c] = store.data() + (size_t) c * (size_t) frames;
    }

    void clear() noexcept { for (int c = 0; c < chans; ++c) clear (c, 0, length); }
    void clear (int c, int from, int n) noexcept { std::fill_n (heads()[c] + from, n, 0.0f); }
    void clear (int from, int n) noexcept { for (int c = 0; c < chans; ++c) clear (c, from, n); }   // every channel
    void multiply (float g) noexcept { for (int c = 0; c < chans; ++c) multiply (c, 0, length, g); }
    void multiply (int c, int from, int n, float g) noexcept
    {
        if (g == 1.0f) return;
        for (float* p = heads()[c] + from, *end = p + n; p != end; ++p) *p *= g;
    }
    // n frames of channel `fromChannel` of `source` (from `fromFrame`) into channel c here, at `at`
    void copyIn (int c, int at, const Buffer& source, int fromChannel, int fromFrame, int n) noexcept
    {
        std::memmove (heads()[c] + at, source.heads()[fromChannel] + fromFrame, (size_t) n * sizeof (float));
    }
    void copyIn (int c, int at, const float* source, int n) noexcept { std::memmove (heads()[c] + at, source, (size_t) n * sizeof (float)); }
    void addIn (int c, int at, const Buffer& source, int fromChannel, int fromFrame, int n, float gain = 1.0f) noexcept
    {
        const float* s = source.heads()[fromChannel] + fromFrame;
        float* d = heads()[c] + at;
        if (gain == 1.0f) for (int i = 0; i < n; ++i) d[i] += s[i];
        else for (int i = 0; i < n; ++i) d[i] += s[i] * gain;
    }
    void reverse (int c, int from, int n) noexcept { std::reverse (heads()[c] + from, heads()[c] + from + n); }
    float peak (int from, int n) const noexcept   // the largest |sample| of every channel
    {
        float m = 0.0f;
        for (int c = 0; c < chans; ++c) m = std::max (m, peak (c, from, n));
        return m;
    }
    float rms (int c, int from, int n) const noexcept   // root mean square
    {
        if (n <= 0) return 0.0f;
        double sum = 0.0;
        for (const float* p = heads()[c] + from, *end = p + n; p != end; ++p) sum += (double) *p * *p;
        return (float) std::sqrt (sum / n);
    }
    float peak (int c, int from, int n) const noexcept   // the largest |sample|
    {
        float m = 0.0f;
        for (const float* p = heads()[c] + from, *end = p + n; p != end; ++p) m = std::max (m, std::abs (*p));
        return m;
    }

private:
    static constexpr int inlineHeads = 16;
    std::vector<float> store;                  // owning: the samples, one channel after another (empty when referring)
    std::array<float*, inlineHeads> few {};    // where each channel starts (up to 16 channels: no allocation) ...
    std::vector<float*> many;                  // ... or here, for more
    int chans = 0, length = 0;
    float** heads() noexcept { return chans <= inlineHeads ? few.data() : many.data(); }
    float* const* heads() const noexcept { return chans <= inlineHeads ? few.data() : many.data(); }
};
} // namespace fx
