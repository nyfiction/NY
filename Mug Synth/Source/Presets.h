// Factory presets, compiled into the plugin.
//
// The host (Logic) sees these as the Audio Unit's "factory presets", via getNumPrograms() /
// setCurrentProgram(). Each preset lists only the parameters it changes, in real units
// (Hz, seconds, semitones...). Everything else is reset to its default first, so a preset
// always sounds the same no matter what was loaded before.
//
// Choice parameters use their index:
//   range: 0=32'  1=16'  2=8'  3=4'  4=2'
//   wave:  0=Triangle  1=Saw  2=Square  3=Pulse (oscNPw sets its width, default 30 %;
//          until 0.24.0 index 3 was Wide Pulse 30 % and 4 Narrow Pulse = now Pulse at 10 %)
//   LFO:   0=Triangle  1=Sine  2=Square  3=Saw  4=S&H
//   chorus: 0=Off  1=I  2=II        bools: 0 / 1

#pragma once

#include "Parameters.h"

#include <algorithm>
#include <cassert>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mug
{
struct Preset
{
    const char* category;
    const char* name;
    std::vector<std::pair<const char*, float>> values;

    std::string displayName() const { return std::string (category) + ": " + name; }
};

inline const std::vector<Preset>& factoryPresets()
{
    using namespace id;
    static const std::vector<Preset> presets {
        // Slot 0 was "Init: Default" until 0.9.0. It is every parameter at its default: two 16'
        // saws, a plain contoured ladder filter. No other preset is close to it, so the sound
        // stays, renamed into Keys. It stays at index 0 so no preset number shifts, and the test
        // tool relies on preset 0 being exactly the parameter defaults: keep it that way.
        { "Lead", "Basic Saws", {   // in "Keys" until 0.14.0 (Keys was removed)
            { velAmp, 0.55f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: defaults
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0 },   // defaults: pressure opens the filter a little
        } },

        // ---------------------------------------------------------------- BASS
        // Basses keep the stereo image narrow (LINK or small spread) so they stay solid in mono.
        { "Bass", "Ladder Floor", {
            { velAmp, 0.35f }, { velFilterEnv, 0.5f }, { velAttack, 0 },   // velocity: steady level; harder = brighter
            { atFilter, 0.7f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },   // press: brighter and grittier
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 2 }, { osc2Detune, 0.05f },
            { osc3Range, 0 }, { osc3Wave, 0 }, { mixOsc1, 1 }, { mixOsc2, 0.7f }, { mixOsc3, 0.5f }, { drive, 0.45f },
            { cutoff, 260 }, { emphasis, 0.25f }, { contour, 0.55f }, { keyTrack, 0.5f },
            { fAttack, 0.002f }, { fDecay, 0.32f }, { fSustain, 0.1f }, { fRelease, 0.15f },
            { aAttack, 0.002f }, { aDecay, 0.5f }, { aSustain, 0.85f }, { aRelease, 0.12f },
            { stLink, 1 }, { voiceMode, 3 }, { volume, -5.8f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.8 dB to keep the loudness)
        } },

        { "Bass", "Rubber Pluck", {
            { velAmp, 0.5f }, { velFilterEnv, 0.6f }, { velAttack, 0 },   // velocity: plucky: dynamics in level and snap
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.15f }, { atSpread, 0 },   // press after the pluck to re-open the filter
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Detune, 0.1f },
            { mixOsc2, 0.9f }, { drive, 0.35f }, { glide, 0.04f },
            { cutoff, 180 }, { emphasis, 0.55f }, { contour, 0.7f }, { keyTrack, 0.6f },
            { fAttack, 0.001f }, { fDecay, 0.18f }, { fSustain, 0.0f }, { fRelease, 0.12f },
            { aAttack, 0.001f }, { aDecay, 0.45f }, { aSustain, 0.0f }, { aRelease, 0.15f },
            { stDetune, 4 }, { stFilter, 0 }, { stDrift, 0.1f }, { stWidth, 0.6f }, { voiceMode, 3 }, { volume, -1.1f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.1 dB to keep the loudness)
        } },

        { "Bass", "Acid Glide", {
            { velAmp, 0.3f }, { velFilterEnv, 0.6f }, { velAttack, 0 },   // velocity: hard notes act like accents: more squelch
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.4f }, { atSpread, 0 },   // press: more squelch and bite
            { osc1Range, 1 }, { osc1Wave, 1 }, { mixOsc2, 0 }, { drive, 0.6f }, { glide, 0.12f },
            { cutoff, 300 }, { emphasis, 0.78f }, { contour, 0.65f }, { keyTrack, 0.5f },
            { fAttack, 0.001f }, { fDecay, 0.22f }, { fSustain, 0.05f }, { fRelease, 0.1f },
            { aAttack, 0.001f }, { aDecay, 0.3f }, { aSustain, 0.8f }, { aRelease, 0.08f },
            { stLink, 1 }, { voiceMode, 3 }, { volume, -5.2f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.2 dB to keep the loudness)
        } },

        { "Bass", "Sub Thump", {
            { velAmp, 0.4f }, { velFilterEnv, 0.2f }, { velAttack, 0 },   // velocity: mostly level
            { atFilter, 0.4f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.5f }, { atSpread, 0 },   // press: grit on top of the sub
            { osc1Range, 0 }, { osc1Wave, 0 }, { osc2Range, 1 }, { osc2Wave, 2 }, { osc2Detune, 0 },
            { mixOsc2, 0.35f }, { drive, 0.2f },
            { cutoff, 400 }, { emphasis, 0.1f }, { contour, 0.3f }, { keyTrack, 0.3f },
            { fDecay, 0.15f }, { fSustain, 0.2f }, { aAttack, 0.002f }, { aDecay, 0.6f }, { aSustain, 0.7f }, { aRelease, 0.1f },
            { stLink, 1 }, { voiceMode, 3 }, { volume, -2.5f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.6 dB to keep the loudness)
        } },

        // ---------------------------------------------------------------- PADS
        // Pads use the stereo section heavily: big chain spread, opposite LFO phases,
        // offset envelopes, drift, chorus and ping-pong delay.
        { "Pad", "Twin Horizons", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: even pad; hard hits swell in sooner
            { atFilter, 0.4f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.6f },   // press: the two horizons drift further apart
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.07f },
            { osc3Range, 3 }, { osc3Wave, 0 }, { mixOsc3, 0.4f }, { drive, 0.15f },
            { cutoff, 700 }, { emphasis, 0.2f }, { contour, 0.35f }, { keyTrack, 0.3f },
            { fAttack, 1.2f }, { fDecay, 2.5f }, { fSustain, 0.5f }, { fRelease, 2.5f },
            { aAttack, 1.0f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 3.0f },
            { lfoShape, 0 }, { lfoRate, 0.25f }, { lfoFilter, 0.15f },
            { stDetune, 22 }, { stFilter, 7 }, { stLfoPhase, 180 }, { stEnv, 0.25f }, { stDrift, 0.6f },
            { stWidth, 1.0f }, { chorus, 2 }, { dlyTime, 480 }, { dlyFeedback, 0.45f }, { dlyMix, 0.25f },
            { volume, -8 },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Pad", "Glass Cathedral", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: even pad; hard hits swell in sooner
            { atFilter, 0.3f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0.4f },   // press: swell and widen
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 3 }, { osc2Wave, 2 }, { osc2Detune, 0.04f },
            { osc3Range, 4 }, { osc3Wave, 0 }, { mixOsc2, 0.5f }, { mixOsc3, 0.3f }, { drive, 0.1f },
            { cutoff, 2200 }, { emphasis, 0.35f }, { contour, 0.2f }, { keyTrack, 0.4f },
            { fAttack, 1.5f }, { fDecay, 3.0f }, { fSustain, 0.6f }, { fRelease, 4.0f },
            { aAttack, 2.0f }, { aDecay, 2.0f }, { aSustain, 1.0f }, { aRelease, 4.0f },
            { lfoShape, 1 }, { lfoRate, 0.15f }, { lfoAmp, 0.25f },
            { stDetune, 15 }, { stFilter, 12 }, { stLfoPhase, 180 }, { stEnv, 0.4f }, { stDrift, 0.4f },
            { stWidth, 1.0f }, { chorus, 1 }, { dlyTime, 620 }, { dlyFeedback, 0.55f }, { dlyMix, 0.3f },
            { volume, -6.5f },
            { stLfoRate, 0.15f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc2Morph, 0.25f }, { "mod_lfo1_morph", 0.35f },   // 1.4.11: morph: the 4' square leans toward a triangle and back with the slow tremolo, each side in its own time; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        { "Pad", "Slow Bloom", {
            { velAmp, 0.25f }, { velFilterEnv, 0.4f }, { velAttack, 0.4f },   // velocity: hard hits bloom faster and brighter
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0.2f }, { atDrive, 0 }, { atSpread, 0 },   // press: bloom brighter
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Detune, -0.06f },
            { drive, 0.2f },
            { cutoff, 300 }, { emphasis, 0.3f }, { contour, 0.6f }, { keyTrack, 0.3f },
            { fAttack, 3.0f }, { fDecay, 4.0f }, { fSustain, 0.6f }, { fRelease, 3.0f },
            { aAttack, 1.5f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 3.5f },
            { stDetune, 18 }, { stFilter, 4 }, { stEnv, 0.8f }, { stDrift, 0.5f },
            { stWidth, 1.0f }, { chorus, 1 }, { volume, -8.2f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { "mod_fenv_morph", 0.4f },   // 1.4.11: morph: the saws grow hollower as the filter blooms; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Strings", "Drifting Strings", {   // in "Pad" until 0.14.0
            { velAmp, 0.35f }, { velFilterEnv, 0.3f }, { velAttack, 0.4f },   // velocity: bow harder: faster, brighter attack
            { atFilter, 0.2f }, { atVibrato, 0.2f }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0.2f },   // press: bow harder - louder, more vibrato
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Detune, 0.1f },
            { mixOsc2, 0.7f }, { drive, 0.1f },
            { cutoff, 1800 }, { emphasis, 0.1f }, { contour, 0.15f }, { keyTrack, 0.6f },
            { fAttack, 0.5f }, { fDecay, 1.0f }, { fSustain, 0.8f }, { fRelease, 2.0f },
            { aAttack, 0.6f }, { aDecay, 1.0f }, { aSustain, 0.95f }, { aRelease, 2.2f },
            { lfoShape, 1 }, { lfoRate, 5.5f }, { lfoPitch, 0.08f },
            { stDetune, 30 }, { stFilter, 3 }, { stLfoPhase, 120 }, { stEnv, 0.1f }, { stDrift, 1.0f },
            { stWidth, 1.0f }, { chorus, 2 }, { volume, -8 },
            { "mod_ribbon_loud", 0.5f }, { "mod_ribbon_vib2", 0.3f },   // 0.33.0: ribbon (CC 9)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.35f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Pad", "Dark Orbit", {
            { velAmp, 0.2f }, { velFilterEnv, 0.2f }, { velAttack, 0.3f },   // velocity: stays even and dark
            { atFilter, 0.7f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.5f },   // press: open up and widen the orbit
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 0.03f },
            { mixOsc2, 0.6f }, { mixNoise, 0.1f }, { drive, 0.3f },
            { cutoff, 450 }, { emphasis, 0.5f }, { contour, 0.25f }, { keyTrack, 0.3f },
            { fAttack, 2.0f }, { fDecay, 3.0f }, { fSustain, 0.5f }, { fRelease, 3.0f },
            { aAttack, 1.8f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 4.0f },
            { lfoShape, 4 }, { lfoRate, 0.8f }, { lfoFilter, 0.35f },
            { stDetune, 14 }, { stFilter, 6 }, { stLfoPhase, 90 }, { stEnv, 0.3f }, { stDrift, 0.7f },
            { stWidth, 1.0f }, { dlyTime, 750 }, { dlyFeedback, 0.6f }, { dlyMix, 0.35f }, { volume, -7 },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // ---------------------------------------------------------------- LEADS
        { "Lead", "Classic Ladder", {
            { velAmp, 0.4f }, { velFilterEnv, 0.4f }, { velAttack, 0 },   // velocity: expressive brightness, steady level
            { atFilter, 0.5f }, { atVibrato, 0.45f }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0 },   // press: classic pressure vibrato, a bit brighter
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.12f },
            { osc3Range, 3 }, { osc3Wave, 2 }, { mixOsc3, 0.4f }, { drive, 0.5f }, { glide, 0.06f },
            { cutoff, 1400 }, { emphasis, 0.4f }, { contour, 0.5f }, { keyTrack, 0.7f },
            { fAttack, 0.005f }, { fDecay, 0.5f }, { fSustain, 0.4f }, { fRelease, 0.3f },
            { aAttack, 0.005f }, { aDecay, 0.4f }, { aSustain, 0.9f }, { aRelease, 0.25f },
            { stDetune, 4 }, { stFilter, 0 }, { stWidth, 0.75f },
            { dlyTime, 375 }, { dlyFeedback, 0.3f }, { dlyMix, 0.15f }, { volume, -7.4f },
            { "mod_ribbon_vib2", 0.5f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.4 dB to keep the loudness)
        } },

        { "Lead", "Square Hero", {
            { velAmp, 0.35f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: steady lead
            { atFilter, 0.3f }, { atVibrato, 0.5f }, { atAmp, 0.15f }, { atDrive, 0 }, { atSpread, 0 },   // press: vibrato and a little push
            { osc1Range, 2 }, { osc1Wave, 2 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 0.05f },
            { mixOsc2, 0.6f }, { drive, 0.5f }, { glide, 0.03f },
            { cutoff, 2500 }, { emphasis, 0.25f }, { contour, 0.3f }, { keyTrack, 0.7f },
            { fDecay, 0.4f }, { fSustain, 0.6f }, { aAttack, 0.01f }, { aSustain, 0.9f }, { aRelease, 0.3f },
            { lfoShape, 1 }, { lfoRate, 5.5f }, { lfoPitch, 0.15f },
            { stDetune, 4 }, { stWidth, 0.75f },
            { dlyTime, 300 }, { dlyFeedback, 0.35f }, { dlyMix, 0.2f }, { volume, -9.6f },
            { "mod_ribbon_vib2", 0.5f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.6 dB to keep the loudness)
        } },

        { "Lead", "Fifth Scream", {
            { velAmp, 0.3f }, { velFilterEnv, 0.5f }, { velAttack, 0 },   // velocity: harder = screamier
            { atFilter, 0.6f }, { atVibrato, 0.25f }, { atAmp, 0 }, { atDrive, 0.5f }, { atSpread, 0 },   // press: screams harder
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 3 }, { osc2Wave, 1 }, { osc2Detune, -5.0f },  // 4' - 5 st = a fifth above
            { mixOsc2, 0.7f }, { drive, 0.9f }, { glide, 0.05f },
            { cutoff, 1800 }, { emphasis, 0.6f }, { contour, 0.45f }, { keyTrack, 0.8f },
            { fDecay, 0.6f }, { fSustain, 0.5f }, { aAttack, 0.005f }, { aSustain, 0.9f }, { aRelease, 0.2f },
            { stDetune, 5 }, { stFilter, 0 }, { stWidth, 0.8f },
            { dlyTime, 250 }, { dlyFeedback, 0.3f }, { dlyMix, 0.18f }, { volume, -10.3f },
            { "mod_ribbon_vib2", 0.5f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.3 dB to keep the loudness)
        } },

        // ---------------------------------------------------------------- KEYS / PLUCKS
        { "Pluck", "Ping Pong Pluck", {
            { velAmp, 0.7f }, { velFilterEnv, 0.7f }, { velAttack, 0 },   // velocity: very dynamic, like a real pluck
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.3f },   // press held notes: brighter and wider
            { osc1Range, 2 }, { osc1Wave, 2 }, { osc2Range, 3 }, { osc2Wave, 0 }, { mixOsc2, 0.6f },
            { cutoff, 500 }, { emphasis, 0.4f }, { contour, 0.7f }, { keyTrack, 0.7f },
            { fAttack, 0.001f }, { fDecay, 0.2f }, { fSustain, 0.0f }, { fRelease, 0.2f },
            { aAttack, 0.001f }, { aDecay, 0.3f }, { aSustain, 0.0f }, { aRelease, 0.3f },
            { stDetune, 4 }, { stPing, 1.0f }, { stWidth, 1.0f },
            { dlyTime, 333 }, { dlyFeedback, 0.5f }, { dlyMix, 0.35f }, { volume, -5.2f },
            { "mod_ribbon_envamt", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.2 dB to keep the loudness)
        } },

        { "Pluck", "Stereo Harp", {
            { velAmp, 0.75f }, { velFilterEnv, 0.6f }, { velAttack, 0 },   // velocity: very dynamic, like a real harp
            { atFilter, 0.4f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.5f },   // press: shimmer outward
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 3 }, { osc2Wave, 1 }, { mixOsc2, 0.3f },
            { cutoff, 600 }, { emphasis, 0.3f }, { contour, 0.6f }, { keyTrack, 0.8f },
            { fAttack, 0.001f }, { fDecay, 0.25f }, { fSustain, 0.0f }, { fRelease, 0.6f },
            { aAttack, 0.001f }, { aDecay, 1.2f }, { aSustain, 0.0f }, { aRelease, 1.0f },
            { stDetune, 10 }, { stFilter, 5 }, { stPing, 0.6f }, { stEnv, 0.2f }, { stWidth, 1.0f }, { chorus, 1 },
            { dlyTime, 450 }, { dlyFeedback, 0.4f }, { dlyMix, 0.25f }, { volume, -1.1f },
            { "mod_ribbon_envamt", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.1 dB to keep the loudness)
        } },

        { "Brass", "Wide Poly Brass", {   // in "Keys" until 0.14.0
            { velAmp, 0.5f }, { velFilterEnv, 0.6f }, { velAttack, 0.6f },   // velocity: blow harder: brassier and faster
            { atFilter, 0.9f }, { atVibrato, 0.1f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: brass swell - louder and brassier
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.09f },
            // 0.18.0: bigger with stacks (user's request)
            { osc1Stack, 2 }, { osc1Spread, 16 }, { osc1Phase, 0.5f }, { osc2Stack, 2 }, { osc2Spread, 12 }, { osc2Phase, 0.5f },
            { drive, 0.3f },
            { cutoff, 600 }, { emphasis, 0.15f }, { contour, 0.55f }, { keyTrack, 0.6f },
            { fAttack, 0.08f }, { fDecay, 0.6f }, { fSustain, 0.5f }, { fRelease, 0.3f },
            { aAttack, 0.04f }, { aDecay, 0.5f }, { aSustain, 0.85f }, { aRelease, 0.3f },
            { stDetune, 0 }, { stFilter, 6 }, { stEnv, 0.15f }, { stWidth, 1.0f }, { chorus, 1 }, { stDrift, 0.05f }, { volume, -9.8f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 },   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.5 dB to keep the loudness)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f }   // 1.1.0: stereo stacks (WIDTH 2.0 -> 1.0), volume -0.4 dB to keep the loudness
        } },

        // ---------------------------------------------------------------- SFX
        { "SFX", "Laser Rain", {
            { velAmp, 0.4f }, { velFilterEnv, 0.4f }, { velAttack, 0 },   // velocity: harder = brighter zaps
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.8f },   // press: lasers split across the field
            { osc1Range, 4 }, { osc1Wave, 0 }, { mixOsc2, 0 }, { drive, 0.3f },
            { cutoff, 3000 }, { emphasis, 0.5f }, { contour, 0.2f },
            { aAttack, 0.001f }, { aDecay, 0.8f }, { aSustain, 0.0f }, { aRelease, 1.5f },
            { lfoShape, 3 }, { lfoRate, 6.0f }, { lfoPitch, 12.0f }, { lfoFilter, 0.5f },
            { stLfoPhase, 180 }, { stDetune, 20 }, { stWidth, 1.0f },
            { dlyTime, 180 }, { dlyFeedback, 0.7f }, { dlyMix, 0.4f }, { volume, -4 },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { "mod_lfo1_morph", 0.6f }   // 1.4.11: morph: every zap also sweeps the wave from saw to triangle
        } },

        { "SFX", "Wind Tunnel", {
            { velAmp, 0.4f }, { velFilterEnv, 0 }, { velAttack, 0.5f },   // velocity: harder = the gust arrives faster
            { atFilter, 1 }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: wind howls louder
            { mixOsc1, 0 }, { mixOsc2, 0 }, { mixNoise, 1.0f }, { drive, 0.4f },
            { cutoff, 600 }, { emphasis, 0.75f }, { contour, 0.0f }, { keyTrack, 1.0f },
            { aAttack, 2.0f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 3.0f },
            { lfoShape, 1 }, { lfoRate, 0.12f }, { lfoFilter, 0.6f },
            { stLfoPhase, 180 }, { stFilter, 10 }, { stWidth, 1.0f },
            { dlyTime, 600 }, { dlyFeedback, 0.4f }, { dlyMix, 0.2f }, { volume, -4 },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f }   // 0.33.0: ribbon (CC 9)
        } },

        { "SFX", "Robot Chatter", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: mild
            { atFilter, 0 }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.5f }, { atSpread, 0.4f },   // press: angrier, more scattered
            { osc1Range, 2 }, { osc1Wave, 2 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.2f },
            { mixOsc2, 0.6f }, { drive, 0.5f },
            { cutoff, 900 }, { emphasis, 0.7f }, { contour, 0.1f }, { keyTrack, 0.5f },
            { aAttack, 0.005f }, { aSustain, 1.0f }, { aRelease, 0.3f },
            { lfoShape, 4 }, { lfoRate, 9.0f }, { lfoFilter, 0.7f },
            { stLfoPhase, 90 }, { stDetune, 5 }, { stWidth, 1.0f },
            { dlyTime, 120 }, { dlyFeedback, 0.3f }, { dlyMix, 0.2f }, { volume, -14.5f },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { osc1Stack, 1 }, { osc1Spread, 16 }, { osc1Stereo, 1 }, { osc2Stack, 1 }, { osc2Spread, 16 }, { osc2Stereo, 1 },   // 1.1.0: stereo stacks, stereo detune 10 -> 5 ct (corr -0.03 -> +0.10), volume -2.2 dB
            { osc1Morph, 0.3f }, { "mod_lfo1_morph", 0.6f }   // 1.4.11: morph: the S&H steps the wave shapes too: more like syllables; volume trimmed to keep the loudness
        } },

        { "SFX", "UFO Descent", {
            { velAmp, 0.3f }, { velFilterEnv, 0.2f }, { velAttack, 0.3f },   // velocity: mild; harder = arrives sooner
            { atFilter, -0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.7f },   // press: darker and wider, like it's passing overhead
            { osc1Range, 3 }, { osc1Wave, 0 }, { osc2Range, 3 }, { osc2Wave, 2 }, { osc2Detune, 0.3f },
            { mixOsc2, 0.4f }, { glide, 1.5f },
            { cutoff, 2000 }, { emphasis, 0.45f }, { contour, 0.1f }, { keyTrack, 0.8f },
            { aAttack, 0.3f }, { aSustain, 1.0f }, { aRelease, 2.5f },
            { lfoShape, 1 }, { lfoRate, 7.0f }, { lfoPitch, 0.7f },
            { stDetune, 50 }, { stDrift, 1.0f }, { stLfoPhase, 180 }, { stWidth, 1.0f },
            { dlyTime, 400 }, { dlyFeedback, 0.6f }, { dlyMix, 0.3f }, { volume, -10 },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f }   // 0.33.0: ribbon (CC 9)
        } },

        // ================================================================ ADDED IN 0.2.0
        // Appended at the end (not inside their category blocks) so the presets that shipped
        // in 0.1.0 keep their index: hosts remember presets by number. The plugin's menu
        // groups by category regardless of order.

        // ---------------------------------------------------------------- BASS
        // Deep, aggressive, sustained: three oscillators stacked at 32' and 16', the mixer
        // overdriving the ladder, and a filter that stays open while the key is held.
        { "Bass", "Growl Engine", {
            { velAmp, 0.3f }, { velFilterEnv, 0.4f }, { velAttack, 0 },   // velocity: steady and heavy; harder = more bite
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.6f }, { atSpread, 0 },   // press: the engine roars
            { osc1Range, 0 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Detune, 0.08f },
            { osc3Range, 1 }, { osc3Wave, 2 }, { osc3Detune, -0.1f },
            { mixOsc1, 1 }, { mixOsc2, 0.9f }, { mixOsc3, 0.7f }, { drive, 0.9f },
            { cutoff, 220 }, { emphasis, 0.55f }, { contour, 0.5f }, { keyTrack, 0.4f },
            { fAttack, 0.005f }, { fDecay, 0.6f }, { fSustain, 0.45f }, { fRelease, 0.2f },
            { aAttack, 0.003f }, { aDecay, 0.3f }, { aSustain, 1.0f }, { aRelease, 0.2f },
            { lfoShape, 1 }, { lfoRate, 5.0f }, { lfoFilter, 0.05f },     // a faint growl in the filter
            { stLink, 1 }, { voiceMode, 3 }, { volume, -9.9f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.9 dB to keep the loudness)
        } },

        { "Bass", "Distorted Reese", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.4f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter
            { velAmp, 0.3f }, { velFilterEnv, 0.4f }, { velAttack, 0 },   // velocity: steady and heavy; harder = more bite
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },   // press: tear the filter open
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Detune, 0.15f },
            { osc3Range, 0 }, { osc3Wave, 0 }, { mixOsc2, 1.0f }, { mixOsc3, 0.6f }, { drive, 0.8f },
            { cutoff, 500 }, { emphasis, 0.3f }, { contour, 0.2f }, { keyTrack, 0.3f },
            { fAttack, 0.01f }, { fDecay, 0.8f }, { fSustain, 0.7f }, { fRelease, 0.25f },
            { aAttack, 0.005f }, { aSustain, 1.0f }, { aRelease, 0.2f },
            { lfoShape, 0 }, { lfoRate, 0.3f }, { lfoFilter, 0.2f },
            { stDetune, 6 }, { stDrift, 0.2f }, { stWidth, 0.5f }, { voiceMode, 3 }, { volume, -10.1f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 1.1 dB to keep the loudness)
        } },

        // ---------------------------------------------------------------- PADS
        // Stereo soundscapes driven by *modulation* that differs between the chains, with
        // little static detune: the sides move against each other over time.
        { "Pad", "Tidal Filters", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: even pad; hard hits swell in sooner
            { atFilter, 0.4f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.5f },   // press: the tides pull further apart          // the two filters sweep in opposite directions
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 2 }, { osc2Detune, 0.05f },
            { mixOsc2, 0.7f }, { drive, 0.2f },
            { cutoff, 600 }, { emphasis, 0.45f }, { contour, 0.2f }, { keyTrack, 0.4f },
            { fAttack, 1.0f }, { fDecay, 2.0f }, { fSustain, 0.7f }, { fRelease, 3.0f },
            { aAttack, 1.2f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 3.0f },
            { lfoShape, 0 }, { lfoRate, 0.18f }, { lfoFilter, 0.5f },
            { stLfoPhase, 180 }, { stDetune, 4 }, { stDrift, 0.3f }, { stWidth, 0.9f },
            { dlyTime, 520 }, { dlyFeedback, 0.4f }, { dlyMix, 0.2f }, { volume, -8 },
            { stLfoRate, 0.12f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        { "Pad", "Breathing Field", {
            { velAmp, 0.25f }, { velFilterEnv, 0.2f }, { velAttack, 0.4f },   // velocity: even pad; hard hits breathe in sooner
            { atFilter, 0.5f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: deeper breath        // slow amp swell that alternates L / R, R blooms later
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.04f },
            { osc3Range, 3 }, { osc3Wave, 0 }, { mixOsc2, 0.6f }, { mixOsc3, 0.4f },
            { cutoff, 1100 }, { emphasis, 0.2f }, { contour, 0.3f }, { keyTrack, 0.4f },
            { fAttack, 1.5f }, { fDecay, 3.0f }, { fSustain, 0.6f }, { fRelease, 3.0f },
            { aAttack, 1.5f }, { aDecay, 2.0f }, { aSustain, 1.0f }, { aRelease, 4.0f },
            { lfoShape, 1 }, { lfoRate, 0.1f }, { lfoAmp, 0.6f }, { lfoFilter, 0.2f },
            { stLfoPhase, 180 }, { stEnv, 0.6f }, { stDetune, 3 }, { stDrift, 0.3f }, { stWidth, 1.0f },
            { chorus, 1 }, { volume, -6.3f },
            { stLfoRate, -0.2f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc1Morph, 0.35f }, { osc3Morph, 0.35f }, { "mod_lfo1_morph", 0.5f },   // 1.4.11: morph: the triangles lean toward saws as the field breathes in; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        // 0.18.1 (user's request: Width up to ~200%, mono-safe): this and six other 0.18.0 stack
        // presets got stereo detune 0, drift 0.05, no pressure L/R spread (sides differ in tone only).
        { "Pad", "Random Constellation", {
            { velAmp, 0.3f }, { velFilterEnv, 0.2f }, { velAttack, 0.3f },   // velocity: even pad
            { atFilter, 1 }, { atVibrato, 0 }, { atAmp, 0.4f }, { atDrive, 0 }, { atSpread, 0 },   // press: brighter, swell (0.18.1: was L/R spread; 0.20.1: 0.2/0.2 -> 0.5/0.4, the user found it too subtle)   // each side's filter jumps to its own random values
            { osc1Range, 3 }, { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Detune, 0.02f },
            { osc3Range, 4 }, { osc3Wave, 0 }, { mixOsc2, 0.5f }, { mixOsc3, 0.35f },
            // 0.18.0: bigger with stacks (user's request)
            { osc1Stack, 1 }, { osc1Spread, 12 }, { osc1Phase, 0.5f }, { osc2Stack, 3 }, { osc2Spread, 20 }, { osc2Phase, 0.5f },
            { cutoff, 1400 }, { emphasis, 0.55f }, { contour, 0.1f }, { keyTrack, 0.5f },
            { aAttack, 0.8f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 3.5f },
            { lfoShape, 4 }, { lfoRate, 1.6f }, { lfoFilter, 0.3f },
            { stLfoPhase, 90 }, { stDetune, 0 }, { stWidth, 1.2f },
            { dlyTime, 410 }, { dlyFeedback, 0.55f }, { dlyMix, 0.3f }, { stDrift, 0.05f }, { volume, -11.4f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 2.0 -> 1.2), volume +0.1 dB to keep the loudness
            { osc1Morph, 0.3f }, { osc1Fan, 0.6f }, { osc2Morph, 0.3f }, { osc2Fan, 0.8f }, { "mod_lfo1_morph", 0.3f },   // 1.4.11: morph: each star (stack copy) its own shape, the S&H steps the shapes
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Pad", "Vibrato Mirror", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: even pad; hard hits swell in sooner
            { atFilter, 0 }, { atVibrato, 0.2f }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0.5f },   // press: the mirror image separates         // L goes sharp while R goes flat: slow stereo rotation
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 1 }, { osc2Wave, 3 }, { osc2Detune, 0.03f },
            // 0.18.0: bigger with stacks (user's request)
            { osc1Stack, 3 }, { osc1Spread, 20 }, { osc1Phase, 0.5f }, { osc2Stack, 2 }, { osc2Spread, 14 }, { osc2Phase, 0.5f },
            { mixOsc2, 0.6f }, { drive, 0.1f },
            { cutoff, 1500 }, { emphasis, 0.15f }, { contour, 0.2f }, { keyTrack, 0.5f },
            { fAttack, 0.8f }, { fDecay, 2.0f }, { fSustain, 0.7f }, { fRelease, 2.5f },
            { aAttack, 1.0f }, { aDecay, 1.5f }, { aSustain, 0.95f }, { aRelease, 3.0f },
            { lfoShape, 1 }, { lfoRate, 0.35f }, { lfoPitch, 0.12f },
            { stLfoPhase, 180 }, { stDetune, 0 }, { stDrift, 0.2f }, { stWidth, 1.0f },
            { chorus, 1 }, { volume, -7 },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Pad", "Staggered Bloom", {
            { velAmp, 0.25f }, { velFilterEnv, 0.4f }, { velAttack, 0.3f },   // velocity: hard hits bloom faster and brighter
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0 },  // press: bloom brighter (0.18.1: no L/R spread, for Width 160%)        // the left side opens first, the right follows 4x slower
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 0.06f },
            { osc3Range, 1 }, { osc3Wave, 0 }, { mixOsc2, 0.6f }, { mixOsc3, 0.5f }, { drive, 0.25f },
            // 0.18.0: bigger with stacks (user's request)
            { osc1Stack, 3 }, { osc1Spread, 24 }, { osc1Phase, 0.5f }, { osc2Stack, 1 }, { osc2Spread, 12 }, { osc2Phase, 0.5f },
            { cutoff, 250 }, { emphasis, 0.4f }, { contour, 0.7f }, { keyTrack, 0.3f },
            { fAttack, 1.0f }, { fDecay, 2.5f }, { fSustain, 0.4f }, { fRelease, 2.5f },
            { aAttack, 0.6f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 3.0f },
            // 0.18.0: stereo detune 4 -> 0, drift 0.4 -> 0.2 to stay mono-safe with the stacks (corr -0.07 -> +0.2).
            { stEnv, 1.0f }, { stFilter, 7 }, { stDetune, 0 }, { stDrift, 0.05f }, { stWidth, 1.2f },
            { dlyTime, 700 }, { dlyFeedback, 0.45f }, { dlyMix, 0.2f }, { volume, -8.5f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 1.6 -> 1.2), volume -0.1 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // ---------------------------------------------------------------- LEADS
        // "Human": what makes a voice or wind player sound alive is imperfection -
        // a soft breathy attack, slides between notes, vibrato and slight pitch instability.
        { "Lead", "Singing Voice", {
            { velAmp, 0.5f }, { velFilterEnv, 0.3f }, { velAttack, 0.5f },   // velocity: sing harder: louder, quicker onset
            { atFilter, 0.3f }, { atVibrato, 0.5f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: sing with more intensity - vibrato and volume
            // Triangle + narrow pulse gives a nasal, vocal core. A resonant filter that barely
            // tracks the keyboard stays near ~1 kHz like a vowel formant ("ah").
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 0.03f },
            { mixOsc1, 1.0f }, { mixOsc2, 0.55f }, { mixNoise, 0.12f }, { drive, 0.3f },   // noise = breath
            { cutoff, 950 }, { emphasis, 0.6f }, { contour, 0.25f }, { keyTrack, 0.2f },
            { fAttack, 0.08f }, { fDecay, 0.5f }, { fSustain, 0.6f }, { fRelease, 0.3f },
            { aAttack, 0.06f }, { aDecay, 0.4f }, { aSustain, 0.9f }, { aRelease, 0.25f },
            { glide, 0.09f },                                                                // portamento, like a singer sliding
            { lfoShape, 1 }, { lfoRate, 5.2f }, { lfoPitch, 0.12f }, { lfoAmp, 0.1f },        // natural vibrato
            { stDrift, 0.5f }, { stDetune, 3 }, { stLfoPhase, 20 }, { stWidth, 0.8f },
            { dlyTime, 320 }, { dlyFeedback, 0.25f }, { dlyMix, 0.12f }, { volume, -3.1f },
            { "mod_ribbon_vib2", 0.5f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.1 dB to keep the loudness)
        } },

        { "Lead", "Breathy Flute", {
            { velAmp, 0.5f }, { velFilterEnv, 0.3f }, { velAttack, 0.6f },   // velocity: blow harder: louder, quicker onset
            { atFilter, 0.4f }, { atVibrato, 0.4f }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: blow harder
            { osc1Range, 3 }, { osc1Wave, 0 }, { mixOsc2, 0 }, { mixNoise, 0.25f },
            { cutoff, 2400 }, { emphasis, 0.2f }, { contour, 0.15f }, { keyTrack, 0.8f },
            { fAttack, 0.05f }, { fDecay, 0.3f }, { fSustain, 0.8f }, { fRelease, 0.2f },
            { aAttack, 0.05f }, { aDecay, 0.3f }, { aSustain, 0.85f }, { aRelease, 0.2f },
            { glide, 0.05f },
            { lfoShape, 1 }, { lfoRate, 4.8f }, { lfoPitch, 0.08f }, { lfoAmp, 0.15f },
            { stDrift, 0.4f }, { stDetune, 2 }, { stWidth, 0.8f },
            { dlyTime, 380 }, { dlyFeedback, 0.3f }, { dlyMix, 0.15f }, { volume, -2.2f },
            { "mod_ribbon_vib2", 0.5f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.2 dB to keep the loudness)
        } },

        // ================================================================ ADDED IN 0.5.0
        // Drums and percussion. They use two features added in 0.5.0: "Contour > Pitch"
        // (the filter contour sweeps the oscillator pitch down: the analog kick/tom trick) and
        // the post-ladder Hi-Pass (to thin snares and hats). Keyboard tracking is mostly off so
        // each drum sounds alike on any key; the suggested key follows the General MIDI drum map.
        // Drums are mono (LINK) except the hats, whose independent per-side noise gives width.

        // ---------------------------------------------------------------- DRUM
        { "Drums", "Deep 808 Kick", {           // suggested key: C1 (36). Long, boomy, round
            { velAmp, 0.8f }, { velFilterEnv, 0.4f }, { velAttack, 0 },   // velocity: very dynamic
            { atFilter, 0 }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.6f }, { atSpread, 0 },   // press: saturate the boom
            { osc1Range, 2 }, { osc1Wave, 0 }, { mixOsc2, 0 }, { mixOsc3, 0 }, { drive, 0.25f },
            { cutoff, 600 }, { emphasis, 0 }, { contour, 0 }, { keyTrack, 0 },
            { pitchEnv, 30 }, { fAttack, 0.001f }, { fDecay, 0.09f }, { fSustain, 0 }, { fRelease, 0.09f },
            { aAttack, 0.001f }, { aDecay, 0.9f }, { aSustain, 0 }, { aRelease, 0.6f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 5.5f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 1.1.0: 24 dB Vintage ladder (rounder top), volume -0.5 dB to keep the loudness
        } },

        { "Drums", "Punch Kick", {              // suggested key: C1 (36). Short, clicky, driven
            { velAmp, 0.8f }, { velFilterEnv, 0.5f }, { velAttack, 0 },   // velocity: harder = louder + more click
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.5f }, { atSpread, 0 },   // press: harder, brighter
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Detune, 0 },
            { mixOsc2, 0.3f }, { mixOsc3, 0 }, { mixNoise, 0.25f }, { drive, 0.7f },
            { cutoff, 160 }, { emphasis, 0.2f }, { contour, 0.45f }, { keyTrack, 0 },
            { pitchEnv, 36 }, { fAttack, 0.001f }, { fDecay, 0.045f }, { fSustain, 0 }, { fRelease, 0.05f },
            { aAttack, 0.001f }, { aDecay, 0.28f }, { aSustain, 0 }, { aRelease, 0.2f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 3.6f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }, { "mod_vel_drive", 0.4f }   // 1.1.0: Vintage ladder + Velocity > Drive (harder = more saturated punch), volume -1.4 dB
        } },

        { "Drums", "Analog Snare", {            // suggested key: E1 (40). Tone body + noise rattle
            { velAmp, 0.75f }, { velFilterEnv, 0.5f }, { velAttack, 0 },  // velocity: ghost notes to rim shots
            { atFilter, 0.7f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },  // press: brighter, crunchier
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 3 }, { osc2Wave, 0 }, { osc2Detune, -0.3f },
            { mixOsc1, 0.6f }, { mixOsc2, 0.35f }, { mixOsc3, 0 }, { mixNoise, 1.0f }, { drive, 0.35f },
            { cutoff, 2600 }, { emphasis, 0.15f }, { contour, 0.35f }, { keyTrack, 0 }, { hpCutoff, 160 },
            { pitchEnv, 7 }, { fAttack, 0.001f }, { fDecay, 0.06f }, { fSustain, 0 }, { fRelease, 0.06f },
            { aAttack, 0.001f }, { aDecay, 0.2f }, { aSustain, 0 }, { aRelease, 0.15f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 5 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { revTime, 0.9f }, { revMix, 0.12f }   // 1.1.0: a short room
        } },

        { "Drums", "Tight Crack Snare", {       // suggested key: D1 (38). Bright, short, ringing crack
            { velAmp, 0.75f }, { velFilterEnv, 0.5f }, { velAttack, 0 },  // velocity: ghost notes to rim shots
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.4f }, { atSpread, 0 },   // press: more crack
            { osc1Range, 3 }, { osc1Wave, 2 }, { mixOsc1, 0.3f }, { mixOsc2, 0 }, { mixOsc3, 0 },
            { mixNoise, 1.0f }, { drive, 0.5f },
            { cutoff, 1900 }, { emphasis, 0.55f }, { contour, 0.4f }, { keyTrack, 0 }, { hpCutoff, 450 },
            { pitchEnv, 12 }, { fAttack, 0.001f }, { fDecay, 0.035f }, { fSustain, 0 }, { fRelease, 0.04f },
            { aAttack, 0.001f }, { aDecay, 0.12f }, { aSustain, 0 }, { aRelease, 0.1f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 5 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { revTime, 0.8f }, { revMix, 0.1f }   // 1.1.0: a short room
        } },

        { "Drums", "Closed Hat", {              // suggested key: F#1 (42). Short metallic tick
            { velAmp, 0.7f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: accents and soft ticks
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0 }, { atSpread, 0 },   // press: brighter
            // Noise for the hiss, plus three detuned narrow pulses two octaves up for a metallic edge.
            { osc1Range, 4 }, { osc1Wave, 3 }, { osc1Pw, 10 }, { osc2Range, 4 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 5.3f },
            { osc3Range, 4 }, { osc3Wave, 3 }, { osc3Pw, 10 }, { osc3Detune, -3.7f },
            { mixOsc1, 0.25f }, { mixOsc2, 0.25f }, { mixOsc3, 0.25f }, { mixNoise, 1.0f }, { drive, 0.7f },
            { cutoff, 14000 }, { emphasis, 0.1f }, { contour, 0 }, { keyTrack, 0 }, { hpCutoff, 5000 },
            { aAttack, 0.001f }, { aDecay, 0.05f }, { aSustain, 0 }, { aRelease, 0.04f },
            { stFreePhase, 1 }, { stDetune, 0 }, { stFilter, 0 }, { stDrift, 0 }, { stWidth, 0.7f }, { volume, 6 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stack, 1 }, { osc1Spread, 60 }, { osc1Stereo, 1 }, { osc2Stack, 1 }, { osc2Spread, 45 }, { osc2Stereo, 1 },
            { osc3Stack, 1 }, { osc3Spread, 70 }, { osc3Stereo, 1 }   // 1.1.0: each metal pulse a stereo pair, 45-70 ct apart: denser metal, wider (corr +0.5 -> +0.4)
        } },

        { "Drums", "Open Hat", {                // suggested key: A#1 (46). Long sizzle
            { velAmp, 0.7f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: accents and soft washes
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },  // press: brighter, louder sizzle
            { osc1Range, 4 }, { osc1Wave, 3 }, { osc1Pw, 10 }, { osc2Range, 4 }, { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Detune, 5.3f },
            { osc3Range, 4 }, { osc3Wave, 3 }, { osc3Pw, 10 }, { osc3Detune, -3.7f },
            { mixOsc1, 0.25f }, { mixOsc2, 0.25f }, { mixOsc3, 0.25f }, { mixNoise, 1.0f }, { drive, 0.7f },
            { cutoff, 13000 }, { emphasis, 0.1f }, { contour, 0 }, { keyTrack, 0 }, { hpCutoff, 4500 },
            { aAttack, 0.001f }, { aDecay, 0.5f }, { aSustain, 0 }, { aRelease, 0.45f },
            { stFreePhase, 1 }, { stDetune, 0 }, { stFilter, 0 }, { stDrift, 0 }, { stWidth, 0.7f }, { volume, 6 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stack, 1 }, { osc1Spread, 60 }, { osc1Stereo, 1 }, { osc2Stack, 1 }, { osc2Spread, 45 }, { osc2Stereo, 1 },
            { osc3Stack, 1 }, { osc3Spread, 70 }, { osc3Stereo, 1 }   // 1.1.0: each metal pulse a stereo pair, 45-70 ct apart: denser metal, wider (corr +0.5 -> +0.4)
        } },

        // ---------------------------------------------------------------- PERC
        { "Drums", "Tom Drop", {                // pitched: play it on different keys for a tom set (around C2-C3)
            { velAmp, 0.75f }, { velFilterEnv, 0.4f }, { velAttack, 0 },  // velocity: dynamic
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },   // press: rounder to brighter
            { osc1Range, 2 }, { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Detune, 0 },
            { mixOsc2, 0.15f }, { mixOsc3, 0 }, { mixNoise, 0.08f }, { drive, 0.3f },
            { cutoff, 900 }, { emphasis, 0.15f }, { contour, 0.2f }, { keyTrack, 1.0f },
            { pitchEnv, 9 }, { fAttack, 0.001f }, { fDecay, 0.22f }, { fSustain, 0 }, { fRelease, 0.2f },
            { aAttack, 0.001f }, { aDecay, 0.55f }, { aSustain, 0 }, { aRelease, 0.4f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 4 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }, { revTime, 1.2f }, { revMix, 0.1f }, { atPitch, 0.5f }   // 1.1.0: Vintage ladder, a short room, press to bend the tom up to +1 st
        } },

        { "Drums", "Cowbell", {                 // suggested key: G#2 (56). Two squares a "wrong" interval apart
            { velAmp, 0.7f }, { velFilterEnv, 0.3f }, { velAttack, 0 },   // velocity: dynamic
            { atFilter, 0.5f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },  // press: clangier
            { osc1Range, 3 }, { osc1Wave, 2 }, { osc2Range, 3 }, { osc2Wave, 2 }, { osc2Detune, 6.8f },
            { mixOsc2, 0.9f }, { mixOsc3, 0 }, { drive, 0.3f },
            { cutoff, 2400 }, { emphasis, 0.45f }, { contour, 0.15f }, { keyTrack, 0.8f }, { hpCutoff, 350 },
            { fAttack, 0.001f }, { fDecay, 0.08f }, { fSustain, 0 }, { fRelease, 0.08f },
            { aAttack, 0.001f }, { aDecay, 0.3f }, { aSustain, 0 }, { aRelease, 0.25f },
            { stFreePhase, 0 }, { stLink, 1 }, { volume, 0 },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.4f },   // 0.33.0: ribbon (CC 9)
            { revTime, 0.7f }, { revMix, 0.08f }   // 1.1.0: a short room
        } },

        // ================================================================ ADDED IN 0.8.0
        // ---------------------------------------------------------------- BRASS
        // Early-80s film-score poly brass of the time (retuned in 0.11.0 with the
        // bright-filter features). What makes it:
        //   - the 12 dB filter (Filter Slope = 12 dB): brighter and more nasal than the ladder,
        //     swelling open (slow filter attack) and settling, with moderate emphasis
        //   - a saw plus a pulse whose width the slow LFO sweeps (PWM): the CS shimmer.
        //     The R side reads the LFO 90 degrees later, so the shimmer moves across the stereo field
        //   - a quiet 16' saw for body, and a hi-pass to keep chords clean
        //   - pressure is the expression: brighter, louder, slow vibrato and a slight upward
        //     bend as you lean in (AT > Pitch), as poly after-touch does
        //   - BEND RANGE 12: the wheel (or a ribbon) slides a full octave, for the big fall-offs
        //   - L and R chains slightly detuned with offset envelopes, a long dark delay for space
        //     (add a big hall reverb in the host for the full effect)
        { "Brass", "Android", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f }, { "mod_wheel_drive", 0.3f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter and drives it
            { velAmp, 0.5f }, { velFilterEnv, 0.5f }, { velAttack, 0.5f },   // velocity: harder = brighter, speaks sooner
            { atFilter, 1 }, { atVibrato, 0.45f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: brass swell + vibrato
            { atPitch, 0.15f },                                                // ... and a slight bend up (+0.3 st at full pressure)
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Detune, 0.08f },
            { osc3Range, 1 }, { osc3Wave, 1 }, { osc3Detune, -0.05f }, { mixOsc2, 0.75f }, { mixOsc3, 0.2f },
            // 0.18.0: a little bigger with 2-stacks (user's request); Super Android stays the big one.
            { osc1Stack, 1 }, { osc1Spread, 10 }, { osc1Phase, 0.5f }, { osc2Stack, 1 }, { osc2Spread, 8 }, { osc2Phase, 0.5f },
            { drive, 0.15f },
            { fSlope, 1 }, { cutoff, 520 }, { emphasis, 0.35f }, { contour, 0.5f }, { keyTrack, 0.6f }, { hpCutoff, 110 },
            { fAttack, 0.4f }, { fDecay, 1.8f }, { fSustain, 0.45f }, { fRelease, 2.0f },
            { aAttack, 0.12f }, { aDecay, 1.5f }, { aSustain, 0.9f }, { aRelease, 2.5f },
            { lfoShape, 0 }, { lfoRate, 0.6f }, { lfoPw, 0.45f },              // slow PWM on the pulse
            { glide, 0.03f }, { bendRange, 12 },
            { stDetune, 0 }, { stFilter, 6 }, { stLfoPhase, 90 }, { stEnv, 0.2f }, { stDrift, 0.05f }, { stWidth, 2.0f },
            { chorus, 1 }, { dlyTime, 600 }, { dlyFeedback, 0.6f }, { dlyMix, 0.3f },
            { volume, -11.9f },
            { "mod_ribbon_pitch", 1.0f }   // 0.33.0: ribbon (CC 9)
        } },

        // ================================================================ ADDED IN 0.13.0
        // Presets built on the oscillator stacks (STACK / SPREAD / PHASE, 0.12.0). A stack is
        // summed at the oscillator, so it still goes through one ladder filter per side.

        // ---------------------------------------------------------------- LEAD
        { "Lead", "Supersaw Hero", {
            { velAmp, 0.35f }, { velFilterEnv, 0.45f }, { velAttack, 0 },     // velocity: lead row
            { atFilter, 0.6f }, { atVibrato, 0.5f }, { atAmp, 0 }, { atDrive, 0.25f }, { atSpread, 0 },   // press: vibrato + grit
            // A big unison saw lead: osc 1 a wide 4-stack, osc 2 a tighter 3-stack an octave up,
            // osc 3 a plain square below for a focused centre.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 28 }, { osc1Phase, 0.5f },
            { osc2Range, 3 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 16 }, { osc2Detune, 0.02f },
            { osc3Range, 1 }, { osc3Wave, 2 }, { mixOsc2, 0.45f }, { mixOsc3, 0.35f }, { drive, 0.35f },
            { cutoff, 1500 }, { emphasis, 0.3f }, { contour, 0.4f }, { keyTrack, 0.6f },
            { fAttack, 0.005f }, { fDecay, 0.6f }, { fSustain, 0.5f }, { fRelease, 0.4f },
            { aAttack, 0.005f }, { aDecay, 0.4f }, { aSustain, 0.9f }, { aRelease, 0.35f },
            { glide, 0.04f }, { lfoShape, 1 }, { lfoRate, 5.5f },
            { stDetune, 3 }, { stDrift, 0.2f }, { stWidth, 0.75f },
            { dlyTime, 380 }, { dlyFeedback, 0.3f }, { dlyMix, 0.18f }, { volume, -4 },
            { "mod_ribbon_vib2", 0.5f }   // 0.33.0: ribbon (CC 9)
        } },

        { "Lead", "Hollow Phase", {
            { wheelVib, 0 }, { "mod_wheel_morph", 0.6f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it morphs the saws toward squares
            { velAmp, 0.35f }, { velFilterEnv, 0.4f }, { velAttack, 0 },     // velocity: lead row
            { atFilter, 0.5f }, { atVibrato, 0.55f }, { atAmp, 0.15f }, { atDrive, 0 }, { atSpread, 0 },   // press: vibrato
            // PHASE as a tone control: two in-tune saws 40% of a cycle apart cancel some
            // harmonics, a hollow, reedy tone between a saw and its octave. A slow LFO on the
            // filter keeps it moving.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 1 }, { osc1Spread, 0 }, { osc1Phase, 0.8f },
            { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Stack, 1 }, { osc2Spread, 4 }, { osc2Phase, 0.5f }, { osc2Detune, 0.04f },
            { mixOsc2, 0.5f }, { drive, 0.25f },
            { cutoff, 2200 }, { emphasis, 0.4f }, { contour, 0.25f }, { keyTrack, 0.7f },
            { fAttack, 0.02f }, { fDecay, 0.5f }, { fSustain, 0.6f }, { fRelease, 0.3f },
            { aAttack, 0.01f }, { aDecay, 0.3f }, { aSustain, 0.9f }, { aRelease, 0.3f },
            { glide, 0.06f }, { lfoShape, 1 }, { lfoRate, 0.4f }, { lfoFilter, 0.12f },
            { stDetune, 2 }, { stDrift, 0.25f }, { stLfoPhase, 30 }, { stWidth, 0.7f },
            { dlyTime, 320 }, { dlyFeedback, 0.35f }, { dlyMix, 0.15f }, { volume, -1 },
            { "mod_ribbon_vib2", 0.5f }   // 0.33.0: ribbon (CC 9)
        } },

        // ---------------------------------------------------------------- PAD
        { "Pad", "Cloud Nine", {   // 0.29.1: drift 0.05 -> 0.03, volume +0.8 dB: a long held chord partly cancelled in mono
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.35f },  // velocity: pad row
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },     // press: swell (no L/R spread at Width 120%)
            // Two wide saw stacks a few cents apart, a soft triangle on top: a huge, soft cloud.
            // 0.18.0 (bigger, user's request): spreads 34/22 -> 40/28, the triangle a 3-stack too.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 40 }, { osc1Phase, 1 },
            { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Stack, 3 }, { osc2Spread, 28 }, { osc2Phase, 0.5f }, { osc2Detune, 0.03f },
            { osc3Range, 3 }, { osc3Wave, 0 }, { osc3Stack, 2 }, { osc3Spread, 18 }, { osc3Phase, 0.5f },
            { mixOsc2, 0.8f }, { mixOsc3, 0.3f }, { drive, 0.15f },
            { cutoff, 1100 }, { emphasis, 0.15f }, { contour, 0.25f }, { keyTrack, 0.4f },
            { fAttack, 1.4f }, { fDecay, 2.5f }, { fSustain, 0.6f }, { fRelease, 2.5f },
            { aAttack, 1.2f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 3.0f },
            { lfoShape, 0 }, { lfoRate, 0.2f }, { lfoFilter, 0.1f },
            // 0.14.0: Width 120% (user's request). To stay mono-safe at that width the sides now
            // differ in tone, not pitch: no stereo detune, little drift, a bigger filter offset and
            // the filter LFO 120 degrees apart. The stacks still shimmer inside each side.
            { stDetune, 0 }, { stFilter, 6 }, { stLfoPhase, 120 }, { stEnv, 0.25f }, { stDrift, 0.03f }, { stWidth, 1.4f },
            { chorus, 0 }, { dlyTime, 450 }, { dlyFeedback, 0.4f }, { dlyMix, 0.22f }, { volume, -9.3f },
            { stLfoRate, -0.1f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f }, { osc3Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 2.0 -> 1.4), volume -1.2 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s   // the stacks are the chorus

        { "Strings", "Shimmer Strings", {   // in "Pad" until 0.14.0
            { velAmp, 0.25f }, { velFilterEnv, 0.25f }, { velAttack, 0.35f }, // velocity: pad row
            { atFilter, 0.6f }, { atVibrato, 0.2f }, { atAmp, 0.2f }, { atDrive, 0 }, { atSpread, 0 },     // press: bloom + slight vibrato (no L/R spread at Width 120%)
            // An ensemble: saw stacks at 8' and 4', thinned by the hi-pass, bright and airy.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 24 }, { osc1Phase, 1 },
            { osc2Range, 3 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 18 }, { osc2Phase, 1 },
            { mixOsc2, 0.55f }, { drive, 0.1f }, { hpCutoff, 220 },
            { cutoff, 2600 }, { emphasis, 0.1f }, { contour, 0.1f }, { keyTrack, 0.5f },
            { fAttack, 0.6f }, { fDecay, 1.5f }, { fSustain, 0.8f }, { fRelease, 2.0f },
            { aAttack, 0.5f }, { aDecay, 1.5f }, { aSustain, 0.9f }, { aRelease, 2.2f },
            { lfoShape, 1 }, { lfoRate, 5.0f }, { lfoPitch, 0.04f },
            // 0.14.0: Width 120% (user's request); the sides differ in tone, not pitch, to stay
            // mono-safe: no stereo detune, little drift, a filter offset and a slow filter LFO.
            { stDetune, 0 }, { stFilter, 5 }, { lfoFilter, 0.08f }, { stLfoPhase, 120 }, { stEnv, 0.15f }, { stDrift, 0.1f }, { stWidth, 1.2f },
            { chorus, 2 }, { dlyTime, 420 }, { dlyFeedback, 0.35f }, { dlyMix, 0.18f }, { volume, -5.5f },
            { "mod_ribbon_loud", 0.5f }, { "mod_ribbon_vib2", 0.3f },   // 0.33.0: ribbon (CC 9)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.35f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        { "Pad", "Dark Nebula", {
            { velAmp, 0.3f }, { velFilterEnv, 0.35f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 1 }, { atVibrato, 0 }, { atAmp, 0.1f }, { atDrive, 0.2f }, { atSpread, 0 },    // press: open + grit (no L/R spread at Width 114%)
            // Low, slowly churning: wide 16' saw and square stacks under a dark, resonant filter
            // that an S&H LFO nudges, differently on each side.
            // 0.18.0 (bigger, user's request): saw spread 30 -> 36, the square a 4-stack (was 3) at 20 ct.
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 36 }, { osc1Phase, 0.7f },
            { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Stack, 3 }, { osc2Spread, 20 }, { osc2Phase, 0.5f },
            { mixOsc2, 0.6f }, { drive, 0.3f },
            { cutoff, 420 }, { emphasis, 0.45f }, { contour, 0.3f }, { keyTrack, 0.3f },
            { fAttack, 2.0f }, { fDecay, 3.0f }, { fSustain, 0.5f }, { fRelease, 3.0f },
            { aAttack, 1.5f }, { aDecay, 2.0f }, { aSustain, 0.9f }, { aRelease, 3.5f },
            { lfoShape, 4 }, { lfoRate, 0.35f }, { lfoFilter, 0.12f }, { lfoPw, 0.3f },
            // 0.14.0: Width 0.95 -> 1.14 (+20%, user's request); filter offset reduced to stay mono-safe.
            // 0.18.0: with the bigger stacks it measured corr -0.10, so the sides now differ in tone,
            // not pitch (the 0.14.0 rule): stereo detune 12 -> 0, drift 0.6 -> 0.1, filter offset 4 -> 6.
            { stDetune, 0 }, { stFilter, 6 }, { stLfoPhase, 180 }, { stEnv, 0.3f }, { stDrift, 0.05f }, { stWidth, 1.2f },
            { chorus, 1 }, { dlyTime, 520 }, { dlyFeedback, 0.5f }, { dlyMix, 0.22f }, { volume, -9.8f },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
            { osc2Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 2.0 -> 1.2), volume +0.4 dB to keep the loudness
            { osc1Morph, 0.15f }, { osc1Fan, 0.4f }, { osc2Morph, 0.35f }, { osc2Fan, 0.7f }, { "mod_lfo1_morph", 0.3f },   // 1.4.11: morph: the stacks churn in shape too, nudged by the S&H
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // ---------------------------------------------------------------- BRASS
        // The best film brass Mug can make, bigger and wider than Android: every layer is
        // a stack (two detuned layers, multiplied), the 12 dB bright filter swells
        // open, the stacked pulse shimmers with PWM, and the stereo field spreads it all wide:
        // the right side blooms later (ENV OFFSET), the LFO moves the sides apart, and pressing
        // harder widens it further (L/R). Lean in for brightness, vibrato and a slight bend up;
        // the wheel slides an octave. Add a big hall reverb in the host for the full effect.
        { "Brass", "Super Android", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f }, { "mod_wheel_drive", 0.3f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter and drives it
            { velAmp, 0.5f }, { velFilterEnv, 0.5f }, { velAttack, 0.5f },    // velocity: brass row
            { atFilter, 1 }, { atVibrato, 0.45f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: swell, vibrato (0.18.1: no L/R spread, for Width 200%)
            { atPitch, 0.15f },
            // 0.18.0 (bigger, user's request): saw spread 18 -> 22, square 3 -> 4 copies at 14 ct, 16' saw 2 -> 3 at 12 ct.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 22 }, { osc1Phase, 0.6f },
            { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Stack, 3 }, { osc2Spread, 14 }, { osc2Phase, 0.5f }, { osc2Detune, 0.08f },
            { osc3Range, 1 }, { osc3Wave, 1 }, { osc3Stack, 2 }, { osc3Spread, 12 }, { osc3Detune, -0.05f },
            { mixOsc2, 0.7f }, { mixOsc3, 0.25f }, { drive, 0.15f },
            { fSlope, 1 }, { cutoff, 520 }, { emphasis, 0.35f }, { contour, 0.5f }, { keyTrack, 0.6f }, { hpCutoff, 110 },
            { fAttack, 0.4f }, { fDecay, 1.8f }, { fSustain, 0.45f }, { fRelease, 2.2f },
            { aAttack, 0.12f }, { aDecay, 1.5f }, { aSustain, 0.9f }, { aRelease, 2.8f },
            { lfoShape, 0 }, { lfoRate, 0.6f }, { lfoPw, 0.45f },
            { glide, 0.03f }, { bendRange, 12 },
            { stDetune, 0 }, { stFilter, 6 }, { stLfoPhase, 90 }, { stEnv, 0.3f }, { stDrift, 0.05f },
            { stPing, 0.15f }, { stWidth, 2.0f },
            { chorus, 1 }, { dlyTime, 620 }, { dlyFeedback, 0.6f }, { dlyMix, 0.32f }, { volume, -10.1f },
            { "mod_ribbon_pitch", 1.0f }   // 0.33.0: ribbon (CC 9)
        } },

        { "Brass", "Section Swell", {
            { velAmp, 0.5f }, { velFilterEnv, 0.6f }, { velAttack, 0.6f },    // velocity: blow harder: brassier, faster
            { atFilter, 0.9f }, { atVibrato, 0.3f }, { atAmp, 0.3f }, { atDrive, 0.15f }, { atSpread, 0 },   // press: swell
            // A warm ladder-style brass section: three saw stacks (players never quite in tune)
            // through the 24 dB ladder, a quick brassy filter blip and a short swell.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 2 }, { osc1Spread, 14 }, { osc1Phase, 0.4f },
            { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 10 }, { osc2Phase, 0.7f }, { osc2Detune, 0.05f },
            { osc3Range, 1 }, { osc3Wave, 1 }, { mixOsc2, 0.8f }, { mixOsc3, 0.3f }, { drive, 0.35f },
            { cutoff, 650 }, { emphasis, 0.2f }, { contour, 0.55f }, { keyTrack, 0.6f },
            { fAttack, 0.08f }, { fDecay, 0.7f }, { fSustain, 0.5f }, { fRelease, 0.4f },
            { aAttack, 0.05f }, { aDecay, 0.6f }, { aSustain, 0.85f }, { aRelease, 0.45f },
            { lfoShape, 1 }, { lfoRate, 5.0f },
            { stDetune, 8 }, { stFilter, 2 }, { stEnv, 0.15f }, { stDrift, 0.4f }, { stWidth, 0.9f },
            { chorus, 1 }, { dlyTime, 300 }, { dlyFeedback, 0.2f }, { dlyMix, 0.1f }, { volume, -9 },
            { "mod_ribbon_pitch", 1.0f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.5 dB to keep the loudness)
        } },

        // 0.17.0: two early-80s film polysynth voices, matched by measurement to two reference
        // recordings of the real instrument (the user's samples; harmonics, envelope, vibrato,
        // stereo and room). Both are the instrument's classic recipe: saws plus a strong sine
        // (here a triangle on osc 3), a 12 dB filter, and a big hall (the new reverb).
        // Rain Detective: dark, resonant and vocal, a slow swell and hand-like vibrato (4.8 Hz,
        // +-14 cents, rough from drift). Mono-solid; pressure opens it up and deepens the vibrato.
        { "Brass", "Rain Detective", {
            { velAmp, 0.5f }, { velFilterEnv, 0.4f }, { velAttack, 0.3f },    // velocity: brass row
            { atFilter, 1 }, { atVibrato, 0.4f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: brighter, more vibrato
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.05f },
            { osc3Range, 2 }, { osc3Wave, 0 }, { osc3Detune, 0 },
            { mixOsc1, 0.55f }, { mixOsc2, 0.45f }, { mixOsc3, 0.9f }, { drive, 0.15f },
            { fSlope, 1 }, { cutoff, 1700 }, { emphasis, 0.5f }, { contour, 0.15f }, { keyTrack, 0.5f },
            { fAttack, 0.25f }, { fDecay, 1.0f }, { fSustain, 0.5f }, { fRelease, 0.4f },
            { aAttack, 0.57f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 0.35f },
            { lfoShape, 1 }, { lfoRate, 4.8f }, { lfoPitch, 0.14f },
            { stLink, 1 }, { stDrift, 0.3f }, { chorus, 0 },
            { dlyTime, 450 }, { dlyFeedback, 0.25f }, { dlyMix, 0.12f },
            { revTime, 3.5f }, { revMix, 0.25f }, { volume, -9.2f },
            { "mod_ribbon_pitch", 1.0f }   // 0.33.0: ribbon (CC 9)
        } },

        // LA Future: brighter and steady (no vibrato), a quick speak then a slow swell, short
        // release into a long 5 s hall with faint ping-pong echoes. Pressure swells it.
        { "Brass", "LA Future", {
            { velAmp, 0.5f }, { velFilterEnv, 0.4f }, { velAttack, 0.3f },    // velocity: brass row
            { atFilter, 0.8f }, { atVibrato, 0.3f }, { atAmp, 0.3f }, { atDrive, 0.1f }, { atSpread, 0 },   // press: swell
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Detune, 0.04f },
            { osc3Range, 2 }, { osc3Wave, 0 }, { osc3Detune, 0 },
            { mixOsc1, 0.55f }, { mixOsc2, 0.45f }, { mixOsc3, 0.7f }, { drive, 0.1f },
            { fSlope, 1 }, { cutoff, 3000 }, { emphasis, 0.1f }, { contour, 0.15f }, { keyTrack, 0.7f },
            { fAttack, 0.02f }, { fDecay, 1.2f }, { fSustain, 0.5f }, { fRelease, 0.3f },
            { aAttack, 0.38f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 0.15f },
            { stLink, 1 }, { stDrift, 0.1f }, { chorus, 0 },
            { dlyTime, 420 }, { dlyFeedback, 0.3f }, { dlyMix, 0.2f },
            { revTime, 5.0f }, { revMix, 0.4f }, { volume, -8.4f },
            { "mod_ribbon_pitch", 1.0f }   // 0.33.0: ribbon (CC 9)
        } },

        // ================================================================ ADDED IN 0.19.0
        // Big stereo strings (user's request: stacks, Width and reverb). Mono-safe the 0.14.0 way:
        // the sides differ in tone only (filter offset + a slow filter LFO with the sides apart,
        // drift 0.05, no stereo detune, no pressure L/R spread; vibrato comes from pressure, the
        // same on both sides). Since 0.17.1 WIDTH also widens the hall, so reverb amount and
        // width were traded off (reverb above ~0.25 at these widths went negative).
        { "Strings", "Grand Ensemble", {   // 0.29.1: drift 0.05 -> 0.02, volume +0.7 dB (mono-safe on long chords)
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.35f },   // velocity: pad row
            { atFilter, 0.6f }, { atVibrato, 0.35f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: swell + string vibrato
            // A full section: 8' saw 4-stack, 16' saw 3-stack (the cellos), a 4' 2-stack for air.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 30 }, { osc1Phase, 0.6f },
            { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 20 }, { osc2Phase, 0.5f }, { osc2Detune, 0 },
            { osc3Range, 3 }, { osc3Wave, 1 }, { osc3Stack, 1 }, { osc3Spread, 14 }, { osc3Phase, 0.5f },
            { mixOsc1, 1.0f }, { mixOsc2, 0.6f }, { mixOsc3, 0.25f }, { drive, 0.1f },
            { cutoff, 2200 }, { emphasis, 0.1f }, { contour, 0.2f }, { keyTrack, 0.6f }, { hpCutoff, 80 },
            { fAttack, 0.5f }, { fDecay, 2.0f }, { fSustain, 0.7f }, { fRelease, 1.4f },
            { aAttack, 0.45f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 1.4f },
            { lfoShape, 1 }, { lfoRate, 0.25f }, { lfoFilter, 0.08f },
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0.02f }, { stFilter, 6 }, { stLfoPhase, 120 }, { stEnv, 0 },
            { stWidth, 1.8f }, { revTime, 4.0f }, { revMix, 0.2f }, { volume, -7.3f },
            { stLfoRate, 0.08f },
            { "mod_ribbon_loud", 0.5f }, { "mod_ribbon_vib2", 0.3f },   // 0.33.0: ribbon (CC 9)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.35f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        { "Strings", "Glass Violins", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.35f },   // velocity: pad row
            { atFilter, 0.6f }, { atVibrato, 0.35f }, { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 },   // press: swell + string vibrato
            // High, bright violins: 8' and 4' saw stacks plus a slowly pulse-width-modulated wide
            // pulse, through the 12 dB (Bright) filter, thinned below 250 Hz.
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 24 }, { osc1Phase, 0.6f },
            { osc2Range, 3 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 18 }, { osc2Phase, 0.5f }, { osc2Detune, 0 },
            { osc3Range, 2 }, { osc3Wave, 3 }, { osc3Stack, 1 }, { osc3Spread, 10 }, { osc3Phase, 0.5f },
            { mixOsc1, 1.0f }, { mixOsc2, 0.5f }, { mixOsc3, 0.3f }, { drive, 0.05f },
            { fSlope, 1 }, { cutoff, 3500 }, { emphasis, 0.2f }, { contour, 0.15f }, { keyTrack, 0.8f }, { hpCutoff, 250 },
            { fAttack, 0.3f }, { fDecay, 1.5f }, { fSustain, 0.7f }, { fRelease, 1.0f },
            { aAttack, 0.25f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 1.0f },
            { lfoShape, 1 }, { lfoRate, 0.3f }, { lfoFilter, 0.06f }, { lfoPw, 0.3f },
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0.05f }, { stFilter, 4 }, { stLfoPhase, 150 }, { stEnv, 0 },
            { stWidth, 1.5f }, { revTime, 3.0f }, { revMix, 0.25f }, { volume, -7 },
            { "mod_ribbon_loud", 0.5f }, { "mod_ribbon_vib2", 0.3f },   // 0.33.0: ribbon (CC 9)
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.35f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // Stereo basses with a mono low end (user's idea: base + sub mono, stereo only up high).
        // Mug's stereo is per chain, not per oscillator, so it is done with the filter: the sides
        // differ only in filter cutoff (offset + a slow LFO in opposite directions), never in
        // pitch, envelope or phase. The 16' base and 32' sub sit below the cutoff, which passes
        // them identically, so the low end stays mono (< 120 Hz correlation +0.95..+1.00); only
        // the harmonics near and above the cutoff, mostly the stacked upper oscillator, differ,
        // and WIDTH spreads just those. Long sustain, release ~1 s.
        { "Bass", "Wide Foundation", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter
            { velAmp, 0.4f }, { velFilterEnv, 0.4f }, { velAttack, 0 },       // velocity: bass row
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },   // press: open + grit, never spread
            { osc1Range, 1 }, { osc1Wave, 1 },                                // base: 16' saw
            { osc2Range, 0 }, { osc2Wave, 0 }, { osc2Detune, 0 },              // sub: 32' triangle
            { osc3Range, 2 }, { osc3Wave, 1 }, { osc3Stack, 3 }, { osc3Spread, 26 }, { osc3Phase, 0.5f }, { osc3Detune, 0 },   // upper: 8' saw 4-stack (4' until 0.20.0)
            { mixOsc1, 1.0f }, { mixOsc2, 0.7f }, { mixOsc3, 0.5f }, { drive, 0.25f },
            { cutoff, 850 }, { emphasis, 0.25f }, { contour, 0.3f }, { keyTrack, 0.5f },
            { fAttack, 0.01f }, { fDecay, 1.5f }, { fSustain, 0.6f }, { fRelease, 0.6f },
            { aAttack, 0.005f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 0.8f },
            { lfoShape, 1 }, { lfoRate, 0.2f }, { lfoFilter, 0.18f },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 16 }, { stLfoPhase, 180 }, { stEnv, 0 },
            { stWidth, 2.0f }, { voiceMode, 3 }, { volume, -4.9f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { fSlope, 2 }   // 0.35.0: 24 dB Vintage ladder (volume trimmed 0.4 dB to keep the loudness)
        } },

        { "Bass", "Velvet Sub", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter
            { velAmp, 0.4f }, { velFilterEnv, 0.3f }, { velAttack, 0 },       // velocity: bass row
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 }, { atDrive, 0.3f }, { atSpread, 0 },   // press: open + grit, never spread
            { osc1Range, 1 }, { osc1Wave, 1 },                                // base: 16' saw
            { osc2Range, 0 }, { osc2Wave, 0 }, { osc2Detune, 0 },              // sub: 32' triangle
            { osc3Range, 2 }, { osc3Wave, 3 }, { osc3Stack, 2 }, { osc3Spread, 18 }, { osc3Phase, 0.4f }, { osc3Detune, 0 },   // upper: 8' wide pulse 3-stack, PWM
            { mixOsc1, 0.8f }, { mixOsc2, 0.9f }, { mixOsc3, 0.35f }, { drive, 0.15f },
            { fSlope, 1 }, { cutoff, 900 }, { emphasis, 0.3f }, { contour, 0.2f }, { keyTrack, 0.4f },
            { fAttack, 0.02f }, { fDecay, 2.0f }, { fSustain, 0.7f }, { fRelease, 1.0f },
            { aAttack, 0.01f }, { aDecay, 1.0f }, { aSustain, 1.0f }, { aRelease, 1.2f },
            { lfoShape, 1 }, { lfoRate, 0.15f }, { lfoFilter, 0.15f }, { lfoPw, 0.3f },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 12 }, { stLfoPhase, 180 }, { stEnv, 0 },
            { stWidth, 1.8f }, { voiceMode, 3 }, { volume, -4.5f },
            { "mod_ribbon_drive", 0.6f }, { "mod_ribbon_emph", 0.3f }   // 0.33.0: ribbon (CC 9)
        } },

        // ================================================================ ADDED IN 0.21.0: CINEMA
        // Long, evolving cinematic soundscapes (user's request: stacks + width for a huge sound).
        // All four use the 0.21.0 features: MOD SPREAD (the stacks breathe) and LFO DELAY (still at
        // first, alive later). Mono-safe recipe, measured on a 12 s chord: the stacks breathe in
        // sync on both sides (STEREO LFO PHASE 0: a per-side breathing is a pitch difference),
        // the sides differ in filter tone only, little or no drift, and hall + width balanced
        // (WIDTH also widens the hall, so a big hall limits the width).
        // warm, slow-swelling horizon: 8' + 16' saw 4-stacks breathing over ~12 s, filter opening over 7 s
        { "Cinema", "Distant Horizon", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.8f }, { atVibrato, 0.15f }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: open + swell (no L/R spread: wide + mono-safe)
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 30 }, { osc1Phase, 0.6f }, { osc2Range, 1 },
            { osc2Wave, 1 }, { osc2Stack, 3 }, { osc2Spread, 24 }, { osc2Phase, 0.5f }, { osc2Detune, 0 }, { osc3Range, 3 },
            { osc3Wave, 0 }, { osc3Stack, 1 }, { osc3Spread, 12 }, { mixOsc1, 1 }, { mixOsc2, 0.7f }, { mixOsc3, 0.3f },
            { drive, 0.1f }, { cutoff, 500 }, { emphasis, 0.2f }, { contour, 0.5f }, { keyTrack, 0.4f }, { fAttack, 7 },
            { fDecay, 6 }, { fSustain, 0.6f }, { fRelease, 6 }, { aAttack, 3 }, { aDecay, 2 }, { aSustain, 1 },
            { aRelease, 6 }, { lfoShape, 0 }, { lfoRate, 0.08f }, { lfoFilter, 0.1f }, { lfoDelay, 2 }, { lfoSpread, 0.8f },
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0.05f }, { stLfoPhase, 0 }, { stFilter, 6 }, { stEnv, 0 },
            { stWidth, 1.6f }, { revTime, 7 }, { revMix, 0.2f }, { dlyTime, 700 }, { dlyFeedback, 0.45f }, { dlyMix, 0.1f },
            { volume, -9.7f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.5f }, { osc3Stereo, 0.5f },   // 0.38.0: stereo stack, volume -0.7 dB to keep the loudness
            { osc1Morph, 0.35f }, { osc1Fan, 0.7f }, { "mod_lfo1_morph", 0.5f },   // 1.4.11: morph: the 8' stack breathes in shape as well as spread; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // dark low drone: 16' saw and 32' PWM square stacks, resonant 12 dB filter, a breath of noise, 9 s hall
        { "Cinema", "Deep Space Drift", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.8f }, { atVibrato, 0.15f }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: open + swell (no L/R spread: wide + mono-safe)
            { osc1Range, 1 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 18 }, { osc1Phase, 0.5f }, { osc2Range, 0 },
            { osc2Wave, 2 }, { osc2Stack, 2 }, { osc2Spread, 12 }, { osc2Phase, 0.5f }, { osc2Detune, 0 }, { mixOsc1, 1 },
            { mixOsc2, 0.8f }, { mixOsc3, 0 }, { mixNoise, 0.06f }, { drive, 0.2f }, { fSlope, 1 }, { cutoff, 300 },
            { emphasis, 0.55f }, { contour, 0.3f }, { keyTrack, 0.3f }, { fAttack, 6 }, { fDecay, 8 }, { fSustain, 0.5f },
            { fRelease, 8 }, { aAttack, 4 }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 8 }, { lfoShape, 1 },
            { lfoRate, 0.12f }, { lfoFilter, 0.12f }, { lfoPw, 0.4f }, { lfoSpread, 0.5f }, { lfoDelay, 3 }, { stFilter, 5 },
            { stEnv, 0 }, { revTime, 9 }, { stLink, 0 }, { stDetune, 0 }, { stDrift, 0.05f }, { stLfoPhase, 0 },
            { stWidth, 1.6f }, { revMix, 0.2f }, { volume, -13.7f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc2Morph, 0.4f }, { "mod_lfo1_morph", 0.55f },   // 1.4.11: morph: the 32' square softens toward a triangle and back with the drift
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // high glassy shimmer: 4' triangle, 2' narrow-pulse and 8' saw stacks; tremolo and breathing fade in after 3 s
        { "Cinema", "Frozen Light", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.8f }, { atVibrato, 0.15f }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 },   // press: open + swell (no L/R spread: wide + mono-safe)
            { osc1Range, 3 }, { osc1Wave, 0 }, { osc1Stack, 3 }, { osc1Spread, 16 }, { osc1Phase, 0.5f }, { osc2Range, 4 },
            { osc2Wave, 3 }, { osc2Pw, 10 }, { osc2Stack, 1 }, { osc2Spread, 10 }, { osc2Phase, 0.5f }, { osc2Detune, 0 }, { osc3Range, 2 },
            { osc3Wave, 1 }, { osc3Stack, 2 }, { osc3Spread, 22 }, { osc3Phase, 0.5f }, { mixOsc1, 1 }, { mixOsc2, 0.3f },
            { mixOsc3, 0.4f }, { drive, 0.05f }, { fSlope, 1 }, { cutoff, 4000 }, { emphasis, 0.25f }, { contour, 0.15f },
            { keyTrack, 0.6f }, { hpCutoff, 300 }, { fAttack, 3 }, { fDecay, 4 }, { fSustain, 0.7f }, { fRelease, 6 },
            { aAttack, 2.5f }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 7 }, { lfoShape, 1 }, { lfoRate, 0.25f },
            { lfoSpread, 0.6f }, { lfoPw, 0.5f }, { lfoAmp, 0.15f }, { lfoDelay, 3 }, { stFilter, 4 }, { stEnv, 0 },
            { revTime, 8 }, { dlyTime, 480 }, { dlyFeedback, 0.55f }, { dlyMix, 0.12f }, { stLink, 0 }, { stDetune, 0 },
            { stDrift, 0 }, { stLfoPhase, 0 }, { stWidth, 1 }, { revMix, 0.2f }, { volume, -5.8f },
            { chorus, 2 },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f }, { osc3Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 1.8 -> 1), volume kept (long chord -0.6 dB, short chord +0.6 dB vs before)
            { osc1Morph, 0.35f }, { osc1Fan, 0.8f }, { "mod_lfo1_morph", 0.35f },   // 1.4.11: morph: the triangle stack's copies are facets: each leans toward a saw by a different amount; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.22.2: chorus II (user-approved): wider, corr +0.43 -> +0.25 on the soundscape phrase

        // building tension: a saw LFO widens the stacks from tight to 2x over 20 s, the filter opens over 10 s, the right side blooms later
        { "Cinema", "Tension Rising", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.8f }, { atVibrato, 0.1f }, { atAmp, 0.3f }, { atDrive, 0.3f }, { atSpread, 0 },  // press: open, swell, grit
            { osc1Range, 2 }, { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 10 }, { osc1Phase, 0.6f }, { osc2Range, 1 },
            { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 16 }, { osc2Phase, 0.5f }, { osc2Detune, 0 }, { osc3Range, 3 },
            { osc3Wave, 2 }, { mixOsc1, 1 }, { mixOsc2, 0.6f }, { mixOsc3, 0.2f }, { drive, 0.35f }, { cutoff, 350 },
            { emphasis, 0.5f }, { contour, 0.7f }, { keyTrack, 0.5f }, { fAttack, 10 }, { fDecay, 2 }, { fSustain, 1 },
            { fRelease, 5 }, { aAttack, 4 }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 5 }, { lfoShape, 3 },
            { lfoRate, 0.05f }, { lfoSpread, 1 }, { stFilter, 4 }, { stEnv, 0.4f }, { revTime, 6 }, { stLink, 0 },
            { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 0 }, { stWidth, 1.6f }, { revMix, 0.18f }, { volume, -10.2f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.5f },   // 0.38.0: stereo stack, volume -0.6 dB to keep the loudness
            { "mod_fenv_morph", 0.6f },   // 1.4.11: morph: the saws turn hollow and the square softens as the 10 s contour rises; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // ================================================================ ADDED IN 0.22.0: CINEMA DRONES
        // Two drones inspired by recent desert sci-fi film scores (user's request; never named in
        // presets or the guide). Both use VOICE MODE = Low Mono: hold a low note and play above it;
        // only the lowest held key plays the 32' / 16' low end, so the drone stays one clean bass
        // note under any chord. Mono-safe: sides differ in filter tone only, no detune or drift.
        // brutal desert sub: driven 32' square + 16' saw, a wide 8' saw stack on top, a slow 0.75 Hz throb fading in
        { "Cinema", "Sand Titan", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },    // velocity: pad-like
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0.2f }, { atDrive, 0.5f }, { atSpread, 0 },   // press: opens and roars
            { osc1Range, 0 }, { osc1Wave, 2 },                                // 32' square
            { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Stack, 1 }, { osc2Spread, 8 }, { osc2Detune, 0 },   // 16' saw x2
            { osc3Range, 2 }, { osc3Wave, 1 }, { osc3Stack, 3 }, { osc3Spread, 20 }, { osc3Phase, 0.5f },  // 8' saw x4 (poly top)
            { mixOsc1, 1 }, { mixOsc2, 0.9f }, { mixOsc3, 0.35f }, { mixNoise, 0.05f }, { drive, 1.0f },
            { cutoff, 400 }, { emphasis, 0.35f }, { contour, 0.3f }, { keyTrack, 0.3f },
            { fAttack, 6 }, { fDecay, 6 }, { fSustain, 0.5f }, { fRelease, 6 },
            { aAttack, 2.5f }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 6 },
            { lfoShape, 1 }, { lfoRate, 0.75f }, { lfoAmp, 0.15f }, { lfoDelay, 3 },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 0 }, { stFilter, 6 }, { stEnv, 0 },
            { stWidth, 1.3f }, { revTime, 5 }, { revMix, 0.14f }, { voiceMode, 3 }, { volume, -14.2f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc3Stereo, 0.75f },   // 0.38.0: stereo stack, volume -0.2 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // throat-singing drone: a very resonant ladder that ignores the keyboard, swept slowly by the
        // LFO, picks out one harmonic after another (how overtone singing works); a narrow 8' pulse
        // adds a reedy, chanter-like edge. Each side's resonance sits 4 st apart: different overtones L/R.
        { "Cinema", "Overtone Chant", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0.2f }, { atSpread, 0 },   // press: moves the chant, swells
            { osc1Range, 1 }, { osc1Wave, 1 },                                // 16' saw (the drone's low end)
            { osc2Range, 2 }, { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 10 }, { osc2Phase, 0.5f }, { osc2Detune, 0 },   // 8' saw x3
            { osc3Range, 2 }, { osc3Wave, 3 }, { osc3Pw, 10 },                                // 8' narrow pulse
            { mixOsc1, 1 }, { mixOsc2, 0.8f }, { mixOsc3, 0.3f }, { drive, 0.3f },
            { cutoff, 700 }, { emphasis, 0.88f }, { contour, 0.1f }, { keyTrack, 0 },
            { fAttack, 3 }, { fDecay, 4 }, { fSustain, 0.8f }, { fRelease, 6 },
            { aAttack, 3 }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 6 },
            { lfoShape, 0 }, { lfoRate, 0.06f }, { lfoFilter, 0.25f }, { lfoDelay, 2 },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 0 }, { stFilter, 4 }, { stEnv, 0 },
            { stWidth, 1.3f }, { revTime, 8 }, { revMix, 0.2f }, { voiceMode, 3 }, { volume, -9.7f },
            { stLfoRate, 0.3f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc2Stereo, 0.25f },   // 0.38.0: stereo stack, volume -0.2 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        // 0.23.0 (user's request): a low drone with a wide, shimmering top. Low Mono keeps the 32' triangle
        // + 16' saw one clean centred note; the 8' saw stack above is spread by tone (filter 8 st apart,
        // filter LFO 120 deg apart), a touch of drift, WIDTH 160% and chorus II, which in Low Mono only
        // works above 250 Hz, so the bass stays dry. Measured: < 120 Hz corr +0.89, > 500 Hz +0.10.
        { "Cinema", "Monolith Glow", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },   // velocity: pad row
            { atFilter, 0.8f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0.2f }, { atSpread, 0 },   // press: opens and swells
            { osc1Range, 0 }, { osc1Wave, 0 },                                // 32' triangle (pure sub)
            { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Stack, 1 }, { osc2Spread, 6 }, { osc2Detune, 0 },    // 16' saw x2
            { osc3Range, 2 }, { osc3Wave, 1 }, { osc3Stack, 3 }, { osc3Spread, 18 }, { osc3Phase, 0.5f },  // 8' saw x4 (the glowing top)
            { mixOsc1, 1 }, { mixOsc2, 0.8f }, { mixOsc3, 0.6f }, { drive, 0.4f },
            { cutoff, 1200 }, { emphasis, 0.3f }, { contour, 0.25f }, { keyTrack, 0.4f },
            { fAttack, 5 }, { fDecay, 6 }, { fSustain, 0.6f }, { fRelease, 6 },
            { aAttack, 2.5f }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 6 },
            { lfoShape, 1 }, { lfoRate, 0.08f }, { lfoFilter, 0.2f }, { lfoDelay, 2 },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0.05f }, { stLfoPhase, 120 }, { stFilter, 8 }, { stEnv, 0 },
            { stWidth, 1.6f }, { chorus, 2 }, { revTime, 7 }, { revMix, 0.08f }, { voiceMode, 3 }, { volume, -9.2f },
            { stLfoRate, -0.25f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc3Stereo, 0.35f },   // 0.38.0: stereo stack, volume -0.2 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s
        // 0.26.0: a reed-like pulse lead. Two pulses (18 / 30 %), the contour opens the width a little on each
        // note, pressing makes it hollower (AT > PW) and adds vibrato; a delayed sine vibrato; Legato with glide.
        // The sides differ in tone only (PW L/R 20, filter 5 st): mono-safe.
        { "Lead", "Hollow Reed", {
            { velAmp, 0.35f }, { velFilterEnv, 0.4f }, { velAttack, 0 },
            { atFilter, 0.4f }, { atVibrato, 0.45f }, { atAmp, 0.15f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0.5f },
            { osc1Range, 2 }, { osc1Wave, 3 }, { osc1Pw, 18 }, { osc2Range, 2 }, { osc2Wave, 3 }, { osc2Pw, 30 },
            { osc2Detune, 0.06f }, { mixOsc1, 1 }, { mixOsc2, 0.7f }, { mixOsc3, 0 }, { mixNoise, 0 }, { drive, 0.2f },
            { cutoff, 2400 }, { emphasis, 0.25f }, { contour, 0.35f }, { keyTrack, 0.6f }, { fAttack, 0.08f }, { fDecay, 0.6f },
            { fSustain, 0.5f }, { fRelease, 0.3f }, { aAttack, 0.03f }, { aDecay, 0.3f }, { aSustain, 0.9f }, { aRelease, 0.25f },
            { envPw, 0.35f }, { glide, 0.04f }, { lfoShape, 1 }, { lfoRate, 5.2f }, { lfoPitch, 0.08f }, { lfoDelay, 0.6f },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0.15f }, { stFilter, 5 }, { stPw, 20 },
            { stLfoPhase, 0 }, { stEnv, 0 }, { stPing, 0 }, { stWidth, 0.8f }, { dlyTime, 380 }, { dlyFeedback, 0.3f },
            { dlyMix, 0.15f }, { revTime, 2.2f }, { revMix, 0.12f }, { voiceMode, 2 }, { volume, -5 },
            { "mod_ribbon_vib2", 0.5f }   // 0.33.0: ribbon (CC 9)
        } },

        // 0.26.0: an aggressive early-80s pulse lead: narrow pulses (10 / 14 %), ENV > PW sweeps the width on
        // every attack (the 'zap'), 12 dB filter + drive; pressing narrows the pulse and adds grit.
        { "Lead", "Pulse Snarl", {
            { velAmp, 0.4f }, { velFilterEnv, 0.5f }, { velAttack, 0 },
            { atFilter, 0.6f }, { atVibrato, 0.3f }, { atAmp, 0 }, { atDrive, 0.4f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, -0.5f },
            { osc1Range, 2 }, { osc1Wave, 3 }, { osc1Pw, 10 }, { osc1Stack, 1 }, { osc1Spread, 12 }, { osc2Range, 3 },
            { osc2Wave, 3 }, { osc2Pw, 14 }, { osc2Detune, 0.04f }, { mixOsc1, 1 }, { mixOsc2, 0.6f }, { mixOsc3, 0 },
            { mixNoise, 0 }, { drive, 0.5f }, { fSlope, 1 }, { cutoff, 1600 }, { emphasis, 0.45f }, { contour, 0.6f },
            { keyTrack, 0.5f }, { fAttack, 0.002f }, { fDecay, 0.35f }, { fSustain, 0.3f }, { fRelease, 0.3f }, { aAttack, 0.003f },
            { aDecay, 0.4f }, { aSustain, 0.85f }, { aRelease, 0.2f }, { envPw, 0.8f }, { glide, 0.02f }, { stLink, 0 },
            { stFreePhase, 0 }, { stDetune, 10 }, { stDrift, 0.1f }, { stFilter, 5 }, { stPw, 16 }, { stLfoPhase, 0 },
            { stEnv, 0 }, { stPing, 0 }, { stWidth, 0.75f }, { dlyTime, 300 }, { dlyFeedback, 0.3f }, { dlyMix, 0.15f },
            { voiceMode, 0 }, { volume, -9 },
            { "mod_ribbon_vib2", 0.5f }   // 0.33.0: ribbon (CC 9)
        } },

        // 0.26.0: a slowly turning pulse soundscape: pulse stacks at 25 / 40 % plus a 16' triangle, a 0.09 Hz LFO
        // sweeps the widths (MOD PW) 120 deg apart per side and PW L/R 20 keeps the sides in different tones.
        { "Cinema", "Silver Tide", {
            { velAmp, 0.25f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0.4f },
            { osc1Range, 2 }, { osc1Wave, 3 }, { osc1Pw, 25 }, { osc1Stack, 3 }, { osc1Spread, 18 }, { osc1Phase, 0.5f },
            { osc2Range, 3 }, { osc2Wave, 3 }, { osc2Pw, 40 }, { osc2Stack, 2 }, { osc2Spread, 12 }, { osc2Phase, 0.5f },
            { osc3Range, 1 }, { osc3Wave, 0 }, { mixOsc1, 1 }, { mixOsc2, 0.6f }, { mixOsc3, 0.5f }, { mixNoise, 0 },
            { drive, 0.1f }, { fSlope, 1 }, { cutoff, 2800 }, { emphasis, 0.2f }, { contour, 0.2f }, { keyTrack, 0.5f },
            { fAttack, 4 }, { fDecay, 5 }, { fSustain, 0.7f }, { fRelease, 6 }, { aAttack, 3 }, { aDecay, 2 },
            { aSustain, 1 }, { aRelease, 7 }, { lfoShape, 1 }, { lfoRate, 0.09f }, { lfoPw, 0.35f }, { lfoFilter, 0.1f },
            { lfoDelay, 2 }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 4 },
            { stPw, 20 }, { stLfoPhase, 120 }, { stEnv, 0 }, { stPing, 0 }, { stWidth, 1.2f }, { revTime, 7 },
            { revMix, 0.18f }, { dlyTime, 520 }, { dlyFeedback, 0.4f }, { dlyMix, 0.15f }, { volume, -13.9f },
            { stLfoRate, 0.2f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 1.5 -> 1.2), volume -0.4 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },   // 0.29.0: L/R LFO RATE, one drift cycle every ~25 s

        // 0.26.0: a Low Mono drone whose 16' square breathes: ENV > PW (slow 7 s contour) turns it into a narrow
        // pulse and back, pressing pushes it further; the 8' pulse stack on top is split by PW L/R. 32' sub.
        { "Cinema", "Breathing Engine", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f },
            { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.2f }, { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0.5f },
            { osc1Range, 1 }, { osc1Wave, 2 }, { osc1Pw, 12 }, { osc2Range, 0 }, { osc2Wave, 0 }, { osc3Range, 2 },
            { osc3Wave, 3 }, { osc3Pw, 20 }, { osc3Stack, 3 }, { osc3Spread, 16 }, { osc3Phase, 0.5f }, { mixOsc1, 1 },
            { mixOsc2, 0.9f }, { mixOsc3, 0.5f }, { mixNoise, 0 }, { drive, 0.5f }, { cutoff, 600 }, { emphasis, 0.4f },
            { contour, 0.4f }, { keyTrack, 0.3f }, { fAttack, 7 }, { fDecay, 8 }, { fSustain, 0.4f }, { fRelease, 6 },
            { aAttack, 2 }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 6 }, { envPw, 0.7f }, { lfoShape, 1 },
            { lfoRate, 0.12f }, { lfoPw, 0.2f }, { lfoDelay, 3 }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 },
            { stDrift, 0 }, { stFilter, 6 }, { stPw, 20 }, { stLfoPhase, 0 }, { stEnv, 0 }, { stPing, 0 },
            { stWidth, 1.3f }, { revTime, 6 }, { revMix, 0.12f }, { voiceMode, 3 }, { volume, -12.7f },
            { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },   // 0.33.0: ribbon (CC 9)
            { osc3Stereo, 0.4f },   // 0.38.0: stereo stack, volume -0.2 dB to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // 0.30.0: a hyperspace riser. Hold a key: over 6 s the filter contour lifts the pitch an octave
        // (ENV > PITCH), opens the resonant filter, widens the stacks (matrix: Filter contour > Spread) and
        // speeds up the square-LFO tremolo (Filter contour > LFO 1 rate), the two sides pulsing 90 deg apart.
        // Let go: it powers down over 3 s. Chorus I, hall 6 s, dotted echo.
        { "SFX", "Hyperdrive", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.4f }, { atFilter, 0.8f }, { atVibrato, 0 },
            { atAmp, 0.2f }, { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 30 }, { osc1Phase, 0.5f }, { osc2Range, 1 },
            { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 20 }, { osc2Phase, 0.5f }, { osc3Range, 3 },
            { osc3Wave, 3 }, { osc3Pw, 20 }, { osc3Stack, 2 }, { osc3Spread, 14 }, { mixOsc1, 1 },
            { mixOsc2, 0.7f }, { mixOsc3, 0.5f }, { mixNoise, 0.15f }, { drive, 0.4f }, { cutoff, 500 },
            { emphasis, 0.55f }, { contour, 0.7f }, { keyTrack, 0.5f }, { fAttack, 6 }, { fDecay, 4 },
            { fSustain, 1 }, { fRelease, 3 }, { aAttack, 1.2f }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 3.5f },
            { pitchEnv, 12 }, { lfoShape, 2 }, { lfoRate, 2.5f }, { lfoAmp, 0.35f }, { lfoFilter, 0.15f },
            { "mod_fenv_lfo1rate", 0.9f }, { "mod_fenv_spread", 0.8f }, { stLink, 0 }, { stFreePhase, 0 },
            { stDetune, 0 }, { stDrift, 0 }, { stFilter, 6 }, { stLfoPhase, 90 }, { stEnv, 0 }, { stPing, 0 },
            { stWidth, 1.3f }, { chorus, 1 }, { revTime, 6 }, { revMix, 0.15f }, { dlyTime, 375 },
            { dlyFeedback, 0.45f }, { dlyMix, 0.15f }, { volume, -13.5f },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.5f }, { osc3Stereo, 0.5f },   // 0.38.0: stereo stack, volume -0.6 dB to keep the loudness
            { "mod_fenv_morph", 0.7f }   // 1.4.11: morph: the saws turn hollow as it rises; volume trimmed to keep the loudness
        } },

        // 0.30.0: an alien atmosphere: 4' saw stack, 8' narrow-pulse stack and 16' triangle into a resonant
        // ladder (emphasis 0.82). A slow sine LFO sweeps each side's resonance on its own: LFO PHASE 90 and
        // L/R LFO RATE +15 % (the sides drift in and out of step every ~22 s); LFO 2 (matrix) breathes the
        // emphasis. Chorus II, WIDTH 130 %, hall 9 s, long echo. Mono-safe: no detune or drift between sides.
        { "SFX", "Alien Skies", {
            { wheelVib, 0 }, { "mod_wheel_lfo1rate", 0.6f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it speeds up the filter sweep
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 1 }, { atVibrato, 0 },
            { atAmp, 0.3f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 3 },
            { osc1Wave, 1 }, { osc1Stack, 3 }, { osc1Spread, 40 }, { osc1Phase, 0.5f }, { osc2Range, 2 },
            { osc2Wave, 3 }, { osc2Pw, 15 }, { osc2Stack, 2 }, { osc2Spread, 25 }, { osc2Detune, 0.12f },
            { osc3Range, 1 }, { osc3Wave, 0 }, { mixOsc1, 0.8f }, { mixOsc2, 0.6f }, { mixOsc3, 0.5f },
            { mixNoise, 0.1f }, { drive, 0.2f }, { cutoff, 900 }, { emphasis, 0.82f }, { contour, 0.3f },
            { keyTrack, 0.3f }, { fAttack, 3 }, { fDecay, 5 }, { fSustain, 0.6f }, { fRelease, 6 }, { aAttack, 2 },
            { aDecay, 2 }, { aSustain, 1 }, { aRelease, 6 }, { lfoShape, 1 }, { lfoRate, 0.15f },
            { lfoFilter, 0.4f }, { lfoSpread, 0 }, { lfo2Rate, 0.37f }, { lfo2Shape, 1 }, { "mod_lfo2_emph", 0.3f },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 3 }, { stLfoPhase, 90 },
            { stLfoRate, 0.15f }, { stEnv, 0 }, { stPing, 0 }, { stWidth, 1 }, { chorus, 2 }, { revTime, 9 },
            { revMix, 0.15f }, { dlyTime, 650 }, { dlyFeedback, 0.55f }, { dlyMix, 0.12f }, { volume, -10.4f },
            { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },   // 0.33.0: ribbon (CC 9)
            { osc1Stereo, 0.75f }, { osc2Stereo, 0.75f },   // 0.38.0: stereo stack (WIDTH 1.3 -> 1), volume -0.1 dB to keep the loudness
            { osc1Morph, 0.3f }, { osc1Fan, 0.8f }, { "mod_lfo1_morph", 0.4f }   // 1.4.11: morph: the 4' stack shifts shape with the sweep, copy by copy; volume trimmed to keep the loudness
        } },

        // 0.31.0: modelled on a stereo patch from a modular synth:
        // two pulse layers (8' and 16', 30 %) through a dark 12 dB filter; LFO 1 crossfades them in opposite
        // directions per side (matrix LFO 1 > Osc 1/2 with STEREO LFO PHASE 180), so the layers trade places
        // L / R while the mono sum stays put. The filter contour speeds the LFO up at each note (~5 Hz,
        // settling to ~3.6 Hz). 0.31.1: the filter LFO opens each side's filter as its upper layer comes in, so the
        // highs move too (the original's upper layer had its own brighter filter); pressure opens the filter, raises
        // the emphasis and swells the level (the original's subtle resonance-only touch was inaudible here).
        // The mod wheel opens the filter (no vibrato).
        { "Pad", "Crossed Squares", {   // Lead until 0.31.1 (user moved it to Pad)
            { velAmp, 0.5f }, { velFilterEnv, 0.2f }, { velAttack, 0 }, { atFilter, 1 }, { atVibrato, 0 },
            { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 3 }, { osc1Pw, 30 }, { osc2Range, 1 }, { osc2Wave, 3 }, { osc2Pw, 30 }, { mixOsc1, 0.6f },
            { mixOsc2, 1 }, { mixOsc3, 0 }, { mixNoise, 0 }, { drive, 0 }, { cutoff, 220 }, { emphasis, 0.3f },
            { contour, 0.35f }, { keyTrack, 0.3f }, { fAttack, 0.02f }, { fDecay, 1.9f }, { fSustain, 0.55f },
            { fRelease, 0.45f }, { aAttack, 0.001f }, { aDecay, 0.5f }, { aSustain, 0.8f }, { aRelease, 1.7f },
            { lfoShape, 1 }, { lfoRate, 2.14f }, { "mod_fenv_lfo1rate", 0.68f }, { "mod_lfo1_osc12", 0.3f },
            { "mod_press_emph", 1.0f }, { "mod_wheel_cutoff", 0.5f }, { wheelVib, 0 }, { stLink, 0 },
            { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 0 }, { stLfoPhase, 180 }, { stEnv, 0 },
            { stPing, 0 }, { stWidth, 1 }, { chorus, 0 }, { volume, -6.1f }, { fSlope, 1 }, { lfoFilter, 0.4f },
            { "mod_ribbon_pitch", 1.0f }   // 0.33.0: ribbon (CC 9); 1.4.4: +-1 octave (was 0.1667 = +-2 st)
        } },
        // ================================================================ ADDED IN 1.1.0: STEREO STACK PRESETS
        // Built on the stereo stacks (0.37.0): the width comes from copies panned across the field, so the
        // sides never differ in pitch (no stereo detune or drift): mono-safe even on long chords.
        // a saw 4-stack fanned across the field (STEREO 100 %) over a square 4' pair, a plucked 24 dB Vintage ladder, ping-pong echo and a short hall
        { "Pluck", "Prism Pluck", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.7f },
            { velFilterEnv, 0.65f }, { velAttack, 0 }, { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0 },
            { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 }, { osc1Wave, 1 },
            { osc1Stack, 3 }, { osc1Spread, 22 }, { osc1Phase, 0.5f }, { osc1Stereo, 1 }, { osc2Range, 3 },
            { osc2Wave, 2 }, { osc2Stack, 1 }, { osc2Spread, 10 }, { osc2Detune, 0 }, { osc2Stereo, 0.75f },
            { mixOsc1, 1 }, { mixOsc2, 0.45f }, { mixOsc3, 0 }, { drive, 0.3f }, { fSlope, 2 }, { cutoff, 650 },
            { emphasis, 0.35f }, { contour, 0.65f }, { keyTrack, 0.7f }, { fAttack, 0.001f }, { fDecay, 0.28f },
            { fSustain, 0 }, { fRelease, 0.3f }, { aAttack, 0.001f }, { aDecay, 0.9f }, { aSustain, 0 },
            { aRelease, 0.5f }, { stFilter, 4 }, { stWidth, 1 }, { dlyTime, 375 }, { dlyFeedback, 0.35f },
            { dlyMix, 0.2f }, { revTime, 1.8f }, { revMix, 0.12f }, { volume, -5.1f }, { "mod_ribbon_envamt", 0.6f },
            { "mod_ribbon_emph", 0.3f }
        } },

        // glassy mallets: a 4' triangle trio and an 8' 20 % pulse pair spread across L/R, 12 dB filter, ENV > PW on the strike, a long hall
        { "Pluck", "Glass Mallets", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.7f },
            { velFilterEnv, 0.6f }, { velAttack, 0 }, { atFilter, 0.5f }, { atVibrato, 0.15f }, { atAmp, 0.2f },
            { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0.4f }, { osc1Range, 3 }, { osc1Wave, 0 },
            { osc1Stack, 2 }, { osc1Spread, 9 }, { osc1Phase, 0.3f }, { osc1Stereo, 1 }, { osc2Range, 2 },
            { osc2Wave, 3 }, { osc2Pw, 20 }, { osc2Stack, 1 }, { osc2Spread, 14 }, { osc2Detune, 0 },
            { osc2Stereo, 0.75f }, { osc3Range, 4 }, { osc3Wave, 0 }, { osc3Detune, 0 }, { mixOsc1, 1 },
            { mixOsc2, 0.5f }, { mixOsc3, 0.2f }, { drive, 0.1f }, { fSlope, 1 }, { cutoff, 1500 }, { emphasis, 0.25f },
            { contour, 0.5f }, { keyTrack, 0.8f }, { envPw, 0.3f }, { fAttack, 0.001f }, { fDecay, 0.18f },
            { fSustain, 0 }, { fRelease, 0.4f }, { aAttack, 0.001f }, { aDecay, 1.6f }, { aSustain, 0 },
            { aRelease, 1.2f }, { stFilter, 4 }, { stWidth, 1 }, { revTime, 2.8f }, { revMix, 0.18f }, { dlyTime, 500 },
            { dlyFeedback, 0.3f }, { dlyMix, 0.1f }, { volume, -6.5f }, { "mod_ribbon_envamt", 0.6f },
            { "mod_ribbon_emph", 0.3f }
        } },

        // a wide string section: 8' saw 4-stack and 8' 35 % pulse 3-stack spread across the field (STEREO 100 %), a centred 16' saw, slow PWM
        { "Strings", "Panorama Strings", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.3f },
            { velFilterEnv, 0.3f }, { velAttack, 0.35f }, { atFilter, 0.6f }, { atVibrato, 0.35f }, { atAmp, 0.3f },
            { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 }, { osc1Wave, 1 },
            { osc1Stack, 3 }, { osc1Spread, 26 }, { osc1Phase, 0.5f }, { osc1Stereo, 1 }, { osc2Range, 2 },
            { osc2Wave, 3 }, { osc2Pw, 35 }, { osc2Stack, 2 }, { osc2Spread, 18 }, { osc2Phase, 0.5f },
            { osc2Detune, 0 }, { osc2Stereo, 1 }, { osc3Range, 1 }, { osc3Wave, 1 }, { osc3Detune, 0 }, { mixOsc1, 1 },
            { mixOsc2, 0.6f }, { mixOsc3, 0.35f }, { drive, 0.1f }, { cutoff, 2300 }, { emphasis, 0.15f },
            { contour, 0.25f }, { keyTrack, 0.5f }, { hpCutoff, 120 }, { fAttack, 0.5f }, { fDecay, 1.5f },
            { fSustain, 0.7f }, { fRelease, 1.2f }, { aAttack, 0.4f }, { aDecay, 1 }, { aSustain, 1 },
            { aRelease, 1.3f }, { lfoShape, 1 }, { lfoRate, 0.2f }, { lfoPw, 0.2f }, { lfoFilter, 0.05f },
            { stLfoPhase, 120 }, { stFilter, 4 }, { stWidth, 1 }, { revTime, 3.5f }, { revMix, 0.2f },
            { volume, -8.9f }, { "mod_ribbon_loud", 0.5f }, { "mod_ribbon_vib2", 0.3f },
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.35f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // a slowly breathing aurora: 4' saw 4-stack and 8' triangle 3-stack across the field, a centred 16' saw; MOD SPREAD breathes, the filter swells over 6 s
        { "Cinema", "Aurora Veil", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.25f },
            { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 0.8f }, { atVibrato, 0.1f }, { atAmp, 0.3f },
            { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 3 }, { osc1Wave, 1 },
            { osc1Stack, 3 }, { osc1Spread, 36 }, { osc1Phase, 0.5f }, { osc1Stereo, 1 }, { osc2Range, 2 },
            { osc2Wave, 0 }, { osc2Stack, 2 }, { osc2Spread, 18 }, { osc2Phase, 0.5f }, { osc2Detune, 0 },
            { osc2Stereo, 1 }, { osc3Range, 1 }, { osc3Wave, 1 }, { osc3Detune, 0 }, { mixOsc1, 0.7f }, { mixOsc2, 1 },
            { mixOsc3, 0.45f }, { drive, 0.1f }, { fSlope, 1 }, { cutoff, 1400 }, { emphasis, 0.3f }, { contour, 0.4f },
            { keyTrack, 0.4f }, { fAttack, 6 }, { fDecay, 6 }, { fSustain, 0.6f }, { fRelease, 7 }, { aAttack, 3 },
            { aDecay, 2 }, { aSustain, 1 }, { aRelease, 7 }, { lfoShape, 1 }, { lfoRate, 0.07f }, { lfoSpread, 0.6f },
            { lfoFilter, 0.1f }, { lfoDelay, 2 }, { stLfoPhase, 0 }, { stFilter, 5 }, { stLfoRate, 0.12f },
            { stWidth, 1 }, { chorus, 0 }, { revTime, 8 }, { revMix, 0.18f }, { dlyTime, 600 }, { dlyFeedback, 0.45f },
            { dlyMix, 0.1f }, { volume, -10.6f }, { "mod_ribbon_lfo1rate", 0.5f }, { "mod_ribbon_spread", 0.4f },
            { osc2Morph, 0.45f }, { osc2Fan, 0.9f }, { "mod_lfo1_morph", 0.5f },   // 1.4.11: morph: the triangle stack, spread across the field, shifts shape copy by copy: the curtains; volume trimmed to keep the loudness
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }   // 1.4.12: the wheel's vibrato from LFO 2 (centred), not the slow LFO 1, which pulled the pitch off
        } },

        // a swarm: 4' and 2' saw 4-stacks spread 80-100 ct across the field, S&H LFO jitters the spread and filter, a 16' square body
        { "SFX", "Drone Swarm", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.35f },
            { velFilterEnv, 0.3f }, { velAttack, 0.4f }, { atFilter, 0.7f }, { atVibrato, 0 }, { atAmp, 0.3f },
            { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 3 }, { osc1Wave, 1 },
            { osc1Stack, 3 }, { osc1Spread, 80 }, { osc1Phase, 0.5f }, { osc1Stereo, 1 }, { osc2Range, 4 },
            { osc2Wave, 1 }, { osc2Stack, 3 }, { osc2Spread, 100 }, { osc2Phase, 0.5f }, { osc2Detune, 0.1f },
            { osc2Stereo, 1 }, { osc3Range, 1 }, { osc3Wave, 2 }, { osc3Detune, 0 }, { mixOsc1, 0.8f },
            { mixOsc2, 0.5f }, { mixOsc3, 0.4f }, { drive, 0.35f }, { fSlope, 1 }, { cutoff, 1300 },
            { emphasis, 0.45f }, { contour, 0.3f }, { keyTrack, 0.4f }, { fAttack, 1.5f }, { fDecay, 3 },
            { fSustain, 0.6f }, { fRelease, 3 }, { aAttack, 1.2f }, { aDecay, 2 }, { aSustain, 1 }, { aRelease, 3 },
            { lfoShape, 4 }, { lfoRate, 7 }, { lfoSpread, 0.7f }, { lfoFilter, 0.12f }, { stLfoPhase, 90 },
            { stFilter, 4 }, { stWidth, 1 }, { revTime, 5 }, { revMix, 0.15f }, { dlyTime, 280 }, { dlyFeedback, 0.4f },
            { dlyMix, 0.12f }, { volume, -13.5f }, { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },
            { osc1Morph, 0.3f }, { osc1Fan, 1 }, { osc2Morph, 0.3f }, { osc2Fan, 1 }, { "mod_lfo1_morph", 0.4f }   // 1.4.11: morph: every insect (stack copy) its own shape, jittered by the S&H; volume trimmed to keep the loudness
        } },

        // each note starts two octaves up and falls over 2.5 s (ENV > PITCH) while its stacks fan out (matrix: Filter contour > Spread -80 %), long echoes and hall
        { "SFX", "Starfall", {
            { stLink, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stEnv, 0 }, { stPing, 0 }, { velAmp, 0.35f },
            { velFilterEnv, 0.3f }, { velAttack, 0 }, { atFilter, 0.6f }, { atVibrato, 0 }, { atAmp, 0.3f },
            { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 3 }, { osc1Wave, 0 },
            { osc1Stack, 3 }, { osc1Spread, 30 }, { osc1Phase, 0.5f }, { osc1Stereo, 1 }, { osc2Range, 2 },
            { osc2Wave, 1 }, { osc2Stack, 2 }, { osc2Spread, 20 }, { osc2Phase, 0.5f }, { osc2Detune, 0 },
            { osc2Stereo, 1 }, { mixOsc1, 1 }, { mixOsc2, 0.5f }, { mixOsc3, 0 }, { drive, 0.1f }, { fSlope, 1 },
            { cutoff, 2500 }, { emphasis, 0.4f }, { contour, 0 }, { keyTrack, 0.6f }, { pitchEnv, 24 },
            { fAttack, 0.001f }, { fDecay, 2.5f }, { fSustain, 0 }, { fRelease, 2.5f }, { aAttack, 0.02f },
            { aDecay, 3 }, { aSustain, 0.6f }, { aRelease, 3 }, { "mod_fenv_spread", -0.8f }, { stFilter, 5 },
            { stWidth, 1 }, { revTime, 7 }, { revMix, 0.2f }, { dlyTime, 420 }, { dlyFeedback, 0.55f },
            { dlyMix, 0.2f }, { volume, -7.5f }, { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_emph", 0.3f },
            { "mod_fenv_morph", 0.8f }   // 1.4.11: morph: each star starts sharp (saw-like) and softens as it falls; volume trimmed to keep the loudness
        } },
        // ================================================================ ADDED IN 1.4.11: MORPH
        // a step sequencer of wave shapes: an S&H LFO (5 Hz, each side its own) jumps the morph of an 8' saw stack (FAN:
        // each copy its own shape) and a 4' square; ping-pong echo. Ribbon: step speed and morph.
        { "SFX", "Shape Sequencer", {
            { velAmp, 0.35f }, { velFilterEnv, 0.4f }, { velAttack, 0 }, { atFilter, 0.6f }, { atVibrato, 0 },
            { atAmp, 0.2f }, { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 1 }, { osc1Stack, 2 }, { osc1Spread, 14 }, { osc1Phase, 0.5f }, { osc1Morph, 0.5f },
            { osc1Fan, 0.6f }, { osc1Stereo, 0.75f }, { osc2Range, 3 }, { osc2Wave, 2 }, { osc2Morph, 0.5f },
            { osc2Detune, 0 }, { mixOsc1, 1 }, { mixOsc2, 0.5f }, { mixOsc3, 0 }, { drive, 0.3f }, { fSlope, 1 },
            { cutoff, 2200 }, { emphasis, 0.5f }, { contour, 0.2f }, { keyTrack, 0.5f }, { fAttack, 0.01f },
            { fDecay, 0.8f }, { fSustain, 0.6f }, { fRelease, 1 }, { aAttack, 0.01f }, { aDecay, 0.5f },
            { aSustain, 0.9f }, { aRelease, 1.2f }, { lfoShape, 4 }, { lfoRate, 5 }, { "mod_lfo1_morph", 0.5f },
            { lfoFilter, 0.08f }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 90 },
            { stFilter, 4 }, { stEnv, 0 }, { stWidth, 1 }, { dlyTime, 300 }, { dlyFeedback, 0.45f }, { dlyMix, 0.2f },
            { revTime, 3 }, { revMix, 0.12f }, { "mod_ribbon_lfo1rate", 0.6f }, { "mod_ribbon_morph", 0.5f },
            { volume, -13 }
        } },

        // a square that melts: hold a chord and over 5 s the filter contour bends the 8' square into a triangle and the 16'
        // saw into a square, while a slow vibrato fades in. Ribbon left = firmer, right = more molten.
        { "SFX", "Melting Signal", {
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f },   // 1.6.1: the wheel no longer adds LFO 1's slow vibrato (it pulled the pitch off); it opens the filter
            { velAmp, 0.35f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 0.4f }, { atVibrato, 0.3f },
            { atAmp, 0.2f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 2 }, { osc1Stack, 1 }, { osc1Spread, 10 }, { osc1Phase, 0.5f }, { osc1Fan, 0.5f },
            { osc2Range, 1 }, { osc2Wave, 1 }, { osc2Detune, 0.04f }, { mixOsc1, 1 }, { mixOsc2, 0.6f }, { mixOsc3, 0 },
            { drive, 0.2f }, { cutoff, 1600 }, { emphasis, 0.3f }, { contour, 0 }, { keyTrack, 0.5f }, { fAttack, 5 },
            { fDecay, 2 }, { fSustain, 1 }, { fRelease, 4 }, { aAttack, 0.3f }, { aDecay, 2 }, { aSustain, 1 },
            { aRelease, 4 }, { "mod_fenv_morph", 1 }, { lfoShape, 1 }, { lfoRate, 0.3f }, { lfoPitch, 0.15f },
            { lfoDelay, 2.5f }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 180 },
            { stFilter, 5 }, { stEnv, 0 }, { stWidth, 1 }, { revTime, 6 }, { revMix, 0.2f }, { dlyTime, 500 },
            { dlyFeedback, 0.4f }, { dlyMix, 0.12f }, { "mod_ribbon_morph", -0.5f }, { "mod_ribbon_lfo1rate", 0.5f },
            { volume, -9 }
        } },

        // ================================================================ ADDED IN 1.6.8: the newer features' own presets
        // keys that change shape with how hard you play: Velocity > Morph turns the 8' and 4' triangles towards saws
        // (soft = round and mellow, hard = biting), so the tone changes, not only the level. Ribbon: shape and edge.
        { "Keys", "Touch Keys", {
            { velAmp, 0.5f }, { velFilterEnv, 0.4f }, { velAttack, 0 }, { atFilter, 0.4f }, { atVibrato, 0.2f },
            { atAmp, 0.15f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 0 }, { osc1Stack, 1 }, { osc1Spread, 8 }, { osc1Phase, 0.25f }, { osc1Stereo, 0.5f },
            { osc2Range, 3 }, { osc2Wave, 0 }, { osc2Detune, 0.03f }, { mixOsc1, 1 }, { mixOsc2, 0.35f }, { mixOsc3, 0 },
            { drive, 0.15f }, { fSlope, 1 }, { cutoff, 2600 }, { emphasis, 0.15f }, { contour, 0.3f }, { keyTrack, 0.7f },
            { fAttack, 0.001f }, { fDecay, 0.9f }, { fSustain, 0.3f }, { fRelease, 0.4f }, { aAttack, 0.003f },
            { aDecay, 1.8f }, { aSustain, 0.35f }, { aRelease, 0.45f }, { "mod_vel_morph", 1 }, { "mod_fenv_morph", 0.15f },
            { lfoShape, 1 }, { lfoRate, 5 }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0.05f },
            { stFilter, 3 }, { stEnv, 0 }, { stWidth, 1 }, { chorus, 1 }, { revTime, 1.8f }, { revMix, 0.1f },
            { "mod_ribbon_morph", 0.5f }, { "mod_ribbon_emph", 0.3f }, { volume, -6 }
        } },

        // a lead whose pitch wheel moves in half-steps (MODE Chromatic, RANGE 5): bends land on notes, like a finger
        // sliding along frets. Driven saws through the ladder; the mod wheel adds vibrato.
        { "Lead", "Fret Slide", {
            { velAmp, 0.35f }, { velFilterEnv, 0.4f }, { velAttack, 0 }, { atFilter, 0.5f }, { atVibrato, 0.4f },
            { atAmp, 0.1f }, { atDrive, 0.3f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 1 }, { osc1Stack, 1 }, { osc1Spread, 10 }, { osc2Range, 2 }, { osc2Wave, 2 }, { osc2Detune, 0.06f },
            { osc3Range, 1 }, { osc3Wave, 1 }, { mixOsc1, 1 }, { mixOsc2, 0.5f }, { mixOsc3, 0.3f }, { drive, 0.55f },
            { cutoff, 1800 }, { emphasis, 0.35f }, { contour, 0.4f }, { keyTrack, 0.6f }, { fAttack, 0.005f },
            { fDecay, 0.5f }, { fSustain, 0.55f }, { fRelease, 0.3f }, { aAttack, 0.004f }, { aDecay, 0.4f },
            { aSustain, 0.9f }, { aRelease, 0.25f }, { bendRange, 5 }, { bendMode, 1 }, { lfoShape, 1 }, { lfoRate, 5.5f },
            { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 6 }, { stDrift, 0.1f }, { stFilter, 3 }, { stEnv, 0 },
            { stWidth, 0.8f }, { dlyTime, 360 }, { dlyFeedback, 0.3f }, { dlyMix, 0.15f }, { revTime, 2 }, { revMix, 0.1f },
            { "mod_ribbon_vib2", 0.5f }, { volume, -6.5f }
        } },

        // a singing lead whose pitch wheel bends in key (MODE Scale, RANGE 12): wide bends land only on notes of the
        // scale Mug hears in the last chord (hold one first; C major until then). Triangle-to-saw shape, breath, glide.
        { "Lead", "Key Singer", {
            { velAmp, 0.35f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 0.4f }, { atVibrato, 0.5f },
            { atAmp, 0.2f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 0 }, { osc1Morph, 0.45f }, { osc2Range, 2 }, { osc2Wave, 0 }, { osc2Morph, 0.2f },
            { osc2Detune, 0.05f }, { mixOsc1, 1 }, { mixOsc2, 0.6f }, { mixOsc3, 0 }, { mixNoise, 0.04f }, { drive, 0.15f },
            { fSlope, 1 }, { cutoff, 2200 }, { emphasis, 0.3f }, { contour, 0.25f }, { keyTrack, 0.5f },
            { fAttack, 0.06f }, { fDecay, 0.6f }, { fSustain, 0.6f }, { fRelease, 0.4f }, { aAttack, 0.04f },
            { aDecay, 0.4f }, { aSustain, 0.9f }, { aRelease, 0.35f }, { glide, 0.03f }, { bendRange, 12 }, { bendMode, 2 },
            { lfoShape, 1 }, { lfoRate, 5 }, { lfoPitch, 0.06f }, { lfoDelay, 0.7f }, { stLink, 0 }, { stFreePhase, 0 },
            { stDetune, 6 }, { stDrift, 0.15f }, { stFilter, 4 }, { stEnv, 0 }, { stWidth, 0.8f }, { dlyTime, 420 },
            { dlyFeedback, 0.35f }, { dlyMix, 0.15f }, { revTime, 2.5f }, { revMix, 0.15f }, { "mod_ribbon_vib2", 0.5f },
            { volume, -5.5f }
        } },

        // hold a chord and move the pitch wheel: MODE Arp (RANGE 12) steps every note through the chord's notes, so
        // the chord climbs and falls in inversions; ping-pong echoes turn each step into a cascade.
        { "Pad", "Chord Cascade", {
            { velAmp, 0.3f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 0.5f }, { atVibrato, 0 },
            { atAmp, 0.25f }, { atDrive, 0 }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 1 }, { osc1Stack, 2 }, { osc1Spread, 16 }, { osc1Phase, 0.5f }, { osc1Stereo, 0.75f },
            { osc1Morph, 0.25f }, { osc1Fan, 0.4f }, { osc2Range, 3 }, { osc2Wave, 0 }, { osc2Detune, 0 }, { mixOsc1, 1 },
            { mixOsc2, 0.4f }, { mixOsc3, 0 }, { drive, 0.1f }, { fSlope, 1 }, { cutoff, 2400 }, { emphasis, 0.25f },
            { contour, 0.15f }, { keyTrack, 0.6f }, { fAttack, 0.02f }, { fDecay, 1.5f }, { fSustain, 0.7f },
            { fRelease, 1.2f }, { aAttack, 0.02f }, { aDecay, 1.5f }, { aSustain, 0.85f }, { aRelease, 1.4f },
            { bendRange, 12 }, { bendMode, 3 }, { lfoShape, 0 }, { lfoRate, 0.2f }, { lfoFilter, 0.1f }, { stLink, 0 },
            { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stLfoPhase, 90 }, { stFilter, 4 }, { stEnv, 0 },
            { stWidth, 1 }, { dlyTime, 330 }, { dlyFeedback, 0.45f }, { dlyMix, 0.22f }, { revTime, 3.5f }, { revMix, 0.18f },
            { wheelVib, 0 }, { "mod_wheel_vib2", 0.3f }, { "mod_ribbon_pitch", 1 }, { volume, -9 }
        } },

        // press to change the wave, not the filter: Pressure > Morph turns two soft 8' triangles into growling saws,
        // with a touch more drive; played lightly it is a round, flute-like lead.
        { "Lead", "Glass to Brass", {
            { velAmp, 0.35f }, { velFilterEnv, 0.3f }, { velAttack, 0.3f }, { atFilter, 0.3f }, { atVibrato, 0.3f },
            { atAmp, 0 }, { atDrive, 0.1f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 2 },
            { osc1Wave, 0 }, { osc2Range, 2 }, { osc2Wave, 0 }, { osc2Detune, 0.07f }, { osc3Range, 1 }, { osc3Wave, 0 },
            { mixOsc1, 1 }, { mixOsc2, 0.8f }, { mixOsc3, 0.25f }, { drive, 0.2f }, { cutoff, 2800 }, { emphasis, 0.2f },
            { contour, 0.2f }, { keyTrack, 0.6f }, { fAttack, 0.04f }, { fDecay, 0.5f }, { fSustain, 0.7f },
            { fRelease, 0.3f }, { aAttack, 0.02f }, { aDecay, 0.3f }, { aSustain, 0.95f }, { aRelease, 0.3f },
            { "mod_press_morph", 1 }, { glide, 0.02f }, { lfoShape, 1 }, { lfoRate, 5.2f }, { stLink, 0 },
            { stFreePhase, 0 }, { stDetune, 5 }, { stDrift, 0.1f }, { stFilter, 3 }, { stEnv, 0 }, { stWidth, 0.8f },
            { dlyTime, 400 }, { dlyFeedback, 0.3f }, { dlyMix, 0.12f }, { revTime, 2.2f }, { revMix, 0.12f },
            { "mod_ribbon_vib2", 0.5f }, { volume, -4 }
        } },

        // bass and chords in one: Key position > Osc 1/2 tilts the blend across the keyboard (low keys: the 16' saw
        // bass layer, high keys: the 4' pulse layer) and Low Mono keeps the bass to the lowest key held, so the left
        // hand plays a clean bass line under the right hand's chords.
        { "Keys", "Bass & Chords", {
            { velAmp, 0.4f }, { velFilterEnv, 0.4f }, { velAttack, 0 }, { atFilter, 0.4f }, { atVibrato, 0 },
            { atAmp, 0.15f }, { atDrive, 0.2f }, { atSpread, 0 }, { atPitch, 0 }, { atPw, 0 }, { osc1Range, 1 },
            { osc1Wave, 1 }, { osc2Range, 3 }, { osc2Wave, 3 }, { osc2Pw, 25 }, { osc2Detune, 0.04f }, { osc3Range, 2 },
            { osc3Wave, 2 }, { mixOsc1, 1 }, { mixOsc2, 0.8f }, { mixOsc3, 0.45f }, { drive, 0.2f }, { cutoff, 1500 },
            { emphasis, 0.25f }, { contour, 0.35f }, { keyTrack, 0.6f }, { fAttack, 0.002f }, { fDecay, 0.5f },
            { fSustain, 0.4f }, { fRelease, 0.3f }, { aAttack, 0.004f }, { aDecay, 0.8f }, { aSustain, 0.7f },
            { aRelease, 0.3f }, { "mod_key_osc12", -1 }, { voiceMode, 3 }, { lfoShape, 1 }, { lfoRate, 0.4f },
            { lfoPw, 0.2f }, { stLink, 0 }, { stFreePhase, 0 }, { stDetune, 0 }, { stDrift, 0 }, { stFilter, 4 },
            { stPw, 12 }, { stEnv, 0 }, { stWidth, 1 }, { chorus, 1 }, { revTime, 1.5f }, { revMix, 0.08f },
            { wheelVib, 0 }, { "mod_wheel_cutoff", 0.35f }, { "mod_ribbon_morph", 0.5f }, { "mod_ribbon_emph", 0.3f },
            { volume, -8 }
        } },
    };
    return presets;
}

