# SampleCore

Turns a recording of an instrument (made for bass: one WAV with many notes: long, short, vibrato, slides, double
stops...) into **zones**: finds every note, reads its pitch, sorts it into a kind, and builds the multi-zone sample
NY's projects play (the "Multi" .wav + .json, zone scheme 2). Plain C++20 since 2.0.0 (no JUCE, no other
dependency; its own JSON and WAV / AIFF reading and writing), plus optional JUCE versions of the file functions for
apps on JUCE and FLAC reading through the app's miniaudio; no UI.

**If you are an AI assistant asked to work on SampleCore or to use it in a project, read this whole file first.**

- Version: **2.0.1** (2026-12-09); 1.0.0 was extracted from Sample Cutter 0.9.2. See `CHANGELOG.md`.
- Owner: the user (NY). Projects that use it: see "Dependents" at the end.
- Location: `Libs/SampleCore` in the NY repository (https://github.com/nyfiction/NY, MIT), next to the apps that use it.
  Projects reference it by a path **relative to their own folder** (`../Libs/SampleCore`), never an absolute path.
- **Only one thread (session) changes SampleCore at a time.** Before changing it, make sure no other session is
  working on it; tell the owner when you are done so another can take over.

## Contents

| Path | What |
|---|---|
| `include/SampleCore/SampleCore.h` | everything below, and `samplecore::version` |
| `NoteName.h` | MIDI <-> "C#2" (sharps only, C4 = 60, E1 = 28) |
| `Audio.h` | `loadAudio`: a WAV / AIFF (FLAC with SampleCore::Flac) decoded to floats, with its rate, depth, float flag |
| `Json.h` | 2.0.0: `json::Value` (null, flag, whole, real, text, list, object in order), `json::toText`, `json::parse` |
| `Juce.h` | 2.0.0: the file functions with JUCE types, as before 2.0.0 (only in `SampleCore::SampleCore`) |
| `Pitch.h` | `pitch::yin` (FFT difference), `medianNote`, `medianNoteOrShort`, `powerSpectrum` |
| `Chords.h` | 1.8.0: `ChordInfo`, chord qualities and names, `detectChordInfo` (a take's chord), `identifyChord` (keys' chord) |
| `Analyser.h` | `analyse`: the notes, each measured and labelled; `findNotes`, `detectChord`, `findEndClick`, `warnings`, kinds |
| `Zones.h` | `zoneTags`, `renderZones` / `renderTakes` (the `ZoneSet` in memory), `writeZoneFile` / `readZoneFile`, `dsp::resample` / `highPass` / `fade` |
| `Files.h` | `writeWav`, `writeText` (via a temp file, then moved over; \r\n line endings), `toJson` |
| `src/` | the code |
| `tests/SampleCoreTests.cpp`, `tests/run_tests.sh` | the library's own tests; must print `ALL TESTS PASSED` |
| `tests/ToneGen.h`, `tests/TestRecording.h` | generated test notes with known answers (dependents' tests use them too) |
| `CMakeLists.txt` | the targets: `SampleCore::Core` (plain), `SampleCore::SampleCore` (+ JUCE), `SampleCore::Flac` |
| `tests/NoJuce.cpp` | 2.0.0: Core built and run with no JUCE at all |

Everything is in `namespace samplecore` (pitch functions in `samplecore::pitch`, DSP in `samplecore::dsp`).

## How it works

### 1. Notes (`findNotes`)
5 ms RMS frames of the mono mix. An onset = a frame >= 2x the loudest of the frames 15-25 ms before it, above -36 dB
of the file's peak and -70 dBFS, 80 ms after the last onset, backed up to the start of its rise. The attack = the
first sample >= -30 dB of the note's peak; the end = 40 dB under its envelope peak (searched from the peak), or the
next onset.

### 2. Measuring (`analyse`)
- **Pitch track**: the mono mix low-passed and decimated to ~12 kHz, YIN 28-1000 Hz, 80 ms windows every 10 ms from
  30 ms in (72 ms every 5 ms for notes under 0.2 s), only while the note is above 10 % of its peak; clarity >= 0.8 =
  clear. Octave errors folded within a note and across neighbouring notes.
- **Tuning**: Jung's `medianNoteOrShort` at full rate over the first 0.6 s (or to where the pitch leaves); root = the
  nearest note, `cents` = + sharp. No reading, or more than half a semitone from the track = **unclear** (left out).
- **Leaving the note** (`departure`, seconds from the onset): 40 c off and staying off, reaching 70 c. After it: a new
  pitch held 150 ms+ = **slide** (`slideTo`); else **rise** / **fall** by the sign of `departureCents`. Scoops into
  the note and small intonation corrections that then hold are not departures. A long note leaving after 0.6 s (its
  release) stays plain (`departureAtRelease`).
- **Vibrato**: a run of 4+ turning-point swings, 55-250 ms apart, 15 c+.
- **Harmonic**: almost no low thump in the attack (`attackLowDb` <= -27 dB) and root >= G3.
- **Chord** (two strings at once): spectrum peaks explained by two notes a fifth, fourth, major / minor third or
  sixth apart, each with its own tuning (fretless: up to 50 c apart); named by the interval, `chordNotes` = [lower,
  upper], root = the lower, `chordCents` = each note's own, `cents` = their mean. A ringing chord's beats are merged
  back into it (not a re-pluck).
- **End click**: a click in a note's last 150 ms (a mute, the next pluck's finger noise): `endClick`; everything
  written ends 1 ms before it.
- **Left out** (`excluded`, with a `reason`): unclear pitch; 18 dB under the median level (ghost notes).
- **Kinds** (`kindOf`): plain -> "long" (>= 0.6 s) / "short", else "vibrato", "fall", "rise", "slide", "harmonic",
  "chord". `allKinds` gives the order. `warnings`: a pitch with no usable long take.

### 2b. Chord takes (`chordAnalysis`, 1.8.0)
For a recording of chords (Chop's Chords instrument): the notes of `analyse` joined into takes (a strum's strings
arrive 0.1-0.4 s apart: onsets < 0.5 s apart are one take; a quiet noise just before a strum is dropped), each read by
`detectChordInfo`: root, quality, the notes heard, bass, top, position (the notes' mean MIDI pitch), inversion (the
chord tone in the bass), cents. Label chord, root = the chord's rootNote (the root at or below the bass). See `Chords.h`.

### 3. The zone set (`renderZones`, `writeZoneFile`)
See the top of `Zones.h`. In short: every included take, by (root, kind, onset); each from 2 ms before its attack
(1 ms fade-in), tuned by (root - measured pitch), a 20 Hz high-pass, RMS 0.1 over its first 300 ms; **slides, rises
and falls kept whole** (slides since 1.0.0, rises / falls since 1.1.0), root = the starting note; a long plain /
vibrato note leaving its pitch as it is released trimmed there (12 ms fade); the whole
set at -1 dBFS. `zoneTags`: 1 = the held choice's takes (a note's vibrato takes, else its long ones; or the other way
round), 0 = every other. `renderTakes`: the same takes by kind, tag = kind (Sample Cutter's keyboard).

The JSON (one entry of Jung's `library.json`, zone scheme 2): `file`, `slices`, `roots`, `articulations` (only when
both 0 and 1 occur; Jung clamps them to 0..1), `zoneScheme` 2, `kinds`, `chordNotes`, `heldChoice` ("vibrato" /
"plain"), and (1.8.0) `chords` when any zone is a chord take (per zone `{}` or name, root, quality, rootNote, bass,
top, position, inversion, notes, cents, confidence). `readZoneFile` reads it back (a scheme-1 file: kinds -1, no articulations: tags 0).

## Using it in a project (CMake, Unix Makefiles)

**Which target** (2.0.0): `SampleCore::Core` for a project without JUCE (Chop on makeasound; add
`SampleCore::Flac` to read FLAC, with the project's `miniaudio` target), `SampleCore::SampleCore` for a project on
JUCE 9.0.6 (Jung, ToneDoctor: everything as before 2.0.0, plus the plain functions; add it after `add_subdirectory(JUCE)`).

1. **Add it, relative to the project**:
   ```cmake
   set(SAMPLECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SampleCore")
   if(NOT EXISTS "${SAMPLECORE_DIR}/include/SampleCore/SampleCore.h")
       message(FATAL_ERROR "SampleCore not found at ${SAMPLECORE_DIR} (expected in DEV/Libs, next to the project)")
   endif()
   add_subdirectory("${SAMPLECORE_DIR}" "${CMAKE_BINARY_DIR}/SampleCore")
   target_link_libraries(MyTarget PRIVATE SampleCore::SampleCore)   # or SampleCore::Core (+ SampleCore::Flac)
   ```
   The second argument of `add_subdirectory` is required (the folder is outside the project). SampleCore is an
   **INTERFACE** library: its `.cpp` files are compiled into each target that links it, with that target's settings,
   like JUCE's own modules. For a plug-in, link
   it to the shared-code target (`MyPlugin`, not `MyPlugin_AU`).
2. `#include <SampleCore/SampleCore.h>` (or one header). **Do not copy the files into the project**: copies drift.
3. A project may give the names its own namespace (Sample Cutter: `namespace sc { using namespace samplecore; }` in
   `Source/Core.h`).
4. Run SampleCore's tests and the project's own; add the project to "Dependents".

Typical use:
```cpp
samplecore::Audio audio;
std::string error;                                                     // (juce::String with the JUCE versions)
if (samplecore::loadAudio (file, audio, error))                       // file: a std::filesystem::path (or a juce::File)
{
    auto analysis = samplecore::analyse (audio);                       // ~1 s for a 150 s file; run it off the message thread
    auto zones = samplecore::renderZones (audio, analysis, samplecore::HeldChoice::vibratoElseLongPlain);
    samplecore::writeZoneFile (zones, folder / "Bass Multi.wav", samplecore::HeldChoice::vibratoElseLongPlain,
                               audio.bits, audio.isFloat, error);       // + "Bass Multi.json"
}
samplecore::ZoneFile zf;                                               // reading one back
samplecore::readZoneFile (folder / "Bass Multi.json", zf, error);
```

## Verifying

1. `tests/run_tests.sh` -> `NO-JUCE OK` and `ALL TESTS PASSED`. It builds in `~/Builds/SampleCore` (or
   `$SAMPLECORE_BUILD_DIR`; outside Google Drive) with JUCE from `$SAMPLECORE_JUCE_DIR`, else `DEV/Chop/JUCE`, else
   `DEV/Jung/JUCE` (the tests compare the plain files with JUCE's), and miniaudio's header from makeasound's cache
   (`$SAMPLECORE_MINIAUDIO_DIR`; without one the FLAC comparison is skipped).
2. Every dependent's build and tests (below).
3. A change that can move a note, a label or a zone: run it on real recordings (Sample
   Cutter's `SampleCutterTool write <rec.wav> <scratch folder>`, never next to the recordings, never in SAMPLES ALL)
   and compare with the outputs before the change: say which notes / zones changed, and why.

## Rules

- Never hard-code the library's absolute path; use `../Libs/SampleCore` from the project.
- Never copy the code into a project; never fork it inside a project. Change it here.
- Core is plain C++ (2.0.0): no JUCE or other framework in `SampleCore::Core` (tests/NoJuce.cpp checks); JUCE only in
  `Juce.h` / `src/Juce.cpp`. Nothing may look copied from JUCE (the owner: Wuv's web version exposes code): own
  names, own code; the tests compare results with JUCE, never its code. No UI, no app-specific code.
- **The files stay byte-identical to what JUCE wrote before 2.0.0** (JSON text, WAV bytes, samples read): a change to
  the plain readers / writers must keep the PlainFilesTests passing.
- The source recording is only ever read.
- **One thread at a time** changes SampleCore (see the top).
- **Changing the library**: update the code and `tests/`, run `tests/run_tests.sh`, bump `samplecore::version`,
  `project()` in `CMakeLists.txt` and this README's version line, add a `CHANGELOG.md` entry, commit in this folder's
  git repository, then rebuild and run the tests of **every dependent** and tell the owner which were checked. A
  change that breaks a dependent is not finished. A change to what the zone file holds is a change for Jung too: say
  so in the changelog.
- Commit messages end with the co-author line the session asks for.

## Dependents

| Project | Since | Uses |
|---|---|---|
| Chop (was Sample Cutter; `DEV/Chop`, until 2026-12-05 `DEV/Sample Cutter`) | 0.10.0 (1.3.0: 0.20.0; 1.6.0: 0.27.0; 1.7.0: 0.36.0, `Note::processed` for its zone-file presets; 1.8.0: 0.37.0, chords; 1.9.0: 0.38.0, type detection; 1.10.0: 0.40.0; 1.11.0: 0.46.0) | everything: `analyse`, kinds, `renderZones` / `renderTakes`, `writeZoneFile`; its own Cut Notes files, notes.json, log.txt, review, keyboard on top |
| ToneCore (`DEV/Libs/ToneCore`) -> ToneDoctor (`DEV/ToneDoctor`) | - | the analysis (ToneCore); `loadAudio` (ToneDoctor), through `SampleCore::SampleCore` |
| Jung (`DEV/Jung`) | 0.93.0 | IMPORT SAMPLES (`analyse`, `renderZones`, `writeZoneFile`, `warnings`, `noteName`: a bass recording -> a user sample + bass kit), the factory library's zone files (`readZoneFile`; slides whole), and since Jung 0.94.0 (SampleCore 1.2.0) all its pitch reading (`pitch::yin`, `medianNote`, `medianNoteOrShort` behind Jung's `Engine/PitchDetect.h`): its factory basses came out the same within float rounding |
