# Wuv

An audio file editor for macOS (Apple Silicon), in the spirit of Sound Forge and ocenaudio: one file per tab, no
multitrack. By NY.

## Using it

**Open** files with File > Open (Cmd-O), the + next to the tabs, or by dropping them on the window. WAV, AIFF, FLAC,
MP3, AAC / M4A, CAF and Ogg open; each file gets its own tab (Ctrl-Tab moves between them).

**Questions** ("Save the recording ...?", "Revert to the saved file?" ...) answer to a button's first letter: S for
Save, D for Don't Save, C for Cancel (Return and Esc as before). Not in windows where you type a name or a number,
and not when two buttons start with the same letter.

**Look around**: the strip at the top shows the whole file; click or drag in it to move. Scroll sideways with the
trackpad or mouse wheel; zoom with Cmd-scroll, a pinch, Cmd-= / Cmd-minus, Cmd-E (the selection) and Cmd-0 (the whole
file). View > Samples shows sample numbers instead of times.

**Select**: drag in the waveform. Shift-click extends, dragging an edge moves it, a double-click selects everything,
Esc selects nothing. In a stereo file, starting the drag in the top quarter of the left channel (or the bottom quarter
of the right one) selects that channel only. With "Snap to zero" on, a selection's ends move to the nearest zero
crossing so cuts don't click. You can also type the start, end or length under the waveform and press Return.

**Play**: Space plays from the cursor (or the selection) and pauses; Shift-Space plays the selection; L turns
looping on and off; Home and End jump. The right-hand column, top to bottom: the transport, in one row (**Record** in red, which
opens the Record window, and **Play / Pause** in green, then Go to start, Stop and Loop); the meters (L and R, the scale
between them; solid up to the average (RMS) level, lighter up to the peak, coloured by the level: teal, amber from
about -9 dB, red near 0; a white peak-hold line; a clip light over each that stays red once that channel clips; the
peak and short-term loudness (LUFS) under them; an **Output Device** button under those, for where Wuv plays the sound: **System Output** (the default: follows the Mac's own setting in System Settings > Sound, also when it changes while Wuv runs) or one device and a stereo pair of its outputs; the sample rate and buffer; devices macOS can't name ("Unknown") aren't listed; your choice is kept; a mono file plays on both sides and shows on both meters; a spectrum of what plays; click the levels to reset the peak and the
clip lights); and **Notes**, where reports
are written (with the time; select and copy, or Clear). On a short window the meters shrink first, and Notes hides
when there is no room for it (notes still collect).

**Edit** (Edit menu): Cut, Copy, Paste (also between tabs; another sample rate is converted), Paste to New Tab,
Delete, Crop, Silence, Insert Silence. Undo / Redo have no limit (Cmd-Z, Shift-Cmd-Z).

**Process** (Process menu; works on the selection, or the whole file if nothing is selected): Gain, Normalize (to a
peak level, a loudness in LUFS or an RMS level; or a ready target: Podcast -16 / -19 LUFS, Audiobook ACX RMS -20 dB,
Streaming -14 LUFS, Apple Music -16, Broadcast -23), Fade In / Out (with four curves), Reverse, Invert, Remove DC Offset, Resample, and
channel changes (to mono, to stereo, swap, keep one). Analyze > Statistics shows the peak, RMS, DC offset and loudness, and checks
the file against ACX (Audible) audiobook rules: RMS -23 to -18 dB, peaks under -3 dB, noise floor under -60 dB.

**Effects** (Effects menu, or the Effects button): Compressor, Limiter, Noise Gate, De-esser; Parametric EQ, Graphic EQ,
High-pass, Low-pass, Band-pass, Notch / Hum Remover; Delay / Echo, Reverb, Chorus, Flanger, Phaser, Tremolo;
Saturation, Bit Crusher. Since 0.38.0 also the effects of NY's instruments: Look-ahead Limiter, Guitar Drive,
Guitar Chorus, Guitar Delay and Plate Reverb (Chop); Stereo Width, Vintage Chorus, Ping-Pong Delay and Hall Reverb
(Mug Synth); Soft Drive, State-Variable Filter, Ladder Filter (Jung's smooth, Mug Synth's saturated or vintage), Bass EQ
and Bass Compressor (Jung); Synth Low-pass (12 dB) (Mug Synth, 0.39.0). Each opens a window with its settings (EQs and filters show their curve). **Preview** plays
the selection in a loop through the effect while you move the sliders; **Bypass** lets you compare; double-click a
slider to reset it. For echoes and reverb, "Let the tail ring past the selection" lets the effect fade out over what
follows (or lengthens the file at its end). Apply is one undo step; Cmd-Y repeats the last effect with the same
settings. Each effect remembers its last settings while Wuv is open. The **De-esser** tames harsh "s" and "sh"
sounds: it turns down only the top of the sound, only while an "s" is there.

**Presets**: the menu at the top of each effect's window has factory presets for **Voice** (podcasts, audiobooks,
voice-over), **Vocals** (singing) and **Mastering**, plus restoration ones, and your own: **Save...** keeps the
current settings under a name (a name you already have is replaced), **Delete** removes one of yours. Your presets
are kept in `~/Library/Application Support/NY/Wuv/Presets.xml`.

