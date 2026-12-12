# Mug Synth

A polyphonic, analog-style synthesizer: an Audio Unit instrument plug-in for the Mac (Apple Silicon). Every note
plays through two complete sound chains, one for the left side and one for the right, which can stay identical or
drift apart for wide, living sounds. Three stackable oscillators, a Moog-style ladder filter (plain or "vintage",
oversampled) and a brighter 2-pole filter, a modulation matrix, velocity, per-key aftertouch (poly and MPE), the
sustain pedal, a ribbon controller, chorus, ping-pong delay and a hall reverb, 32 voices and 71 factory presets.

**Downloads** (installer, Getting Started guide): https://github.com/nyfiction/mugsynth-releases/releases

![The Mug Synth window](https://raw.githubusercontent.com/nyfiction/mugsynth-releases/main/screenshot.png)

## Building

Requirements: macOS 12 or later on Apple Silicon, Xcode's command-line tools, CMake 3.22 or later, and Google Chrome
(only to print the guide to PDF for the installer).

```bash
"Mug Synth/Tools/build.sh" --test     # configure, build, run the test tool
"Mug Synth/Tools/install_local.sh"    # copy the plug-in into ~/Library/Audio/Plug-Ins/Components
"Mug Synth/Tools/validate.sh"         # Apple's auval, strict
"Mug Synth/Tools/make_installer.sh" <folder>   # the installer zip (.pkg, READ ME, guide, licences)
```

The build folder is `~/Library/Caches/NY Builds/Mug Synth` (set `MUG_BUILD_DIR` to change it). The project finds
its libraries next to it, in `../Libs`: **EffectsCore** (filters, stereo effects) and **PerKeyPressure** (per-key
aftertouch). **MakeASound**, Eyal Amir's audio plug-in library, comes from `../Libs/makeasound` when there is a clone
there, otherwise the build fetches the commit pinned in `CMakeLists.txt`.

## Layout

| Path | What it holds |
|---|---|
| `Source/ParamSpecs.h`, `Parameters.h` | every parameter once; the modulation matrix tables; the per-block settings |
| `Source/DSP.h`, `Voice.h` | oscillators, LFOs, envelopes; a voice and its two chains |
| `Source/Polyphony.h`, `Engine.h` | voice choice, MIDI (notes, pedal, wheels, pressure); the whole engine |
| `Source/Presets.h` | the factory presets (only the values that differ from the defaults) |
| `Source/StereoFX.h` | width, chorus, delay and hall, on EffectsCore |
| `Source/MS/` | the plug-in (state, presets, old songs) and its panel |
| `Source/Web/`, `Web/` | the browser version (Emscripten) |
| `Tools/` | build, test tool (`MugSynthTool`), installer, guide, publishing |
| `docs/guide/` | the Getting Started guide (HTML, printed to PDF) |
| `docs/release-notes/` | the notes of each version |

## Releases

A tag `mug-v<version>` (the version in `CMakeLists.txt`) makes GitHub build, test and publish that version on the
downloads page (`.github/workflows/mug.yml`).

## Credits

Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his libraries eacp, Miro, EADataStructures, ESIMD and
ResEmbed (MIT); Apple's AudioUnitSDK (Apache License 2.0); NY's EffectsCore and PerKeyPressure. MIT licence (see the
repository's LICENSE).
