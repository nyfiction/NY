#pragma once
// Where Wuv plays the sound (0.29.0, the owner; 0.30.0: "System Output"). Either it follows macOS's own output
// (System Settings > Sound > Output: what every app uses), also when that changes while Wuv runs, or it uses one
// device the user chose, on a stereo pair of its outputs. The sample rate and buffer size apply to either.
//
// 0.35.0 (the owner: a pilot of moving off JUCE): the stream is makeasound's DeviceManager (DEV/Libs/makeasound,
// Core Audio through miniaudio), no longer JUCE's AudioDeviceManager; it calls Player::render on its audio thread.
// makeasound stays inside OutputDevice.cpp (Impl), so the rest of Wuv doesn't see it.
// Settings: "audioOutputSystem" (1 = follow macOS, the default), "outputDevice" (name), "outputFirstChannel",
// "outputRate", "outputBlock" (0 = the device's own). JUCE's old "audioOutput" XML is read once and then dropped.
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <memory>

namespace wuv
{
class Player;
class Settings;

class OutputDevice
{
public:
    OutputDevice (Player&, Settings&);
    ~OutputDevice();

    std::vector<std::string> deviceNames();      // the outputs worth offering (no "Unknown" ones)
    std::string systemDeviceName();       // macOS's output now
    std::string currentName() const;      // what plays now ("no output" when nothing opened)
    bool followsSystem() const { return system; }
    void useSystem();                     // follow macOS
    void useDevice (const std::string& name);
    void useChannels (int firstOfPair);   // 0 = outputs 1 + 2, 2 = outputs 3 + 4 ...
    void useRate (double rate);
    void useBufferSize (int samples);
    void save();
    void playTestSound();                 // a short 440 Hz tone on the output

    // what the window shows about the open device
    int outputCount() const;              // its outputs (0: none open)
    int firstChannel() const;
    std::vector<int> sampleRates() const;
    int currentRate() const;
    std::vector<int> bufferSizes() const;
    int currentBufferSize() const;

    std::function<void()> onChange;       // the device, its settings or macOS's output changed (the window refreshes)

    struct Impl;                          // (public only for the Core Audio listener in the .cpp)
    void systemOutputChanged();

private:
    std::unique_ptr<Impl> impl;
    bool system = true;
};
} // namespace wuv
