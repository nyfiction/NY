#pragma once
// Wuv web: the player. The same logic as Wuv/Source/Audio/Player (keep them in step): it plays one document, Hermite-
// resampled to the output's rate, runs the effect being previewed, and measures what goes out (peak, RMS, short-term
// loudness, a ring for the spectrum). Instead of a JUCE audio device it is called from a Web Audio worklet (render()),
// on the browser's audio thread, sharing the engine's memory. The document is read under its DocGuard (a try-lock:
// an edit landing makes one block silent instead of a wait).
#include "AudioDocument.h"
#include "Loudness.h"
#include "Effects.h"
#include <array>
#include <algorithm>
#include <mutex>

namespace wuv
{
// Taken by the engine around every change to a document's audio, and tried by the audio thread before reading it.
// An atomic flag (not a mutex): the audio worklet thread is a Wasm Worker, where pthread mutexes aren't available.
// Who may touch a document's audio. Edits (lock / unlock) are alone with it; readers (the player in the audio
// thread, the waveform and spectrogram drawing) share it, so drawing never silences playback. A waiting edit
// turns new readers away, so it can't be kept out for long.
struct DocGuard
{
    std::atomic<int> state { 0 };        // > 0: that many readers, -1: an edit
    std::atomic<int> editsWaiting { 0 };
    void lock()
    {
        ++editsWaiting;
        for (int expected = 0; ! state.compare_exchange_weak (expected, -1, std::memory_order_acquire); expected = 0) {}
        --editsWaiting;
    }
    void unlock() { state.store (0, std::memory_order_release); }
    bool tryRead()
    {
        if (editsWaiting.load() > 0) return false;
        for (int s = state.load(); s >= 0;)
            if (state.compare_exchange_weak (s, s + 1, std::memory_order_acquire)) return true;
        return false;
    }
    void endRead() { state.fetch_sub (1, std::memory_order_release); }
};
struct ScopedDocGuard
{
    explicit ScopedDocGuard (DocGuard& g) : guard (g) { guard.lock(); }
    ~ScopedDocGuard() { guard.unlock(); }
    DocGuard& guard;
};

class WebPlayer
{
public:
    std::atomic<int> missedBlocks { 0 };   // blocks played as silence because an edit had the audio (diagnostics)
    void prepare (double outputRate, int blockSize);

    void setDocument (AudioDocument*, DocGuard*);
    AudioDocument* document() const { return doc.load(); }

    void play (int64 from, int64 to, bool loop);
    void stop() { playing = false; }
    bool isPlaying() const { return playing.load(); }
    bool isLooping() const { return looping.load(); }
    void setLooping (bool l) { looping = l; }
    void setSolo (int channel) { solo = channel; }   // (Mac 1.2.0) one side of a stereo file in both outputs; -1: none
    int64 position() const { return (int64) readPos.load(); }
    void setPosition (int64 p) { readPos = (double) p; }
    int64 playStart() const { return rangeStart.load(); }

    void setPreviewEffect (std::shared_ptr<Effect>);
    void setPreviewBypass (bool b) { previewBypass = b; }

    struct Meter { float peak[2] {}, rms[2] {}; float shortTermLufs = -100.0f; int channels = 2; };
    Meter takeMeter();
    void copyRecent (float* dest, int n, int channel = -1) const;   // -1: the mix; 0 / 1: one channel (Mac 2026-12-17)
    double outputRate() const { return rate.load(); }

    // On the audio thread: fills numOutputs planar channels of numSamples
    void render (float* const* outputs, int numOutputs, int numSamples);

private:
    std::atomic<AudioDocument*> doc { nullptr };
    std::atomic<DocGuard*> guard { nullptr };
    std::atomic<bool> playing { false }, looping { false };
    std::atomic<int> solo { -1 };
    std::atomic<double> readPos { 0.0 };
    std::atomic<int64> rangeStart { 0 }, rangeEnd { -1 };
    std::atomic<double> rate { 48000.0 };

    std::atomic<float> peakAcc[2] {}, sumSqAcc[2] {};
    std::atomic<int> countAcc { 0 };
    std::atomic<float> shortTerm { -100.0f };
    std::atomic<int> meterChannels { 2 };
    KWeighting kw[2];
    double hopEnergy = 0.0;
    int hopCount = 0, hopSize = 4800;
    std::array<double, 30> hops {};
    int hopIndex = 0, hopsFilled = 0;

    static constexpr int ringSize = 8192;
    std::array<float, ringSize> ring {};
    std::array<std::array<float, ringSize>, 2> channelRing {};
    std::atomic<int> ringWrite { 0 };

    float sampleAt (const float* data, int64 n, double pos) const;
    SpinLock previewLock;   // (wuv::SpinLock, Core/Basics.h, as the Mac's Player: Mac 0.43.0 core has no JUCE)
    std::shared_ptr<Effect> preview;
    std::atomic<bool> previewBypass { false };
    int maxBlock = 4096;
};
} // namespace wuv
