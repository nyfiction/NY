#pragma once
// Two microphones, one per side (1.2.0, the owner): a conversation recorded in stereo with each person on their own
// microphone - the left channel one voice, the right channel the other, each microphone also catching the other
// voice ("spill"), fainter and a few milliseconds late.
//
// Finding it (findTwoMics): every 10 ms each channel's level (averaged over 50 ms). Where someone is talking, one side is much louder than
// the other (10 dB or more) - and both sides take turns at that: each side leads for at least 2 s and 2 % of the
// talking. One voice in stereo, music, or a stereo pair of microphones on one person keeps the sides within a few dB.
// How loud each voice is in the other microphone is measured where that voice leads clearly (the median difference).
// A slice holds a channel's own voice when that channel is 10 dB louder than the other voice's spill would make it
// and 12 dB over its room tone, for 50 ms or more. Its "turns" are those slices joined over gaps under 0.4 s.
//
// The chain then treats each side as its own recording (EffectChain, Chain.cpp): Room Tone Analysis, noise reduction,
// compression, levels and limiting on each channel alone. A chain's level steps and the analysis's voice level look
// only at that channel's turns (currentVoiceSpans), so a person who talks little is set to the same level as one who
// talks a lot. Then the spill is turned down (reduceSpill) and, if asked, the voices brought closer together
// (narrowVoices), with a limiter after it so the peaks stay under the chain's ceiling.
#include "EditOps.h"
#include "Effects.h"
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wuv
{
using Spans = std::vector<std::pair<std::int64_t, std::int64_t>>;   // [start, end) in samples

struct TwoMicFinding
{
    bool found = false;
    std::string why;                       // a line for people: why it is (or isn't) two microphones
    double frameSeconds = 0.01;
    int frameSamples = 0;                  // the slices' length in samples
    std::array<float, 2> roomDb { -200.0f, -200.0f };    // each channel's room tone (10 ms RMS, quiet tenth)
    std::array<float, 2> voiceDb { -200.0f, -200.0f };   // each channel's own voice (its turns, 90th percentile)
    std::array<float, 2> spillDb { 0.0f, 0.0f };         // the OTHER voice in this channel, dB under that voice in its own
    std::array<double, 2> leadSeconds { 0.0, 0.0 };     // how long each side led clearly
    std::array<std::vector<char>, 2> own;                // per 10 ms slice: this channel's own voice is there
    std::array<Spans, 2> turns;
    std::array<double, 2> talkSeconds { 0.0, 0.0 };   // each side's turns, in all
    std::string text() const;
};

// [start, start + length) of `stereo` (length -1: to the end); the spans found count from `start`
TwoMicFinding findTwoMics (const Buffer& stereo, double rate, std::int64_t start = 0, std::int64_t length = -1);

// The spill: while it is the other person's turn (they spoke last, pauses included) and this side's own voice isn't
// near, this side is turned down by its `depthDb` (opens 30 ms before its own voice; closes over 100 ms, 0.25 s after
// it). The chain usually raises the quieter person more, their spill with them: their side goes down further.
void reduceSpill (Buffer& stereo, const TwoMicFinding&, std::array<float, 2> depthDb = { 15.0f, 15.0f });

// A side's RMS level steps aim this much higher (the voice is on one side, not both: half the channels' mean
// power - see NormalizeStep; loudness in LUFS adds the channels, so it needs nothing)
constexpr float twoMicLevelOffsetDb = 3.01f;

// How far apart the voices end up
enum class TwoMicSpread { keep = 0, narrow = 1, centre = 2 };
const char* spreadName (TwoMicSpread);
// Each voice placed at -pan / +pan (narrow 0.3, centre 0) with constant power: a voice alone keeps its loudness
void narrowVoices (Buffer& stereo, TwoMicSpread);

// (1.2.0, the owner: asked AFTER the chain) "Narrow Voices": the voices of a two-microphone recording placed closer
// together, then a true-peak limiter at `Ceiling` if that raised the peaks over it. Its own undo step, so Undo takes
// back only the placing. Not in the menus; MainComponent applies it after a chain treated two microphones.
inline constexpr const char* narrowVoicesName = "Narrow Voices";
std::unique_ptr<Effect> createNarrowVoicesEffect (TwoMicSpread = TwoMicSpread::narrow, float ceilingDb = -1.0f);

// What happened on Apply (shared by a chain and its copies; filled by the render, read by the window afterwards)
struct TwoMicResult
{
    bool used = false;
    TwoMicFinding finding;
    TwoMicSpread spread = TwoMicSpread::keep;
    std::array<std::string, 2> roomReports;   // each side's Room Tone Analysis report
    std::array<std::vector<std::string>, 2> eq;   // (1.2.2) each side's EQ and filters, one line each
    float ceilingDb = 0;                      // where the sides' peaks ended (dBTP): the ceiling for narrowing them
    std::string text() const;
};

// The current render's own-voice spans (one channel of a two-microphone recording), or null: a chain's Normalize
// (loudness, RMS) and Room Tone Analysis's voice level look only at these
const Spans*& currentVoiceSpans();
struct ScopedVoiceSpans
{
    explicit ScopedVoiceSpans (const Spans* s) : before (currentVoiceSpans()) { currentVoiceSpans() = s; }
    ~ScopedVoiceSpans() { currentVoiceSpans() = before; }
    ScopedVoiceSpans (const ScopedVoiceSpans&) = delete;
    ScopedVoiceSpans& operator= (const ScopedVoiceSpans&) = delete;
private:
    const Spans* before;
};
// The audio inside the spans, end to end (all of `b` when there are none or they hold under 1 s)
Buffer spanAudio (const Buffer& b, const Spans*);
bool overlapsSpans (const Spans&, std::int64_t start, std::int64_t length);   // more than half of it inside
} // namespace wuv
