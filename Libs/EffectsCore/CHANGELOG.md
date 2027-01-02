# EffectsCore changelog

## 1.21.3 (2026-12-30)
Cycle Shaper, the filter's envelope only: a note joined to the one before (a hammer-on) starts it sooner, judged by each cycle's own length
instead of the drawn one, which glides there. And a slide no longer keeps the filter shut: a start that turns out to be its first fret is
taken back within 15 ms. Where the envelope isn't used the sound is 1.21.2's, bit for bit.

## 1.21.2 (2026-12-29)
Cycle Shaper: one plucked note no longer starts the filter's envelope twice. After a pluck the measured pitch glides from the note
before to the new one for up to 0.15 s; what it had reached after 80 ms was taken for the note, and the rest for another one. After an attack
the pitch must now settle first; a note found by its pitch is known at once, so fast runs lose nothing. Where the envelope isn't used
the sound is 1.21.1's, bit for bit.

## 1.21.1 (2026-12-24)
Cycle Shaper: the filter's envelope also starts again at a note that follows another without a break: its pitch settles about a
semitone or more away, its loudness dips and comes back, or the same string is plucked again no louder. A note now shuts the
filter first (4 ms), so its attack always starts from nothing, not from where the envelope was. Vibrato and slow slides stay one note.
The shapes and the slow wave are 1.21.0's, bit for bit, and so is all of the sound where the envelope isn't used.

## 1.21.0 (2026-12-24)
Cycle Shaper only: a slow wave (lfoShape: sine, saw, saw upwards, pulse; lfoRate, lfoDelay, lfoAmount) that moves the first shape's width, the
second's width and its phase about where they are set, in any combination. Every note starts it afresh; within
lfoDelay it speeds up from standstill to its full rate, along an S curve. With
lfoAmount 0, the default, the sound is 1.20.0's, bit for bit. shownLfo for a display.

## 1.20.0 (2026-12-23)
Cycle Shaper: the filter opens by an envelope (attack, decay, sustain, release; started by the gate and by every new attack while the sound
goes on) times how loud the playing is (touch: 0 not at all, 50 as before, 100 a follower: 14 dB under the loudest of late opens nothing).
`open` is its depth. With the new settings as they stand, the sound is 1.19.1's, bit for bit. shownEnvelope / shownStage / shownStageTime /
takeOpened for a display.
A second shape (shape2, width2, phase, every2, stretch2, howMuch2, balance), drawn from the same cycles, up to a quarter of one earlier or later;
at balance 0, the default, it isn't drawn and the sound is as before, bit for bit. showShapes: each shape by itself, for a display.

