#include "Presets.h"

namespace deepmorph
{
const std::vector<std::string>& presetCategoryNames()
{
    static const std::vector<std::string> names { "BASS", "VOCAL BASS", "LEAD", "OCTAVE", "FILTER", "BLEND" };
    return names;
}

const std::vector<Preset>& factoryPresets()
{
    using C = PresetCategory;
    using namespace fx::cycleshaper;
    static const std::vector<Preset> list {
        { "Init", C::none, "every cycle a plain saw, as loud as it was", {} },
        // a bass synth played by a bass: all on LOW
        { "Bass - Round Saw", C::bass, "from a bass: a saw under a dark filter that opens a little", { .listen = low, .shape = saw, .dynamics = 75, .consonants = -12, .cutoff = 400, .emphasis = 20, .follow = 50, .open = 2, .output = 2.2f } },
        { "Bass - Square Low", C::bass, "from a bass: hollow, with some octave below", { .listen = low, .shape = pulse, .dynamics = 80, .consonants = -12, .every = octaveDown, .howMuch = 40, .cutoff = 900, .output = 2.1f } },
        { "Bass - Snapping Filter", C::bass, "from a bass: every attack opens the filter wide", { .listen = low, .shape = saw, .dynamics = 85, .consonants = -12, .cutoff = 220, .emphasis = 45, .follow = 30, .open = 3.5f, .output = 2.2f } },
        { "Bass - Plain Sine", C::bass, "from a bass: only the lowest tone, round and even", { .listen = low, .shape = sine, .dynamics = 60, .consonants = -18, .output = -0.9f } },
        // (until 0.6.1 "Bass - Any Instrument Down": it is on MID and goes an octave down, not for a bass. It keeps its number in the host's list)
        { "Octave - Tenor Instrument Down", C::octave, "guitar, sax, voice (not a bass): a dark synth bass below", { .shape = saw, .dynamics = 80, .consonants = -12, .every = octaveDown, .cutoff = 700, .emphasis = 20, .follow = 40, .open = 1.5f, .output = 3.2f } },
        // (the owner's own)
        { "Vocal Bass - Vocal Deep", C::vocalBass, "sing a bass line: triangle, an octave down, full and low", { .shape = triangle, .width = 47.3f, .every = octaveDown, .stretch = 80, .cutoff = 7998.97f, .output = 0.7f } },
        { "Vocal Bass - Vocal Sharp", C::vocalBass, "sing a bass line: pulse, an octave down, hollow and gritty", { .shape = pulse, .width = 47.3f, .every = octaveDown, .stretch = 30.377f, .cutoff = 4373.72f, .output = 0.7f } },
        { "Vocal Bass - Vocal Sine", C::vocalBass, "sing a bass line: sine, an octave down, the roundest", { .shape = sine, .width = 47.3f, .every = octaveDown, .stretch = 47.9258f, .cutoff = 13189.2f, .output = 0.7f } },
        // a melody: wind, strings, guitar, keys, a voice
        { "Lead - Hollow Square", C::lead, "half up, half down: hollow, like a clarinet", { .shape = pulse, .cutoff = 6000, .output = 0.8f } },
        { "Lead - Thin Pulse", C::lead, "a narrow pulse: nasal and sharp", { .shape = pulse, .width = 12 } },
        { "Lead - Pure Tone", C::lead, "a sine: only the note is left, no colour of its own", { .shape = sine, .consonants = -12, .output = 1.8f } },
        { "Lead - Reed", C::lead, "a bent triangle: soft with an edge", { .shape = triangle, .width = 12, .output = 0.6f } },
        { "Lead - Bright Saw", C::lead, "a saw that opens as you play harder", { .shape = saw, .dynamics = 85, .consonants = -6, .cutoff = 2500, .emphasis = 15, .follow = 60, .open = 1.5f, .output = 1.5f } },
        { "Lead - Talking Machine", C::lead, "for speech: all of it equally loud, the words clear", { .shape = pulse, .width = 30, .dynamics = 35, .consonants = 3, .cutoff = 5000, .output = -3 } },
        { "Octave - Saw Down", C::octave, "every 2nd cycle removed: a buzzing octave down", { .shape = saw, .every = octaveDown, .stretch = 0, .cutoff = 5000, .output = 1.2f } },
        { "Octave - Long Saw", C::octave, "each saw drawn over two cycles: a full octave down", { .shape = saw, .every = octaveDown, .cutoff = 7000, .output = 1.2f } },
        { "Octave - Half Under", C::octave, "the note and its lower octave together", { .shape = saw, .every = octaveDown, .howMuch = 50, .cutoff = 7000, .output = -0.6f } },
        { "Octave - Own Sound, Gaps", C::octave, "the instrument itself, every 2nd cycle taken out", { .shape = voice, .every = octaveDown, .stretch = 0 } },
        { "Octave - Own Sound, Long", C::octave, "the instrument itself, each cycle twice as long", { .shape = voice, .every = octaveDown, .output = 0.7f } },
        { "Filter - Follows the Note", C::filter, "the filter moves with the note: every note equally bright", { .shape = saw, .cutoff = 900, .emphasis = 30, .follow = 100, .output = 2.3f } },
        { "Filter - Opens When Loud", C::filter, "louder is brighter", { .shape = saw, .cutoff = 350, .emphasis = 35, .follow = 50, .open = 3, .output = 2.3f } },
        { "Filter - Whistling Edge", C::filter, "a strong peak that moves along with the note", { .shape = pulse, .width = 25, .cutoff = 1300, .emphasis = 70, .follow = 100, .open = 0.5f, .output = 2 } },
        { "Blend - Saw Beside", C::blend, "your sound as it is, a saw mixed in", { .shape = saw, .consonants = -60, .cutoff = 5000, .mix = 40, .output = 3.5f } },
        { "Blend - Sine Under", C::blend, "your sound with a soft octave below it", { .shape = sine, .consonants = -60, .every = octaveDown, .mix = 45, .output = 3.8f } },
        // 0.5.0: the filter's envelope and TOUCH (after the older ones, which keep their numbers in the host's list)
        { "Filter - Synth Pluck", C::filter, "every note opens the filter, which falls shut at once", { .shape = saw, .cutoff = 200, .emphasis = 35, .follow = 50, .open = 4, .attack = 1, .decay = 220, .sustain = 20, .release = 200, .touch = 0, .output = 1.6f } },
        { "Filter - Touch Pluck", C::filter, "the same, but the harder you play the further it opens", { .shape = pulse, .width = 35, .cutoff = 250, .emphasis = 30, .follow = 50, .open = 4, .attack = 1, .decay = 350, .sustain = 25, .release = 250, .touch = 75, .output = 1.7f } },
        { "Filter - Auto Wah", C::filter, "a wah that opens and closes with your playing", { .shape = saw, .dynamics = 85, .cutoff = 280, .emphasis = 65, .follow = 20, .open = 3.5f, .attack = 15, .touch = 100, .output = 1.3f } },
        { "Filter - Slow Sweep", C::filter, "for long notes: the filter opens slowly and falls back", { .shape = saw, .cutoff = 250, .emphasis = 45, .follow = 40, .open = 4, .attack = 350, .decay = 1200, .sustain = 35, .release = 400, .touch = 0, .output = 1.7f } },
        { "Bass - Plucked Synth", C::bass, "from a bass: a short, round synth pluck on every note", { .listen = low, .shape = saw, .dynamics = 80, .consonants = -12, .cutoff = 140, .emphasis = 25, .follow = 40, .open = 3.5f, .attack = 1, .decay = 260, .sustain = 15, .release = 200, .touch = 25, .output = 2.4f } },
        // 0.6.0: two shapes
        { "Bass - Saw over Square", C::bass, "from a bass: a saw, with a square an octave below it", { .listen = low, .shape = saw, .dynamics = 80, .consonants = -12, .cutoff = 600, .emphasis = 20, .follow = 40, .open = 2, .shape2 = pulse, .width2 = 35, .phase = 45, .every2 = octaveDown, .balance = 50, .output = 2.7f } },
        { "Lead - Square and Saw", C::lead, "two shapes a quarter cycle apart: broad and bright", { .shape = saw, .dynamics = 85, .consonants = -6, .cutoff = 5000, .emphasis = 10, .follow = 40, .shape2 = pulse, .width2 = 40, .phase = 90, .balance = 50, .output = 2.0f } },
        { "Octave - Sine Below", C::octave, "a reedy pulse, with a round sine an octave below it", { .shape = pulse, .width = 20, .cutoff = 4500, .shape2 = sine, .every2 = octaveDown, .balance = 55, .output = 1.2f } },
        { "Octave - Own Sound and Saw", C::octave, "the instrument itself, with a saw an octave below it", { .shape = voice, .cutoff = 6000, .shape2 = saw, .every2 = octaveDown, .balance = 45, .output = 0.2f } },
        // 0.7.0: the LFO
        { "Bass - Breathing Pulse", C::bass, "from a bass: a pulse that slowly opens and closes", { .listen = low, .shape = pulse, .width = 36, .dynamics = 80, .consonants = -12, .cutoff = 900, .emphasis = 15, .follow = 40, .open = 1.5f, .lfoRate = 0.45f, .lfoAmount = 55, .output = 2.0f } },
        { "Bass - Drifting Saws", C::bass, "from a bass: two saws sliding against each other, wide", { .listen = low, .shape = saw, .dynamics = 80, .consonants = -12, .cutoff = 1100, .emphasis = 10, .follow = 40, .open = 1.5f, .shape2 = saw, .balance = 50, .lfoRate = 0.6f, .lfoAmount = 80, .lfoWidth1 = 0, .lfoPhase2 = 1, .output = 0.3f } },
        { "Bass - Late Wobble", C::bass, "from a bass: held notes wobble, faster and faster", { .listen = low, .shape = pulse, .width = 28, .dynamics = 75, .consonants = -12, .cutoff = 800, .emphasis = 35, .follow = 40, .open = 1.5f, .lfoRate = 5, .lfoDelay = 900, .lfoAmount = 50, .output = 2.0f } },
        { "Lead - Moving Square", C::lead, "a square that keeps changing its colour, slow and rich", { .shape = pulse, .consonants = -6, .cutoff = 6000, .follow = 40, .lfoRate = 1.1f, .lfoAmount = 75, .output = 0.8f } },
        { "Lead - Late Shimmer", C::lead, "a saw and a pulse; held notes gather a shimmer", { .shape = saw, .dynamics = 85, .consonants = -6, .cutoff = 5000, .emphasis = 10, .follow = 40, .shape2 = pulse, .width2 = 40, .balance = 50, .lfoRate = 5.5f, .lfoDelay = 1000, .lfoAmount = 45, .lfoWidth1 = 0, .lfoPhase2 = 1, .output = -0.6f } },
        { "Lead - Flicker", C::lead, "jumps between hollow and nasal, six times a second", { .shape = pulse, .width = 30, .dynamics = 85, .consonants = -6, .cutoff = 4500, .emphasis = 10, .follow = 40, .lfoShape = lfoPulse, .lfoRate = 6, .lfoAmount = 45, .output = 1.4f } },
        { "Vocal Bass - Vocal Wobble", C::vocalBass, "sing a bass line: held notes speed up to a wobble", { .shape = pulse, .width = 30, .consonants = -6, .every = octaveDown, .cutoff = 1800, .emphasis = 20, .follow = 40, .lfoRate = 5, .lfoDelay = 800, .lfoAmount = 55, .output = 3.3f } },
        { "Vocal Bass - Vocal Drift", C::vocalBass, "sing a bass line: two saws drifting apart and back", { .shape = saw, .consonants = -6, .every = octaveDown, .cutoff = 2200, .emphasis = 10, .follow = 40, .shape2 = saw, .every2 = octaveDown, .balance = 50, .lfoRate = 0.7f, .lfoAmount = 100, .lfoWidth1 = 0, .lfoPhase2 = 1, .output = 1.0f } },
        { "Vocal Bass - Vocal Growl", C::vocalBass, "sing a bass line: a growling pulse over a steady sine", { .shape = pulse, .width = 45, .consonants = -6, .every = octaveDown, .stretch = 80, .cutoff = 2500, .emphasis = 20, .follow = 40, .shape2 = sine, .every2 = octaveDown, .balance = 45, .lfoShape = lfoSaw, .lfoRate = 9, .lfoAmount = 80, .output = 1.8f } },
    };
    return list;
}
const std::string& nameNow (const std::string& name)
{
    static const std::string was = "Bass - Any Instrument Down", now = "Octave - Tenor Instrument Down";   // (0.7.0)
    return name == was ? now : name;
}
} // namespace deepmorph
