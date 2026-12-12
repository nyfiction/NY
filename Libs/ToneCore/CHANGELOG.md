# ToneCore changelog

## 1.0.0 (2026-12-06)
- First version. `Eq.h`: Jung's bass EQ (LOW, LoMID, HiMID) and 4-pole ladder, moved from Jung 0.115.0 (Jung 0.116.0 plays
  them from here: its 132 golden bass and 140 golden drum renders bit-identical).
- `Profile`: third-octave profile, regions, BS.1770 loudness, pitch clarity. `Targets`: electric / fretless / upright bass,
  from the owner's approved presets measured in Jung. `Suggest`: the owner's rules (LoMID for mud, LOW for too strong a low
  end, HiMID for missing twang, the cutoff when needed), `refine` from a new measurement. `Issues`: ten problems no EQ fixes.
