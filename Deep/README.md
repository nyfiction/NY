# Deep

A bass shaper by NY, for the Mac (Audio Unit) and Windows (VST3): it follows every note of a bass line and gives it what
it lacks: fuller lows, smoother mids, even loudness. For bass guitar and other bass parts, sung ones included.
Downloads: https://github.com/nyfiction/deep-releases

## Layout

- `Source/Chain.*`: the sound, no framework: EffectsCore's Channel EQ, Deep Bass (the note-by-note part), Channel
  Compressor and Channel Limiter, in order, and Deep's starting settings.
- `Source/DeepPlugin.*`: the plug-in (MakeASound): parameters, state, presets as the host's programs.
- `Source/DeepEditor.*`: the panel (eacp, MeterViews, PresetViews): THE NOTE, SPECTRUM, BASS, TONE, LEVEL, the preset bar,
  the credits window (CreditsCard).
- `Source/KnobEffect.*`: what a knob does to the note being played, as a curve (what SPECTRUM lights while it is held).
- `Source/Presets.*`, `UserPresets.*`: the factory presets; the user's own, one small text file each.
- `Source/Help.*`: the help balloons' texts, and which have been seen.
- `Tools/`: `build.sh` (build outside the source tree and run `DeepTests`), `install_local.sh`, `validate.sh` (auval),
  `DeepLab` (a file through Deep's sound), `make_guide.sh`, `make_installer.sh`, `make_windows_installer.sh`,
  `ci_publish.sh`, `make_icon.py`.
- `Resources/deep-background.jpg`: the panel's worn metal (frame, plates, title strips) in one picture, 2 pixels a point,
  compiled into the plug-in by `cmake/EmbedFile.cmake`. It fits exactly one layout: when a section or a control moves, it is
  made again from `deep-background.json` (sizes in points) with NY's WornMetal tool, look `enamel`. Building needs only the picture.
- `docs/`: the Getting Started guide (printed to PDF by `make_guide.sh`), licences, icon.

## Building

macOS (Apple Silicon): `Tools/build.sh` builds the Audio Unit (and the VST3, as a check) and runs the tests. Windows:
`cmake -S Deep -B <build> -G Ninja` with clang-cl, target `Deep-VST3` (as `.github/workflows/deep.yml` does).

MIT licence, as the rest of this repository.
