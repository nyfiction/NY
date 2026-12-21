// Ox's sound: a channel strip made of EffectsCore's Channel Strip effects, in plain C++ (no framework), so the
// plug-in, the tests and any later build (web) share it.
//
//   Input (trim, polarity) -> Filters -> Gate -> EQ <-> Compressor (either order) -> Drive -> Duck -> Limiter
//   -> Output (width, level)
//
// Duck (0.14.0, the owner): turned down while the sidechain plays (a bass under the kick), after the compressor so
// the compressor hears the bass as it is, before the limiter so the limiter stays last. (Last in Section: the
// sections' numbers and their parameters' order stay as they were.)
//
// Filters and EQ are two Channel EQs: one with only its high- and low-pass, one with only its four bands. Every
// section has an On switch that cross-fades (10 ms). The limiter's delay stays when it is switched off (its input is
// delayed as much), so switching it never moves the track in time; only a new limiter mode or a Vintage filter changes
// the latency the host is told. Nothing allocates in process().
#pragma once

#include <EffectsCore/EffectsCore.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace ox
{
enum Section { filters, gate, eq, compressor, drive, limiter, duck, sectionCount };

// Each section: its name (the parameter group: part of every parameter's id, never renamed), the EffectsCore effect,
// the effect's settings it shows (empty: all of them), and whether it is on in a new Ox
struct SectionInfo
{
    std::string name, effect;
    std::vector<std::string> shown;
    bool onByDefault = false;
};
const std::array<SectionInfo, sectionCount>& sections();

// Ox's own settings (the rest are the effects' parameters)
struct Settings
{
    float trimDb = 0.0f;
    bool invert = false;
    int invertSide = 0;    // (0.15.0) which side the inversion flips on a stereo track: 0 both, 1 left, 2 right
    std::array<bool, sectionCount> on {};
    int order = 0;         // 0: EQ, then the compressor; 1: the compressor first
    int eqChannels = 0;    // 0: both (stereo), 1: the mid only, 2: the side only
    float widthPercent = 100.0f;
    float outputDb = 0.0f;
};

class Strip
{
public:
    Strip();
    fx::Effect& effect (Section s) { return *effects[(size_t) s]; }
    const fx::Effect& effect (Section s) const { return *effects[(size_t) s]; }
    Settings settings;     // set before process() (the plug-in copies its parameters in each block)

    void prepare (double rate, int channels, int maxBlock);
    void reset();
    // audio: in place, at most maxBlock frames; key: the sidechain (same frames) or nullptr
    void process (fx::Buffer& audio, const fx::Buffer* key);

    int latencySamples() const;      // from the settings now
    int maxLatencySamples() const;   // the most any settings can need, at the prepared rate
    double sampleRate() const { return rate; }

    // for the meters: the highest |sample| in and out since last asked (linear), per channel (0 left, 1 right)
    float takeInputPeak (int channel = 0) { return inputPeak[(size_t) std::clamp (channel, 0, 1)].exchange (0.0f); }
    float takeOutputPeak (int channel = 0) { return outputPeak[(size_t) std::clamp (channel, 0, 1)].exchange (0.0f); }
    int channelCount() const { return channels; }
    // Ox's output: its loudness and true peak, and how alike left and right are
    fx::LoudnessMeter loudness;
    fx::CorrelationMeter correlation;
    // Ox's input, as it comes in (before the trim): the LEVEL readout's "vs in" (0.10.0)
    fx::LoudnessMeter inputLoudness;

    // for the EQ display: the sound before the filters and after the EQ (mono), newest samples for an analyser
    fx::SampleTap beforeEq, afterEq;

private:
    std::array<std::unique_ptr<fx::Effect>, sectionCount> effects;
    struct SectionState { float mix = 0.0f; };   // 0 off .. 1 on (the cross-fade)
    std::array<SectionState, sectionCount> state {};
    double rate = 48000.0;
    int channels = 2, maxFrames = 512;
    fx::Buffer dry;                                // a block before a section, for its cross-fade
    // a section that delays (the limiter's look-ahead; 0.16.6: the compressor's Tube) is matched on its dry side, and
    // its delay is kept while it is off, so turning it on or off never moves the sound in time
    struct Delay { std::vector<std::vector<float>> line; int at = 0; };
    std::array<Delay, 2> delays;   // 0 the limiter, 1 the compressor
    std::array<float, 2> inGain { 1.0f, 1.0f };   // per channel: the polarity may flip one side (0.15.0)
    float inTargetOf (int channel, int channels) const noexcept;
    float outGain = 1.0f, width = 1.0f, smooth = 0.0f, fadeStep = 0.0f;
    std::array<std::atomic<float>, 2> inputPeak {}, outputPeak {};

    void run (Section s, fx::Buffer& audio, const fx::Buffer* key, int frames);
    void delayFor (Delay& d, fx::Buffer& audio, int frames, int latency, bool replace);
};
} // namespace ox