**Audio Units** (Effects > Audio Units, one submenu per maker; also in a chain's + Add effect): your installed
Audio Unit effects. Each opens in Wuv's effect window with the plug-in's own controls, its own presets in the preset
menu (and Save... for yours), Preview and Apply like any built-in effect; in chains too, saved with all their
settings. Wuv lists them without opening any of them, so a misbehaving plug-in can't hang the list.
**The skip table** (`Resources/AudioUnitSkipList.txt`, built in) names Audio Units Wuv never loads or shows:
Antelope Audio's (by maker code AAFX, maker name and bundle id). Effects > Audio Units > Skipped... shows what was
skipped and why. Your own additions go in `~/Library/Application Support/NY/Wuv/AudioUnitSkipList.txt` (same
format: `maker-code | AAFX | why`, or `maker`, `bundle`, `plugin`); if a plug-in ever crashes Wuv while loading,
Wuv adds it there by itself and tells you at the next start. Then use "Look for Audio Units again". (Audio Units
v3 and instruments are not supported yet.)

**The toolbar**: the fade buttons draw their curve; the tiny triangle in each one's corner chooses it (S-curve, the
default, Linear, Logarithmic, Exponential; fade in and fade out each keep their own). The **chain selector** with
**Apply** (Shift-Cmd-A) runs a chain on the selection or the whole file and stays chosen, so editing a series of
podcast recordings is one press each (until you choose one, it is "Podcast (peaks -3)"); the small button
beside it opens that chain in the Effect Chain window. In a narrow window the effects (Normalize to the chain's
button) move to a second toolbar row; nothing is hidden. The snap icon (lit = on) is Snap to Zero. The red Record
button at the top right opens the Record window.

**The bottom bar**: the position, Units (time or sample numbers), the selection's start, end and length (type one
and press Return), the three view icons (Waveform / Spectrogram / Split), then Save with its format, rate and bits.

