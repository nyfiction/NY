// Recording a sample (Chop 0.11.0): the choices, without any audio device (so the tests can check them).
//
//   channelOptions  what the channel menu offers for a device's input channels: each channel alone (mono) and each
//                   odd + even pair (stereo: 1+2, 3+4...). A device with more than 16 inputs (some have 64 or more)
//                   gets them in banks of 16, each its own sub-menu.
//   chooseFormat    48 kHz / 24-bit (the owner's default), or the device's best when it can't: its highest sample
//                   rate, its bit depth if under 24.
//   recordingName   "Recording 2026-12-01 14.05.33"; uniqueFile adds " 2", " 3"... when the name is taken.
//
// AudioInputsMS: as AudioInputs 1.0.1's, in plain C++ (std::string, std::filesystem) instead of JUCE's types.

#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace audioinputs
{
inline namespace ms
{
struct ChannelOption
{
    std::string text;           // "Input 1", "Inputs 1+2 (stereo)"; a device's own names when they say more:
                                // "1: Bass DI", "Inputs 1+2 (stereo): Bass DI / Bass Mic"
    std::vector<int> channels;  // 0-based device channels, 1 (mono) or 2 (stereo)
    int bank = 0;               // which bank of 16 (only used when there are more than 16 channels)
};
constexpr int bankSize = 16;
std::vector<ChannelOption> channelOptions (const std::vector<std::string>& inputChannelNames);
// The option with these channels (-1 if none): restoring the last choice.
int findOption (const std::vector<ChannelOption>&, const std::vector<int>& channels);
std::string channelsText (const std::vector<int>& channels);   // "1", "1+2" (stored in the settings)
std::vector<int> channelsFrom (const std::string& text);

struct Format
{
    double rate = 48000.0;
    int bits = 24;
};
constexpr double defaultRate = 48000.0;
constexpr int defaultBits = 24;
// rates: what the device offers (empty = unknown: 48 kHz); deviceBits: its bit depth (0 = unknown: 24).
Format chooseFormat (const std::vector<double>& rates, int deviceBits);
// 1.3.0: the file's bits when the user chose them (16, 24 or 32 = float); 0 or anything else: chooseFormat's
int chooseBits (int wantedBits, int deviceBits);
std::string formatText (const Format&, int channels);   // "48 kHz, 24-bit, stereo"

std::string recordingName (std::chrono::system_clock::time_point);   // (local time)
// A name the file can have ("/" and ":" -> "-", no leading dot, no ".wav" twice); empty -> recordingName (now).
std::string safeName (const std::string&);
std::filesystem::path uniqueFile (const std::filesystem::path& folder, const std::string& name);   // <name>.wav, <name> 2.wav ...
} // namespace ms
} // namespace audioinputs
