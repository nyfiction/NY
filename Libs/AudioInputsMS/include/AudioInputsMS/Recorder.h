// Listens to one or two input channels of an audio device and records them into a WAV file (Chop 0.11.0; 0.12.0:
// listens before recording, for the meter and a rolling waveform).
//
// AudioInputsMS (2026-12-09, for Wuv 0.36.0): as AudioInputs 1.0.1's Recorder, with makeasound instead of JUCE.
// The device is opened through makeasound's DeviceManager (Core Audio through miniaudio), input only, at the rate
// chooseFormat picks. While it is open, the device calls back on its audio thread with each block: the callback keeps
// the peak level (the meter) and the min / max of every 10 ms (the rolling waveform), and, while recording, copies the
// samples into a ring (4 s) that a writer thread empties into the WAV file (makeasound's WavWriter): the audio thread
// never waits for the disk. Only atomics and a try-lock cross between the threads.
//
// What makeasound doesn't give (channel names, bit depth, transport types, aggregate devices, the device-list
// listener) comes from Core Audio directly, as before.
//
// macOS asks once whether the app may use audio inputs ("microphone"); without it the device delivers silence.

#pragma once

#include "AudioInputsMS/RecordSetup.h"
#include "AudioInputsMS/InputDetect.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace audioinputs
{
inline namespace ms
{
class Recorder
{
public:
    Recorder();
    ~Recorder();

    std::vector<std::string> inputDevices() const;   // every device with audio inputs
    std::function<void()> onDevicesChanged;          // any thread: Core Audio reported a change in the device list

    struct DeviceInfo
    {
        std::vector<std::string> channels;           // its input channels' names
        std::vector<double> rates;
        int bits = 0;                                // 0 = unknown
        double currentRate = 0.0;                    // the rate it runs at now (0 = unknown)
        std::string error;
    };
    DeviceInfo describe (const std::string& device) const;

    // How each input device is connected (macOS's transport type: "USB", "Thunderbolt", "Built-in", "Virtual",
    // "Bluetooth"...), the audio interfaces among them (isAudioInterface) and the Mac's default input
    struct Connection { std::string name, transport; int inputs = 0; };
    static std::vector<Connection> connections();
    std::vector<std::string> audioInterfaces() const;
    static std::string defaultInput();
    // the inputs Auto Detect never picks on a device (1-based): skippedInputs, also inside an aggregate device made of
    // such a device (its inputs at their place in the aggregate)
    static std::vector<int> skippedInputsOf (const std::string& device);
    // Devices that can't be opened: no longer connected, an aggregate with no clock device (it is being rebuilt), or
    // JUCE's temporary aggregates (other apps / Chop make them). `why` says so.
    static bool isSafeToOpen (const std::string& device, std::string* why = nullptr);

    // Opens the device for `channels` (0-based: one, or two next to each other) and starts listening (meter,
    // waveform); nothing is written. Re-opening the same device and channels does nothing. False and `error` if not.
    bool open (const std::string& device, const std::vector<int>& channels, std::string& error);
    // Never change the interface's sample rate (inside a host): open it at the rate it runs at. Off: 48 kHz if it can.
    bool keepDeviceSettings = false;
    // 1.3.0: the user's own choice, read by open() (0 = none: exactly as before, the device is never switched).
    // wantedRate: on macOS the device itself is switched to it (all apps share that); one that refuses (locked to an
    // outside clock, say) is recorded at the rate it runs at - recordingFormat() tells. Elsewhere the system converts.
    // Ignored with keepDeviceSettings. wantedBits: the file's, 16, 24 or 32 (float).
    double wantedRate = 0.0;
    int wantedBits = 0;
    std::vector<double> ratesToOffer (const std::string& device) const;   // for a menu: the device's own (macOS), else the usual ones
    static double deviceRate (const std::string& device);                 // the rate it runs at now (0 = unknown)
    static bool setDeviceRate (const std::string& device, double rate);   // macOS: switches the device; elsewhere nothing
    void close();                                    // stops any recording first
    bool isOpen() const;

    // Recording, on an open device: the samples from now on go to `file` (replaced) until stopWriting, which returns
    // when the file is complete.
    bool startWriting (const std::filesystem::path& file, std::string& error);
    void stopWriting();
    bool isRecording() const { return writing.load(); }

    double seconds() const { return format.rate > 0 ? (double) frames.load() / format.rate : 0.0; }   // recorded
    Format recordingFormat() const { return format; }
    int numChannels() const { return channelCount; }
    float takePeak (int channel);                    // the peak (0..1) since the last call
    float maxPeak (int channel) const { return maxPeaks[(size_t) std::clamp (channel, 0, 1)].load(); }   // since resetPeaks
    void resetPeaks();                               // (a new take; a click on the meter)
    int dropouts() const { return dropped.load(); }  // blocks the disk couldn't keep up with (lost)

    // The rolling waveform: the min / max of every binSeconds of input (both channels together), the last waveBins.
    static constexpr double binSeconds = 0.01;
    static constexpr int waveBins = 1000;            // 10 s
    struct Bin { float lo = 0.0f, hi = 0.0f; bool recorded = false; };
    std::int64_t binsWritten() const { return waveCount.load(); }
    Bin bin (std::int64_t index) const;              // index < binsWritten(), within the last waveBins

    // 1.1.0 (Chop's spectrogram): the input itself, as one channel (the mean of two), the last tapSize samples.
    // Sample i of the stream (from the open) is tapSample (i) while i >= tapWritten() - tapSize. Read on any thread;
    // the audio thread may overwrite the oldest while you read them, so read the newest.
    static constexpr int tapSize = 1 << 15;
    std::int64_t tapWritten() const { return tapCount.load(); }
    float tapSample (std::int64_t index) const { return tapRing[(size_t) (index % tapSize)].load (std::memory_order_relaxed); }
    // the samples from `from` on (or the oldest held) to now into `dest` (replaced); returns the index of dest[0]
    std::int64_t readTap (std::int64_t from, std::vector<float>& dest) const
    {
        const auto end = tapWritten();
        from = std::clamp (from, std::max<std::int64_t> (0, end - tapSize), end);
        dest.resize ((size_t) (end - from));
        for (std::int64_t i = from; i < end; ++i)
            dest[(size_t) (i - from)] = tapSample (i);
        return from;
    }

private:
    // the audio thread's side of the tap (both Recorder implementations call it from process)
    void pushTap (const float* const* in, int numSamples)
    {
        auto n = tapCount.load (std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i, ++n)
            tapRing[(size_t) (n % tapSize)].store (channelCount > 1 ? 0.5f * (in[0][i] + in[1][i]) : in[0][i], std::memory_order_relaxed);
        tapCount.store (n, std::memory_order_release);
    }
    std::array<std::atomic<float>, tapSize> tapRing {};
    std::atomic<std::int64_t> tapCount { 0 };

    struct Impl;
    std::unique_ptr<Impl> impl;
    void process (const float* const* in, int numIn, int numSamples);   // the audio thread

    std::atomic<bool> writing { false };
    Format format;
    double openWanted = 0.0;                         // wantedRate as the device was opened
    int channelCount = 0;
    std::atomic<std::int64_t> frames { 0 };
    std::array<std::atomic<float>, 2> peaks {}, maxPeaks {};
    std::atomic<int> dropped { 0 };

    std::array<std::atomic<float>, waveBins> waveLo {}, waveHi {};
    std::array<std::atomic<bool>, waveBins> waveRec {};
    std::atomic<std::int64_t> waveCount { 0 };
    int binSamples = 480, binFill = 0;               // the audio thread's bin in progress
    float binLo = 0.0f, binHi = 0.0f;
};
} // namespace ms
} // namespace audioinputs
