# DeepMorph

A live cycle shaper by NY, for the Mac (Audio Unit) and Windows (VST3): every cycle of a sound is drawn again in another shape as it comes in,
also an octave lower, with no added delay. For any instrument that plays one note at a time, and for the voice. One of the Deep family.

## Layout

- The sound is EffectsCore's Cycle Shaper (`Libs/EffectsCore`, `EffectsCore/CycleShaper.h`).
- `Source/DeepMorphPlugin.*`: the plug-in (MakeASound): parameters, state, presets as the host's programs.
- `Source/DeepMorphEditor.*`: the panel (eacp, MeterViews, PresetViews). `Source/ResultShape.h`: the wave drawn on the OCTAVE DOWN button.
- `Source/Presets.*`, `UserPresets.*`: the factory presets; the user's own, one small text file each.
- `Source/Help.*`: the help balloons' texts, and which have been seen.
- `Tools/`: `build.sh` (builds outside the source tree and runs `SoundTests` and `DeepMorphTests`), `install_local.sh`, `validate.sh` (auval),
  `DeepMorphLab` (a file through the sound; how loud each preset is), `make_guide.sh`, `make_installer.sh`, `make_windows_installer.sh`,
  `ci_publish.sh`, `make_icon.py`.
- `docs/`: the Getting Started guide (printed to PDF by `make_guide.sh`), licences, icon, release notes.

## How it works

- The length of a cycle is the shift at which the last cycles repeat; it is looked for again at every cycle. No cycles (an s, breath, silence): the sound passes
  round the shaper, at the CONSONANTS level.
- Two voices, each with its own shape, can be drawn from the same cycles, the second up to a quarter of a cycle earlier or later (PHASE), mixed by BALANCE.
- An LFO, started afresh by every note, moves their widths and the phase; each cycle takes its value as it begins.
- Each cycle is drawn at a length known beforehand, so nothing waits: no latency. Jumps are band-limited steps.
- A stereo track is found and drawn from both sides together; the dry part of MIX stays stereo. Sides in exactly opposite phase cancel.

## Building

macOS (Apple Silicon): `Tools/build.sh` builds the Audio Unit (and the VST3, as a check) and runs the tests. Windows:
`cmake -S DeepMorph -B <build> -G Ninja` with clang-cl, target `DeepMorph-VST3` (as `.github/workflows/deepmorph.yml` does).

MIT licence, as the rest of this repository.
