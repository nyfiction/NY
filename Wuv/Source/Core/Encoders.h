#pragma once
// The lossy encoders behind FileIO's MP3 and AAC export (writing straight to `dest`).
#include "EditOps.h"
#include <filesystem>
#include <string>

namespace wuv
{
// MP3 through LAME: 1 or 2 channels (more are mixed to stereo); rates over 48 kHz are resampled to 48 kHz by LAME
std::string writeMp3 (const Buffer&, double sampleRate, const std::filesystem::path& dest, bool vbr, int bitrateKbps, int vbrQuality);
// AAC in an .m4a through macOS's AudioToolbox (Windows: Media Foundation); rates over 48 kHz are first resampled to 48 kHz (44.1 kHz family to
// 44.1 kHz); more than 2 channels are mixed to stereo
std::string writeAac (const Buffer&, double sampleRate, const std::filesystem::path& dest, int bitrateKbps);
// Windows (MediaFoundation.cpp): writeAac's encoder there - 44.1 / 48 kHz (others resampled), 96-192 kbps
std::string writeAacWithSystem (const Buffer&, double sampleRate, const std::filesystem::path& dest, int bitrateKbps);
} // namespace wuv
