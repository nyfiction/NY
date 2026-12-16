#pragma once
// Audio interfaces' inputs (makeasound): one stream per device, opened with as many channels as the shots' sources
// use, feeding one AudioRing. A source then reads its channel (or stereo pair) from the device's ring.
#include "AudioRing.h"
#include "Channels.h"
#include "Engine.h"
#include <map>
#include <mutex>
#include <set>
#include <memory>
#include <string>

namespace wuvi
{
class InputStreams
{
public:
    InputStreams();
    ~InputStreams();

    std::vector<AudioDeviceChoice> list() const;
    // The device's ring, opened (or re-opened with more channels) to hold channels [0, channelsNeeded). Null and
    // `error` if it can't be opened.
    std::shared_ptr<AudioRing> open (const std::string& device, int channelsNeeded, int sampleRate, std::string& error);
    // Closes every device not in `keep`
    void closeAllBut (const std::set<std::string>& keep);

private:
    struct Stream;
    std::map<std::string, std::unique_ptr<Stream>> streams;
};

// Monitoring: a mix of some rings to an output device (stereo). Each input is read a short, steady time behind its
// newest sample (about 25 ms; resampled when its rate differs from the output's), so devices with their own clocks
// can be heard together; one that drifts too far is put back in place. Since 0.3.0 the inputs are the channels'
// outputs (after their plug-ins, EQ, compressor, limiter), each panned, and the sum goes through the Master's chain,
// its fader, mute and mono switch, then the monitoring volume.
class Monitor
{
public:
    struct Input
    {
        std::shared_ptr<AudioRing> ring;
        int first = 0, count = 1;   // channels in the ring (2: left / right)
        float gain = 1.0f;
        float left = 1.0f, right = 1.0f;   // the pan
    };
    Monitor();
    ~Monitor();
    static std::vector<std::string> outputs();
    // On `device` (empty: the default output); false and `error` if it can't open. Re-opening the same does nothing.
    bool start (const std::string& device, std::string& error);
    void stop();
    bool running() const { return isRunning; }
    void setInputs (std::vector<Input>, float masterGain);
    // The Master: its chain (prepared here for the output's rate), its gain (0: muted) and mono switch
    void setMaster (std::shared_ptr<ChannelChain>, float gain, bool mono);
    float takePeak() { return peak.exchange (0.0f); }
    float takeMasterPeak() { return masterPeak.exchange (0.0f); }   // after the Master, before the monitoring volume
    int rate() const { return openRate; }
    // What the Master puts out (before the monitoring volume), stereo, while running (the big mixer's views)
    std::shared_ptr<AudioRing> masterTap() const { return isRunning ? tap : nullptr; }
private:
    struct Live { Input in; double pos = -1; };
    void process (float* const* out, int numOut, int n, int rate);
    struct Device;
    std::unique_ptr<Device> device;
    std::string openName;
    bool isRunning = false;
    std::mutex lock;   // (the audio thread only try-locks it)
    std::vector<Live> live;
    float master = 1.0f;
    std::shared_ptr<ChannelChain> masterChain;
    float busGain = 1.0f;
    bool busMono = false;
    int openRate = 48000;
    std::shared_ptr<AudioRing> tap;
    std::vector<float> tapLeft, tapRight;   // (sized once: the callback never allocates)
    std::atomic<float> peak { 0.0f }, masterPeak { 0.0f };
    std::vector<float> scratch;
};
} // namespace wuvi
