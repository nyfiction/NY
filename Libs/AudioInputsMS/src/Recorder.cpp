#include "AudioInputsMS/Recorder.h"
#include "CoreAudioInfo.h"
#include "Text.h"
#include <MakeASound/Devices/DeviceManager.h>
#include <MakeASound/Devices/DeviceQueries.h>
#include <MakeASound/Files/FileStreams.h>
#include <MakeASound/Files/WavWriter.h>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>

namespace MS = MakeASound;

namespace audioinputs::ms
{
namespace
{
#if defined (__APPLE__)
    constexpr bool switchesDevices = true;    // a wanted rate switches the device itself
#else
    constexpr bool switchesDevices = false;   // the system converts to it
#endif

    MS::DeviceInfo findInput (const MS::DeviceManager& devices, const std::string& name)
    {
        for (const auto& d : devices.getDevices())
            if (d.inputChannels > 0 && d.name == name) return d;
        return {};
    }

#if defined (__APPLE__)
    OSStatus devicesChanged (AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* context);
    const AudioObjectPropertyAddress devicesAddress { kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                                      kAudioObjectPropertyElementMain };
#endif
}

struct Recorder::Impl
{
    explicit Impl (Recorder& r) : owner (&r) {}

    std::atomic<Recorder*> owner;               // null once the Recorder is going (the listener's own thread reads it)
    MS::DeviceManager devices;
    std::string openName;
    std::vector<int> openChannels;
    bool running = false;

    // the take: the audio thread copies into the ring, the writer thread empties it into the WAV file
    std::mutex writerLock;                      // the audio thread only try-locks it
    bool active = false;
    std::vector<std::vector<float>> ring;
    size_t capacity = 0;
    std::atomic<uint64_t> written { 0 }, taken { 0 };   // frames put in / taken out, ever (the ring's place = % capacity)
    std::atomic<bool> keepWriting { false };
    std::thread thread;
    std::unique_ptr<MS::Files::FileSink> sink;
    MS::Files::WavWriter wav;

