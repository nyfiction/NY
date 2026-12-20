# EffectsCore

Audio effects with live preview, in plain C++20 - no framework (namespace `fx`). Made on 2026-12-09
from Wuv's built-in effects, when the owner asked for the effects to be a library of their own; effects from the
owner's other apps and plug-ins are to join it. Used by **Wuv** (0.37.0 on).

## What's in it

| Group | Effects |
|---|---|
| Dynamics | Compressor, Limiter, Brickwall (true-peak, never distorts), Noise Gate, De-esser |
| EQ and Filters | Parametric EQ, Graphic EQ, High-pass, Low-pass, Band-pass, Notch / Hum Remover |
| Time and Modulation | Delay / Echo, Reverb, Chorus, Flanger, Phaser, Tremolo |
| Distortion | Saturation, Bit Crusher |
| Pitch and Time | Pitch Shift (Signalsmith Stretch) |
| Restoration | Noise Reduction (spectral, from a noise profile), Click Removal (linear prediction; mouth clicks) |

From the owner's instruments (1.1.0, `src/AppEffects.cpp`; each sounds as in its app):

| From | Effects |
|---|---|
| Chop | Guitar Drive (Amount, Tone), Guitar Chorus, Guitar Delay, Plate Reverb, Look-ahead Limiter |
| Mug Synth | Stereo Width, Vintage Chorus (modes I / II, low mono), Ping-Pong Delay, Hall Reverb |
| Jung | Soft Drive, State-Variable Filter, Ladder Filter (Smooth = Jung's; Saturated and Vintage = Mug Synth's), Bass EQ, Bass Compressor |
| Mug Synth (1.2.0) | Synth Low-pass (12 dB); Ladder Filter's Vintage style |

## Channel strip (1.7.0, `EffectsCore/ChannelStrip.h`)

