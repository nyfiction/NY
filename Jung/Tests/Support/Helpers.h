// What many test suites share (1.1.0): the generated test sample library, sample voices, the sequencer and launcher
// driven by a simulated host, Grooves for tests, variation bars, saved state. Ported from the old test file's helpers.

#pragma once

#include "TestHost.h"
#include "../../Source/Engine/ModMatrix.h"
#include "../../Source/Seq/Clock.h"
#include "../../Source/Seq/GrooveParser.h"
#include "../../Source/Seq/Launcher.h"
#include "../../Source/Seq/PatternPlayer.h"
#include "../../Source/Seq/Variation.h"
#include "../../Source/Text.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace jungtest
{
//==============================================================================
// M2: a small generated sample library in a temp folder ($JUNG_SAMPLE_DIR points at it; the runner makes it).
//   Test/Sine_48k     mono, 0.5 s, 440 Hz, amplitude 0.5, 48 kHz
//   Test/Sine_44k     the same at 44.1 kHz (resampling)
//   Test/Clicks       stereo, 48000 frames: at every multiple of 3000 frames (16 equal parts) a 100-frame impulse; part i
//                     has amplitude (i + 1) / 20, +L and -R
//   Breaks/Marked     the same clicks, with library markers at 0, 1000, 5000, 20000
std::filesystem::path& testLibrary();
void createTestLibrary();
// A 32-bit float WAV of `channels` at `rate` (test files)
void writeTestWav (const std::filesystem::path&, const std::vector<std::vector<float>>& channels, double rate);

// Voice `voice` plays `id` in SAMPLE mode, transparent (no drive, filter open, 0 dB, centre); loaded at once.
void setupSampleVoice (TestJung&, const std::string& id, int voice = 0);
// Time (s) of the last sample louder than `threshold` on channel 0
double lastSound (const Audio&, float threshold = 1.0e-3f);
// Index and value of the first `count` impulses (rising edges above 0.02) on a channel
std::vector<std::pair<int, float>> impulses (const Audio&, int ch, int count = 32);

// M3
void setMod (TestJung&, int voice, int slot, jung::ModSource, jung::ModDest, float amount);
inline double rmsOf (const Audio& b, int ch, double from, double to) { return std::sqrt (energy (b, ch, from, to) / ((to - from) * sr)); }

//==============================================================================
// M4: the sequencer clock and pattern playback, driven by a simulated host (no engine).
struct Played { int64_t sample; int voice; float velocity; int slice = -1; };

// Simulates a host for `total` samples: `host (blockStart)` gives the host state at each block's start; blockSize <= 0 =
// random sizes; `onBlock (start, n, time)` may launch or stop things.
template <typename HostFn, typename BlockFn>
std::vector<Played> runSequencer (jung::Clock& clock, jung::PatternPlayer& player, int64_t total, int blockSize,
                                  HostFn&& host, BlockFn&& onBlock)
{
    std::vector<Played> played;
    std::array<jung::SeqEvent, jung::PatternPlayer::maxEventsPerBlock> events {};
    std::mt19937 rng (99);
    for (int64_t s = 0; s < total;)
    {
        const int n = (int) std::min<int64_t> (total - s, blockSize > 0 ? blockSize : 1 + (int) (rng() % 1024u));
        auto t = clock.advance (host (s), n);
        onBlock (s, n, t);
        t = clock.getBlockTime();
        const int count = player.process (t, n, events.data(), (int) events.size());
        for (int i = 0; i < count; ++i)
        {
            played.push_back ({ s + events[(size_t) i].offset, events[(size_t) i].voice, events[(size_t) i].velocity });
            player.markPlayed (events[(size_t) i].ppq);
        }
        s += n;
    }
    return played;
}

// 1 bar of 4/4, 16 sixteenths on voice 0; velocity = (step + 1) / 16
jung::Pattern sixteenths();
jung::HostInfo playingAt (double ppq, double bpm = 120.0, int num = 4, int den = 4, bool reportBar = false);

//==============================================================================
// M5: Grooves and the launcher.

// Pattern i = 16 sixteenths on voice i % 8, velocity (step + 1) / 16, and the pattern number (+ sliceBase) in the slice
// field: every played step tells which pattern and step it came from.
std::unique_ptr<jung::Groove> testGroove (int sliceBase = 0);

struct NoteAt { int64_t sample; int note; bool on = true; };

// As the engine does: steps before a note play first; a schedule change re-collects.
template <typename HostFn, typename BlockFn>
std::vector<Played> runLauncher (jung::Clock& clock, jung::Launcher& launcher, int64_t total, int blockSize,
                                 HostFn&& host, const std::vector<NoteAt>& notes, BlockFn&& perBlock)
{
    std::vector<Played> played;
    std::array<jung::SeqEvent, jung::PatternPlayer::maxEventsPerBlock> ev {};
    std::mt19937 rng (7);
    for (int64_t s = 0; s < total;)
    {
        const int n = (int) std::min<int64_t> (total - s, blockSize > 0 ? blockSize : 1 + (int) (rng() % 1024u));
        auto t = clock.advance (host (s), n);
        if (clock.didTransportStop())
            launcher.stopNow();
        perBlock (s);
        int count = 0, next = 0;
        auto collect = [&] (int from)
        {
            count = launcher.getPlayer().process (t, n, ev.data(), (int) ev.size());
            next = 0;
            while (next < count && ev[(size_t) next].offset < from)
                ++next;
        };
        auto playUntil = [&] (int to)
        {
            for (; next < count && ev[(size_t) next].offset < to; ++next)
            {
                const auto& e = ev[(size_t) next];
                played.push_back ({ s + e.offset, e.voice, e.velocity, e.slice });
                launcher.getPlayer().markPlayed (e.ppq);
            }
        };
        collect (0);
        for (const auto& note : notes)
            if (note.sample >= s && note.sample < s + n)
            {
                const int off = (int) (note.sample - s);
                playUntil (off);
                bool changed;
                if (note.on)
                {
                    if (! t.running)
                        t = clock.startInternal (off);
                    changed = launcher.noteOn (note.note, t.ppqAt (off), t);
                }
                else
                    changed = launcher.noteOff (note.note, t.ppqAt (off), t);
                if (changed)
                    collect (off);
            }
        playUntil (n);
        s += n;
    }
    return played;
}

// What played as "pattern.step" strings, e.g. "1.9" = pattern 1, step 9
std::vector<std::string> patternSteps (const std::vector<Played>&);

//==============================================================================
// M6: variations.
std::unique_ptr<jung::Groove> factoryGroove (const std::string& id);
jung::VarBar writtenBar (const jung::Pattern&, int patternBar);
bool sameBar (const jung::VarBar&, const jung::VarBar&);
int countVoice (const jung::VarBar&, int voice, float fromPos = 0.0f);

// M7: the closed-hat hits (voice index 2) the engine played, as ppq positions at 120 bpm
std::vector<double> hatPositions (const std::vector<jung::JungEngine::TriggerRecord>&);
bool containsPosition (const std::vector<double>&, double x);
int countIn (const std::vector<double>&, double from, double to);

// M8: state and audio
bool buffersIdentical (const Audio&, const Audio&);   // channels 0 and 1, sample for sample

// M9b
bool sameSteps (const jung::Groove&, const jung::Groove&);
} // namespace jungtest
