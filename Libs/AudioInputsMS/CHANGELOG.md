# AudioInputsMS changelog

## 1.3.0 (2026-12-26)
The user's own recording format (for Wuv 1.4.0's Record window): `wantedRate` and `wantedBits` (16, 24, 32 = float),
read by `open`. On macOS a wanted rate switches the device itself (makeasound never does: it converts); a device that
refuses is recorded at the rate it runs at. Elsewhere the system converts. Also `ratesToOffer`, `deviceRate`,
`setDeviceRate`, and `chooseBits` in RecordSetup. Both 0 (the default) = exactly as before: Chop and Wuvi need no change.

## 1.2.0 (2026-12-12)
Builds on Windows (for Wuv's Windows version): the Core Audio questions (device names, input counts, the default input)
are answered from makeasound's own device list there (`src/CoreAudioInfo-Other.cpp`); channel names, transport, bit
depth and aggregates come back unknown, and the device list isn't watched live. macOS unchanged.

## 1.1.0 (2026-12-12)
Recorder: a tap of the input itself (`tapWritten`, `tapSample`, `readTap`: the last 32768 samples, one channel - the
mean of a pair), for Chop 2.18.0's spectrogram in the Record panel. Written by the audio thread in `process` (lock-free
atomics, nothing else changes: the meter, the waveform and the recording are as before), cleared on `open`. Additive:
Wuv needs no change.

## 1.0.0 (2026-12-09)
AudioInputs 1.0.1 (JUCE) remade on makeasound for Wuv 0.36.0 (the owner: shared libraries get versions that fit the
new, makeasound scheme; Chop keeps AudioInputs). InputDetect and RecordSetup: the same code with std::string /
std::filesystem / std::chrono instead of JUCE's types. Recorder: makeasound's DeviceManager (input only; a pair must be
two neighbouring channels in order) and WavWriter on a writer thread fed through a 4 s ring (was JUCE's
ThreadedWriter); channel names, bit depth, transport types, aggregates and the device-list listener from Core Audio
directly. InputScanner: one makeasound DeviceManager per device. Own tests (tests/AudioInputsMSTests.cpp), including a
1 s recording from Zoom's silent virtual input.
