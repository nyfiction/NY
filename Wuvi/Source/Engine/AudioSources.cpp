#include "AudioSources.h"
#include <AudioInputsMS/Recorder.h>
#include <MakeASound/Devices/DeviceManager.h>
#include <CoreAudio/CoreAudio.h>

namespace MS = MakeASound;

namespace wuvi
{
namespace
{
// How long a device's input takes to reach the app, beyond the block itself: the device's and its stream's
// latency and its safety offset, as Core Audio reports them (frames)
int inputLatencyFrames (const std::string& name)
{
    AudioObjectPropertyAddress addr { kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (kAudioObjectSystemObject, &addr, 0, nullptr, &size) != noErr) return 0;
    std::vector<AudioObjectID> ids (size / sizeof (AudioObjectID));
    if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &addr, 0, nullptr, &size, ids.data()) != noErr) return 0;
    for (auto id : ids)
    {
        CFStringRef cf = nullptr;
        UInt32 s = sizeof cf;
        AudioObjectPropertyAddress n { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        if (AudioObjectGetPropertyData (id, &n, 0, nullptr, &s, &cf) != noErr || cf == nullptr) continue;
        char buf[512] {};
        CFStringGetCString (cf, buf, sizeof buf, kCFStringEncodingUTF8);
        CFRelease (cf);
        if (name != buf) continue;
        auto get = [id] (AudioObjectPropertySelector sel, AudioObjectID object = 0) -> int
        {
            UInt32 v = 0, vs = sizeof v;
            AudioObjectPropertyAddress a { sel, kAudioObjectPropertyScopeInput, kAudioObjectPropertyElementMain };
            if (sel == kAudioStreamPropertyLatency) a.mScope = kAudioObjectPropertyScopeGlobal;
            return AudioObjectGetPropertyData (object != 0 ? object : id, &a, 0, nullptr, &vs, &v) == noErr ? (int) v : 0;
        };
        int frames = get (kAudioDevicePropertyLatency) + get (kAudioDevicePropertySafetyOffset);
        AudioObjectPropertyAddress st { kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput, kAudioObjectPropertyElementMain };
        UInt32 ss = 0;
        if (AudioObjectGetPropertyDataSize (id, &st, 0, nullptr, &ss) == noErr && ss >= sizeof (AudioObjectID))
        {
            std::vector<AudioObjectID> streams (ss / sizeof (AudioObjectID));
            if (AudioObjectGetPropertyData (id, &st, 0, nullptr, &ss, streams.data()) == noErr)
                frames += get (kAudioStreamPropertyLatency, streams[0]);
        }
        return frames;
    }
    return 0;
}
} // namespace

struct InputStreams::Stream
{
    MS::DeviceManager devices;
    std::shared_ptr<AudioRing> ring;
    int channels = 0;
};

InputStreams::InputStreams() = default;
InputStreams::~InputStreams()
{
    for (auto& [name, s] : streams) s->devices.stop();
}

std::vector<AudioDeviceChoice> InputStreams::list() const
{
    std::vector<AudioDeviceChoice> out;
    audioinputs::Recorder probe;
    for (const auto& name : probe.inputDevices())
    {
        if (! audioinputs::Recorder::isSafeToOpen (name)) continue;
        AudioDeviceChoice c;
        c.name = name;
        c.channels = probe.describe (name).channels;
        if (c.channels.empty()) continue;
        // (some interfaces name no channels: numbered instead, from 1)
        for (size_t i = 0; i < c.channels.size(); ++i)
            if (c.channels[i].find_first_not_of (" \t") == std::string::npos) c.channels[i] = "In " + std::to_string (i + 1);
        out.push_back (std::move (c));
    }
    return out;
}

