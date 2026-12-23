# NY

The NY audio apps and the libraries they share, in one place. Each app has its own downloads page.

| App | What it is | Downloads |
|---|---|---|
| **Wuv** ([Wuv/](Wuv)) | An audio file editor for voice and music (macOS, Windows) | [nyfiction/wuv-releases](https://github.com/nyfiction/wuv-releases/releases) |
| **Chop** ([Chop/](Chop)) | A sampler that makes its own samples: record or drop in a file, it finds and cuts every note (app and Audio Unit for macOS, VST3 for Windows) | [nyfiction/chop-releases](https://github.com/nyfiction/chop-releases/releases) |
| **Mug Synth** ([Mug Synth/](Mug%20Synth)) | A stereo, dual-chain analog-style synthesizer: every note plays through a left and a right sound chain (Audio Unit for macOS, VST3 for Windows) | [nyfiction/mugsynth-releases](https://github.com/nyfiction/mugsynth-releases/releases) |
| **Jung** ([Jung/](Jung)) | A drum machine and bass player for jungle and drum & bass: hold a key and a whole groove plays, locked to the host's bar (Audio Unit for macOS, VST3 for Windows) | [nyfiction/jung-releases](https://github.com/nyfiction/jung-releases/releases) |
| **Ox** and **OxLite** ([Ox/](Ox)) | A channel strip: filters, gate, equaliser, compressor, drive and limiter with live displays and a three-fader QUICK mode; OxLite is the QUICK panel alone, with meters (Audio Units for macOS, VST3 for Windows) | [nyfiction/ox-releases](https://github.com/nyfiction/ox-releases/releases) |
| **Eeq** ([Eeq/](Eeq)) | A resonance EQ: it listens, finds the frequencies that ring or stick out, and turns them down (Audio Unit for macOS, VST3 for Windows) | [nyfiction/eeq-releases](https://github.com/nyfiction/eeq-releases/releases) |
| **Deep** ([Deep/](Deep)) | A bass shaper: follows every note of a bass line and gives it fuller lows, smoother mids and even loudness (Audio Unit for macOS, VST3 for Windows) | [nyfiction/deep-releases](https://github.com/nyfiction/deep-releases/releases) |
| **DeepFuzz** ([DeepFuzz/](DeepFuzz)) | A live synth fuzz for bass guitar: your clean low end, a synth that follows your notes, and a fuzz, with no added delay (Audio Unit for macOS, VST3 for Windows) | [nyfiction/deepfuzz-releases](https://github.com/nyfiction/deepfuzz-releases/releases) |
| **DeepMorph** ([DeepMorph/](DeepMorph)) | A live wave changer for single-note sounds (bass, guitar, wind, voice): it redraws every cycle of the sound as another wave, also an octave down (Audio Unit for macOS, VST3 for Windows) | [nyfiction/deepmorph-releases](https://github.com/nyfiction/deepmorph-releases/releases) |
| **Wuvi** ([Wuvi/](Wuvi)) | A video and sound recorder made of shots: screens, windows, cameras and titles on each shot, every shot recorded to its own file at the same time (macOS) | [nyfiction/wuvi-releases](https://github.com/nyfiction/wuvi-releases/releases) |
| **NirPic** ([NirPic/](NirPic)) | A small app for preparing pictures: resizes, rotates, crops, renames and numbers photos in batches, and turns Photoshop files into PNG, plus an Illustrator file when they hold vector layers (macOS) | [nyfiction/nirpic-releases](https://github.com/nyfiction/nirpic-releases/releases) |

## Libraries

| Library | What it does |
|---|---|
| [Libs/EffectsCore](Libs/EffectsCore) | Audio effects with live preview, plain C++20 |
| [Libs/AudioInputsMS](Libs/AudioInputsMS) | Recording and finding the input in use, on makeasound |
| [Libs/SampleCore](Libs/SampleCore) | Finding, measuring and cutting the notes in a recording; zone files |
| [Libs/SamplePlay](Libs/SamplePlay) | Instruments that play recorded samples (general, bass, drums) |
| [Libs/PerKeyPressure](Libs/PerKeyPressure) | Per-key pressure (poly aftertouch and MPE) routing |
| [Libs/ToneCore](Libs/ToneCore) | Bass tone: the EQ and filter Jung plays, measuring a bass against targets, EQ suggestions |
| [Libs/MeterViews](Libs/MeterViews) | Live displays for audio panels: EQ graph with spectrum, compressor curve, meters, gate, loudness, phase |
| [Libs/lame](Libs/lame), [Libs/flac](Libs/flac), [Libs/signalsmith](Libs/signalsmith) | Third-party: MP3 encoding, FLAC, pitch and time (upstream source, unchanged) |

Sound devices, windows and plug-in hosting come from [makeasound](https://github.com/eyalamirmusic/makeasound) by
Eyal Amir, which the build fetches.

## Building

Each app builds with CMake from its own folder; see its README. The apps find the libraries at `../Libs`.
GitHub Actions (`.github/workflows`) build and test every app on each change; a tag `<app>-v<version>` (for
example `wuv-v1.0.27`) also publishes that app's installers on its downloads page.

## Licence

The NY code in this repository (the apps and the NY libraries in Libs/) is under the MIT licence: see
[LICENSE](LICENSE). The third-party libraries in Libs/ keep their own licences: LAME (Libs/lame, LGPL), FLAC (Libs/flac,
libFLAC under Xiph's BSD licence) and Signalsmith Stretch / Linear (Libs/signalsmith, MIT). makeasound (Eyal Amir, MIT)
is fetched by the build from https://github.com/eyalamirmusic/makeasound.

All product and company names are trademarks of their owners. They are named only to say what the apps work with; NY isn't
affiliated with those companies or endorsed by them.
