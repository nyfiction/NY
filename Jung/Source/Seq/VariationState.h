// Saving and loading the variation store with the song (message thread / state restore).
//
//   <VARIATIONS seed="1234567890" generations="0,0,3,0,..." data="<packed zlib>"/>
//
// data (version 1): "JVAR", u8 version, u32 entry count, then per entry:
//   u8 pattern, i64 key, u8 hit count, then per hit: f32 pos, f32 velocity, i8 voice, i8 layer,
//   i8 slice, u8 accent (numbers little endian). zlib level 9, in the packed text form (StateXml.h).
// Plain C++ since 1.0.2 (was a JUCE ValueTree).

#pragma once

#include "VariationStore.h"
#include "../StateXml.h"
#include <memory>
#include <string>

namespace jung
{
xml::Element variationsToElement (const VariationStore&);

// A new, unpublished store. A missing or unreadable element gives an empty store with a new
// random seed (and `error` says why, if the element was there but broken).
std::unique_ptr<VariationStore> variationsFromElement (const xml::Element* element, std::string& error);

uint64_t newInstanceSeed();

inline constexpr const char* variationsTag = "VARIATIONS";
} // namespace jung