Made for Ox (the owner's channel-strip plug-in); found by name like the others, listed by `channelStripEffects()` and
kept out of `builtInEffects()` (the apps' menus):

| Effect | What it is |
|---|---|
| Channel EQ | HPF / LPF (clean 6-48 dB, or Mug Synth's Bright, Ladder and Vintage filters with resonance), Low and High (shelf or bell), Low-mid and High-mid; matched sections that keep the analog curve up to 20 kHz |
| Channel Compressor | soft knee, peak / RMS, feed-forward / feedback, auto release, sidechain high-pass, external key, link, auto makeup, mix |
| Channel Gate | gate (hysteresis, hold, range) or expander; key filters, external key, listen |
| Console Drive | Console, Tube, Tape, Iron at twice the rate (IIR half-band: almost no delay) |
| Channel Limiter | Zero (no delay), Fast (~0.4 ms), Brickwall (true peak) |

Extra interfaces (ask with `dynamic_cast`): `SidechainInput` (a key buffer before each process()), `DynamicsView`
(static curve, detector level, gain now: for a display), `BandView` (each EQ band's response).

## Resonance EQ (1.11.0, `EffectsCore/ResonanceEq.h`)

Made for Eeq (the owner's plug-in that does EQ sweeping for you); found by name, listed by `resonanceEffects()`, kept
out of `builtInEffects()`. Twelve narrow bands (Q up to 40; each cuts or boosts, -24 .. +24 dB), each Static or Dynamic (cuts only while its
frequency stands out of its surroundings by more than Threshold), Depth, Attack, Release, Listen (a band alone),
Output. Matched bells in double precision, exact at their centre; no delay. `resonance::bandParam (band, ...)` gives
parameter indices; `ResonanceView` reports each band's cut now and how far it stands out. Finding the resonances is
not this effect's job: `DEV/Libs/ResonanceScan` analyses the sound and proposes the bands.

## Pop Guard (1.12.0, `EffectsCore/PopGuard.h`)

Made for Eeq's Voice mode (B and P sounds too close to the microphone); listed by `resonanceEffects()`. Finds a
plosive's thump (a blast of air under 60 Hz, or a booming B far over the voice, each starting suddenly) and turns the
low end down with two low shelves only while it lasts; Amount (0 = off) and Frequency. Between pops the output is the
input, bit for bit; no delay. `PopView` reports the cut now and how many pops it has heard.

## Deep Bass (1.13.0, `EffectsCore/DeepBass.h`)

Made for Deep (bass parts that were sung and put through an octaver); found by name, listed by `bassEffects()`, kept out
of `builtInEffects()`. Follows the note from the low end and gives it what it lacks: Sub (lifts the fundamental),
Boom (holds it down), Harmonics (2-4), Smooth (partials 2-12 towards a string's even fall, less between and over them, the mids' level against the
bass kept),
Octave (a sine an octave under high notes). Nothing is added under a four-string bass's low E. No delay to the sound; a note is
usually known ~50 ms after it starts. `BassPitch` is the real-time pitch follower (32-190 Hz), usable alone;
`DeepBassView` reports the note, its partials' levels and their gains now. `deep::liftsFor` (the effect's own decision for a
note) and `deep::responseDb` (its curve over frequency) are for drawing what a setting does (1.14.0).

## Bass Fuzz (1.16.0; Wave 1.17.0, `EffectsCore/BassFuzz.h`)

Made for DeepFuzz; found by name, listed by `bassEffects()`, kept out of `builtInEffects()`. A bass guitar, one note at a time, into a
synth-like fuzz bass, live: no delay. Input -> leveler (each note judged at its pluck, its own fade kept) -> a clean layer (compressor, warmth,
low-pass), a synth layer (two oscillators, saw, pulse (`Width`) or triangle (`Wave`, 0 = saw), and a sub, phase-locked to the string, into Mug's ladder) and a fuzz layer (bass and / or synth, `Octave` up, into two
clipping stages at 4x, `Bias`ed, `toneShape` and `Mids`), all behind one gate -> glue compressor -> Channel Limiter. `bassfuzz::Engine` runs one channel in place and
has what a panel needs (`shownHz`, `shownLiftDb`, `LayerTap` ...); the Effect sums the channels and gives each the result.

## Analysis for displays (1.8.0, `EffectsCore/Analysis.h`)

`SampleTap` (audio thread writes a block, a window reads the newest samples; lock-free), `SpectrumAnalyzer` (levels in
dB at log-spaced frequencies, a full-scale sine = 0 dB, rise at once, fall at a set rate, optional dB/octave tilt) and
`PeakMeter` (rise, fall, held peak, clip); 1.9.0: `LoudnessMeter` (BS.1770 momentary / short-term LUFS, true
peak), `CorrelationMeter`, `harmonicsOf`, and Console Drive's `DriveView`. Drawing them is the app's (or
`DEV/Libs/MeterViews`').

## Real time

Every effect is fit for a plug-in (the owner, 2026-12-11): `process()` never allocates, locks or reads files;
`prepare()` makes everything. Settings glide or cross-fade. `latencySamples()` says how late an effect's output is.
A view `fx::Buffer (pointers, channels, first, frames)` of up to 16 channels allocates nothing. The tests count
allocations in every effect, driven as a host drives it.

## Mug Synth's filters as building blocks (`EffectsCore/Filters.h`, 1.2.0)

Header-only, per sample, in `namespace fx::filters` - for a synth voice whose cutoff and resonance move every sample
(Mug Synth, later), and the base of Wuv's filter effects (Ladder Filter's Saturated and Vintage styles, Synth Low-pass
(12 dB), Vintage Chorus's low-mono split):

| Block | Mug Synth's | Call |
|---|---|---|
| `Ladder24` | `LadderFilter` ("24 dB") | `process (x, cutoffHz, k, sampleRate)`, k = 4 x emphasis |
| `VintageLadder24 (seed)` | `VintageLadder` ("24 dB Vintage"; 2x, imperfections; `wanderDepth`, `noiseLevel`) | the same |
| `SynthLowPass12` | `SvfLowPass` ("12 dB") | `process (x, cutoffHz, emphasis, sampleRate)` |
| `HighPass12` | `HighPass` | `coefficient (hz, rate)` once per block, `process (x, g)` |
| `Crossover24` | `Crossover` (StereoFX's low mono) | `process (x, g, low, high)` |
| `HalfBand`, `Upsampler2x`, `Downsampler2x` | the same names | |
| `Xorshift32`, `SlowDrift` | `Random32`, `Drift` | |

They give Mug Synth 0.34's results **bit for bit** (checked against Mug's own code with cutoff and resonance swept every
sample, three Vintage seeds; `EffectsCoreTests` keeps reference outputs). For Mug to use them (a step in Mug's own
project, with the owner's OK): link EffectsCore (or just add its `include` folder: Filters.h needs nothing else),
replace Mug's classes with these (same calls; `Random32` -> `Xorshift32`, `Drift` -> `SlowDrift`), keep the same
seeds, and compare Mug's renders before and after. Build with the usual flags: `-ffast-math` (or different FMA
contraction) changes the last bits.

## Mug Synth's stereo output section as building blocks (`EffectsCore/StereoBlocks.h`, 1.5.0)

Header-only, per sample, in `namespace fx::stereo`, for a synth that puts them in its own order (Mug Synth: Width also
scales the hall's own mid / side, the chorus splits only in Low Mono, the hall is skipped while its mix is 0). The
library's Stereo Width, Vintage Chorus, Ping-Pong Delay and Hall Reverb are built on them.

| Block | Call |
|---|---|
| `widen (l, r, width)` | mid / side, the side scaled |
| `ChorusSweep` | `prepare (rate)`, `setMode (second)`, `process (l, r, lowsDry, HighPass12::coefficient (250, rate))`; `clear`, `restartSweep` |
| `PingPong` | `prepare (rate)`, `jumpTo (frames)`, `process (l, r, targetFrames, feedback, mix)` or `idle (targetFrames)`; `clear` |
| `HallNetwork` | `prepare (rate)`, `setTime (rt60)` per block, `process (inL, inR, wetL, wetR)`; `clear` |
| `ReadLine`, `Diffuser` | a fractional-read delay line; a Schroeder all-pass |

They give Mug Synth 1.1's output bit for bit (every factory preset's render compared); the tests keep an exact fingerprint
of the four effects built on them. Like Filters.h: formulas, constants and the order of operations stay as they are.

Also: `stretchAudio` (pitch / time of a whole buffer), `captureNoiseProfile`, `SpectralDenoiser`, `repairClicks`,
`removeMouthClicks`, and the DSP pieces they're made of (`Biquad` / `BiquadFilter`, `RealFFT`, `sqrtHann`, dB).

## Using it

```cpp
#include <EffectsCore/EffectsCore.h>

auto comp = fx::createEffect ("Compressor");
comp->set (comp->paramIndex ("Threshold"), -24.0f);

// live: prepare once, then process blocks in place (parameters may change from another thread meanwhile)
comp->prepare (48000.0, 2, 512);
fx::Buffer block (channelPointers, 2, numSamples);   // refers to the app's samples: no copy
comp->process (block);

// offline: a fresh copy runs over the whole input (with the tail, if asked)
fx::Buffer out = fx::renderEffect (*comp, input, 48000.0, true);
```

- **`fx::Buffer`**: planar float audio, owning or referring to an app's memory.
- **`fx::Effect`**: parameters (`ParamSpec`: name, unit, range, default, choices), `prepare` / `reset` / `process`,
  `tailSeconds`, `magnitudeAt` (EQ curves), `renderWhole` (effects that work on the whole selection at once),
  `summary` / `valueText` / `note`, `getState` / `setState` (settings beyond the parameters).
- **Registry**: `builtInEffects()` (group + name, in menu order), `createEffect (name)`, `cloneEffect`.
  An app adds its own effects with `addEffectResolver` (Wuv: its chains, Normalize, Room Tone Analysis, Audio Units).
- **`renderEffect`**: into a new buffer, or into one the app provides (`OutputProvider`), so long files aren't copied.

## Adding an effect

A class deriving from `fx::Effect` (Wuv's in `src/BuiltIns.cpp`, other apps' in `src/AppEffects.cpp` with a line in
`appEffects()` and `createAppEffect`; or a file of its own added to CMakeLists.txt), and checks in `tests/EffectsCoreTests.cpp`. Parameter names are how
presets find values: don't rename them once an app has saved presets.

## Building

CMake (`add_subdirectory`, target `EffectsCore::EffectsCore`). Needs Signalsmith Stretch from `DEV/Libs/signalsmith`
(MIT; header-only): an app's `signalsmith-stretch` target is used if there is one. Tests: `EffectsCoreTests` (650
checks). Standalone: `cmake -S . -B ~/Library/Caches/NY\ Builds/EffectsCore && cmake --build ... --target EffectsCoreTests`.

## Where the sound comes from

All written for this library, from the standard methods: Robert Bristow-Johnson's cookbook biquads, one-pole envelope
followers (compressor, gate), a modulated delay line (chorus, flanger), topology-preserving first-order all-passes
(phaser), Freeverb (Jezar at Dreampoint, public domain) and a radix-2 FFT. Noise reduction, click and mouth-click
removal, the de-esser, limiter, delay and the rest are Wuv's own designs. When the effects moved here from Wuv
(2026-12-09) each was compared with Wuv 0.36 on 10 s of voice: the same sound, bit for bit or within rounding.