std::shared_ptr<AudioRing> InputStreams::open (const std::string& device, int channelsNeeded, int sampleRate, std::string& error)
{
    if (auto it = streams.find (device); it != streams.end())
    {
        if (it->second->channels >= channelsNeeded) return it->second->ring;
        it->second->devices.stop();
        streams.erase (it);
    }
    std::string why;
    if (! audioinputs::Recorder::isSafeToOpen (device, &why))
    {
        error = why.empty() ? "Can't open " + device : why;
        return nullptr;
    }
    auto s = std::make_unique<Stream>();
    MS::DeviceInfo info;
    for (const auto& d : s->devices.getDevices())
        if (d.inputChannels > 0 && d.name == device) info = d;
    if (! info.isValid())
    {
        error = device + " isn't connected";
        return nullptr;
    }
    s->channels = std::clamp (channelsNeeded, 1, info.inputChannels);
    int rate = sampleRate;
    if (! info.sampleRates.empty() && std::find (info.sampleRates.begin(), info.sampleRates.end(), rate) == info.sampleRates.end())
        rate = info.sampleRates.back();
    s->ring = std::make_shared<AudioRing> (s->channels, (double) rate);
    MS::StreamConfig config;
    config.input = MS::StreamParameters { info, true, s->channels, 0 };
    config.sampleRate = rate;
    config.maxBlockSize = 512;
    auto* ring = s->ring.get();
    const double latency = inputLatencyFrames (device) / (double) rate;
    // each block: captured before it arrived by its own length and the device's latency
    const auto result = s->devices.start (config, [ring, latency] (MS::AudioCallbackInfo& cb)
    {
        const double r = cb.sampleRate > 0 ? cb.sampleRate : ring->rate();
        ring->push (cb.inputChannels, cb.numInputs, cb.numSamples, hostNow() - cb.numSamples / r - latency);
    });
    if (result != MS::Error::NoError)
    {
        error = MS::getErrorMessage (result);
        if (error.empty()) error = "Can't open " + device;
        return nullptr;
    }
    if (const int actual = s->devices.getStreamSampleRate(); actual > 0) s->ring->setRate (actual);
    s->ring->setRunning (true);
    auto ringPtr = s->ring;
    streams[device] = std::move (s);
    return ringPtr;
}

void InputStreams::closeAllBut (const std::set<std::string>& keep)
{
    for (auto it = streams.begin(); it != streams.end();)
    {
        if (keep.count (it->first) == 0)
        {
            it->second->devices.stop();
            it->second->ring->setRunning (false);
            it = streams.erase (it);
        }
        else ++it;
    }
}

// ------------------------------------------------------------------------------------------ monitoring
struct Monitor::Device
{
    MS::DeviceManager devices;
};

// (the audio thread's scratch: big enough for any block at any rate ratio, set up front)
Monitor::Monitor()
{
    scratch.resize (32768);
    tapLeft.resize (16384);
    tapRight.resize (16384);
}
Monitor::~Monitor() { stop(); }

std::vector<std::string> Monitor::outputs()
{
    std::vector<std::string> out;
    MS::DeviceManager probe;
    for (const auto& d : probe.getDevices())
        if (d.outputChannels >= 1 && std::find (out.begin(), out.end(), d.name) == out.end()) out.push_back (d.name);
    return out;
}

bool Monitor::start (const std::string& name, std::string& error)
{
    if (isRunning && name == openName) return true;
    stop();
    device = std::make_unique<Device>();
    MS::DeviceInfo info;
    for (const auto& d : device->devices.getDevices())
        if (d.outputChannels >= 1 && (name.empty() ? d.isDefaultOutput : d.name == name)) info = d;
    if (! info.isValid() && name.empty()) info = device->devices.getDefaultOutputDevice();
    if (! info.isValid()) { error = name.empty() ? "No audio output" : name + " isn't connected"; return false; }
    MS::StreamConfig config;
    config.output = MS::StreamParameters { info, false, std::min (2, info.outputChannels), 0 };
    tap.reset();
    int rate = 48000;
    if (! info.sampleRates.empty() && std::find (info.sampleRates.begin(), info.sampleRates.end(), rate) == info.sampleRates.end())
        if (info.currentSampleRate > 0) rate = info.currentSampleRate;
    config.sampleRate = rate;
    config.maxBlockSize = 512;
    tap = std::make_shared<AudioRing> (2, rate, 4.0);   // (made before the callback runs: it only writes to it)
    const auto result = device->devices.start (config, [this] (MS::AudioCallbackInfo& cb)
                                               { process (cb.outputChannels, cb.numOutputs, cb.numSamples, cb.sampleRate); });
    if (result != MS::Error::NoError)
    {
        error = MS::getErrorMessage (result);
        if (error.empty()) error = "Can't open " + info.name;
        device.reset();
        return false;
    }
    openName = name;
    openRate = rate;
    isRunning = true;
    {
        std::lock_guard l (lock);
        if (masterChain != nullptr) masterChain->prepare (rate, 2, 4096);
    }
    return true;
}

void Monitor::stop()
{
    if (device != nullptr) device->devices.stop();   // (waits for the callback)
    device.reset();
    isRunning = false;
    openName.clear();
}

