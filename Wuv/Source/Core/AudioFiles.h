#pragma once
// Wuv's own audio file readers and writers (0.42.0, no JUCE): WAV (also RF64 and WAVE_FORMAT_EXTENSIBLE) and AIFF /
// AIFF-C in plain C++, FLAC through libFLAC, and everything else macOS can decode (MP3, AAC / M4A, CAF, Ogg ...)
// through AudioToolbox's ExtAudioFile (Mac only: the web version decodes those in the browser). FileIO.cpp picks
// one by the file's first bytes and handles the rest (temporary file, resampling, dither, Export Regions).
//
// Sample conversion, the same for every format (so files match what earlier versions wrote):
//   reading: an integer sample v of b bits -> v / 2^(b-1); unsigned 8-bit -> (v - 128) / 128; floats as they are.
//   writing: x x 2^(b-1), rounded to the nearest integer, limited to +-(2^(b-1) - 1) (the exact inverse of reading).
#include "EditOps.h"
#include "Markers.h"
#include <filesystem>
#include <functional>
#include <string>

namespace wuv::audiofile
{
namespace fs = std::filesystem;

struct Decoded
{
    Buffer audio;
    double sampleRate = 0.0;
    int bitsPerSample = 16;
    bool floatingPoint = false;
    Markers markers;              // WAV: cue points + labels + region lengths; AIFF: MARK chunk (points only)
    std::string error;            // empty when it worked
};

enum class Container { unknown, wav, aiff, flac };
Container sniff (const fs::path&);       // by the first bytes: RIFF / RF64 / BW64 -> wav, FORM -> aiff, fLaC -> flac

Decoded readWav (const fs::path&);
Decoded readAiff (const fs::path&);
Decoded readFlac (const fs::path&);
// MP3, AAC, CAF, Ogg ... via macOS (formatName gets "CAF" etc. from the caller). Not on the web: returns an error.
Decoded readWithSystem (const fs::path&);
bool systemDecoderAvailable();

// Called on each chunk (up to 65536 frames, a copy) before integer conversion: dither, or clamp. May be empty.
using ChunkPrep = std::function<void (Buffer& chunk)>;
constexpr int chunkFrames = 65536;

// bits: 16 / 24 / 32 (WAV 32 = float when asFloat); markers: WAV keeps points and regions
std::string writeWav (const Buffer&, double sampleRate, const fs::path&, int bits, bool asFloat, const Markers&, const ChunkPrep&);
// bits: 16 / 24 / 32 (integer); markers: AIFF keeps points only (a region is written as its start)
std::string writeAiff (const Buffer&, double sampleRate, const fs::path&, int bits, const Markers&, const ChunkPrep&);
// bits: 16 / 24; compression level 5 (libFLAC's default); 1 to 8 channels
std::string writeFlac (const Buffer&, double sampleRate, const fs::path&, int bits, const ChunkPrep&);

// The conversions above, for the writers and the tests
std::int32_t toFixed (float x, int bits);
float fromFixed (std::int32_t v, int bits);
} // namespace wuv::audiofile
