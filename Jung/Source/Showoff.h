// Showoff (0.58.0): for demonstration videos. While the SHOWOFF toggle (top bar, next to the version) is on, Jung
// reacts to some of what the player does with a big card for 2 seconds ("Bass ON!", the preset's name, "Chorus!").
//
// The Detector compares what Jung is doing now (a Snapshot the window takes 30 times a second) with the last one
// and returns at most one message per look: the most important change wins and nothing queues up, so a preset
// change that also swaps synth drums for real ones shows only the preset. "The first time" / "the first 3 times"
// count from the moment SHOWOFF was last switched on (start()). Pure C++, message thread only.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "Presets.h"

namespace jung::showoff
{
// The line drawing shown with a message (drawn in UI/ShowoffOverlay).
enum class Icon { bass, drums, chorus, breakdown, acoustic, synth, polyrhythm, rolls, bend,
                  fusion, jungle, dnb, electronic, dubstep, funk,
                  bendDown, modWheel, bassPressure, upright, synthBass };   // 0.59.0

struct Message
{
    std::string title;      // big and bold, e.g. "Bass ON!"
    std::string subtitle;   // one smaller line
    Icon icon = Icon::bass;
};

// What Jung is doing at one moment.
struct Snapshot
{
    int pattern = -1;              // playing pattern 0..11 (-1 = none)
    bool drums = false;            // the drums play (false: none, or the bass line alone)
    uint32_t bassKeyPresses = 0;   // counts every bass key pressed
    uint32_t presetSerial = 0;     // counts every preset applied
    int preset = -1;               // the preset applied last
    bool synthKit = false;         // most drum voices are in Synth mode
    int polyLevel = 0;             // aftertouch: 0, 1 polyrhythm, 2 extra
    int styleLevel = 0;            // the top of the mod wheel: 0, 1, 2 (rolls / double-time)
    float pitchWheel = 0.0f;       // -1..1
    // 0.59.0
    int bassPressureLevel = 0;     // aftertouch on the bass keys: 0, 1 human, 2 rolling
    float modWheel = 0.0f;         // the wheel itself, 0..1
    int bassKind = 0;              // 0 synth, 1 electric (a bass guitar sample), 2 upright (a double bass sample)
};

inline Icon iconForGroup (std::string_view group)
{
    if (group == "Fusion") return Icon::fusion;
    if (group == "Jungle" || group == "Jungle OG") return Icon::jungle;
    if (group == "Drum & Bass") return Icon::dnb;
    if (group == "Electronic D&B") return Icon::electronic;
    if (group == "Dubstep") return Icon::dubstep;
    return Icon::funk;
}

inline std::string_view groupOf (std::string_view preset)
{
    for (const auto& g : presetGroups())
        for (const char* name : g.presets)
            if (preset == name)
                return g.name;
    return {};
}

// One line per preset (a preset without one shows its name).
inline std::string presetLine (std::string_view preset)
{
    static const std::pair<const char*, const char*> lines[] {
        { "Flats Push", "Drill 'n' Bass!" },   // 0.105.0: was "Pushy"; 0.109.0: was "Fretless Push"
        { "Fretless Fusion", "Fusion Time!" },   // 0.105.0: was "Produce"
        { "Amen Jungle (Acoustic Kit)", "Amen, Brother!" },
        { "Classic Jungle", "Original Junglist!" },
        { "Shuffle Jungle", "Shuffle Up!" },
        { "Amen Jungle (Synth Kit)", "Synthetic Amen!" },
        { "Two-Step (Classic Kit)", "Two-Step!" },
        { "Halftime (Classic Kit)", "Heavy Halftime!" },
        { "Rollers (Classic Kit)", "Keep It Rolling!" },
        { "Jazzstep (Acoustic Kit)", "Jazzstep Swing!" },
        { "Techstep (Synth)", "Into the Dark!" },
        { "Neuro Rollers (Synth)", "Neuro Mode!" },
        { "Two-Step (Synth Kit)", "Circuit Two-Step!" },
        { "Wobble Dubstep (Synth)", "Wobble Wobble!" },
        { "Riddim Dubstep (Synth)", "Riddim Drop!" },
        { "Big Apple", "Big Apple Funk!" },
        { "Tower of Shower", "Sixteenth Note Heaven!" },
        { "Brand New Bag", "Get On the One!" },     // 0.66.0
        { "Meter Maid", "Second Line Strut!" },
        { "Cool Cat", "Cool Breaks!" },             // 0.85.0
        { "Produce", "Product Placement!" },     // 0.97.0; 0.105.0: was "Produce II"
        { "Pushy", "Push It Further!" },         // 0.100.0; 0.105.0: was "Pushy II"
        { "Spector Funk", "Get Down With It!" },   // 0.105.0
        { "OG Amen", "Old Skool Amen!" },   // 0.107.0: Jungle OG
        { "OG Think", "Think About It!" },
        { "OG Apache", "Bongo Rock!" },
        { "OG Hot Pants", "Hot Pants!" },
        { "OG Sesame Street", "Street Breaks!" },
    };
    for (const auto& [name, line] : lines)
        if (preset == name)
            return line;
    return std::string (preset);
}

class Detector
{
public:
    // SHOWOFF switched on: the counts start again, and what is already going on is not announced.
    void start (const Snapshot& now)
    {
        last = now;
        chorusCount = breakCount = 0;
        bassShown = drumsShown = polyShown = extraShown = styleShown = bendUpShown = bendDownShown = false;
        bassHumanShown = bassRollingShown = wheelShown = false;
        kindShown = {};
        started = true;
    }

