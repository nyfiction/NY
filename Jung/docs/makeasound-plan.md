# Jung off JUCE, onto makeasound: the plan (written in step 1, 1.0.1)

The owner's goal: a Jung with no JUCE at all, the same sound, the same AU (`aumu Jung NYsy`), old Logic songs loading
as before. Steps, each reported and approved before the next; never published until Jung is JUCE-free.

## Where Jung stands after step 1 (1.0.1)
Plain C++ now (no JUCE): `Text.*` (text, natural order, file names, note names, files, env), `Zip.*` (bundles, on the
system's zlib), `Platform/Trash.mm`, `KitStore`, `Bundle`, `BuildPaths.h`, `KeyboardRoles.h`, `SampleNames.h`,
`VoiceRoles.h`, `Samples/SampleLibrary`, `SampleManager` (std::thread loader, SampleCore's reader, FLAC through
makeasound's miniaudio), `Importer`, `ZoneEdit`, `Seq/GrooveParser`, `GrooveModel`, `GrooveHolder`, `RetiringHolder`,
the factory Grooves embedded by `cmake/EmbedFiles.cmake`, `Tools/SampleAnalysis.h`, JungTool's analyze / pitch /
import-bass. The engine and sequencer (`Engine/`, `Seq/` players) were already plain.

Still on JUCE outside the window: `PluginProcessor.*`, `Parameters.h` (the APVTS layout), `State.*` and
`Seq/VariationState.*` (the saved state: JUCE's binary XML, ValueTree, gzip), `ToneCheck.*` and
`Content/FactoryLibrary.*` (they drive the processor; FactoryLibrary also uses JUCE's reverb, IIR filters, WAV
writer and Random for the factory content). `JuceBridge.h` crosses over (js / ss / jpath / spath / jvar / svar).
ToneCore links `SampleCore::SampleCore` (the JUCE adapter) though its code uses none: moving it to `SampleCore::Core`
is a ToneCore change (coordinate with the ToneDoctor session first).

## Step 2: the engine out of the JUCE processor (done in 1.0.2)
`Source/JungEngine.*` holds everything (plain C++); `JungProcessor` is a thin JUCE shell that inherits it. Parameters:
`Engine/ParamTable.*` (the 427 in the hosts' order, JUCE's arithmetic reproduced and tested value by value),
`Engine/ParamPort.h` (the shell owns the values; `ParamStore` is the plain store), `Engine/ParameterReader.h`. The song:
`StateXml.*`, `State.*`, `Seq/VariationState.*` write exactly 1.0.1's bytes (tested against 1.0.1's JUCE writer, copied into
the tests). FactoryLibrary and ToneCheck run a standalone engine; `Content/OfflineDsp.*` replaces JUCE's buffer maths,
biquads, reverb, random sequence and hash with identical results; the factory files and the Jungle OG pack are
byte-identical, the golden renders identical. JungTool builds from the plain core (`JUNG_CORE_SOURCES`).
Left for later: ToneCore links SampleCore's JUCE adapter (a ToneCore change, with the ToneDoctor session), the tests'
framework (juce::UnitTest), the window.

## Step 3: "Jung Next" in makeasound's plug-in shell (test identity) - built 2026-12-10, see CLAUDE.md
`makeasound_add_plugin (JungNext ...)`: "Jung Next", AU `aumu Jnxt NYsy`, bundle `com.ny.jung.next`, the generic
editor; never installed by the scripts (copied by hand for checks).

**Outputs (the hard part, written down first).** Jung no longer detects Stereo vs Multi-Output: since 0.23.0 the
OUTPUTS switch (`outMode`, Stereo default / Multi) decides, because Logic treats both instrument versions alike
(0.22.0's measurement: it pulls all buses from both). The pulled-bus counters (`outputBusPulled`,
`followOutputMode` as detection) were removed in 0.23.0; `followOutputMode` now only re-routes when the switch moves.
makeasound's AU fits that model:
- the bus count is fixed by the plug-in's layout (`getBusLayout().outputs.size()`, not writable by the host): Jung
  declares 9 stereo outputs (Main, Out 2..Out 9) and one MIDI input, as now;
- `process()` runs once per render cycle whichever bus Logic pulls first; every bus arrives at full width (a bus the
  host doesn't pull gets silent scratch), and the SDK copies each bus to Logic when it is pulled;
- so Jung keeps routing by the switch: Stereo = every voice and the bass on Main; Multi = each voice on its role's
  output, the bass on Out 9; no enabled / pulled information is needed (none is given).
- Open question, for a test host and Logic: makeasound publishes one channel list built from bus 0 and the element
  count; whether Logic then offers "Multi-Output (9xStereo)" as it does for the JUCE AU must be seen. If it doesn't,
  that is a makeasound AU change (asked of its owner / done in its own repository), not Jung's.
Proof without Logic: an au-check-like host (makeasound's Hosting library) loads Jung Next, sets Multi, pulls all 9
buses and compares each bus with the JUCE AU's (bit-identical), in Stereo and Multi.

**Identity and state.** Parameters from the table under `IdScheme::JUCE` (hostKey = the JUCE ids), versionHint 1, so
auval lists the same ids, names, order, units, flags. New state as makeasound JSON; an old song's ClassInfo
("jucePluginState") reaches `loadForeignState` -> `loadLegacy`, which reads the JUCE binary XML with Jung's own reader
from step 2 (not `Compat::loadJuceApvtsBlob`: Jung's state is more than an APVTS tree). The 0.21.0-0.22.0
`outputs="stereo|multi"` attribute and the pre-0.23.0 rule (Multi if a voice was on Out 2..8) are already in the
restore code and come along. Proof: the host loads an old song's ClassInfo into Jung Next: renders identical, every
parameter equal, the Groove, samples, variations, key tables, keyboards as saved.

**Host sync, MIDI, the rest.** makeasound's AU keeps each event's MIDI channel and sample offset, poly aftertouch,
channel pressure, pitch bend (as floats: SamplePlay's `MakeASoundMidi.h` recovers the 7 / 14-bit values exactly);
Jung's engine takes raw messages, so KeyRouter / MPE work as now. Note: at most 1024 MIDI events per block are
staged (more are dropped). The playhead gives tempo, ppq, bar start, time signature, playing, sample time (Jung's
Clock needs exactly these). The kick-duck timing, LFO sync and the multiple outputs per voice are engine-side and
come along unchanged. The two-keyboard listening (`DeviceListener`, JUCE's MidiInput today) moves to makeasound's
MIDI devices. Known makeasound difference (Chop): the AU's "present preset" is set once at start-up.

**For the owner in Logic (a checklist I'll write then):** Jung Next in Stereo and Multi-Output (9xStereo), switching
between them, OUTPUTS Stereo / Multi, every output strip, your demo songs (Jung Demo, Jung Demo Multi) opened with
Jung Next swapped in, MPE pressure from an MPE keyboard, the second keyboard, presets from Logic's menu.

## Step 4 (after the owner's Logic OK): the window, then the real identity, then no JUCE: DONE in 1.1.0 (2026-12-10)
The window on eacp, following Wuv's kit (`DEV/Wuv/Source/UI/Kit`: copied into Jung, not linked; it may be worth a
shared library - to discuss), screenshot tests kept through headless rendering
(`ComponentHost::renderToImage (2.f)`). Then the real AU identity (`Jung`), the installer and guide, and JUCE removed
(the JUCE folder, JuceBridge.h, the tests' shims; the tests on plain C++). Licences: makeasound vendors the VST3 SDK
(MIT): its notice ships with anything built with it.
