# NY

The NY audio apps and the libraries they share, in one place. Each app has its own downloads page.

| App | What it is | Downloads |
|---|---|---|
| **Wuv** ([Wuv/](Wuv)) | An audio file editor for voice and music (macOS, Windows) | [nyfiction/wuv-releases](https://github.com/nyfiction/wuv-releases/releases) |

## Libraries

| Library | What it does |
|---|---|
| [Libs/EffectsCore](Libs/EffectsCore) | Audio effects with live preview, plain C++20 |
| [Libs/AudioInputsMS](Libs/AudioInputsMS) | Recording and finding the input in use, on makeasound |
| [Libs/lame](Libs/lame), [Libs/flac](Libs/flac), [Libs/signalsmith](Libs/signalsmith) | Third-party: MP3 encoding, FLAC, pitch and time (upstream source, unchanged) |

Sound devices, windows and plug-in hosting come from [makeasound](https://github.com/eyalamirmusic/makeasound) by
Eyal Amir, which the build fetches.

## Building

Each app builds with CMake from its own folder; see its README. The apps find the libraries at `../Libs`.
GitHub Actions (`.github/workflows`) build and test every app on each change; a tag `<app>-v<version>` (for
example `wuv-v1.0.27`) also publishes that app's installers on its downloads page.

## Licence

MIT (see [LICENSE](LICENSE)); the third-party libraries keep their own licences.