    void writerLoop (int channels)
    {
        std::vector<const float*> ptrs ((size_t) channels);
        for (;;)
        {
            const auto in = written.load(), out = taken.load();
            if (in == out)
            {
                if (! keepWriting.load()) break;
                std::this_thread::sleep_for (std::chrono::milliseconds (5));
                continue;
            }
            const size_t start = (size_t) (out % capacity);
            const int n = (int) std::min<uint64_t> ({ in - out, (uint64_t) (capacity - start), 8192 });
            for (int c = 0; c < channels; ++c) ptrs[(size_t) c] = ring[(size_t) c].data() + start;
            wav.write (ptrs.data(), n);
            taken = out + (uint64_t) n;
        }
    }
};

#if defined (__APPLE__)
namespace
{
    OSStatus devicesChanged (AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* context)
    {
        if (auto* r = static_cast<std::atomic<Recorder*>*> (context)->load())
            if (r->onDevicesChanged != nullptr) r->onDevicesChanged();
        return noErr;
    }
}
#endif

Recorder::Recorder() : impl (std::make_unique<Impl> (*this))
{
#if defined (__APPLE__)   // (elsewhere the device list is read when asked: no live notice)
    AudioObjectAddPropertyListener (kAudioObjectSystemObject, &devicesAddress, &devicesChanged, &impl->owner);
#endif
}

Recorder::~Recorder()
{
    impl->owner = nullptr;
#if defined (__APPLE__)
    AudioObjectRemovePropertyListener (kAudioObjectSystemObject, &devicesAddress, &devicesChanged, &impl->owner);
#endif
    close();
}

std::vector<std::string> Recorder::inputDevices() const
{
    std::vector<std::string> out;
    for (const auto& d : impl->devices.getDevices())
        if (d.inputChannels > 0 && std::find (out.begin(), out.end(), d.name) == out.end()) out.push_back (d.name);
    return out;
}

Recorder::DeviceInfo Recorder::describe (const std::string& name) const
{
    DeviceInfo info;
    if (! isSafeToOpen (name, &info.error)) return info;
    const auto d = findInput (impl->devices, name);
    if (! d.isValid())
    {
        info.error = "Can't use " + name;
        return info;
    }
    const auto id = coreaudio::find (name);
    info.channels = coreaudio::inputChannelNames (id);
    if ((int) info.channels.size() != d.inputChannels) info.channels.assign ((size_t) d.inputChannels, std::string());
    for (int r : d.sampleRates) info.rates.push_back ((double) r);
    info.bits = coreaudio::inputBits (id);
    info.currentRate = (double) MS::getCurrentSampleRate (d);
    return info;
}

bool Recorder::isSafeToOpen (const std::string& name, std::string* why)
{
    auto refuse = [why] (const std::string& reason) { if (why != nullptr) *why = reason; return false; };
    if (text::startsWith (name, "_JucePrivateAggregateDevice")) return refuse (name + " is a temporary device of another app");
    const auto ids = coreaudio::devices();
    if (ids.empty()) return true;   // can't tell
    for (auto id : ids)
    {
        if (coreaudio::nameOf (id) != name) continue;
        if (coreaudio::transportOf (id) != "Aggregate" || coreaudio::aggregateHasClock (id)) return true;
        return refuse (name + " (an aggregate device) has no clock device right now; it may be changing - try again in a moment");
    }
    return refuse (name + " is no longer connected");
}

std::vector<Recorder::Connection> Recorder::connections()
{
    std::vector<Connection> out;
    for (auto id : coreaudio::devices())
        if (const int n = coreaudio::inputsOf (id); n > 0)
            out.push_back ({ coreaudio::nameOf (id), coreaudio::transportOf (id), n });
    return out;
}

std::vector<std::string> Recorder::audioInterfaces() const
{
    // the interfaces makeasound can open, in its order
    std::vector<std::string> out;
    const auto all = connections();
    for (const auto& name : inputDevices())
        for (const auto& c : all)
            if (c.name == name && isAudioInterface (c.name, c.transport, c.inputs))
            {
                if (std::find (out.begin(), out.end(), name) == out.end()) out.push_back (name);
                break;
            }
    return out;
}

std::vector<int> Recorder::skippedInputsOf (const std::string& device)
{
    auto out = skippedInputs (device);
    const auto id = coreaudio::find (device);
    if (id == 0 || coreaudio::transportOf (id) != "Aggregate") return out;
    // its member devices, in order: each one's inputs follow the ones before
    int offset = 0;
    for (auto m : coreaudio::aggregateMembers (id))
    {
        for (int input : skippedInputs (coreaudio::nameOf (m)))
            out.push_back (offset + input);
        offset += coreaudio::inputsOf (m);
    }
    return out;
}

std::string Recorder::defaultInput()
{
    const auto id = coreaudio::defaultInput();
    return id != 0 ? coreaudio::nameOf (id) : std::string();
}

std::vector<double> Recorder::ratesToOffer (const std::string& device) const
{
    if (! switchesDevices) return { 44100.0, 48000.0, 88200.0, 96000.0 };   // the system converts to any of them
    auto rates = describe (device).rates;
    std::sort (rates.begin(), rates.end());
    rates.erase (std::unique (rates.begin(), rates.end()), rates.end());
    return rates;
}

double Recorder::deviceRate (const std::string& device) { return coreaudio::rateOf (coreaudio::findInput (device)); }

bool Recorder::setDeviceRate (const std::string& device, double rate)
{
    const auto id = coreaudio::findInput (device);
    return switchesDevices && id != 0 && rate > 0 && std::abs (coreaudio::switchRate (id, rate) - rate) < 0.5;
}

bool Recorder::isOpen() const { return impl->running; }

bool Recorder::open (const std::string& name, const std::vector<int>& channels, std::string& error)
{
    const double wanted = keepDeviceSettings ? 0.0 : wantedRate;
    if (impl->running && name == impl->openName && channels == impl->openChannels && wanted == openWanted
        && (wanted <= 0 || std::abs (deviceRate (name) - format.rate) < 0.5 || ! switchesDevices))   // (another app may have switched it since)
    {
        if (! writing) format.bits = chooseBits (wantedBits, coreaudio::inputBits (coreaudio::find (name)));
        return true;
    }
    close();
    if (channels.empty() || channels.size() > 2 || (channels.size() == 2 && channels[1] != channels[0] + 1) || channels[0] < 0)
    {
        error = "Choose one channel or a stereo pair";
        return false;
    }
    if (! isSafeToOpen (name, &error)) return false;
    const auto d = findInput (impl->devices, name);
    if (! d.isValid() || channels.back() >= d.inputChannels)
    {
        error = "Can't open " + name;
        return false;
    }
    std::vector<double> rates;
    for (int r : d.sampleRates) rates.push_back ((double) r);
    format = chooseFormat (rates, 0);
    if (keepDeviceSettings)
        if (const int current = MS::getCurrentSampleRate (d); current > 0)
            format.rate = current;   // as the device runs now: asking for its own rate changes nothing
    bool switched = false;
    if (wanted > 0)
    {
        const auto id = coreaudio::findInput (name);
        const double before = coreaudio::rateOf (id);
        if (const double now = coreaudio::switchRate (id, wanted); now > 0) format.rate = now;
        switched = switchesDevices && std::abs (coreaudio::rateOf (id) - before) > 0.5;
    }
    channelCount = (int) channels.size();
    binSamples = std::max (1, (int) std::lround (format.rate * binSeconds));
    binFill = 0;
    waveCount = 0;
    tapCount = 0;
    resetPeaks();

    auto config = MS::StreamConfig {};
    config.input = MS::StreamParameters { d, true, channelCount, channels[0] };
    config.sampleRate = (int) std::lround (format.rate);
    config.maxBlockSize = 512;
    auto start = [&] { return impl->devices.start (config, [this] (MS::AudioCallbackInfo& info)
                                                           { process (info.inputChannels, info.numInputs, info.numSamples); }); };
    auto result = start();
    if (result != MS::Error::NoError && switched)   // (some devices need a moment after a new rate)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (400));
        result = start();
    }
    if (result != MS::Error::NoError)
    {
        error = MS::getErrorMessage (result);
        if (error.empty()) error = "Can't open " + name;
        return false;
    }
    if (const int actual = impl->devices.getStreamSampleRate(); actual > 0 && actual != (int) std::lround (format.rate))
    {
        format.rate = actual;
        binSamples = std::max (1, (int) std::lround (format.rate * binSeconds));
    }
    format.bits = chooseBits (wantedBits, coreaudio::inputBits (coreaudio::find (name)));
    openWanted = wanted;
    impl->openName = name;
    impl->openChannels = channels;
    impl->running = true;
    return true;
}

