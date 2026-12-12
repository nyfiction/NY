# PerKeyPressure

Per-key aftertouch for NY's audio plug-ins: which held key a pressure message belongs to, and a
smoothed, block-size-independent pressure level. Header-only C++ (C++17+), no JUCE or other
dependency, no allocation, real-time safe.

**If you are an AI assistant asked to "use the PerKeyPressure library" in a plug-in, read this
whole file first and follow "Using it in a plug-in" step by step.** It holds lessons that cost
real debugging time; skipping them will reproduce the same bugs.

- Version: **1.0.0** (2026-11-24), extracted from Jung 0.37.1. See `CHANGELOG.md`.
- Owner: the user (NY). Projects that use it: see "Dependents" at the end.
- Location: `Libs/PerKeyPressure` in the NY repository (https://github.com/nyfiction/NY, MIT). Projects reference it by a path
  **relative to their own folder** (`../Libs/PerKeyPressure`), never an absolute path.

## Contents

| Path | What |
|---|---|
| `include/PerKeyPressure.h` | the library: `perkey::KeyRouter`, `perkey::PressureLevels` |
| `tests/PerKeyPressureTests.cpp`, `tests/run_tests.sh` | the library's own tests (no framework); must print `ALL TESTS PASSED` |
| `tools/midimon.swift` | MIDI monitor: lists CoreMIDI sources; `watch` prints every message |
| `tools/virtualkeys.swift` | virtual MIDI keyboard: send notes, channel pressure (MPE style) and poly aftertouch from a script |
| `CHANGELOG.md` | what changed in each version |

## The two ways keyboards send per-key pressure

1. **Poly aftertouch** (MIDI `An note value`): every message names its key. Works whatever the
   host does with MIDI channels.
2. **MPE** (MIDI Polyphonic Expression): each key is played on its **own MIDI channel** and its
   pressure is sent as **channel pressure** (`Dn value`) on that channel, plus per-key pitch bend
   and CC74. There is no key number in the pressure message: the channel is the only link.
   - Measured: the **Arturia PolyBrute 12** sends MPE only (its "poly aftertouch" is MPE; it
     cannot be switched to `An` messages). Even a light touch sends ~80/127, so its pressure
     reaches high values easily.

A plain keyboard with **mono (channel) aftertouch** sends one shared value for all keys.

## What the library does

### `perkey::KeyRouter`: whose pressure is it?
Feed it every note-on/note-off (with the MIDI channel) and every pressure message:
- `polyPressure (ch, note, v)` -> always `keyPressure` for that note.
- `channelPressure (ch, v)` -> `keyPressure` for the one key held on that channel if **exactly
  one** key is held there (MPE, or a single key on a plain keyboard); otherwise `sharedPressure`.
- The key is the one **still held**, not the last one pressed. (Jung 0.36.0 kept "the last
  pressed": after releasing a later key, its pressure went to a key already let go.)
- Channels are 1..16. Call `noteOff` also for a note-on with velocity 0.
- `reset()` in `prepareToPlay` / on transport reset.

### `perkey::PressureLevels`: smoothed pressure -> level 0 / 1 / 2
- Feed `keyPressure (note, 0..1, songSample)`, `keyReleased (note, songSample)` and
  `sharedPressure (0..1, songSample)`. `Source` picks what counts: `off`, `channel` (shared),
  `poly` (per-key), `both` (max).
- One-pole smoothing (default 60 ms) computed in **closed form from the song position in
  samples**, so the result does not depend on host block sizes (realtime == offline bounce).
- `evaluate (songSample)` updates and returns the level: level 1 from `setThreshold` (default
  0.4), level 2 from `setThreshold2` (default 0.8), each switching off `hysteresis` (0.1) below
  its threshold, so a resting hand doesn't flicker. Call it where a change may take effect
  (Jung: on every beat), never "once per block", or the result depends on the block size.
- Use one `PressureLevels` per thing the pressure controls (Jung has two: drums and bass).

The library decides **whose** pressure and **how strong**, never **what it does**. Routing a
key's pressure to a sound, a voice or a pattern belongs to the plug-in.

## Using it in a plug-in (JUCE, step by step)

1. **Include it, relative to the project** (CMake, for every target that compiles the processor:
   plug-in, tests, tools):
   ```cmake
   set(PERKEY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PerKeyPressure")
   if(NOT EXISTS "${PERKEY_DIR}/include/PerKeyPressure.h")
       message(FATAL_ERROR "PerKeyPressure not found at ${PERKEY_DIR} (expected next to the project, in DEV/Libs)")
   endif()
   target_include_directories(MyPlugin PRIVATE "${PERKEY_DIR}/include")
   ```
   Then `#include "PerKeyPressure.h"`. **Do not copy the header into the project**: copies drift
   (a fix lands in one plug-in only).
2. **Declare MPE support** in the `AudioProcessor`:
   `bool supportsMPE() const override { return true; }` (sets `kAudioUnitProperty_SupportsMPE`).
   It is correct and harmless, but measured in Logic it does **not** by itself stop Logic from
   merging channels (see "Hosts").
3. **Route MIDI through the router first**, before any other note handling. Minimal JUCE pattern:
   ```cpp
   // members:  perkey::KeyRouter router;  perkey::PressureLevels levels;
   // prepareToPlay: router.reset(); levels.prepare (sampleRate);
   void handleMidi (const juce::MidiMessage& m, int64_t songSample)
   {
       const int ch = m.getChannel();
       if (m.isNoteOn())       router.noteOn (ch, m.getNoteNumber());
       else if (m.isNoteOff()) router.noteOff (ch, m.getNoteNumber());   // includes velocity-0 note-ons
       perkey::KeyRouter::Event e;
       if (m.isAftertouch())           e = router.polyPressure (ch, m.getNoteNumber(), m.getAfterTouchValue());
       else if (m.isChannelPressure()) e = router.channelPressure (ch, m.getChannelPressureValue());
       using K = perkey::KeyRouter::Event::Kind;
       if (e.kind == K::keyPressure)         onKeyPressure (e.note, e.value / 127.0f, songSample);   // the plug-in's routing
       else if (e.kind == K::sharedPressure) onSharedPressure (e.value / 127.0f, songSample);
       if (m.isNoteOff()) levels.keyReleased (m.getNoteNumber(), songSample);
   }
   ```
   Handle **both** kinds of keyboard: a per-key event must behave the same whether it came from
   poly aftertouch or from MPE channel pressure. (Jung re-sends the MPE case as a poly-aftertouch
   message into its own handler, so one code path serves both.)
4. **Smooth and level with `PressureLevels`** if the plug-in switches things by pressure;
   evaluate at musically meaningful points (beats) or per sample/control tick, never per block.
   For continuous per-voice modulation (a synth voice's filter, say) smoothing per voice may be
   enough; still take the key from the router.
5. **Show it**: a pressure meter per thing it controls (Jung: DRUMS and BASS), with the
   threshold marks. It is the fastest way to see, in the host, whether pressure reaches the
   right place.
6. **Test** (see "Verifying"), and add the plug-in to "Dependents" below.

## Hosts

- **Logic Pro** passes each MPE key's channel to the plug-in only if the instrument track's
  **MIDI Out Channel** (track Inspector, left of the tracks) is **All**. With a channel number
  (e.g. 1), Logic re-sends every key on that channel: the per-key link is lost, and pressure from
  two held keys can only be "shared". Seen in practice:
  - Track > New Software Instrument Track gave **All**; another way of creating a track (a
    deleted and re-created instrument channel, a Multi-Output instrument) gave **1**.
  - The setting is saved with the song; a plug-in cannot change it.
  - Poly aftertouch (`An`) is not affected: it names its key on any channel (checked on a
    channel-1 track).
  - Logic 11 showed no "MIDI Mono Mode" option in the plug-in window for an AU instrument
    (Controls view, View and settings menus checked).
- Tell the user about MIDI Out Channel = All in the plug-in's user guide whenever MPE matters.

## Verifying (what "it works" means)

1. **Library tests**: `tests/run_tests.sh` -> `ALL TESTS PASSED`.
2. **Plug-in unit tests** through the processor, with MIDI built by hand:
   - MPE: key A on channel 2, key B on channel 3; channel pressure on 3 moves only B's target,
     on 2 only A's.
   - One channel, two keys: shared. Then release each key in turn: the pressure goes to the key
     still held.
   - Poly aftertouch on one channel with two keys: each key its own.
   - Results identical at block sizes 512, 1 and random (pressure ramps included).
3. **In the host**, with the meters:
   - `tools/midimon.swift`: `swiftc -O tools/midimon.swift -o /tmp/midimon && /tmp/midimon watch`
     while the user plays shows what the keyboard really sends (MPE = changing channels on `9x`
     and `Dx`; poly = `Ax`). Ask the user to play; any keys will do.
   - `tools/virtualkeys.swift`: build, run in the background, append commands to its file
     (`on 72 2`, `on 40 3`, `cp 3 120`, `pat 40 120 1`, ..., `quit`) and read the plug-in's
     meters. This tests the host's channel handling without the user's hands.
   - Expected: pressing one key moves only that key's meter; check the track's MIDI Out Channel
     if both move together.

## Rules

- Never hard-code the library's absolute path; use `../Libs/PerKeyPressure` from the project.
- Never copy the header into a project; never fork it inside a project. Change it here.
- Keep it header-only, dependency-free, allocation-free and real-time safe.
- Keep plug-in-specific routing out of it.
- **Changing the library**: update the code and `tests/`, run `tests/run_tests.sh`, bump
  `perkey::version` and this README's version line, add a `CHANGELOG.md` entry, commit in this
  folder's git repository, then rebuild and run the tests of **every dependent** (below) and tell
  the user which ones were checked. A change that breaks a dependent is not finished.
- The library has its own local git repository (nothing pushed anywhere). Commit messages end with
  the co-author line the session asks for.

## Dependents

| Project | Since | Uses |
|---|---|---|
| Jung (`DEV/Jung`) | 0.38.0 | `KeyRouter` (MPE + poly), two `PressureLevels` (drums: polyrhythm; bass: variations), evaluated on beats |
| Mug Synth (`DEV/Mug Synth`) | 0.6.0 | `KeyRouter` only (MPE + poly), in a `juce::Synthesiser` subclass: per-key pressure to that key's voice, shared to the channel's held keys; continuous per-voice modulation, no `PressureLevels` |
