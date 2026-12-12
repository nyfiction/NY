#pragma once
// Reading and writing audio files (no JUCE since 0.42.0: AudioFiles.h). Reads WAV, AIFF, FLAC, and through macOS
// MP3, AAC / M4A, CAF, Ogg. Writes WAV, AIFF, FLAC (libFLAC), AAC (.m4a, Apple's encoder) and MP3 (LAME). Saving goes
// to a hidden temporary file next to the target first, then replaces it, so a failed save never damages the original.
#include "EditOps.h"
#include "Markers.h"
#include <filesystem>
#include <string>
#include <vector>

namespace wuv
{
struct LoadedAudio
{
    Buffer audio;
    double sampleRate = 0.0;
    int bitsPerSample = 16;
    bool floatingPoint = false;
    std::string formatName;    // "WAV", "AIFF", "FLAC", "MP3", "AAC", "CAF", "Ogg"
    Markers markers;           // from a WAV's cue points / regions or an AIFF's markers
    std::string error;         // empty when it worked
    bool ok() const { return error.empty(); }
};
LoadedAudio loadAudioFile (const std::filesystem::path&);
// The extensions Wuv opens, for the Open dialog: "*.wav;*.aif;..."
std::string readableWildcard();
bool isReadable (const std::filesystem::path&);

enum class FileKind { wav, aiff, flac, mp3, aac };
std::string extensionFor (FileKind);    // ".wav", ".aif", ".flac", ".mp3", ".m4a"
std::string nameFor (FileKind);          // "WAV", "AIFF", "FLAC", "MP3", "AAC"
FileKind kindForName (const std::string& formatName);   // the file's own format -> what Save writes (MP3 -> mp3...)

struct SaveOptions
{
    FileKind kind = FileKind::wav;
    int bitsPerSample = 24;     // WAV / AIFF: 16, 24, 32 (32 = float for WAV, int for AIFF - works since 0.42.0); FLAC: 16, 24
    bool dither = true;         // when going to 16 / 24 bits
    // MP3: constant bitrate (kbps), or variable (quality 0 best .. 9 smallest)
    bool mp3Vbr = false;
    int mp3Bitrate = 256;
    int mp3VbrQuality = 2;
    int aacBitrate = 256;       // kbps
    double sampleRate = 0;      // 0 = the audio's own rate; else resampled on the way out (markers move with it) - 0.15.0
    Markers markers;            // saved in WAV (markers and regions) and AIFF (markers; regions as their start)
};
// Export Regions: each region to its own file in `folder`, named "<baseName> - 01 <region name>.<ext>"; markers
// inside a region go with it. Never overwrites: an existing name gets " (2)". Returns the files written; problems
// are added to `errors`.
std::vector<std::filesystem::path> exportRegions (const Buffer&, double sampleRate, const Markers&, const std::filesystem::path& folder,
                                                  const std::string& baseName, const SaveOptions&, std::vector<std::string>& errors);
// Whether a kind of file keeps markers / regions
bool keepsMarkers (FileKind);
bool keepsRegions (FileKind);
// Returns an empty string if it worked, else what went wrong
std::string saveAudioFile (const Buffer&, double sampleRate, const std::filesystem::path&, const SaveOptions&);
// The rates offered for a kind of file (MP3 / AAC: 44.1 and 48 kHz; the others 44.1 to 192 kHz)
std::vector<double> sampleRatesFor (FileKind);
} // namespace wuv
