#include "HeardTime/HeardTime.h"

#if defined(__APPLE__)
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <vector>

namespace ny
{
namespace
{
template <typename T>
T valueOf (AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope, T fallback)
{
    AudioObjectPropertyAddress address { selector, scope, 0 };
    T value = fallback;
    UInt32 size = sizeof (T);
    return AudioObjectGetPropertyData (object, &address, 0, nullptr, &size, &value) == noErr ? value : fallback;
}

std::vector<AudioObjectID> objectsOf (AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope)
{
    AudioObjectPropertyAddress address { selector, scope, 0 };
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (object, &address, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> ids (size / sizeof (AudioObjectID));
    if (ids.empty() || AudioObjectGetPropertyData (object, &address, 0, nullptr, &size, ids.data()) != noErr) return {};
    ids.resize (size / sizeof (AudioObjectID));
    return ids;
}
} // namespace

OutputDevice outputDevice()
{
    // the output device running in this process: the host's own choice, which may not be the system's default
    AudioObjectID device = kAudioObjectUnknown;
    for (auto id : objectsOf (kAudioObjectSystemObject, kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal))
        if (valueOf<UInt32> (id, kAudioDevicePropertyDeviceIsRunning, kAudioObjectPropertyScopeOutput, 0) != 0
            && ! objectsOf (id, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput).empty())
        {
            device = id;
            break;
        }
    if (device == kAudioObjectUnknown)
        device = valueOf<AudioObjectID> (kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice,
                                         kAudioObjectPropertyScopeGlobal, kAudioObjectUnknown);
    if (device == kAudioObjectUnknown) return {};
    const double rate = valueOf<Float64> (device, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, 0.0);
    if (rate <= 0.0) return {};
    const auto streams = objectsOf (device, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput);
    const UInt32 wait = valueOf<UInt32> (device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, 0)
                      + valueOf<UInt32> (device, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput, 0)
                      + (streams.empty() ? 0 : valueOf<UInt32> (streams[0], kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal, 0));
    return { valueOf<UInt32> (device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, 0) / rate, wait / rate };
}

bool hostRendersAhead()
{
    static const bool ahead = []
    {
        const auto bundle = CFBundleGetMainBundle();
        const auto id = bundle != nullptr ? CFBundleGetIdentifier (bundle) : nullptr;
        if (id == nullptr) return false;
        for (auto name : { CFSTR ("com.apple.logic"), CFSTR ("com.apple.garageband"), CFSTR ("com.apple.mainstage") })
            if (CFStringHasPrefix (id, name)) return true;
        return false;
    }();
    return ahead;
}
} // namespace ny

#else

namespace ny
{
OutputDevice outputDevice() { return {}; }   // (unknown: one block is assumed)
bool hostRendersAhead() { return false; }
} // namespace ny

#endif