## 1.19.1 (2026-12-23)
Cycle Shaper, `listen` = low only (made for DeepMorph): a low note takes its new shape after about one cycle and a quarter instead of more
than three (a bass's low E: 27 ms after the pluck, was about 80), and nothing drops out before that. A new attack, or a sound that no
longer repeats at the drawn length, ends the old note at once; the new one is judged by its own sound only, starts inside the running
cycle, and is glided into. With mid and high the sound is the same, bit for bit.

## 1.19.0 (2026-12-23)
Bass Fuzz, additive (made for DeepFuzz): an envelope filter. `Filter` (off / on), `Filter on all` (the fuzz layer only / the whole sound,
before Glue), `Filter cutoff` (Hz, where it rests), `Filter depth` (octaves each note opens it), `Filter emphasis` (%, the ladder's
feedback), and its envelope: `Filter attack`, `Filter decay` (ms), `Filter sustain` (% of the depth), `Filter release` (ms, once the gate
has shut), `Filter touch` (%: how much the playing scales the opening; the string's level against the loudest of the last
seconds, 14 dB under it opening nothing, so a soft note opens it a little and a dying note closes it). A 24 dB ladder low-pass (Filters.h's Ladder24, unchanged); each note's start opens it from where it is. Switching it on or off, or between the
fuzz and everything, fades over 10 ms. Off (as every earlier setting is) nothing of it runs: the sound is the same bit for bit.
`Engine::shownFilterEnvelope / Shape / Stage / StageTime` and `takeFilterEnvelopeHigh` (the highest since the last call) for a display. `Clean top`'s
listed range now reaches 3000 Hz (was 800; the filter itself is unchanged, so the same value sounds the same).
Fix: `Swell` restarted each note by dropping the fuzz in one sample, a click when a note starts while the last still sounds; it now
falls there over a few ms (most of the way in 3.5 ms; at once out of silence). Settings with Swell 0 sound as before, bit for bit;
with Swell, only the first few ms of such notes change.
Cycle Shaper (CycleShaper.h), now built into the library (`src/CycleShaper.cpp`): redraws every cycle of a single-note sound in another shape
(sine, triangle, saw, pulse or its own), also an octave down; no latency. Used by DeepMorph.

## 1.18.1 (2026-12-21)
Channel EQ: two slopes' names: "24 dB (Ladder)" and "12 dB (Bright)". Their places in the list, their sound and saved settings are the same.

## 1.18.0 (2026-12-20)
Channel Compressor, additive: a third `Character`, "Tube (1.5 ms look-ahead)" (made for Ox): a very wide soft knee (Knee x 3.06)
into a clean ceiling at -3 dBFS; the lows (under 247 Hz) and the rest each ridden by their own detector, which follows the wave
with no hold, so the gain ripples inside low cycles (grit in the lows only, levelling off) while higher notes stay clean; over
2 kHz hardly any reduction; nothing split while the two gains agree (the crossovers never smear a hit); peaks caught 1.5 ms
ahead and let go in 2 ms. Threshold, Ratio, Knee, Attack (the highs at a 30th of it), Release, Makeup and Mix apply; the
sidechain filter, external key, stereo link and detector don't. latencySamples() is 1.5 ms in Tube (0 otherwise). A change to or
from Tube is silent until the new path has settled, then fades in over 5 ms. Clean and Smooth: the same sound, bit for bit.

## 1.17.0 (2026-12-20)
Bass Fuzz, additive: `Wave`, the synth layer's waveform (`bassfuzz::Settings::wave`, `waveNames()`; a choice): 0 saw (as before), 1 pulse,
2 triangle, and `Width`, the pulse's (5-50 %, 50 = a square). Every one has its fundamental where the saw's is, so the lock to the string holds,
and about the saw's loudness; a change of waveform fades over 20 ms. `Engine::hear` (the layers heard: a panel's mute and solo) now fades a layer
in or out over 10 ms instead of cutting it. Three fuzz settings: `Mids` (dB at 1 kHz, added to what Tone gives), `Bias` (%: the first
clipping stage pushed off its middle: even harmonics, then a sputtering, choked fuzz) and `Octave` (%: the fuzz fed by the string rectified, an
octave up). `Punch` (%): the clean layer's compressor attack, 4 ms (0) to 60 ms (100): the pluck gets through. With Wave, Mids, Bias, Octave and Punch at 0 and every layer heard the sound is the same bit for bit (DeepFuzz's 15 presets,
rendered). Nothing else changed.

