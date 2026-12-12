# SampleCore changelog


## 2.5.0 (2026-12-11)
- **Generated notes** (Chop 2.16.0: samples made by shifting a recorded one where a key would otherwise shift a take
  more than 5 semitones). `Note::generatedShift` (semitones; 0 = recorded), carried into `ZoneSet::generated` (per
  zone) by renderZones / renderTakes, and into the zone file as `"generated"` (per zone the shift, 0 = recorded) only
  when there are any: other zone files are written exactly as before. readZoneFile reads it back (all 0 when absent).
  Additive: Jung ignores the key. Test: the round trip, and no key without generated zones.
## 2.4.0 (2026-12-10)
- `tuneVibratoByCentre` also tunes a plain note that swings like a vibrato by the base measure (4+ swings, 15 c+) by
  the centre of what it holds. With a raised `minVibratoCents` (Chop's General: 55 c from 40) a singer's wobbling long
  note is "plain", and its first 0.6 s (a scoop and a first swing) misread it: the owner's sung C4 / A3 (52 / 44 c)
  read +34 / +27 c that way, -2 / +8 c by the centre (as when they were vibratos). Other wobbling sung notes move a
  few cents (<= 15) toward the pitch they hold; synths (no wobble) unchanged. Off for a bass (the option).

## 2.3.0 (2026-12-10)
- detectChord's double stops: a pair a:b whose common series' fundamental (fa / a: for a fifth, an octave under the
  lower note) is heard at all - 0.1 % of the peak energy or more - is one note with a weak fundamental, not two. The
  owner's sung A#4 (fundamental ~21-28 dB under its 2nd partial, ~0.5 % of the energy) read "A#5 + F6" in a whole
  recording (in an excerpt it sat just outside the chord rule: rest 2.14 % against 2 %). Real double stops have no
  peak there (every chord of the Boutique Bridge and the guitar chords: 0 %). On 63 recordings only 4 notes change, all
  single notes read as fifths before: the Jazzbang AmpSim's E1 shorts at 7.87 / 9.06 s ("E2+B2"), the Fretless Flats
  / Fingers NEW B0 at 4.72 s ("B1+F#2"). Test: a generated sung A#4 (fundamental 0.09 of its 2nd partial) reads A#4,
  not A#5 + F6 (it did before).

## 2.2.0 (2026-12-10)
- `departByCentre` uses the departure it FINDS from the centre, not the one measured from the first readings: the
  owner's sung D3 (scooped from C#3 up to ~D#3, held there, sagging 80 c in its last 70 ms) read "slide D3-E3"
  (measured at the scoop) because the sag counted as leaving the centre. Now: no slide unless the note held a pitch
  100 ms+ before its measured departure; otherwise the departure is where the pitch leaves the centre for good (a
  fall / rise), or none; past 0.6 s in a long note it is the release (plain, `departureAtRelease`). That note: long
  D#3 +17. `checkAgainstCentre` / `CentreCheck` replace `leavesItsCentre`.

## 2.1.0 (2026-12-10)
- `LabelOptions::departByCentre` (off by default: a bass and Jung unchanged): a note leaves its pitch (slide / rise /
  fall) only if it goes 70 c+ from the CENTRE of what it holds (the median of its track after its first 20 %) and stays
  40 c+ off on that side for 80 % of the rest (4+ readings, 40 ms), or if it held another pitch for 100 ms+ (within
  25 c, 70 c+ from the centre) before its measured departure (a slide from a held note). Otherwise the departure is
  cleared; with `tuneVibratoByCentre` the note is tuned by that centre. Chop turns it on for its General instrument
  (the owner's sung long notes "Chop General Notes 1": a scoop into a slow 50-60 c wobble read slide C3-D3, fall,
  fall; now long C#3 -37, E3 +40, G#3 -48).
- `Note::departureMeasured / measuredDeparture / measuredSlideTo / measuredDepartureCents / measuredAtRelease`:
  applyLabels keeps the departure as analysed and restores it before each run (like `measuredNote`), so running it
  again with other options gives the measured labels back.
- Test: a scooped, wobbling generated note reads long by the centre (rise as measured); a slide from a held D3 stays
  a slide.

## 2.0.1 (2026-12-09)
- tests/TestRecording.h (the generated test recording, used by Chop's tests too): `writeTestWav` for a
  `std::filesystem::path` in plain C++ (Core's writeWav, 24-bit: the same bytes as before); the JUCE one only with
  SAMPLECORE_WITH_JUCE, which no longer pulls JUCE into a program without it (Chop's tests, now JUCE-free).

## 2.0.0 (2026-12-09)
**Plain C++: JUCE is optional.** For Chop's move to makeasound (the owner: Chop JUCE-free). Three targets:
`SampleCore::Core` (the library with no JUCE and no other dependency), `SampleCore::SampleCore` (Core + the file
functions with JUCE types exactly as before: Jung and ToneDoctor link this and need no change), `SampleCore::Flac`
(FLAC for Core's loadAudio through the program's miniaudio).
- The plain API: `loadAudio`, `writeWav`, `writeText`, `writeZoneFile`, `readZoneFile` take `std::filesystem::path`
  and `std::string` errors; `ZoneFile::wav` is a path; `toJson` takes a `json::Value` (new `Json.h`: values, text,
  parsing). `setFlacReader` / `sampleFromWhole` for FLAC readers.
- Its own WAV / AIFF reading (8-32 bit, float, extensible, AIFC) and WAV writing (JUNK + fmt as before; 3-8 channels
  extensible), JSON text and text files (\r\n line endings) - **the same bytes and samples as JUCE's**: the new
  PlainFilesTests compare them with JUCE's own reader / writer (200,000 random numbers and every control character in
  JSON; 96 WAV files, 1-8 channels, 16 / 24 / 32-bit and float, three rates; WAV / AIFF / FLAC read both ways). Also
  checked on 119 real files (the owner's recordings, Chop's factory FLACs, presets): every sample the same.
- `SampleCore::SampleCore`'s JUCE functions: loadAudio / writeWav / writeText / toJson as before (JUCE's own); the zone
  file ones call the plain ones (the same files).
- tests/NoJuce.cpp: Core built and run with no JUCE (analyse, write and read a zone file). run_tests.sh finds
  miniaudio for the FLAC comparison. `samplecore::version` was stale (1.11.0): now 2.0.0.

## 1.15.0 (2026-12-07)
- **cleanAgainstNoise (Audio, Analysis, NoiseFloor)** and **JoinOptions::noiseCeilingDb**: the recording's background
  noise as a safety net for pitched instruments (Chop's General, Chords and Bass), without changing how notes are
  found. Active only when the noise is over -75 dBFS (`noiseActiveDb`; edited sample sets are digital silence or under
  -80: returned unchanged). The ceiling used is measureNoise's, capped at its median + 8 dB
  (`steadyNoiseCeilingDb`: steady room noise spreads 3-7 dB; a recording with no real silence has a note's tail in its
  quietest 0.4 s - a sung recording: median -60, "ceiling" -45 - and that tail is no noise). A note whose loudest
  5 ms is under ceiling + 10 dB is left out, "no louder than the background noise" (also one already left out as
  unreadable: the log says why); a start lying in the noise (under ceiling + 3 dB) moves to where the sound leaves it
  (the measurement kept); an end carried into the noise (a noisy room never falls 40 dB under a note's peak, so it ran
  on to the next note) comes 30 ms after the sound is back in it, and the note is measured again (a chord or double
  stop keeps its reading, only its edges move). joinPhrases counts 5 ms within 6 dB of the ceiling as quiet too, so
  quiet phrases in a noisy room no longer run together. Compared on 40 recordings (Bass / General labels, Chords via
  the guitar and piano chord sets): every bass recording and every chord reading unchanged; voices: starts 5 ms later
  out of the noise, a few ends trimmed (2.76 -> 2.71 s, 0.91 -> 0.87 s in a sung recording); Chop's noisy drum take read as General:
  E4 0.47 -> 0.25 s, F4 0.34 -> 0.23 s, its noise named as such.
- Test NoiseCleanTests (a clean recording unchanged; tones in a noisy room kept at their starts and ends; quiet
  phrases in noise kept apart).

## 1.14.0 (2026-12-07)
- **measureNoise (Audio)** and **drumAnalysis (Audio, Analysis, NoiseFloor*)**: drum hits found against the
  recording's own background noise (Chop's Drums instrument). Chop's owner recorded drums through a computer mic:
  analyse's onset rule (the 5 ms level doubling over the 15-25 ms before) fired on the room's noise, which wanders
  6 dB+ from frame to frame - 18 "notes" for 7 sounds, 11 of them noise kept as samples, and a hit backed up into the
  noise (3.18 s for 3.22). The noise: the first 0.4 s (or the quietest 0.4 s when the start isn't quiet), its median
  and 90th percentile (the "ceiling"). A hit opens 10 dB over that ceiling (and over -36 dB of the file's peak and
  -70 dBFS, as findNotes), backed only to where its rise left the noise; it ends 30 ms back in the noise or 40 dB
  under its peak (as findNotes), or at a new hit doubling the 15-25 ms before it, 25 ms+ into the ringing one (sooner,
  "before" is still the noise ahead of it: a hit re-started itself and began 10 ms late; and a slow two-step attack
  stays one hit). Each hit is measured as a note. On the owner's recording: 8 sounds (the 7 hits and a swell after
  one), each at its rise; no noise. Clean drum recordings (NY kit, Jung's drums, Kicks): the same hits as before
  within 5 ms (two 20 ms fragments gone, which Chop's Drums dropped anyway), tails a little longer.
- Test DrumHitTests (a noisy and a clean generated kit: 6 hits each, within 6 ms of their starts).

## 1.13.1 (2026-12-06)
- joinPhrases: a joined sample starts at its ATTACK (Chop's owner: "Rec 4" D3 and B3 "have a bit of silence before their
  attack": 70 / 115 ms of a lip noise before the "T", cut together with the attack's first frames, wasn't weak enough
  to trim as a whole note): where its sound first comes within 20 dB of its loudest, backed up only to the start of
  that rise - but never after its first note with a readable pitch (the owner's "ma" C5 phrase opens with a soft "ma"
  20 dB+ under the rest; the noises before a "T" have no pitch), and the leading-note trim spares pitched notes too.
  The owner's recordings: D3 1.255 -> 1.325 s, B3 3.090 -> 3.205 s; the "ma" phrases as before.
- Test: a pitchless noise before a phrase is left out; a soft pitched first syllable stays.

## 1.13.0 (2026-12-06)
- **joinPhrases: silence decides, not pitch** (Chop's owner, after "Tagadagadam" phrases were still cut at their "t",
  "g" and "d": "assume at least 150 milliseconds of (relative) silence before deciding it's not the same sample").
  Each 5 ms is sound when less than `silenceDb` (20) dB under the loudest 5 ms within 0.5 s either side; sound
  separated by quiet shorter than `minSilenceSeconds` (0.15) is one stretch, and the notes whose loudest 5 ms falls in
  one stretch are one sample (a breath or click, itself quiet, belongs to none). A stretch's weak edges stay out: a
  noise before it 20 dB+ under its loudest (a lip or tongue noise before the "T": no delay after the key), an exhale
  after it 15 dB+. `JoinOptions` (minSilenceSeconds, silenceDb, keepChordsApart = true: double stops / chord-labelled
  notes stay their own samples). 1.12.0's semitone and slide rules are gone. Measured on the owner's recordings:
  "Tagadagadam" - quiet inside a phrase at most ~30 ms, between phrases 265-315 ms; "ma ma ma" - breaths 21-28 dB under
  the phrases (25 dB let them bridge two phrases: 20). Both now 7 whole phrases each. On 37 recordings: Chop uses it in
  General and Chords (the guitar and MIDI chord sets read exactly as before: 30 / 32, 88 / 96); NOT in Bass - the owner
  chose so when shown that a bass's quick short plucks would become one take (PBass C Thumb 11 -> 7 notes, Fretless 5
  Flats 164 -> 118). The two factory bass recordings don't change either way.
- PhraseTests: a "ma" phrase and another pitch right after it (no silence) are one sample; 50 ms closures inside a
  phrase join; 200 ms of silence separates; the breath is not a phrase's start; zone-file notes untouched; chords kept
  apart unless asked.

## 1.12.0 (2026-12-06)
- **joinPhrases (Audio, Analysis)**: sung phrases of one pitch kept whole, for Chop's General instrument (a voice). The
  owner sang "ma ma ma ma ma" phrases at C3-C5: at C3-E4 the nasal "m" is nearly as loud as the "a" and each phrase
  was one note, but at G4-C5 the "m" is ~11 dB under the "a" and each "ma" passed the onset rule (made for plucked
  strings): a phrase cut into 6. A note joins the phrase before it when the sound never stopped between them (its
  lowest 5 ms in the 40 ms before it is no more than 25 dB under the phrase's peak or its own: the "m"s dipped 1-18
  dB, the breaths between phrases 43-44 dB) and it holds the phrase's pitch (within a semitone) or has none to read;
  the phrase is measured again as one note. Not slides (they move to another pitch), chords, zone-file notes or chord
  analyses. analyse itself is unchanged (a bass's re-plucks stay notes): the caller chooses (Chop: General only).
  Measured first (Chop's `onsets` tool): the rise time doesn't tell a "ma" from a pluck (0-22 ms vs ~5); the dip does
  tell a phrase from silence. On the owner's recording: 23 notes -> 13 (7 phrases + the breaths, each phrase whole).
  On 36 recordings read as General, 14 change: voices (fragments joined to their syllables; a melody's same-pitch
  syllables), the OB-6 sets (an attack noise joined to its note), and basses / drums read as General (re-plucks
  joined; they open in Bass / Drums, which don't join).
- Test PhraseTests: a generated G4 "ma" x5 (cut into 5) joined into one note from its start (not the breath's), in
  tune, with a C5 phrase right after it kept apart; chord analyses and zone-file notes untouched.

## 1.11.0 (2026-12-05)
- Double stops: the upper note may have a weak fundamental (1 %+ of the peak energy) when its own partials (none of
  the lower note's) hold 5 %+ (was: its fundamental 5 %+). The owner played Chop's Bass on "Bass Fretless Boutique Bridge
  Samples.wav" and some single keys sounded two notes (one press two notes, the next one note: Bass alternates
  between equally near takes): takes read as single notes were double stops with a quiet upper fundamental: A#2 + C#3
  read "A#1" (C#3 2.5 %, its 2nd-4th partials 9 %), A2 + C#3 "A1", G2 + A#2 "G1 vibrato" (the beating read as a
  vibrato), G2 + C3 "F#2-C2 slide". Checked on 32 recordings (the bass ones in SAMPLES ALL, read only, Misc, the type
  test set): only these and one 5 Flats E2 (E2 + A2, a fourth) changed, besides two takes of a guitar chord set;
  every new chord checked in its spectrum.
- Test: A#2 with a weak-fundamental C#3 above it reads as the chord A#2+C#3.

## 1.10.0 (2026-12-05)
- Chord reading checked on the owner's second set (DEV/Misc/Stuff/MIDI Chords: 96 chords rendered from MIDI - maj, min,
  maj7, min7, sus4, aug, dim, minMaj7 on E, G, A, C, each in root position and two inversions - with an index):
  - **"minMaj7"** (suffix "mMaj7", 0 3 7 11) added to chordQualities();
  - a note's partials are looked for from its own measured fundamental, within 30 c (were: from its nominal pitch,
    40 c): a 100 Hz hum under the whole file fitted G2, its "partials" 35-40 c off the chord's (G2 appeared under
    every G and E chord, and as the bass);
  - a further note needs 8 % of what the first explains (was 12 %): the file's instrument has weak fundamentals
    (G3 30 dB under its octave), which hid a Cmaj7's C4 and an Amaj7's G#4;
  - a reading that is another chord's inversion with the same notes gives way to the commoner chord: m7 over 6 / m6,
    sus4 over sus2 (G B D E = Em7/G, not G6; A B E = Esus4/A), as chord charts and the index name them.
  Result: 88 / 96 named as the index, bass 96 / 96, none wrong; the other 8 are augmented chords' inversions, which
  are augmented chords themselves (G#-C-E is E+ over G#, or G#+): named by their bass. The guitar set stays 30 / 32;
  Chop's type guesses on 18 recordings unchanged.
- identifyChord follows (C E G A from C reads Am7/C).

## 1.9.0 (2026-12-05)
- `ChordInfo::oneSeries`, `allNotes`, `foreignNotes` (filled by detectChordInfo; not in the zone file): how much of the
  sound's spectrum ONE harmonic series explains, what the notes heard explain together, and how many of those notes
  are off the lowest note's partials. For Chop 0.38.0's type detection (the owner: "Chop will try to determine its
  type (Bass, Drums, Chords, and if none of these - General)"): a single note is one series (0.97-1.0 on the owner's
  basses and synth notes), a chord several (0.49-0.71), a drum's noise little of either. Nothing else changes.
- detectChordInfo looks down to 27 Hz (was 55): a bass's E1-G#1 fundamentals are notes, not missing (their partials had
  read as a chord). The 32 guitar chords read as before (30 / 32 as their index).
- Test: a strum's notes explain > 90 % with notes off the lowest's partials; a single E2 is one series, none foreign.

## 1.8.0 (2026-12-05)
- **Chords** (`Chords.h`, new; for Chop 0.37.0's Chords instrument, the owner: "Chop adds chord-type to the zone data
  (json and in memory), including a 'position' (or how high or low the chord is), info regarding whether the chord is
  inverted"): `ChordInfo` (root, quality, rootNote, bass, top, position, inversion, notes, cents, confidence),
  `chordQualities()` (maj, min, 5, 7, maj7, min7, sus2, sus4, dim, aug, 6, m6, add9, dim7, m7b5), `chordName`
  ("Cmaj7/E"), `chordQualityDistance`, `detectChordInfo` (a take's chord: the spectrum after the strum settles, the
  notes picked one by one by their harmonics, a chroma scored against every root x quality, the bass breaking ties)
  and `identifyChord` (keys -> a chord; one key = its major chord; an allocation-free form for an audio thread).
- `chordAnalysis (audio, base)`: the recording read as chord takes (a strum's pieces < 0.5 s apart joined; label
  chord, root = rootNote, tuned by the notes' median cents, chordNotes = every note heard); `Analysis::chordMode`;
  `Note::chord`. `noteText` gives the chord's name and `typeOf` "chord" for such notes; `warnings` none in chord mode.
- The zone file: `ZoneSet::chordInfo` and, only when a zone is a chord take, a per-zone `"chords"` array in the JSON
  (read back by readZoneFile). Every other zone file is written exactly as before. `chordNotes` may hold more than two
  notes for a chord take (Jung reads a non-pair as no interval: unchanged for it).
- `findNotes`: a file whose first 20 ms are already loud starts a note at 0 (was: only if its very first 5 ms frame
  was; a strum at 0 s rising over frames 0-2 was missed). Files starting in silence: unchanged (the factory
  recordings start at -66 to -89 dB).
- Measured on a 305 s recording of 32 strummed guitar chords (DEV/Misc/Stuff/Guitar Chords, with an index of what
  each is): 32 takes found (+3 quiet noises left out), 30 named as the index says; the other two read what the audio
  holds ("E maj7 high" has a D5 and no D#: E7; "A sus4 high" has no D: A5). Read in ~0.2 s after the analysis.
- Tests: names, distances, keys (one key, inversions, C6 vs Am7 by the bass, sus4, power chords, a third alone),
  five generated strums (one at 0 s, one spread over 0.36 s, an inversion: C/E) read with root, quality, bass,
  inversion, rootNote, tuning and position; the zone file round trip of the chord data.

## 1.7.1 (2026-12-05)
- No code change. Chop's project folder was renamed `DEV/Sample Cutter` -> `DEV/Chop` (the owner): `tests/run_tests.sh`
  looks for JUCE in `DEV/Chop/JUCE` first (then the old path, then Jung's), and the docs name the new path. Older
  entries that say `DEV/Sample Cutter` mean that folder.

## 1.7.0 (2026-12-04)
- `Note::processed` (default false: unchanged): a take renderList already made, read back from a zone file. For
  Chop 0.36.0 (Sample Cutter renamed): its presets hold only the zone file (the owner: "not my original files, but
  rather the zoned files and json files created by Chop"), and opening one makes each zone a note. renderZones /
  renderTakes copy such a note from attack - 2 ms to its end as it is - no retuning, 20 Hz high-pass, fades or
  levelling a second time (a second high-pass shifted the phase of a 41 Hz E1 enough to move samples by 0.2-0.3);
  the whole is still put at -1 dBFS. Jung and every caller that never sets it: unchanged.
- Test: a zone file read back as processed notes renders the same zones, in the same order, within 1e-6.





## 1.6.0 (2026-12-02)
- `LabelOptions::tuneVibratoByCentre` (default off: unchanged) and `Note::measuredNote` (the tuning as measured):
  with it, a vibrato note is tuned by the median of its track after its first 30 % - the centre of what it holds -
  instead of its first 0.6 s. Sample Cutter's General uses it (the owner: aftertouch on A3 and up "changes sample AND
  PITCH ... up a semitone": the "G3" vibrato take scooped from ~F#3 for 0.35 s into a vibrato around G#3 +50; tuned by
  its opening, it played 110-145 c sharp; now G#3 +44, heard within 5 c). `applyLabels` now starts every note from
  its measured tuning, so it can be run again with other options.
- Test: a note scooping 1.5 semitones into an A3 vibrato: as measured A3 -22 c, by its held centre A3 -8 c; back to
  the measured tuning without the option.

## 1.5.0 (2026-12-02)
- `LabelOptions::minVibratoCents` (default 15 c: unchanged): the least vibrato depth that makes a note "vibrato".
  Sample Cutter's General instrument uses 40 c (the owner: a singer's straight notes wobble 15-31 c and were all
  "vibrato"; the sung vibratos are 57-101 c). Jung and every default caller unchanged.
- Test: the generated 35 c G2 vibrato is plain under a 60 c threshold.

## 1.4.0 (2026-12-02)
- `LabelOptions { harmonicsByAttack }` and `applyLabels (Analysis&, LabelOptions)`: the "no thump under the attack =
  natural harmonic" rule is a bass rule (the owner: "should not be applied to general"). `analyse` takes the options
  (default on: unchanged for Jung and for every existing caller); `applyLabels` re-decides the labels from the stored
  measurements (cheap, no audio), so Sample Cutter relabels when its instrument changes. Off: a note that would have
  been a harmonic gets the next label (slide, vibrato, rise / fall, plain).
- Default results identical (the measuring and the label rules unchanged; only moved into applyLabels).
- Test: the generated G4 harmonic is plain without the rule, every other note keeps its label, and back.

## 1.3.0 (2026-12-02)
- For the owner's sung recordings (Sample Cutter 0.20.0): **wide vibratos are vibratos**.
  - A note whose "departure" is really a vibrato - a run of 6+ swings (15 c+) over the whole note, starting by 0.5 s
    after the departure, covering 45 % of what follows, swinging around a pitch within 1.5 semitones of the start (a
    singer scooping in, or starting a little off) - has no departure: a vibrato around that centre, tuned over the whole
    note (the track's centre if that reading strays). Before: a slide ("C#3-C3"), a rise, or "readings disagree".
  - A strong vibrato (6+ swings, 25 c+) is never a natural harmonic (a harmonic's pitch is fixed by the string): a
    voice has no thump below its attack either.
  - `findVibrato` (the run's swings, depth, rate, start / end, centre) factored out of the note measurement.
- **The bass recordings are unchanged**: all 14 in SAMPLES ALL (PBass, Jazz, Fretless Fingers / Flats / 5 Flats,
  Boutique, Boutique Bridge) analyse identically before / after. Changed elsewhere: the owner's voice recording
  (2026-12-02 12.47.44) notes 13-17 and 20 (now vibratos, C3 / E3 / G3 / C4 / E4 / G4), a G#3 "harmonic" -> vibrato (11.25.30), a D3
  vibrato no longer cut at its release (12.18.36), one note of "2 Wonder Cows" no longer "leaves".
- For Jung: an imported sung recording's vibratos become vibrato zones (kinds), not slides / harmonics; bass imports
  are unchanged.
- Test: a sung G3 scooping from a semitone above into a 90 c vibrato, and an E4 with a 70 c vibrato: both vibratos at
  their pitch, no departure.

## 1.2.0 (2026-11-30)
- **`medianNote` / `medianNoteOrShort` now equal Jung's direct YIN** (`PitchDetect.h`): of an even number of clear
  readings they take the upper middle one (`notes[n / 2]`), as Jung does, not the mean of the two middle ones. Found by
  the Jung thread (0.93.0): 10 of Jung's factory takes tuned 1-15 c differently. The cause was only this: per window
  the FFT YIN equals the direct one (303 of Jung's bass takes, 1777 windows: pitch within 3e-14, clarity within 1e-13,
  no window crossing the 0.85 / 0.8 threshold), and the upper middle reading reproduces all 66 differing takes
  exactly. The mean also gave pitches no window read (two readings an octave apart averaged to a note in between:
  Jung's "Fretless Flats Multi G1 Short 2" read 44.9 instead of 58.8). `pitch::median` (tracks, swings) is unchanged.
- Zone file change (the tuning of some takes; nothing else): on the owner's Downloads recordings every moved take
  went UP by its reading (the upper middle is never below the mean): 5 Flats 25 takes (<= 3.5 c), Boutique 23 (<= 8 c:
  G1 long 4 +8.0, F4 harmonic +7.0, G1 long 5 +4.5, the rest <= 3.8), Boutique Bridge 17 (two slides that glide from
  their first reading +22.8 / +22.5, the rest <= 3.7) and its wide-vibrato C3 at 99.6 s now "unclear" (its readings
  straddle two pitches), Jazz 7 (<= 0.3 c). A dense independent reading of the tuned zones (5 ms hop, plain median
  80 ms - 0.6 s) found the old tuning closer to the root on 11 of these zones and the new on 3, by 1-8 c: neither
  rule is clearly more accurate; 1.2.0 chooses equality with Jung and real readings.

## 1.1.0 (2026-11-30)
- **Zone file change (the owner's decision): rises and falls are kept WHOLE too**, like slides in 1.0.0 (`keptWhole`):
  the pitch move included, 5 ms fade-out, root = the starting note. Only a long plain / vibrato note that leaves its
  pitch as it is released is still trimmed there (12 ms fade). A change for Jung: these zones now hold the move.
  - Measured on the owner's recordings: one zone changed, the 5 Flats D4 rise (0.62 s, starts within 1 c, ends ~2
    semitones up); none of the four recordings has a fall. Everything else as 1.0.0.

## 1.0.0 (2026-11-30)
- First version, extracted from Sample Cutter 0.9.2 (its `Source/Analysis` and the zone half of `Source/Export`):
  loading, finding notes, YIN pitch, kinds (long, short, vibrato, fall, rise, slide, harmonic, chord), double stops,
  end clicks, tuning and levelling, the left-out rules and warnings, the zone set, the Multi .wav + .json (zone
  scheme 2). New: `readZoneFile`, `writeZoneFile`, `keptWhole`, `heldChoiceName`.
- **Zone file change (the owner's decision, for Jung's Groove slides): slide takes are kept WHOLE**, the pitch move
  included (before: cut where the pitch left the note, 12 ms fade). Same start (2 ms before the attack, 1 ms fade-in),
  tuning (root - measured pitch, root = the starting note) and levelling (RMS of the first 300 ms) as every zone;
  5 ms fade-out. Falls and rises are still trimmed.
  - Measured on the owner's recordings: only the slide zones change (5 Flats 18, Boutique Bridge 15). In the Boutique
    file one whole slide's attack became the loudest sample, so the -1 dBFS scaling lowered the whole file 0.22 dB
    (every other zone otherwise identical, within 1.3 LSB of 24-bit).
