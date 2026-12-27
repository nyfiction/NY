#include "CoreAudioInfo.h"
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

namespace audioinputs::ms::coreaudio
{
namespace
{
    AudioObjectPropertyAddress address (AudioObjectPropertySelector s, AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal,
                                        AudioObjectPropertyElement element = kAudioObjectPropertyElementMain)
    {
        return { s, scope, element };
    }

    std::string fromCF (CFStringRef s)
    {
        if (s == nullptr) return {};
        if (const char* fast = CFStringGetCStringPtr (s, kCFStringEncodingUTF8)) return fast;
        const auto length = CFStringGetMaximumSizeForEncoding (CFStringGetLength (s), kCFStringEncodingUTF8) + 1;
        std::string out ((size_t) length, '\0');
        if (! CFStringGetCString (s, out.data(), length, kCFStringEncodingUTF8)) return {};
        out.resize (std::char_traits<char>::length (out.c_str()));
        return out;
    }

    std::string stringProperty (AudioObjectID id, const AudioObjectPropertyAddress& a)
    {
        CFStringRef s = nullptr;
        UInt32 size = sizeof (s);
        if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, &s) != noErr || s == nullptr) return {};
        auto r = fromCF (s);
        CFRelease (s);
        return r;
    }

    template <typename T>
    std::vector<T> listProperty (AudioObjectID id, const AudioObjectPropertyAddress& a)
    {
        UInt32 size = 0;
        if (AudioObjectGetPropertyDataSize (id, &a, 0, nullptr, &size) != noErr || size == 0) return {};
        std::vector<T> out (size / sizeof (T));
        if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, out.data()) != noErr) return {};
        out.resize (size / sizeof (T));
        return out;
    }
}

std::vector<AudioObjectID> devices() { return listProperty<AudioObjectID> (kAudioObjectSystemObject, address (kAudioHardwarePropertyDevices)); }

std::string nameOf (AudioObjectID id) { return stringProperty (id, address (kAudioObjectPropertyName)); }

int inputsOf (AudioObjectID id)
{
    const auto a = address (kAudioDevicePropertyStreamConfiguration, kAudioObjectPropertyScopeInput);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (id, &a, 0, nullptr, &size) != noErr || size == 0) return 0;
    auto data = std::make_unique<std::byte[]> (size);
    auto* list = reinterpret_cast<AudioBufferList*> (data.get());
    if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, list) != noErr) return 0;
    int n = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
        n += (int) list->mBuffers[i].mNumberChannels;
    return n;
}

std::string transportOf (AudioObjectID id)
{
    const auto a = address (kAudioDevicePropertyTransportType);
    UInt32 t = 0, size = sizeof (t);
    if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, &t) != noErr) return "Unknown";
    switch (t)
    {
        case kAudioDeviceTransportTypeBuiltIn: return "Built-in";
        case kAudioDeviceTransportTypeAggregate: return "Aggregate";
        case kAudioDeviceTransportTypeVirtual: return "Virtual";
        case kAudioDeviceTransportTypePCI: return "PCI";
        case kAudioDeviceTransportTypeUSB: return "USB";
        case kAudioDeviceTransportTypeFireWire: return "FireWire";
        case kAudioDeviceTransportTypeBluetooth: return "Bluetooth";
        case kAudioDeviceTransportTypeBluetoothLE: return "Bluetooth LE";
        case kAudioDeviceTransportTypeHDMI: return "HDMI";
        case kAudioDeviceTransportTypeDisplayPort: return "DisplayPort";
        case kAudioDeviceTransportTypeAirPlay: return "AirPlay";
        case kAudioDeviceTransportTypeAVB: return "AVB";
        case kAudioDeviceTransportTypeThunderbolt: return "Thunderbolt";
        case kAudioDeviceTransportTypeContinuityCaptureWired:
        case kAudioDeviceTransportTypeContinuityCaptureWireless: return "Continuity";
        default: return "Unknown";
    }
}

AudioObjectID find (const std::string& name)
{
    for (auto id : devices())
        if (nameOf (id) == name) return id;
    return 0;
}

std::vector<std::string> inputChannelNames (AudioObjectID id)
{
    std::vector<std::string> out;
    const int n = inputsOf (id);
    for (int c = 0; c < n; ++c)
        out.push_back (stringProperty (id, address (kAudioObjectPropertyElementName, kAudioObjectPropertyScopeInput, (UInt32) c + 1)));
    return out;
}

int inputBits (AudioObjectID id)
{
    const auto streams = listProperty<AudioStreamID> (id, address (kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput));
    if (streams.empty()) return 0;
    AudioStreamBasicDescription d {};
    UInt32 size = sizeof (d);
    const auto a = address (kAudioStreamPropertyPhysicalFormat);
    if (AudioObjectGetPropertyData (streams.front(), &a, 0, nullptr, &size, &d) != noErr) return 0;
    return (int) d.mBitsPerChannel;
}

AudioObjectID findInput (const std::string& name)
{
    for (auto id : devices())
        if (nameOf (id) == name && inputsOf (id) > 0) return id;
    return 0;
}

double rateOf (AudioObjectID id)
{
    const auto a = address (kAudioDevicePropertyNominalSampleRate);
    Float64 rate = 0;
    UInt32 size = sizeof (rate);
    return AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, &rate) == noErr ? rate : 0.0;
}

double switchRate (AudioObjectID id, double rate)
{
    auto there = [&] { return std::abs (rateOf (id) - rate) < 0.5; };
    if (there()) return rate;
    const auto a = address (kAudioDevicePropertyNominalSampleRate);
    const Float64 wanted = rate;
    if (AudioObjectSetPropertyData (id, &a, 0, nullptr, sizeof (wanted), &wanted) == noErr)
        for (int i = 0; i < 200 && ! there(); ++i)   // (the device switches in its own time)
            std::this_thread::sleep_for (std::chrono::milliseconds (10));
    return rateOf (id);
}

std::vector<AudioObjectID> aggregateMembers (AudioObjectID id)
{
    return listProperty<AudioObjectID> (id, address (kAudioAggregateDevicePropertyActiveSubDeviceList));
}

bool aggregateHasClock (AudioObjectID id)
{
    CFStringRef uid = nullptr;
    UInt32 size = sizeof (uid);
    const auto a = address (kAudioAggregateDevicePropertyClockDevice);
    if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, &uid) != noErr || uid == nullptr) return false;
    CFRelease (uid);
    return true;
}

AudioObjectID defaultInput()
{
    const auto a = address (kAudioHardwarePropertyDefaultInputDevice);
    AudioObjectID id = 0;
    UInt32 size = sizeof (id);
    return AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, 0, nullptr, &size, &id) == noErr ? id : 0;
}
} // namespace audioinputs::ms::coreaudio
