# AudioInputsMS

Choosing and recording audio inputs on macOS, on **makeasound** (Eyal Amir, MIT) - no JUCE. The makeasound version of
`DEV/Libs/AudioInputs` (JUCE), made 2026-12-09 when Wuv started moving from JUCE to makeasound (the owner: shared
libraries get versions that fit the new scheme). **Wuv** (0.36.0 on) and **Chop** (1.1.0 on) use this one; AudioInputs (JUCE) is no longer used by either.

Same behaviour and the owner's rules, unchanged (Chop's CLAUDE.md 0.11.0, 0.12.0, 0.50.0 - 0.50.3 explain them):

- **InputDetect** (no devices): Auto Detect's listening - every input heard at once; "heard" after ~150 ms of sound
  15 dB over its own floor (or loud and moving); the LOUDEST clear signal wins (-45 dBFS or more); stereo only as
  1+2, 3+4...; `skippedInputs` (inputs never chosen on a device); `isAudioInterface`.
- **RecordSetup** (no devices): `channelOptions`, `findOption`, `channelsText` / `channelsFrom`, `chooseFormat`
  (48 kHz / 24-bit), `formatText`, `recordingName`, `safeName`, `uniqueFile`.
- **Recorder**: one input device (makeasound's DeviceManager, input only): peaks, a 10 s min / max ring for a rolling
  waveform, writing 1-2 channels to a WAV (makeasound's WavWriter) on a writer thread through a 4 s ring (the audio
  thread never waits for the disk), `dropouts`; device list changes, connections / audio interfaces / default input /
  skipped inputs (also inside aggregates), channel names and bit depth from Core Audio. `keepDeviceSettings`.
- **InputScanner**: opens every interface with all its inputs at the rate it already runs at, one DeviceManager each,
  feeding a ChannelDetector each; `best()`.

Differences from AudioInputs: plain C++ types (`std::string`, `std::vector<std::string>`, `std::filesystem::path`,
`std::chrono::system_clock::time_point`); a stereo pair must be two neighbouring channels in order (it always was);
namespace `audioinputs` with an inline namespace `ms`, so the two libraries' symbols never clash.

Build: needs makeasound added first (its `MakeASound::Devices` and `MakeASound::Files`). Tests:
`AudioInputsMSTests` (31 checks; records 1 s from Zoom's silent virtual input when it is there - no microphone).
