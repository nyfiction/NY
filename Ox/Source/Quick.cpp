#include "Quick.h"
#include <algorithm>

namespace ox
{
namespace
{
// One mode's character: the faders move what differs between them; the rest is fixed per mode
struct Tuning
{
    // gate / expander
    float gateMode, gateRange, gateRatio, gateAttack, gateHold, gateRelease, gateHysteresis, gateKeyHpf;
    // compressor: threshold = thresholdAt0 - thresholdPerDb x COMP; ratio = ratioAt0 + ratioPerDb x COMP
    float thresholdAt0, thresholdPerDb, ratioAt0, ratioPerDb, knee, attack, release, autoRelease, detector, character, scHpf;
    float autoMakeup = 1;   // Mix (0.12.0): 0, so COMP glues without pushing a whole mix's peaks into the limiter
};

// SPEED's Fast and Slow (0.10.0): the compressor's attack, release and auto release instead of the mode's own (Normal)
struct Timing { float attack, release, autoRelease; };
struct Speeds { Timing fast, slow; };

// Tuned 2026-12-12 from published practice (compressor and gate guides, Sound On Sound, a console maker's channel-strip
// guide, a three-fader vocal plug-in's manual) and the 125 factory presets of a console channel-strip plug-in (their medians per
// instrument), then calibrated with OxLab on recordings at -18 LUFS so that COMP's number roughly predicts the gain
// reduction on the loud parts (Voice: 3 -> ~1.5 dB, 12 -> ~6, 24 -> ~12.5). docs/Quick tuning and presets.md.
//
// Voice:   a soft expander for breaths and room (2:1, 20 dB, 250 ms out); a levelling compressor, ratio 2.5 .. 5,
//          soft knee, 3 ms in (slower let the peaks through: the peak-to-loudness ratio grew), auto release around
//          180 ms, its detector deaf below 100 Hz (plosives)
// Guitars: a firmer expander for amp hiss (3:1, 30 dB); a gentle compressor, 2 .. 3.5, a slower attack so the
//          pick comes through (15 ms), 250 ms, RMS detection and the feedback character (rounder). Distorted parts
//          hardly react: they are compressed already
// Drums:   a real gate between hits (fast in, 40 ms hold, 220 ms out, 6 dB hysteresis); a punchy compressor,
//          3 .. 6.5, harder knee, 15 ms in (the hit comes through), a short fixed release (120 ms), its detector
//          still hearing the kick (40 Hz)
// Bass (0.8.0, the owner's request; calibrated the same way on 4 basses: the song's DI, a synth bass, a fretless, a
//          5-string): a gentle expander only for hum and finger noise between notes (2:1, 15 dB, 300 ms out, its
//          key hearing the lows); an even, levelling compressor, ratio 3 .. 6, knee 6, 12 ms in (the pluck comes
//          through), auto release around 200 ms, RMS detection, the feedback character, its detector hearing
//          everything (a bass is mostly lows)
// Mix (0.12.0, the owner): a whole mix or a group bus. The gate fader is a gentle expander only (1.5:1, 6 dB at most:
//          noise and room between parts, never chopping); a glue compressor, ratio 1.5 .. 4, a wide knee, 30 ms in (the
//          transients pass), auto release around 300 ms, RMS detection, the feedback character, its detector deaf
//          below 90 Hz (the kick doesn't pump the mix), and no auto makeup (GAIN sets the level). Calibrated on the
//          owner's two mixes at -21 LUFS: COMP 6 -> ~1.5 dB on the loud parts, 12 -> ~4, 24 -> ~11
constexpr std::array<Tuning, 5> tunings { {
    //  gate: mode range ratio attack hold release hyst keyHpf | comp: thr0 thr/dB ratio0 ratio/dB knee attack release autoRel det char scHpf
    { 1, 20, 2, 2.0f, 50, 250, 4, 100,    -14.0f, 0.6f, 2.5f, 2.5f / 24.0f, 9, 3, 180, 1, 0, 0, 100 },
    { 1, 30, 3, 0.5f, 30, 200, 4, 80,     -19.0f, 0.8f, 2.0f, 1.5f / 24.0f, 6, 15, 250, 1, 1, 1, 80 },
    { 0, 30, 8, 0.1f, 40, 220, 6, 40,     -10.0f, 0.75f, 3.0f, 3.5f / 24.0f, 3, 15, 120, 0, 0, 0, 40 },
    { 1, 15, 2, 2.0f, 50, 300, 4, 20,     -18.0f, 0.7f, 3.0f, 3.0f / 24.0f, 6, 12, 200, 1, 1, 1, 20 },
    { 1, 6, 1.5f, 5.0f, 80, 400, 4, 20,   -14.0f, 0.6f, 1.5f, 2.5f / 24.0f, 12, 30, 300, 1, 1, 1, 90, 0 },
} };

// Voice's Slow fitted on vocals against a console strip's forward vocal preset (0.10.0: 30 ms in, 100 ms out, fixed);
// the others from the same practice as Normal: Fast roughly halves the times, Slow lets the pick, the pluck or the
// hit through for longer
constexpr std::array<Speeds, 5> speeds { {
    { { 1.0f, 120, 1 }, { 30.0f, 100, 0 } },     // Voice
    { { 5.0f, 150, 1 }, { 35.0f, 300, 1 } },     // Guitars
    { { 3.0f, 80, 0 }, { 30.0f, 150, 0 } },      // Drums
    { { 4.0f, 120, 1 }, { 30.0f, 250, 1 } },     // Bass
    { { 10.0f, 150, 1 }, { 60.0f, 600, 1 } },    // Mix
} };
} // namespace

std::array<QuickValue, quickValueCount> quickValues (const QuickFaders& f)
{
    const auto& t = tunings[(size_t) std::clamp ((int) f.mode, 0, (int) tunings.size() - 1)];
    const float gate = std::clamp (f.gateDb, quickGateOffDb, quickGateMaxDb);
    const float comp = std::clamp (f.compDb, 0.0f, quickCompMaxDb);
    const float gain = std::clamp (f.gainDb, quickGainMinDb, quickGainMaxDb) + std::clamp (f.liftDb, 0.0f, 12.0f);
    const auto& sp = speeds[(size_t) std::clamp ((int) f.mode, 0, (int) speeds.size() - 1)];
    const Timing timing = f.speed == QuickSpeed::fast ? sp.fast : f.speed == QuickSpeed::slow ? sp.slow
                                                       : Timing { t.attack, t.release, t.autoRelease };
    const bool gateOn = gate > quickGateOffDb + 0.05f, compOn = comp > 0.05f;
    return { {
        { "Gate/On", gateOn ? 1.0f : 0.0f },
        { "Gate/Mode", t.gateMode },              // 0 Gate, 1 Expander
        { "Gate/Threshold", gate },
        { "Gate/Range", t.gateRange },
        { "Gate/Ratio", t.gateRatio },
        { "Gate/Attack", t.gateAttack },
        { "Gate/Hold", t.gateHold },
        { "Gate/Release", t.gateRelease },
        { "Gate/Hysteresis", t.gateHysteresis },
        { "Gate/Key high-pass", t.gateKeyHpf },
        { "Gate/Key low-pass", 20000.0f },
        { "Gate/Key", 0.0f },                     // Internal
        { "Gate/Listen", 0.0f },
        { "Compressor/On", compOn ? 1.0f : 0.0f },
        { "Compressor/Threshold", std::max (-60.0f, t.thresholdAt0 - t.thresholdPerDb * comp) },
        { "Compressor/Ratio", t.ratioAt0 + t.ratioPerDb * comp },
        { "Compressor/Knee", t.knee },
        { "Compressor/Attack", timing.attack },
        { "Compressor/Release", timing.release },
        { "Compressor/Auto release", timing.autoRelease },
        { "Compressor/Detector", t.detector },    // 0 Peak, 1 RMS
        { "Compressor/Character", t.character },  // 0 Clean, 1 Smooth
        { "Compressor/Sidechain high-pass", f.key == QuickKey::automatic ? t.scHpf
                                                : quickKeyHz[(size_t) std::clamp ((int) f.key, 1, 3)] },   // COMP KEY
        { "Compressor/Sidechain", 0.0f },         // Internal
        { "Compressor/Stereo link", 100.0f },
        { "Compressor/Makeup", 0.0f },
        { "Compressor/Auto makeup", t.autoMakeup },   // pushing COMP makes it denser and louder, not quieter (not Mix)
        { "Compressor/Mix", 100.0f },
        { "Limiter/On", 1.0f },
        { "Limiter/Gain", std::clamp (gain, 0.0f, 24.0f) },    // (the limiter's range)
        { "Limiter/Ceiling", -1.0f },
        { "Limiter/Release", 100.0f },
        { "Limiter/Auto release", 1.0f },
        { "Limiter/Mode", (float) std::clamp ((int) f.limiter, 0, 2) },   // LIMITER: 0 Zero (no delay), 1 Fast, 2 Brickwall
        { "Limiter/Look-ahead", 5.0f },
        { "Limiter/Style", 0.0f },                // Transparent
        { "Output/Level", std::min (0.0f, gain) },
        { "Duck/On", f.duckDb > 0.0f ? 1.0f : 0.0f },   // DUCK (0.14.0)
        { "Duck/Depth", std::clamp (f.duckDb, 0.0f, 12.0f) },
        { "Duck/Release", 120.0f },
    } };
}

int quickSlotOf (std::string_view path)
{
    static const auto paths = quickValues ({});
    for (int i = 0; i < quickValueCount; ++i)
        if (paths[(size_t) i].path == path) return i;
    return -1;
}
} // namespace ox
