#include "Presets.h"

namespace fuz
{
const std::vector<std::string>& presetCategoryNames()
{
    static const std::vector<std::string> names { "CLASSIC", "SYNTH", "HEAVY", "LIGHT" };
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
        };
    }();
    return list;
}
} // namespace fuz
