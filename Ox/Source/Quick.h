// Quick mode: three faders (GATE, COMP, GAIN) and a mode (Voice, Guitars, Drums, Bass) that set Ox's gate, compressor,
// limiter and output level for that kind of sound. The faders never write those sections' own parameters: while Quick
// is on, the plug-in uses quickValues() in their place (the panel shows them greyed), and turning Quick off brings the
// sections' own settings back. "Edit in full" copies quickValues() into the sections' parameters and turns Quick off.
//
// quickValues() is plain arithmetic into a fixed array (no allocation): the audio thread calls it every block.
// Paths are the parameters' ids ("Gate/Threshold"). What a mode does is what saved songs sound like: tune it before a
// release, not after. A new mode goes at the end of quickModeNames (a song keeps the mode's number).
#pragma once

#include <array>
#include <string_view>

namespace ox
{
enum class QuickMode { voice, guitars, drums, bass, mix };   // (Bass added in 0.8.0: shown before Drums; Mix 0.12.0)
constexpr std::array<std::string_view, 5> quickModeNames { "Voice", "Guitars", "Drums", "Bass", "Mix" };
// SPEED (0.10.0): how quickly COMP grabs. Normal is each mode's own timing (as before 0.10.0); Slow lets more of each
// word's or note's start through; Fast holds peaks tighter. (The parameter's choices in this order.)
enum class QuickSpeed { fast, normal, slow };
// LIMITER (0.12.0): the limiter's mode while Quick is on. Zero adds no delay (as before 0.12.0); Fast delays 0.4 ms;
// Brickwall is the true-peak limiter (holds -1 dBTP exactly, delays by its look-ahead). Choices in this order.
enum class QuickLimiter { zero, fast, brickwall };
// COMP KEY (0.12.1, the owner): what COMP listens to. Auto is each mode's own sidechain high-pass (as before 0.12.1:
// Voice 100 Hz, Guitars 80, Drums 40, Bass 20, Mix 90); the others make it deaf below 125, 250 or 500 Hz (the compressor's
// key filter goes up to 500) (on drums:
// the kick no longer drives it, the snare and cymbals do). Choices in this order.
enum class QuickKey { automatic, hz125, hz250, hz500 };
constexpr std::array<float, 4> quickKeyHz { 0.0f, 125.0f, 250.0f, 500.0f };
// DUCK (0.14.0, the owner): the Duck section while Quick is on: off, or this deep (dB) while the sidechain plays
// (a bass under the kick); its release as the Duck section's default. Choices in this order.
constexpr std::array<float, 4> quickDuckDb { 0.0f, 3.0f, 6.0f, 9.0f };

struct QuickFaders
{
    QuickMode mode = QuickMode::voice;
    float gateDb = -80.0f;   // the gate's threshold; at its bottom (-80) the gate is off
    float compDb = 6.0f;     // how hard it compresses (0: off)
    float gainDb = 0.0f;     // up: the limiter's gain (it never clips); down: the output level
    QuickSpeed speed = QuickSpeed::normal;
    float liftDb = 0.0f;     // the LEVEL switch's lift (0 at Match), added to GAIN
    QuickLimiter limiter = QuickLimiter::zero;
    QuickKey key = QuickKey::automatic;
    float duckDb = 0.0f;     // DUCK: 0 off, else the depth (0.14.0)
};

struct QuickValue
{
    std::string_view path;   // a parameter's id
    float value;             // its plain value (On / Off: 1 / 0, a choice: its index)
};

constexpr float quickGateOffDb = -80.0f, quickGateMaxDb = -20.0f;
constexpr float quickCompMaxDb = 24.0f;
constexpr float quickGainMinDb = -12.0f, quickGainMaxDb = 18.0f;
constexpr int quickValueCount = 40;

std::array<QuickValue, quickValueCount> quickValues (const QuickFaders& faders);

// Its place in quickValues(), or -1 when Quick does not set it
int quickSlotOf (std::string_view path);
} // namespace ox
