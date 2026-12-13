#include "Presets.h"

namespace ox
{
namespace
{
// A preset as a recipe: each step adds the values of one section
struct Recipe
{
    std::vector<PresetValue> v;

    // Filters: high-pass (and low-pass) frequency and slope (0 6 dB, 1 12, 2 18, 3 24, 4 36, 5 48)
    Recipe& hpf (float hz, float slope = 2) { add ({ { "Filters/HPF", 1 }, { "Filters/HPF frequency", hz }, { "Filters/HPF type", slope } }); return *this; }
    Recipe& lpf (float hz, float slope = 1) { add ({ { "Filters/LPF", 1 }, { "Filters/LPF frequency", hz }, { "Filters/LPF type", slope } }); return *this; }
    // EQ bands: gain dB at Hz with Q; low / high are shelves unless bell
    Recipe& low (float db, float hz, bool bell = false, float q = 0.71f)
    { add ({ { "EQ/Low", db }, { "EQ/Low frequency", hz }, { "EQ/Low shape", bell ? 1.0f : 0.0f }, { "EQ/Low Q", q } }); return *this; }
    Recipe& lowMid (float db, float hz, float q = 1.0f) { add ({ { "EQ/Low-mid", db }, { "EQ/Low-mid frequency", hz }, { "EQ/Low-mid Q", q } }); return *this; }
    Recipe& highMid (float db, float hz, float q = 1.0f) { add ({ { "EQ/High-mid", db }, { "EQ/High-mid frequency", hz }, { "EQ/High-mid Q", q } }); return *this; }
    Recipe& high (float db, float hz, bool bell = false, float q = 0.71f)
    { add ({ { "EQ/High", db }, { "EQ/High frequency", hz }, { "EQ/High shape", bell ? 1.0f : 0.0f }, { "EQ/High Q", q } }); return *this; }
    // Compressor: threshold, ratio, attack ms, release ms (0: auto release), knee, detector RMS, Smooth character,
    // sidechain high-pass; auto makeup always (a preset should not change the level much)
    Recipe& comp (float thr, float ratio, float attack, float release, float knee = 6, bool rms = false, bool smooth = false,
                  float scHpf = 20, float mix = 100)
    {
        add ({ { "Compressor/On", 1 }, { "Compressor/Threshold", thr }, { "Compressor/Ratio", ratio }, { "Compressor/Attack", attack },
               { "Compressor/Release", release > 0 ? release : 150.0f }, { "Compressor/Auto release", release > 0 ? 0.0f : 1.0f },
               { "Compressor/Knee", knee }, { "Compressor/Detector", rms ? 1.0f : 0.0f }, { "Compressor/Character", smooth ? 1.0f : 0.0f },
               { "Compressor/Sidechain high-pass", scHpf }, { "Compressor/Auto makeup", 1 }, { "Compressor/Mix", mix } });
        return *this;
    }
    // Gate (expander: ratio, else a gate), threshold, range, attack, hold, release ms, hysteresis, key filters
    Recipe& gate (bool expander, float thr, float range, float attack, float hold, float release, float ratio = 2,
                  float hyst = 4, float keyHpf = 20, float keyLpf = 20000)
    {
        add ({ { "Gate/On", 1 }, { "Gate/Mode", expander ? 1.0f : 0.0f }, { "Gate/Threshold", thr }, { "Gate/Range", range },
               { "Gate/Attack", attack }, { "Gate/Hold", hold }, { "Gate/Release", release }, { "Gate/Ratio", ratio },
               { "Gate/Hysteresis", hyst }, { "Gate/Key high-pass", keyHpf }, { "Gate/Key low-pass", keyLpf } });
        return *this;
    }
    // Drive: 0 Console, 1 Tube, 2 Tape, 3 Iron; amount %; off when 0
    Recipe& drive (float character, float amount) { add ({ { "Drive/On", amount > 0 ? 1.0f : 0.0f }, { "Drive/Character", character }, { "Drive/Drive", amount } }); return *this; }
    Recipe& noDrive() { add ({ { "Drive/On", 0 } }); return *this; }
    // Limiter: gain into it, ceiling; mode 0 Zero (no delay), 2 Brickwall (true peak, delays); style 1 Loud
    Recipe& limiter (float gain, float ceiling = -1, float mode = 0, float style = 0)
    { add ({ { "Limiter/On", 1 }, { "Limiter/Gain", gain }, { "Limiter/Ceiling", ceiling }, { "Limiter/Mode", mode }, { "Limiter/Style", style } }); return *this; }
    Recipe& width (float percent) { add ({ { "Output/Width", percent } }); return *this; }
    // the output level that keeps the preset's loudness about where it came in (measured: OxLab, tune.py)
    Recipe& level (float db) { add ({ { "Output/Level", db } }); return *this; }
    Recipe& quick (float mode, float comp, float gate = -80, float gain = 0)
    { add ({ { "Quick/On", 1 }, { "Quick/Mode", mode }, { "Quick/Comp", comp }, { "Quick/Gate", gate }, { "Quick/Gain", gain } }); return *this; }

