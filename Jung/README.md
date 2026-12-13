# Jung

A drum machine and bass player for jungle, drum & bass and their relatives, as an Audio Unit instrument (macOS,
Apple Silicon) and a VST3 instrument (Windows x64 and Arm64, since 1.3.0). Eight drum voices (each a sample or a synthesized sound) and a bass voice; a MIDI key launches a whole
pattern, bar-aligned and in sync with the host. Downloads: https://github.com/nyfiction/jung-releases/releases

## Building

Needs Xcode's command-line tools and CMake. From this folder:

```bash
Tools/build.sh            # configure and build (outside the source folder), then run the tests
Tools/install_local.sh    # copy the plug-in to ~/Library/Audio/Plug-Ins/Components
Tools/make_installer.sh   # the installer zip (factory samples included)
```

The build folder is `~/Library/Caches/NY Builds/Jung` (`JUNG_BUILD_DIR` changes it). The Windows VST3 is built by the
GitHub pipeline (`.github/workflows/jung.yml`: clang-cl and Ninja on GitHub's x64 and Arm64 Windows machines, then an
Inno Setup installer, `Tools/make_windows_installer.sh`). On the Mac, `-DJUNG_VST3=ON` builds the VST3 too, as a check,
and `JungFormatCheck <Jung.vst3>` plays it and the installed Audio Unit the same way and compares every sample. Jung uses the NY libraries in
`../Libs` (SampleCore, SamplePlay, PerKeyPressure, ToneCore) and [makeasound](https://github.com/eyalamirmusic/makeasound)
(a local clone in `../Libs/makeasound`, else the build fetches the pinned commit).

## Samples

Jung's factory sounds are made by `JungTool factory-library` from Jung's own engine plus sample sources in
`Content/Imported`. Those sources are not in this repository (they include private recordings and one-shots from
commercial libraries); without them the factory library falls back to synthesized sounds and some tests can't run.
The GitHub pipeline (`.github/workflows/jung.yml`) fetches them from a private repository.

## Licence

MIT (see the repository's LICENSE). `docs/licenses.txt` lists the third-party code Jung ships with.
