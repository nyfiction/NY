#pragma once
// The Process menu's operations, in place on a buffer (the caller cuts out the range and puts it back through
// AudioDocument::replace, so each is one undo step). channelMask: bit i = channel i, -1 = all.
#include "EditOps.h"

namespace wuv
{
enum class FadeCurve { linear, fast, slow, sCurve };   // fast = logarithmic-sounding (quick start), slow = exponential
std::string fadeCurveName (FadeCurve);

void applyGain (Buffer&, int channelMask, float gainDb);
void applyFade (Buffer&, int channelMask, bool fadeIn, FadeCurve);
void reverse (Buffer&, int channelMask);
void invert (Buffer&, int channelMask);
void removeDcOffset (Buffer&, int channelMask);
// Gain needed to bring the peak (of the masked channels) to targetDb; 0 if silent
float peakNormalizeGainDb (const Buffer&, int channelMask, float targetDb);
// Gain needed to bring the integrated loudness to targetLufs; 0 if silent
float loudnessNormalizeGainDb (const Buffer&, double sampleRate, int channelMask, float targetLufs);
// Gain needed to bring the RMS level to targetDb (Audiobook ACX: -20 dB); 0 if silent
float rmsNormalizeGainDb (const Buffer&, int channelMask, float targetDb);
// The gain a fade's curve gives at x in [0, 1] (fade-in shape; a fade-out uses 1 - x)
float fadeGain (FadeCurve, float x);

enum class ChannelConversion { toMono, toStereo, swap, leftOnly, rightOnly };
// Returns the converted whole buffer (channel count may change)
Buffer convertChannels (const Buffer&, ChannelConversion);

// TPDF dither + quantising to `bits` (16 or 24) as the file writer will: used when saving to fewer bits
void ditherInPlace (Buffer&, int bits, Random&);
} // namespace wuv
