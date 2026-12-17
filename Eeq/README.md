# Eeq

A resonance EQ by NY, for the Mac (Audio Unit) and Windows (VST3): it does the EQ sweeping for you. LEARN listens to
the sound, finds the frequencies that ring, whistle, box or muddy it (ResonanceScan), and sets up to twelve narrow
bands on them (EffectsCore's Resonance EQ), each Static or Dynamic, with a high-pass and a low-pass filter before them.
LEARN ALL sets every Eeq in a song at once (InstanceLink). Downloads: https://github.com/nyfiction/eeq-releases

## Layout

- `Source/EeqPlugin.*`: the plug-in (MakeASound): parameters, state, Learn's results applied with host gestures.
- `Source/Learn.*`: LEARN: the audio thread hands blocks to a tap, a worker thread feeds ResonanceScan and decides
  when it has learned enough.
- `Source/LearnAll.*`: LEARN ALL: every Eeq in the process on one InstanceLink bus.
- `Source/EeqEditor.*`: the panel (eacp): FILTERS, the RESONANCES graph (MeterViews), LEARN, the BANDS row, MAIN.
- `Tools/`: `build.sh` (build outside the source tree and run `EeqTests`), `install_local.sh`, `validate.sh` (auval),
  `EeqLab` (LEARN on a file and render it), `make_installer.sh`, `make_guide.sh`, `make_windows_installer.sh`,
  `ci_publish.sh`, `make_icon.py`.
- `docs/`: the Getting Started guide (printed to PDF by `make_guide.sh`), release notes, licences, icon.

## Building

macOS (Apple Silicon): `Tools/build.sh` builds the Audio Unit (and the VST3, as a check) and runs the tests. Windows:
`cmake -S Eeq -B <build> -G Ninja` with clang-cl, target `Eeq-VST3` (as `.github/workflows/eeq.yml` does).

MIT licence, as the rest of this repository.
