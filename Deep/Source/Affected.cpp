#include "Affected.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace deep
{
namespace
{
constexpr float lowest = 20.0f, highest = 20000.0f;
constexpr float lowE = 41.2f;         // nothing is added under it (Deep Bass)
constexpr float boomEnds = 110.0f;    // Boom lets go of notes from here up (Deep Bass)
constexpr float split = 330.0f;       // TONE's bass and mids (Chain.cpp, as Smooth's)
constexpr float mudHz = 420.0f, highsHz = 2200.0f;

std::string hertz (float hz)
{
    char buf[24];
    if (hz >= 1000.0f) std::snprintf (buf, sizeof (buf), "%.1f kHz", hz / 1000.0f);
    else std::snprintf (buf, sizeof (buf), "%.0f Hz", hz);
    return buf;
}
std::pair<float, float> around (float hz) { return { hz * 0.86f, hz * 1.16f }; }   // one partial
} // namespace

Affected affectedBy (const std::string& path, const Settings& s, float note, int direction)
{
    const bool heard = note > 0.0f;
    const std::string none = "  play a note to see it";
    if (path == "Bass/Sub")
    {
        if (! heard) return { {}, "SUB" + none };
        if (note < lowE * 0.97f) return { {}, "SUB  no lift below the low E" };
        return { { around (note) }, "SUB  the note itself, " + hertz (note) };
    }
    if (path == "Bass/Boom")
    {
        if (! heard) return { {}, "BOOM" + none };
        if (note >= boomEnds) return { {}, "BOOM  only notes below A2" };
        return { { around (note) }, "BOOM  the note itself, " + hertz (note) };
    }
    if (path == "Bass/Harmonics")
    {
        if (! heard) return { {}, "HARMONICS" + none };
        return { { around (2 * note), around (3 * note), around (4 * note) }, "HARMONICS  2 to 4: " + hertz (2 * note) + " to " + hertz (4 * note) };
    }
    if (path == "Bass/Smooth")
    {
        if (! heard) return { {}, "SMOOTH" + none };
        return { { { 1.8f * note, highest } }, "SMOOTH  from " + hertz (2 * note) + " up" };
    }
    if (path == "Bass/Octave" || path == "Bass/Octave from")
    {
        if (! heard) return { {}, "OCTAVE" + none };
        if (note < std::max (s.octaveFrom, 2 * lowE) * 0.972f) return { {}, "OCTAVE  none under this note: it is below FROM" };   // (half a semitone)
        return { { around (0.5f * note) }, "OCTAVE  the added note, " + hertz (0.5f * note) };
    }
    if (path == "Tone/Tone")
    {
        if (direction < 0) return { { { lowest, split } }, "TONE  the bass, below 330 Hz" };
        if (direction > 0) return { { { split, highest } }, "TONE  the mids, above 330 Hz" };
        return { { { lowest, highest } }, "TONE  bass against mids" };
    }
    if (path == "Tone/Low cut") return { { { lowest, std::max (lowest * 1.05f, s.lowCut) } }, "LOW CUT  below " + hertz (s.lowCut) };
    if (path == "Tone/Mud") return { { { mudHz * 0.5f, mudHz * 2.0f } }, "MUD  around 420 Hz" };
    if (path == "Tone/Highs") return { { { highsHz, highest } }, "HIGHS  above 2.2 kHz" };
    if (path == "Level/Even notes") return { { { lowest, highest } }, "EVEN NOTES  everything" };
    if (path == "Level/Output") return { { { lowest, highest } }, "OUTPUT  everything" };
    return {};
}
} // namespace deep
