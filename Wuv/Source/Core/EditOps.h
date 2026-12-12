#pragma once
// Plain operations on audio buffers: no document, no undo (AudioDocument builds its undoable edits from these).
#include <EffectsCore/Buffer.h>
#include "Basics.h"
#include <cstdint>
#include <string>
#include <vector>

namespace wuv
{
using Buffer = fx::Buffer;   // 0.40.0: the effects library's buffer (no JUCE)
using int64 = std::int64_t;
inline constexpr double pi = 3.14159265358979323846;   // (0.40.0: Wuv's own constants)
inline constexpr float piF = 3.14159265358979323846f, halfPiF = 1.57079632679489661923f;

// A copy of [start, start + length) of every channel
Buffer copyRange (const Buffer& src, std::int64_t start, std::int64_t length);
// Removes removeLength samples at start and puts insert there (same channel count); the length changes by
// insert.numFrames() - removeLength
void splice (Buffer& buf, std::int64_t start, std::int64_t removeLength, const Buffer& insert);
// The same audio with targetChannels channels: mono -> every channel the same; more -> fewer: averaged into one
// (to mono) or the first ones kept (e.g. 6 -> 2: L, R)
Buffer conformChannels (const Buffer& src, int targetChannels);
// Silence of that size
Buffer silence (int channels, std::int64_t length);
// The zero crossing (sign change, or exact 0) nearest to pos within maxDistance samples on the channels in
// channelMask (bit i = channel i; all must cross close together: their summed level is used); pos itself if none
std::int64_t nearestZeroCrossing (const Buffer& buf, std::int64_t pos, int channelMask, std::int64_t maxDistance);
// Resampled from fromRate to toRate with a windowed-sinc filter (anti-aliased when going down); the length becomes
// round(length * toRate / fromRate)
Buffer resample (const Buffer& src, double fromRate, double toRate);
} // namespace wuv