void Recorder::close()
{
    stopWriting();
    if (impl->running)
        impl->devices.stop();   // waits for the callback to finish
    impl->running = false;
    impl->openName.clear();
    impl->openChannels.clear();
}

bool Recorder::startWriting (const std::filesystem::path& file, std::string& error)
{
    if (! impl->running)
    {
        error = "No input is open";
        return false;
    }
    stopWriting();
    std::error_code ec;
    std::filesystem::remove (file, ec);
    impl->sink = std::make_unique<MS::Files::FileSink> (MS::FilePath (file.string()));
    auto options = MS::Files::WavWriterOptions {};
    options.sampleRate = format.rate;
    options.numChannels = channelCount;
    options.bitDepth = format.bits <= 8 ? MS::Files::BitDepth::pcm8 : format.bits <= 16 ? MS::Files::BitDepth::pcm16
                     : format.bits == 32 ? MS::Files::BitDepth::float32 : MS::Files::BitDepth::pcm24;
    if (! impl->sink->isOpen() || ! impl->wav.open (*impl->sink, options))
    {
        impl->sink.reset();
        error = "Can't write " + file.string();
        return false;
    }
    impl->capacity = (size_t) std::max (8192.0, format.rate * 4.0);   // 4 s of slack
    impl->ring.assign ((size_t) channelCount, std::vector<float> (impl->capacity, 0.0f));
    impl->written = 0;
    impl->taken = 0;
    frames = 0;
    dropped = 0;
    resetPeaks();
    impl->keepWriting = true;
    impl->thread = std::thread ([this, n = channelCount] { impl->writerLoop (n); });
    {
        const std::lock_guard<std::mutex> lock (impl->writerLock);
        impl->active = true;
    }
    writing = true;
    return true;
}

