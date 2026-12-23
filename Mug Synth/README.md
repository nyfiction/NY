# Mug Synth

A polyphonic, analog-style synthesizer: an Audio Unit instrument plug-in for the Mac (Apple Silicon) and a VST3
instrument plug-in for Windows (x64 and Arm64). Every note
plays through two complete sound chains, one for the left side and one for the right, which can stay identical or
drift apart for wide, living sounds. Three stackable oscillators, a ladder filter (plain or "vintage",
oversampled) and a brighter 2-pole filter, a modulation matrix, velocity, per-key aftertouch (poly and MPE), the
sustain pedal, a ribbon controller, chorus, ping-pong delay and a hall reverb, 32 voices and 73 factory presets.

**Downloads** (installer, Getting Started guide): https://github.com/nyfiction/mugsynth-releases/releases

![The Mug Synth window](https://raw.githubusercontent.com/nyfiction/mugsynth-releases/main/screenshot.png)

## Building

Requirements: macOS 12 or later on Apple Silicon, Xcode's command-line tools, CMake 3.22 or later, and Google Chrome
(only to print the guide to PDF for the installer).

```bash
"Mug Synth/Tools/build.sh" --test     # configure, build, run the test tool
"Mug Synth/Tools/install_local.sh"    # copy the plug-in into ~/Library/Audio/Plug-Ins/Components
"Mug Synth/Tools/validate.sh"         # Apple's auval, strict
"Mug Synth/Tools/make_installer.sh" <folder>   # the signed installer .pkg (plug-in, guide, read-me, licences)
```

**Windows** (the VST3): built by GitHub (`.github/workflows/mug.yml`) with Visual Studio's clang-cl and Ninja:

```bash
cmake -S "Mug Synth" -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build build --target MugSynth-VST3 MugSynthTool    # build/VST3/Mug Synth.vst3, and the test tool
```

`Tools/make_windows_installer.sh` merges an x64 and an Arm64 build into one bundle and makes the Inno Setup installer,
which carries Microsoft's own Visual C++ Redistributable and runs it when the PC needs it. GitHub installs, loads and
uninstalls it on x64 and Arm64 on every push.
On a Mac, `-DMUG_VST3=ON` adds a VST3 to the build (a check; only the Audio Unit ships for macOS).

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

A tag `mug-v<version>` (the version in `CMakeLists.txt`) releases that version: `.github/mac_release.sh mug` builds and
tests the tag on a Mac and makes the signed Mac installer, then GitHub builds the Windows installer and publishes both
on the downloads page (`.github/workflows/mug.yml`).

## Credits

Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his libraries eacp, Miro, EADataStructures, ESIMD and
ResEmbed (MIT); Apple's AudioUnitSDK (Apache License 2.0); Steinberg's VST 3 SDK (MIT); NY's EffectsCore and
PerKeyPressure. VST is a trademark of Steinberg Media Technologies GmbH. MIT licence (see the
repository's LICENSE).
