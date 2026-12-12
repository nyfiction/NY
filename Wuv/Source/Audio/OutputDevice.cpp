#include "OutputDevice.h"
#include "Player.h"
#include "Core/DeviceNames.h"
#include "Core/Settings.h"
#include "Core/Xml.h"
#include <eacp/Core/Threads/EventLoop.h>
#include <algorithm>
#include <MakeASound/Devices/DeviceManager.h>
#include <MakeASound/Devices/DeviceQueries.h>
#if defined (__APPLE__)
 #include <CoreAudio/CoreAudio.h>
#endif
#include <atomic>
#include <cmath>

namespace MS = MakeASound;

namespace wuv
{
struct OutputDevice::Impl
{
    Impl (OutputDevice& o, Player& p, Settings& s) : owner (std::make_shared<OutputDevice*> (&o)), player (p), settings (s) {}
    ~Impl() { *owner = nullptr; }

    // (copied into what runs later on the message thread: the device may be gone by then - then it holds null)
    std::shared_ptr<OutputDevice*> owner;
    Player& player;
    Settings& settings;
    MS::DeviceManager devices;
    MS::DeviceInfo open;                       // the device playing (invalid: none)
    std::string chosen;                        // the user's device (when not following macOS)
    int first = 0, wantedRate = 0, wantedBlock = 0;

    // render() only runs between prepare() and the next change; a block at another rate than prepared (the device
    // was re-opened by the OS at a new rate) plays silence and asks the message thread to prepare again
    std::atomic<bool> ready { false };
    std::atomic<int> preparedRate { 0 };
    std::atomic<bool> reprepareAsked { false };
    std::atomic<int> testLeft { 0 };
    double testPhase = 0.0;

    MS::Vector<MS::DeviceInfo> outputs() const
    {
        MS::Vector<MS::DeviceInfo> list;
        for (const auto& d : devices.getDevices())
            if (d.outputChannels > 0) list.add (d);
        return list;
    }

    MS::DeviceInfo find (const std::string& name) const
    {
        for (const auto& d : outputs())
            if (std::string (d.name) == name) return d;
        return {};
    }

    MS::DeviceInfo systemDevice() const
    {
        // Core Audio's own answer settles which device is the default (see DeviceQueries.h)
        const std::string name (MS::getDefaultDeviceName (false));
        if (! name.empty())
            if (auto d = find (name); d.isValid()) return d;
        return devices.getDefaultOutputDevice();
    }

    void callback (MS::AudioCallbackInfo& info)
    {
        auto* const* out = info.outputChannels;
        const int n = info.numOutputs, ns = info.numSamples;
        if (! ready.load() || info.sampleRate != preparedRate.load())
        {
            for (int c = 0; c < n; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + ns, 0.0f);
            if (ready.load() && ! reprepareAsked.exchange (true))
            {
                ready = false;
                auto o = owner;
                eacp::Threads::callAsync ([o] { if (auto* d = *o) d->impl->prepare(); });
            }
            return;
        }
        player.render (out, n, ns);
        if (int left = testLeft.load(); left > 0)
        {
            const double step = 440.0 / info.sampleRate;
            for (int i = 0; i < ns && left > 0; ++i, --left)
            {
                const float v = 0.2f * (float) std::sin (testPhase * (2.0 * 3.14159265358979323846))
                              * std::min (1.0f, (float) left / 2000.0f);   // (faded out at the end)
                testPhase += step;
                if (testPhase >= 1.0) testPhase -= 1.0;
                for (int c = 0; c < n; ++c) if (out[c] != nullptr) out[c][i] += v;
            }
            testLeft = left;
        }
    }

    void prepare()
    {
        const int rate = devices.getStreamSampleRate();
        if (rate <= 0) return;
        player.prepare ((double) rate, devices.getStreamBlockSize());
        preparedRate = rate;
        reprepareAsked = false;
        ready = true;
    }

