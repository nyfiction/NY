#include "AudioInputsMS/InputScanner.h"
#include "AudioInputsMS/Recorder.h"
#include <MakeASound/Devices/DeviceManager.h>
#include <MakeASound/Devices/DeviceQueries.h>
#include <algorithm>

namespace MS = MakeASound;

namespace audioinputs::ms
{
struct InputScanner::Listener
{
    MS::DeviceManager devices;
    ChannelDetector detector;
    double rate = 0.0;
};

InputScanner::InputScanner() = default;
InputScanner::~InputScanner() { stop(); }

bool InputScanner::start (const std::vector<std::string>& names, std::vector<std::string>& skipped)
{
    stop();
    for (const auto& name : names)
    {
        std::string why;
        if (! Recorder::isSafeToOpen (name, &why)) { skipped.push_back (why); continue; }
        auto l = std::make_unique<Listener>();
        MS::DeviceInfo d;
        for (const auto& candidate : l->devices.getDevices())
            if (candidate.inputChannels > 0 && candidate.name == name) { d = candidate; break; }
        if (! d.isValid())
        {
            skipped.push_back (name + ": can't be opened");
            continue;
        }
        const int inputs = std::min (d.inputChannels, ChannelDetector::maxChannels);
        // as it runs now (nothing about the interface changes); a device not running yet: 48 kHz if it can
        int rate = MS::getCurrentSampleRate (d);
        if (rate <= 0)
            rate = std::find (d.sampleRates.begin(), d.sampleRates.end(), 48000) != d.sampleRates.end() || d.sampleRates.empty()
                       ? 48000 : d.sampleRates[0];
        l->detector.prepare (inputs, (double) rate);
        std::vector<int> skip;
        for (int input : Recorder::skippedInputsOf (name))
            skip.push_back (input - 1);
        l->detector.setSkipped (skip);
        auto config = MS::StreamConfig {};
        config.input = MS::StreamParameters { d, true, inputs, 0 };
        config.sampleRate = rate;
        config.maxBlockSize = 512;
        auto* listener = l.get();
        const auto error = l->devices.start (config, [listener] (MS::AudioCallbackInfo& info)
                                                     { listener->detector.process (info.inputChannels, info.numInputs, info.numSamples); });
        if (error != MS::Error::NoError)
        {
            skipped.push_back (name + ": " + MS::getErrorMessage (error));
            continue;
        }
        l->rate = l->devices.getStreamSampleRate() > 0 ? (double) l->devices.getStreamSampleRate() : (double) rate;
        list.push_back ({ name, l->detector.channels() });
        listeners.push_back (std::move (l));
    }
    return ! listeners.empty();
}

void InputScanner::stop()
{
    for (auto& l : listeners)
        l->devices.stop();
    listeners.clear();
    list.clear();
}

float InputScanner::levelDb (int s, int c) const
{
    return s >= 0 && s < (int) listeners.size() ? listeners[(size_t) s]->detector.levelDb (c) : -120.0f;
}

const ChannelDetector* InputScanner::detector (int s) const
{
    return s >= 0 && s < (int) listeners.size() ? &listeners[(size_t) s]->detector : nullptr;
}

double InputScanner::rate (int s) const
{
    return s >= 0 && s < (int) listeners.size() ? listeners[(size_t) s]->rate : 0.0;
}

int InputScanner::skippedInputs() const
{
    int n = 0;
    for (const auto& l : listeners)
        n += l->detector.skippedChannels();
    return n;
}

InputScanner::Found InputScanner::best() const
{
    Found f;
    for (size_t s = 0; s < listeners.size(); ++s)
    {
        const auto r = listeners[s]->detector.result();
        if (r.channel >= 0 && r.loudDb > f.loudDb)   // the loudest over every interface (the owner: not a room mic)
        {
            f.device = list[s].device;
            f.channels = r.channelList();
            f.score = r.score;
            f.loudDb = r.loudDb;
        }
    }
    return f;
}
} // namespace audioinputs::ms
