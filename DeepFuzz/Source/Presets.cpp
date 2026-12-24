#include "Presets.h"

namespace fuz
{
const std::vector<std::string>& presetCategoryNames()
{
    static const std::vector<std::string> names { "CLASSIC", "SYNTH", "HEAVY", "LIGHT", "FILTER" };
    return names;
}

const std::vector<Preset>& factoryPresets()
{
    using C = PresetCategory;
    static const std::vector<Preset> list = []
    {
        // a firm low end, gritty mids that swell into each note, little over 3 kHz (measured)
        Settings grit;
        grit.leveler = 60;
        grit.cleanTop = 148; grit.cleanLow = 68; grit.cleanEven = 58; grit.warmth = 40;
        grit.synthLevel = -27; grit.cutoff = 790; grit.detune = 3;
        grit.fuzzLevel = -15.9f; grit.fuzzSource = 0; grit.sustain = 52; grit.fuzzLowCut = 77;
        grit.tone = 19; grit.swell = 69; grit.swellTime = 55; grit.glue = 67; grit.output = -0.9f;
        // a round low end, hollow mids and a thin fizz at 2-5 kHz (measured)
        Settings fizz;
        fizz.leveler = 60;
        fizz.cleanTop = 167; fizz.cleanLow = 30; fizz.cleanEven = 58; fizz.warmth = 48;
        fizz.synthLevel = -24.7f; fizz.cutoff = 1090; fizz.resonance = 26; fizz.detune = 3.4f; fizz.follow = 59;
        fizz.fuzzLevel = -7.3f; fizz.fuzzSource = 12; fizz.sustain = 81.5f; fizz.fuzzLowCut = 188;
        fizz.tone = 80; fizz.swell = 15; fizz.swellTime = 33; fizz.glue = 3; fizz.output = -0.9f;

        auto from = [] (Settings s, auto change) { change (s); return s; };
        return std::vector<Preset> {
            { "Classic - Grit", C::classic, "Firm lows, gritty mids that grow into each note", grit },
            { "Classic - Fizz", C::classic, "Round lows, hollow mids, a thin fizz on top", fizz },
            { "Classic - Fizz Open", C::classic, "Fizz for a bass with lean low mids: keeps more of them", from (fizz, [] (Settings& s) { s.cleanTop = 650; s.cleanLow = 42; s.cleanEven = 46; s.warmth = 32; s.synthLevel = -60; s.fuzzLevel = -7.1f; s.fuzzSource = 0; s.sustain = 97; s.fuzzLowCut = 119; s.tone = 77; s.swell = 5; s.swellTime = 60; s.glue = 12; s.output = -1.6f; }) },
            { "Classic - Halfway", C::classic, "Between Grit and Fizz: lean and nasal", from (grit, [] (Settings& s) { s.tone = 50; s.cleanLow = 70; s.fuzzLevel = -14; s.sustain = 70; s.output = -0.4f; }) },
            { "Classic - Dark Grit", C::classic, "Grit with the top closed: sits under a mix", from (grit, [] (Settings& s) { s.tone = 6; s.cutoff = 520; s.fuzzLevel = -16; s.cleanLow = 70; s.output = -0; }) },
            { "Synth - Saw Bass", C::synth, "The oscillators up front, hardly any fuzz", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -6; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 900; s.fuzzLevel = -32; s.follow = 40; s.output = -2.5f; }) },
            { "Synth - Zip", C::synth, "The filter snaps shut at every note", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -5; s.cleanLow = 45; s.synthLevel = 3; s.cutoff = 330; s.resonance = 48; s.sweep = 2.6f; s.sweepRise = 2; s.sweepFall = 130; s.fuzzLevel = -27; s.swell = 0; s.output = -2.6f; }) },
            { "Synth - Slow Bloom", C::synth, "Opens slowly: for long notes", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -4; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 300; s.resonance = 35; s.sweep = 2.4f; s.sweepRise = 280; s.sweepFall = 1000; s.fuzzLevel = -24; s.swell = 90; s.swellTime = 250; s.follow = 25; s.output = -3.5f; }) },
            { "Synth - Wide Detune", C::synth, "Two oscillators well apart, beating slowly", from (grit, [] (Settings& s) { s.glue = 40; s.cleanLevel = -5; s.cleanLow = 45; s.synthLevel = 1; s.detune = 17; s.cutoff = 1250; s.fuzzLevel = -25; s.fuzzSource = 100; s.output = -1.7f; }) },
            { "Synth - Octave Under", C::synth, "An octave below: for notes high on the neck", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -6; s.cleanLow = 45; s.synthLevel = 1; s.sub = -5; s.cutoff = 700; s.fuzzLevel = -26; s.output = -2.1f; }) },
            { "Heavy - Wall", C::heavy, "Thick fuzz from bass and synth together", from (grit, [] (Settings& s) { s.glue = 40; s.cleanLow = 45; s.cleanEven = 60; s.cleanLevel = -4; s.fuzzLevel = -6; s.fuzzSource = 55; s.sustain = 92; s.tone = 28; s.swell = 25; s.output = -3.7f; }) },
            { "Heavy - Doom", C::heavy, "Dark, slow and endless", from (grit, [] (Settings& s) { s.glue = 40; s.cleanLow = 32; s.cleanEven = 75; s.cleanLevel = -3; s.fuzzLevel = -6; s.fuzzSource = 35; s.sustain = 100; s.tone = 4; s.swell = 10; s.output = -6.3f; }) },
            { "Heavy - Razor", C::heavy, "Bright and hard: cuts through guitars", from (fizz, [] (Settings& s) { s.cleanEven = 50; s.fuzzLevel = -5; s.sustain = 98; s.tone = 90; s.fuzzSource = 60; s.swell = 15; s.output = -1.2f; }) },
            { "Light - Warm Edge", C::light, "Your bass, with a little dirt around it", from (grit, [] (Settings& s) { s.leveler = 30; s.cleanTop = 600; s.cleanLow = 30; s.synthLevel = -60; s.fuzzLevel = -27; s.fuzzSource = 10; s.sustain = 25; s.tone = 18; s.swell = 0; s.output = -2.7f; }) },
            { "Light - Glow", C::light, "Your bass over a soft synth", from (grit, [] (Settings& s) { s.leveler = 30; s.glue = 40; s.cleanTop = 450; s.cleanLow = 30; s.synthLevel = -12; s.cutoff = 480; s.resonance = 15; s.detune = 10; s.fuzzLevel = -36; s.output = -2.3f; }) },
            // 0.10.0: the other waveforms (added at the end, so the host's program numbers of the ones before stay)
            { "Synth - Square Hollow", C::synth, "A square wave (pulse at 50 %): hollow and woody, the filter plucked at every note", from (grit, [] (Settings& s) { s.wave = 1; s.width = 50; s.fuzzSource = 85; s.detune = 5; s.glue = 40; s.cleanLevel = -5; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 520; s.resonance = 45; s.sweep = 1.2f; s.sweepRise = 2; s.sweepFall = 220; s.follow = 40; s.fuzzLevel = -28; s.output = -2.4f; }) },
            { "Synth - Pulse Reed", C::synth, "A narrow pulse: nasal and reedy", from (grit, [] (Settings& s) { s.wave = 1; s.width = 20; s.fuzzSource = 85; s.detune = 4; s.glue = 40; s.cleanLevel = -6; s.cleanLow = 45; s.synthLevel = 1; s.cutoff = 1100; s.resonance = 25; s.fuzzLevel = -30; s.output = -2; }) },
            { "Synth - Triangle Sub", C::synth, "A soft triangle and an octave under your bass: round and deep", from (grit, [] (Settings& s) { s.wave = 2; s.leveler = 30; s.glue = 40; s.detune = 0; s.cleanLevel = -4; s.cleanTop = 450; s.cleanLow = 35; s.synthLevel = 0; s.sub = -12; s.cutoff = 650; s.resonance = 10; s.follow = 30; s.fuzzLevel = -40; s.swell = 0; s.output = -3.5f; }) },
            { "Heavy - Square Wall", C::heavy, "Wall's thick fuzz, fed by a square wave", from (grit, [] (Settings& s) { s.wave = 1; s.width = 50; s.glue = 40; s.cleanLow = 45; s.cleanEven = 60; s.cleanLevel = -4; s.synthLevel = -6; s.cutoff = 700; s.fuzzLevel = -6; s.fuzzSource = 80; s.sustain = 92; s.tone = 28; s.swell = 25; s.output = -4.1f; }) },
            // 0.11.0: the envelope filter. ALL where the whole sound should move (a synth's filter, a funk quack); FUZZ where the lows must stay put
            { "Synth - Filter Pluck", C::synth, "A resonant filter on the whole sound opens at every note and closes: a classic synth bass", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -6; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 1400; s.fuzzLevel = -30; s.follow = 40; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 160; s.filterDepth = 4.2f; s.filterEmphasis = 45; s.filterAttack = 1; s.filterDecay = 260; s.filterSustain = 12; s.filterTouch = 30; s.filterRelease = 120; s.output = -3.5f; }) },
            { "Light - Quack", C::light, "Funk: every note quacks open, the whole bass through the filter", from (grit, [] (Settings& s) { s.leveler = 30; s.glue = 30; s.cleanTop = 1800; s.warmth = 10; s.cleanLow = 30; s.synthLevel = -60; s.fuzzLevel = -24; s.fuzzSource = 0; s.sustain = 30; s.tone = 35; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 220; s.filterDepth = 3.2f; s.filterEmphasis = 65; s.filterAttack = 4; s.filterDecay = 160; s.filterSustain = 20; s.filterTouch = 60; s.filterRelease = 90; s.output = -3.3f; }) },
            { "Classic - Grit Bloom", C::classic, "Grit, its fuzz opening into each note; the lows stay firm under it", from (grit, [] (Settings& s) { s.swell = 30;
                s.filterOn = 1; s.filterAll = 0; s.filterCutoff = 350; s.filterDepth = 2.5f; s.filterEmphasis = 20; s.filterAttack = 35; s.filterDecay = 500; s.filterSustain = 45; s.filterTouch = 40; s.filterRelease = 250; s.output = -0.7f; }) },
            { "Heavy - Snarl", C::heavy, "Wall's fuzz bites at every note through a resonant filter; the low end untouched", from (grit, [] (Settings& s) { s.glue = 40; s.cleanLow = 45; s.cleanEven = 60; s.cleanLevel = -4; s.fuzzLevel = -6; s.fuzzSource = 55; s.sustain = 92; s.tone = 28; s.swell = 0;
                s.filterOn = 1; s.filterAll = 0; s.filterCutoff = 220; s.filterDepth = 3.8f; s.filterEmphasis = 55; s.filterAttack = 2; s.filterDecay = 200; s.filterSustain = 30; s.filterTouch = 50; s.filterRelease = 150; s.output = -5.8f; }) },
            // FILTER (0.11.0): the envelope filter on show. TOUCH 100 with SUSTAIN 100 is an envelope follower (an auto-wah: how hard and how
            // long you play is how far it opens); TOUCH 0 is a synth's ADSR (every note the same); in between, an ADSR that hears the playing
            { "Filter - Auto Wah", C::filter, "Your bass through a wah that follows the playing: dig in and it opens, let a note ring and it closes", from (grit, [] (Settings& s) { s.leveler = 0; s.glue = 20; s.cleanTop = 2000; s.warmth = 0; s.cleanLow = 30; s.synthLevel = -60; s.fuzzLevel = -26; s.fuzzSource = 0; s.sustain = 35; s.tone = 40; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 250; s.filterDepth = 3.5f; s.filterEmphasis = 60; s.filterAttack = 3; s.filterDecay = 50; s.filterSustain = 100; s.filterRelease = 120; s.filterTouch = 100; s.output = -0.5f; }) },
            { "Filter - Funk Follower", C::filter, "A clean, deep quack that answers every pop and slap: the harder, the wider", from (grit, [] (Settings& s) { s.leveler = 0; s.glue = 35; s.cleanTop = 2500; s.warmth = 0; s.cleanLow = 35; s.cleanEven = 40; s.synthLevel = -60; s.fuzzLevel = -60; s.fuzzSource = 0; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 180; s.filterDepth = 4.2f; s.filterEmphasis = 75; s.filterAttack = 2; s.filterDecay = 50; s.filterSustain = 100; s.filterRelease = 80; s.filterTouch = 100; s.output = -0.9f; }) },
            { "Filter - Fuzz Wah", C::filter, "Wall's fuzz in a wah that follows the playing; the bass under it stays as it is", from (grit, [] (Settings& s) { s.leveler = 20; s.glue = 40; s.cleanLow = 45; s.cleanEven = 60; s.cleanLevel = -4; s.fuzzLevel = -6; s.fuzzSource = 55; s.sustain = 92; s.tone = 45; s.swell = 0;
                s.filterOn = 1; s.filterAll = 0; s.filterCutoff = 300; s.filterDepth = 3; s.filterEmphasis = 50; s.filterAttack = 5; s.filterDecay = 50; s.filterSustain = 100; s.filterRelease = 200; s.filterTouch = 100; s.output = -2.7f; }) },
            { "Filter - Talker", C::filter, "A strong peak riding on the fuzz: it seems to say 'yow' as you play", from (fizz, [] (Settings& s) { s.leveler = 20; s.cleanEven = 50; s.fuzzLevel = -6; s.sustain = 95; s.tone = 60; s.fuzzSource = 30; s.swell = 0;
                s.filterOn = 1; s.filterAll = 0; s.filterCutoff = 400; s.filterDepth = 2.5f; s.filterEmphasis = 88; s.filterAttack = 12; s.filterDecay = 80; s.filterSustain = 100; s.filterRelease = 300; s.filterTouch = 100; s.output = -7.5f; }) },
            { "Filter - Dynamic Pluck", C::filter, "A synth pluck that hears you: soft notes stay dark, hard ones snap bright", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 7; s.glue = 40; s.cleanLevel = -6; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 1600; s.fuzzLevel = -30; s.follow = 40; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 140; s.filterDepth = 4.8f; s.filterEmphasis = 40; s.filterAttack = 1; s.filterDecay = 300; s.filterSustain = 15; s.filterRelease = 120; s.filterTouch = 70; s.output = -3.3f; }) },
            { "Filter - Blip", C::filter, "Every note a short, bright blip that shuts at once: tight and percussive", from (grit, [] (Settings& s) { s.wave = 1; s.width = 50; s.fuzzSource = 85; s.detune = 4; s.glue = 40; s.cleanLevel = -8; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 2000; s.fuzzLevel = -28; s.follow = 30; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 110; s.filterDepth = 5.5f; s.filterEmphasis = 50; s.filterAttack = 0.5f; s.filterDecay = 90; s.filterSustain = 0; s.filterRelease = 60; s.filterTouch = 0; s.output = -4.9f; }) },
            { "Filter - Slow Sweep", C::filter, "Each note opens slowly and stays open: long notes swell like a pad", from (grit, [] (Settings& s) { s.fuzzSource = 85; s.detune = 9; s.glue = 40; s.cleanLevel = -5; s.cleanLow = 45; s.synthLevel = 2; s.cutoff = 1400; s.fuzzLevel = -26; s.follow = 30; s.swell = 0;
                s.filterOn = 1; s.filterAll = 1; s.filterCutoff = 120; s.filterDepth = 4.5f; s.filterEmphasis = 35; s.filterAttack = 400; s.filterDecay = 1500; s.filterSustain = 60; s.filterRelease = 800; s.filterTouch = 0; s.output = -3.6f; }) },
        };
    }();
    return list;
}
} // namespace fuz
