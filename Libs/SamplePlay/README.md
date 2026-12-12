# SamplePlay

How the notes of recorded samples are **played**: instruments that take note events (from MIDI or from code) and
render a sample's zones into the channels they are given, at the host's rate. Built for Sample Cutter (app and AU) and
for Jung later. Plain C++ (no JUCE, no memory allocation on the audio thread); small header-only adapters for JUCE and
SampleCore.

**If you are an AI assistant asked to work on SamplePlay or to use it in a project, read this whole file first, then
`DEV/Chop/docs/SamplePlay - design.md` (the owner's decisions and the plan).**

- Version: **1.17.0** (2026-12-05). See `CHANGELOG.md`.
- Owner: the user (NY). Dependents: see the end.
- Location: `Libs/SamplePlay` in the NY repository (https://github.com/nyfiction/NY, MIT). Projects reference
  it by a path relative to their own folder (`../Libs/SamplePlay`), never an absolute path.
- **Only one thread (session) changes SamplePlay at a time.**

## The rules (the owner's decisions, 2026-12-02)
1. **Only how notes are played.** Picking the zone, reading it (interpolation; pitch: speed or keep length, and later
   glide / bend / vibrato), the amp envelope and velocity curve, start ramps, crossfades between notes, end fades,
   loops. Never Jung's pattern management (Grooves, sequencer, kits, routing, parameters, sample loading, UI): what a
   sequencer decides arrives as inputs with each note.
2. **No processing inside the library** except pitch: no filters, drive, EQ, compression, ducking, level or pan. The
   caller (Jung, Sample Cutter) does that on an instrument's output.
3. **Instruments, one per kind of instrument**, each keeping its exact behaviour: General (Sample Cutter's), Bass
   (Jung's bass voice, sample mode; next), Drum (one Jung drum voice; later). Separate note-decision rules per
   instrument (`Pick.h`); they share the turn hash.
4. **Nothing silently changes how a dependent sounds.** A change that does must be decided by the owner and written in
   the changelog; tests compare against verbatim copies / renders of the original behaviour.
5. Multiple outputs: instruments render into whatever channel pointers they get and hold no global or static state.

## Contents

| Path | What |
|---|---|
| `include/SamplePlay/SamplePlay.h` | everything below but the adapters, and `sampleplay::version` |
| `Zones.h` | `ZoneSetView` (a non-owning view of a sample's zones: channels, frames, rate, starts, roots, tags, chord intervals, note indices), `LoopPoints`, `PreparedZones` (+ loops, periods, the owner kept alive), `prepare` |
| `Loops.h` | `findLoop`, `zonePeriod` (loop points: after the attack, the end matched to the start, the level-holding gain) |
| `Pick.h` | `turnIndex` (equal zones in turn), `pick::byKind` (the general instrument's rule; missing 2 octaves away), `pick::jungBass` (Jung's bass rule, unchanged) |
| `GeneralInstrument.h` | the general instrument (kind, octave, speed / keep length, single / loop, polyphony 1-16, host rate, 1 / 2+ channels) |
| `BassInstrument.h` | the bass instrument: Jung's bass voice (Jung 0.100.0), sample mode, without its processing; one channel out |
| `BassSample.h` | `BassSample` (Jung's SampleData's shape, channels not owned, optional `playingHits`), `Timeline`, `LfoShape`, Jung's LFO and envelope coefficients |
| `DrumInstrument.h` | the drum instrument: ONE of Jung's drum voices (DrumVoice + SamplePlayer, Jung 0.100.0), sample mode, without its processing; stereo out; `TickListener` hands the caller each control tick's modulation (cutoff, level, pan) for its processing |
| `Modulation.h` | Jung's modulation matrix (`ModSource`, `ModDest`, `ModSlot`, `mod::evaluate`, `mod::Sources`, envelope, random) |
| `ZoneKinds.h` | Jung's zone kinds (`zonekind::`, `heldTags`) |
| `Sinc.h` | 1.21.0: band-limited reading (a windowed sinc, its cutoff following the reading speed): every instrument's reader, on by default (`bandLimited` false = the old Hermite) |
| `RegionPlayer.h` | plays a stretch of a recording as it is (Sample Cutter's note preview), at the host rate |
| `FromSampleCore.h` | `prepareZones (ZoneSet)`, `bassSampleOf (zone file ZoneSet, held choice)`, `recordingOf (Audio)`: SampleCore -> SamplePlay, no copying of audio |
| `JuceMidi.h` | `render (instrument, AudioBuffer, start, num, MidiBuffer)` |
| `MakeASoundMidi.h` | 1.19.0: `render (instrument, out, numOut, start, num, events)` from makeasound's MIDI events (the same NoteEvents as JuceMidi) |
| `tests/` | `SamplePlayTests.cpp`, `run_tests.sh` (must print `ALL TESTS PASSED`); `tests/reference/jung/`: verbatim copies of Jung's engine headers the bass instrument is compared with bit for bit (tests only) |

## Using it (JUCE 9.0.6, CMake, Unix Makefiles)
```cmake
set(SAMPLEPLAY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SamplePlay")
add_subdirectory("${SAMPLEPLAY_DIR}" "${CMAKE_BINARY_DIR}/SamplePlay")   # after JUCE (and SampleCore, for FromSampleCore.h)
target_link_libraries(MyTarget PRIVATE SamplePlay::SamplePlay)
```
An INTERFACE library: its `.cpp` files compile into each target that links it. Typical use:
```cpp
sampleplay::GeneralInstrument keys;                      // a member of the processor / player
keys.prepare (sampleRate);                               // prepareToPlay / audioDeviceAboutToStart
keys.setZones (sampleplay::prepareZones (zoneSet));      // off the audio thread (it finds loop points)
keys.voices = 4; keys.pitchMode = sampleplay::GeneralInstrument::keepLength; keys.loop = true;
sampleplay::render (keys, buffer, 0, numSamples, midi);  // the audio thread (adds into buffer)
keys.releaseRetired();                                   // now and then, off the audio thread (frees old sets)
```

## The bass instrument and Jung (for the Jung thread, when it adopts it)
- `BassInstrument` is `BassVoice` (Jung 0.100.0) in sample mode with these lines taken out: drive, the filter and its
  envelope, the sub (synth), the LOW and mid EQ bands, the compressor, the kick duck, level / pan ramps, synth mode.
  Everything else is the same statements in the same order; the test drives both with the same random notes,
  settings (TUNE, GLIDE, envelope, velocity, LFO to pitch in every shape, free and synced, the modelled vibrato),
  pitch bend, rates (48 / 44.1 kHz) and block sizes: the instrument's output x Jung's centre pan gain equals Jung's
  output bit for bit (24 scenarios x 6 s). `pick::jungBass` = `BassVoice::pickZone` on 24 000 random picks.
- **Done in Jung 0.101.0** (golden renders before / after: bit-identical without drive / filter; see Jung's CLAUDE.md).
- To switch, Jung would: keep its synth mode as is; in sample mode render the instrument into a mono buffer, then
  apply its own processing per sample as now (drive, filter with its envelope, EQ, compressor, duck, level / pan). Jung
  calls noteOn itself, so it knows when to retrigger its filter envelope. Its LFO to cutoff uses the same LFO formula
  (`mod::lfoValue`, voice index 8). Owner's decision (B): drive and the filter then act after the amp envelope (and
  one filter instead of one per note slot): a slight change with drive or resonance; none with them off.
- Jung's SampleData maps onto `BassSample` one to one (point `channels` at its vectors, copy the zone vectors, point
  `playingHits` at its counter).

## The drum instrument and Jung (for the Jung thread, when it adopts it)
- **Done in Jung 0.102.0** (golden renders before / after: every factory kit bit-identical; see Jung's CLAUDE.md).
- `DrumInstrument` is one `DrumVoice` (Jung 0.100.0, unchanged to 0.101.0) in sample mode with its `SamplePlayer`,
  with these taken out: drive, the sample's own low-pass (ladder), the filter (SVF), level / pan gains, synth mode
  (SynthDrum, the open-hat pedal trick for synth hats). The modulation matrix stays (pitch every tick, decay / start
  at the hit); at each control tick it calls `TickListener::controlTick (offset, values, snap)`: the caller computes
  its cutoff, level and pan from `values` exactly as DrumVoice::tick did (snap = the gains jump there, else they ramp
  to reach the targets on the frame before the next 32-sample tick). The test does exactly that for level and pan and
  gets Jung's output bit for bit (32 scenarios x 5 s: every modulation source into pitch / decay / start / level / pan,
  slices (whole, markers, equal), start, attack / hold / decay, choke, aftertouch, pitch bend, 48 / 44.1 kHz, mono
  and stereo samples, samples at another rate, block sizes).
- The sample: `DrumSample` = `BassSample`: Jung's `SampleData::bassView` serves both.
- Owner's decision B applies as for the bass: drive, the ladder and the filter would then act after the velocity and
  the 3 ms retrigger crossfade, on one voice's summed hits (one filter state, not reset at each hit as now): with
  drive 0, the filter and the low-pass open, identical; otherwise a slight change for the owner to accept (listen).
- render returns the frames rendered (the voice falls silent: Jung's stopped there too); trigger returns whether a hit
  started.

## Verifying
1. `tests/run_tests.sh` -> `ALL TESTS PASSED`.
2. Every dependent's build and tests, and its renders before / after (Sample Cutter: `SampleCutterTool play`, byte
   for byte).

## Changing it
Update the code and tests, run the tests, bump `sampleplay::version`, `project()` and this README's version line, add a
`CHANGELOG.md` entry, commit here, rebuild and test every dependent and tell the owner which. Commit messages end with
the co-author line the session asks for.

## Dependents

| Project | Since | Uses |
|---|---|---|
| Chop (was Sample Cutter; `DEV/Chop`) | 0.14.0 | `GeneralInstrument` (the MIDI keyboard), `RegionPlayer` (the note preview), `FromSampleCore.h`, `JuceMidi.h` |
| Sample Cutter | 0.15.0 | also `BassInstrument` (its Instrument menu's Bass), `bassSampleOf`; 0.17.0: `DrumInstrument` (Drums); 0.18.0: the general instrument's Dynamic play (1.5.0); 0.19.0: smoother loops and take changes, `keyViews` (1.6.0); 0.22.0: vibrato loops (1.7.0); 0.23.0: 400 ms S-curve take changes (1.8.0); 0.25.0: the envelope (1.9.0); 0.26.0: the played vibrato's interval (1.10.0); 0.27.0: vibratoReach (1.11.0); 0.32.0: the bass's loop (1.12.0, `BassPlaySettings::loop`, `bassSampleOf (..., true)`); 0.33.0: the pitch wheel (1.13.0, `NoteEvent::bend`) |
| **Jung** (`DEV/Jung`) | **0.101.0** (SamplePlay 1.2.0), drums **0.102.0** (1.4.0) | `BassInstrument` for the bass's SAMPLE mode (Jung's drive, filter, EQ, compressor, duck, level / pan applied to its output; synth mode Jung's own), `pick::jungBass` (Jung's `BassVoice::pickZone` forwards to it), `BassSample` (built from Jung's SampleData). `DrumInstrument` for every drum voice's SAMPLE mode since 0.102.0 (Jung's drive, ladder, filter, level / pan from the ticks; synth drums Jung's own; `fadeOut` 1.4.0) |
