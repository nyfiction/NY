# PerKeyPressure changelog

## 1.0.0 (2026-11-24)
- First version, extracted from Jung 0.37.1:
  - `KeyRouter`: poly aftertouch and MPE channel pressure -> the key still held, or shared pressure.
  - `PressureLevels`: Jung's `DensityControl` (closed-form smoothing, two levels with hysteresis), now with
    configurable time constant and hysteresis, defaults 0.4 / 0.8.
- Tools: `midimon.swift`, `virtualkeys.swift` (from Jung's debugging of the PolyBrute 12 in Logic).
