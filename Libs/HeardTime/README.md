# HeardTime

A plug-in panel's meters and graphs move with the sound as it is **heard**, not as it is processed.

**Why they were early.** A music app processes audio ahead of time. Measured in Logic at 48 kHz (blocks of 1024, a device
buffer of 512; the plug-in's blocks matched against a time-stamped recording of the system's output, 2026-12-20): the
sound leaves the device 54 ms after the plug-in has it: two blocks, the device's buffer, its latency. Tracks, buses and
the main output alike.

**Why it is worked out, not asked for.** Audio Units have a property for this, `kAudioUnitProperty_PresentationLatency`
(VST3: `IAudioPresentationLatency`), set by the host. Logic does set it, but to the device's part only: 11.1 ms in the
case above, where the sound took 54 ms; its own two blocks (43 ms) are left out. makeasound does not take the property
either; the device's part read here from the system is the same number. Logic's render time stamps carry no host time.

**Use**

- Audio thread, once per process call: `clock.rendered (frames);` (a `ny::HeardClock`; the host's whole block).
- The panel's timer: read **every** live value once into a struct, then draw what
  `delay.push (now, clock.ticksToWait (sampleRate, tickSeconds))` returns (a `ny::HeardDelay<Readings>`). Values that
  clear when read (peaks, lowest gains) are still read every tick.
- A panel driven by hand (tests, pictures) passes 0 ticks.

In Logic, GarageBand and MainStage, and wherever blocks are larger than the device's buffer: two blocks and the device.
Elsewhere: the device only. Windows: one block is assumed. The wait is whole ticks, so right within about half a tick
(17 ms at 30 Hz). A host's delay compensation for other, slower tracks is not known to a plug-in and not covered. The
sound and its latency are never touched.

Test: configure this folder on its own (outside Google Drive), build and run `HeardTimeTests`.
