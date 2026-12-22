# SamplePlay changelog

## 1.21.0 (2026-12-11)
- **Band-limited reading: no aliasing when a sample plays above its pitch** (Chop's owner: "a lot of aliasing" high
  above a take; "I want the live filter. I also want Jung to use that filter"). New `Sinc.h`: a Kaiser-windowed sinc
  (12 zero crossings each side, beta 8, a 256-step table read with linear interpolation) whose cutoff follows the
  reading speed: the full band at the sample's own pitch or lower (a whole frame is returned exactly), the output's
  Nyquist above it. Frames outside the zone / slice read as silence. Used by **every reader**: `GeneralInstrument`
  (Speed and Keep length's grains, the loop's crossfade, the take-change alignment; the speed includes the played
  vibrato and the wheel), `BassInstrument` (both channels of a stereo sample now read before the fold), `DrumInstrument`
  (within the slice), `RegionPlayer` (at another host rate).
- **On by default, so Jung's bass and drum samples change** (as the owner asked): `GeneralInstrument::bandLimited`,
  `BassPlaySettings::bandLimited`, `DrumPlaySettings::bandLimited` = false gives the 4-point Hermite of before, sample
  for sample (the tests against Jung's BassVoice / DrumVoice use it).
- Measured (Chop's `ChopTool alias`, the error in the audible band under 16 kHz against an ideal resampling): a bright
  synth take an octave up -41 -> -67 dB, 19 semitones up -28 -> -58, 23 up -23 -> -57; an analog synth 23 up -41 -> -70; a voice
  19 up -38 -> -79. Tests: a 15 kHz tone an octave up (30 kHz: must vanish) -96 dB (Hermite: 0 dB, folded to 18 kHz),
  General and drums; 5 kHz an octave up unchanged; the kernel exact at whole frames, within -68 dB between them.
- Cost: 24 taps at the sample's pitch, 48 an octave up (Hermite: 4). Chop, 10 keys held, a 128-frame block: 367 us at
  their pitch, 569 us an octave up (was 159; of 2667 us). Jung built and tested against it (69 suites).

## 1.20.0 (2026-12-11)
- **`RegionPlayer`: no click when the preview is stopped or replaced mid-note** (Chop's owner: Space pressed while a
  note plays clicked). `stop()` used to cut the sound off at once; now the sounding stretch fades out over 10 ms, and
  `play()` while one plays lets the old one fade out over 10 ms while the new one starts (two voices inside).
  `isPlaying()` is false at once after `stop()`, true at once after `play()`, as before. A stretch played to its end is
  unchanged, sample for sample (the existing tests). play / stop now reach the audio thread as one newest command
  under the player's lock (stop then play = play). Tests: stopped mid-note (no cut, silent after 10 ms, no step bigger
  than the note's own), played again mid-note (the old one fades; after 10 ms exactly the new one alone).

## 1.19.0 (2026-12-09)
- **`MakeASoundMidi.h`** beside JuceMidi.h (additive; Jung, on JUCE, is unchanged): `render (instrument, out,
  numOut, start, num, events)` from makeasound's MIDI events, for Chop's move to makeasound. Header-only and without
  any makeasound header (`events` is any range with makeasound's event interface). Its NoteEvents are exactly
  JuceMidi's for the same MIDI bytes: makeasound's floats are turned back into the 7- / 14-bit values first (its
  velocity is byte / 127, JUCE's byte x (1 / 127): 8 of 128 differ in the last bit). Checked in Chop's tests, every
  note-on velocity, pressure, wheel position and the all-off controllers through both.

## 1.18.0 (2026-12-06)
- **`GeneralInstrument::pressureVibrato`** (default off = as before): every voice follows its key's pressure and plays the
  played vibrato (from 10 %, as for a key with no vibrato take), whatever `kind` is - not only dynamicKind. Chop 0.51.1
  (the owner: "make sure that aftertouch is enabled at all times"): after recordings of short notes only, its General
  had no Dynamic and aftertouch did nothing. A key with no pressure plays exactly as before (test, every kind).
- dynamicKind with neither a long nor a vibrato take near the key plays the nearest take of any kind (`pick::anyKind`),
  with the played vibrato; it was silent.
- Tests PressureVibratoTests. Jung doesn't use GeneralInstrument (rebuilt and tested anyway).

## 1.17.0 (2026-12-05)
- `prepare` searches the zones' loops on every core (a zone at a time from a shared counter; each zone's search reads
  only its own audio, so the result is the same as one by one - test) and can report its progress
  (`prepare (view, owner, options, progress)`, `prepareZones (zones, options, progress)`).
- `bassSampleOf (zones, held, withLoops, knownLoops)`: loops already found for the same takes are used as they are.
- For Chop 0.47.0 (the owner: "after the progress indicator gets to 100% and disappears, it takes some time for Chop to
  start reacting to MIDI keys"): preparing a 312 s recording's takes took ~3 s per instrument, one after another.

## 1.16.0 (2026-12-05)
- `LoopOptions::vibratoLoops` (default true: as before): off, a take whose pitch reading spreads 50 c+ is not looped
  as a wide vibrato. For Chop 0.45.0's chord takes: a chord's pitch reading is a tangle of its notes, so its loops went
  through the vibrato rule (crossfades of 150 ms and less) instead of the long fades asked for, and the owner still
  heard bumps (G -1, C -1, E7 +6 in Keep length). With it off (and Chop playing chords at Speed) the spectral change at
  the seams, measured over 32 guitar chords, falls from 0.54 to 0.41 dB per 20 ms (G 1.09 -> 0.31, C 1.28 -> 0.31,
  E7 1.61 -> 0.75 against the same takes in Keep length in 1.15.0); the recording itself varies up to ~0.3.
- Tried and left out: a ping-pong sustain (the blend at each turn cancels partials in turn: 3.9 dB at the turns) and
  Keep length's grains placed by the waveform (WSOLA: better on 18 of 32 chords, much worse on 9).

## 1.15.0 (2026-12-05)
- `LoopOptions` (Loops.h): where loops may start (`startAfter`), how far the note may fall in the loop (`rangeDb`), the
  crossfades tried (`fades`), their share of the loop (`fadeShare`) and the gain curve's limit (`maxGainDb`);
  `findLoop (view, zone, options)`, `prepare (view, owner, options)`, `prepareZones (zones, options)`. The defaults
  are exactly the old values: every loop as before (test), Jung untouched.
- For Chop 0.44.0 (the owner: chord takes' loops "weren't smooth ... you can hear bumps"): a strummed chord decays
  fast, so "within 12 dB of the start" gave loops of 0.2-1.8 s in its first, fastest-changing second, and that moment
  came back at every turn. Chop's chord takes now loop from 1 s in, over 15 dB, with crossfades of 1 s / 0.6 / 0.3
  (half the loop at most): seam steps measured 25-40 % smaller on two chord recordings (Chop's `loopcheck`).
- Test: the defaults give the same loops; the chord options start later with a crossfade at least as long.

## 1.14.0 (2026-12-05)
- `GeneralInstrument::KeyView` also gives the zone each sounding key plays, that zone's root and its noteIndex
  (`zone`, `root`, `note`; -1 if none). For Chop 0.42.0 (the owner: in General the distance indicator "needs to show the
  distance of multiple notes from their sound samples"): key - root is how far each key moves its take. A display
  only: nothing plays differently; Jung doesn't use keyViews.
- Test: keyViews' keys report their zone and its root.

## 1.13.1 (2026-12-05)
- No code change. Chop's project folder was renamed `DEV/Sample Cutter` -> `DEV/Chop` (the owner): `tests/run_tests.sh`
  looks for JUCE in `DEV/Chop/JUCE` first (then the old path, then Jung's), and the docs name the new path. Older
  entries that say `DEV/Sample Cutter` mean that folder.

## 1.13.0 (2026-12-03)
- For Sample Cutter 0.33.0 (the owner: "make the pitch-shift wheel work on all samples"): `NoteEvent::bend` (the
  pitch wheel, `velocity` -1..1); `JuceMidi.h`'s render turns MIDI pitch wheel messages into it (8192 = centre, 0 = -1,
  16383 = +1). The general instrument bends every sounding voice by `bendRange` (default 2) semitones x the wheel,
  smoothed over ~5 ms per voice, in Speed and Keep length, single or looped, with the played vibrato on top; a key
  pressed with the wheel moved starts bent. Before, a bend event would have reached the "all off" branch: nothing sent
  one. With the wheel centred every voice plays exactly as before (the bend is applied only while a voice's wheel or
  the wheel is off centre).
- The bass and drum instruments are unchanged (they already had `setPitchBend`; Sample Cutter's keyboards drive it).
  Jung unchanged (it does not use NoteEvent; built and tested against 1.13.0).
- Tests (`WheelTests`): the MIDI mapping; centred = sample for sample; up a whole tone and back on a sounding note
  (speed / keep length, single / loop) with no step at the bend; a key pressed with the wheel down plays a tone lower.

## 1.12.0 (2026-12-03)
- For Sample Cutter 0.32.0 (the owner: "Allow for single/loop mode in bass too. Make sure not to change how Jung plays
  bass right now (but make it an option if I want Jung to do it in the future)"): the bass instrument can loop.
  `BassPlaySettings::loop` (default **false**) + `BassSample::loops` (optional per-zone `LoopPoints`, empty by
  default; `bassSampleOf (zones, held, withLoops = true)` fills them with findLoop's). A looping note plays its attack
  once, then the body round and round with the general instrument's seam (the crossfade by `fadeGains`, the level held
  by the gain curve), until its envelope's release ends it. Everything else is the bass's own reading (Hermite on
  channel 0, channel 1 folded uninterpolated), pitch (glide, bend, LFO, finger vibrato) and envelope.
- **Jung unchanged**: it never sets `loop` and its BassSample has no loops; the bit-for-bit test against Jung's
  BassVoice still passes. To use it in Jung later: compute the zones' loop points (findLoop) into its BassSample and
  set `loop` from a setting.
- Tests (`BassLoopTests`): off / no loops = sample for sample as before (4 keys); a held E1 loops until its release
  (single ends with the take), the level within 0.5 dB from 0.5 s to 3.9 s, no seam steps, in tune, the attack as
  single.

## 1.11.0 (2026-12-02)
- `GeneralInstrument::vibratoReach` (default -1: no limit, as before): Dynamic never takes a vibrato take whose root
  is more than this many semitones from the long take's; without one that near, the long take stays and the played
  vibrato plays from 10 %. Sample Cutter sets 2 while polyphonic (the owner). Test: C2 (long E1, nearest vibrato G2,
  15 apart): reach 2 keeps the long take with the played vibrato; -1 and 15 take the vibrato take.

## 1.10.0 (2026-12-02)
- For Sample Cutter 0.26.0 (the owner: the artificial vibrato "half a tone up and half a tone down no matter the
  requested pitch ... equally up and down ... When aftertouch is above 60%, increase that interval"): the played
  vibrato swings +-50 c (a semitone from top to bottom) whenever it plays, widening above 60 % to +-100 c (a semitone
  each way) at full pressure (`playedVibratoDepth`). Before: 0 at its threshold, growing to only 35 c at 100 %. It was
  and is a sine in cents (the same interval on every key, equal up and down); it still glides in (~150 ms) from the
  note's pitch. A key with a vibrato take gets it from 60 %, one without from 10 %.
- Test: measured from each key's own pitch, G1 +46 / -48 c and D3 +44 / -44 c at 40 % (+-50 set), +92 / -96 and
  +88 / -89 at 100 % (+-100 set; a 55 ms pitch window reads a 5.5 Hz swing ~0.9 of its size).

## 1.9.0 (2026-12-02)
- For Sample Cutter 0.25.0 (the owner: an Envelope for General with Loop, "similar to that of a synth ... the note's
  natural attack will be skipped and the sample will be played from a point right after that, when its sound has
  stabilized"): the general instrument's `envelope` (+ `envAttack`, `envDecay`, `envSustain`, `envRelease`), used with
  `loop`. On: a key starts its take at `LoopPoints::steady` (new: past the attack, where findLoop's level has
  settled: the peak (or a swell's -3 dB point) + 50 ms, at most half-way in) and an ADSR shapes the voice: attack
  linear from 0, decay / release exponential (99 % of the way in their time), sustain while held, the voice stopping
  at -80 dB of its release. Key up = the release (not the 60 ms fade); releasing voices aren't held (pressure, takes,
  polyphony count); a take change (Dynamic) keeps the envelope's stage and level; with every slot busy a new key takes
  over the quietest releasing voice, never a held one. `envelopeStage()` / `envelopeLevel()` for a display.
- Per voice, as the bass instrument's own envelope: part of how a note plays (the library still processes nothing
  else). Off (the default): unchanged, sample for sample.
- Tests `EnvelopeTests`: off = as before exactly; on: the take from its steady point; the attack at 50 ms of 200 ms
  = 0.23, the sustain 0.50; the release sounds, then stops; no click at the key up; a Dynamic change under it.

## 1.8.0 (2026-12-02)
- For Sample Cutter 0.23.0 (the owner: the long / vibrato change "smoother (longer? curved?)"): both. Dynamic's take
  change is 400 ms (was 150) on an S-curve (`xfadeShape`: smoothstep on the crossfade's angle: it eases in and out),
  still in phase, level-matched and loudness-corrected (the simulation buffers now hold 400 ms at 96 kHz, the
  correction 64 blocks).
- A change still fading in finishes before the key can change again (pressing and letting go within 400 ms stacked
  two changes: a 4.3 dB step in the test); a new key in mono, or the same key again, cuts a change's outgoing voice
  (5 ms) instead of letting it sound on for up to 400 ms.
- Tests: the change test re-timed for 400 ms (looping takes); a press-and-release within the change: no level step
  bigger than the takes' own.

## 1.7.0 (2026-12-02)
- For Sample Cutter 0.22.0 (the owner, on a sung C3 played with aftertouch: "the loop is not smooth at all (a bump at
  the crossfade)"): **loops of takes with a wide vibrato**. The waveform match alone had chosen loops of 1.5 or under
  one vibrato cycle (C3 0.29 s, G#4 0.18 s): the swing broke at every seam.
  - `findLoop` keeps a pitch track of the take (every 5 ms, normalised autocorrelation at ~32 samples a period) and
    judges every candidate end also by its pitch path: the 250 ms before it and 100 ms after must follow those around
    the start (score = correlation - RMS pitch difference / 100 c).
  - A take whose pitch spreads 50 c+ while it holds loops at least 0.4 s (two cycles at 5 Hz), and also searches
    later starts (every 25 ms, by the pitch path, then the waveform to the frame) with fades of 150 / 80 / 40 ms or 3
    periods (a long fade's two sides drift apart in a wide vibrato and beat).
  - The owner's recording: C3 vibrato 1.38-1.79 s (2 cycles in its wide part), every vibrato take's seams now change
    level / brightness / pitch no more than between them (`SampleCutterTool seams`: "at the seams" vs "between").
- Takes without a wide vibrato: the pitch path is part of the score too (steady takes: ~0); their loops may move a
  little. Single playback unchanged. Tests: a generated 100 c, 5 Hz vibrato loops over whole cycles (4.01).

## 1.6.0 (2026-12-02)
- For Sample Cutter 0.19.0 (the owner: the loop seam "very noticeable", "a jump" between long / vibrato / played vibrato):
  - **Loop points** (`findLoop`): the end is searched over every possible end (start + 2 fades / 10 periods up to the
    -12 dB point), not only within 2 periods of that point: a normalised correlation over the whole fade, at a quarter
    of the rate by FFT, then the best peaks exactly; three fade lengths (250 / 150 / 80 ms, at most 30 % of the loop;
    a shorter one only if it matches clearly better) and three starts (+0 / 100 / 200 ms); the stretch the fade reads
    before the start is past the attack (a swelling note's attack too). On the owner's recording the matches went from
    0.15-0.81 to 0.87-0.99 and the seams' 20 ms level / brightness steps from up to 4 / 5 dB to the takes' own
    (~0.5-1.5 dB). Short takes loop too (down to 3 periods). ~10 ms per take (was ~0.3).
  - `LoopPoints::level`: each take's level curve (also for takes that don't loop).
  - **Dynamic take changes**: 150 ms (was 60); the new take joins in phase (`align`: the offset within half a period
    that best matches what sounds) at the old one's level (the takes' level ratio there, +-6 dB, kept for the note);
    the cos / sin crossfade corrected per ~5 ms block by how the two actually add up, measured by rendering both
    voices ahead (copies) when the change starts: steady loudness also when a vibrato drifts in and out of step.
    Level steps through the changes on the owner's recording: up to 2.2 dB before, <= 1.2 dB now (the takes' own).
  - The played vibrato's depth glides (~150 ms) and starts from the note's own pitch (phase 0).
  - `keyViews`: every sounding key (pressure, held, take tag, played vibrato depth) for a display.
- Single (non-loop) playback unchanged: Sample Cutter's General renders byte-identical (loop renders differ: new loop
  points). Bass / drum instruments untouched. Tests: every generated take loops with match > 0.9 (chords, slides,
  falls aside); Dynamic: the right take by correlation, level steps no bigger than the takes' own; keyViews.

## 1.5.0 (2026-12-02)
- For Sample Cutter 0.18.0 (the owner): the general instrument's **Dynamic** play (`kind = dynamicKind`): each key's
  pressure (`NoteEvent::pressure`: poly aftertouch = its key, key -1 = every held key; smoothed ~15 ms per voice, as Mug
  Synth) picks its take: under 10 % the long take (`dynamicLong`), from 10 % the vibrato take (`dynamicVibrato`; back
  under 8 %), crossfaded over 60 ms (equal power) at the same point in time, no new attack; from 60 % a played
  vibrato (pitch only: 5.5 Hz, 0 -> 35 cents at 100 %) on top. A key with no vibrato take within reach keeps its long
  take, the played vibrato from 10 %. `pressureNow()` for a display. `JuceMidi.h` maps aftertouch / channel pressure.
- Nothing else changes: with any other kind the same statements run (Sample Cutter's 37 General renders byte-identical
  before / after); the bass and drum instruments untouched (their bit-for-bit tests pass).
- Tests `DynamicTests`: no pressure = Play long exactly; 50 % = the vibrato take where it would be, back to long under
  8 %, no jumps at the crossfades; channel pressure for every held key and for a key pressed later; one key's
  aftertouch moves only that key; the played vibrato's pitch spread grows with pressure; mono + Dynamic.

## 1.4.0 (2026-12-02)
- For Jung 0.102.0, no change in sound: `DrumInstrument::fadeOut()` fades the newest hit out over 3 ms, as a new hit
  does to it (Jung: a voice switched to synth mode starts a synth hit while a sample hit sounds; its voice faded that
  hit exactly so). Test: the 144-frame fade at 48 kHz, then silence.

## 1.3.0 (2026-12-02)
- **The drum instrument** (`DrumInstrument.h`): one of Jung's drum voices (`Engine/DrumVoice.h` + `SamplePlayer.h`,
  Jung 0.100.0, unchanged to 0.101.0) in sample mode, without its processing (drive, the sample's low-pass, the
  filter, level / pan) and synth mode. `TickListener` gives the caller each control tick's modulation for its
  processing. `Modulation.h`: Jung's modulation matrix. `DrumSample` = `BassSample`.
- Tested bit for bit against verbatim copies of Jung's DrumVoice / SamplePlayer / SynthDrum (`tests/reference/jung`),
  level and pan rebuilt from the ticks, 32 random scenarios.
- Nothing else changed (Sample Cutter's General renders byte-identical; the bass tests unchanged and passing).

## 1.2.0 (2026-12-02)
- For Jung (its own processing after the bass instrument), no change in sound: `BassInstrument::render` returns the
  frames it rendered (fewer than asked when the bass fell silent inside the block, where it stops, as Jung's voice did;
  the caller's processing stops there too), `noteOn` returns true when a new note started (its envelope restarts: Jung
  restarts its filter envelope then; false for a legato note or nothing played), `isCurrentActive()` (the newest note
  sounds). Source-compatible: callers that ignore the results are unchanged (Sample Cutter).
- Tests: the bit-for-bit comparison with Jung's voice also checks the counts, the noteOn results and nothing after the
  frame where it fell silent.

## 1.1.0 (2026-12-02)
- **The bass instrument** (`BassInstrument.h`): Jung's bass voice (`Engine/BassVoice.h`, Jung 0.100.0, commit 81e6e49)
  in sample mode without its processing (the owner's decision: no processing in the library). With `BassSample`,
  `Timeline`, Jung's LFO / coefficient helpers (`BassSample.h`), its zone kinds (`ZoneKinds.h`) and its picker
  (`pick::jungBass`). Tested bit for bit against verbatim copies of Jung's headers (`tests/reference/jung`).
- `FromSampleCore.h`: `bassSampleOf` (a zone file's ZoneSet as Jung would load it). `JuceMidi.h`: `render` works for
  any instrument with the NoteEvent render.
- The general instrument unchanged (Sample Cutter's 11 renders still byte-identical).

## 1.0.0 (2026-12-02)
- First version: Sample Cutter 0.13.0's keyboard player and note preview, moved and made host-ready (the owner's
  design, `DEV/Sample Cutter/docs/SamplePlay - design.md`):
  - `GeneralInstrument`: kinds, octave, speed / keep length, single / loop; NEW: plays at the host's rate (converts
    from the sample's), polyphony (1-16 voices; 1 = the old mono behaviour), one output channel folds a stereo take to
    (L + R) / 2, note events from code at a frame (MIDI through `JuceMidi.h`).
  - `RegionPlayer`: the note preview, at the host's rate (the recording's own rate: its frames as they are).
  - `Loops`, `pick::byKind`, `turnIndex`, `ZoneSetView` / `PreparedZones`; `FromSampleCore.h`.
- Checked: 11 held-key renders of real bass takes (speed / keep length, single / loop, up and down) byte-identical to
  Sample Cutter 0.13.0's player at the takes' rate.
