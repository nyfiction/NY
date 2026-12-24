# Chop (by NY)

Created by Nir Yaniv. (Called Sample Cutter until 0.35.0. In Logic it is **AU Instruments > NY > Chop**; songs that used Sample Cutter open
with Chop.)

A sampler that makes its own samples, in minutes: record (or drop in) an instrument or a voice playing note after note
(made first for bass: one WAV with many notes, e.g. each note held, then played short a few times, then with vibrato)
and Chop finds, tunes and maps every note across the keyboard, ready to play - no cutting or mapping by hand. It can
also write the samples out: one WAV per note, and one multi-zone WAV that Jung can load.

## Using it

0. **Or record one**: **Record...** (Cmd-R) opens the Record panel. Pick the **Input** (every audio device with
   inputs) and, when it has more than one, the **Channels**: one input (mono) or a stereo pair; a device with more than
   16 inputs lists them in banks of 16. It records 48 kHz / 24-bit (or the device's best if it can't). **Save to** is
   your Downloads folder (**Change...** picks another) and **Name** is "Recording <date> <time>" (type your own).
   **Auto Detect** (0.50.0, right of Input / Channels, with an audio interface connected): "Make some noise!" - sing or
   play and Chop picks the loudest input you come in on (a 1+2, 3+4... pair as loud: stereo), not the room mics that
   hear you too; with no interface, the Mac's own input is used.
   The panel listens as soon as it opens: set the input level with the big **meter** (the peak in dB on the right, the
   CLIP lamp; click the meter to reset them) while the **waveform** rolls the last few seconds. Your input and channels
   are remembered for next time (each device keeps its own channels).
   Press **Record**, play (the waveform turns red), press **Stop**, then **Save and Process** (saved as
   "<name>.wav" and opened here for checking) or **Discard** (erased). The first time, macOS asks whether Chop
   may use audio inputs: allow it (System Settings > Privacy & Security > Microphone), or the take is silent.
1. **Open a recording** (**Clear**, right of Open, closes it: back to the empty window; 0.42.0; a long one shows a progress bar while it is processed, until the keys can play, 0.43.0 / 0.47.0): drop a WAV / AIFF / FLAC on the window ("Drag audio file here" while it's empty, with a
   Record button for your own and the **INSTRUMENT** buttons), or File > Open... (Cmd-O). It is analysed in about a
   second. The recording itself is never changed. **Chop guesses what it is** (0.38.0): Drums (hits with no pitch),
   Chords (most takes are chords), Bass (low single notes) or General, and sets that instrument - unless you picked one
   yourself (any INSTRUMENT button: the empty window's, the Play rack's, the Record panel's) and its guess differs:
   then it asks which to use. In Drums, hits whose pitch can't be read are kept, as recorded (they need no pitch).
2. **Check the notes.** The top strip shows the whole recording, each note shaded by its label:
   blue **plain** (long or short), purple **vibrato**, yellow **slide** (to a new note), pink **rise** and orange
   **fall** (the pitch leaves the note as the finger lifts), green **harmonic**, teal **chord** (two notes at once), grey
   left out by you. Click a note to select it, double-click to hear it;
   scroll with the wheel / trackpad, pinch or Cmd + wheel to zoom.
   The middle strip shows the selected note close up: the part that will be written (shaded), its pitch as a yellow
   line (in cents around the note, the dashed lines are a semitone up and down), where it leaves the note, and an end
   click if one was found (it is cut off).
   The list below has every note: time, note, cents off, length, long / short, label, level, vibrato, Include, Play.
   Change what's wrong: the Long and Label menus, the Include box. A dot after the number marks a note you changed.
   Sounds Chop can't use (too quiet, a pitch it can't read, a fragment) are removed from the list, the overview and the
   files (0.49.0); the summary counts them ("5 unusable removed") and log.txt names each one and why.
