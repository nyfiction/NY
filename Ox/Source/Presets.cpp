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
    Recipe& compKey (float choice) { add ({ { "Quick/Comp key", choice } }); return *this; }   // 0 Auto, 1 125, 2 250, 3 500 Hz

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
    // 0.15.0 (the owner, after Vocal - Light & Present passed 0 dBFS): a preset's positive Output/Level (after the limiter)
    // moved into Limiter/Gain (before it), the limiter on (Zero, -1 dB): the same sound until a peak would pass -1 dB.
    // Checked on each preset's tuning recording, peaking at -1 and -6 dBFS: identical (null 148-200 dB) unless the old one
    // went over; then peaks stop at about -1 dBTP with tone, dynamics and loudness within 0.1.
    preset ("Vocal - Clean Lead", C::vocal, "full lows at 110 Hz, air on top, moderate levelling",
            Recipe {}.hpf (28.1).low (9.8f, 109, true, 1.06f).lowMid (-1.1f, 354, 1.48f).highMid (0.1f, 3000, 1.50f).high (3.3f, 7280, false, 0.39f).comp (-10.5f, 3.08f, 12, 270).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.7f).limiter (1.6f).level (0.0f));
    preset ("Vocal - Close", C::vocal, "tube colour, fuller lows, a softer top",
            Recipe {}.hpf (80).low (1.5f, 150).lowMid (-2, 400).highMid (1, 3000).high (-1, 12000)
                                        .comp (-26.5, 3, 8, 250, 12, true, true, 100).drive (Tube, 35).level (-2));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band and, for this voice, its sustained
    // dynamics and tone by level measured (Tools/Tuning/refit_hits.py --sustain)
    preset ("Vocal - Bright Pop", C::vocal, "bright and dense: low-mids down, air up, heavy compression",
            Recipe {}.hpf (51.7f).low (-7.3f, 133.476f, true, 1.01f).high (8.5f, 13500, false, 1.1f).lowMid (-3.9f, 761, 0.3f).highMid (2.4f, 3775.6f, 1.07f).gate (true, -75, 16.4f, 0.1f, 0, 250, 2, 4, 20, 20000).comp (-28.1f, 6.91f, 0.781f, 150, 12, false, true, 39.2f, 100).set ("Compressor/Auto makeup", 0).drive (Console, 25).set ("EQ/Q style", 1).set ("Compressor/Makeup", 6.7f).set ("Input/Trim", -0.3f).limiter (11.3f).level (0.0f).lift (1.4f));
    preset ("Vocal - Aggressive Rock", C::vocal, "bite at 3 kHz, iron colour, firm compression",
            Recipe {}.hpf (35.7).low (1.0f, 65.5, true, 0.70f).lowMid (-2.0f, 243, 1.15f).highMid (5.2f, 3170, 0.35f).high (3.0f, 9800, false, 0.63f).comp (-10.6f, 4.22f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.7f).level (-0.9f));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Vocal - Rap Upfront", C::vocal, "tight lows, mud out, fast hard compression",
            Recipe {}.hpf (49.365f).low (2.2f, 155.684f, true, 0.54f).high (4.7f, 6172.84f, false, 0.91f).lowMid (-3.2f, 263.34f, 0.3f).highMid (-0.1f, 4600, 0.4f).comp (-12.4f, 7.2f, 3, 220, 9, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 20).set ("EQ/Q style", 1).set ("Input/Trim", 1.2f).limiter (4.4f).level (0.0f));
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Vocal - Backing Tucked", C::vocal, "low-mids thinned, an expander, slow heavy levelling, wider",
            Recipe {}.hpf (45.8f).lpf (11984.1f).low (4, 33.573f, true, 0.41f).high (0.3f, 8800, true, 1).lowMid (-5.4f, 202.86f, 0.3f).highMid (-0.5f, 3130, 0.8f).gate (true, -14, 47.5f, 1.5f, 0, 126.773f, 2, 4, 20, 20000).comp (-30.1f, 2.25f, 0.925f, 443.878f, 6, false, false, 20, 100).set ("Compressor/Auto makeup", 0).noDrive().set ("EQ/Q style", 1).set ("Compressor/Makeup", 1.5f).set ("Input/Trim", -0.1f).width (120).limiter (12.0f).level (0.0f));
    preset ("Voice - Spoken & Podcast", C::vocal, "clear speech, a gentle expander, safe peaks",
            Recipe {}.hpf (80).lowMid (-2, 300).highMid (2, 3000).high (1, 10000)
                                            .gate (true, -50, 12, 2, 60, 300).comp (-19, 3.5f, 5, 0, 9, false, false, 100)
                                            .drive (Console, 15).limiter (3).level (-4));
    preset ("Vocal - Quick", C::vocal, "Quick mode (Voice): three faders, a high-pass",
            Recipe {}.hpf (90).quick (0, 6));
    // 0.9.2 (the owner's request): fitted to a reference strip's forward vocal preset on a lead vocal, checked on a
    // voice mix and a tenor (tone 0.2-0.8 dB, dynamics 0.4-1.5 dB from it)
    // 0.15.0 (the owner: syllables passed 0 dBFS even with the limiter on): its +12 dB makeup moved from Output/Level (after
    // the limiter) to Drive/Output (before it): the same sound with the limiter off; the limiter on (Zero, -1 dB) now
    // catches the onsets the compressor's 30 ms attack lets through
    preset ("Vocal - Light & Present", C::vocal, "lows cut away, low-mids eased, firm levelling: a vocal that sits forward",
            Recipe {}.hpf (26.4).low (-9.2f, 104, false, 0.44f).lowMid (-2.4f, 679, 0.74f).highMid (0.0f, 3000, 1.50f).high (0.0f, 8000, false, 0.71f).set ("EQ/Q style", 1).comp (-26.0f, 4.70f, 30, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Compressor/Makeup", 1.3f).set ("Input/Trim", 0.1f).set ("Drive/Output", 12.0f).limiter (0).level (0.0f).lift (2.9f));

    // ---- Guitars: high-pass 80-100 Hz, tubby 200-300 Hz down, bite 1.5-3 kHz; clean ones compressed 2-4 dB with a
    //      slower attack, distorted ones hardly at all (they are compressed already)
    preset ("Electric - Clean", C::guitar, "lows and boxiness out, snap at 3 kHz",
            Recipe {}.hpf (25.4).low (-3.9f, 238, false, 0.71f).lowMid (-5.2f, 389, 0.92f).highMid (1.7f, 2900, 0.50f).high (1.7f, 5660, false, 0.44f).set ("EQ/Q style", 1).comp (-18.0f, 2.68f, 12, 400).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", -0.2f).limiter (7.2f).level (0.0f).lift (4.5f));
    preset ("Electric - Crunch Rhythm", C::guitar, "a deep cut at 300 Hz, light glue",
            Recipe {}.hpf (26.5).low (-0.1f, 131, false, 1.14f).lowMid (-7.8f, 315, 1.00f).highMid (1.6f, 1390, 0.44f).high (0.6f, 14400, false, 0.71f).set ("EQ/Q style", 1).comp (0.0f, 3.51f, 12, 140).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", 13.7f).level (-9.3f).lift (3.9f));
    preset ("Electric - High-Gain Tight", C::guitar, "tighter lows, 400 Hz out, softer top, an expander",
            Recipe {}.hpf (43.9).lpf (7610).low (-2.1f, 112, true, 1.19f).lowMid (-0.9f, 1550, 1.11f).highMid (-3.2f, 400, 0.51f).high (0.8f, 6340, false, 0.71f).set ("EQ/Q style", 1).gate (true, -80.0f, 40.0f, 0.1f, 0, 1410).comp (-4.2f, 2.17f, 12, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 9.4f).level (-4.8f).lift (3.6f));
    preset ("Electric - Lead Solo", C::guitar, "forward mids at 900 Hz, firm compression",
            Recipe {}.hpf (46.5).low (-2.5f, 125, true, 1.12f).lowMid (1.8f, 908, 3.07f).highMid (1.0f, 3000, 0.92f).high (0.4f, 9800, true, 1.00f).comp (-13.6f, 5.94f, 12, 220).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", 0.6f).limiter (2.7f).level (0.0f).lift (2.1f));
    preset ("Acoustic - Strummed", C::guitar, "body at 50 Hz, 230 Hz out, slow even levelling",
            Recipe {}.hpf (50.1).low (3.7f, 47, true, 0.62f).lowMid (-4.3f, 229, 0.40f).highMid (-1.4f, 1400, 0.68f).high (-0.5f, 7370, false, 0.71f).set ("EQ/Q style", 1).gate (false, -80.0f, 0.0f, 1.5f, 0, 400).comp (-12.3f, 2.29f, 3, 970).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Input/Trim", -0.4f).limiter (6.2f).level (0.0f));
    preset ("Acoustic - Fingerpicked", C::guitar, "gentle and open, the notes kept natural",
            Recipe {}.hpf (70).low (1, 120).lowMid (-2, 300).highMid (1, 2500).high (2, 12000)
                                           .comp (-29, 2.5f, 20, 200, 12, true).drive (Console, 10).level (-1));
    preset ("Guitars - Quick", C::guitar, "Quick mode (Guitars): three faders, a high-pass",
            Recipe {}.hpf (90).quick (1, 6));

    // ---- Bass: a gentle high-pass under the fundamentals (30-40 Hz), weight 60-100 Hz, mud 250-350 Hz down,
    //      definition 700 Hz-2.5 kHz; 3-6 dB of gain reduction
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Bass - Direct", C::bass, "weight, growl at 1.6 kHz, steady level",
            Recipe {}.hpf (28.514f).lpf (9815.4f).low (1.5f, 78.842f, true, 1.36f).high (4.5f, 6681.53f, true, 0.49f).lowMid (-1.1f, 556.794f, 0.3f).highMid (4.2f, 1784.77f, 0.61f).comp (-27.1f, 2.5f, 38.961f, 182, 9, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 30).set ("EQ/Q style", 1).set ("Input/Trim", 4.5f).limiter (5.7f).level (0.0f).lift (2.1f));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Bass - Round & Deep", C::bass, "deep lows at 50 Hz, soft top, heavy levelling",
            Recipe {}.hpf (32.706f).lpf (11100).low (9.8f, 47.6f, true, 1.25f).high (0, 8000, true, 1).lowMid (1.2f, 76.986f, 0.5f).highMid (-0.1f, 2500, 0.5f).gate (false, -80, 40, 0.1f, 0, 1250, 2, 4, 20, 20000).comp (-26, 2.26f, 46.099f, 71.429f, 6, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 55).set ("Input/Trim", 10.2f).limiter (0.1f).level (0.0f).lift (4.4f));
    preset ("Bass - Growl", C::bass, "upper-mid grit, fast firm compression",
            Recipe {}.hpf (26.5).lpf (13100).low (4.1f, 119, true, 1.26f).lowMid (2.2f, 584, 1.47f).highMid (2.5f, 2320, 1.59f).high (2.2f, 5970, true, 0.70f).gate (false, -75.2f, 0.0f, 1.5f, 100, 400).comp (-13.7f, 5.36f, 3, 160).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", 1.1f).level (-2.2f).lift (2.8f));
    preset ("Upright - Natural", C::bass, "less boom, finger detail, gentle control",
            Recipe {}.hpf (40).lowMid (-2.5f, 250, 1.2f).highMid (2, 1500).high (1, 5000)
                                     .comp (-24.5, 3, 25, 300, 12, true, true).drive (Tape, 15).level (-1));
    preset ("Upright - Focused", C::bass, "tighter lows and a clear note at 800 Hz",
            Recipe {}.hpf (50).lowMid (-3, 200, 1.5f).highMid (3, 800, 1.2f).high (2, 4000)
                                     .comp (-25, 4, 15, 200, 6, true).drive (Tape, 20).level (-1.5));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Bass - Synth & 808", C::bass, "presence at 2 kHz, sub kept, firm control",
            Recipe {}.lpf (17800).low (-2.4f, 56.013f, false, 0.31f).high (-2.2f, 9080).lowMid (0.4f, 715, 1.47f).highMid (2, 2309.67f, 0.99f).comp (-13.4f, 6.62f, 27.829f, 168, 12, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 15).set ("EQ/Q style", 1).set ("Routing/Order", 1).limiter (2.7f).level (0.0f).lift (2.5f));

    // ---- Drums: gates fast in, closing within an eighth note, thresholds in the low -20s (a close mic's spill at
    //      -18 LUFS sits around -30 .. -40 dBFS: lower them for a quieter room, raise them for a loud kit); kick weight 50-80 Hz, box 300-450 Hz down, beater
    //      3-5 kHz; snare body 150-250 Hz, ring 400-600 Hz down, crack 3-5 kHz; overheads high-passed, gently
    //      compressed; rooms crushed
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Kick - Thump", C::drums, "thump at 64 Hz, box out at 300 Hz, beater, expander",
            Recipe {}.low (6.7f, 63.6f, true, 1.5f).high (3.4f, 6349.21f, false, 0.46f).lowMid (-8.8f, 295, 0.98f).highMid (4, 3287.31f, 0.3f).gate (true, -17.6f, 30.9f, 0.085f, 0, 480, 2, 4, 20, 20000).comp (-16.5f, 4.345f, 12, 100, 6, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).level (-1.5f).lift (2.9f));
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Kick - Modern", C::drums, "modern and short: deep cut at 240 Hz, click, expander",
            Recipe {}.hpf (30).lpf (5998.87f).low (2, 62.361f, true, 1.4f).high (5, 11000).lowMid (-6, 254.275f, 2).highMid (4, 6930, 0.9f).gate (true, -28, 35, 0.06f, 20, 275.797f, 3.25f, 6, 20, 20000).comp (-16.5f, 7.375f, 11.597f, 94.657f, 3, false, false, 20, 100).limiter (2, -1, 0).level (-0.7f));
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Kick - Boom", C::drums, "big low end, soft top, tape",
            Recipe {}.hpf (26.699f).lpf (3779.29f).low (0.5f, 63.569f).lowMid (1, 300).comp (-24.5f, 3.5f, 12.936f, 20, 3, true, false, 20, 100).drive (Tape, 55).level (-4.2f));
    // 0.16.1 (the owner): fitted to the owner's finished kick without its sub octave, from the same take clean; the owner
    // adds a sub plug-in after Ox, so nothing here reaches below the kick's own lows. 0.16.2 (the owner: weaker than the
    // original in the song): refitted at the track's real level (hits peaking near -10 dBFS; the first fit used files
    // raised to 0 dBFS) with the original's loudness: at Lift within 0.1 LU, tone within 0.4 dB rms around the kick and
    // 2 dB at 500 Hz, null 15 dB. The limiter's -12 dB ceiling and the 12 dB lift together stop peaks at 0 dBFS
    preset ("Kick - Basement", C::drums, "deep, dark, short and loud: the kick's own lows kept tight, the top rolled off, gated hard; add a sub after it if you like",
            Recipe {}.hpf (41.8f, 5).set ("Filters/HPF resonance", 52.5f).lpf (4612, 3).low (4.1f, 42.7f, true, 0.69f).lowMid (-3.05f, 253, 1.31f)
                     .highMid (1.85f, 2709, 2.86f).high (6.85f, 4154).gate (false, -30.2f, 80, 0.051f, 160, 40, 2, 5.9f, 159)
                     .comp (-21, 2.52f, 32.6f, 30.6f, 10.2f, false, false, 31).set ("Compressor/Auto makeup", 0)
                     .drive (Console, 24).limiter (0.9f, -12).set ("Limiter/Auto release", 0).set ("Limiter/Release", 57).level (0).lift (12));
    preset ("Snare - Crack", C::drums, "body at 120 Hz, ring down, crack at 3 kHz",
            Recipe {}.low (4.0f, 116, true, 1.80f).lowMid (-3.4f, 341, 1.48f).highMid (3.7f, 3180, 0.33f).high (3.2f, 10100, false, 0.60f).comp (-10.5f, 4.22f, 12, 100).set ("Compressor/Auto makeup", 0).noDrive().set ("Routing/Order", 1).set ("Input/Trim", -0.2f).limiter (0.4f).level (0.0f));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Snare - Fat", C::drums, "big lows, bright crack, a gate",
            Recipe {}.hpf (136.08f).lpf (8130.96f).low (12.65f, 58.3f, true, 0.41f).high (2.4f, 4420, true, 0.3f).lowMid (4.2f, 128, 2.8f).highMid (8.4f, 7182, 0.3f).gate (false, -15, 12.4f, 0.05f, 0, 240, 2, 4, 20, 20000).comp (-8.3f, 2.52f, 14.199f, 85.715f, 7.5f, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 50).set ("Input/Trim", 0.1f).level (-4.6f).lift (8.6f));
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Toms - Attack", C::drums, "200 Hz out, attack on top, gated between hits",
            Recipe {}.hpf (33.107f).lpf (9671.67f).low (0.65f, 85.032f, true, 0.4f).high (2.9f, 3004.43f, true, 0.79f).lowMid (-11.9f, 248.556f, 1.14f).highMid (2.6f, 2378.18f, 0.8f).gate (false, -18, 55, 0.819f, 20, 447.72f, 2, 4, 28, 20000).comp (-18.3f, 1.93f, 6.364f, 959.401f, 6, false, false, 23.664f, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 60).set ("Input/Trim", -0.1f).limiter (0.6f).level (0.0f).lift (4.3f));
    // 0.12.1 (the owner): refitted with how it lets go after each hit measured per band (refit_hits.py --decay-bands)
    preset ("Toms - Floor", C::drums, "depth at 70 Hz, 200 Hz out, gated between hits",
            Recipe {}.hpf (21.494f).lpf (5050).low (3.2f, 64.053f, true, 2.1f).high (6.9f, 7220, true, 0.39f).lowMid (-7.4f, 224.5f, 1.66f).highMid (2.8f, 12800, 0.8f).gate (false, -24.5f, 50.5f, 0.354f, 0, 378.393f, 2, 4, 20, 20000).comp (-11.8f, 2.055f, 8.192f, 2000, 11.25f, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 35).set ("Input/Trim", -0.1f).level (-4.7f).lift (6.2f));
    preset ("Overheads - Natural", C::drums, "low-mids cleaned, cymbals lifted",
            Recipe {}.low (-2.0f, 351, false, 1.28f).lowMid (-4.6f, 442, 0.83f).highMid (0.5f, 4240, 2.40f).high (3.9f, 9440, false, 0.56f).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 0.2f).level (-0.4f).lift (1.5f));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Overheads - Bright Cymbals", C::drums, "cymbals only: high-pass, light control",
            Recipe {}.hpf (109.488f).low (-3.9f, 423.871f, false, 1.44f).high (-0.6f, 20000, true, 1).lowMid (-3.8f, 1746.14f, 0.3f).highMid (0.9f, 6520, 0.5f).comp (-11.1f, 2.67f, 3, 100, 6, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("EQ/Q style", 1).set ("Routing/Order", 1).set ("Input/Trim", -3.3f).limiter (5.6f).level (0.0f).lift (1.3f));
    // 0.14.1 (the owner): overheads fitted to a reference preset on the owner's overheads (Tools/Tuning/fit_overheads.py):
    // a steep high-pass, nothing else; response within 0.6 dB from 63 Hz up, each drum's hits within 0.5 dB.
    // Match keeps the loudness; Lift gives the reference's +3.6 LU
    preset ("Overheads - Lean", C::drums, "kick and tom body taken out with a steep cut below 160 Hz: clean cymbals and snare",
            Recipe {}.hpf (164, 4).noDrive().limiter (1.6f).level (0.0f).lift (3.6f));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Room - Crushed", C::drums, "heavily compressed, bright room sound",
            Recipe {}.hpf (25.428f).lpf (9977.75f).low (-5.2f, 252, false, 0.39f).high (2.9f, 11200, true, 1).lowMid (-0.5f, 890.871f, 1.5f).highMid (1.8f, 8060, 0.4f).comp (-12.9f, 18, 1.094f, 20, 6, false, false, 28, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 25).set ("Routing/Order", 1).set ("Input/Trim", 2.8f).level (-2.7f).lift (5.8f));
    preset ("Drum Bus - Glue", C::drums, "gentle bus compression that holds the kit together",
            Recipe {}.hpf (30).low (1, 80).lowMid (-1.5f, 450).high (1.5f, 12000)
                                   .comp (-17, 2.5f, 30, 0, 6, false, false, 90).drive (Tape, 25).level (-2.5));
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Drum Bus - Impact", C::drums, "punch: hits come through, top lifted, firm bus compression",
            Recipe {}.hpf (44.128f).low (1.35f, 119, false, 0.36f).high (4, 8000, false, 0.5f).lowMid (1, 943.86f, 1.3f).highMid (2.65f, 3270, 1.05f).comp (-20, 2.84f, 14.199f, 60.369f, 24, false, false, 20, 100).set ("Compressor/Auto makeup", 0).drive (Iron, 27.5f).set ("Routing/Order", 1).set ("Input/Trim", 2.6f).level (0).lift (7.7f));
    // 0.12.1 (the owner): fitted to a reference drum-bus processor on the owner's dry drum bus, each drum's hits
    // included (audiocompare hits: kick, snare body, snare crack, cymbals within 0.2 dB in their first 30 ms; tone 0.3
    // dB, dynamics 0.5 dB, PLR within 0.1 dB at Lift): the compressor hears only the snare and cymbals (sidechain
    // high-pass 440 Hz) and rounds off their first instant (0.1 ms in, 30 ms out), tube drive, a fast zero-latency
    // limiter taking ~4 dB off the peaks, lows trimmed, top lifted; at Match the kit keeps its loudness
    preset ("Drum Bus - Sixties", C::drums, "a classic soul kit: snare and cymbal tips rounded, tube colour, top lifted, louder",
            Recipe {}.hpf (20).low (-1.75f, 120).lowMid (-1.5f, 650, 0.7f).highMid (-1, 4200).high (2, 14000)
                     .comp (-22.5f, 2, 0.1f, 30, 12, false, false, 440).set ("Compressor/Auto makeup", 0).drive (Tube, 65)
                     .limiter (13.7f, -1, 0).set ("Limiter/Auto release", 0).set ("Limiter/Release", 17.5f)
                     .level (-8.1f).lift (5.9f));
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
    // 0.17.0 (the owner): Mix - Warm's reference processor pushed harder (its drive at +12), now in reach with the TUBE
    // compressor, with Tape drive for its odd harmonics (no more on bass tones than the reference): fitted on two mixes,
    // checked on drum, voice and snare buses (tone 0.3-0.8 dB, dynamics 0.3-0.6 dB from it); its gain goes into the limiter,
    // the output takes it back at Match
    preset ("Mix - Cook", C::mix, "a dense, warm tube squash: lows and top lifted, pushed into a brickwall limiter",
            Recipe {}.low (1.5f, 74).lowMid (-0.5f, 564, 1.77f).highMid (0, 3000).high (1.8f, 5050)
                     .comp (-1.8f, 2.86f, 1.1f, 26, 7.7f).set ("Compressor/Character", 2).set ("Compressor/Auto makeup", 0).set ("Compressor/Makeup", 9.7f)
                     .drive (Tape, 59).limiter (6.6f, -0.5f, 2).set ("Limiter/Auto release", 1).level (-13.5f).lift (12));   // 0.17.1: Match nearer the mix (Lift is at its maximum)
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
    // 0.13.1 (the owner): basses put in their place in a mix, the low end held down so it doesn't swamp the mix
    // (tuned on the owner's three basses at -18 LUFS, Tools/Tuning/bass_place.py): lows ~3 dB down against the
    // notes' mids, mud out, 4-8 dB of steady levelling, loudness kept within 0.5 LU. Velvet also rolls off the
    // string scratch and clicks above ~2 kHz (2.5-5 kHz ~4-7 dB down)
    preset ("Bass - Seated", C::bass, "the lows held in place, mud out, the notes defined: sits under a mix",
            Recipe {}.hpf (35).lpf (8000).low (-3, 100).lowMid (-2, 250, 1.2f).highMid (1.5f, 800)
                     .comp (-27, 4, 20, 140, 6, true).level (-0.4f));
    preset ("Bass - Velvet", C::bass, "the lows held in place, string scratch and clicks rolled off: soft and round",
            Recipe {}.hpf (35).lpf (2600, 3).low (-3, 100).lowMid (-2, 260, 1.2f).highMid (1.5f, 700).high (-5, 1600)
                     .comp (-27, 3, 30, 250, 12, true, true).limiter (0.7f).level (0.0f));
    // 0.15.0 (the owner: "that famous mwah", then: more of it, the excess lows gone, as if a fretless played on both
    // pickups had only its bridge pickup on): a fretless's note swells in the mids after the pluck (around 700 Hz -
    // 1.2 kHz). The EQ is fitted (on renders) so the owner's fretless played on both pickups takes the tone balance
    // of the same bass on its bridge pickup alone (less sub and 80-160 Hz, 2-4 dB more 250 Hz - 1 kHz), plus 3 dB more
    // mwah and 2 dB fewer lows below 120 Hz than that. Only a slow RMS compressor (100 ms / 1.5 s): any faster one, even
    // with a fast attack, flattens the swell (in these mids it is louder than the pluck). On six passages of two players (three
    // of them bridge-only already; peaking at -3 dBFS): 800-1.2k +4.5..8.3 dB (mostly 7-8), 400-630 +1.2..4.4, below 160 Hz down 0.1-4.8, 6-12k down
    // 2.5-4.7, 2-5 dB levelling, the swell kept within ~1 dB (the strongest within 3). Both-pickup recordings (the owner:
    // two fretless basses): mwah +6.7..7.5, below 160 Hz down 0.6-4.4, swell within 0.1 dB;
    // the level centred on them (Match within 0.5 LU), peaks under -4 dBTP
    preset ("Bass - Fretless Mwah", C::bass, "the fretless mwah: a bridge-pickup tone, the mids lifted at 750 Hz, the excess lows out, slow levelling that keeps each note's swell",
            Recipe {}.hpf (35, 3).lpf (6500).low (-3, 150).lowMid (0.5f, 314, 1).highMid (7.5f, 750, 1.38f)
                     .comp (-24, 2, 100, 1500, 10, true).drive (Tube, 25).limiter (0).level (-3.0f));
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
    // 0.16.1 (the owner): towards Ox's Kick - Basement with OxLite's controls. 0.16.2: refitted at the track's real level
    // (hits near -10 dBFS) and loudness as Ox's: within about 3 dB rms per band; Quick's gate has a fixed, slower release
    preset ("Drums - Kick Basement", C::drums, "deep, dark and loud: the kick's own lows kept tight, low-mids eased, the top rolled off, gated; add a sub after it if you like",
            Recipe {}.hpf (44.6f).lpf (4688).low (-7.95f, 34, false, 1.99f).lowMid (-9.5f, 269, 0.33f).highMid (-3.3f, 1291, 1.7f).high (-8.45f, 7225)
                     .drive (Tube, 40).quick (2, 10.2f, -27, -0.6f).speed (1).compKey (2).lift (12));
    preset ("Drums - Snare Crack", C::drums, "body at 180 Hz, ring down, crack on top, gated",
            Recipe {}.hpf (80).low (2, 180, true, 1.0f).lowMid (-2, 600, 1.5f).highMid (3, 3500).quick (2, 6, -40, -1));
    preset ("Drums - Toms Full", C::drums, "boxiness out, attack up, gated between hits",
            Recipe {}.hpf (60).lowMid (-3, 450, 1.2f).highMid (2, 3500).quick (2, 6, -42, 1));
    // 0.14.1 (the owner): Ox's Overheads - Lean with OxLite's controls: its standard high-pass, steepened by TONE's
    // low shelf and a small bump at the corner (OxLite shows no slope); within 1.7 dB of the reference from 79 Hz up.
    // Quick's compressor and gate off
    preset ("Drums - Overheads Lean", C::drums, "kick and tom body taken out with a steep cut below 160 Hz: clean cymbals and snare",
            Recipe {}.hpf (207).low (-13.5f, 101).lowMid (3.9f, 169, 2.1f).noDrive().quick (2, 0, -80, 1.9f).lift (3.6f));
    preset ("Drums - Ambience Squeezed", C::drums, "rooms or overheads squashed hard for size",
            Recipe {}.hpf (40).lowMid (-2, 300).high (1.5f, 9000).quick (2, 14, -80, -0.5f));
    preset ("Drums - Kit", C::drums, "a whole kit: low-mids eased, air, punchy",
            Recipe {}.hpf (30).lowMid (-1.5f, 400).high (2, 10000).quick (2, 6, -80, -0.5f));
    // drum bus / drum mix (the owner, 0.9.1): a whole kit's bus, no gate
    preset ("Drums - Bus Glue", C::drums, "a kit held together: light compression, a little iron, lows and air",
            Recipe {}.hpf (30).low (1, 60).high (1.5f, 10000).drive (Iron, 15).quick (2, 4, -80, -1.5f));
    preset ("Drums - Bus Slam", C::drums, "hard bus compression for energy, tape grit, boxiness out",
            Recipe {}.hpf (35).lowMid (-2, 400).highMid (2, 4000).drive (Tape, 30).quick (2, 14, -80, -1));
    // 0.12.1 (the owner): Ox's Drum Bus - Sixties with OxLite's controls, fitted to the same reference on the owner's
    // drum bus, each drum's hits included. Refit with COMP KEY (the owner asked for it for this): at 250 Hz Quick's
    // compressor hears the snare and cymbals, not the kick, as Ox's does. Tone 0.2 dB, dynamics 0.5 dB; kick +0.3,
    // snare body +0.2, crack -0.7, cymbals 0.0 dB in their first 30 ms (before COMP KEY: tone 0.4, crack -1.3). Match
    // keeps the loudness exactly; Quick's limiter stops at -1 dBFS, so at Lift it is ~2 dB louder than Ox's
    preset ("Drums - Bus Sixties", C::drums, "a classic soul kit: snare and cymbal tips rounded, tube colour, top lifted, louder",
            Recipe {}.hpf (16).low (0.25f, 113, false, 0.91f).lowMid (-1.5f, 547, 0.7f).highMid (-1, 2650).high (2, 14000)
                     .drive (Tube, 58).quick (2, 3, -80, -2.9f).speed (0).compKey (2).lift (11.4f));
    preset ("Drums - Mix Weighty", C::drums, "a fuller bottom and tube warmth, the top softened",
            Recipe {}.hpf (28).low (2.5f, 80).lowMid (1, 220).high (-1, 12000).drive (Tube, 20).quick (2, 8, -80, -1.5f));
    preset ("Drums - Mix Crisp", C::drums, "low-mids cleared, snap and cymbals brought forward",
            Recipe {}.hpf (35).lowMid (-2.5f, 350).highMid (2, 3500).high (3, 12000).quick (2, 6, -80, -1));
    // Mix (0.12.0, the owner): the MIX tab, Quick in Mix mode (4) with only what OxLite shows (TONE's points, DRIVE,
    // the faders, SPEED, LIMITER, LEVEL), each fitted to Ox's preset of the same name on the owner's mixes at -21 LUFS
    // (Tools/Tuning/fit_lite_mix.py: tone 0.0-0.7 dB, dynamics 0.1-0.6 dB from it); the lift for Ox's loudness at Lift
    // 0.12.1 (the owner): refitted to its reference with the hits in each band measured (Tools/Tuning/refit_hits.py)
    preset ("Mix - Warm", C::mix, "a gentle smile, tube colour and light levelling into a brickwall limiter",
            Recipe {}.low (-1, 53.452f).high (-3.5f, 8908.71f).lowMid (-2.9f, 623.61f, 0.3f).drive (Tube, 15).quick (4, 4, -80, 0.1f).speed (0).quickLimiter (2).lift (11.2f));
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
    // 0.13.1 (the owner): Ox's Bass - Seated / Velvet with OxLite's controls (Quick Bass, COMP 10: about the same
    // levelling; Velvet at Slow and the standard low-pass slope, so nothing hidden), loudness within 0.2 LU
    preset ("Bass - Seated", C::bass, "the lows held in place, mud out, the notes defined: sits under a mix",
            Recipe {}.hpf (35).lpf (8000).low (-3, 100).lowMid (-2, 250, 1.2f).highMid (1.5f, 800).quick (3, 10, -80, -0.3f));
    preset ("Bass - Velvet", C::bass, "the lows held in place, string scratch and clicks rolled off: soft and round",
            Recipe {}.hpf (35).lpf (2400).low (-3, 100).lowMid (-2, 260, 1.2f).highMid (1.5f, 700).high (-6, 1600)
                     .quick (3, 10, -80, -0.3f).speed (2));
    // 0.15.0 (the owner): Ox's Bass - Fretless Mwah with OxLite's controls: the same tone, Quick Bass at COMP 1 and Slow
    // (Quick's faster levelling would flatten the swell), GAIN for Match (within 0.9 LU); the swell kept within ~2 dB
    preset ("Bass - Fretless Mwah", C::bass, "the fretless mwah: a bridge-pickup tone, the mids lifted at 750 Hz, the excess lows out, slow levelling that keeps each note's swell",
            Recipe {}.hpf (35, 3).lpf (6500).low (-3, 150).lowMid (0.5f, 314, 1).highMid (7.5f, 750, 1.38f)
                     .drive (Tube, 25).quick (3, 1, -80, -5.0f).speed (2));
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
