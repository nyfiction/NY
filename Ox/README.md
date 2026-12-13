# Ox and OxLite

**Ox** is a channel strip: an Audio Unit effect for the Mac (Apple Silicon) and a VST3 effect for Windows (0.11.0). Input trim and polarity, high- and
low-pass filters, a gate, a four-band equaliser with a live before / after spectrum, a compressor, drive (tube, iron,
tape), a limiter and the output (width, level), with the compressor before or after the equaliser. A three-fader
QUICK mode (GATE, COMP, GAIN for voice, guitars, bass, drums or a whole mix) sets the gate, compressor and limiter in one move,
and turning it off brings your own settings back. Over 40 factory presets, and your own.

**OxLite** is a second plug-in built from the same code: all of Ox's sound, behind only the QUICK panel, with level
and gain-reduction meters, a TONE display (the spectrum with the tone curve's points to drag), DRIVE, and gate,
compressor, loudness and phase displays. Its presets are made for the five sources. Both use the same parameters, so presets saved in one open in the other.

**Downloads** (one installer for both, Getting Started guides): https://github.com/nyfiction/ox-releases/releases

![Ox and OxLite](https://raw.githubusercontent.com/nyfiction/ox-releases/main/screenshot.png)

## Building

Requirements: macOS 12 or later on Apple Silicon, Xcode's command-line tools, CMake 3.22 or later, and Google Chrome
(only to print the guides to PDF for the installers). The Windows VST3s are built on GitHub's Windows machines
(`.github/workflows/ox.yml`: clang-cl, Ninja, Inno Setup for the installer, `Tools/make_windows_installer.sh`,
`Tools/ox.iss`); `-DOX_VST3=ON` builds the VST3s on the Mac too, as a check.

```bash
Ox/Tools/build.sh                     # configure, build both plug-ins, run the tests
Ox/Tools/install_local.sh             # copy both into ~/Library/Audio/Plug-Ins/Components
Ox/Tools/validate.sh                  # Apple's auval, strict, and the bus layouts
Ox/Tools/make_installer.sh <folder>   # the installer zip: one .pkg for both plug-ins, READ ME, both guides, licences
```

The build folder is `~/Library/Caches/NY Builds/Ox` (set `OX_BUILD_DIR` to change it). The project finds its
libraries next to it, in `../Libs`: **EffectsCore** (every sound Ox makes) and **MeterViews** (the live displays).
**MakeASound**, Eyal Amir's audio plug-in library, comes from `../Libs/makeasound` when there is a clone there,
otherwise the build fetches the commit pinned in `CMakeLists.txt`.

## Layout

| Path | What it holds |
|---|---|
| `Source/Strip.*` | the sound: input, filters, gate, EQ, compressor, drive, limiter, output (on EffectsCore) |
| `Source/Quick.*` | QUICK mode: three faders and a source turned into gate, compressor and limiter settings |
| `Source/Presets.*`, `UserPresets.*` | the factory presets (Ox's and OxLite's) and the user's preset files |
| `Source/OxPlugin.*` | the Audio Unit: parameters, buses, latency, presets (`OX_LITE` builds OxLite) |
| `Source/OxEditor.*` | both panels, drawn on eacp with MeterViews |
| `Tools/` | build, tests (`OxTests`), a render / measure workbench (`OxLab`), installer, guides, publishing |
| `docs/guide/` | the Getting Started guides (HTML, printed to PDF) |
| `docs/release-notes/` | the notes of each version |

## Releases

A tag `ox-v<version>` (the version in `CMakeLists.txt`) makes GitHub build, test and publish that version of both
plug-ins on the downloads page (`.github/workflows/ox.yml`).

## Credits

Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his libraries eacp, Miro, EADataStructures, ESIMD and
ResEmbed (MIT); Apple's AudioUnitSDK (Apache License 2.0); NY's EffectsCore and MeterViews. MIT licence (see the
repository's LICENSE).
