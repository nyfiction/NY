// A decoded recording: every channel as floats, plus the format it came in (so the writers can keep it).

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace samplecore
{
struct Audio
{
    double rate = 0.0;
    int bits = 24;            // the file's bit depth (16, 24, 32)
    bool isFloat = false;     // 32-bit float data
    std::vector<std::vector<float>> channels;

    int numChannels() const { return (int) channels.size(); }
    int frames() const { return channels.empty() ? 0 : (int) channels[0].size(); }
    std::vector<float> mono() const;   // the channels' average
};

// Reads a WAV / AIFF file (FLAC too once a FLAC reader is set: SampleCore::Flac sets one). The file is only read.
// False (and `error`) if it can't be. Whole-number samples become floats as left-justified 32-bit values / 2^31 (a
// 24-bit sample s is s / 2^23): the values these apps have always read.
bool loadAudio (const std::filesystem::path&, Audio&, std::string& error);

// A reader for FLAC files (whose bytes start "fLaC"), filling the Audio as loadAudio does. nullptr: none.
using FlacReader = bool (*) (const std::filesystem::path&, Audio&, std::string& error);
void setFlacReader (FlacReader);

// A whole-number sample, left-justified in 32 bits, as a float (the conversion above); for FLAC readers.
inline float sampleFromWhole (int left32) { return (float) left32 * (1.0f / 2147483648.0f); }
} // namespace samplecore
