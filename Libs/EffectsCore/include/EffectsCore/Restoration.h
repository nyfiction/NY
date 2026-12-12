#pragma once
// Restoration (M4): noise reduction (spectral, from a noise profile) and click removal (linear prediction).
//
// Noise reduction: the sound is cut into overlapping slices (2048 samples, every 512), each turned into its
// frequencies (FFT). A frequency that is not clearly louder than the noise profile there is turned down by the
// reduction amount; it counts as sound only if it is above the noise in the middle one of three neighbouring slices
// (real sound lasts, noise only pokes above now and then). The gains are smoothed across neighbouring frequencies
// and over time (so it doesn't "warble"), and the slices are put back together. It runs as a stream, 2560 samples
// late (one slice of look-ahead); offline renders make up for that.
//
// Click removal: a linear-prediction model (each sample guessed from the 24 before it) is fitted per 2048-sample
// block; where the guess is wildly wrong for a moment (many times the block's typical error) there is a click. Short
// clicks are rebuilt from the model, predicting forward from before the click and backward from after it, blended.
#include "EffectsCore/Dsp.h"
#include "EffectsCore/Effect.h"
#include <array>
#include <memory>
#include <memory_resource>

namespace fx
{
// The noise's average strength at each frequency (for an FFT of fftSize at rate), from a stretch of noise only
struct NoiseProfile
{
    double rate = 0;
    int fftSize = 0;
    std::vector<float> magnitude;   // fftSize / 2 + 1 values
    double seconds = 0;
    bool automatic = false;         // estimated from the quietest moments, not captured from noise only
};
// From the masked channels of `audio` (needs at least one FFT's worth); automatic: from its quietest tenth only
std::shared_ptr<const NoiseProfile> captureNoiseProfile (const Buffer& audio, double rate, int channelMask, bool automatic);

class SpectralDenoiser
{
public:
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hop = fftSize / 4;
    struct Settings { float reductionDb = 15, thresholdDb = 6, smoothingHz = 150, releaseMs = 100; bool outputNoise = false; };

    SpectralDenoiser();
    void prepare (double rate, int channels, std::shared_ptr<const NoiseProfile>);
    void reset();
    void process (Buffer& block, const Settings&);   // in place, any length
    static constexpr int latency() { return fftSize + hop; }

private:
    RealFFT fft { fftOrder };
    std::vector<float> window, noise, fftData, rawGain, prefix;
    struct Channel { std::vector<float> input, newInput, output, gain, spectrum; std::array<std::vector<float>, 3> mag; };
    std::vector<Channel> chans;
    double rate = 44100;
    int hopPos = 0;
    void frame (Channel&, const Settings&);
};

// Rebuilds clicks in place in the masked channels; sensitivity 0-100 (%), maxClickMs = longest click repaired.
// outputClicks: leave only what was taken out. Returns how many clicks were repaired.
// memory: where its working arrays come from (a fixed amount per call, ~40 bytes per sample and channel); nullptr = the
// heap. A live preview gives it memory made beforehand, so nothing is allocated on the audio thread (1.7.0).
int repairClicks (Buffer&, double rate, int channelMask, float sensitivity, float maxClickMs, bool outputClicks,
                  std::pmr::memory_resource* memory = nullptr);

// Mouth and tongue clicks (0.19.0, the owner): a click of the tongue or lips lasts 5-30 ms, too long to rebuild
// sample by sample. Found: a short event above 300 Hz that jumps well over its surroundings (the quieter quarter of
// +-80 ms), starts at once (10 dB within 2 ms), is over within 30 ms (with its decay, 60 ms), and sits in a pause (no voice within 100 ms before or
// 60 ms after: a final "t" or "k" is never touched) of real room tone (pauses gated to digital silence: left alone). Fixed: the band above 300 Hz is turned down to the room tone
// around it for those milliseconds (the rumble below stays: no hole). All masked channels share one gain (the
// stereo image stays). sensitivity 0-100 (%): how far over the room an event must be (20 dB .. 8 dB). Needs about
// 0.2 s of audio around a click. Returns how many were turned down.
int removeMouthClicks (Buffer&, double rate, int channelMask, float sensitivity, bool outputClicks,
                       std::pmr::memory_resource* memory = nullptr);

// Gives Noise Reduction its noise profile (false for any other effect); and reads it back
bool setNoiseProfile (Effect&, std::shared_ptr<const NoiseProfile>);
std::shared_ptr<const NoiseProfile> noiseProfileOf (const Effect&);
} // namespace fx