    // the LEVEL switch at Lift, with this lift (0.10.0); Quick's SPEED (0 Fast, 1 Normal, 2 Slow)
    Recipe& lift (float db) { add ({ { "Output/Level mode", 1 }, { "Output/Lift", db } }); return *this; }
    Recipe& speed (float s) { add ({ { "Quick/Speed", s } }); return *this; }
    // Quick's LIMITER (0.12.0): 0 Zero (no delay), 1 Fast (0.4 ms), 2 Brickwall (true peak)
    Recipe& quickLimiter (float mode) { add ({ { "Quick/Limiter", mode } }); return *this; }

    // any other setting by its parameter path (the fitted presets: input trim, Q style, order, makeup off)
    Recipe& set (std::string_view path, float value) { add ({ { path, value } }); return *this; }
    void add (std::initializer_list<PresetValue> values) { v.insert (v.end(), values); }
};

constexpr float Console = 0, Tube = 1, Tape = 2, Iron = 3;

std::vector<Preset> make()
{
    std::vector<Preset> p;
    using C = PresetCategory;
    auto preset = [&p] (std::string_view name, C category, std::string_view description, Recipe r)
    { p.push_back ({ name, category, description, std::move (r.v) }); };

    // 2026-12-12 (the owner): 26 presets are fitted to a reference channel strip's presets of the same purpose
    // (Tools/Tuning/fit_presets.py, apply_fits.py): their filters and EQ to its measured curve, their dynamics to its
    // measured gain over time on matching recordings, their level so the loudness stays where it came in. Those
    // recipes are generated (values as fitted). The other presets are Ox's own designs, as tuned in 0.5.0: Warm & Close,
    // Spoken & Podcast, Fingerpicked, both Upright, Kick - Modern / Boom, Drum Bus - Glue, Warm Ballad, Electric Piano,
    // Synth Pad, Mastering, the Quick presets (no counterpart there, or the fit came out no closer).
    preset ("Init", C::mix, "every setting at its default",
            Recipe {});   // every setting at its default

    // .lift (0.10.0, the owner): a preset fitted to the reference strip whose own preset makes a track louder comes at
    // the LEVEL switch's Lift with that preset's lift (the reference's loudness change on the matching recording, Ox's
    // being 0 there; Drum Bus - Impact: the middle of its two levels); Ox's own presets and those whose reference keeps
    // the level (within 1 LU) or lowers it stay at Match
    // ---- Vocals: high-pass 80-120 Hz, mud 250-400 Hz down, presence 3-5 kHz and air 10-12 kHz up; 3-6 dB of
    //      gain reduction, fast to medium attack, 100-250 ms release
    preset ("Vocal - Clean Lead", C::vocal, "full lows at 110 Hz, air on top, moderate levelling",
            Recipe {}.hpf (28.1).low (9.8f, 109, true, 1.06f).lowMid (-1.1f, 354, 1.48f).highMid (0.1f, 3000, 1.50f).high (3.3f, 7280, false, 0.39f).comp (-10.5f, 3.08f, 12, 270).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.7f).level (1.6f));
    preset ("Vocal - Close", C::vocal, "tube colour, fuller lows, a softer top",
            Recipe {}.hpf (80).low (1.5f, 150).lowMid (-2, 400).highMid (1, 3000).high (-1, 12000)
                                        .comp (-26.5, 3, 8, 250, 12, true, true, 100).drive (Tube, 35).level (-2));
    preset ("Vocal - Bright Pop", C::vocal, "bright and dense: low-mids down, air up, heavy compression",
            Recipe {}.hpf (51.7).low (-4.3f, 267, true, 0.41f).lowMid (-1.4f, 761, 0.45f).highMid (0.9f, 5340, 1.07f).high (5.5f, 13500, false, 0.90f).set ("EQ/Q style", 1).gate (true, -75.0f, 19.4f, 0.1f, 0, 250).comp (-30.1f, 7.16f, 3, 150).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Compressor/Makeup", 6.7f).set ("Input/Trim", -0.3f).level (12.0f).lift (1.4f));
    preset ("Vocal - Aggressive Rock", C::vocal, "bite at 3 kHz, iron colour, firm compression",
            Recipe {}.hpf (35.7).low (1.0f, 65.5, true, 0.70f).lowMid (-2.0f, 243, 1.15f).highMid (5.2f, 3170, 0.35f).high (3.0f, 9800, false, 0.63f).comp (-10.6f, 4.22f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.7f).level (-0.9f));
    preset ("Vocal - Rap Upfront", C::vocal, "tight lows, mud out, fast hard compression",
            Recipe {}.hpf (62.2).low (1.2f, 58.3, true, 0.49f).lowMid (-4.2f, 209, 0.61f).highMid (-0.1f, 4600, 0.40f).high (1.7f, 9800, false, 0.71f).set ("EQ/Q style", 1).comp (-12.9f, 7.70f, 3, 220).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 1.2f).level (4.9f));
    preset ("Vocal - Backing Tucked", C::vocal, "low-mids thinned, an expander, slow heavy levelling, wider",
            Recipe {}.hpf (45.8).lpf (15100).low (5.0f, 53.3, true, 0.41f).lowMid (-5.4f, 161, 0.62f).highMid (2.0f, 3130, 0.80f).high (0.3f, 8800, true, 1.00f).set ("EQ/Q style", 1).gate (true, -18.0f, 40.0f, 1.5f, 0, 150).comp (-30.1f, 2.25f, 3, 870).set ("Compressor/Auto makeup", 0).noDrive().set ("Compressor/Makeup", 0.7f).set ("Input/Trim", -0.1f).width (120).level (12.0f));
    preset ("Voice - Spoken & Podcast", C::vocal, "clear speech, a gentle expander, safe peaks",
            Recipe {}.hpf (80).lowMid (-2, 300).highMid (2, 3000).high (1, 10000)
                                            .gate (true, -50, 12, 2, 60, 300).comp (-19, 3.5f, 5, 0, 9, false, false, 100)
                                            .drive (Console, 15).limiter (3).level (-4));
    preset ("Vocal - Quick", C::vocal, "Quick mode (Voice): three faders, a high-pass",
            Recipe {}.hpf (90).quick (0, 6));
    // 0.9.2 (the owner's request): fitted to a reference strip's forward vocal preset on a lead vocal, checked on a
    // voice mix and a tenor (tone 0.2-0.8 dB, dynamics 0.4-1.5 dB from it)
    preset ("Vocal - Light & Present", C::vocal, "lows cut away, low-mids eased, firm levelling: a vocal that sits forward",
            Recipe {}.hpf (26.4).low (-9.2f, 104, false, 0.44f).lowMid (-2.4f, 679, 0.74f).highMid (0.0f, 3000, 1.50f).high (0.0f, 8000, false, 0.71f).set ("EQ/Q style", 1).comp (-26.0f, 4.70f, 30, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Compressor/Makeup", 1.3f).set ("Input/Trim", 0.1f).level (12.0f).lift (2.9f));

    // ---- Guitars: high-pass 80-100 Hz, tubby 200-300 Hz down, bite 1.5-3 kHz; clean ones compressed 2-4 dB with a
    //      slower attack, distorted ones hardly at all (they are compressed already)
    preset ("Electric - Clean", C::guitar, "lows and boxiness out, snap at 3 kHz",
            Recipe {}.hpf (25.4).low (-3.9f, 238, false, 0.71f).lowMid (-5.2f, 389, 0.92f).highMid (1.7f, 2900, 0.50f).high (1.7f, 5660, false, 0.44f).set ("EQ/Q style", 1).comp (-18.0f, 2.68f, 12, 400).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", -0.2f).level (7.2f).lift (4.5f));
    preset ("Electric - Crunch Rhythm", C::guitar, "a deep cut at 300 Hz, light glue",
            Recipe {}.hpf (26.5).low (-0.1f, 131, false, 1.14f).lowMid (-7.8f, 315, 1.00f).highMid (1.6f, 1390, 0.44f).high (0.6f, 14400, false, 0.71f).set ("EQ/Q style", 1).comp (0.0f, 3.51f, 12, 140).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 13.7f).level (-9.3f).lift (3.9f));
    preset ("Electric - High-Gain Tight", C::guitar, "tighter lows, 400 Hz out, softer top, an expander",
            Recipe {}.hpf (43.9).lpf (7610).low (-2.1f, 112, true, 1.19f).lowMid (-0.9f, 1550, 1.11f).highMid (-3.2f, 400, 0.51f).high (0.8f, 6340, false, 0.71f).set ("EQ/Q style", 1).gate (true, -80.0f, 40.0f, 0.1f, 0, 1410).comp (-4.2f, 2.17f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 9.4f).level (-4.8f).lift (3.6f));
    preset ("Electric - Lead Solo", C::guitar, "forward mids at 900 Hz, firm compression",
            Recipe {}.hpf (46.5).low (-2.5f, 125, true, 1.12f).lowMid (1.8f, 908, 3.07f).highMid (1.0f, 3000, 0.92f).high (0.4f, 9800, true, 1.00f).comp (-13.6f, 5.94f, 12, 220).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", 0.6f).level (2.7f).lift (2.1f));
    preset ("Acoustic - Strummed", C::guitar, "body at 50 Hz, 230 Hz out, slow even levelling",
            Recipe {}.hpf (50.1).low (3.7f, 47, true, 0.62f).lowMid (-4.3f, 229, 0.40f).highMid (-1.4f, 1400, 0.68f).high (-0.5f, 7370, false, 0.71f).set ("EQ/Q style", 1).gate (false, -80.0f, 0.0f, 1.5f, 0, 400).comp (-12.3f, 2.29f, 3, 970).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", -0.4f).level (6.2f));
    preset ("Acoustic - Fingerpicked", C::guitar, "gentle and open, the notes kept natural",
            Recipe {}.hpf (70).low (1, 120).lowMid (-2, 300).highMid (1, 2500).high (2, 12000)
                                           .comp (-29, 2.5f, 20, 200, 12, true).drive (Console, 10).level (-1));
    preset ("Guitars - Quick", C::guitar, "Quick mode (Guitars): three faders, a high-pass",
            Recipe {}.hpf (90).quick (1, 6));

    // ---- Bass: a gentle high-pass under the fundamentals (30-40 Hz), weight 60-100 Hz, mud 250-350 Hz down,
    //      definition 700 Hz-2.5 kHz; 3-6 dB of gain reduction
    preset ("Bass - Direct", C::bass, "weight, growl at 1.6 kHz, steady level",
            Recipe {}.hpf (23.3).lpf (7790).low (2.5f, 88.5, true, 1.26f).lowMid (-1.1f, 625, 0.70f).highMid (4.2f, 1590, 0.61f).high (4.5f, 7500, true, 0.49f).set ("EQ/Q style", 1).comp (-34.1f, 2.50f, 12, 130).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 4.5f).level (9.8f).lift (2.1f));
    preset ("Bass - Round & Deep", C::bass, "deep lows at 50 Hz, soft top, heavy levelling",
            Recipe {}.hpf (24.5).lpf (11100).low (10.8f, 47.6, true, 1.00f).lowMid (1.2f, 154, 0.50f).highMid (-0.1f, 2500, 0.50f).high (0.0f, 8000, true, 1.00f).gate (false, -80.0f, 40.0f, 0.1f, 0, 1250).comp (-40.0f, 2.26f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 10.2f).level (8.3f).lift (4.4f));
    preset ("Bass - Growl", C::bass, "upper-mid grit, fast firm compression",
            Recipe {}.hpf (26.5).lpf (13100).low (4.1f, 119, true, 1.26f).lowMid (2.2f, 584, 1.47f).highMid (2.5f, 2320, 1.59f).high (2.2f, 5970, true, 0.70f).gate (false, -75.2f, 0.0f, 1.5f, 100, 400).comp (-13.7f, 5.36f, 3, 160).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", 1.1f).level (-2.2f).lift (2.8f));
    preset ("Upright - Natural", C::bass, "less boom, finger detail, gentle control",
            Recipe {}.hpf (40).lowMid (-2.5f, 250, 1.2f).highMid (2, 1500).high (1, 5000)
                                     .comp (-24.5, 3, 25, 300, 12, true, true).drive (Tape, 15).level (-1));
    preset ("Upright - Focused", C::bass, "tighter lows and a clear note at 800 Hz",
            Recipe {}.hpf (50).lowMid (-3, 200, 1.5f).highMid (3, 800, 1.2f).high (2, 4000)
                                     .comp (-25, 4, 15, 200, 6, true).drive (Tape, 20).level (-1.5));
    preset ("Bass - Synth & 808", C::bass, "presence at 2 kHz, sub kept, firm control",
            Recipe {}.lpf (17800).low (-0.4f, 49.9, false, 0.71f).lowMid (0.4f, 715, 1.47f).highMid (1.5f, 2180, 0.99f).high (-2.2f, 9080, false, 0.71f).set ("EQ/Q style", 1).comp (-15.4f, 6.62f, 12, 120).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).level (3.5f).lift (2.5f));

    // ---- Drums: gates fast in, closing within an eighth note, thresholds in the low -20s (a close mic's spill at
    //      -18 LUFS sits around -30 .. -40 dBFS: lower them for a quieter room, raise them for a loud kit); kick weight 50-80 Hz, box 300-450 Hz down, beater
    //      3-5 kHz; snare body 150-250 Hz, ring 400-600 Hz down, crack 3-5 kHz; overheads high-passed, gently
    //      compressed; rooms crushed
    preset ("Kick - Thump", C::drums, "thump at 64 Hz, box out at 300 Hz, beater, expander",
            Recipe {}.low (4.2f, 63.6, true, 1.60f).lowMid (-7.3f, 295, 0.98f).highMid (4.0f, 3690, 0.35f).high (2.4f, 8000, false, 0.56f).gate (true, -17.6f, 20.4f, 0.1f, 0, 480).comp (-16.5f, 4.22f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).level (0.0f).lift (2.9f));
    preset ("Kick - Modern", C::drums, "modern and short: deep cut at 240 Hz, click, expander",
            Recipe {}.hpf (30).lpf (12000).low (3, 70, true, 1.4f).lowMid (-8, 240, 2.0f).highMid (4, 5500, 0.7f)
                                .high (3, 11000).gate (true, -26, 20, 0.1f, 20, 300, 4, 6).comp (-16.5, 8, 5, 80, 3).limiter (2).level (-0.5));
    preset ("Kick - Boom", C::drums, "big low end, soft top, tape",
            Recipe {}.hpf (20).lpf (6000).low (3, 60).lowMid (-4, 300)
                               .comp (-24.5, 3, 30, 150, 6, true).drive (Tape, 25).level (-4.5));
    preset ("Snare - Crack", C::drums, "body at 120 Hz, ring down, crack at 3 kHz",
            Recipe {}.low (4.0f, 116, true, 1.80f).lowMid (-3.4f, 341, 1.48f).highMid (3.7f, 3180, 0.33f).high (3.2f, 10100, false, 0.60f).comp (-10.5f, 4.22f, 12, 100).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", -0.2f).level (0.4f));
    preset ("Snare - Fat", C::drums, "big lows, bright crack, a gate",
            Recipe {}.hpf (108).lpf (11500).low (11.9f, 58.3, true, 0.41f).lowMid (4.2f, 128, 3.00f).highMid (9.4f, 5700, 0.30f).high (2.4f, 4420, true, 0.79f).gate (false, -15.0f, 12.4f, 0.1f, 0, 240).comp (-10.3f, 2.77f, 12, 120).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 0.1f).level (-4.2f).lift (8.6f));
    preset ("Toms - Attack", C::drums, "200 Hz out, attack on top, gated between hits",
            Recipe {}.hpf (59).lpf (5750).low (1.9f, 71.5, true, 0.62f).lowMid (-9.4f, 209, 1.24f).highMid (2.6f, 5340, 0.80f).high (3.4f, 6010, true, 0.89f).gate (false, -20.5f, 40.0f, 0.1f, 0, 750).comp (-30.3f, 2.18f, 12, 450).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", -0.1f).level (4.7f).lift (4.3f));
    preset ("Toms - Floor", C::drums, "depth at 70 Hz, 200 Hz out, gated between hits",
            Recipe {}.hpf (30.4).lpf (5050).low (2.7f, 71.9, true, 1.60f).lowMid (-6.4f, 200, 2.11f).highMid (6.3f, 12800, 0.75f).high (7.4f, 7220, true, 0.49f).gate (false, -23.3f, 40.0f, 0.1f, 0, 780).comp (-30.3f, 2.18f, 12, 450).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", -0.1f).level (1.7f).lift (6.2f));
    preset ("Overheads - Natural", C::drums, "low-mids cleaned, cymbals lifted",
            Recipe {}.low (-2.0f, 351, false, 1.28f).lowMid (-4.6f, 442, 0.83f).highMid (0.5f, 4240, 2.40f).high (3.9f, 9440, false, 0.56f).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.2f).level (-0.4f).lift (1.5f));
    preset ("Overheads - Bright Cymbals", C::drums, "cymbals only: high-pass, light control",
            Recipe {}.hpf (116).low (0.6f, 200, false, 0.44f).lowMid (-3.8f, 1850, 0.58f).highMid (0.9f, 6520, 0.50f).high (0.4f, 13200, true, 1.00f).set ("EQ/Q style", 1).comp (-19.1f, 2.17f, 3, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", -3.3f).level (5.7f).lift (1.3f));
    preset ("Room - Crushed", C::drums, "heavily compressed, bright room sound",
            Recipe {}.hpf (24).lpf (11200).low (-3.2f, 200, false, 0.39f).lowMid (0.0f, 1000, 1.50f).highMid (1.8f, 8060, 0.40f).high (2.9f, 11200, true, 1.00f).comp (-12.9f, 18.00f, 3, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 2.8f).level (-2.5f).lift (5.8f));
    preset ("Drum Bus - Glue", C::drums, "gentle bus compression that holds the kit together",
            Recipe {}.hpf (30).low (1, 80).lowMid (-1.5f, 450).high (1.5f, 12000)
                                   .comp (-17, 2.5f, 30, 0, 6, false, false, 90).drive (Tape, 25).level (-2.5));
    preset ("Drum Bus - Impact", C::drums, "punch: hits come through, top lifted, firm bus compression",
            Recipe {}.hpf (31.2).low (0.6f, 119, false, 0.56f).lowMid (0.5f, 1000, 1.50f).highMid (2.9f, 3270, 1.05f).high (4.0f, 8000, false, 0.50f).comp (-20.0f, 4.34f, 12, 140).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 2.6f).level (0.5f).lift (7.7f));
    preset ("Drums - Quick", C::drums, "Quick mode (Drums): three faders",
            Recipe {}.quick (2, 6));

    // ---- Keys
    preset ("Piano - Pop Bright", C::keys, "very bright top, light peak control",
            Recipe {}.hpf (35.2).low (0.2f, 109, false, 1.14f).lowMid (-0.6f, 595, 0.94f).highMid (11.4f, 4360, 0.56f).high (10.4f, 9900, false, 0.71f).set ("EQ/Q style", 1).comp (-2.5f, 4.10f, 3, 100).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", 19.6f).level (-16.7f).lift (2.2f));
    preset ("Piano - Ballad", C::keys, "warm and gentle, the dynamics kept",
            Recipe {}.hpf (40).low (1, 100).lowMid (-1.5f, 400).high (-1, 10000)
                                       .comp (-25.5, 2.5f, 30, 250, 12, true).drive (Tube, 20).level (-1.5));
    preset ("Electric Piano - Smooth", C::keys, "tube warmth, a touch wider",
            Recipe {}.hpf (60).lowMid (-2, 250).highMid (2, 2000)
                                           .comp (-27, 3, 20, 200, 6, true, true).drive (Tube, 30).width (115).level (-1.5));
    preset ("Synth Pad - Wide & Gentle", C::keys, "wide, lighter lows, slow compression",
            Recipe {}.hpf (120).lowMid (-2, 350).high (1.5f, 10000)
                                             .comp (-23.5, 2, 40, 400, 12, true).noDrive().width (130).level (-2.5));

    // ---- Mix bus and mastering (a mix around -14 to -18 LUFS): 1-3 dB of glue, a limiter at -1 dBTP
    preset ("Mix - Glue", C::mix, "light glue, lows and air lifted, a little iron",
            Recipe {}.hpf (29.7).low (4.7f, 53.5, false, 0.56f).lowMid (-1.0f, 595, 0.94f).highMid (-2.2f, 1360, 0.66f).high (10.4f, 14300, false, 0.44f).set ("EQ/Q style", 1).comp (0.0f, 3.20f, 12, 400).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 9.4f).level (-7.8f).lift (4.1f));
    preset ("Mix - Tape", C::mix, "fuller lows, 500 Hz-1 kHz scooped, iron colour, light glue",
            Recipe {}.hpf (30.1).low (2.7f, 87.8, false, 0.63f).lowMid (-9.1f, 642, 1.00f).highMid (-0.6f, 1170, 0.80f).high (0.2f, 14400, false, 0.71f).set ("EQ/Q style", 1).comp (-0.9f, 2.53f, 12, 190).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 16.3f).level (-11.3f).lift (4.0f));
    preset ("Mastering - Transparent", C::mix, "gentle compression, true-peak limiter at -1 dBTP",
            Recipe {}.hpf (20, 3).high (0.5f, 14000).comp (-23, 1.5f, 30, 300, 12, true, false, 100)
                                           .noDrive().limiter (3, -1, 2));
    preset ("Mastering - Loud", C::mix, "loud and dense, limiter at -1 dBTP",
            Recipe {}.hpf (20, 3).comp (-13, 2, 20, 0, 6, false, false, 100).drive (Console, 15)
                                    .limiter (7, -1, 2, 1));
    preset ("Mastering - Tape", C::mix, "tape warmth and a limiter at -1 dBTP",
            Recipe {}.hpf (20, 3).low (1, 80).high (-0.5f, 12000).comp (-24, 1.5f, 30, 0, 12, true, true, 100)
                                    .drive (Tape, 20).limiter (4, -1, 2));
    // 0.10.2 (the owner): fitted to a reference mix processor on two mixes and checked on drum, voice and snare buses
    // (tone 0.2-0.4 dB, dynamics 0.2-0.5 dB from it); its gain goes into the limiter, the output takes it back at Match
    preset ("Mix - Warm", C::mix, "a gentle smile, tube colour and light levelling, pushed into a brickwall limiter",
            Recipe {}.low (1.5f, 60).lowMid (-1.4f, 700, 0.5f).highMid (0, 3000).high (1.0f, 10000).comp (-8, 1.5f, 30, 300, 12).set ("Compressor/Auto makeup", 0)
                     .drive (Tube, 20).limiter (9.3f, -0.5f, 2).level (-7.9f).lift (7.9f));
    // 0.12.0 (the owner): the Mix Bus presets renamed Mix - (above); four more mix and group-bus presets, Ox's own, their
    // gain reduction set on mixes at -21 LUFS, their level so the loudness stays (Mix - Loud: at Lift, its push)
    preset ("Mix - Clean", C::mix, "transparent glue: slow, gentle compression and no colour",
            Recipe {}.hpf (25).comp (-24, 1.5f, 30, 0, 12, true, false, 90).noDrive().level (-2.6f));
    preset ("Mix - Loud", C::mix, "punchy bus compression, iron colour and a fast limiter: louder",
            Recipe {}.hpf (25).lowMid (-1, 350).high (1, 12000).comp (-17, 3, 10, 0, 6, false, false, 90).drive (Iron, 20)
                     .limiter (5, -1, 1).level (-5.6f).lift (5.6f));
    preset ("Bus - Vocals", C::mix, "a group of voices held together: mud out, air, smooth levelling, tube colour",
            Recipe {}.hpf (100).lowMid (-2, 300).high (1.5f, 12000).comp (-26, 3, 5, 0, 9, true, true, 100).drive (Tube, 15).level (-3.0f));
    preset ("Bus - Instruments", C::mix, "guitars or keys as one: low-mids eased, presence, gentle glue, tape colour",
            Recipe {}.hpf (40).lowMid (-1.5f, 400).highMid (1, 3000).comp (-24, 2, 20, 0, 9, true, false, 80).drive (Tape, 15).level (-3.9f));
    return p;
}
} // namespace

bool Preset::usesQuick() const
{
    for (const auto& v : values) if (v.path == "Quick/On" && v.value >= 0.5f) return true;
    return false;
}

// OxLite's (Presets.h). Names checked against the reference strip's 125 preset names: only instrument words are
// shared (common names, as Toms - Floor). Quick: mode 0 Voice, 1 Guitars, 2 Drums, 3 Bass, 4 Mix; COMP; GATE (-80 off); GAIN:
// set so each keeps a matching recording at -18 LUFS within about 0.5 LU of where it came in (OXLAB_LITE=1 OxLab,
// Ox-tuning/cal/lite_levels.py), as Ox's presets; Init stays at Quick's defaults.
namespace
{
std::vector<Preset> makeLite()
{
    std::vector<Preset> p;
    using C = PresetCategory;
    auto preset = [&p] (std::string_view name, C category, std::string_view description, Recipe r)
    { p.push_back ({ name, category, description, std::move (r.v) }); };
    preset ("Init", C::mix, "Voice, flat: no filters, no EQ", Recipe {}.quick (0, 6));

    preset ("Voice - Clear", C::vocal, "a high-pass, mud out, presence and air",
            Recipe {}.hpf (90).lowMid (-2, 300).highMid (2, 3000).high (2, 10000).quick (0, 6));
    preset ("Voice - Full", C::vocal, "fuller lows, a softer top, tube colour",
            Recipe {}.hpf (80).low (1.5f, 150).lowMid (-1.5f, 400).high (-1, 12000).drive (Tube, 25).quick (0, 6));
    preset ("Voice - Spoken", C::vocal, "clear speech, a gentle expander, firmer levelling",
            Recipe {}.hpf (100).lowMid (-2, 350).highMid (2, 3500).quick (0, 9, -50, 0.5f));
    preset ("Voice - Harmonies", C::vocal, "thinned low-mids, air, heavy levelling to sit behind a lead",
            Recipe {}.hpf (140).lowMid (-4, 300).high (2, 10000).quick (0, 12));
    preset ("Voice - Light & Present", C::vocal, "lows cut away, low-mids eased, firm levelling: a vocal that sits forward",
            Recipe {}.hpf (26.4).low (-9.2f, 104, false, 0.44f).lowMid (-2.4f, 679, 0.74f).set ("EQ/Q style", 1).drive (Iron, 25).set ("Routing/Order", 1).quick (0, 18, -80, 1.5f).speed (2).lift (4.2f));   // (Lift into Quick's limiter: 4.2 dB gives the reference's +2.9 LU)

    preset ("Guitars - Electric Glassy", C::guitar, "tubby lows out, a little bite and sparkle",
            Recipe {}.hpf (90).lowMid (-2, 280).highMid (1.5f, 2500).high (1.5f, 10000).quick (1, 6, -80, -4));
    preset ("Guitars - Acoustic Strum", C::guitar, "boom out, open top, even strumming",
            Recipe {}.hpf (80).lowMid (-3, 250).highMid (1, 4000).high (2.5f, 12000).quick (1, 6, -80, -1.5f));
    preset ("Guitars - Heavy", C::guitar, "tight lows, fizz rolled off, hardly compressed",
            Recipe {}.hpf (100).lowMid (-2, 350).highMid (1, 3000).lpf (12000).quick (1, 3, -80, -3.5f));

    preset ("Bass - Round", C::bass, "weight at 80 Hz, mud out, even levels",
            Recipe {}.hpf (35).low (2, 80, true, 0.8f).lowMid (-2.5f, 300).highMid (1.5f, 900).quick (3, 6, -80, -4));
    preset ("Bass - Present", C::bass, "definition at 1.2 kHz and tape colour, to cut through",
            Recipe {}.hpf (35).lowMid (-2, 250).highMid (3, 1200).drive (Tape, 20).quick (3, 8, -80, -4));
    preset ("Bass - Synth Deep", C::bass, "the lows kept, a touch of levelling",
            Recipe {}.hpf (25).lowMid (-1.5f, 300).quick (3, 4, -80, -3));

    preset ("Drums - Kick Thud", C::drums, "low thump, box out, beater click, gated",
            Recipe {}.hpf (30).low (3, 60, true, 1.0f).lowMid (-4, 380, 1.5f).highMid (3, 4000).quick (2, 6, -45, 0.5f));
    preset ("Drums - Snare Crack", C::drums, "body at 180 Hz, ring down, crack on top, gated",
            Recipe {}.hpf (80).low (2, 180, true, 1.0f).lowMid (-2, 600, 1.5f).highMid (3, 3500).quick (2, 6, -40, -1));
    preset ("Drums - Toms Full", C::drums, "boxiness out, attack up, gated between hits",
            Recipe {}.hpf (60).lowMid (-3, 450, 1.2f).highMid (2, 3500).quick (2, 6, -42, 1));
    preset ("Drums - Kit", C::drums, "a whole kit: low-mids eased, air, punchy",
            Recipe {}.hpf (30).lowMid (-1.5f, 400).high (2, 10000).quick (2, 6, -80, -0.5f));
    preset ("Drums - Ambience Squeezed", C::drums, "rooms or overheads squashed hard for size",
            Recipe {}.hpf (40).lowMid (-2, 300).high (1.5f, 9000).quick (2, 14, -80, -0.5f));
    // drum bus / drum mix (the owner, 0.9.1): a whole kit's bus, no gate
    preset ("Drums - Bus Glue", C::drums, "a kit held together: light compression, a little iron, lows and air",
            Recipe {}.hpf (30).low (1, 60).high (1.5f, 10000).drive (Iron, 15).quick (2, 4, -80, -1.5f));
    preset ("Drums - Bus Slam", C::drums, "hard bus compression for energy, tape grit, boxiness out",
            Recipe {}.hpf (35).lowMid (-2, 400).highMid (2, 4000).drive (Tape, 30).quick (2, 14, -80, -1));
    preset ("Drums - Mix Weighty", C::drums, "a fuller bottom and tube warmth, the top softened",
            Recipe {}.hpf (28).low (2.5f, 80).lowMid (1, 220).high (-1, 12000).drive (Tube, 20).quick (2, 8, -80, -1.5f));
    preset ("Drums - Mix Crisp", C::drums, "low-mids cleared, snap and cymbals brought forward",
            Recipe {}.hpf (35).lowMid (-2.5f, 350).highMid (2, 3500).high (3, 12000).quick (2, 6, -80, -1));
    // Mix (0.12.0, the owner): the MIX tab, Quick in Mix mode (4) with only what OxLite shows (TONE's points, DRIVE,
    // the faders, SPEED, LIMITER, LEVEL), each fitted to Ox's preset of the same name on the owner's mixes at -21 LUFS
    // (Tools/Tuning/fit_lite_mix.py: tone 0.0-0.7 dB, dynamics 0.1-0.6 dB from it); the lift for Ox's loudness at Lift
    preset ("Mix - Warm", C::mix, "a gentle smile, tube colour and light levelling into a brickwall limiter",
            Recipe {}.low (1.5f, 60).lowMid (-1.4f, 700, 0.5f).high (1.0f, 10000).drive (Tube, 20)
                     .quick (4, 10, -80, 1.1f).speed (0).quickLimiter (2).lift (9.4f));
    preset ("Mix - Glue", C::mix, "light glue, lows and air lifted, iron colour",
            Recipe {}.hpf (29.7f).low (4.7f, 53.5f, false, 0.56f).lowMid (-1.0f, 595, 0.94f).highMid (-2.2f, 1360, 0.66f).high (10.4f, 14300, false, 0.44f)
                     .drive (Iron, 75).quick (4, 10, -80, 2.2f).speed (2).lift (4.1f));
    preset ("Mix - Tape", C::mix, "fuller lows, 500 Hz-1 kHz scooped, driven iron, light glue",
            Recipe {}.hpf (30.1f).low (2.7f, 87.8f, false, 0.63f).lowMid (-9.1f, 642).highMid (-0.6f, 1170, 0.8f).high (0.2f, 14400)
                     .drive (Iron, 100).quick (4, 16, -80, 5.4f).quickLimiter (1).lift (4.0f));
    preset ("Mix - Clean", C::mix, "transparent glue: slow, gentle compression and no colour",
            Recipe {}.hpf (25).noDrive().quick (4, 8, -80, 1.3f).speed (2));
    preset ("Mix - Loud", C::mix, "punchy bus compression, iron colour and a fast limiter: louder",
            Recipe {}.hpf (25).lowMid (-1, 350).high (1, 12000).drive (Iron, 20).quick (4, 17, -80, 4.9f).speed (0).quickLimiter (1).lift (6.2f));
    preset ("Bus - Vocals", C::mix, "a group of voices held together: mud out, air, smooth levelling, tube colour",
            Recipe {}.hpf (100).lowMid (-2, 300).high (1.5f, 12000).drive (Tube, 55).quick (4, 19, -80, 6.0f).speed (0));
    preset ("Bus - Instruments", C::mix, "guitars or keys as one: low-mids eased, presence, gentle glue, tape colour",
            Recipe {}.hpf (40).lowMid (-1.5f, 400).highMid (1, 3000).drive (Tape, 35).quick (4, 10, -80, 1.7f));
    return p;
}
} // namespace

const std::vector<Preset>& litePresets()
{
    static const std::vector<Preset> presets = makeLite();
    return presets;
}

const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> presets = make();
    return presets;
}
} // namespace ox
