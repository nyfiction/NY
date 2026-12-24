# DeepFuzz

A live synth fuzz for bass guitar by NY, for the Mac (Audio Unit) and Windows (VST3): your clean low end, a synth that follows your
notes in step with the string, and a fuzz, mixed as you like, with an envelope filter (ADSR, and TOUCH to follow the playing) on the fuzz or on everything, and no added delay. One of the Deep family of bass plug-ins.

## Layout

- The sound is EffectsCore's Bass Fuzz (`Libs/EffectsCore`, `EffectsCore/BassFuzz.h`); `Source/FuzEngine.h` names it here.
- `Source/FuzPlugin.*`: the plug-in (MakeASound): parameters, state, presets as the host's programs. (Its Audio Unit code is `Fuz1`.)
- `Source/FuzEditor.*`: the panel (eacp, MeterViews, PresetViews): STRING, the CLEAN, SYNTH and FUZZ lanes, OUTPUT over FILTER (the envelope filter).
- `Source/TwoNotes.h`: one note or two? For the note display only.
- `Source/Presets.*`, `UserPresets.*`: the factory presets; the user's own, one small text file each.
- `Source/Help.*`: the help balloons' texts, and which have been seen.
- `Tools/`: `build.sh` (build outside the source tree and run `FuzTests`), `install_local.sh`, `validate.sh` (auval), `FuzLab` (a file
  through the sound; fitting a sound to another), `FuzLine` (a line played from recorded single notes), `make_guide.sh`,
  `make_installer.sh`, `make_windows_installer.sh`, `ci_publish.sh`, `make_icon.py`.
- `docs/`: the Getting Started guide (printed to PDF by `make_guide.sh`), licences, icon, panel mockups.

## Tuning tips

- A note is known after about two of its periods (a low E: 65 ms). Until then the synth layer is the string's own waveform, squared off.
- The synth follows one note at a time; two notes at once are for the clean and fuzz layers.
- From one bass to another, the clean layer's TOP is what changes most.

## Building

macOS (Apple Silicon): `Tools/build.sh` builds the Audio Unit (and the VST3, as a check) and runs the tests. Windows:
`cmake -S DeepFuzz -B <build> -G Ninja` with clang-cl, target `DeepFuzz-VST3` (as `.github/workflows/deepfuzz.yml` does).

MIT licence, as the rest of this repository.