// Presets shown first in a category's sub-menu, in this order (the user's choices: 0.19.0 the
// upgraded pads on top of Pad; 0.20.0 Cloud Nine first, Wide Foundation 2nd in Bass, Grand
// Ensemble first in Strings). Only the PRESET menu changes: preset indices (and Logic's own
// list, which follows them) stay as they are.
inline std::vector<std::string> presetsFirstInMenu (const std::string& category)
{
    if (category == "Bass")    return { "Ladder Floor", "Wide Foundation" };
    if (category == "Pad")     return { "Cloud Nine", "Random Constellation", "Vibrato Mirror", "Staggered Bloom", "Dark Nebula" };
    if (category == "Strings") return { "Grand Ensemble" };
    return {};
}

// The presets of one category in menu order: those named in presetsFirstInMenu() first, then the
// rest by index.
inline std::vector<int> presetMenuOrder (const std::string& category)
{
    const auto& presets = factoryPresets();
    const auto first = presetsFirstInMenu (category);
    std::vector<int> order;
    for (const auto& name : first)
        for (int i = 0; i < (int) presets.size(); ++i)
            if (category == presets[(size_t) i].category && name == presets[(size_t) i].name)
                order.push_back (i);
    for (int i = 0; i < (int) presets.size(); ++i)
        if (category == presets[(size_t) i].category
            && std::find (first.begin(), first.end(), std::string (presets[(size_t) i].name)) == first.end())
            order.push_back (i);
    return order;
}

