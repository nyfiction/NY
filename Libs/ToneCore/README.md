# ToneCore

Measures an instrument's tone and suggests its EQ: made for bass (electric, fretless, upright). It holds the bass's tone
controls themselves (the EQ and low-pass Jung plays), measures how a sound's energy spreads over the spectrum, compares that
with basses the owner approved, proposes settings for the EQ and the filter, and lists problems in a recording that no EQ
can fix. C++20; `Eq.h` alone is plain C++ (an audio engine can include just that), the rest uses JUCE and SampleCore.

**If you are an AI assistant asked to work on ToneCore or to use it in a project, read this whole file first.**

- Version: **1.0.0** (2026-12-06). See `CHANGELOG.md`.
- Owner: the user (NY). Projects that use it: see "Dependents" at the end.
- Location: `Libs/ToneCore` in the public NY repository (github.com/nyfiction/NY, MIT; since 2026-12-12). Projects
  reference it by a path **relative to their own folder** (`../Libs/ToneCore`), never an absolute path.
- Depends on **SampleCore** (`../SampleCore`: audio loading, note finding, its FFT) and JUCE 9.0.6.
- **Only one thread (session) changes ToneCore at a time.** Before changing it, make sure no other session is working on
  it; tell the owner when you are done.

## Contents

| Path | What |
|---|---|
| `include/ToneCore/ToneCore.h` | everything below, and `tonecore::version` |
| `Eq.h` | the tone controls: `BassEq` (LOW shelf / bell, LoMID, HiMID), `Ladder` (the 4-pole low-pass), their responses |
| `Profile.h` | `measure`: third-octave levels relative to the whole, regions, centroid, BS.1770 loudness, pitch clarity per note; `reshape` |
| `Targets.h` | `Instrument` (electric / fretless / upright bass), each kind's `TargetSet` (region ranges + band shape), `check`, `targetsAround` |
| `Suggest.h` | `suggest` (the rules below), `refine` (a second round from a new measurement), `explain`, `responseChange` |
| `Issues.h` | `findIssues`: clipping, DC, rumble, hum, noise between notes, uneven levels, out of tune, end clicks, cut tails, phase |
| `tests/ToneCoreTests.cpp`, `tests/run_tests.sh` | the library's own tests; must print `ALL TESTS PASSED` |

Everything is in `namespace tonecore`.

## How it works

### The tone controls (`Eq.h`)
Exactly Jung's bass voice (moved here from Jung 0.115.0; Jung plays them from here since 0.116.0, bit-identical):
LOW = an RBJ low shelf (slope 1) or bell (Q 1.0), 40-500 Hz; LoMID and HiMID = RBJ peaking bells (Q 0.9, about 1.5 octaves),
150 Hz - 3 kHz; all +-12 dB, coefficients in double, the filter in float (transposed direct form II), a band at exactly
0 dB skipped. `BassEq::update` recomputes a band only when its controls moved; `process` runs LOW, LoMID, HiMID in that
order. The `Ladder` is Jung's 4-pole zero-delay-feedback low-pass (tanh in the loop). `magnitudeDb` gives each one's
response for predictions.

### Measuring (`Profile.h`)
28 third-octave bands (centres 1000 x 2^((k - 17) / 3): 19.7 Hz ... 10 kHz) from a Welch spectrum (Hann, ~0.34 s windows,
half overlap), each relative to the whole sound (20 Hz - 20 kHz): a profile is the sound's SHAPE, whatever its level.
Regions group bands: sub (< 45 Hz), bass (45-140), mud (140-450), low mid (450-700), presence (700 Hz-1.4 kHz), twang
(1.4-3.6 kHz), top (> 3.6 kHz). Loudness: BS.1770-4 (K-weighting, 400 ms blocks, gates); a mono buffer counts as played on
both sides. Pitch clarity (with notes): harmonics 2-6 against the fundamental in each note's first 0.4 s.