void Recorder::stopWriting()
{
    writing = false;
    {
        const std::lock_guard<std::mutex> lock (impl->writerLock);   // the audio thread isn't copying while this is held
        impl->active = false;
    }
    if (impl->thread.joinable())
    {
        impl->keepWriting = false;   // the writer empties the ring, then stops
        impl->thread.join();
    }
    if (impl->sink != nullptr)
    {
        impl->wav.finish();   // the WAV header's sizes
        impl->sink->close();
        impl->sink.reset();
    }
}

float Recorder::takePeak (int channel)
{
    return peaks[(size_t) std::clamp (channel, 0, 1)].exchange (0.0f);
}

void Recorder::resetPeaks()
{
    for (size_t c = 0; c < 2; ++c)
        peaks[c] = maxPeaks[c] = 0.0f;
}

Recorder::Bin Recorder::bin (std::int64_t index) const
{
    const auto i = (size_t) (index % waveBins);
    return { waveLo[i].load(), waveHi[i].load(), waveRec[i].load() };
}

void Recorder::process (const float* const* in, int numIn, int numSamples)
{
    if (numIn < channelCount || channelCount == 0 || in == nullptr)
        return;
    const bool rec = writing.load();
    if (rec)
    {
        std::unique_lock<std::mutex> lock (impl->writerLock, std::try_to_lock);
        if (lock.owns_lock() && impl->active)
        {
            const auto w = impl->written.load(), t = impl->taken.load();
            if ((uint64_t) numSamples > impl->capacity - (w - t))
                ++dropped;   // the disk is behind by 4 s: this block is lost
            else
            {
                for (int c = 0; c < channelCount; ++c)
                {
                    auto& dest = impl->ring[(size_t) c];
                    for (int i = 0; i < numSamples; ++i)
                        dest[(size_t) ((w + (uint64_t) i) % impl->capacity)] = in[c][i];
                }
                impl->written = w + (uint64_t) numSamples;
            }
            frames += numSamples;
        }
    }
    for (int c = 0; c < channelCount && c < 2; ++c)
    {
        float p = 0.0f;
        for (int i = 0; i < numSamples; ++i) p = std::max (p, std::abs (in[c][i]));
        auto& peak = peaks[(size_t) c];
        auto& top = maxPeaks[(size_t) c];
        for (float old = peak.load(); p > old && ! peak.compare_exchange_weak (old, p);) {}
        for (float old = top.load(); p > old && ! top.compare_exchange_weak (old, p);) {}
    }
    pushTap (in, numSamples);
    // the rolling waveform: min / max of each 10 ms over the channels
    for (int i = 0; i < numSamples; ++i)
    {
        float lo = in[0][i], hi = lo;
        if (channelCount > 1)
        {
            lo = std::min (lo, in[1][i]);
            hi = std::max (hi, in[1][i]);
        }
        if (binFill == 0)
        {
            binLo = lo;
            binHi = hi;
        }
        else
        {
            binLo = std::min (binLo, lo);
            binHi = std::max (binHi, hi);
        }
        if (++binFill >= binSamples)
        {
            const auto n = waveCount.load();
            const auto slot = (size_t) (n % waveBins);
            waveLo[slot] = binLo;
            waveHi[slot] = binHi;
            waveRec[slot] = rec;
            waveCount = n + 1;
            binFill = 0;
        }
    }
}
} // namespace audioinputs::ms
