# ResonanceScan

EQ sweeping done by analysis: finds the narrow resonances in a sound (ringing, whistling, boxiness, mud, boom) and
proposes a narrow cut for each. Made 2026-12-16 for Eeq, the NY resonance EQ plug-in; meant for any NY app (Wuv: a
voice's room boxiness; Ox; ToneDoctor). Pure analysis: no threads, no files, no allocation after `start()`.

```cpp
rs::Scanner scan;
scan.start (48000.0, rs::settingsFor (rs::Source::voice));
scan.add (channelPointers, numChannels, frames);       // as the sound plays, any thread; never allocates
auto found = scan.findings();                          // any time: up to 8, by frequency
// found[i].hz, .q, .cutDb, .dynamic, .thresholdDb, .kind (Boom / Mud / Boxy / Honk / Harsh / Whistle / Ring)
```

## How it listens

- **Fine spectra**: 16384-point FFTs at 44.1 / 48 kHz (~3 Hz apart; larger at higher rates), a new one every 1/8 of
  that, averaged over everything heard. The average's smooth **outline** is a running median (1/3 octave each side,
  never fewer than 12 bins each side, over the median of each 1/24-octave cell, so a note's few loud bins don't lift
  it). How far a peak **stands out** of the outline is its depth; its width at half that height (in dB) gives its
  **Q**, as a bell's Q is defined.
- **Persistence**: in each moment, does the frequency stand out 3 dB over its neighbours (a quarter octave each side,
  averaged in dB)? A resonance stays put while the music moves; a melody's harmonics come and go. A peak needs
  `minPersistence` (0.5) unless it rings.
- **Ringing** (2026-12-16, tuned on real tracks): short spectra (~85 ms, every ~21 ms, each bin with its neighbours)
  find the hits. For each, what is left ~210-300 ms after its loudest moment of every frequency the hit struck (raised
  3 dB or more). Only **clean hits** count: most of what they struck has fallen 10 dB by then (a drum; a voice's
  syllable or a strummed chord goes on sounding, and that is the music). A ring is what stays against its
  neighbours' outline, needs at least 3 clean hits and more the fewer there were (10 / sqrt(hits) dB), must be
  **narrow** (half-height width at most a quarter of its frequency) and lie under `ringHighHz` (above it, on a drum
  mic, it is cymbal bleed).
- **Notes are never proposed**: (1) a **line** (6 dB under its top, or at half its height, narrower than f / 40) with
  three more harmonics of one fundamental (up to the 16th, 1.5 % apart); (2) a held note with vibrato: a neighbour in
  its series and three more harmonics standing out 6 dB *and lasting* (a busy melody's harmonics don't last, so a
  resonance under a melody is kept); (3) rings lined up as a series of distinct ring peaks. A line in no series found
  is proposed only as a clear **whistle** (12 dB out, there 80 % of the time).
- **Drums keep their body**: for Snare / Tom and Kick, nothing within a sixth of an octave of the loudest frequency
  under 400 Hz (the shell's fundamental, the kick's thump).
- **Drum bands are Dynamic**: for Snare / Tom and Kick every band cuts only while its frequency stands out (a cut
  that stayed would thin the drum between hits), except a clear whistle.
- **The proposal**: score = stand-out (capped at 18 dB) x persistence + ring x `ringWeight`; at most `maxFindings`,
  one per twelfth of an octave. Cut = 3/4 of the stand-out + 1/2 of the ring (at most 12), x sensitivity, between 2 dB
  and `maxCutDb`. Dynamic when it rings or comes and goes.
- **Sources** (`settingsFor`): General, Voice, Acoustic guitar, Snare / Tom (rings count 1.5x, up to 2.5 kHz), Kick
  (rings up to 1.5 kHz), Bass, Mix / Room (gentle: 6 dB at most; rings up to 2 kHz).
