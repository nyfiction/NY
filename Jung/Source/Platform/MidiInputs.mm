#include "MidiInputs.h"
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>
#include <mutex>

namespace jung
{
namespace platform
{
double millisecondsNow()
{
    static const double msPerTick = []
    {
        mach_timebase_info_data_t info {};
        mach_timebase_info (&info);
        return (double) info.numer / (double) info.denom / 1.0e6;
    }();
    return (double) mach_absolute_time() * msPerTick;
}
}

namespace
{
    std::string stringProperty (MIDIObjectRef object, CFStringRef property)
    {
        CFStringRef value = nullptr;
        if (MIDIObjectGetStringProperty (object, property, &value) != noErr || value == nullptr)
            return {};
        char buffer[512] {};
        std::string out;
        if (CFStringGetCString (value, buffer, sizeof (buffer), kCFStringEncodingUTF8))
            out = buffer;
        CFRelease (value);
        return out;
    }

    bool startsWithIgnoringCase (const std::string& s, const std::string& prefix)
    {
        if (prefix.size() > s.size())
            return false;
        for (size_t i = 0; i < prefix.size(); ++i)
            if (std::tolower ((unsigned char) s[i]) != std::tolower ((unsigned char) prefix[i]))
                return false;
        return true;
    }

    std::string trimEnd (std::string s)
    {
        while (! s.empty() && (unsigned char) s.back() <= ' ')
            s.pop_back();
        return s;
    }

    // An endpoint's own name; for a device's port its device's name (a device with one port), or "device port".
    std::string endpointName (MIDIEndpointRef endpoint, bool external)
    {
        MIDIEntityRef entity = 0;
        MIDIEndpointGetEntity (endpoint, &entity);
        std::string name = stringProperty (endpoint, kMIDIPropertyName);
        if (entity == 0)
            return name;   // a virtual source
        if (name.empty())
            name = stringProperty (entity, kMIDIPropertyName);
        MIDIDeviceRef device = 0;
        MIDIEntityGetDevice (entity, &device);
        if (device == 0)
            return name;
        const std::string deviceName = stringProperty (device, kMIDIPropertyName);
        if (deviceName.empty())
            return name;
        if (external && MIDIDeviceGetNumberOfEntities (device) < 2)
            return deviceName;
        if (! startsWithIgnoringCase (name, deviceName))
            return trimEnd (deviceName + " " + name);
        return name;
    }

    // A source's name as the user knows it: the names of what is connected to it (an external keyboard wired to a
    // MIDI interface), else its own.
    std::string sourceName (MIDIEndpointRef source)
    {
        std::string names;
        CFDataRef connections = nullptr;
        MIDIObjectGetDataProperty (source, kMIDIPropertyConnectionUniqueID, &connections);
        if (connections != nullptr)
        {
            const auto count = (int) CFDataGetLength (connections) / (int) sizeof (MIDIUniqueID);
            const auto* ids = reinterpret_cast<const SInt32*> (CFDataGetBytePtr (connections));
            for (int i = 0; i < count; ++i)
            {
                const auto uid = (MIDIUniqueID) CFSwapInt32BigToHost ((uint32_t) ids[i]);
                MIDIObjectRef object = 0;
                MIDIObjectType type {};
                if (MIDIObjectFindByUniqueID (uid, &object, &type) != noErr)
                    continue;
                const bool externalPort = type == kMIDIObjectType_ExternalSource || type == kMIDIObjectType_ExternalDestination;
                const auto name = externalPort ? endpointName ((MIDIEndpointRef) object, true) : stringProperty (object, kMIDIPropertyName);
                if (! name.empty())
                    names += (names.empty() ? "" : ", ") + name;
            }
            CFRelease (connections);
        }
        return names.empty() ? endpointName (source, false) : names;
    }
}

struct MidiInputWatcher::Impl
{
    NoteFn onNote;
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    std::vector<std::string> names;   // per connected source (its refCon is the index)

    static void read (const MIDIPacketList* list, void* readRef, void* sourceRef)
    {
        auto* self = static_cast<Impl*> (readRef);
        const auto index = (size_t) reinterpret_cast<uintptr_t> (sourceRef);
        if (index >= self->names.size())
            return;
        const double now = platform::millisecondsNow();
        const MIDIPacket* packet = &list->packet[0];
        for (UInt32 p = 0; p < list->numPackets; ++p)
        {
            for (UInt16 i = 0; i + 2 < packet->length; ++i)
            {
                const uint8_t status = packet->data[i];
                if ((status & 0xf0) == 0x90 && packet->data[i + 2] != 0)
                {
                    self->onNote (self->names[index], packet->data[i + 1] & 127, (status & 15) + 1, now);
                    i += 2;
                }
                else if (status >= 0x80 && status < 0xf0)
                    i += ((status & 0xf0) == 0xc0 || (status & 0xf0) == 0xd0) ? 1 : 2;
            }
            packet = MIDIPacketNext (packet);
        }
    }
};

MidiInputWatcher::MidiInputWatcher (NoteFn onNote)
    : impl (std::make_unique<Impl>())
{
    impl->onNote = std::move (onNote);
    if (MIDIClientCreate (CFSTR ("Jung"), nullptr, nullptr, &impl->client) != noErr)
        return;
    if (MIDIInputPortCreate (impl->client, CFSTR ("Jung keyboards"), &Impl::read, impl.get(), &impl->port) != noErr)
        return;
    const auto n = (int) MIDIGetNumberOfSources();
    impl->names.reserve ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const MIDIEndpointRef source = MIDIGetSource ((ItemCount) i);
        impl->names.push_back (sourceName (source));
        MIDIPortConnectSource (impl->port, source, reinterpret_cast<void*> ((uintptr_t) i));
    }
    opened = n;   // the inputs there were (a new one plugged in later reopens the watcher)
}

MidiInputWatcher::~MidiInputWatcher()
{
    if (impl->port != 0)
        MIDIPortDispose (impl->port);
    if (impl->client != 0)
        MIDIClientDispose (impl->client);
}

int MidiInputWatcher::deviceCount()
{
    return (int) MIDIGetNumberOfSources();
}

std::vector<std::string> MidiInputWatcher::deviceNames()
{
    std::vector<std::string> out;
    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); ++i)
        out.push_back (sourceName (MIDIGetSource (i)));
    return out;
}
} // namespace jung