## 1.16.0 (2026-12-19)
`Bass Fuzz` (group "Bass", made for DeepFuzz, the owner's plug-in; `EffectsCore/BassFuzz.h`, listed by bassEffects(), kept out of the
apps' menus), additive: a bass guitar in, a tight synth-like fuzz bass out, with no delay, for playing live. A leveler that judges each
note at its pluck, a gate, then three layers: the bass itself (evened, warmed, low-passed), two saws locked in phase to the string
(until the note is known, the string's own waveform squared off) and a fuzz (two averaged-tanh stages at 4x). `bassfuzz::Engine` is the
whole of it, `bassfuzz::NoteFollower` the pitch follower alone (28-420 Hz, a note known after about two of its periods),
`bassfuzz::LayerTap` every layer's newest moments for a display. Nothing else changed.

## 1.15.0 (2026-12-19)
Deep Bass: Sub over 67 % raises the line Boom holds low notes to, fully at 100 % (with Boom at 75 % the knob did next to
nothing from 67 % up). At 67 % and under, or with Boom off, the sound is the same bit for bit. Nothing else changed.

## 1.14.0 (2026-12-19)
For displays, additive: `deep::liftsFor` (what Deep Bass decides for a note's partials; the effect calls it itself, moved out
unchanged, its sound is the same bit for bit), `deep::responseDb` (what that does over frequency) and
`DeepBassView::balanceDb()` (Smooth's shelf now). Nothing else changed.

## 1.13.0 (2026-12-18)
`Deep Bass` (group "Bass", made for Deep, the owner's plug-in for bass parts that were sung and put through an octaver;
`EffectsCore/DeepBass.h`, listed by the new bassEffects(), kept out of the apps' menus), additive: follows the note and
gives it the part of a bass it lacks. Sub lifts a weak fundamental towards its strongest harmonic, Boom holds down one
that outweighs its note, Harmonics brings partials 2-4 towards a real bass's balance, Smooth evens out what an octaver does
to partials 2-12 (holes, bumps, a buzz that doesn't fall) and keeps the mids' level
against the bass as it was, Octave adds a sine an octave under high notes. Nothing is added
under a four-string bass's low E (41.2 Hz). No delay;
nothing allocated in process(); all at 0 = the input bit for bit. `BassPitch`: the pitch follower on its own (32-190 Hz,
real time). `DeepBassView`: the note and the gains now. Nothing else changed. Tests: 650.

## 1.12.0 (2026-12-17)
`Pop Guard` (group "Resonance", made for Eeq's Voice mode, the owner: "vocalists singing B and P sounds too close to
the mic"; `EffectsCore/PopGuard.h`, listed by resonanceEffects(), kept out of the apps' menus), additive: finds the
thump of a plosive (a blast of air under 60 Hz, or a booming B far over the voice, each starting suddenly) and turns
the low end down with two low shelves only while it lasts; Amount (0 = off) and Frequency (60-300 Hz, 150). Between
pops the output is the input, bit for bit; no delay; nothing allocated in process(). `PopView`: the cut now and the
pops heard. Nothing else changed. Tests: 585.

## 1.11.2 (2026-12-17)
`Resonance EQ`'s live view (`ResonanceView::cutNowDb`, `liveMagnitudeAt`) follows the settings with no sound running
(a host stops calling process() while its transport is stopped; the owner, for Eeq: "after CLEAR the graph's line
keeps showing bands lowered"): a band that is off cuts nothing, a Static band its whole cut, a Dynamic band never
more than its whole cut. Boosts are drawn in the live curve too, and bands 9-12 now show in the views (an
8-band leftover). The sound is unchanged. Tests: 575.

## 1.11.1 (2026-12-17)
`Resonance EQ`: a band's cut starts at 0 dB (was -6), so a cleared band neither cuts nor boosts (the owner, for Eeq's
CLEAR). Bands start off, so nothing sounds different. Tests: 569.

## 1.11.0 (2026-12-16)
`Resonance EQ` (group "Resonance", made for Eeq, the owner's resonance-taming plug-in; `EffectsCore/ResonanceEq.h`,
kept out of builtInEffects() like the channel strip), additive: twelve narrow bands (eight at first; twelve the same day, the owner) (20 Hz-20 kHz, Q 1-40, cut
-24 to +24 dB: they boost too, 0 dB in the middle), each Static or Dynamic (cuts only while its frequency stands out of the sound around it by more than
Threshold: all of the cut 6 dB above it), Depth (scales every cut), Attack, Release, Listen (one band alone, faded in
and out) and Output. The bells are matched (poles mapped exactly, response exact at the band's own frequency, in
closed form so a band re-designs cheaply while it moves) in double precision. BandView and a new ResonanceView (each
band's cut now, how far it stands out, the live curve) for displays. No delay, nothing allocated in process().
The matched design moved from ChannelStrip.cpp into src/Matched.h unchanged: new fingerprints (recorded with 1.10.0)
show Channel EQ, Compressor, Gate and Console Drive sound exactly as before. Tests: 569.

## 1.10.0 (2026-12-14)
`Channel Ducker` (Channel Strip group, made for Ox: a bass ducked by the kick), additive: turns the sound down by
Depth (0-12 dB) while its key (SidechainInput: another track) plays, and back in Release; Attack, Hold and Trigger
(how close to the key's own recent peak it fires, so loud and quiet keys duck alike, no threshold to set). No key, no
change; no delay; nothing allocated in process(). Nothing else changed: no app menu lists it. Tests: 494.

## 1.9.0 (2026-12-11)
More for live displays (made for Ox's panel), additive: `LoudnessMeter` (ITU-R BS.1770 / EBU R 128: K-weighting designed
for any rate, momentary 400 ms and short-term 3 s LUFS, true peak by 4x interpolation; audio thread, no allocation),
`CorrelationMeter` (left / right, 300 ms), `harmonicsOf` (a curve's 2nd and 3rd harmonics for a sine of a given level),
and `DriveView` on Console Drive (its curve at the settings now, its input's peak; the sound is unchanged). A -20 dBFS
997 Hz sine reads -20.0 LUFS in stereo and -23.0 in one channel at 44.1 / 48 / 96 kHz. Tests: 478.

## 1.8.0 (2026-12-11)
Analysis for live displays (`EffectsCore/Analysis.h`, made for Ox's panel; drawing is MeterViews'), additive:
`SampleTap` (the audio thread hands it each block, mono or a stereo pair averaged; a window reads the newest samples;
lock-free, nothing allocated after prepare()), `SpectrumAnalyzer` (Hann-windowed FFT, levels at log-spaced frequencies
with a full-scale sine at 0 dB, instant rise and a set fall, optional tilt so pink noise reads flat; low tones between
bins interpolated), `PeakMeter` (a meter's rise, fall, held peak and clip light). Nothing else changed. Tests: 453.

## 1.7.0 (2026-12-11)
For Ox, the owner's channel-strip plug-in, and the owner's rule from now on: **every effect is fit for plug-ins and
real time**, whoever asked for it. Wuv and Chop sound exactly as before (fingerprints of every changed effect, recorded
with 1.6.1, still match bit for bit); their effect menus are unchanged.
- **Real time, all 42 effects**: nothing allocates in process() any more, with every setting moving. The fixes: the
  EQs and filters (no vectors per block), Compressor and Brickwall (a fixed-size sliding queue, `SlidingQueue` in
  Dsp.h, instead of std::deque; Brickwall's buffers made for the longest look-ahead in prepare()), Click Removal (its
  repairs take a `std::pmr::memory_resource`: the live preview gives them an arena made in prepare(), reset every
  chunk; their per-click arrays are made once), and **fx::Buffer views** (up to 16 channels: no allocation, so a
  plug-in can wrap the host's audio every block). Tests count allocations in every effect as a host drives it.
- `Effect::latencySamples()` (new, default 0): Brickwall (look-ahead + 32), Click Removal's preview (10240), Channel
  EQ with a Vintage filter (31), Channel Limiter by mode.
- Brickwall: the in-between points aren't measured while the loudest sample in reach, times the interpolation's
  largest gain, stays under the ceiling (the result is the same): 3.5 % -> 0.24 % of a core under the ceiling.
- **Channel Strip** (src/ChannelStrip.cpp, header ChannelStrip.h; `channelStripEffects()`, kept out of
  builtInEffects()), with the interfaces SidechainInput (key input), DynamicsView (curve and live levels) and BandView
  (each EQ band's response):
  - **Channel EQ**: HPF and LPF (6, 12, 18, 24, 36, 48 dB clean Butterworth; Mug Synth's 12 dB (Bright), 24 dB (Ladder) and
    24 dB Vintage, with resonance, and high-pass versions of them), Low and High (shelf or bell), Low-mid and High-mid
    bells, Q style Proportional (analog) or Constant, Output. Matched sections (poles mapped exactly, response fitted
    to the analog curve): within 1.6 dB of analog up to 20 kHz at 44.1 kHz (the cookbook's: ~9 dB off at the top);
    cuts and high-shelf boosts made by inverting the section whose poles are lower. Settings glide (20 ms); a shape or
    type change, or switching a filter, cross-fades; flat is bit-transparent.
  - **Channel Compressor**: threshold, ratio, soft knee, attack, release, auto release, peak (held 10 ms: no ripple)
    or RMS, feed-forward or feedback, sidechain high-pass, external key, stereo link, makeup, auto makeup, mix.
  - **Channel Gate**: gate (hysteresis, hold, range) or expander (ratio); key high- and low-pass, external key, listen.
  - **Console Drive**: Console, Tube, Tape, Iron; at twice the rate through a polyphase IIR half-band (almost no delay;
    aliases ~100 dB down; flat within 0.01 dB to 20 kHz).
  - **Channel Limiter**: Zero (no delay), Fast (~0.4 ms, true peak within 0.1 dB), Brickwall (the library's); a mode
    change dips the sound 5 ms out and in.
  Cost at 48 kHz stereo: EQ 0.3 %, compressor 0.3 %, gate 0.04 %, drive 0.3 %, limiter Zero / Fast 0.25 % of a core.
  Tests: 440 checks.

## 1.6.1 (2026-12-10)
For Wuv. Noise Reduction on a whole file (renderWhole, what Apply uses): the spectral denoiser starts open and takes
~100 ms to settle, so a file's first moments went through uncleaned - a burst at the start once a loud chain lifted the
room. It now hears the first 0.5 s mirrored before the start and the last 0.5 s mirrored after the end (no jump where
they meet), both dropped. The streaming process() (preview) is unchanged. Chop doesn't use Noise Reduction. Tests: 213
(the new check - the first 50 ms within 3 dB of the middle - fails with 1.6.0).

## 1.6.0 (2026-12-10)
For Wuv (the owner: every effect chain with zero clipping and zero distortion). Chop doesn't use either changed effect.
- **Brickwall**, a new limiter (Dynamics): true-peak - peaks between the samples are found by a 64-tap windowed-sinc
  interpolation at 8 points per interval - so the output never goes over the ceiling as a D/A converter or MP3 decoder
  sees it; the gain is held at the lowest needed over the look-ahead and smoothed by two moving averages spanning it
  (each change a slow bell-shaped curve, complete before the peak); release Auto (slower the longer and deeper it has
  limited) or set; linked channels; styles Transparent / Loud. Parameters: Gain, Ceiling (dBTP), Release, Auto
  release, Look-ahead (1-10 ms, default 5), Style. Latency look-ahead + 32 samples; renderWhole lines it up. Under
  the ceiling the sound passes bit for bit. Tests (torture: a sine pushed 20 dB, a 12 kHz sine whose samples miss its
  crest by 3 dB, a square wave, lone clicks, noise, one loud stereo channel; ceilings -1 and -6): true peak never more
  than 0.1 dB over by an independent 16x meter; a voice-like sound limited by 10 / 20 dB distorts less than -45 / -40
  dB (16 taps at 4 points first: noise went 2 dB over).
- **Compressor**: the level is the highest peak of the last 15 ms (longer than a cycle of a 70 Hz voice) instead of
  each sample's own, then the attack / release; one level for all channels (linked). The gain no longer moves with
  the waveform's own cycles: in Wuv's chains its distortion fell 3-15 dB. Thresholds still refer to peaks.

## 1.5.0 (2026-12-09)
Mug Synth's stereo output section as header-only, per-sample building blocks (`EffectsCore/StereoBlocks.h`, namespace
fx::stereo), so Mug Synth can keep its own order and couplings while using the library's code: `widen`, `ReadLine`,
`Diffuser`, `ChorusSweep`, `PingPong`, `HallNetwork`. The Stereo Width, Vintage Chorus, Ping-Pong Delay and Hall Reverb
effects are now built on them (the private ReadLine moved into the header). Nothing sounds different: a new test keeps an
exact fingerprint of those four effects' output, recorded with 1.4.0 before the change, and Mug Synth 1.1.2's renders on
the blocks are bit-identical to its own code. Tests: 179 checks.

## 1.4.0 (2026-12-09)
For Chop, which now takes its effects and limiters from here: the Look-ahead Limiter's Ceiling reaches -60 dB (was
-24; Chop's brickwall limiter follows its Volume down to -60), and `Effect::takeLowestGain()` (default 1 = none): a
dynamics effect's deepest gain since it was last asked, for a meter; the Look-ahead Limiter reports it. Additive:
every existing result is unchanged (the tests' references pass).

## 1.3.0 (2026-12-09)
fx::Buffer grows what Wuv needs now that it is Wuv's own audio buffer too: `clear (from, n)` (every channel), `addIn`
with a gain, `reverse`, `peak (from, n)` (every channel), `rms`, and `resize (... keep)` shrinking without new memory.
Additive: nothing else changed (the tests' references pass).

## 1.2.0 (2026-12-09)
Mug Synth's filters as header-only building blocks (`EffectsCore/Filters.h`, namespace fx::filters), so Wuv and later
Mug itself use the same code: Ladder24, VintageLadder24, SynthLowPass12, HighPass12, Crossover24, HalfBand,
Upsampler2x / Downsampler2x, Xorshift32, SlowDrift - bit-identical to Mug Synth 0.34 (checked with swept cutoff and
resonance; reference outputs in the tests). Wuv's effects on them: Ladder Filter gets a Vintage style and a Drive
control (0 dB = as before), Synth Low-pass (12 dB) is new, Vintage Chorus's split uses Crossover24. Tests: 167 checks.

## 1.1.0 (2026-12-09)
Written to look like nobody's but its own (the owner: Wuv's web version exposes code, so nothing may seem copied from
JUCE): fx::Buffer's methods renamed (numChannels / numFrames, readChannel / writeChannel, channelPointers,
sampleAt / setSampleAt, resize, multiply, copyIn / addIn, peak); comments describe each algorithm by its standard
name. Sound unchanged.
14 effects from the owner's instruments (src/AppEffects.cpp): Chop's Guitar Drive, Guitar Chorus, Guitar Delay, Plate
Reverb and Look-ahead Limiter; Mug Synth's Stereo Width, Vintage Chorus, Ping-Pong Delay and Hall Reverb; Jung's Soft
Drive, State-Variable Filter, Ladder Filter (with Mug Synth's as its Saturated style), Bass EQ and Bass Compressor.
Compared with each app's own code on the same audio: identical or within float rounding. Tests: 156 checks.

## 1.0.0 (2026-12-09)
Wuv 0.36.0's built-in effects (21), restoration (noise profile, spectral denoiser, click and mouth-click repair) and
pitch (stretchAudio) moved out of Wuv into a library of their own, without JUCE: fx::Buffer (owning or referring),
std::string parameters, a registry apps extend (addEffectResolver), renderEffect into an app-provided buffer, its own
DSP (cookbook biquads, radix-2 FFT, envelope followers, modulated delay, TPT all-passes, Freeverb). Compared with Wuv
0.36 on voice: identical or within rounding for every effect. Own tests: 98 checks.
