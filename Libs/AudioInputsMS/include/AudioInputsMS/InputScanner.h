// Auto Detect's listening (Chop 0.50.0): opens audio devices with ALL their inputs, each at the rate it already runs
// at (a scan never changes an interface's settings: Logic or another app may be using it), and feeds every channel to
// a ChannelDetector (InputDetect.h). The Record window closes its own input while this runs.
// AudioInputsMS: one makeasound DeviceManager per device (instead of JUCE's AudioIODevice).

#pragma once

#include "AudioInputsMS/InputDetect.h"
#include <memory>
#include <string>
#include <vector>

namespace audioinputs
{
inline namespace ms
{
class InputScanner
{
public:
    InputScanner();
    ~InputScanner();

    // opens these devices (the ones that can't be opened are skipped: `skipped` says why); true if any is listening
    bool start (const std::vector<std::string>& devices, std::vector<std::string>& skipped);
    void stop();

    struct Source { std::string device; int channels = 0; };
    const std::vector<Source>& sources() const { return list; }
    float levelDb (int source, int channel) const;
    const ChannelDetector* detector (int source) const;
    double rate (int source) const;
    int skippedInputs() const;   // never chosen (skippedInputs)

    struct Found { std::string device; std::vector<int> channels; float score = 0.0f, loudDb = -120.0f; };
    Found best() const;   // the loudest clear signal over all the devices ({} channels: nothing yet)

private:
    struct Listener;
    std::vector<std::unique_ptr<Listener>> listeners;
    std::vector<Source> list;
};
} // namespace ms
} // namespace audioinputs