    // The message for what changed since the last look, if any (the most important one).
    std::optional<Message> update (const Snapshot& now)
    {
        if (! started)
        {
            start (now);
            return std::nullopt;
        }
        const Snapshot was = last;
        last = now;
        auto roleOf = [] (int p) { return p < 0 ? -1 : p < 4 ? 0 : p < 8 ? 1 : 2; };   // verse, chorus, break

        // 1. A preset (it also sets the kit: no synth/real-drums message for that).
        if (now.presetSerial != was.presetSerial)
        {
            const auto& list = factoryPresets();
            if (now.preset >= 0 && now.preset < (int) list.size())
            {
                const std::string_view name = list[(size_t) now.preset].name;
                const auto group = groupOf (name);
                return Message { presetLine (name), std::string (group.empty() ? name : std::string (group) + "  \xc2\xb7  " + std::string (name)),
                                 iconForGroup (group) };
            }
        }
        // 2. Real drums <-> synth drums (a kit, or the voices' MODE).
        if (now.synthKit != was.synthKit)
            return now.synthKit ? Message { "Synth Drums!", "Every drum straight from the oscillators", Icon::synth }
                                : Message { "Real Drums!", "Sticks, skins and cymbals", Icon::acoustic };
        // 2b. Synth / electric / upright bass (a kit or the bass's MODE and sample): the first time each.
        if (now.bassKind != was.bassKind && now.bassKind >= 0 && now.bassKind < 3 && ! kindShown[(size_t) now.bassKind])
        {
            kindShown[(size_t) now.bassKind] = true;
            static const Message kinds[] {
                { "Synth Bass!", "Oscillators, filter and a sub underneath", Icon::synthBass },
                { "Electric Bass!", "Fingers on four strings", Icon::bass },
                { "Upright Bass!", "A double bass, plucked: wood and twang", Icon::upright } };
            return kinds[now.bassKind];
        }
        // 3. The first bass key.
        if (! bassShown && now.bassKeyPresses != was.bassKeyPresses)
        {
            bassShown = true;
            return Message { "Bass ON!", "The left hand sets the key, Jung plays the line", Icon::bass };
        }
        // 4. Patterns: the drums starting (once), verse -> chorus and into a break (the first 3 times each).
        const int r0 = was.drums ? roleOf (was.pattern) : -1, r1 = now.drums ? roleOf (now.pattern) : -1;
        if (r1 == 1 && r0 == 0 && chorusCount < 3)
        {
            static const char* titles[] { "Chorus!", "Here Comes the Chorus!", "Lift Off!" };
            static const char* subs[] { "Verse to chorus, right on the bar", "Ride cymbal up, energy up", "One more time!" };
            const int k = chorusCount++;
            return Message { titles[k], subs[k], Icon::chorus };
        }
        if (r1 == 2 && r0 != 2 && r0 != -1 && breakCount < 3)
        {
            static const char* titles[] { "Break It Down!", "Breakdown!", "Drop!" };
            static const char* subs[] { "From the groove into the break", "Fills, rolls and stops", "Hold on tight" };
            const int k = breakCount++;
            return Message { titles[k], subs[k], Icon::breakdown };
        }
        if (! drumsShown && now.drums && ! was.drums)
        {
            drumsShown = true;
            return Message { "Drums ON!", "Locked to the bar, in time with Logic", Icon::drums };
        }
        // 5. Aftertouch, the mod wheel's top and the pitch wheel (the first time each).
        if (! extraShown && now.polyLevel >= 2 && was.polyLevel < 2)
        {
            extraShown = polyShown = true;
            return Message { "Extra Polyrhythm!", "Press harder: kicks and snares on big triplets", Icon::polyrhythm };
        }
        if (! polyShown && now.polyLevel >= 1 && was.polyLevel < 1)
        {
            polyShown = true;
            return Message { "Polyrhythm!", "Aftertouch bends the groove into threes", Icon::polyrhythm };
        }
        if (! bassRollingShown && now.bassPressureLevel >= 2 && was.bassPressureLevel < 2)
        {
            bassRollingShown = bassHumanShown = true;
            return Message { "Walking Bass!", "Press a bass key harder: walking lines and runs", Icon::bassPressure };
        }
        if (! bassHumanShown && now.bassPressureLevel >= 1 && was.bassPressureLevel < 1)
        {
            bassHumanShown = true;
            return Message { "Human Bass!", "Aftertouch on a bass key: ghost notes and pickups", Icon::bassPressure };
        }
        if (! styleShown && now.styleLevel > 0 && was.styleLevel == 0)
        {
            styleShown = wheelShown = true;
            return Message { "Full Throttle!", "Mod wheel to the top: rolls and double-time", Icon::rolls };
        }
        if (! wheelShown && now.modWheel > 0.1f && was.modWheel <= 0.1f)
        {
            wheelShown = true;
            return Message { "Turn It Up!", "The mod wheel brings in more notes", Icon::modWheel };
        }
        if (! bendUpShown && now.pitchWheel > 0.5f && was.pitchWheel <= 0.5f)
        {
            bendUpShown = true;
            return Message { "Bend It Up!", "The pitch wheel bends every drum, live", Icon::bend };
        }
        if (! bendDownShown && now.pitchWheel < -0.5f && was.pitchWheel >= -0.5f)
        {
            bendDownShown = true;
            return Message { "Bend It Down!", "Down in pitch, down in the floor", Icon::bendDown };
        }
        return std::nullopt;
    }

    int chorusesShown() const { return chorusCount; }
    int breaksShown() const { return breakCount; }

private:
    Snapshot last;
    bool started = false;
    int chorusCount = 0, breakCount = 0;
    bool bassShown = false, drumsShown = false, polyShown = false, extraShown = false, styleShown = false;
    bool bendUpShown = false, bendDownShown = false, bassHumanShown = false, bassRollingShown = false, wheelShown = false;
    std::array<bool, 3> kindShown {};
};
} // namespace jung::showoff