    void reopen (bool followSystem)
    {
        ready = false;
        devices.stop();
        open = followSystem ? systemDevice() : find (chosen);
        if (! open.isValid() && ! followSystem) open = systemDevice();   // the chosen device is gone: macOS's
        if (! open.isValid()) return;
        const int firstChannel = followSystem ? 0 : std::clamp (first, 0, std::max (0, open.outputChannels - 1));
        auto config = MS::StreamConfig {};
        config.output = MS::StreamParameters { open, false, std::min (2, open.outputChannels - firstChannel), firstChannel };
        const int current = MS::getCurrentSampleRate (open);
        config.sampleRate = wantedRate > 0 && MS::deviceSupportsSampleRate (open, wantedRate) ? wantedRate
                          : current > 0 ? current : open.preferredSampleRate;
        config.maxBlockSize = wantedBlock > 0 ? wantedBlock : 512;
        const auto error = devices.start (config, [this] (MS::AudioCallbackInfo& info) { callback (info); });
        if (error != MS::Error::NoError)
        {
            (void) error;   // (the device did not open: nothing plays; the status bar shows "no output")
            open = {};
            return;
        }
        prepare();
    }
};

// macOS tells us when its output changes (System Settings, a headphone plugged in ...): on its own thread, so the
// change is handed to the message thread, and only if the OutputDevice still exists. (Windows: System Output is the
// default device when the output opens; a change there is picked up the next time it opens.)
#if defined (__APPLE__)
namespace
{
const AudioObjectPropertyAddress defaultOutputAddress { kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal,
                                                         kAudioObjectPropertyElementMain };
OSStatus defaultOutputChanged (AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* context)
{
    auto o = static_cast<OutputDevice::Impl*> (context)->owner;   // a copy (the pointer is read on the message thread only)
    eacp::Threads::callAsync ([o] { if (auto* d = *o) d->systemOutputChanged(); });
    return noErr;
}
} // namespace
#endif

OutputDevice::OutputDevice (Player& p, Settings& s)
{
    impl = std::make_unique<Impl> (*this, p, s);
    auto& st = impl->settings;
    system = st.getBoolValue ("audioOutputSystem", true);
    impl->chosen = st.getValue ("outputDevice");
    impl->first = st.getIntValue ("outputFirstChannel", 0);
    impl->wantedRate = st.getIntValue ("outputRate", 0);
    impl->wantedBlock = st.getIntValue ("outputBlock", 0);
    if (impl->chosen.empty())
        if (auto xml = xml::parse (st.getValue ("audioOutput")))   // JUCE's state, from 0.29.0 - 0.34.0
        {
            impl->chosen = xml->get ("audioOutputDeviceName");
            impl->wantedRate = (int) std::lround (xml->getNumber ("audioDeviceRate"));
            impl->wantedBlock = (int) xml->getNumber ("audioDeviceBufferSize");
            const auto bits = xml->get ("audioDeviceOutChans");   // "11" / "1100": rightmost = output 1
            const auto last = bits.rfind ('1');
            impl->first = last != std::string::npos ? ((int) (bits.size() - 1 - last) / 2) * 2 : 0;
        }
    impl->reopen (system);
#if defined (__APPLE__)
    AudioObjectAddPropertyListener (kAudioObjectSystemObject, &defaultOutputAddress, &defaultOutputChanged, impl.get());
#endif
}

OutputDevice::~OutputDevice()
{
#if defined (__APPLE__)
    AudioObjectRemovePropertyListener (kAudioObjectSystemObject, &defaultOutputAddress, &defaultOutputChanged, impl.get());
#endif
    impl->devices.stop();
}

std::vector<std::string> OutputDevice::deviceNames()
{
    std::vector<std::string> names;
    for (const auto& d : impl->outputs())
        if (! isHiddenDeviceName (d.name)) names.push_back (d.name);
    return names;
}

std::string OutputDevice::systemDeviceName() { return impl->systemDevice().name; }

std::string OutputDevice::currentName() const { return impl->open.isValid() ? std::string (impl->open.name) : std::string ("no output"); }

void OutputDevice::useSystem() { system = true; impl->reopen (true); if (onChange) onChange(); }

void OutputDevice::useDevice (const std::string& name)
{
    system = false;
    if (name != impl->chosen) impl->first = 0;
    impl->chosen = name;
    impl->reopen (false);
    if (onChange) onChange();
}

void OutputDevice::useChannels (int firstOfPair) { impl->first = std::max (0, firstOfPair); impl->reopen (system); if (onChange) onChange(); }
void OutputDevice::useRate (double rate) { impl->wantedRate = (int) std::lround (rate); impl->reopen (system); if (onChange) onChange(); }
void OutputDevice::useBufferSize (int samples) { impl->wantedBlock = samples; impl->reopen (system); if (onChange) onChange(); }

void OutputDevice::playTestSound() { impl->testLeft = std::max (1, impl->preparedRate.load()); }   // 1 s

int OutputDevice::outputCount() const { return impl->open.isValid() ? impl->open.outputChannels : 0; }
int OutputDevice::firstChannel() const { return system ? 0 : std::clamp (impl->first, 0, std::max (0, outputCount() - 1)); }

std::vector<int> OutputDevice::sampleRates() const
{
    std::vector<int> rates;
    for (int r : impl->open.sampleRates) if (std::find (rates.begin(), rates.end(), r) == rates.end()) rates.push_back (r);
    std::sort (rates.begin(), rates.end());
    return rates;
}

int OutputDevice::currentRate() const { return impl->devices.getStreamSampleRate(); }

std::vector<int> OutputDevice::bufferSizes() const
{
    std::vector<int> sizes;
    auto add = [&] (int b) { if (b > 0 && std::find (sizes.begin(), sizes.end(), b) == sizes.end()) sizes.push_back (b); };
    if (impl->open.isValid())
        for (int b : MS::getSupportedBlockSizes (impl->open)) add (b);
    add (currentBufferSize());
    std::sort (sizes.begin(), sizes.end());
    return sizes;
}

int OutputDevice::currentBufferSize() const { return impl->devices.getStreamBlockSize(); }

void OutputDevice::systemOutputChanged()
{
    if (system && std::string (impl->systemDevice().name) != std::string (impl->open.name)) impl->reopen (true);
    if (onChange) onChange();
}

void OutputDevice::save()
{
    auto& st = impl->settings;
    st.setValue ("audioOutputSystem", system);
    st.setValue ("outputDevice", impl->chosen);
    st.setValue ("outputFirstChannel", impl->first);
    st.setValue ("outputRate", impl->wantedRate);
    st.setValue ("outputBlock", impl->wantedBlock);
    st.removeValue ("audioOutput");
}
} // namespace wuv
