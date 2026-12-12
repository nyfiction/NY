// Analysis for displays (1.8.0, 2026-12-11; made for Ox's panel): what a window needs to show the sound live, apart
// from how it draws it (that is the app's, or MeterViews').
//
//   SampleTap         the audio thread hands it each block (mono, or a stereo pair averaged); a window reads the
//                     newest samples whenever it repaints. Lock-free, one writer and one reader; nothing allocates
//                     after prepare(). A read that the writer overtakes mid-copy shows a slightly torn block: harmless
//                     for a display.
//   SpectrumAnalyzer  the newest samples of a tap as levels (dB, a full-scale sine = 0 dB) at log-spaced frequencies,
//                     Hann-windowed FFT; levels rise at once and fall at a set rate (dB per second); an optional tilt
//                     (dB per octave about 1 kHz) makes pink noise read flat, as engineers like to see it.
//   PeakMeter         a level meter's ballistics: rises at once, falls at a set rate, holds the peak for a while.
//   LoudnessMeter     (1.9.0) loudness as ITU-R BS.1770 / EBU R 128 measure it: K-weighted, momentary (400 ms) and
//                     short-term (3 s) LUFS, and true peak (4x interpolation); run on the audio thread, read anywhere.
//   CorrelationMeter  (1.9.0) how alike left and right are: +1 mono, 0 unrelated, -1 opposite (cancels in mono).
//   harmonicsOf       (1.9.0) what a curve adds to a sine of a given level: its 2nd and 3rd harmonics (dB under it).
#pragma once

#include "EffectsCore/Dsp.h"
#include "EffectsCore/Buffer.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace fx
{
class SampleTap
{
public:
    // capacity: rounded up to a power of two; at least what the reader will ask for
    void prepare (int capacity);
    void clear() noexcept;
    // audio thread: right may be nullptr (mono)
    void push (const float* left, const float* right, int frames) noexcept;
    // reader: the newest `count` samples, oldest first, into out; returns how many there were (fewer at the start)
    int readLatest (float* out, int count) const noexcept;
    // samples written since prepare() (a reader can tell whether anything new arrived)
    std::uint64_t written() const noexcept { return writeCount.load (std::memory_order_acquire); }
private:
    std::vector<float> ring;
    int mask = 0;
    std::atomic<std::uint64_t> writeCount { 0 };
};

class SpectrumAnalyzer
{
public:
    explicit SpectrumAnalyzer (int fftOrder = 12, int points = 240, double lowHz = 20.0, double highHz = 20000.0);
    void setFallRate (float dbPerSecond) { fall = dbPerSecond; }
    void setTilt (float dbPerOctave) { tilt = dbPerOctave; }
    // the newest samples of the tap, analysed; `seconds` since the last update (for the fall); returns false (and
    // lets the levels fall) when the tap had nothing new
    bool update (const SampleTap& tap, double sampleRate, float seconds);
    // from samples directly (exactly fftSize() of them)
    void analyse (const float* samples, double sampleRate, float seconds);
    const std::vector<float>& frequencies() const { return freqs; }
    const std::vector<float>& levelsDb() const { return shown; }
    int fftSize() const { return size; }
    void reset();
    static constexpr float floorDb = -120.0f;
private:
    int size;
    RealFFT fft;
    std::vector<float> window, data, binsDb, freqs, shown, scratch;
    float fall = 30.0f, tilt = 0.0f;
    std::uint64_t lastWritten = 0;
};

class PeakMeter
{
public:
    void setFallRate (float dbPerSecond) { fall = dbPerSecond; }
    void setHoldSeconds (float s) { hold = s; }
    // the block's peak (linear), `seconds` since the last update
    void update (float peak, float seconds);
    float levelDb() const { return level; }
    float heldDb() const { return held; }
    bool clipped() const { return clipHeld > 0.0f; }   // over 0 dBFS within the last 2 s
    void reset() { level = held = -120.0f; holdLeft = clipHeld = 0.0f; }
private:
    float level = -120.0f, held = -120.0f, holdLeft = 0.0f, clipHeld = 0.0f, fall = 24.0f, hold = 1.5f;
};

class LoudnessMeter
{
public:
    void prepare (double sampleRate, int channels);
    void reset() noexcept;
    void process (const Buffer& block) noexcept;   // audio thread; never allocates
    float momentaryLufs() const noexcept { return momentary.load (std::memory_order_relaxed); }   // -120: silence
    float shortTermLufs() const noexcept { return shortTerm.load (std::memory_order_relaxed); }
    float takeTruePeak() noexcept { return truePeak.exchange (0.0f); }   // the highest since last asked (linear)
    static constexpr float silent = -120.0f;
private:
    struct Biquad2 { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0; double run (double x); };
    struct Channel { Biquad2 shelf, highPass; std::array<float, 16> history {}; };
    std::vector<Channel> chans;
    std::vector<double> blocks;   // the K-weighted power of each 100 ms block (the last 3 s)
    int blockLength = 4800, inBlock = 0, newest = 0, filled = 0, at = 0;
    double blockSum = 0.0;
    std::atomic<float> momentary { silent }, shortTerm { silent }, truePeak { 0.0f };
};

class CorrelationMeter
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (const Buffer& block) noexcept;   // audio thread; one channel: nothing to compare (stays at +1)
    float correlation() const noexcept { return value.load (std::memory_order_relaxed); }
    bool isStereo() const noexcept { return stereo.load (std::memory_order_relaxed); }
private:
    double pole = 0.999, lr = 0.0, ll = 0.0, rr = 0.0;
    std::atomic<float> value { 1.0f };
    std::atomic<bool> stereo { false };
};

// A sine of `amplitude` (full scale = 1) through `curve`: its 2nd and 3rd harmonics, in dB under the fundamental
// (-120 when there are none)
void harmonicsOf (const std::function<float (float)>& curve, float amplitude, float& secondDb, float& thirdDb);
} // namespace fx
