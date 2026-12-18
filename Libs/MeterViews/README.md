# MeterViews

Live displays for audio on eacp, made 2026-12-11 for Ox; meant to be shared (Mug Synth, Wuv, the owner's other apps).
Analysis is EffectsCore's (`EffectsCore/Analysis.h`: SampleTap, SpectrumAnalyzer, PeakMeter); MeterViews only draws.
No JUCE, nothing from makeasound: just eacp's UI (target `eacp-ui`).

| View | What it shows | Fed with |
|---|---|---|
| `EqGraph` | an EQ's whole response (amber, over a soft fill) and each band's own curve, on a log 20 Hz - 20 kHz axis, over the spectrum before (a faint fill) and after (a line); a handle per band: drag = frequency and gain (Shift: finer), wheel = Q, double-click = reset | `totalDb` / `bandDb` functions + `responseChanged()`, `setHandles`, `setSpectrum` |
| `DynamicsGraph` | a compressor's / gate's static curve (and the 1:1 line), the threshold, a dot where the sound is now; to the right, gain reduction over the last 5 s (1.2: `minHistoryWidth` keeps that strip in a narrow graph; the curve is then no longer square) | `curveDb` + `curveChanged()`, `setLive`, `pushReduction` |
| `LevelMeter` | a level bar (green, yellow over -12, red over 0), held peak, clip light, a scale | `setLevels` (e.g. from a PeakMeter) |
| `GainReductionMeter` | gain reduction hanging from the top, held deepest, the number (below the bar, then the caption: 16 px apart, for a panel's label and value lines); 1.5: an optional second reading in its own colour (a stage just before: Ox's DUCK), side by side (its number in place of the caption) or stacked (added up) | `setReduction`, `setSecond` |
| `SaturationView` (1.1) | a saturation curve with a dot where the sound is, and bars for the 2nd and 3rd harmonics it adds | `curve` + `curveChanged()`, `setLive` |
| `LoudnessView` (1.1) | short-term LUFS and true peak; 1.4: the output against the input ("LUFS  +3.1 vs in") | `setValues`, `setDelta` |
| `CorrelationView` (1.1) | left / right correlation, -1 .. +1 (green right, red left; dim when mono) | `setValue` |
| `GateView` (1.3) | a gate's last 4 s: the detector's level (a line), the threshold (dashed), shaded where it turned down, an OPEN / CLOSED light | `push` once a tick, `setThreshold` |

1.6.0: `EqGraph::setHint` / `clearHint`: a lightly shaded band with dashed edges and a dashed cream line (another
spectrum) over the spectrum: Ox shows where a stereo track's two sides cancel and what they would add up to with one
side flipped.

1.3.0 also: `EqGraph::spectrumLabels` (a spectrum-only display labels its side with the spectrum's dB), and a level
meter narrower than its caption centres the caption on its bar (a 12 px meter's "R" was drawn half cut off).

Colours and type come from a `Theme` (default: dark console, amber, teal). Curves are eacp vector shapes, rebuilt only
when what they show changes.

```cmake
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/MeterViews" "${CMAKE_BINARY_DIR}/MeterViews")
target_link_libraries(MyPlugin PRIVATE MeterViews)
```
