# Jung in Logic Pro: test checklist

Everything below was verified by automated tests without a host, except what only Logic can
show. Go through it once per release (about 20 minutes). Note anything odd next to its step.

## 0. Before you start
- Build and install for this Mac, then check with Apple's validator:
  ```bash
  Jung/Tools/build.sh
  ```
  ```bash
  Jung/Tools/install_local.sh
  ```
  ```bash
  auval -strict -v aumu Jung NYsy | tail -3
  ```
  The last line must say `AU VALIDATION SUCCEEDED`.
- Quit Logic completely (Cmd-Q) and reopen it.

## 1. Loading
1. New project, 174 bpm, 4/4. New Software Instrument track: AU Instruments > NY > Jung.
   - The window opens at full size: 8 voice strips, the voice panel, and the sequencer.
   - The footer shows the samples folder (~/Library/Application Support/NY/Jung/Samples, 42 files).
2. Logic > Settings > Plug-in Manager: Jung is listed as "successfully validated".

## 2. Drums and samples
1. A new Jung plays the Classic kit (strips show Drum Kick Classic, Drum Snare Classic, Drum Hihat Closed Classic, … and the break on
   voice 8). Play C0 to G0 (C1 to G1 before 0.29.0). You hear the 8 drums, and each strip's light flashes.
2. Voice 3: Mode = Sample, choose Breaks > Drum Break Jungle 1, Slices = Markers. Change Slice
   while playing E1. Each slice is a different piece of the break.
3. Turn knobs (filter, decay, pan, mod amounts). There are no clicks or crackles while turning.

## 3. Patterns (transport running)
1. Press Play. Hold C4 (pattern 1) just after beat 2. It starts on beat 3, in time with the bar.
2. Press D3 mid-bar. The new pattern starts on the next beat, without a gap or double hit.
3. Press Stop. The pattern stops (latch mode).
4. With the transport stopped, hold C4. The pattern starts at once on Jung's own clock, and
   stops on the next beat when you let go.
5. PATTERN KEYS = Gate. The pattern runs only while the key is held.
6. Try a 3/4 or 7/8 section in the tempo/signature track. The pattern stays aligned to the bars.

## 4. Aftertouch (needs a keyboard with aftertouch)
(Changed in 0.9.0: pressure bends the rhythm; the mod wheel makes the pattern busier.)
1. Hold C4 (Two-Step Verse 1) and press lightly (past LEVEL 1, 15 %): on the next beat the hats
   and ride turn into triplets, kick and snare stay straight. The meter reads "polyrhythm: 3s".
2. Press harder (past LEVEL 2, 35 %): kicks, snares and break chops move to big triplets (3 per
   2 beats); every 4th bar they spread 3 across the whole bar. The meter reads "extra".
3. Ease off a little: each level holds until the pressure falls 10 % below its mark; release fully
   and it goes back to straight on a beat.

## 5. Recording, variations, bounce
1. Record 16 bars of pattern keys into a MIDI region (switch patterns a few times).
   VARIATION = 60%.
2. Play it twice. Both passes sound identical (variations are stored, the pads show "N var").
3. File > Bounce > Project or Section, Offline, then once more Realtime. Import both bounces,
   invert the phase of one (Gain plug-in) and play them together: the result should be silence.
4. Press "clear" on a pattern's pad. That pattern varies differently on the next pass.

## 6. Save and reopen
1. Save the project, quit Logic, reopen. Same sound (play the 16 bars), same Groove, same
   samples, same variations. The window shows no red load report.
2. Save a Logic preset (patch) of Jung and load it on a new track: same sound.
3. Temporarily rename the samples folder and reopen the project. Voice 3 shows a red "!", the
   top bar shows the load report, and nothing crashes. Rename it back.

## 7. Groove editor
1. EDIT GROOVE: click cells in pattern 1 while it plays. Changes are heard at once; Undo works.
2. Save as User Groove (rename it first). Open a new Jung instance: it's in the Groove menu
   under "User".

## 8. Multi-output
1. Create the instrument as "Jung (Multi Output)". In the mixer, use the + on the channel strip
   to add the aux outputs.
2. Set voice 1's OUTPUT to Out 2. The kick moves to the aux channel.
3. A plain stereo instance with a voice set to Out 2: that voice still plays on Main.

## 9. Stress
1. Buffer size 32 and 1024 (Logic > Settings > Audio): no dropouts at 174 bpm with all 8
   voices busy.
2. Loop a 2-bar cycle for a minute while switching patterns: stays in time, no stuck notes.

## 10. Presets and the sample filter (0.3.0)
1. A new Jung opens on "Classic Jungle" (top bar menu, and Logic's preset menu in the plugin
   header). Play C4..B4 at 166 bpm: sampled break, ride, ringing snare.