void Monitor::setInputs (std::vector<Input> inputs, float masterGain)
{
    std::lock_guard l (lock);
    std::vector<Live> next;
    for (auto& in : inputs)
    {
        Live v;
        // keep the place of an input that stays (no jump in its sound)
        for (const auto& old : live)
            if (old.in.ring == in.ring && old.in.first == in.first && old.in.count == in.count) v.pos = old.pos;
        v.in = std::move (in);
        next.push_back (std::move (v));
    }
    live = std::move (next);
    master = masterGain;
}

void Monitor::setMaster (std::shared_ptr<ChannelChain> chain, float gain, bool mono)
{
    if (chain != nullptr && chain != masterChain) chain->prepare (openRate, 2, 4096);
    std::lock_guard l (lock);
    masterChain = std::move (chain);
    busGain = gain;
    busMono = mono;
}

void Monitor::process (float* const* out, int numOut, int n, int rate)
{
    for (int c = 0; c < numOut; ++c) std::fill (out[c], out[c] + n, 0.0f);
    std::unique_lock l (lock, std::try_to_lock);
    if (! l.owns_lock() || rate <= 0) return;
    float* left = numOut > 0 ? out[0] : nullptr;
    float* right = numOut > 1 ? out[1] : left;
    if (left == nullptr) return;
    for (auto& v : live)
    {
        auto& ring = *v.in.ring;
        if (! ring.running()) continue;
        const double step = ring.rate() / rate;
        const double behind = 0.025 * ring.rate();   // the steady delay
        const double newest = (double) ring.written();
        const double need = n * step + 2;
        // first time, fallen behind (or caught up): back into place
        if (v.pos < 0 || newest - v.pos < need || newest - v.pos > ring.rate() * 0.25) v.pos = newest - behind - need;
        const auto from = (std::int64_t) std::floor (v.pos);
        const int span = (int) std::ceil (need) + 2;
        if ((int) scratch.size() < span) return;   // (sized on the main thread; never allocate here)
        for (int c = 0; c < std::min (v.in.count, 2); ++c)
        {
            ring.read (v.in.first + c, from, span, scratch.data());
            float* dst = v.in.count == 1 ? nullptr : (c == 0 ? left : right);
            for (int i = 0; i < n; ++i)
            {
                const double p = v.pos + i * step - (double) from;
                const int k = (int) p;
                const float f = (float) (p - k);
                const float s = (scratch[(size_t) k] + (scratch[(size_t) k + 1] - scratch[(size_t) k]) * f) * v.in.gain;
                if (dst != nullptr) dst[i] += s * (c == 0 ? v.in.left : v.in.right);
                else { left[i] += s * 0.7071f * v.in.left; if (right != left) right[i] += s * 0.7071f * v.in.right; }
            }
        }
        v.pos += n * step;
    }
    // the Master: its chain (stereo outputs; it was prepared for this rate), mono, its fader; then the volume
    if (masterChain != nullptr && right != left && rate == openRate)
    {
        std::unique_lock ml (masterChain->lock, std::try_to_lock);
        if (ml.owns_lock())
        {
            float* both[2] = { left, right };
            masterChain->process (both, 2, n);
        }
    }
    float mp = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        if (busMono && right != left) left[i] = right[i] = 0.5f * (left[i] + right[i]);
        left[i] *= busGain;
        if (right != left) right[i] *= busGain;
        mp = std::max (mp, std::max (std::abs (left[i]), std::abs (right[i])));
        left[i] *= master;
        if (right != left) right[i] *= master;
    }
    if (mp > masterPeak.load (std::memory_order_relaxed)) masterPeak.store (mp, std::memory_order_relaxed);
    if (tap != nullptr && right != left && n <= (int) tapLeft.size())
    {
        // (before the volume: as the Master puts it out)
        const float g = master > 1.0e-6f ? 1.0f / master : 0.0f;
        for (int i = 0; i < n; ++i) { tapLeft[(size_t) i] = left[i] * g; tapRight[(size_t) i] = right[i] * g; }
        const float* both[2] = { tapLeft.data(), tapRight.data() };
        tap->push (both, 2, n);
    }
    float p = 0.0f;
    for (int c = 0; c < std::min (numOut, 2); ++c)
        for (int i = 0; i < n; ++i)
        {
            out[c][i] = std::clamp (out[c][i], -1.0f, 1.0f);
            p = std::max (p, std::abs (out[c][i]));
        }
    if (p > peak.load (std::memory_order_relaxed)) peak.store (p, std::memory_order_relaxed);
}
} // namespace wuvi