**Effect Chains** (Effects > Effect Chain..., Shift-Cmd-E): several effects one after another, previewed live and
applied as one undo step. Pick a ready chain or build your own: **+ Add effect**, **Edit** a step's settings (its
own presets work there; Done keeps the changes, Cancel puts them back), switch steps on and off, drag the dots to
reorder, x to remove. **Save Chain...** keeps it (with every setting) under a name, in the same Presets.xml. A
**Normalize** step (to LUFS, RMS or peak) measures whatever reaches it, so put it after the compressor and before
the limiter. Cmd-Y repeats the last chain. Ready chains:
- *Voice*: Podcast (peaks -3) (the first in the list and the toolbar's default; the podcast distributors' spec: RMS
  -23 to -18 dB - the chain aims at -20 - peaks under -3 dB, noise floor under -60 dB), Voice-over broadcast
  (-23 LUFS), Audiobook (ACX / Audible). All three are room-matched: they start with a Room
  Tone Analysis step (see below), which sets the high-pass, the first EQ, the noise reduction, the compressor and the
  de-esser (those it has) from your recording (the voice-over's clarity EQ keeps its own settings). Running a room-matched chain
  right after another on the same file asks first ("Room-match it again?"): it would process the recording twice.
- *Vocals*: Vocal polish (pop, rock), Vocal natural (ballads, jazz).
- *Mastering*: Master for streaming (-14 LUFS), Master dynamic (-16 LUFS).
- *Restoration*: Vinyl transfer clean-up.
For an audiobook, run Statistics afterwards to confirm it passes ACX, and keep room tone in the pauses.

**Record** (File > Record..., Cmd-R): choose the input, **Mono** or **Stereo**, and the channels (Stereo
offers only proper pairs - left odd, right even: 1+2, 3+4...; an interface's inputs in banks of 16), or
press **Auto Detect** and make some noise: Wuv listens to every input of your audio interfaces at once and picks the
loudest clear signal (the mic you sing into, not the room mics that hear it too; stereo only as 1+2, 3+4...; the
same rules as Chop, shared with it). While it listens it says which input is loudest and what it makes of it (quiet,
steady - a hum or playback, which never counts - or sounding). Nothing clear on your interfaces in 4 seconds (longer while
something is sounding): it tries the Mac's other microphones for 4 more (built-in, the display's, a webcam's; not Bluetooth or virtual ones). Meters with peak hold (aim for about -12 dB for voice, never red), a rolling
waveform, the time. **Record** / **Stop**: the take is written straight to a WAV (48 kHz / 24-bit, or the sample rate and bit depth chosen in the window, unless the device
can't) in Wuv's own temporary folder and opens in a new tab. It is temporary until you **Save** it: Save asks for its
file name and shows the folder it goes into (your save folder, or ~/Music until you have one; **Change...** picks
another, which becomes the save folder), then writes it there in the bar's format - a name already there gets " 2";
closing it or quitting without saving deletes it (Wuv asks first).
When the Record window opens an input - and again whenever you change the input or its channels - it measures the
room noise from a short snapshot: 0.3 s, starting 0.1 s after the input opens (the quieter half of it; so stay
quiet for that moment). The waveform then says "room noise -58 dB". The thresholds then stay put until the input changes.
While recording, a banner across the waveform warns without stopping the take: **Too loud: clipping** (red; a
sample at full scale, shown for 3 s after the last one), **Noisy room** (amber; the measured room noise over -37 dB;
shown for the first 5 s of a take) or **Too quiet** (amber; the loudest peak of the last 4 s less than 20 dB over the
room noise; a fixed -36 dB when the pauses are digital silence; once the level has been right after it, not again in
that take), each with what to do.
The Record window's waveform is linear, like the main screen's (its scale names 0, -6, -12 dB and -inf at the centre).
Lines on it and across the meters show where
the warnings start: red at 0 dB (clipping), light-blue dashed for too quiet (20 dB over the measured room noise) and
grey dashed for a noisy room (-37 dB).
**Stop** closes the Record window and takes you back to the new tab. macOS asks once whether Wuv may use audio inputs.

**Generate** (Process > Generate...): a sine / square / sawtooth / triangle tone, white / pink / brown noise, or a
sweep, at a level and length you choose; it replaces the selection, or goes in at the cursor, or into a new tab if
nothing is open. **Paste Mix** (Edit, Opt-Cmd-V): the clipboard mixed into the audio at the cursor, each at its own
level (a voice over music). **Pencil**: zoom in until you see the samples, hold Option and draw to redraw them (a
click repaired by hand); one undo step.

**Several ranges at once**: **Cmd-drag** adds another range to the selection (Cmd-click inside one removes it; a
plain click starts over); the status bar shows how many and their total length. Then, as one undo step: Gain,
Normalize (**each range on its own**: level phrases), fades, Reverse, Invert, DC, Silence, every effect and chain
(each range through it, without tails), Delete / Cut (all removed; markers in between move correctly), Copy (the
ranges joined), and **R** makes one region per range (then Export Regions writes each to its own file). Crop and
Time Stretch work on one range.

**Click Removal** rebuilds short digital ticks sample by sample, and with **Mouth clicks** on (the preset "Voice: ticks
and mouth clicks", used by every voice chain) also turns down tongue and lip clicks in the pauses: a click that starts
at once, is over within 30 ms and has no voice within 0.1 s around it is lowered to the room tone around it, in three
bands (so the room's rumble stays). A final "t" or "k" is left alone (the voice is right before it), and so is a click
touching a word. Pauses gated to digital silence have no room tone to match: nothing is done there. Its preview runs
about 0.2 s late (it judges each click against what's around it); Apply lines everything up.

**Room Tone Analysis** (a chain step: + Add effect): it listens to the pauses between the words (the room tone)
and to the voice, then tunes the High-pass, Parametric EQ, Noise Reduction, Compressor and De-esser steps after it (0.32.0: the first of each; a second EQ keeps its own settings). The high-pass goes up to just under
where the voice starts (never lower than the step's own setting, at most 200 Hz), steeper (48 dB/oct) when the room
hums just under the voice. Narrow cuts go on the room's own steady, narrow peaks (a hum, a fan's or a preamp's
whine), up to two, at most 12 dB, never where the voice is strong, and none when the room is quiet already (under
-75 dB). The noise reduction gets just the amount that puts the room tone under -62 dB once the chain has raised the
level (to RMS -20, plus the compressor's 6 dB lift on quiet parts): 6 dB in a quiet room, up to 30 dB in a noisy one.
The Compressor's threshold goes to the voice's loud-part level (RMS), so a loud and a quiet recording get the same
squeeze; the De-esser's goes 6 dB under it, so an "s" comes down only when it is loud next to this voice (the report
says how far under the voice the louder s's are - measured on the s sounds themselves, 20 ms moments mostly above
4 kHz - and whether the de-esser will act). Pauses gated to digital
silence have no room tone: it then changes nothing. Example: a voice with nothing
under 150 Hz in a room with a 120 Hz hum -> high-pass at ~140 Hz, 48 dB/oct, plus a cut at 120 Hz. **Preview** first analyses the whole selection exactly as
Analyse does (the steps set, the report in Notes), then plays; Apply measures the whole selection again. Its **Analyse** button does it now, on the
whole selection, and sets the steps after it (shown in green, "Tuned by Room Tone Analysis"); every step's line in
the chain window shows its values. After **Apply Chain** the Notes section (bottom right) tells what it found and what the filters did,
measured on the same pauses and voice before and after them: the room tone, each hum or whine, and the voice
(which should not change). Peaks too quiet to hear (under -80 dB) are left alone.

**Batch Process** (File, Opt-Cmd-B): add files, choose the effects (a ready chain such as Podcast or Master
for streaming, or one of yours), then optional normalizing (peak, a loudness target, ACX's RMS), the format, the
folder and a name ending; Start. Each file is processed in turn, its result shown (with its loudness); the
originals are never changed, nothing is overwritten, markers go along.

**Views** (the buttons at the top right, or View menu): **Waveform**, **Spectrogram** (frequency up the side, time
across, level as colour: dark, purple, teal, amber, white for the loudest), or **Split** (waveform above, spectrogram
below, per channel). View > Spectrogram Settings: FFT size (smaller follows quick sounds, bigger separates low
notes), how far down to show (-80 / -100 / -120 dB), log or linear frequency.

**Analyze**: **Statistics** (peak, RMS, DC, loudness, true peak, clipping, loudness range, the ACX check);
**Loudness...** (Shift-Cmd-L), a window that stays open and follows the selection (or the whole file): integrated
loudness, true peak, loudness range, max momentary and short-term, sample peak, RMS, clipping, the short-term
loudness over time, and how it stands against Spotify / YouTube (-14 LUFS), Apple Music and podcasts (-16), mono
podcasts (-19), broadcast (-23) and ACX audiobooks, with how far off it is. **Spectrum...** (Shift-Cmd-F): the
average spectrum of the selection, FFT size and channels to choose; the mouse shows frequency, note and level.

**Markers and regions** (Markers menu, or the flag button): **M** adds a marker at the cursor (or, while playing,
where the playhead is: tap M in time to mark as you listen); **R** makes a region from the selection.
Cmd-Left / Cmd-Right jump to the previous / next marker. They show as purple flags in the ruler ("1 · Intro"):
drag a flag to move it, double-click to rename, right-click to rename, delete, select or play a region.
**Markers and Regions...** (Shift-Cmd-M) lists them all (double-click a row to go there). They follow your edits
(cut before a marker and it moves back; Time Stretch stretches them too), are part of undo, and are saved in WAV
files the standard way (cue points and regions, which Sound Forge and most editors read). AIFF keeps markers but
not regions; FLAC, MP3 and AAC can't hold them, and Save tells you so. **Export Regions...** writes each region to
its own file ("Song - 01 Verse.wav"...) in a folder you choose, in any format, never overwriting a file.

**The save folder**: the first time you Save a file, Wuv asks for a folder (once; a recording's Save window shows it
instead); new files and recordings are saved there, and the Save dialogs start there. The Record window's Change...
and the recording's Save window pick another.

**Save on the bottom bar**: the format (WAV / AIFF / FLAC / MP3 / AAC), the sample rate and the bits (WAV / AIFF /
FLAC) or bitrate (MP3 / AAC), for each tab, starting as the file's own. **Save** writes the file in place when that is
its own format and rate, else asks where. Another sample rate saves a resampled copy (named "... 44.1k"), markers
moved to match; the tab keeps its own audio.

**Save**: Save (Cmd-S) writes WAV, AIFF and FLAC files back in their format. Save As (Shift-Cmd-S) saves as WAV,
AIFF or FLAC (16 / 24-bit with dither, or 32-bit float), MP3 (128-320 kbps or VBR) or AAC (.m4a). Saving an MP3 or
AAC file always goes through Save As, so you choose the quality. Saving never touches the original until the new file
is completely written.

## Building

Needs Xcode's command-line tools and CMake.app. `Tools/build.sh` builds into `~/Library/Caches/NY Builds/Wuv` (outside Google Drive),
runs the tests and makes the installer in `DEV/INSTALLERS`; `Tools/install_local.sh` installs into /Applications.
Recording and Auto Detect come from `DEV/Libs/AudioInputsMS` (since 0.36.0: the makeasound version of
`DEV/Libs/AudioInputs`, which Chop keeps using). The MP3 encoder (LAME) is in `DEV/Libs/lame`, pitch / time (Signalsmith Stretch, MIT) in `DEV/Libs/signalsmith`,
FLAC (libFLAC) in `DEV/Libs/flac`. No JUCE since 0.45.0.
The effects come from `DEV/Libs/EffectsCore` (since 0.37.0: Wuv's effects as a library of their own, no JUCE;
effects from other apps will join it).
makeasound (Eyal Amir, MIT, `DEV/Libs/makeasound`) gives playback (0.35.0), Audio Unit hosting (0.44.0) and, through
its eacp library, the window (0.45.0: Wuv's UI kit in `Source/UI/Kit`); its own dependencies are fetched at configure time into `~/Library/Caches/NY Builds/makeasound/cpm`.
