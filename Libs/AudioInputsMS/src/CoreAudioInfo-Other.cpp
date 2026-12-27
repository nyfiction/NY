// CoreAudioInfo.h away from macOS (Windows, 1.2.0): the questions answered from makeasound's device list.
// A device's id is 1 + its index in that list (0 = none). What the list can't tell - channel names, the transport,
// the bit depth, aggregates - comes back empty: callers already treat those as unknown.
#include "CoreAudioInfo.h"
#include <MakeASound/Devices/DeviceManager.h>
#include <MakeASound/Devices/DeviceQueries.h>
#include <algorithm>

namespace audioinputs::ms::coreaudio
{
namespace
{
    std::vector<MakeASound::DeviceInfo> list()
    {
        MakeASound::DeviceManager manager;
        std::vector<MakeASound::DeviceInfo> out;
        for (auto& d : manager.getDevices()) out.push_back (d);
        return out;
    }
    MakeASound::DeviceInfo at (AudioObjectID id)
    {
        const auto all = list();
        return id >= 1 && id <= all.size() ? all[id - 1] : MakeASound::DeviceInfo {};
    }
} // namespace

std::vector<AudioObjectID> devices()
{
    std::vector<AudioObjectID> out;
    const auto all = list();
    for (size_t i = 0; i < all.size(); ++i) out.push_back ((AudioObjectID) (i + 1));
    return out;
}
std::string nameOf (AudioObjectID id) { return at (id).name; }
int inputsOf (AudioObjectID id) { return at (id).inputChannels; }
std::string transportOf (AudioObjectID) { return {}; }
AudioObjectID find (const std::string& name)
{
    const auto all = list();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == name) return (AudioObjectID) (i + 1);
    return 0;
}
std::vector<std::string> inputChannelNames (AudioObjectID id) { return std::vector<std::string> ((size_t) std::max (0, inputsOf (id))); }
int inputBits (AudioObjectID) { return 0; }
AudioObjectID findInput (const std::string& name)
{
    const auto all = list();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == name && all[i].inputChannels > 0) return (AudioObjectID) (i + 1);
    return 0;
}
double rateOf (AudioObjectID id)
{
    const auto d = at (id);
    return d.isValid() ? (double) MakeASound::getCurrentSampleRate (d) : 0.0;
}
double switchRate (AudioObjectID, double rate) { return rate; }
std::vector<AudioObjectID> aggregateMembers (AudioObjectID) { return {}; }
bool aggregateHasClock (AudioObjectID) { return true; }
AudioObjectID defaultInput()
{
    const auto all = list();
    const auto named = MakeASound::getDefaultDeviceName (true);
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].inputChannels > 0 && (all[i].isDefaultInput || (! named.empty() && all[i].name == named))) return (AudioObjectID) (i + 1);
    return 0;
}
} // namespace audioinputs::ms::coreaudio
