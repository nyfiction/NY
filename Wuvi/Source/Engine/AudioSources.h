#pragma once
// Audio interfaces' inputs (makeasound): one stream per device, opened with as many channels as the shots' sources
// use, feeding one AudioRing. A source then reads its channel (or stereo pair) from the device's ring.
#include "AudioRing.h"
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
// can be heard together; one that drifts too far is put back in place.
class Monitor
{
public:
    struct Input
    {
        std::shared_ptr<AudioRing> ring;
        int first = 0, count = 1;   // channels in the ring (2: left / right)
        float gain = 1.0f;
    };
    Monitor();
    ~Monitor();
    static std::vector<std::string> outputs();
    // On `device` (empty: the default output); false and `error` if it can't open. Re-opening the same does nothing.
    bool start (const std::string& device, std::string& error);
    void stop();
    bool running() const { return isRunning; }
    void setInputs (std::vector<Input>, float masterGain);
    float takePeak() { return peak.exchange (0.0f); }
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
    std::atomic<float> peak { 0.0f };
    std::vector<float> scratch;
};
} // namespace wuvi
