// Writing files safely: every file goes to a temp file in the same folder first, then is moved over the target, so a
// crash or a full disk never leaves half a file under the real name.

#pragma once

#include "Json.h"
#include <filesystem>
#include <string>
#include <vector>

namespace samplecore
{
using Channels = std::vector<std::vector<float>>;

// A WAV of `ch` (each channel the same length) at `rate`: `bits` 16 / 24 / 32 integer, or 32-bit float if `isFloat`.
// A float becomes a whole number clipped to +-1, scaled by 2^31 - 1 and rounded, then cut to the depth's top bits.
bool writeWav (const std::filesystem::path&, const Channels& ch, double rate, int bits, bool isFloat, std::string& error);

// UTF-8 text with "\r\n" line endings (every "\n" or "\r\n" becomes "\r\n", as these files have always been).
bool writeText (const std::filesystem::path&, const std::string& text, std::string& error);

// Indented JSON, numbers with at most 4 decimals (no 27.998999999999999). See Json.h.
std::string toJson (const json::Value&);
} // namespace samplecore
