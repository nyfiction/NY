#pragma once
// Plays one document (the active tab's). 0.35.0 (makeasound pilot): no device of its own - OutputDevice runs the
// stream (makeasound's DeviceManager) and calls render() on its audio thread. The audio thread reads the document's buffer
// under its audioLock (a try-lock: an edit landing makes one block silent instead of a wait), resamples to the
// device's rate, and measures what it sends out: peak and RMS per channel, short-term loudness, and the last few
// thousand samples for the spectrum.
#include <algorithm>
#include <mutex>
#include "Core/AudioDocument.h"
#include "Core/Loudness.h"
#include "Core/Effects.h"

namespace wuv
{
class Player
{
public:
    Player() = default;

    // The document played (stops playback if it changes); nullptr = none
    void setDocument (AudioDocument*);
    AudioDocument* document() const { return doc.load(); }

    // Plays [from, to) (to < 0: to the end); loop: back to `from` at `to`
    void play (int64 from, int64 to, bool loop);
    void stop();
    bool isPlaying() const { return playing.load(); }
    bool isLooping() const { return looping.load(); }
    // (1.2.0, the owner) Solo: one channel of a stereo file through both outputs (-1: none; mono files ignore it)
    void setSolo (int channel) { solo = channel; }
    int soloChannel() const { return solo.load(); }
    void setLooping (bool l) { looping = l; }
    int64 position() const { return (int64) readPos.load(); }
    void setPosition (int64 p) { readPos = (double) p; }   // jump while playing
    int64 playStart() const { return rangeStart.load(); }

    // Live preview (M4): an effect run on what plays, while its dialog is open; nullptr = none. The dialog changes
    // its (atomic) parameters while it runs. Prepared here for the device's rate.
    void setPreviewEffect (std::shared_ptr<Effect>);
    void setPreviewBypass (bool b) { previewBypass = b; }

    // Meters: what went out since the last call (peak / RMS per channel, linear) and the short-term (3 s) LUFS
    struct Meter { float peak[2] {}, rms[2] {}; float shortTermLufs = -100.0f; int channels = 2; };
    Meter takeMeter();
    // The last n output samples (mono mix), oldest first, and the device rate
    void copyRecent (float* dest, int n, int channel = -1) const;   // channel -1: the mix; 0 / 1 (2026-12-17): one channel
    double deviceRate() const { return rate.load(); }

    // The stream (OutputDevice): prepare() on the message thread while render() isn't called, then render() fills
    // each block of the device's outputs (planar)
    void prepare (double deviceRate, int blockSize);
    void render (float* const* outputs, int numOutputs, int numSamples);

private:
    std::atomic<AudioDocument*> doc { nullptr };
    std::atomic<bool> playing { false }, looping { false };
    std::atomic<int> solo { -1 };
    std::atomic<double> readPos { 0.0 };
    std::atomic<int64> rangeStart { 0 }, rangeEnd { -1 };
    std::atomic<double> rate { 48000.0 };

    // meters (audio thread writes, UI reads)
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
    std::array<std::array<float, ringSize>, 2> channelRing {};   // (each output channel, for the L / R spectra)
    std::atomic<int> ringWrite { 0 };

    float sampleAt (const float* data, int64 n, double pos) const;
    SpinLock previewLock;   // (wuv::SpinLock, Core/Basics.h)
    std::shared_ptr<Effect> preview;
    std::atomic<bool> previewBypass { false };
    int maxBlock = 4096;
};
} // namespace wuv
