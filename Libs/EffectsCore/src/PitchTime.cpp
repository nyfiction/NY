#include "EffectsCore/PitchTime.h"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <algorithm>
#include <cmath>

namespace fx
{
Buffer stretchAudio (const Buffer& input, double rate, std::int64_t outLength, double semitones, bool preserveFormants)
{
    const int channels = input.numChannels();
    const std::int64_t inLength = input.numFrames();
    Buffer out (channels, (int) std::max<std::int64_t> (0, outLength));
    if (channels == 0 || inLength == 0 || outLength <= 0) return out;

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (channels, (float) rate);
    stretch.setTransposeSemitones ((float) semitones);
    if (preserveFormants) stretch.setFormantFactor (1.0f, true);   // formants stay where they were

    // exact() needs at least about one analysis block of input: pad short clips with silence, keeping the ratio
    const double ratio = (double) outLength / (double) inLength;
    const std::int64_t minIn = (std::int64_t) stretch.inputLatency() + (std::int64_t) std::ceil (stretch.outputLatency() / ratio)
                               + stretch.intervalSamples() + 16;
    const std::int64_t paddedIn = std::max (inLength, minIn);
    const std::int64_t paddedOut = paddedIn == inLength ? outLength : (std::int64_t) std::llround ((double) paddedIn * ratio);
    Buffer in (channels, (int) paddedIn);
    for (int c = 0; c < channels; ++c) in.copyIn (c, 0, input, c, 0, (int) inLength);
    Buffer result (channels, (int) paddedOut);

    stretch.exact (in.constChannelPointers(), (int) paddedIn, result.channelPointers(), (int) paddedOut);
    for (int c = 0; c < channels; ++c) out.copyIn (c, 0, result, c, 0, (int) outLength);
    return out;
}
} // namespace fx
