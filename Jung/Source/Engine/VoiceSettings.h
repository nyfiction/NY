// Plain per-voice settings, read once per block from the parameters. No JUCE dependency, so
// the engine can be unit-tested on its own.

#pragma once

#include <array>

namespace jung
{
inline constexpr int numVoices = 8;
inline constexpr int numOutputBuses = 9;   // Main + Out 2..9 (stereo each); Out 9 is the bass's (0.29.0)
inline constexpr int numVoiceOutputs = 8;  // a drum voice's OUTPUT: Main, Out 2..8
inline constexpr int bassBus = 8;          // Out 9
inline constexpr int numChokeGroups = 4;   // A..D (0 = off)

enum class VoiceMode  { synth = 0, sample = 1 };
enum class SynthModel { kick = 0, snare = 1, hat = 2 };
enum class FilterType { lowPass = 0, bandPass = 1, highPass = 2 };

// Mod matrix (M3). Sources: LFO and random are bipolar (-1..1); envelope, velocity and
// aftertouch are unipolar (0..1).
inline constexpr int numModSlots = 4;
enum class ModSource { off = 0, lfo, envelope, velocity, random, aftertouch };
enum class ModDest   { pitch = 0, cutoff, level, pan, decay, start };
enum class LfoShape  { sine = 0, triangle, saw, square, sampleHold };

struct ModSlot
{
    ModSource source = ModSource::off;
    ModDest dest = ModDest::pitch;
    float amount = 0.0f;   // -1..1
};

struct VoiceSettings
{
    VoiceMode mode = VoiceMode::synth;
    int outputBus = 0;           // 0 = Main, 1..7 = Out 2..8
    float levelDb = 0.0f;
    float pan = 0.0f;            // -1 (left) .. +1 (right)
    float tuneSemis = 0.0f;      // shifts every pitch of the voice
    float decayMs = 300.0f;      // amp (tone) decay, to -60 dB
    float velSens = 0.7f;        // 0 = velocity ignored, 1 = fully dynamic
    float velPush = 0.0f;        // 1.8.0: the VELOCITY knob, -100..+100, 0 = hits as played (Velocity.h)
    int chokeGroup = 0;          // 0 = off, 1..4 = A..D
    FilterType filterType = FilterType::lowPass;
    float cutoffHz = 20000.0f;
    float resonance = 0.0f;      // 0..1
    float drive = 0.0f;          // 0..1

    // Synth mode
    SynthModel model = SynthModel::kick;
    float freqHz = 50.0f;        // base tone frequency
    float pitchEnvSemis = 0.0f;  // the hit starts this much higher and falls to freqHz
    float pitchDecayMs = 40.0f;
    float noiseMix = 0.0f;       // 0 = tone only, 1 = noise only
    float noiseDecayMs = 200.0f;
    float noiseToneHz = 5000.0f; // centre of the noise / metal band-pass
    float click = 0.0f;          // transient at the start of the hit

    // Sample mode
    float sampleStart = 0.0f;       // 0..1 of the slice (or whole sample)
    float sampleAttackMs = 0.0f;
    float sampleHoldMs = 10000.0f;  // >= sampleHoldInfinite: play to the end of the slice
    float sampleDecayMs = 200.0f;   // after the hold, to -60 dB
    int sliceCount = 0;             // 0 = off (whole sample), -1 = the sample's markers, else 2..32
    int slice = 0;                  // 0-based; wraps around the slice count
    float samplePitchSemis = 0.0f;  // adds to tuneSemis for the sample
    float sampleLpHz = 20000.0f;    // the sample's own low-pass (4-pole ladder); 20 kHz + no resonance = off
    float sampleLpRes = 0.0f;       // 0..1

    // Modulation (M3)
    LfoShape lfoShape = LfoShape::sine;
    float lfoRateHz = 2.0f;         // used when lfoSyncBeats == 0
    float lfoSyncBeats = 0.0f;      // > 0: one LFO cycle lasts this many quarter notes
    bool lfoRetrigger = false;      // true: restarts on every hit; false: follows the song position
    float modEnvAttackMs = 0.0f;
    float modEnvDecayMs = 200.0f;
    std::array<ModSlot, numModSlots> mods { ModSlot { ModSource::off, ModDest::pitch, 0.0f },
                                            ModSlot { ModSource::off, ModDest::cutoff, 0.0f },
                                            ModSlot { ModSource::off, ModDest::level, 0.0f },
                                            ModSlot { ModSource::off, ModDest::pan, 0.0f } };
};

inline constexpr float sampleHoldInfinite = 9999.0f;

using KitSettings = std::array<VoiceSettings, numVoices>;
} // namespace jung
