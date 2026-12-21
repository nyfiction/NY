#pragma once
// A mixer channel's processing (the owner, 2026-12-15: the big mixer): its plug-ins (Audio Unit effects), then the EQ
// (high-pass, low shelf, three bells, high shelf, low-pass), the compressor and the limiter - all from EffectsCore's
// channel strip (DEV/Libs/EffectsCore: Channel EQ, Channel Compressor, Channel Limiter; real-time safe), set from a
// ChannelStrip. The EQ is two Channel EQs: the first does the filters, the shelves and bells 1 and 3 (its low-mid and
// high-mid), the second only bell 2 (its low-mid).
//
// Each audio source runs through its chain all the time (ChannelStage, on the engine's channel thread): the files,
// monitoring and the meters take its output. The Master has two chains: one in monitoring (the live one, whose
// plug-ins' windows the user sees) and, while recording a Mix, a copy for the file.
#include "AudioRing.h"
#include "Core/Model.h"
#include <EffectsCore/Effect.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace wuvi
{
class ChannelChain
{
public:
    ChannelChain();
    ~ChannelChain();
    // Sizes everything for this rate, channel count (1 or 2) and the longest block; takes the lock
    void prepare (double rate, int channels, int maxBlock);
    // The built-in effects' settings and switches (any thread: they're atomic)
    void set (const ChannelStrip&);
    // The plug-ins, in order, each on or off (bypassed); they're prepared here for this chain. Takes the lock.
    void setPlugins (std::vector<std::shared_ptr<fx::Effect>>, std::vector<bool> on);
    // In place, any length (split into blocks of at most maxBlock); the caller holds `lock`
    void process (float* const* channels, int numChannels, int n);
    // How many samples late its output is (plug-ins, the limiter's look-ahead)
    int latency() const { return latencyNow.load(); }
    // The compressor's and the limiter's deepest gain reduction since asked (dB, <= 0), for the meters
    float takeReductionDb();
    // What the compressor hears now (dBFS; -120 when it's off): the big mixer's moving dot on its curve
    float compressorInputDb() const;
    std::mutex lock;

private:
    std::unique_ptr<fx::Effect> eqA, eqB, comp, limit;
    std::atomic<bool> eqOn { false }, compOn { false }, limitOn { false };
    std::vector<std::shared_ptr<fx::Effect>> plugins;
    std::vector<bool> pluginOn;
    double rate = 48000;
    int chans = 2, maxBlock = 1024;
    std::atomic<int> latencyNow { 0 };
    std::atomic<float> reduction { 1.0f };
    void updateLatency();
};

// The EQ's response at `hz` (dB), as the chain would apply it (for the big mixer's curves; main thread)
double eqResponseDb (const ChannelStrip&, double hz);

// The pan as two gains (the owner's mixer: a balance, centre = both at full): left and right
inline std::pair<float, float> panGains (double pan)
{
    pan = std::clamp (pan, -1.0, 1.0);
    return { (float) (pan > 0 ? 1.0 - pan : 1.0), (float) (pan < 0 ? 1.0 + pan : 1.0) };
}

// One audio source through its chain, all the time: reads its ring (its channel, or its pair; mono from a stereo
// source mixed, stereo from a mono one doubled) into `out`, a ring of the source's own channel count at the same rate,
// sample k of `out` made from sample k of the source (its chain's latency later: `latency()`).
struct ChannelStage
{
    std::string id;
    std::shared_ptr<AudioRing> in;
    int first = 0, count = 1;          // the channels read from `in`
    int channels = 1;                  // out's (the source's: mono or stereo)
    std::shared_ptr<AudioRing> out;
    ChannelChain chain;
    std::int64_t pos = -1;             // the next sample of `in` to process
    std::vector<std::vector<float>> work;
    static constexpr int block = 512;
    // A stereo pair with sound on one side only (the owner, 2026-12-21: a mic on one input of a stereo pair): that
    // side fills both (a mono source made from the pair: that side alone, not half of it). The other side counts as
    // empty after 1.5 s under -60 dBFS while this one reached -40 dBFS; it's stereo again as soon as the other side
    // passes -50 dBFS. Faded over 20 ms either way.
    struct OneSide
    {
        double quiet[2] = { 0, 0 };   // seconds each side has been under -60 dBFS
        double heard[2] = { 9, 9 };   // seconds since each side last reached -40 dBFS
        int lone = -1;                // the side with the sound (-1: both, as they are)
        float amount = 0;             // 0 .. 1: how far the lone side fills the other
        void listen (const float* l, const float* r, int n, double rate);
    } oneSide;
    int lastLone = 0;   // (the side that had the sound: while it fades back to stereo)
    // The new samples of `in` through the chain into `out` (the channel thread)
    void run();
};
} // namespace wuvi
