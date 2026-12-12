#pragma once
// Save presets (1.0.7, the owner): ready settings for the bottom bar's Save - format, sample rate and bits or bitrate -
// next to the format, rate and bits menus. "Custom" is whatever the user set by hand. The last choice is remembered
// for every file opened or recorded after it; applying the ACX chain chooses "MP3 (ACX)". Shared with the web version.
#include "FileIO.h"
#include <string>
#include <vector>

namespace wuv
{
struct SavePreset
{
    std::string name;
    FileKind kind;
    double sampleRate;   // 0: the audio's own rate
    int bits;            // WAV / AIFF / FLAC; 0: the audio's own
    int kbps;            // MP3 / AAC (constant bitrate)
    std::string about;   // (a tooltip)
};
const std::vector<SavePreset>& savePresets();
const SavePreset* savePresetNamed (const std::string&);
inline constexpr const char* defaultSavePreset = "WAV (Best)";
inline constexpr const char* acxSavePreset = "MP3 (ACX)";
inline constexpr const char* acxChainName = "Audiobook (ACX / Audible)";

// What the audio is: its rate, bits and whether it's floating point (its own settings for "Best")
struct AudioTraits { double sampleRate = 48000; int bits = 24; bool floating = false; };
// The audio's own settings in a format (as each tab started before presets): its rate (lossy: 44.1 or 48 kHz), its bits
void useOwnSettings (SaveOptions&, FileKind, const AudioTraits&);
void applySavePreset (const SavePreset&, SaveOptions&, const AudioTraits&);
// The preset these settings are, or "" (Custom)
std::string matchingSavePreset (const SaveOptions&, const AudioTraits&);
// Custom settings as text and back ("mp3 44100 256 cbr" / "wav 0 24": rate 0 = the audio's own), for the settings file
std::string customSaveText (const SaveOptions&, const AudioTraits&);
bool applyCustomSaveText (const std::string&, SaveOptions&, const AudioTraits&);
} // namespace wuv
