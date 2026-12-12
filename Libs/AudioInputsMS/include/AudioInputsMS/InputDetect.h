// Auto Detect (0.50.0, the owner: in the Record panel's Source section, "an 'Auto Detect' button ... enabled only when
// an audio interface is present (if there isn't, use the computer's internal microphone) ... a modal dialog ... 'Make
// some noise!' ... Detect which channel by listening to it"). The core: no devices, tested.
//
// ChannelDetector listens to every input channel of one device at once (the scan only LOOKS like it steps through the
// channels: all of them are heard all the time). The first 0.25 s after opening are ignored (a device starts with
// digital silence, which made a channel's steady signal look like a sudden sound: GoliathHD input 64 in a quiet room).
// 0.50.2: no "learning the loudest as normal" any more - when the owner was already playing as the dialog opened,
// the playing became the input's normal and the scan looped forever. Per channel, in 10 ms blocks:
//   - its own noise floor: the quietest it has been, creeping up 2 dB a second (so a hum or a noisy preamp becomes
//     the floor, and the floor follows a channel that is louder for good);
//   - a block is "hot" when it is 15 dB or more over that floor and over -60 dBFS (a pluck, a sung note), or - for a
//     sound playing from the first moment, with no quiet to measure its floor in - when it is -45 dBFS or louder and
//     its level MOVES (3 dB+ within 0.5 s, near its top: plucks, strums, a voice; a hum or a drone is steady);
//   - its score: hot blocks with a short memory (x 0.98 per block, ~0.5 s), so a few plucks or a held note count and
//     a lone click doesn't. A channel is heard once its score reaches 12 (about 150 ms of sound in the last half second);
//   - inputs that are never chosen (skippedInputs, the owner: GoliathHD inputs 31, 32 and 64, which carried -20 dBFS
//     of playback the whole time); sound already playing elsewhere when the scan starts is NOT skipped (the owner);
//   - the winner (the owner: room mics on other inputs hear the same sound; choose "a loud signal and not just any
//     weak signal"): of the heard channels, the LOUDEST in dBFS while it sounds (its hot blocks' level, held, falling
//     3 dB a second), and only at -45 dBFS or louder - the mic sung into or the bass amp, not the drum mics that hear
//     it across the room. Its stereo partner (inputs 1+2, 3+4...) makes it a stereo pair when it was heard too and is
//     as loud (within 4 dB). Pairs are only odd + even, 1+2, 3+4... (the owner), never 2+3.
// The audio thread writes, the window reads: per channel only atomics.
//
// isAudioInterface: what counts as an audio interface for the button (macOS's transport type: USB, Thunderbolt, PCI,
// FireWire, AVB, network or unknown; not built-in, virtual (Zoom's, BlackHole), Bluetooth or AirPlay; and not a
// display's, camera's or phone's microphone, which are USB too).

#pragma once

#include <string>
#include <array>
#include <atomic>
#include <vector>

namespace audioinputs
{
inline namespace ms   // (AudioInputsMS: its symbols never clash with JUCE AudioInputs')
{
bool isAudioInterface (const std::string& name, const std::string& transport, int inputs);
// inputs Auto Detect never picks on a device (1-based, as the panel shows them): the owner's GoliathHD 31, 32, 64
std::vector<int> skippedInputs (const std::string& device);

class ChannelDetector
{
public:
    static constexpr int maxChannels = 128;
    static constexpr double blockSeconds = 0.01;
    static constexpr float hotOverFloorDb = 15.0f, quietestDb = -60.0f, heardScore = 12.0f, pairWithinDb = 4.0f,
                           loudEnoughDb = -45.0f,   // the winner must be at least this loud (dBFS, while it sounds)
                           movingDb = 3.0f;         // its level moved this much in the last 0.5 s: playing, not a hum

    void prepare (int channels, double rate);       // (not on the audio thread)
    void process (const float* const* in, int numChannels, int numFrames);   // the audio thread
    int channels() const { return count; }

    struct Result
    {
        int channel = -1;                            // -1: nothing heard yet
        bool stereo = false;                         // channel and channel + 1
        float score = 0.0f, riseDb = 0.0f, loudDb = -120.0f;   // loudDb: how loud it gets while it sounds
        std::vector<int> channelList() const;        // {c} or {c, c + 1}
    };
    Result result() const;
    float levelDb (int channel) const;               // its last block (for a meter)
    void setSkipped (const std::vector<int>& channels);   // 0-based; never chosen (call after prepare)
    int skippedChannels() const;
    int blocksHeard() const { return heard.load(); }   // 10 ms blocks received so far (is audio coming in?)
    float floorDb (int channel) const { return channel >= 0 && channel < count ? chans[(size_t) channel].floorDb : 0.0f; }
    float score (int channel) const;

private:
    struct Channel
    {
        double sum = 0.0;                            // the block being filled (audio thread only)
        float floorDb = 0.0f;
        bool started = false;
        std::atomic<bool> skip { false };
        std::array<float, 50> recent {};             // the last 0.5 s of block levels (audio thread only)
        int recentAt = 0, recentCount = 0;
        std::atomic<float> level { -120.0f }, score { 0.0f }, rise { 0.0f }, loud { -120.0f };   // loud: hot blocks' level, smoothed
    };
    std::array<Channel, maxChannels> chans;
    int count = 0, blockFrames = 480, filled = 0, blocks = 0;
    std::atomic<int> heard { 0 };
public:
    static constexpr int ignoreBlocks = 25, learnBlocks = 25;   // 0.25 s ignored; "moving" needs 0.25 s of history
};
} // namespace ms
} // namespace audioinputs
