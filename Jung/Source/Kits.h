// Kits: the setup of all 8 drum voices (each voice's mode, sample and settings), independent of
// the Groove that plays them. Any kit can play any Groove: choosing a kit changes only the voice
// parameters and samples, never the patterns, the sequencer or the master settings.
//
// Factory kits are listed here (each preset names one; presets with the same sounds share a kit,
// and no two kits are identical, a test checks it). User kits are JSON files saved from the
// window (Source/KitStore.h). Factory kit ids are stable (saved in songs): never rename one, only
// append.

#pragma once

#include <algorithm>
#include <array>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>
#include "AddOns.h"
#include "Catalog.h"
#include "Engine/VoiceSettings.h"

namespace jung
{
struct VoicePreset
{
    const char* sample = nullptr;   // library ID (sample mode); nullptr = a synth voice
    std::vector<std::pair<const char*, float>> settings;   // voice parameter suffix -> value
    const char* fallback = nullptr;  // used when `sample` isn't installed (else the synth voice)
};

// A factory kit: applying it resets every voice parameter to its default, then sets what the
// kit lists, and loads the samples (or their fallbacks; else the voice plays its synth).
struct Kit
{
    const char* id;     // stable, e.g. "classic"
    const char* name;   // shown in the KIT menu
    std::array<VoicePreset, numVoices> voices;
};

// 1.10.2: a recorded hi-hat answers how hard it is hit in more than its level, as real ones do (measured on closed hats played
// at three strengths): a soft closed hit rings about a third shorter and is a little duller; an accent rings out. No two hits
// quite alike: up to 18 cents higher or lower. `ring`: the recording's own length to -60 dB; 0 = an open hat (its ring stays).
// A ride likewise, its ring as it is, and only up to 7 cents (its tone is clearer).
inline void answerVelocity (std::vector<std::pair<const char*, float>>& settings, float ring, float pitch = 0.0075f)
{
    settings.insert (settings.end(), { { "m1Src", 4.0f }, { "m1Dst", 0.0f }, { "m1Amt", pitch },
                                       { "sLpCut", 13000.0f }, { "m2Src", 3.0f }, { "m2Dst", 1.0f }, { "m2Amt", 0.157f },   // open from an x up
                                       { "velSens", 0.7f } });   // with the filter: a ghost about 12 dB under an accent, as measured
    if (ring > 0.0f)
        settings.insert (settings.end(), { { "sHold", 1.0f }, { "sDecay", ring * 1.1f }, { "m3Src", 3.0f }, { "m3Dst", 4.0f }, { "m3Amt", 1.0f } });
}

inline void cymbalsAnswerVelocity (Kit& kit)
{
    if (const char* ride = kit.voices[6].sample; ride != nullptr && std::string_view (ride).find ("/Drum Ride ") != std::string_view::npos)
        answerVelocity (kit.voices[6].settings, 0.0f, 0.003f);
    for (size_t v : { (size_t) 2, (size_t) 3 })
    {
        const std::string_view name (kit.voices[v].sample != nullptr ? kit.voices[v].sample : "");
        if (name.find ("/Drum Hihat ") == std::string_view::npos)
            continue;   // a synth hat
        float ring = 0.0f;
        if (v == 2)
        {
            ring = 190.0f;
            for (const auto& [character, ms] : { std::pair<const char*, float> { "Bold", 570.0f }, { "Tin", 570.0f }, { "Strut", 440.0f }, { "Tight", 430.0f },
                                                 { "Sixties", 410.0f }, { "Fusion", 380.0f }, { "Classic", 290.0f }, { "Lo-Fi", 260.0f }, { "Funky", 95.0f } })
                if (name.ends_with (character))
                    ring = ms;
        }
        answerVelocity (kit.voices[v].settings, ring);
    }
}

inline const std::vector<Kit>& factoryKits()
{
    static const std::vector<Kit> list = [] {
    std::vector<Kit> list {
        // Real acoustic drums (private samples, not in the public builds) sped up and through a 12-bit sampler
        // stage, as on the 1994 records; the synthesized Jungle '94 kit when not installed.
        { "jungle94-acoustic", "Jungle '94 (Acoustic)",
          { { { "factory:Jungle94_Acoustic/Drum Kick Jungle", { { "level", -9.5f } }, "factory:Jungle94/Drum Kick Lo-Fi" },
              { "factory:Jungle94_Acoustic/Drum Snare Jungle", { { "level", -10.5f } }, "factory:Jungle94/Drum Snare Lo-Fi" },
              { "factory:Jungle94_Acoustic/Drum Hihat Closed Jungle", { { "level", -17.0f } }, "factory:Jungle94/Drum Hihat Closed Lo-Fi" },
              { "factory:Jungle94_Acoustic/Drum Hihat Open Pedal Jungle", { { "level", -18.5f } }, "factory:Jungle94/Drum Hihat Open Pedal Lo-Fi" },
              { "factory:Jungle94_Acoustic/Drum Snare Ghost Jungle", { { "level", -13.0f } }, "factory:Jungle94/Drum Snare Ghost Lo-Fi" },
              { "factory:Jungle94_Acoustic/Drum Snare Jungle", { { "level", -13.5f }, { "sPitch", 5.0f }, { "pan", 0.15f } }, "factory:Jungle94/Drum Snare Lo-Fi" },   // snare up, for rolls
              // 0.109.0: the ride -4 dB (was -17; the user, for Classic Jungle, this kit's preset); the kits copied from
              // this one below (Shuffle, the OG kits) keep -17
              { "factory:Jungle94_Acoustic/Drum Ride Jungle", { { "level", -21.0f } }, "factory:Jungle94/Drum Ride Lo-Fi" },
              { "factory:Breaks/Drum Break Jungle 4", { { "level", -11.5f } }, "factory:Breaks/Drum Break Jungle 5" } } } },
        // The Classic kit (0.2.0's defaults): synthesized, recorded-sounding samples.
        { "classic", "Classic",
          { { { "factory:Classic/Drum Kick Classic", {} }, { "factory:Classic/Drum Snare Classic", {} }, { "factory:Classic/Drum Hihat Closed Classic", {} },
              { "factory:Classic/Drum Hihat Open Pedal Classic", {} }, { "factory:Classic/Drum Snare Ghost Classic", {} }, { "factory:Classic/Drum Tom Classic", {} },
              { "factory:Classic/Drum Ride Classic", {} },
              { "factory:Breaks/Drum Break Two-Step 3", {}, "factory:Breaks/Drum Break Two-Step 2" } } } },   // 0.81.0: at 174, straight
        // Private samples (not in the public builds), unprocessed; the Classic kit when not installed.
        { "acoustic", "Acoustic",
          { { { "factory:Acoustic/Drum Kick Acoustic", { { "level", -9.0f } }, "factory:Classic/Drum Kick Classic" },
              { "factory:Acoustic/Drum Snare Acoustic", { { "level", -10.0f } }, "factory:Classic/Drum Snare Classic" },
              { "factory:Acoustic/Drum Hihat Closed Acoustic", { { "level", -16.0f } }, "factory:Classic/Drum Hihat Closed Classic" },
              { "factory:Acoustic/Drum Hihat Open Pedal Acoustic", { { "level", -17.0f } }, "factory:Classic/Drum Hihat Open Pedal Classic" },
              { "factory:Acoustic/Drum Snare Ghost Acoustic", { { "level", -14.0f } }, "factory:Classic/Drum Snare Ghost Classic" },
              { "factory:Acoustic/Drum Tom Acoustic", { { "level", -13.0f } }, "factory:Classic/Drum Tom Classic" },
              { "factory:Acoustic/Drum Ride Acoustic", { { "level", -19.0f } }, "factory:Classic/Drum Ride Classic" },
              { "factory:Breaks/Drum Break Jungle 6", { { "level", -13.0f } }, "factory:Breaks/Drum Break Two-Step 3" } } } },   // 0.81.0: straight
        // A tight dry kit (private samples, not in the public builds) sped up 150 -> 180. 2 dB down in 0.10.0: as the
        // default kit it must stay clean on every Groove at full pressure.
        { "pushy", "Flats Push",   // 0.106.0: was "Pushy"; 0.109.0: was "Fretless Push" (the preset's names)
         
          { { { "factory:Pushy/Drum Kick Funky", { { "level", -8.5f } }, "factory:Classic/Drum Kick Classic" },
              { "factory:Pushy/Drum Snare Funky", { { "level", -9.5f } }, "factory:Classic/Drum Snare Classic" },
              { "factory:Pushy/Drum Hihat Closed Funky", { { "level", -17.5f } }, "factory:Classic/Drum Hihat Closed Classic" },
              { "factory:Pushy/Drum Hihat Open Pedal Funky", { { "level", -19.5f } }, "factory:Classic/Drum Hihat Open Pedal Classic" },
              { "factory:Pushy/Drum Snare Ghost Funky", { { "level", -14.5f } }, "factory:Classic/Drum Snare Ghost Classic" },
              { "factory:Pushy/Drum Snare Roll Funky", { { "level", -12.5f }, { "sPitch", 3.0f }, { "pan", -0.15f } }, "factory:Classic/Drum Snare Classic" },
              // Ride 6 dB down in 0.12.0: a long, bright wash that covered the kit at hat level.
              { "factory:Pushy/Drum Ride Funky", { { "level", -22.5f } }, "factory:Classic/Drum Ride Classic" },
              // 0.16.0: the break's hats only. The Pushy Grooves play its kicks, snares and ghosts on
              // voices 1, 2 and 5, so every drum reaches its own output. No full-break fallback (the
              // kit's own voices already play those hits): without the file, voice 8 is the synth shaker.
              { "factory:Breaks/Drum Break Hihat Funky 2", { { "level", -11.5f } }, "factory:Breaks/Drum Break Hihat Funky" } } } },   // 0.81.0: straight
        // 0.1.0's sound: synth voices with their filters and drive. Voice 8: a shaker.
        { "synth", "Synth",
          { { { nullptr, { { "level", -10.0f }, { "cutoff", 9000.0f }, { "drive", 0.25f } } },
              { nullptr, { { "level", -11.5f }, { "fltType", 2.0f }, { "cutoff", 140.0f }, { "drive", 0.3f } } },
              { nullptr, { { "level", -10.0f }, { "fltType", 2.0f }, { "cutoff", 6500.0f } } },
              { nullptr, { { "level", -12.0f }, { "fltType", 2.0f }, { "cutoff", 5500.0f } } },
              { nullptr, { { "level", -12.0f }, { "fltType", 2.0f }, { "cutoff", 250.0f } } },
              { nullptr, { { "level", -12.0f } } },
              { nullptr, { { "level", -15.0f }, { "fltType", 2.0f }, { "cutoff", 4000.0f } } },
              { nullptr, { { "level", -14.0f } } } } } },
        // Electronic d&b, all synth (0.10.0). Techstep: dark and driven - a distorted long kick, a
        // gritty high-passed snare, metallic hats, and voice 8 a band-passed tick whose tone jumps
        // every 16th (S&H LFO -> cutoff), under the break lane's chops.
        { "techstep", "Techstep (Synth)",
          { { { nullptr, { { "level", -9.0f }, { "freq", 47.0f }, { "pEnv", 36.0f }, { "pDecay", 28.0f }, { "decay", 380.0f },
                           { "click", 0.6f }, { "noise", 0.05f }, { "drive", 0.55f }, { "cutoff", 7000.0f } } },
              { nullptr, { { "level", -11.0f }, { "freq", 195.0f }, { "pEnv", 10.0f }, { "pDecay", 15.0f }, { "decay", 140.0f },
                           { "noise", 0.7f }, { "nDecay", 230.0f }, { "nTone", 4200.0f }, { "click", 0.3f }, { "drive", 0.45f },
                           { "fltType", 2.0f }, { "cutoff", 160.0f }, { "reso", 0.1f } } },
              { nullptr, { { "level", -16.0f }, { "freq", 430.0f }, { "decay", 35.0f }, { "noise", 0.6f }, { "nDecay", 35.0f },
                           { "nTone", 10000.0f }, { "fltType", 2.0f }, { "cutoff", 7000.0f }, { "drive", 0.2f } } },
              { nullptr, { { "level", -18.0f }, { "freq", 430.0f }, { "decay", 300.0f }, { "noise", 0.6f }, { "nDecay", 280.0f },
                           { "nTone", 9500.0f }, { "fltType", 2.0f }, { "cutoff", 6000.0f } } },
              { nullptr, { { "level", -14.0f }, { "freq", 320.0f }, { "decay", 60.0f }, { "noise", 0.5f }, { "nDecay", 80.0f },
                           { "nTone", 5500.0f }, { "fltType", 2.0f }, { "cutoff", 300.0f } } },
              { nullptr, { { "level", -13.0f }, { "freq", 140.0f }, { "pEnv", 14.0f }, { "pDecay", 50.0f }, { "decay", 220.0f },
                           { "click", 0.2f }, { "drive", 0.4f } } },
              { nullptr, { { "level", -19.0f }, { "freq", 560.0f }, { "decay", 700.0f }, { "noise", 0.25f }, { "nDecay", 250.0f },
                           { "nTone", 7500.0f }, { "fltType", 2.0f }, { "cutoff", 3500.0f } } },
              { nullptr, { { "level", -18.0f }, { "freq", 900.0f }, { "decay", 25.0f }, { "noise", 0.9f }, { "nDecay", 30.0f },
                           { "nTone", 6000.0f }, { "fltType", 1.0f }, { "cutoff", 3000.0f }, { "reso", 0.5f },
                           { "lfoShape", 4.0f }, { "lfoSync", 7.0f }, { "m1Src", 1.0f }, { "m1Dst", 1.0f }, { "m1Amt", 0.5f } } } } } },
        // Neuro Rollers: clean, tight and modern - a short clicky kick, a bright snappy snare with a
        // little random pitch, crisp hats drifting on a slow LFO, and voice 8 a shaker panning on
        // a 1/8 triangle.
        { "neuro", "Neuro Rollers (Synth)",
          { { { nullptr, { { "level", -5.5f }, { "freq", 56.0f }, { "pEnv", 24.0f }, { "pDecay", 18.0f }, { "decay", 240.0f },
                           { "click", 0.75f }, { "noise", 0.02f }, { "drive", 0.2f } } },
              { nullptr, { { "level", -7.5f }, { "freq", 230.0f }, { "pEnv", 12.0f }, { "pDecay", 12.0f }, { "decay", 110.0f },
                           { "noise", 0.55f }, { "nDecay", 170.0f }, { "nTone", 5200.0f }, { "click", 0.45f }, { "drive", 0.2f },
                           { "fltType", 2.0f }, { "cutoff", 220.0f }, { "reso", 0.2f },
                           { "m1Src", 4.0f }, { "m1Dst", 0.0f }, { "m1Amt", 0.02f } } },
              { nullptr, { { "level", -12.5f }, { "freq", 470.0f }, { "decay", 30.0f }, { "noise", 0.5f }, { "nDecay", 28.0f },
                           { "nTone", 12000.0f }, { "fltType", 2.0f }, { "cutoff", 8500.0f }, { "velSens", 0.9f },
                           { "lfoRate", 0.25f }, { "m1Src", 1.0f }, { "m1Dst", 1.0f }, { "m1Amt", 0.12f } } },
              { nullptr, { { "level", -14.5f }, { "freq", 470.0f }, { "decay", 220.0f }, { "noise", 0.5f }, { "nDecay", 200.0f },
                           { "nTone", 11000.0f }, { "fltType", 2.0f }, { "cutoff", 7500.0f } } },
              { nullptr, { { "level", -12.0f }, { "freq", 360.0f }, { "decay", 45.0f }, { "noise", 0.45f }, { "nDecay", 60.0f },
                           { "nTone", 6500.0f }, { "fltType", 2.0f }, { "cutoff", 400.0f } } },
              { nullptr, { { "level", -11.0f }, { "freq", 165.0f }, { "pEnv", 18.0f }, { "pDecay", 35.0f }, { "decay", 160.0f },
                           { "click", 0.3f }, { "pan", -0.3f } } },
              { nullptr, { { "level", -15.5f }, { "freq", 620.0f }, { "decay", 500.0f }, { "noise", 0.2f }, { "nDecay", 180.0f },
                           { "nTone", 9000.0f }, { "fltType", 2.0f }, { "cutoff", 5000.0f } } },
              { nullptr, { { "level", -14.5f }, { "freq", 400.0f }, { "decay", 45.0f }, { "noise", 1.0f }, { "nDecay", 55.0f },
                           { "nTone", 8000.0f }, { "fltType", 2.0f }, { "cutoff", 4500.0f },
                           { "lfoShape", 1.0f }, { "lfoSync", 6.0f }, { "m1Src", 1.0f }, { "m1Dst", 3.0f }, { "m1Amt", 0.5f } } } } } },
        // The synthesized Jungle '94 samples (0.3.0's Classic Jungle sound), same settings.
        { "jungle94", "Jungle '94 (Synthesized)",
          { { { "factory:Jungle94/Drum Kick Lo-Fi", { { "level", -9.5f } } },
              { "factory:Jungle94/Drum Snare Lo-Fi", { { "level", -10.5f } } },
              { "factory:Jungle94/Drum Hihat Closed Lo-Fi", { { "level", -17.0f } } },
              { "factory:Jungle94/Drum Hihat Open Pedal Lo-Fi", { { "level", -18.5f } } },
              { "factory:Jungle94/Drum Snare Ghost Lo-Fi", { { "level", -13.0f } } },
              { "factory:Jungle94/Drum Snare Lo-Fi", { { "level", -13.5f }, { "sPitch", 5.0f }, { "pan", 0.15f } } },
              { "factory:Jungle94/Drum Ride Lo-Fi", { { "level", -17.0f } } },
              { "factory:Breaks/Drum Break Jungle 5", { { "level", -11.5f } } } } } },
        // Fast dubstep, all synth (0.33.0). Wobble: a long punchy kick, a big driven snare, a clap
        // layer on voice 6 (stacked with the snare on the drop), crisp hats, a washy ride, and a
        // shaker on voice 8 panning on 16ths.
        { "wobble", "Wobble Dubstep (Synth)",
          { { { nullptr, { { "level", -7.0f }, { "freq", 50.0f }, { "pEnv", 30.0f }, { "pDecay", 26.0f }, { "decay", 420.0f },
                           { "click", 0.7f }, { "noise", 0.03f }, { "drive", 0.35f } } },
              { nullptr, { { "level", -9.0f }, { "freq", 185.0f }, { "pEnv", 8.0f }, { "pDecay", 14.0f }, { "decay", 170.0f },
                           { "noise", 0.75f }, { "nDecay", 280.0f }, { "nTone", 3800.0f }, { "click", 0.4f }, { "drive", 0.35f },
                           { "fltType", 2.0f }, { "cutoff", 150.0f } } },
              { nullptr, { { "level", -16.0f }, { "freq", 450.0f }, { "decay", 30.0f }, { "noise", 0.6f }, { "nDecay", 32.0f },
                           { "nTone", 10500.0f }, { "fltType", 2.0f }, { "cutoff", 7500.0f } } },
              { nullptr, { { "level", -18.0f }, { "freq", 450.0f }, { "decay", 260.0f }, { "noise", 0.6f }, { "nDecay", 240.0f },
                           { "nTone", 10000.0f }, { "fltType", 2.0f }, { "cutoff", 6500.0f } } },
              { nullptr, { { "level", -14.0f }, { "freq", 300.0f }, { "decay", 50.0f }, { "noise", 0.5f }, { "nDecay", 70.0f },
                           { "nTone", 5000.0f }, { "fltType", 2.0f }, { "cutoff", 300.0f } } },
              { nullptr, { { "level", -13.0f }, { "model", 1.0f }, { "freq", 900.0f }, { "pEnv", 0.0f }, { "decay", 30.0f },
                           { "noise", 1.0f }, { "nDecay", 190.0f }, { "nTone", 1800.0f }, { "click", 0.1f },
                           { "fltType", 1.0f }, { "cutoff", 1600.0f }, { "reso", 0.2f }, { "pan", 0.1f } } },
              { nullptr, { { "level", -20.0f }, { "freq", 520.0f }, { "decay", 900.0f }, { "noise", 0.35f }, { "nDecay", 420.0f },
                           { "nTone", 8000.0f }, { "fltType", 2.0f }, { "cutoff", 3000.0f } } },
              { nullptr, { { "level", -17.0f }, { "freq", 400.0f }, { "decay", 45.0f }, { "noise", 1.0f }, { "nDecay", 50.0f },
                           { "nTone", 7000.0f }, { "fltType", 2.0f }, { "cutoff", 5000.0f },
                           { "lfoShape", 1.0f }, { "lfoSync", 7.0f }, { "m1Src", 1.0f }, { "m1Dst", 3.0f }, { "m1Amt", 0.6f } } } } } },
        // Riddim: tight and dry - a short clicky kick, a cracking high-passed snare, a short clap,
        // thin hats, a metallic ride, and voice 8 a band-passed metal tick jumping every 16th.
        { "riddim", "Riddim Dubstep (Synth)",
          { { { nullptr, { { "level", -6.5f }, { "freq", 55.0f }, { "pEnv", 26.0f }, { "pDecay", 20.0f }, { "decay", 260.0f },
                           { "click", 0.8f }, { "noise", 0.02f }, { "drive", 0.25f } } },
              { nullptr, { { "level", -10.0f }, { "freq", 210.0f }, { "pEnv", 10.0f }, { "pDecay", 12.0f }, { "decay", 120.0f },
                           { "noise", 0.7f }, { "nDecay", 200.0f }, { "nTone", 4500.0f }, { "click", 0.5f }, { "drive", 0.3f },
                           { "fltType", 2.0f }, { "cutoff", 200.0f } } },
              { nullptr, { { "level", -17.0f }, { "freq", 480.0f }, { "decay", 25.0f }, { "noise", 0.55f }, { "nDecay", 25.0f },
                           { "nTone", 12000.0f }, { "fltType", 2.0f }, { "cutoff", 8500.0f } } },
              { nullptr, { { "level", -19.0f }, { "freq", 480.0f }, { "decay", 200.0f }, { "noise", 0.55f }, { "nDecay", 180.0f },
                           { "nTone", 11000.0f }, { "fltType", 2.0f }, { "cutoff", 7500.0f } } },
              { nullptr, { { "level", -14.0f }, { "freq", 340.0f }, { "decay", 40.0f }, { "noise", 0.5f }, { "nDecay", 55.0f },
                           { "nTone", 6000.0f }, { "fltType", 2.0f }, { "cutoff", 400.0f } } },
              { nullptr, { { "level", -16.0f }, { "model", 1.0f }, { "freq", 1000.0f }, { "pEnv", 0.0f }, { "decay", 25.0f },
                           { "noise", 1.0f }, { "nDecay", 120.0f }, { "nTone", 2200.0f }, { "click", 0.15f },
                           { "fltType", 1.0f }, { "cutoff", 2000.0f }, { "reso", 0.25f }, { "pan", -0.1f } } },
              { nullptr, { { "level", -20.0f }, { "freq", 700.0f }, { "decay", 600.0f }, { "noise", 0.2f }, { "nDecay", 200.0f },
                           { "nTone", 9000.0f }, { "fltType", 2.0f }, { "cutoff", 4500.0f } } },
              { nullptr, { { "level", -18.0f }, { "freq", 1100.0f }, { "decay", 20.0f }, { "noise", 0.8f }, { "nDecay", 25.0f },
                           { "nTone", 6500.0f }, { "fltType", 1.0f }, { "cutoff", 3500.0f }, { "reso", 0.55f },
                           { "lfoShape", 4.0f }, { "lfoSync", 7.0f }, { "m1Src", 1.0f }, { "m1Dst", 1.0f }, { "m1Amt", 0.5f } } } } } },
        // Produce (0.53.0): late-70s British jazz-rock - a natural studio kit
        // (a natural, medium-tuned kit) with a little tape and a small dry room; voice 8 a floor tom
        // (the Produce Groove's tom runs: 6 = 10" tom, 8 = 14" floor tom). The Acoustic kit when not installed.
        { "produce", "Fretless Fusion",   // 0.106.0: was "Produce" (the preset's name since 0.105.0)
         
          { { { "factory:Produce/Drum Kick Fusion", { { "level", -9.0f } }, "factory:Acoustic/Drum Kick Acoustic" },
              { "factory:Produce/Drum Snare Fusion", { { "level", -10.0f } }, "factory:Acoustic/Drum Snare Acoustic" },
              { "factory:Produce/Drum Hihat Closed Fusion", { { "level", -18.0f } }, "factory:Acoustic/Drum Hihat Closed Acoustic" },
              { "factory:Produce/Drum Hihat Open Pedal Fusion", { { "level", -19.0f } }, "factory:Acoustic/Drum Hihat Open Pedal Acoustic" },
              { "factory:Produce/Drum Snare Ghost Fusion", { { "level", -14.0f } }, "factory:Acoustic/Drum Snare Ghost Acoustic" },
              { "factory:Produce/Drum Tom Fusion", { { "level", -13.0f }, { "pan", -0.2f } }, "factory:Acoustic/Drum Tom Acoustic" },
              { "factory:Produce/Drum Ride Fusion", { { "level", -18.0f }, { "pan", 0.15f } }, "factory:Acoustic/Drum Ride Acoustic" },
              { "factory:Produce/Drum Tom Floor Fusion", { { "level", -12.0f }, { "pan", 0.25f } }, "factory:Acoustic/Drum Tom Acoustic" } } } },
        // Big Apple (0.55.0): bold, heavy deep funk - an oversized 1980s kit
        // (CC0: 24" kick, 14" snare, 14" hats, 22" ride, 15" and 18" toms), close mics with the
        // overheads, some tape and a medium room. 1.7.0: the Classic drums when not installed (was the Produce kit, not in the downloads).
        { "bigapple", "Big Apple",
          { { { "factory:BigApple/Drum Kick Bold", { { "level", -8.5f } }, "factory:Classic/Drum Kick Classic" },
              { "factory:BigApple/Drum Snare Bold", { { "level", -9.5f } }, "factory:Classic/Drum Snare Classic" },
              // 0.80.0: hats 5 dB down (the user: too loud). Measured over 8 patterns: hats -8.0 dB under the snare, -10.1 under
              // the kick; the other real-drum presets sit about 5 dB lower (Brand New Bag -13.0 / -15.1, Pushy -13.5 / -17.6).
              { "factory:BigApple/Drum Hihat Closed Bold", { { "level", -22.0f } }, "factory:Classic/Drum Hihat Closed Classic" },
              { "factory:BigApple/Drum Hihat Open Pedal Bold", { { "level", -23.0f } }, "factory:Classic/Drum Hihat Open Pedal Classic" },
              { "factory:BigApple/Drum Snare Ghost Bold", { { "level", -14.5f } }, "factory:Classic/Drum Snare Ghost Classic" },
              { "factory:BigApple/Drum Tom Bold", { { "level", -12.5f }, { "pan", -0.2f } }, "factory:Classic/Drum Tom Classic" },
              { "factory:BigApple/Drum Ride Bold", { { "level", -19.0f }, { "pan", 0.15f } }, "factory:Classic/Drum Ride Classic" },
              { "factory:BigApple/Drum Tom Floor Bold", { { "level", -12.0f }, { "pan", 0.25f } }, "factory:Classic/Drum Tom Classic" } } } },
        // Tower of Shower (0.55.0): tight, dry Oakland-style funk - a club
        // "house kit" (CC0) mostly from its close mics, hardly any room. 0.57.0: every
        // drum 4 dB up (the user: drums low; on a chorus they were 25.2 dB rms, most presets 18-23).
        { "tower", "Tower of Shower",
          { { { "factory:Tower/Drum Kick Tight 3", { { "level", -5.6f } }, "factory:Tower/Drum Kick Tight" },
              { "factory:Tower/Drum Snare Tight", { { "level", -6.0f } }, "factory:Produce/Drum Snare Fusion" },
              { "factory:Tower/Drum Hihat Closed Tight", { { "level", -15.0f } }, "factory:Produce/Drum Hihat Closed Fusion" },   // 0.112.0: Specta Funk's (was -12)
              { "factory:Tower/Drum Hihat Open Pedal Tight", { { "level", -16.5f } }, "factory:Produce/Drum Hihat Open Pedal Fusion" },
              { "factory:Tower/Drum Snare Ghost Tight", { { "level", -11.0f } }, "factory:Produce/Drum Snare Ghost Fusion" },
              { "factory:Tower/Drum Tom Tight", { { "level", -9.0f }, { "pan", -0.2f } }, "factory:Produce/Drum Tom Fusion" },
              { "factory:Tower/Drum Ride Tight", { { "level", -14.0f }, { "pan", 0.15f } }, "factory:Produce/Drum Ride Fusion" },
              { "factory:Tower/Drum Tom Floor Tight", { { "level", -8.5f }, { "pan", 0.25f } }, "factory:Produce/Drum Tom Floor Fusion" } } } },
        // 0.66.0: Brand New Bag - late-60s funk drums: a tight kit, dry, a hard crisp snare
        // and a soft ghost layer, tight closed hats, through hot tape with the top rolled off; voice 8 a tambourine on the
        // backbeat (as on many records of the time). Fallbacks: the Tower kit.
        { "brandnewbag", "Brand New Bag",
          { { { "factory:BrandNewBag/Drum Kick Sixties", { { "level", -4.0f } }, "factory:Tower/Drum Kick Tight" },
              { "factory:BrandNewBag/Drum Snare Sixties", { { "level", -7.0f } }, "factory:Tower/Drum Snare Tight" },
              { "factory:BrandNewBag/Drum Hihat Closed Sixties", { { "level", -14.0f } }, "factory:Tower/Drum Hihat Closed Tight" },
              { "factory:BrandNewBag/Drum Hihat Open Pedal Sixties", { { "level", -15.0f } }, "factory:Tower/Drum Hihat Open Pedal Tight" },
              { "factory:BrandNewBag/Drum Snare Ghost Sixties", { { "level", -11.0f } }, "factory:Tower/Drum Snare Ghost Tight" },
              { "factory:BrandNewBag/Drum Tom Sixties", { { "level", -10.0f }, { "pan", -0.2f } }, "factory:Tower/Drum Tom Tight" },
              { "factory:BrandNewBag/Drum Ride Sixties", { { "level", -16.0f }, { "pan", 0.15f } }, "factory:Tower/Drum Ride Tight" },
              { "factory:BrandNewBag/Drum Tambourine Sixties", { { "level", -15.0f }, { "pan", 0.3f } }, "factory:Tower/Drum Hihat Closed Tight" } } } },
        // 0.66.0: Meter Maid - a New Orleans funk sound: the owner's "Tight Kit" room mics, a ringing snare, looser hats,
        // the ride's bell, warm tape and a live room; voice 8 a low second-line cowbell. Fallbacks: the Big Apple kit.
        { "metermaid", "Meter Maid",
          { { { "factory:MeterMaid/Drum Kick Strut", { { "level", -6.0f } }, "factory:BigApple/Drum Kick Bold" },
              { "factory:MeterMaid/Drum Snare Strut", { { "level", -7.0f } }, "factory:BigApple/Drum Snare Bold" },
              { "factory:MeterMaid/Drum Hihat Closed Strut", { { "level", -17.0f } }, "factory:BigApple/Drum Hihat Closed Bold" },
              { "factory:MeterMaid/Drum Hihat Open Pedal Strut", { { "level", -18.0f } }, "factory:BigApple/Drum Hihat Open Pedal Bold" },
              { "factory:MeterMaid/Drum Snare Ghost Strut", { { "level", -11.0f } }, "factory:BigApple/Drum Snare Ghost Bold" },
              { "factory:MeterMaid/Drum Tom Strut", { { "level", -10.0f }, { "pan", -0.2f } }, "factory:BigApple/Drum Tom Bold" },
              { "factory:MeterMaid/Drum Ride Strut", { { "level", -16.0f }, { "pan", 0.15f } }, "factory:BigApple/Drum Ride Bold" },
              { "factory:MeterMaid/Drum Cowbell Strut", { { "level", -17.0f }, { "pan", -0.3f } }, "factory:BigApple/Drum Tom Bold" } } } },
        // 0.80.0: the Classic kit for the Halftime Groove. The Groove plays voice 8's break straight, slice by slice; the
        // Classic kit's break is the Two-Step one (snares on 2 and 4), which ran under the halftime snare on 3 (the user:
        // "seems corrupted"). This one plays the halftime break made from the same Classic drums.
        { "classic-halftime", "Classic (Halftime)",
          { { { "factory:Classic/Drum Kick Classic", {} }, { "factory:Classic/Drum Snare Classic", {} }, { "factory:Classic/Drum Hihat Closed Classic", {} },
              { "factory:Classic/Drum Hihat Open Pedal Classic", {} }, { "factory:Classic/Drum Snare Ghost Classic", {} }, { "factory:Classic/Drum Tom Classic", {} },
              { "factory:Classic/Drum Ride Classic", {} }, { "factory:Breaks/Drum Break Halftime 3", {}, "factory:Breaks/Drum Break Halftime 2" } } } },   // 0.81.0: straight
    };
    // 0.81.0: kits whose break swings with their preset (a break's 16ths inside each slice keep the swing it was played
    // with; the SWING knob moves only the kit's own hits).
    auto copyOf = [&list] (const char* id) { for (const auto& k : list) if (std::string_view (k.id) == id) return k; return list.front(); };
    auto jazz = copyOf ("acoustic");   // Jazzstep (Acoustic Kit): a two-step break at 174, 62 %
    jazz.id = "acoustic-jazzstep";
    jazz.name = "Acoustic (Jazzstep)";
    jazz.voices[7] = { "factory:Breaks/Drum Break Jazzstep", { { "level", -13.0f } }, "factory:Breaks/Drum Break Two-Step 3" };
    list.push_back (jazz);
    auto shuffle = copyOf ("jungle94-acoustic");   // Shuffle Jungle: the '94 break at 57 %
    shuffle.id = "jungle94-acoustic-shuffle";
    shuffle.voices[6].settings = { { "level", -17.0f } };   // 0.109.0: the ride as before (only Classic Jungle's went down)
    shuffle.name = "Jungle '94 (Shuffle)";
    shuffle.voices[7] = { "factory:Breaks/Drum Break Jungle 7", { { "level", -11.5f } }, "factory:Breaks/Drum Break Jungle 4" };
    list.push_back (shuffle);
    // 0.85.0: Cool Cat: the Acoustic drums, a pushed breakbeat at 153 through tape
    auto cool = copyOf ("acoustic");
    cool.id = "coolcat";
    cool.name = "Cool Cat";
    // 0.86.0: kick, snare, ghost and closed hat of its own (the Acoustic ones as fallbacks)
    cool.voices[0] = { "factory:CoolCat/Drum Kick Cool", { { "level", -6.0f } }, "factory:Acoustic/Drum Kick Acoustic" };
    cool.voices[1] = { "factory:CoolCat/Drum Snare Cool", { { "level", -10.0f } }, "factory:Acoustic/Drum Snare Acoustic" };
    cool.voices[2] = { "factory:CoolCat/Drum Hihat Closed Cool", { { "level", -16.0f } }, "factory:Acoustic/Drum Hihat Closed Acoustic" };
    cool.voices[4] = { "factory:CoolCat/Drum Snare Ghost Cool", { { "level", -14.0f } }, "factory:Acoustic/Drum Snare Ghost Acoustic" };
    // 0.87.0: a ride of its own, for a gentle 8th-note ride
    cool.voices[6] = { "factory:CoolCat/Drum Ride Cool", { { "level", -19.0f } }, "factory:Acoustic/Drum Ride Acoustic" };
    cool.voices[7] = { "factory:Breaks/Drum Break Cool Cat", { { "level", -13.0f } }, "factory:Breaks/Drum Break Two-Step 3" };
    list.push_back (cool);
    // 0.100.0: Pushy II - the Pushy drums with their hats break played at 167 bpm; its
    // bass is the owner's bridge fretless (factoryKitBass, the bass kit "Fretless (bridge)")
    auto pushy2 = copyOf ("pushy");
    pushy2.id = "pushy2";
    pushy2.name = "Pushy";   // 0.106.0: was "Pushy II" (the preset's name since 0.105.0)
    pushy2.voices[2].settings = { { "level", -15.5f } };   // 0.111.0: Flats Push's hats went 2 dB down; Pushy's stay
    pushy2.voices[3].settings = { { "level", -17.5f } };
    pushy2.voices[7] = { "factory:Breaks/Drum Break Hihat Funky 3", { { "level", -11.5f } }, "factory:Breaks/Drum Break Hihat Funky 2" };
    list.push_back (pushy2);
    // 0.105.0: Specta Funk - Tower of Shower's tight, close-miked acoustic kit, with Brand New Bag's tambourine on voice 8
    // (the backbeat and a 16th-note shimmer); its bass is the owner's Specta (factoryKitBass, the bass kit "Specta")
    auto spector = copyOf ("tower");
    spector.id = "spector";
    spector.name = "Specta Funk";
    // 0.111.0: the hats 3 dB down (the user); 0.112.0: Tower's now the same (-15 / -16.5), copied
    spector.voices[7] = { "factory:BrandNewBag/Drum Tambourine Sixties", { { "level", -16.0f }, { "pan", 0.3f } }, "factory:Tower/Drum Hihat Closed Tight" };
    list.push_back (spector);
    // 1.6.0: Tin Apple - Big Apple's kit with drums made from the owner's own recordings (by the owner's DrumPicker app,
    // shaped to the Big Apple drums: Content/Imported/SOURCES.md). Big Apple's levels and pans (each drum measured within
    // 0.5 dB of Big Apple's); the Big Apple drums when not installed.
    auto tin = copyOf ("bigapple");
    tin.id = "tinapple";
    tin.name = "Tin Apple";
    const char* tinSamples[8][2] {
        { "factory:TinApple/Drum Kick Tin", "factory:BigApple/Drum Kick Bold" },
        { "factory:TinApple/Drum Snare Tin", "factory:BigApple/Drum Snare Bold" },
        { "factory:TinApple/Drum Hihat Closed Tin", "factory:BigApple/Drum Hihat Closed Bold" },
        { "factory:TinApple/Drum Hihat Open Pedal Tin", "factory:BigApple/Drum Hihat Open Pedal Bold" },
        { "factory:TinApple/Drum Snare Ghost Tin", "factory:BigApple/Drum Snare Ghost Bold" },
        { "factory:TinApple/Drum Tom Tin", "factory:BigApple/Drum Tom Bold" },
        { "factory:TinApple/Drum Ride Tin", "factory:BigApple/Drum Ride Bold" },
        { "factory:TinApple/Drum Tom Floor Tin", "factory:BigApple/Drum Tom Floor Bold" } };
    for (size_t v = 0; v < 8; ++v)
    {
        tin.voices[v].sample = tinSamples[v][0];
        tin.voices[v].fallback = tinSamples[v][1];
    }
    // Measured in the kit (12 patterns x 4 bars, each voice on its own output, rms vs Big Apple): kick +0.1, snare +0.6,
    // hats 0.0 / -0.2, ghost +0.5, tom +0.7, ride +0.2, floor tom +0.2 dB: the three over 0.4 dB come down 0.5 dB.
    tin.voices[1].settings = { { "level", -10.0f } };
    tin.voices[4].settings = { { "level", -15.0f } };
    tin.voices[5].settings = { { "level", -13.0f }, { "pan", -0.2f } };
    list.push_back (tin);
    for (auto& kit : list)
        cymbalsAnswerVelocity (kit);
    if (catalog::publicOnly())   // 1.7.0 (the owner): the downloads have only the kits of their presets (Presets.h, publicPresetNames)
    {
    const std::vector<std::string_view> shipped { "bigapple", "classic", "classic-halftime", "synth", "techstep", "neuro",
                                                  "wobble", "riddim", "jungle94" };
    list.erase (std::remove_if (list.begin(), list.end(), [&shipped] (const Kit& k)
                                { return std::find (shipped.begin(), shipped.end(), k.id) == shipped.end(); }),
                list.end());
    }
    // 1.7.1: the kits of the add-on packs installed (AddOns.h), in every build
    for (const auto& pack : addons::installed())
        for (const auto& def : pack.kits)
        {
            Kit k { def.id.c_str(), def.name.c_str(), {} };
            for (size_t v = 0; v < 8; ++v)
            {
                const auto& d = def.voices[v];
                k.voices[v].sample = d.sample.empty() ? nullptr : d.sample.c_str();
                k.voices[v].fallback = d.fallback.empty() ? nullptr : d.fallback.c_str();
                for (const auto& [key, value] : d.settings)
                    k.voices[v].settings.push_back ({ key.c_str(), value });
            }
            list.push_back (k);
        }
    return list;
    }();
    return list;
}

// The bass of each factory kit (0.29.0, the user's decision: every kit has a bass fitting its style).
// Levels set by measurement (not by ear): the bass's RMS 0..2 dB above the kit's kick on a chorus.
// Settings are full parameter IDs ("bass_level"). A sample bass whose sample isn't installed plays
// its synth settings instead (the kit lists them too).
inline VoicePreset factoryKitBass (std::string_view kitId)
{
    if (const auto* addOn = addons::findKit (std::string (kitId)))   // 1.7.1: an add-on pack's kit names its bass
        return factoryKitBass (addOn->bassFrom);
    // 0.109.0: three brighter jungle basses: a filtered saw / square / Reese over a lighter sine sub, -4 dB below 70 Hz and a
    // bell around 200-250 Hz, so their 2nd-5th harmonics carry the notes. Levels: the bass 3 LU under the drums (K-weighted)
    // on chorus 1. (Bass-only ids since 1.7.0.)
    if (kitId == "ragga-saw")    // ragga: a saw, resonant low-pass
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_sub", 0.3f }, { "bass_drive", 0.3f }, { "bass_cutoff", 600.0f },
                            { "bass_reso", 0.25f }, { "bass_midGain", 6.0f }, { "bass_midFreq", 200.0f },
                            { "bass_lowGain", -4.0f }, { "bass_lowFreq", 70.0f }, { "bass_level", -15.0f }, { "bass_attack", 3.0f },
                            { "bass_decay", 900.0f }, { "bass_sustain", 0.85f }, { "bass_release", 90.0f }, { "bass_glide", 55.0f },
                            { "bass_comp", -14.0f }, { "bass_duck", 0.3f } } };
    if (kitId == "dark-square")  // dark: a square, lower low-pass
        return { nullptr, { { "bass_wave", 3.0f }, { "bass_sub", 0.3f }, { "bass_drive", 0.25f }, { "bass_cutoff", 550.0f },
                            { "bass_reso", 0.2f }, { "bass_midGain", 6.0f }, { "bass_midFreq", 220.0f },
                            { "bass_lowGain", -4.0f }, { "bass_lowFreq", 70.0f }, { "bass_level", -15.9f }, { "bass_attack", 3.0f },
                            { "bass_decay", 900.0f }, { "bass_sustain", 0.85f }, { "bass_release", 90.0f }, { "bass_glide", 55.0f },
                            { "bass_comp", -14.0f }, { "bass_duck", 0.3f } } };
    if (kitId == "open-reese")   // the Reese opened up: cutoff 800 (was 380), less sub
    {
        auto reese = factoryKitBass ("classic");
        for (const auto& s : std::initializer_list<std::pair<const char*, float>> {
                 { "bass_cutoff", 800.0f }, { "bass_sub", 0.25f }, { "bass_midGain", 5.0f }, { "bass_midFreq", 250.0f },
                 { "bass_lowGain", -3.0f }, { "bass_lowFreq", 70.0f }, { "bass_level", -12.5f } })
            reese.settings.push_back (s);
        return reese;
    }
    if (kitId == "tinapple")     return factoryKitBass ("bigapple");   // 1.6.0: Big Apple's upright
    // The owner's fretless bass (Content/Imported/Bass), a warm pluck when it isn't installed.
    // 0.63.0: the multi-sample (25 notes, plain and vibrato takes; long notes play vibrato) for every kit with the
    // owner's fretless; the 2-zone "Bass Fretless Flats C" when it isn't installed.
    // 1.2.0: "Flats Multi" and "Flats C" are no longer built (the owner: a smaller installer); this base is only copied below
    // (Flats Extra, Flats Multi Steady), its own sample the Steady one.
    const VoicePreset fretless { "factory:Bass/Bass Fretless Flats Multi Steady",
        { { "bass_mode", 1.0f }, { "bass_level", -15.7f }, { "bass_attack", 1.0f }, { "bass_decay", 1600.0f },   // 0.63.0: +1 dB (the multi-sample)
          { "bass_sustain", 0.75f }, { "bass_release", 110.0f }, { "bass_glide", 60.0f }, { "bass_cutoff", 3200.0f },
          { "bass_vel", 0.35f }, { "bass_wave", 1.0f }, { "bass_fEnv", 1.5f }, { "bass_fDecay", 220.0f },
          { "bass_comp", -16.0f }, { "bass_duck", 0.25f },
          { "bass_midGain", 3.0f }, { "bass_midFreq", 900.0f } }, nullptr };   // 0.71.0: the growl (1 kHz was -32 dB)
    if (kitId == "pushy")   // 0.90.0: the owner's "Fretless 5 Flats Extra" (zone scheme 2: slides, chords, harmonics)
    {
        auto extra = fretless;
        extra.sample = "factory:Bass/Bass Fretless Flats Extra";
        extra.fallback = "factory:Bass/Bass Fretless Flats Multi Steady";   // 1.2.0 (was Flats Multi, no longer built)
        extra.settings.push_back ({ "bass_level", -14.8f });   // bass 3.3 dB over the kick on chorus 1, as before (0.91.0: the re-cut takes, +0.4)
        return extra;
    }
    if (kitId == "pushy2")   // 0.100.0: Produce's bridge fretless (the preset sets its own level)
        return factoryKitBass ("produce");
    // 1.2.0: the neck recording (0.92.0) is gone: no preset played it (the owner: a smaller installer).
    // 0.53.0: a bright, singing fretless (a bridge pickup sound). 0.95.0: the owner's fretless played near the bridge
    // (SampleCore: 107 takes E1..D#4).
    if (kitId == "produce")
        return { "factory:Bass/Bass Fretless Bridge",
                 { { "bass_mode", 1.0f }, { "bass_level", -16.0f },   // 0.98.0: the user's level (0.95.0: -21.4, +2.0 dB over the kick on chorus 1)
                    { "bass_attack", 1.0f }, { "bass_decay", 2000.0f },
                   { "bass_sustain", 0.8f }, { "bass_release", 130.0f }, { "bass_glide", 75.0f }, { "bass_cutoff", 5500.0f },
                   { "bass_vel", 0.45f }, { "bass_wave", 1.0f }, { "bass_fEnv", 1.0f }, { "bass_fDecay", 180.0f },
                   { "bass_drive", 0.12f }, { "bass_comp", -18.0f }, { "bass_duck", 0.0f },   // 0.54.0: no duck (beat 1 stays whole)
                   { "bass_vib", 25.0f },   // 0.64.0: modelled finger vibrato on long notes (0.92.0: only where no vibrato take plays)
                   // 0.99.0: a gentle LOW bell cut on the mud: +5..+9 dB at 250-400 Hz over the owner's other basses (its
                   // 500 Hz-1 kHz "honk", the bridge sound, is left alone)
                   // 0.115.0 (the user: a LOW bell moves to LoMID, LOW off)
                   { "bass_midGain", -3.0f }, { "bass_midFreq", 300.0f } },
                 "factory:Bass/Bass Fretless Flats Multi Steady" };   // 1.2.0 (was the neck recording)
    if (kitId == "bigapple")   // 0.55.0: a jazz upright played pizzicato (CC0), EQ'd for twang; the owner's fretless when not installed
        return { "factory:Bass/Bass Upright Jazz",
                 { { "bass_mode", 1.0f }, { "bass_level", -14.0f }, { "bass_attack", 1.0f }, { "bass_decay", 1500.0f },
                   { "bass_sustain", 0.7f }, { "bass_release", 90.0f }, { "bass_glide", 0.0f }, { "bass_cutoff", 20000.0f },
                   { "bass_vel", 0.4f }, { "bass_wave", 1.0f }, { "bass_comp", -16.0f }, { "bass_duck", 0.0f } },
                 "factory:Bass/Bass Fretless Flats Multi Steady" };   // 0.63.0: the owner's fretless when not installed (1.2.0: Steady)
    // 0.105.0: the owner's Specta, imported with Jung's own IMPORT SAMPLES path (SampleCore: 13 long, 9 vibrato takes and a
    // harmonic, E1..D#4, no short takes): short notes are made by the envelope (decay, sustain, a quick release), the tone
    // kept bright (the filter wide open but for the very top), a touch of compression for the slap of a funk line.
    if (kitId == "spector")
        return { "factory:Bass/Bass Specta",
                 { { "bass_mode", 1.0f }, { "bass_level", -13.1f }, { "bass_attack", 1.0f }, { "bass_decay", 700.0f },   // 0.111.0: -3 dB (the user; was -10.1, -1 LU under the drums)
                   { "bass_sustain", 0.6f }, { "bass_release", 50.0f }, { "bass_glide", 0.0f }, { "bass_cutoff", 6000.0f },
                   { "bass_vel", 0.55f }, { "bass_wave", 1.0f }, { "bass_comp", -18.0f }, { "bass_duck", 0.0f },
                   // 0.109.0 (the user: muddy, too much low end, too few mids): LOW bell -5 dB at 200 Hz, MID +10 dB at 750 Hz.
                   // Measured (chorus 1, octave bands vs the bass's total): 250 Hz -8.0 -> -9.3 dB, 500 Hz -27.7 -> -23.9,
                   // 1 kHz -44.3 -> -34.7, 2 kHz -51.9 -> -47.3: now like Brand New Bag's and Meter Maid's basses (-21 / -34).
                   // Level -10.1 (was -10.5) keeps its loudness against the drums.
                   // 0.115.0 (the user: a LOW bell moves to LoMID, LOW off; LoMID, taken, to HiMID first)
                   { "bass_midGain", -5.0f }, { "bass_midFreq", 200.0f },
                   { "bass_hiMidGain", 10.0f }, { "bass_hiMidFreq", 750.0f } },
                 "factory:Bass/Bass Precious Fingers" };   // 1.2.0 (was Electric Funk, no longer built)
    // 1.2.0: the tower kit's own bass is the P-Bass (Tower of Shower's since 0.113.0); the flatwound "Electric Funk" (0.56.0)
    // is no longer built.
    if (kitId == "tower")
        return factoryKitBass ("brandnewbag");
    // 0.67.0: the owner's own recordings (0.66.0 had downloaded basses, which the user didn't like). Each plays its takes
    // as recorded: long pattern notes take long takes, short ones short takes ending where the player muted them, so the
    // envelope stays open (decay 2.5 s, sustain 0.9, release 60 ms).
    if (kitId == "brandnewbag")   // a P-bass played with the fingers, a little darker
        // 0.83.0: -14.2 (was -18.5): the new 63-zone file (E1..B3) is normalised to a louder peak, its notes 4.3 dB down
        return { "factory:Bass/Bass Precious Fingers",
                 { { "bass_mode", 1.0f }, { "bass_level", -14.2f }, { "bass_attack", 1.0f }, { "bass_decay", 2500.0f },
                   { "bass_sustain", 0.9f }, { "bass_release", 60.0f }, { "bass_glide", 0.0f }, { "bass_cutoff", 2800.0f },
                   { "bass_vel", 0.5f }, { "bass_wave", 1.0f }, { "bass_comp", -16.0f }, { "bass_duck", 0.0f },
                   { "bass_midGain", 3.0f }, { "bass_midFreq", 700.0f } },   // 0.71.0: defined but still dark (1 kHz was -32.5 dB)
                 "factory:Bass/Bass Jazzbang AmpSim" };   // 1.2.0 (was Electric Funk, no longer built)
    if (kitId == "metermaid")     // 0.69.0: the Jazzbang through an amp simulator, recorded across its range (E1..B2 + C3)
        return { "factory:Bass/Bass Jazzbang AmpSim",
                 // 0.80.0: drive 0.35 (the user: some drive); level -15.6 keeps its loudness (drive raised it 1.6 dB)
                 // 0.111.0: -14.5 keeps it again after the mud cut below (it took 1.1 LU)
                 { { "bass_mode", 1.0f }, { "bass_level", -14.5f }, { "bass_drive", 0.35f }, { "bass_attack", 1.0f }, { "bass_decay", 2500.0f },
                   { "bass_sustain", 0.9f }, { "bass_release", 60.0f }, { "bass_glide", 0.0f }, { "bass_cutoff", 5000.0f },
                   { "bass_vel", 0.5f }, { "bass_wave", 1.0f }, { "bass_comp", -16.0f }, { "bass_duck", 0.0f },
                   // 0.71.0: +4 at 800 (1 kHz was -36 dB); 0.111.0: +8 at 1 kHz; 0.114.0: on the HiMID band (the user: a MID at 1 kHz
                   // or above moves there, below it stays LoMID)
                   { "bass_hiMidGain", 8.0f }, { "bass_hiMidFreq", 1000.0f },
                   // 0.111.0 (the user: muddy): a bell cut where the energy piled up (125 Hz octave 1.8 dB under the total)
                   // 0.115.0 (the user: a LOW bell moves to LoMID, LOW off)
                   { "bass_midGain", -6.0f }, { "bass_midFreq", 180.0f } },
                 "factory:Bass/Bass Precious Fingers" };   // 1.2.0 (was the A String set, no longer built)
    if (kitId == "acoustic" || kitId == "acoustic-jazzstep")
    {
        auto upright = fretless;   // darker, rounder: jazzier
        upright.sample = "factory:Bass/Bass Fretless Flats Multi Steady";   // 0.72.0: steady held notes, vibrato on shorter ones
        upright.fallback = nullptr;   // 1.2.0 (was Flats Multi, no longer built)
        upright.settings.push_back ({ "bass_cutoff", 1800.0f });
        upright.settings.push_back ({ "bass_level", -9.5f });   // 0.63.0: +1.5 dB (the multi-sample through the darker filter)
        upright.settings.push_back ({ "bass_midGain", 2.0f });   // 0.71.0: a touch of definition, still round (1 kHz was -34..-38 dB)
        upright.settings.push_back ({ "bass_midFreq", 700.0f });
        return upright;
    }
    // A clean sine sub, slightly driven so it is heard on small speakers: ragga jungle.
    const VoicePreset sub { nullptr,
        { { "bass_wave", 0.0f }, { "bass_drive", 0.22f }, { "bass_level", -15.2f }, { "bass_attack", 3.0f },
          { "bass_decay", 900.0f }, { "bass_sustain", 0.85f }, { "bass_release", 90.0f }, { "bass_glide", 55.0f },
          { "bass_comp", -14.0f }, { "bass_duck", 0.3f } } };
    if (kitId == "jungle94-acoustic" || kitId == "jungle94" || kitId == "jungle94-acoustic-shuffle")
        return sub;
    // 0.86.0 (the user: 0.85.0's triangle at 700 Hz was too low and dull to hear): a saw through a 480 Hz low-pass with some
    // resonance, and +8 dB at 150 Hz (the lowest notes are heard through their 2nd-3rd harmonics); glide for its slides.
    if (kitId == "coolcat")
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_cutoff", 480.0f }, { "bass_reso", 0.3f }, { "bass_level", -18.5f },
                            { "bass_midGain", 8.0f }, { "bass_midFreq", 150.0f },
                            { "bass_attack", 3.0f }, { "bass_decay", 1500.0f }, { "bass_sustain", 0.9f }, { "bass_release", 90.0f },
                            { "bass_glide", 70.0f }, { "bass_comp", -16.0f }, { "bass_duck", 0.25f } } };
    if (kitId == "classic" || kitId == "classic-halftime")   // a Reese: two detuned saws over a sine sub, low-passed
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_detune", 16.0f }, { "bass_sub", 0.6f }, { "bass_drive", 0.25f },
                            { "bass_cutoff", 380.0f }, { "bass_reso", 0.15f }, { "bass_fEnv", 1.5f }, { "bass_fDecay", 260.0f },
                            { "bass_level", -16.1f }, { "bass_attack", 3.0f }, { "bass_decay", 900.0f }, { "bass_sustain", 0.8f },
                            { "bass_release", 80.0f }, { "bass_glide", 60.0f }, { "bass_comp", -20.0f }, { "bass_duck", 0.4f } } };
    if (kitId == "synth")     // acid-ish: a square with a sub, resonant filter envelope
        return { nullptr, { { "bass_wave", 3.0f }, { "bass_sub", 0.45f }, { "bass_drive", 0.3f }, { "bass_cutoff", 280.0f },
                            { "bass_reso", 0.45f }, { "bass_fEnv", 3.0f }, { "bass_fDecay", 150.0f }, { "bass_level", -16.8f },
                            { "bass_decay", 700.0f }, { "bass_sustain", 0.6f }, { "bass_release", 60.0f }, { "bass_glide", 40.0f },
                            { "bass_comp", -16.0f }, { "bass_duck", 0.3f } } };
    if (kitId == "techstep")  // a distorted Reese, the filter moving on quarter notes
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_detune", 24.0f }, { "bass_sub", 0.5f }, { "bass_drive", 0.6f },
                            { "bass_cutoff", 480.0f }, { "bass_reso", 0.3f }, { "bass_fEnv", 1.0f }, { "bass_fDecay", 300.0f },
                            { "bass_lfoShape", 1.0f }, { "bass_lfoSync", 5.0f }, { "bass_lfoCut", 0.8f },
                            { "bass_level", -13.2f }, { "bass_decay", 1000.0f }, { "bass_sustain", 0.85f }, { "bass_release", 70.0f },
                            { "bass_comp", -22.0f }, { "bass_duck", 0.45f } } };
    if (kitId == "wobble")    // the wobble: detuned saws, resonant low-pass swept by an LFO on 8th triplets, driven
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_detune", 18.0f }, { "bass_sub", 0.6f }, { "bass_drive", 0.55f },
                            { "bass_cutoff", 300.0f }, { "bass_reso", 0.55f }, { "bass_fEnv", 0.5f }, { "bass_fDecay", 200.0f },
                            { "bass_lfoShape", 0.0f }, { "bass_lfoSync", 10.0f }, { "bass_lfoCut", 2.6f },
                            { "bass_level", -12.2f }, { "bass_attack", 2.0f }, { "bass_decay", 1000.0f }, { "bass_sustain", 0.9f },
                            { "bass_release", 60.0f }, { "bass_glide", 50.0f }, { "bass_comp", -20.0f }, { "bass_duck", 0.6f } } };
    if (kitId == "riddim")    // riddim: a driven square over a heavy sub, chopped by a square LFO on 16ths
        return { nullptr, { { "bass_wave", 3.0f }, { "bass_sub", 0.7f }, { "bass_drive", 0.7f }, { "bass_cutoff", 260.0f },
                            { "bass_reso", 0.6f }, { "bass_fEnv", 1.2f }, { "bass_fDecay", 120.0f },
                            { "bass_lfoShape", 3.0f }, { "bass_lfoSync", 7.0f }, { "bass_lfoCut", 2.0f },
                            { "bass_level", -14.0f }, { "bass_attack", 1.0f }, { "bass_decay", 600.0f }, { "bass_sustain", 0.7f },
                            { "bass_release", 40.0f }, { "bass_glide", 30.0f }, { "bass_comp", -18.0f }, { "bass_duck", 0.55f } } };
    if (kitId == "neuro")     // a growl: resonant low-pass wobbling on 8ths
        return { nullptr, { { "bass_wave", 2.0f }, { "bass_detune", 10.0f }, { "bass_sub", 0.5f }, { "bass_drive", 0.45f },
                            { "bass_cutoff", 420.0f }, { "bass_reso", 0.5f }, { "bass_fEnv", 0.8f }, { "bass_fDecay", 180.0f },
                            { "bass_lfoShape", 0.0f }, { "bass_lfoSync", 6.0f }, { "bass_lfoCut", 1.8f },
                            { "bass_level", -13.2f }, { "bass_decay", 1000.0f }, { "bass_sustain", 0.85f }, { "bass_release", 60.0f },
                            { "bass_comp", -22.0f }, { "bass_duck", 0.5f } } };
    return sub;
}

inline const Kit* findFactoryKit (const char* id)
{
    for (const auto& k : factoryKits())
        if (std::string_view (k.id) == id)
            return &k;
    return nullptr;
}
} // namespace jung