2. Pick each preset from the top bar menu, then from Logic's menu: the Groove and kit change.
3. Save the song, reopen: the same preset name and sound (your own tweaks kept).
4. Select a sample voice: turn LO-PASS down slowly with RESO at 0, then at 0.7. It should get
   darker smoothly, with a resonant peak but no whistling or clicks. PITCH +12 = an octave up.
5. (0.4.0) Pick **Pushy** at 180 bpm: keys C4..B4. Patterns 4, 7, 8, 11 roll and stutter
   with pressure; 9 and 12 go double-time. Check the 32nd snare bursts are tight, not flammy.
6. (0.4.0) Classic Jungle and Amino Jungle (Acoustic Kit) now play real drums: compare with the
   0.3.0 sound and say which kit pieces don't fit.
7. (0.5.0) The PLAY AT box shows each preset's tempo and meter. In Classic Jungle and Pushy, press
   harder: level + adds kicks and snares off the backbeat, level ++ adds drags and a closing roll.
8. (0.25.0) Meters: in Logic's Signature track put 3/4 at bar 5, 5/4 at bar 9 and 7/4 at bar 13. Hold C4
   from bar 1: PLAY AT shows 4/4, 3/4, 5/4, 7/4 as the bars pass, and every bar sounds written for its
   meter (7/4: snares on 2, 4, 6). Open EDIT GROOVE: the METER tab follows. Bounce: it matches playback.
9. (0.6.0) While a pattern plays, pick other kits in the KIT menu (under the voice strips): the
   pattern keeps playing, only the sound changes. Change a knob: the menu says "(edited)". SAVE KIT,
   then open a new Jung, pick a preset and choose your kit from "User kits".
10. (0.7.0) Pitch wheel: hold a long sound (ride, a break slice) and bend: it follows live, ±12
    semitones by default (PITCH WHEEL, in MASTER VELOCITY + WHEELS). Mod wheel: with a pattern playing, move it up
    from the middle (busier) and down (thinner, only the backbone at the bottom); the mod wheel meter
    shows it. Record wheel moves and bounce: the bounce must match playback.
11. (0.9.0) Mod wheel at the bottom = the pattern as written; push it up: busier (it defaults to
    "Up = busier" now). Aftertouch: section 4. On Pushy's edit patterns (4, 7, 8, 11 and Kick
    Scatter) the polyrhythm uses quintuplets. In 3/4, every 4th bar at level 2 is a hemiola (2 over 3).
12. (0.9.1) Push the mod wheel to the top (past the accent marks of the mod wheel meter): on the next
    beat, roll patterns (Two-Step G3, Pushy's edits) roll x2 then x4, and double-time patterns
    (Two-Step F#3) play twice as fast. Busy patterns just get busier.
13. (0.10.0) A new Jung opens on Pushy. Try the all-synth presets Techstep (Synth) and Neuro Rollers
    (Synth) at 174 bpm and say which drums need work.

14. (0.13.1) Play Logic (and record): hold C4, then let go. The pattern stops on the next beat,
    the same as with Logic stopped. This holds in old projects too (Latch mode is gone).
15. (0.15.0) SWING (PATTERNS section): with Two-Step chorus 1 (D#3) playing, turn it from straight
    to 66 %: from the next beat the 16th hats shuffle, the kick and snare don't move. Try the presets
    Jazzstep (Acoustic Kit) (62 %) and Shuffle Jungle (57 %). Automate SWING, then bounce: the bounce
    must match playback. Pick any other preset: SWING goes back to straight.

## Results
| Step | OK? | Notes |
|---|---|---|
| 1 | | |
| 2 | | |
| 3 | | |
| 4 | | |
| 5 | | |
| 6 | | |
| 7 | | |
| 8 | | |
| 9 | | |
| 10 | | |

## 0.29.0: the bass
1. Insert Jung as **Multi-Output (9xStereo)** (Logic should now offer 9xStereo), set the outputs menu to
   Multi-Output and add the channels (+). The bass is on Out 9.
2. Pick Pushy. Hold C4 (pattern 1): the drums play, the bass stays silent (Latch: no bass key yet).
3. Press E1 (one key): from the next beat the fretless walks in E (Pushy's own Dorian). The bass strip says "E".
4. Press C1+E1+G1 together: C major from the next beat; C1+D#1+G1: C minor; add C#2: Phrygian. The strip names it.
5. Press A1, then C2 and E2 while A1 is held: A minor (the lowest key is the root).
6. Switch KEYS to Hold: the bass plays only while bass keys are held, and stops on the next beat after the release.
7. Aftertouch to LEVEL 2: the kicks move to big triplets and the bass notes that sit on kicks move with them.
8. Mod wheel up: extra bass notes (octave jumps, approach notes). Pitch wheel: the bass bends with the drums.
9. Try every preset: each kit has its own bass (sub, Reese, acid, growl, fretless). Listen to the balance.
10. EDIT GROOVE: the last row is the bass; add, lengthen and right-click notes; set BASS scale and register.
11. Bounce offline and in real time: the bass is identical (null test), like the drums.
