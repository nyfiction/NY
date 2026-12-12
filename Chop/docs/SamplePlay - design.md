# SamplePlay: shared instruments (design)

2026-12-02, approved by the owner (draft 1 proposed shared "readers" only; the owner chose instruments). Steps 1 (SamplePlay 1.0.0, Sample Cutter 0.14.0), 2 (SamplePlay 1.1.0, Sample Cutter 0.15.0) 3 (Sample Cutter 0.16.0: AU + Standalone) and 4 (SamplePlay 1.3.0, Sample Cutter 0.17.0: the drum instrument) done; Jung adopted the bass (Jung 0.101.0).

## Goal (the owner)
- Sample Cutter becomes an **AU plug-in and a standalone app** from one codebase; in the AU, Logic supplies MIDI and
  plays the sound.
- The code that plays notes moves into a **shared library**, so Jung can later use the same code **without its sound or
  behaviour changing** (except as decided in "Decisions" 4), including its multiple outputs in Logic.
- **Mono and stereo** samples in recording and playback.
- SampleCore (finding, reading and processing notes; the zone file) stays exactly as it is.

## Decisions (the owner, 2026-12-02)
1. **Instruments, one per kind of instrument**: a **general** instrument (Sample Cutter's keyboard today), a **bass**
   instrument (Jung's bass voice), a **drum** instrument (one Jung drum voice), more later.
2. **A separate library** (not inside SampleCore): `DEV/Libs/SamplePlay` (the owner's name), its own git repository,
   README, CHANGELOG, version and tests, built on SampleCore (as PerKeyPressure / SampleCore are organised).
3. **Only how notes are played**: no pattern management of Jung's (Grooves, pattern player, variations, density,
   launcher, clock, keyboard roles, kits, bus routing, parameters / state, sample loading, UI). What the sequencer
   decides arrives as inputs with each note (its length, glide / legato, take-over, "sustained", the kind or chord
   interval asked for, the song position and tempo).
4. **No processing inside the library** except pitch (option B). Filters, drive, EQ, compression, the kick duck, level
   and pan are done by Jung / Sample Cutter on an instrument's output. What counts as playing (in the library): picking
   the zone, reading it (interpolation, pitch: speed or keep length, glide, bend, vibrato, LFO to pitch), the amp
   envelope and velocity curve, start ramps, crossfades between notes, end fades, loops and their level-holding gain.
   Consequence, accepted: Jung's bass with drive or resonance will sound slightly different once it uses the library
   (drive after the amp envelope instead of before it: soft notes and fading tails get cleaner; one filter instead of
   one per note slot). Without drive and with the filter open, it is unchanged.
5. **Sample Cutter plays takes without any processing** for now.
6. **Polyphony** in the general instrument (a voice count; 1 = exactly today's behaviour). The bass instrument stays one
   note at a time (legato), as Jung's bass is.
7. **An instrument selector** in Sample Cutter's window: General / Bass (Drum later).
8. **The kick duck** stays as now: Jung's processor tells the bass's processing where each kick is (it knows; voice 1);
   since the duck is processing, Jung applies it to the bass instrument's output (the same curve and timing).

## What the code showed (Jung read-only, 2026-12-02)
Three ways of reading samples exist today; they differ in small details that change the output bits:

| | Jung bass (`BassVoice::Slot::nextSample`) | Jung drums (`SamplePlayer`) | Sample Cutter (`ZonePlayer`) |
|---|---|---|---|
| neighbours past the end | clamped to the zone's last frame | clamped to the sample's last frame | silence |
| channels | mono: channel 0 interpolated + channel 1 not interpolated, averaged | stereo, both interpolated | each channel its own |
| end of zone | 2 ms fade | 2 ms fade | none (the zone has its own) |
| pitch ratio | recomputed every sample (glide, bend, LFO, vibrato) | fixed x modulation | fixed |
| rate | converts file rate -> host rate | converts | file rate (the app resamples) |

Each instrument keeps its own reading exactly (named reader styles), so nothing changes silently. The Jung bass's
mono fold (channel 1 not interpolated) looks like an old oversight; it stays; fixing it is the owner's call, in Jung.

## The library (SamplePlay 1.0.0)
Plain C++ with no JUCE and no memory allocation in anything that runs on the audio thread (as Jung's `Engine/`), so
Jung's audio code can use it like its own; a thin JUCE layer for MIDI buffers. No global or static state.

```
Zones     ZoneView: a non-owning view of one sample's zones (channel pointers 1-2, frames, file rate, roots, kinds,
          articulations, chord notes, reach), made from a SampleCore ZoneSet or, in Jung, from its SampleData (Jung
          keeps its storage and its count of playing hits).
Read      the reader with styles (jungBass, jungDrum, general), Speed / Keep length (grains), Single / Loop (loop
          points, level-holding gain, correlation-aware crossfade): today's Sample Cutter code, generalised.
Pick      pick::byKind (Sample Cutter's: one kind at a time, missing 2 octaves away) and pick::jungBass (Jung's: held /
          short by note length within a reach, Groove-requested kinds and chord intervals). Kept separate; they share
          the turn hash (equal takes in turn, from the song position).
Instruments, each: prepare (host rate); noteOn / noteOff or notes with a length (from code, at a sample position, or
          from MIDI through the JUCE layer); render (into the channels it is given: 1, 2 or more).
  General   Sample Cutter's keyboard: kind modes, octave, missing reports, Speed / Keep length, Single / Loop;
            polyphony (voice count, oldest note stolen with a 5 ms fade; 1 = today's mono crossfade); MIDI key up =
            the 60 ms release. Output: per channel (a mono output gets stereo takes folded to (L + R) / 2).
  Bass      Jung's bass voice, sample mode only: notes with a length, legato glide, take-over, the amp ADSR and
            velocity curve, the 16-sample start ramp, the 3 ms retrigger fade, pitch bend, the modelled finger
            vibrato, LFO to pitch, the song-position control rate. Without drive / filter / EQ / compressor / duck /
            level / pan (Jung applies those to its output, in the same order as now) and without synth mode (Jung's own).
            Output mono (as Jung's bass sums today), Jung pans it.
  Drum      later: one Jung drum voice's sample playback (attack / hold / decay envelope, slices, start), likewise
            without its processing.
Preview   RegionPlayer: Sample Cutter's note preview (a stretch of the recording) at the host rate, so the AU plays it
          through Logic.
```

## Multiple outputs (Jung in Logic)
Unaffected: instruments render into whatever channel pointers they are given and hold no global state; Jung's
processor keeps choosing each voice's bus and applying its processing per voice before or after routing, as now.

## Mono and stereo
Recording: one input or a stereo pair (as now). Analysis: a mono mix (as now). Playback: the general instrument plays
stereo takes in stereo, mono takes on both sides at full level, and folds stereo to (L + R) / 2 on a mono output; the
bass instrument is mono, as Jung's bass; Keep length reads every channel at the same positions.

## Proving it
- SamplePlay's tests: each reader style and pick::jungBass against verbatim copies of the originals (bit for bit);
  the bass instrument against a copy of Jung's BassVoice with drive 0, the filter open, EQ / compressor / duck off
  (bit for bit), and with them on, the difference measured and reported (expected per decision 4).
- Sample Cutter: held keys rendered before / after (`SampleCutterTool play`): identical at the file's rate.
- Jung (in the Jung thread, when it adopts it): golden renders of every factory bass, kits and Grooves, live and offline
  bounce: identical where no drive / filter is used; the rest compared and listened to.
- SampleCore unchanged; its dependents rebuilt and tested.

## Answered (the owner, 2026-12-02)
9. **Recording inside the AU**: keep the Record panel, but **never change the interface's sample rate or bit depth**
   (record at whatever the device runs at; Logic owns it).
10. **The library's name: SamplePlay.**
11. **Keep length and Loop for Jung later**: available, off by default.

## Order of work (each step its own approval)
1. SamplePlay 1.0.0 with the general instrument (Sample Cutter's player moved, plus host rate, polyphony, mono
   output, notes from code, the preview); Sample Cutter switches to it and gets the instrument selector (General only
   enabled until step 2). Renders before / after identical.
2. The bass instrument (Jung's bass voice, sample mode, without processing), bit-for-bit tests against a copy;
   Sample Cutter's Bass mode.
3. Sample Cutter as a JUCE plug-in project (AU + Standalone), its state and parameters, the recording decision; auval
   and Logic.
4. The drum instrument.
5. The Jung thread adopts the bass (and later drum) instruments, with its processing applied after them.