// 0.21.0: every Bass preset uses VOICE MODE = Low Mono (the user's request: "use the mono to clarify the
// bass note, don't change what happens in the higher register"): their 32' / 16' oscillators play only
// the newest note, while any 8'+ oscillator (Wide Foundation, Velvet Sub) stays polyphonic.

// The PRESET menu's categories, in menu order (0.9.0: one sub-menu each, like Jung's menu).
// A preset whose category is missing here still appears: in a sub-menu after these.
inline std::vector<std::string> presetCategories()
{
    // 0.10.0: Drum + Perc = Drums. 0.14.0: new Strings category, Keys removed, Pluck moved two places down.
    // 0.18.0: the user's order.
    // 0.21.0: new Cinema category, right above Drums (user's request).
    // 1.6.8: Keys again, after Lead (Touch Keys, Bass & Chords).
    std::vector<std::string> order { "Bass", "Lead", "Keys", "Pad", "Strings", "Brass", "Pluck", "Cinema", "Drums", "SFX" };
    for (const auto& p : factoryPresets())
        if (std::find (order.begin(), order.end(), std::string (p.category)) == order.end())
            order.push_back (p.category);
    return order;
}

// 1.4.14: the preset browser's second grouping, CHARACTER (the owner's design: the first, ROLE, is the categories above,
// what a preset is for; CHARACTER is what it is built on). One each: Classic (the tone of a classic synth or drum machine,
// or a nod to a famous sound), Stack (the oscillator stacks are the sound), Stereo (a pronounced stereo image), Morph
// (MORPH / FAN move it), Motion (it keeps changing by itself). A new preset needs a line here (the test tool checks).
inline std::vector<std::string> presetCharacters() { return { "Classic", "Stack", "Stereo", "Morph", "Motion" }; }

