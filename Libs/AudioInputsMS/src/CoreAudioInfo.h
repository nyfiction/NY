// What Core Audio says about devices that makeasound doesn't: names by id, input counts, channel names, transport
// types, bit depth, aggregates' members and clock, the default input. Internal.
// Not on macOS (Windows, 1.2.0): the same questions answered from makeasound's own device list (CoreAudioInfo-Other.cpp).
#pragma once

#if defined (__APPLE__)
 #include <CoreAudio/CoreAudio.h>
#else
 #include <cstdint>
using AudioObjectID = std::uint32_t;   // elsewhere (CoreAudioInfo-Other.cpp): 1 + the device's makeasound index
#endif
#include <string>
#include <vector>

namespace audioinputs::ms::coreaudio
{
std::vector<AudioObjectID> devices();
std::string nameOf (AudioObjectID);
int inputsOf (AudioObjectID);
std::string transportOf (AudioObjectID);
AudioObjectID find (const std::string& name);         // 0: none
std::vector<std::string> inputChannelNames (AudioObjectID);   // as many as inputsOf (empty strings where unnamed)
int inputBits (AudioObjectID);                         // 0: unknown
std::vector<AudioObjectID> aggregateMembers (AudioObjectID);
bool aggregateHasClock (AudioObjectID);
AudioObjectID defaultInput();
} // namespace audioinputs::ms::coreaudio
