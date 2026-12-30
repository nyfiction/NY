// Parameter IDs, the factory voice defaults and the choice lists: plain C++, shared by the engine, the parameter table
// (Engine/ParamTable.h) and the plug-in shells. Moved out of Parameters.h in 1.0.2 (the makeasound plan, step 2).
//
// Parameter IDs are a contract with saved songs: never rename or remove one, only add.
// Per-voice IDs are "v<1..8>_<suffix>", e.g. "v3_decay".

#pragma once

#include "VoiceSettings.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace jung
{
namespace id
{
    inline constexpr const char* masterVolume = "masterVol";
    inline constexpr const char* keyMode      = "keyMode";     // unused since 0.13.1 (was Latch / Gate); kept for saved songs
    inline constexpr const char* patternKeyLow = "patKeyLow";  // lowest pattern key (MIDI note)
    inline constexpr const char* varAmount    = "varAmount";   // variation amount 0..1 (0 = as written)
    inline constexpr const char* varFills     = "var_fills";   // 1.10.0, FILLS: the chance of a fill in every 4th bar, 0..1
    inline constexpr const char* varMode      = "varMode";     // Pattern + Bar / Pattern Only
    inline constexpr const char* varCycle     = "varCycle";    // Pattern Only cycle: 4 / 8 / 16 bars
    inline constexpr const char* patPressure  = "patAT";       // pattern density source: Off/Channel/Poly/Both
    inline constexpr const char* patThreshold = "patATThresh"; // pressure for level 1: polyrhythm (0.9.0)
    inline constexpr const char* patPolyThreshold = "patATPoly"; // pressure for level 2: extra polyrhythm (0.9.0)
    inline constexpr const char* pitchBendRange = "pbRange";   // pitch wheel range (0.7.0)
    inline constexpr const char* modWheelMode   = "mwMode";    // mod wheel: groove intensity (0.7.0)
    inline constexpr const char* swing          = "swing";     // groove swing 0.5 (straight) .. 0.75 (0.15.0)
    inline constexpr const char* outputMode     = "outMode";   // OUTPUTS: Stereo / Multi (0.23.0)
    inline constexpr const char* presetKeys     = "presetKeys"; // SWITCHING: C2..B2 load presets (0.27.0)
    inline constexpr const char* endOnOne       = "endOnOne";   // "1st": releasing the keys ends on the next bar's beat 1 (0.61.0)
    inline constexpr const char* masterPush     = "master_push";       // 1.9.0: MASTER VELOCITY, -100..+100 (Engine/Velocity.h)
    // 1.10.0: what aftertouch adds; any of the three together
    inline constexpr const char* pressTriplets  = "press_triplets";    // the polyrhythm / bass figures, by LEVEL 1 and 2
    inline constexpr const char* pressVelocity  = "press_velocity";    // up to +100 on MASTER VELOCITY
    inline constexpr const char* pressIntensity = "press_intensity";   // as the mod wheel: busier, then rolls / double-time
    inline constexpr const char* masterPushBy   = "master_push_by";    // what else moves it: nothing / the mod wheel / the pitch wheel

    // 1.11.0: NOTES mode (NoteKeys.h). All three are playing choices: presets and kits leave them alone.
    inline constexpr const char* playMode       = "play_mode";   // GROOVE (keys start patterns) / NOTES (each key plays one drum)
    inline constexpr const char* noteHat        = "note_hat";    // what opens the hi-hat: nothing / the mod wheel / a foot pedal (CC 4)
    inline constexpr const char* noteShank      = "note_shank";  // G#1: the hi-hat's pedal (General MIDI) / shank (Logic's kits)
    inline bool isNotesChoice (std::string_view pid) { return pid == playMode || pid == noteHat || pid == noteShank; }

    // JungBass (1.11.0): how it is played. Only JungBass shows them to the host (params::isForHost); presets and bass kits
    // leave them alone.
    namespace jungbass
    {
        inline constexpr const char* prefix    = "jb_";
        inline constexpr const char* overlap   = "jb_overlap";    // a key pressed while another is held: slides / a new note
        inline constexpr const char* octave    = "jb_octave";     // -3..3
        // A bass sounds an octave below the key it is written on, in Logic's own basses and its Session Players too: E1 (MIDI 40) is
        // the low E string, 41 Hz. So OCTAVE 0 is an octave under the key
        inline constexpr int keyToPitch = -12;
        inline constexpr const char* takes     = "jb_takes";      // held-note takes / short takes
        inline constexpr const char* pressVib  = "jb_pressVib";   // what aftertouch adds; any of the three together
        inline constexpr const char* pressBright = "jb_pressBright";
        inline constexpr const char* pressLoud = "jb_pressLoud";
        inline constexpr const char* wheel     = "jb_wheel";      // the mod wheel: nothing / vibrato / brightness / loudness
        inline constexpr const char* bend      = "jb_bend";       // the pitch wheel's range (Jung's pbRange is the drums')
        inline constexpr const char* duckKey   = "jb_duckKey";    // DUCK listens to the side chain's kick (its lows) / all of it
        inline bool isOne (std::string_view pid) { return pid.substr (0, 3) == prefix; }
    }

    // Per-voice suffixes. Use voiceParamId (voice, suffix) to build the full ID.
    inline constexpr const char* mode        = "mode";
    inline constexpr const char* output      = "out";
    inline constexpr const char* level       = "level";
    inline constexpr const char* pan         = "pan";
    inline constexpr const char* tune        = "tune";
    inline constexpr const char* decay       = "decay";
    inline constexpr const char* velSens     = "velSens";   // how much quieter soft hits are: part of a kit, no knob since 1.8.0
    inline constexpr const char* velPush     = "push";      // 1.8.0: the VELOCITY knob, -100..+100 (Engine/Velocity.h)
    inline constexpr const char* choke       = "choke";
    inline constexpr const char* filterType  = "fltType";
    inline constexpr const char* cutoff      = "cutoff";
    inline constexpr const char* resonance   = "reso";
    inline constexpr const char* drive       = "drive";
    inline constexpr const char* model       = "model";
    inline constexpr const char* freq        = "freq";
    inline constexpr const char* pitchEnv    = "pEnv";
    inline constexpr const char* pitchDecay  = "pDecay";
    inline constexpr const char* noiseMix    = "noise";
    inline constexpr const char* noiseDecay  = "nDecay";
    inline constexpr const char* noiseTone   = "nTone";
    inline constexpr const char* click       = "click";

    // Sample mode (M2)
    inline constexpr const char* sampleStart  = "sStart";
    inline constexpr const char* sampleAttack = "sAttack";
    inline constexpr const char* sampleHold   = "sHold";
    inline constexpr const char* sampleDecay  = "sDecay";
    inline constexpr const char* slices       = "sSlices";
    inline constexpr const char* slice        = "sSlice";
    inline constexpr const char* samplePitch  = "sPitch";     // sample pitch, semitones (adds to Tune)
    inline constexpr const char* sampleLp     = "sLpCut";     // the sample's ladder low-pass
    inline constexpr const char* sampleLpRes  = "sLpRes";

    // Modulation (M3). Slot suffixes are "m<1..4>" + modSource/modDest/modAmount, e.g. "v2_m3Amt".
    inline constexpr const char* lfoRate      = "lfoRate";
    inline constexpr const char* lfoShape     = "lfoShape";
    inline constexpr const char* lfoSync      = "lfoSync";
    inline constexpr const char* lfoRetrig    = "lfoRetrig";
    inline constexpr const char* modEnvAttack = "menvA";
    inline constexpr const char* modEnvDecay  = "menvD";
    inline constexpr const char* modSource    = "Src";
    inline constexpr const char* modDest      = "Dst";
    inline constexpr const char* modAmount    = "Amt";

    // The bass voice (0.29.0): "bass_" + these.
    namespace bass
    {
        inline constexpr const char* mode     = "bass_mode";
        inline constexpr const char* keys     = "bass_keys";     // Latch / Hold
        inline constexpr const char* level    = "bass_level";
        inline constexpr const char* pan      = "bass_pan";
        inline constexpr const char* tune     = "bass_tune";
        inline constexpr const char* glide    = "bass_glide";
        inline constexpr const char* velSens  = "bass_vel";      // as the drums' velSens
        inline constexpr const char* velPush  = "bass_push";     // 1.8.0: the VELOCITY knob
        inline constexpr const char* wave     = "bass_wave";
        inline constexpr const char* detune   = "bass_detune";
        inline constexpr const char* sub      = "bass_sub";
        inline constexpr const char* drive    = "bass_drive";
        inline constexpr const char* filterType = "bass_fltType";
        inline constexpr const char* cutoff   = "bass_cutoff";
        inline constexpr const char* resonance = "bass_reso";
        inline constexpr const char* filterEnv = "bass_fEnv";
        inline constexpr const char* filterDecay = "bass_fDecay";
        inline constexpr const char* attack   = "bass_attack";
        inline constexpr const char* decay    = "bass_decay";
        inline constexpr const char* sustain  = "bass_sustain";
        inline constexpr const char* release  = "bass_release";
        inline constexpr const char* lfoShape = "bass_lfoShape";
        inline constexpr const char* lfoRate  = "bass_lfoRate";
        inline constexpr const char* lfoSync  = "bass_lfoSync";
        inline constexpr const char* lfoCutoff = "bass_lfoCut";
        inline constexpr const char* lfoPitch = "bass_lfoPitch";
        inline constexpr const char* pitchWheel = "bass_pWheel";
        inline constexpr const char* compThreshold = "bass_comp";   // 0.34.0: compressor threshold, 0 dB = off
        inline constexpr const char* vibrato  = "bass_vib";         // 0.64.0: modelled finger vibrato on long notes, cents (0 = off)
        inline constexpr const char* midGain  = "bass_midGain";     // 0.70.0: a mid EQ band, cut / boost in dB (0 = off)
        inline constexpr const char* midFreq  = "bass_midFreq";     // 0.70.0: its centre frequency, Hz (0.114.0: the panel's LoMID)
        inline constexpr const char* hiMidGain = "bass_hiMidGain";  // 0.114.0: a second mid band, the panel's HiMID (0 = off)
        inline constexpr const char* hiMidFreq = "bass_hiMidFreq";  // 0.114.0: its centre frequency, Hz (the same range)
        inline constexpr const char* lowGain  = "bass_lowGain";     // 0.99.0: a LOW EQ band, cut / boost in dB (0 = off)
        inline constexpr const char* lowFreq  = "bass_lowFreq";     // 0.99.0: its frequency, Hz (the shelf's corner, the bell's centre)
        inline constexpr const char* lowShape = "bass_lowShape";    // 0.99.0: Shelf (0) / Bell (1); never reorder
        inline constexpr const char* duck     = "bass_duck";        // 0.34.0: duck by the kick, 0..1   // 0.33.0: the pitch wheel bends the bass too (on/off)

        // Playing choices, not the sound: presets and kits leave them alone (Latch / Hold, pitch wheel).
        inline bool isPlayingChoice (std::string_view pid) { return pid == keys || pid == pitchWheel; }
    }
}

// "v3_decay" (voice 0-based)
inline std::string voiceParamKey (int voice, std::string_view suffix)
{
    return "v" + std::to_string (voice + 1) + "_" + std::string (suffix);
}

// e.g. modParamKey (1, 2, id::modAmount) = "v2_m3Amt" (voice and slot 0-based)
inline std::string modParamKey (int voice, int slot, std::string_view what)
{
    return voiceParamKey (voice, "m" + std::to_string (slot + 1) + std::string (what));
}

// The factory kit: what each voice is when Jung is first loaded. Since the first Logic test,
// a new Jung plays the Classic samples (FactoryLibrary.h: defaultKitSample), so filters are
// open and drive is 0; the synth settings below are the fallback when a sample isn't
// installed (the processor switches that voice to Synth).
inline VoiceSettings defaultVoice (int voice)
{
    VoiceSettings v;
    v.mode = VoiceMode::sample;
    v.filterType = FilterType::lowPass;
    v.cutoffHz = 20000.0f;   // open: the samples are already shaped
    switch (voice)
    {
        case 0:   // Kick
            v.model = SynthModel::kick; v.freqHz = 52; v.pitchEnvSemis = 30; v.pitchDecayMs = 35;
            v.decayMs = 320; v.click = 0.45f; v.noiseMix = 0.04f; v.noiseDecayMs = 20; v.noiseToneHz = 3000;
            v.levelDb = -8.0f; break;
        case 1:   // Snare
            v.model = SynthModel::snare; v.freqHz = 190; v.pitchEnvSemis = 7; v.pitchDecayMs = 20;
            v.decayMs = 160; v.noiseMix = 0.62f; v.noiseDecayMs = 210; v.noiseToneHz = 3600;
            v.click = 0.2f; v.levelDb = -9.0f; break;
        case 2:   // Closed hat (chokes the open hat)
            v.model = SynthModel::hat; v.freqHz = 410; v.decayMs = 45; v.noiseMix = 0.45f; v.noiseDecayMs = 40;
            v.noiseToneHz = 9000; v.chokeGroup = 1; v.pan = 0.15f; v.levelDb = -15.0f; v.velSens = 0.8f; break;
        case 3:   // Open hat
            v.model = SynthModel::hat; v.freqHz = 410; v.decayMs = 420; v.noiseMix = 0.45f; v.noiseDecayMs = 380;
            v.noiseToneHz = 8500; v.chokeGroup = 1; v.pan = 0.15f; v.levelDb = -16.0f;
            v.sliceCount = -1;   // 0.48.0: Markers, so a two-zone sample plays open (zone 1) or pedal (zone 2) per step
            break;
        case 4:   // Ghost snare
            v.model = SynthModel::snare; v.freqHz = 330; v.pitchEnvSemis = 5; v.pitchDecayMs = 10;
            v.decayMs = 70; v.noiseMix = 0.4f; v.noiseDecayMs = 90; v.noiseToneHz = 5000;
            v.levelDb = -11.0f; v.velSens = 0.9f; v.pan = -0.1f; break;
        case 5:   // Tom
            v.model = SynthModel::kick; v.freqHz = 120; v.pitchEnvSemis = 12; v.pitchDecayMs = 60;
            v.decayMs = 260; v.click = 0.15f; v.noiseMix = 0.08f; v.noiseDecayMs = 30; v.noiseToneHz = 2000;
            v.pan = -0.25f; v.levelDb = -12.0f; break;
        case 6:   // Ride
            v.model = SynthModel::hat; v.freqHz = 530; v.decayMs = 650; v.noiseMix = 0.3f; v.noiseDecayMs = 300;
            v.noiseToneHz = 7000; v.levelDb = -17.0f; v.pan = -0.3f; break;
        default:  // Break (sliced at its markers; the Grooves' voice-8 lane chops it). Synth fallback: a shaker.
            v.model = SynthModel::hat; v.freqHz = 400; v.decayMs = 60; v.noiseMix = 1.0f; v.noiseDecayMs = 70;
            v.noiseToneHz = 7000; v.sliceCount = -1; v.levelDb = -12.0f; break;
    }
    return v;
}

// Choice lists. Never reorder: songs store the index.
inline std::vector<std::string> modSourceNames() { return { "Off", "LFO", "Mod Env", "Velocity", "Random", "Aftertouch" }; }
inline std::vector<std::string> modDestNames()   { return { "Pitch", "Cutoff", "Level", "Pan", "Decay", "Start" }; }
inline std::vector<std::string> lfoShapeNames()  { return { "Sine", "Triangle", "Saw", "Square", "S&H" }; }

// LFO sync: Off (use Rate in Hz), or one cycle per musical length (in quarter notes).
inline std::vector<std::string> lfoSyncNames()
{
    return { "Off", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T" };
}
inline float lfoSyncBeats (int index)
{
    static constexpr float beats[] { 0.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f,
                                     2.0f / 3.0f, 1.0f / 3.0f, 1.0f / 6.0f };
    return beats[std::clamp (index, 0, 11)];
}

// Slices choice: Off (whole sample), 2..32 equal parts, or the library's Markers.
inline std::vector<std::string> sliceNames() { return { "Off", "2", "4", "8", "16", "32", "Markers" }; }
inline int sliceCountFromChoice (int index)
{
    static constexpr int counts[] { 0, 2, 4, 8, 16, 32, -1 };
    return counts[std::clamp (index, 0, 6)];
}
inline int sliceChoiceIndex (int count)
{
    for (int i = 0; i < 7; ++i)
        if (sliceCountFromChoice (i) == count) return i;
    return 0;
}

// Pitch wheel ranges (choice index -> semitones).
inline std::vector<std::string> pitchBendRangeNames() { return { "Off", "1 st", "2 st", "3 st", "5 st", "7 st", "12 st", "24 st" }; }
inline float pitchBendRangeValue (int index)
{
    static constexpr float semis[] { 0.0f, 1.0f, 2.0f, 3.0f, 5.0f, 7.0f, 12.0f, 24.0f };
    return semis[std::clamp (index, 0, 7)];
}
} // namespace jung