inline std::string presetCharacter (std::string_view name)
{
    static const std::vector<std::pair<std::string_view, std::string_view>> table {
        // Classic: ladder-style basses and leads, the film brass, analog drum machines, film nods
        { "Basic Saws", "Classic" }, { "Ladder Floor", "Classic" }, { "Rubber Pluck", "Classic" }, { "Acid Glide", "Classic" },
        { "Sub Thump", "Classic" }, { "Growl Engine", "Classic" }, { "Distorted Reese", "Classic" },
        { "Classic Ladder", "Classic" }, { "Square Hero", "Classic" }, { "Fifth Scream", "Classic" },
        { "Singing Voice", "Classic" }, { "Breathy Flute", "Classic" }, { "Hollow Reed", "Classic" }, { "Pulse Snarl", "Classic" },
        { "Wide Poly Brass", "Classic" }, { "Android", "Classic" }, { "Super Android", "Classic" }, { "Section Swell", "Classic" },
        { "Rain Detective", "Classic" }, { "LA Future", "Classic" }, { "Drifting Strings", "Classic" },
        { "Deep 808 Kick", "Classic" }, { "Punch Kick", "Classic" }, { "Analog Snare", "Classic" }, { "Tight Crack Snare", "Classic" },
        { "Closed Hat", "Classic" }, { "Open Hat", "Classic" }, { "Tom Drop", "Classic" }, { "Cowbell", "Classic" },
        { "Crossed Squares", "Classic" }, { "UFO Descent", "Classic" },
        // Stack
        { "Supersaw Hero", "Stack" }, { "Hollow Phase", "Stack" }, { "Cloud Nine", "Stack" }, { "Shimmer Strings", "Stack" },
        { "Grand Ensemble", "Stack" }, { "Glass Violins", "Stack" }, { "Glass Mallets", "Stack" }, { "Sand Titan", "Stack" },
        // Stereo
        { "Twin Horizons", "Stereo" }, { "Ping Pong Pluck", "Stereo" }, { "Stereo Harp", "Stereo" }, { "Tidal Filters", "Stereo" },
        { "Vibrato Mirror", "Stereo" }, { "Staggered Bloom", "Stereo" }, { "Wide Foundation", "Stereo" }, { "Velvet Sub", "Stereo" },
        { "Monolith Glow", "Stereo" }, { "Prism Pluck", "Stereo" }, { "Panorama Strings", "Stereo" },
        // Morph (1.4.11 / 1.4.12)
        { "Glass Cathedral", "Morph" }, { "Slow Bloom", "Morph" }, { "Breathing Field", "Morph" }, { "Random Constellation", "Morph" },
        { "Dark Nebula", "Morph" }, { "Distant Horizon", "Morph" }, { "Deep Space Drift", "Morph" }, { "Frozen Light", "Morph" },
        { "Tension Rising", "Morph" }, { "Aurora Veil", "Morph" }, { "Laser Rain", "Morph" }, { "Robot Chatter", "Morph" },
        { "Hyperdrive", "Morph" }, { "Alien Skies", "Morph" }, { "Drone Swarm", "Morph" }, { "Starfall", "Morph" },
        { "Shape Sequencer", "Morph" }, { "Melting Signal", "Morph" },
        // Motion
        { "Dark Orbit", "Motion" }, { "Wind Tunnel", "Motion" }, { "Overtone Chant", "Motion" }, { "Silver Tide", "Motion" },
        { "Breathing Engine", "Motion" },
        // 1.6.8
        { "Touch Keys", "Morph" }, { "Glass to Brass", "Morph" }, { "Fret Slide", "Classic" }, { "Key Singer", "Classic" },
        { "Chord Cascade", "Stereo" }, { "Bass & Chords", "Classic" },
    };
    for (const auto& [n, c] : table)
        if (n == name) return std::string (c);
    return {};
}

// Index of the preset with this name (any category), or 0 (Init) if there is none.
inline int presetIndex (const char* name)
{
    const auto& presets = factoryPresets();
    for (size_t i = 0; i < presets.size(); ++i)
        if (std::string_view (presets[i].name) == name)
            return (int) i;
    assert (false && "no factory preset of that name");
    return 0;
}

} // namespace mug