### Targets (`Targets.h`)
Per kind, each region's range and a band shape, from presets the owner approved, measured as Jung plays them
(`JungTool tone`: the preset's verse 1 + chorus 1, the bass on E, Out 9 alone). Electric: Meter Maid, Spector Funk, Tower
of Shower, Brand New Bag. Fretless: Flats Push, Pushy, Produce, Fretless Fusion, Jazzstep. Upright: Big Apple (one bass:
+-2.5 dB). A range = the references' span, 1.5 dB wider either side; the shape = their bands' mean. Every number and its
source is in `src/Targets.cpp`. To add a reference: measure it with `JungTool tone <preset> --targets`, add it there,
recompute the range and shape, run the tests (each kind's shape must be inside its ranges). `targetsAround (profile)` makes
a target from one sound ("sound like this one").

### Suggesting (`Suggest.h`) - the owner's rules (2026-12-06)
- **Mud** (the mud region above its range) -> a **LoMID cut** at the band holding the most excess energy, by the excess.
- **Too strong a low end** -> **LOW**: every region from the low mids up under its range together = the bass outweighs
  the rest -> a shelf at 120 Hz; too much sub -> a shelf at 60 Hz; one band 5 dB above both neighbours and the shape (a
  resonance) -> a bell there, at most -6 dB.
- **Too little presence or twang** (or poor pitch clarity) -> a **HiMID boost** where the most energy is missing.
- **The filter**: a low-pass under 5 kHz while the twang is low -> opened first; the top too strong (string noise, buzz)
  -> lowered, never so far that the twang leaves its range.
- A region within 1 dB of its range is left alone; cuts reach at most -9 dB, boosts +9 dB per band; the bands are
  predicted together (each change reshapes the whole) for up to 8 rounds. A band already in use for something else is
  replaced only with a note saying so. `refine` takes a new measurement with the proposal applied (a host that can play it
  again: Jung) and adjusts the gains only, the bands staying where they were placed: the prediction can't know a filter
  envelope or a compressor.
- A **synth bass** has no target (its sound is designed): Jung measures it and suggests nothing.

### Issues (`Issues.h`)
Shown with a treatment each (a later version may perform them): clipping (3+ samples at full scale), DC offset (> 0.5 %),
rumble (> -24 dB of the energy under about half the lowest note: a short, decaying note spreads a little energy below
itself on its own), mains hum (50 / 60 Hz and harmonics 12 dB over their surroundings in each silent stretch), noise
between notes (within 50 dB of the notes), uneven levels (the loudest tenth 9 dB over the quietest), notes more than 15
cents off, clicks at note ends (SampleCore's `endClick`), tails cut short (the last 3 ms within 15 dB of the note), left /
right correlation under 0.3. The note checks need SampleCore's analysis.

## Using it in a project (JUCE 9.0.6, CMake, Unix Makefiles)

1. After `add_subdirectory(JUCE)` and SampleCore:
   ```cmake
   set(TONECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/ToneCore")
   if(NOT EXISTS "${TONECORE_DIR}/include/ToneCore/ToneCore.h")
       message(FATAL_ERROR "ToneCore not found at ${TONECORE_DIR} (expected in DEV/Libs, next to the project)")
   endif()
   add_subdirectory("${TONECORE_DIR}" "${CMAKE_BINARY_DIR}/ToneCore")
   target_link_libraries(MyTarget PRIVATE ToneCore::ToneCore)
   ```
   An INTERFACE library (like SampleCore): its `.cpp` files compile into each target that links it. For a plug-in, link
   it to the shared-code target.
2. `#include <ToneCore/ToneCore.h>` (an audio engine: `<ToneCore/Eq.h>` only). **Do not copy the files into the project.**
3. Run ToneCore's tests and the project's own; add the project to "Dependents".

```cpp
auto profile = tonecore::measure (bassChannels, 48000.0);                       // or with notes, for pitch clarity
auto kind = tonecore::guessInstrument ("Bass Fretless Flats Extra");             // fretless
auto s = tonecore::suggest (profile, currentSettings, kind, 48000.0);            // s.after, s.reasons, s.notes
auto issues = tonecore::findIssues (audio, &samplecore::analyse (audio), kind);  // things the EQ can't fix
```

## Verifying
`tests/run_tests.sh` builds in `~/Builds/ToneCore` (JUCE: `$TONECORE_JUCE_DIR`, else Jung's or Chop's copy) and must print
`ALL TESTS PASSED`. Then every dependent's tests; for Jung, its golden bass and drum renders must stay identical
(`JUNG_TEST_CATEGORY=Golden`, see Jung's CLAUDE.md) whenever `Eq.h` changes.

## Rules
- Change it here, with its tests, version (`project()` in CMakeLists.txt, `tonecore::version`, this README) and
  CHANGELOG; never in a copy inside a project.
- **`Eq.h` is what Jung plays**: a change there changes the sound of every Jung song. Don't, unless the owner asks; then
  Jung's golden renders show exactly what changed.
- Targets come from basses the owner approved by ear: never tune them to make a test pass.
- One thread at a time; tell the owner when done.

## Dependents
- **Jung** (`DEV/Jung`, since 0.116.0): the bass voice's EQ and ladder; `Source/ToneCheck.*` (SUGGEST EQ, `JungTool tone`).
- **ToneDoctor** (`DEV/ToneDoctor`, since its 0.1.0): the desktop app for checking a recording before it is used (the EQ and ladder for playback, measuring, targets, suggestions, issues).
