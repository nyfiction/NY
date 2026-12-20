# HeardTime

A plug-in panel's meters and graphs move with the sound as it is **heard**, not as it is processed.

**Why they were early** (measured in Logic, 48 kHz, blocks of 1024, a device buffer of 512; the plug-in's blocks matched
against a time-stamped recording of the system's output, 2026-12-20)

| | the host's figure | heard after |
|---|---|---|
| a song with no slow plug-ins | 11 ms | 54 ms |
| a song with one slow plug-in somewhere | 302 ms | 352 ms |

1. **Delay compensation**: the host holds every track back to line it up with those whose plug-ins are slower. By far the
   larger part in real songs. Only the host knows it.
2. **The device's** buffer and latency.
3. **The host's own blocks**: Logic is two ahead (43 ms here).

The host tells an Audio Unit 1 and 2: `kAudioUnitProperty_PresentationLatency`. Logic leaves out 3. makeasound refuses the
property, so `heardtime_accept_host_latency()` (cmake/HostLatency.cmake) builds its AU adapter from a patched copy in the
build folder. Wait = the host's figure (at least the device's) + two blocks.

**Use (1.1.0)**

- CMake, after makeasound: `add_subdirectory` this, link `HeardTime`, call `heardtime_accept_host_latency()`.
- The plug-in class is also a `ny::HostLatencyTarget`: `hostLatency (s)` -> `clock.hostSays (s)`.
- Audio thread, once per process call: `clock.rendered (frames);` (a `ny::HeardClock`; the host's whole block).
- The panel's timer: read **every** live value once into a struct with `void absorb (const Struct& before)` (peaks: the
  higher, gains: the lower), then draw what `delay.push (now, clock.secondsToWait (sampleRate, tickSeconds))` returns (a
  `ny::HeardDelay<Struct>`). Values that clear when read are still read every tick. The wait is in real time, so an
  uneven timer does not shift it.
- A panel driven by hand (tests, pictures) passes 0.0.

1.0.0's `ticksToWait` and `push (now, int ticks)` still work as they did: they cover the blocks and the device, **not
delay compensation**, so in a real song they are far too short.

**VST3 (1.2.0)**: the same call also answers `IAudioPresentationLatency` (samples, main output) through a small object of
its own; the plug-in gets `hostLatencySamples (n)` -> `clock.hostSaysSamples (n)`. Optional for a host, and 0 means
unknown: a host that never calls it, or says 0, leaves the wait as before (the device's buffer, or one block on Windows).
Checked with a test host on the Mac (answered, one identity, released cleanly) and Steinberg's validator; **not checked
in a Windows music app**: which ones call it is not documented. REAPER's anticipative FX renders ahead without telling
plug-ins; turning it off for a track brings its displays back in time. The sound
and its latency are never touched.

Test: configure this folder on its own (outside Google Drive), build and run `HeardTimeTests`.
