# Jung Next in Logic: what to check (the makeasound plan, step 3)

"Jung Next" is Jung running on makeasound instead of JUCE. It sits beside the real Jung (it has its own name and code,
"NY: Jung Next"), so nothing in your songs changes. It shows makeasound's plain parameter window for now: Jung's own
window comes in the next step. Measured already, without Logic: with the same song and the same playing, Jung Next
gives exactly the same samples as Jung on all 9 outputs, Stereo and Multi, and it reads songs Jung saved.

What only Logic can show is how Logic treats it. About 15 minutes:

1. **Find it.** Quit and reopen Logic. On a new Software Instrument track, open the instrument slot: AU Instruments >
   NY > **Jung Next**. Is it there as **Stereo** and as **Multi-Output (9xStereo)**? (Jung offers both. If Jung Next
   offers only Stereo, that is the one thing to tell me: it is a change in makeasound, not in Jung.)
2. **Stereo.** Choose Jung Next (Stereo). The window shows a list of parameters. Play a pattern key (C4) and a bass key
   (E1): drums and bass, as with Jung's "Flats Push". Logic's preset menu (top of the plug-in window) lists Jung's
   presets; pick another one and play again.
3. **Multi-Output.** On a second new track, Jung Next (Multi-Output (9xStereo)). In its parameter list set **Outputs**
   to **Multi**. In the mixer, the + on the track's strip adds the outputs as Aux strips: play C4 and E1; the kick
   should be on the main strip, snare on Out 2, hats on Out 3, cymbals on Out 4, the bass on Out 9.
4. **Saving.** Save the project, close it, open it again: Jung Next comes back with the same preset and outputs (play
   it).
5. **MPE pressure.** With an MPE keyboard (track's MIDI Out Channel = All): hold C4 and E1, press each harder; the drums
   and the bass react separately, as with Jung.
6. **Your songs** stay on Jung: nothing to do. (A song moves to the makeasound build automatically in the next step,
   when it takes Jung's own name and code; tested already in the check tool.)

Tell me what you see at 1 and 3 especially, and anything that sounds or behaves differently from Jung.