3. **Warnings** (right): a pitch with no usable long take. Re-record it, or live with it.
4. **Write...** (Cmd-S) shows what will be written and where, and writes:
   - a folder (in Downloads unless you **Change...** it): for a file you opened or dragged in, "Foo Bar.wav", **"Foo Bar
     Notes"** (then "Foo Bar Notes 2"...) holding **"Foo Bar.wav"** (the recording), **"Foo Bar Multi.wav"** +
     **".json"** (the zone file), **log.txt** and a **"Cut Notes"** folder with every single note ("Foo Bass E1 long
     1.wav": its first word, the instrument, the note...) and notes.json; for a take recorded in Chop, **"Chop Bass
     Notes 1"** (named by the instrument it is written in) with "Chop Bass Notes 1 Original.wav", "... Multi.wav" /
     ".json" and Cut Notes "Chop Bass 1 E1 long 1.wav". Folders written before 0.55.0 ("Chop N", "Rec N ...") keep
     their names. **Save and Process** in the
     Record panel does all of this at once (Write then stays off until you change something); writing a recording
     again into its own folder moves its earlier files (never the recording) to the Trash first,
   - one WAV per included note, named like **"PBass Bass E1 short 3.wav"** (first word, instrument, note, kind, take: long, short, vibrato, short fall...),
     cut 4 ms before the note, in the recording's own format,
   - **"<recording> Multi.wav"** and **"<recording> Multi.json"**: the zone file for Jung: every take (each tuned to
     its note, slides, rises and falls whole, a 20 Hz high-pass, equal loudness, -1 dBFS) and its library.json entry, which also says
     each zone's kind and a chord's notes (zone scheme 2). **Held** chooses which long takes Jung marks for held notes:
     a note's vibrato takes where it has one, else its long ones (or the other way round),
   - **notes.json** (every note written, with its pitch, cents, label, level, vibrato, where it leaves the note...)
     and **log.txt** (what was found, written and left out, and why).
   - **a preset** (the Write sheet's **Preset name**; the recording's name by default, or the preset in use, which
     Write then updates): the zone file Chop made (never the recording itself) and every setting, in the category of
     the instrument you wrote it with (General, Bass, Drums, Chords), kept in
     **~/Library/Application Support/NY/Chop/Presets/<name>/**. The **PRESET** menu at the top has a sub-menu per
     category: the factory presets first, then yours (and "Show my presets folder"). Logic lists them in the plug-in's
     preset menu ("Bass: Specta") and saves the one in use with the song, so the song plays it even after the written
     folder and the recording are gone. Opening a preset shows its zones as the notes (you can relabel, leave out and
     Write again). **Factory presets** come with Chop: Bass: Specta; General: Nir Voice (three notes each).
   - **Generated samples** (General, Chords, Bass): where a key would have to shift a sample more than 5 semitones,
     Chop makes one from the nearest recorded sample, shifted with its formants kept (no chipmunk), plus one 5
     semitones below the lowest and one above the highest. They play like recorded ones, show in the samples view on a
     slate ground ("made from ..."), and are written into the zone file and Cut Notes ("... generated 1.wav").

5. **Play it from a MIDI keyboard** before writing: any connected keyboard (side panel, Keyboard: MIDI in) plays the
   takes as they stand, one **kind** at a time (**Play:** long, short, vibrato, fall, rise, slide, harmonic, chord: the
   kinds this recording has), or **Dynamic** (the default): each key's **aftertouch** (press a held key harder; poly
   aftertouch or an MPE keyboard, per key) picks its take: under 10 % the long take, from 10 % the vibrato take
   (crossfaded, without a new attack), from 60 % a played vibrato on top (half a tone wide, the same on every key, widening to a semitone each way as you press harder). In Polyphonic a vibrato take is used only if it was recorded within 2 semitones of the long one; otherwise the long take stays and gets the played vibrato. **Keys & Aftertouch**
   (right of the note close-up, with General) shows every key you hold: its pressure, the 10 % / 60 % lines, and what
   it plays (L long, V vibrato, ~ the played vibrato). A key plays the take of that kind nearest its pitch, pitch-shifted; equal takes in
   turn. Only when no take of that kind is within two octaves does it stay silent, with "Missing: E3 long" shown; the
   panel says which range sounds and which pitches have no take of their own. A key sounds the take an octave below
   it (as Jung), or its own pitch. **Instrument:** *General*, or *Bass*: exactly as Jung's bass plays the zone file (one note at a time with its
   envelope; long / vibrato keys play held takes, short keys short ones, the other kinds as a Groove would ask);
   or *Drums*: as one of Jung's drum voices (C2 plays the first take, C#2 the second... in recording order; one hit at a
   time, each to its end); or *Chords* (0.37.0): the recording is read as chord takes (a strummed guitar chord, a piano
   chord...: each take's root, quality - maj, min, 7, maj7, m7, sus4... -, bass, inversion and how high it sounds, in
   the list, notes.json and the zone file); **one key plays its major chord, several keys the chord they make**: the
   take of the closest chord (the same quality if there is one), nearest in pitch, moved to the chord you play
   (inversions don't matter; types maj, min, 5, 7, maj7, m7, mMaj7, sus2, sus4, dim, aug, 6, m6, add9, dim7, m7b5) - never more than 4 semitones down or 4 up (0.40.0; 0.39.0: 5 / 8): with no take in that range, the
   chord sounds in the octave nearest the take (C1 asked of an E4 take plays C4); keys pressed together (within 25 ms) are one chord; Single / Loop and the Envelope
   work as in General, one chord at a time, always at Speed (0.45.0: Keep length roughened chords); the note list
   shows long / short only (no labels); aftertouch on any key plays a vibrato, as General's played vibrato (0.44.0; Keys & Aftertouch shows it); chord takes loop later and longer, with long crossfades (a strum fades fast; 0.44.0); **Voices** (General): *Polyphonic* (the default: up to 10 keys at once, 6 dB quieter
   and through a limiter, so many keys together never clip; choosing it sets Play to Dynamic) or *Monophonic* (a new
   key takes over the last one); Bass and Drums are always monophonic. **Pitch:** *Keep length* (the default) changes the pitch but not the length; *Speed* plays a take faster for a higher key, so it is
   also shorter. **Single / Loop:** *Single* plays the take once; *Loop* (the default) plays its attack once, then loops the rest smoothly (a crossfade at the seam, the level held) while you hold
   the key. **Now playing** (above the mini keyboard, 0.42.0): the takes sounding; under the keyboard a bar per sounding key (General; one in Bass and Chords; none in Drums) shows how far its sound is moved from its sample: it fills left of its centre line when lower, right when higher, longer the further (an octave fills a half), with the semitones on it. **Envelope** (General or Chords, with Loop; beside the note close-up): off, or **On**: a key skips its take's
   natural attack (it starts where the sound has settled) and the envelope shapes it - Attack, Decay to the Sustain
   level, Release after you let go - set with the A D S R sliders or picked from the ready-made ones (Soft, Pluck, Pad,
   Swell, Strings, Organ, Breath, Fading; moving a slider makes it Custom). The take playing is outlined green.
   **Effects** (0.48.0; under the Envelope, every instrument, all off at first; left to right in the chain's order):
   **Drive** (warm overdrive to distortion, about the same loudness) and its **Tone** (0.48.1: darker / brighter, with
   Drive on), **Chorus** (slow, wide), **Delay** (375 ms ping-pong echoes, darker each time), **Reverb** (a plate-like
   room for guitar: its lows and highs cut, so a bass stays clear); double-click a knob for off; Clear turns them all
   off. Playing only: Write saves the notes without them. Then **Volume** / **Limiter**.

Your changes are saved at once next to the recording ("<file>.samplecutter.json") and come back when you open it
again. Keys: Space play / stop, Up / Down select, Option-X include / leave out, Option-L long / short, 1-8 label (plain,
vibrato, slide, rise, fall, harmonic, chord, unclear), R undo your changes to a note, Cmd-O open, Cmd-R record, Cmd-S
write.

No MIDI keyboard? Click the small keyboard's keys in the Play section, or play from the computer's keys as in Logic Pro
and Ableton Live: A S D F G H J K L ; ' are the white keys from C, W E T Y U O P the black ones, Shift an octave
higher, Z / X the octave, C / V the velocity. The ? beside the small keyboard shows the map.

## Installing

Double-click **Chop-<version>-macOS-AppleSilicon.pkg**. It installs, for all users, the Audio Unit into
`/Library/Audio/Plug-Ins/Components`, the app into `/Applications` and the guide into `/Applications/NY Plug-ins` (it
asks for the Mac's password). Restart Logic: Chop is under AU Instruments > NY > Chop (on a Software Instrument track).
Apple Silicon Macs, macOS 12 or later.
It also holds **Chop - Getting Started.pdf**, a short illustrated guide to using Chop (made from
`docs/guide/getting-started.html` with pictures of the current window by `Tools/make_guide.sh`).

**In Logic** the plug-in plays from the track's MIDI; its window is the same as the app's (no MIDI-in menu: Logic
sends the MIDI). The song remembers the recording and the settings (Instrument, Play, Pitch, Loop, Voices, the octave,
all automatable) and opens the recording again when the song is opened, even before the window is. Recording inside
Logic uses the interface at the rate Logic runs it (it is never changed).

## Credits

Chop was created by **Nir Yaniv**. It is built with:

- **MakeASound** by **Eyal Amir**: the Audio Unit and the app, audio devices and MIDI.
- **eacp** by **Eyal Amir**: the window, its drawing, menus and file dialogs.
- **EA Data Structures**, **esimd**, **miro** and **resembed** by Eyal Amir, which MakeASound and eacp build on.
- Nir Yaniv's libraries **SampleCore** (finding and measuring the notes), **SamplePlay** (playing the samples), **EffectsCore** (the effects and limiters), **AudioInputsMS** (recording and Auto Detect), **PerKeyPressure** (per-key aftertouch), **HeardTime** (displays in time with the sound) and **GuideButton** (the "?" button).
- **miniaudio** by David Reid, **Signalsmith Stretch** and **Signalsmith Linear** by Signalsmith Audio, **miniz** by Rich Geldreich and others and **fmt** by Victor Zverovich and contributors (both inside eacp), and Apple's **AudioUnitSDK**.

Their licences are in "Credits and Licenses.txt" in the installer zip; **Chop > About Chop** shows the credits too.

## For development

The analysis and the zone file come from the shared library SampleCore (`DEV/Libs/SampleCore`), the keyboard's
playing from SamplePlay (`DEV/Libs/SamplePlay`); see their READMEs.
See CLAUDE.md (build: `Tools/build.sh`; install to /Applications: `Tools/install_local.sh`; installer zip:
`Tools/make_installer.sh`).
