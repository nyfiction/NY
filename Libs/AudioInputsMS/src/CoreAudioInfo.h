// What Core Audio says about devices that makeasound doesn't: names by id, input counts, channel names, transport
// types, bit depth, aggregates' members and clock, the default input. Internal.
#pragma once

#include <CoreAudio/CoreAudio.h>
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