- **A voice is no drum** (1.9.0, 2026-12-17, the owner's "boom poom" with B / P pops was heard as a snare): short
  sung syllables jump up and fall away like hits; but at its loudest each has a row of evenly spaced harmonics (a
  strong peak in the cepstrum at the note's period). If 40% of the hits show one (13 dB or more), it is no drum. On the
  owner's examples: every kit mic, both takes, and the drum buses 7-29%; voices, sung and spoken, 33-100%, and
  every voice struck like a drum 48% or more (a beatboxed rhythm, 14%, is still heard as drums).
- **A kick plays no notes** (1.8.0, 2026-12-17, the owner's kick in a song: "failed finding the low ringing"): on
  a kick a ring 6 dB over its neighbours (8 on a snare / tom) is the drum's, never a held note's harmonic. The kick's
  ~210 Hz ring stood only 6.5-7 dB out in 4 of 14 20-second stretches of the song, and with its other rings near 320
  and 640 Hz it looked like a 105 Hz note's 2nd harmonic and was dropped. Now found in all 14, ~8 dB down in its tail;
  the owner's other kick takes learn as before.
- **Kick: its ring as a ring** (1.7.1, 2026-12-16, the owner's kick take, a ring at ~205 Hz): on a kick
  the wider, deeper cuts start at 120 Hz (its body is the thump; a snare / tom keeps 400 Hz); a peak in the average
  and the ring found in the tail beside it make one band, at the peak's (finer) centre with the ring's width; a
  kick's rings cut 2 dB deeper. The kick's ring 11 dB down in its tail (was 5-7); the snare unchanged.
- **Drums: wider, deeper over 400 Hz** (1.7.0, 2026-12-16, the owner: "wider Q and slightly deeper cuts"): measured
  Q x 1 / 0.75 / 0.6 / 0.5 and 0-3 dB deeper on the owner's snare: deeper costs least (2 dB more on the rings for 0.2
  dB of tone), widening more. Now on a drum, bands from 400 Hz up: Q x 0.75, 2 dB deeper, at most 15 dB (was 12).
  The snare's rings' tails 13.9 dB down (was 10.7). Under 400 Hz (the drum's body) as before: wider, deeper cuts took
  up to 13 dB out of the snare bus's 317 Hz third-octave.
- **One ring, one band, where it is loud** (1.6.1, 2026-12-16, the owner: "the high note I keep hearing is 1.09 kHz"):
  two candidates near each other on a drum are two rings also if the tail's own level (each frequency late in the
  clean hits, `lateDb`, new) dips 6 dB between them; and of one ring the band goes where the tail is loudest (the
  snare: 1130 Hz, -78 dB late, had the band and 1088 Hz, -60 dB, none). The longer take, 14 stretches of 12 s: the
  1.09 kHz band in 11 (was 7; with Eeq 0.7.2's longer listening, all 14), the ring 8.5-11 dB down.
- **A drum's whole set of rings** (1.6.0, 2026-12-16, the owner: "does a strong overtone have overtones an octave
  above it? I still hear something at 1-1.5k"): yes (809 Hz at ~1.62-1.66 kHz, 937 at ~1.9 kHz), and more: on a drum
  a frequency 2x or 3x a strong ring's skips the note tests; a narrow line that rings, or stands 9 dB out, is the
  drum's mode, not a whistle; bands may lie a 24th of an octave apart unless the two are one ring (no 6 dB dip in
  the ringing between them; a peak that doesn't ring is never part of a ring); a peak's score leans less on how much
  of the time it stands out (between hits there is little to stand out of). The longer take, first 12 s, against
  1.5.0: 1.0-1.22 kHz 6.5-14 dB lower, the octaves 5-10, 2.34 kHz 6-8; quiet 880-980 Hz 2-3 dB up. Kit: more bands
  (snare top 4-10), the rest of each track's tone 0.4-0.9 dB rms.
- **More of a drum's own modes** (1.5.0, 2026-12-16, the owner's longer snare take: "still something around 800 Hz"):
  on a drum the note tests are skipped for a ring 8 dB past the hit (was 12) or a peak standing 9 dB out of the
  average (857 Hz, 12.9 dB, was dropped as a note); a ring heard only in the tail is placed on its own centre (it was
  put 10 Hz off); `ringAt` looks 2.5 % either side (a very loud ringing line leaves a hole at its centre). The take,
  first 12 s: bands at 809 and 858 Hz now, 800-815 Hz 7-8 dB down (was 0.7), 845-865 11.5 (was 1.5). Tried and left:
  every ring skipping the note tests (every kit track filled all 8 bands).
- **Drums: Static bands, deeper rings** (1.4.0, 2026-12-16, the owner asked; measured on the owner's snare with
  AudioCompare `tail`): every band on a Snare / Tom or Kick is Static (a Dynamic band lets go at each hit, just as the
  ring is loudest: 810 Hz 2.4 dB down at the hit Dynamic, 7.4 Static), with its threshold set for a band the user turns
  Dynamic; Ring, Honk and Mud cut 2 dB deeper. The snare: 810 Hz 9-10 dB down through hit and tail, 934 Hz 9-13; the
  rest of each kit track's tone moves 0.2-0.7 dB rms.
- **A drum's ring is held** (1.3.0, 2026-12-16): each hit fills a ring's surroundings for a moment, so a dynamic band
  that judges how far it stands out lets go just as the ring is loudest. On a drum, Ring bands now cut from 0 dB
  (not 3), and `releaseMs (findings)` proposes a release that holds the cut from hit to hit (1.5 x the time between
  hits, 300-800 ms; 150 ms otherwise). The owner's snare, 934 Hz: cut 3.6 dB at its loudest and ~7 in its tail
  before, ~7 and ~10 now (AudioCompare `tail`).
- **A drum's strong ring is never a note** (1.2.0, 2026-12-16): on a Snare / Tom or Kick, a frequency that rings on 12 dB
  or more past the hit skips the held-note tests (a snare's many overtones can line up like a harmonic series by
  chance: the owner's snare with a high overtone had its 935 Hz ring, 24 dB, dropped as a note, and nothing found).
  The rest of the owner's kit learns as before.
- **General recognises drums** (1.1.0, 2026-12-16, the owner: "if in General, identify the source, in particular
  drum / percussion hits"): `recognised()` measures, for every hit, how far the whole sound rose into it and how far
  it fell ~100 ms later. Struck score = 1.5 x the mean fall + a quarter of the mean rise: 14.8 or more (and 4 hits) is
  a drum; it is a **Kick** when most of the loud hits' energy is under 120 Hz and it falls 11 dB or more, else a
  **Snare / Tom**. Then `findings()` proposes as for that source (its range, ring weight, body protection, Dynamic
  bands). Measured on the owner's kit (both takes: kick, snare bus, toms, floors, overhead bus: 16.5-37.6) and the
  Ox-tuning tracks (drums 15.3-36; voices, guitars, bass, synth bass, keys and mixes 0-14.2, a lead vocal's phrases
  the closest). Overheads, rooms and drum buses read as Snare / Tom.
- `candidates()` lists everything considered, notes included (EeqLab `learn <file> --explain`).

## Tests

Build this folder on its own (outside Drive) and run `ResonanceScanTests` (81 checks, 48 and 96 kHz): plain and pinkish
noise (nothing found), a +10 dB Q 15 bell at 450 Hz on noise (found: 450 Hz, Q ~18, cut 6.5-7 dB, Boxy, static), a
melody of moving notes (nothing), the same melody through a +9 dB Q 12 bell at 1800 Hz (found: ~1800 Hz, Q ~12.6), a
drum whose 410 Hz overtone rings on (Ring, dynamic; its 180 Hz body left alone), a singer (a held note with vibrato, sung on and off: nothing), a steady whistle 10 dB under noise (Harsh, static); under General a drum is recognised as Snare / Tom (and
proposed for as one), a low fast thump as Kick, noise and a singer as General; `add()` allocates nothing.

```bash
cmake -S Libs/ResonanceScan -B ~/Library/Caches/NY\ Builds/ResonanceScan -DCMAKE_BUILD_TYPE=Release
cmake --build ~/Library/Caches/NY\ Builds/ResonanceScan && ~/Library/Caches/NY\ Builds/ResonanceScan/ResonanceScanTests
```

Plain C++20; its FFT is Signalsmith Linear's (`DEV/Libs/signalsmith/linear`, MIT). MIT, as the rest of the NY
repository. The cut itself is EffectsCore's `Resonance EQ`.
