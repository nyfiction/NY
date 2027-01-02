// The bass keys (0.29.0): MIDI notes C1..B2 (36..59, Logic's names) set the bass line's tonal
// environment. No JUCE dependency, no allocation.
//
//   - The LOWEST key held is the root (its note name only; the pattern decides the octave).
//   - The other keys held choose the scale (Scale below): a major third (C+E+G) gives major, a minor
//     third (C+Eb+G) natural minor, and further notes shape it: C+Eb+G+Db = Phrygian, C+Eb+G+A =
//     Dorian, C+E+G+Bb = Mixolydian ... The first scale of the family that holds every key wins
//     (if none does, the one holding the most). No third (one key, or root and fifth) = the
//     pattern's own written scale.
//   - Latch (the default): silent until the first bass key; keys pressed together form a set (a key
//     pressed while others are held joins them, a key pressed with none held starts a new set), and
//     the set stays after the keys are released.
//   - Latch, releasing SOME keys (0.40.0, the user's request): the keys still held become the set,
//     on the next beat. So holding C+E and releasing C makes E the root. If every key is released
//     before that beat (letting go of a chord, never exactly at once), the whole set stays.
//   - Hold: the bass plays while bass keys are held, from the keys held; silent after the last one
//     is released.
//   - A change takes effect on the NEXT BEAT (like a pattern launch); with no clock running, at once.
//   - Stopping in Latch (0.31.0): while a pattern key is held (drums playing), pressing the latched
//     set's LOWEST key again, alone, turns the bass off. Holding it still plays the bass (in the
//     latched key); on its release the bass goes silent on the next beat while the drums go on.
//     The next bass key (the same one too) starts a new set and brings the bass back on its beat.
//     The latched key is shown as "off" meanwhile. Hold mode doesn't need it (release = silent).

#pragma once

#include <array>
#include <cstdint>
#include "Clock.h"
#include "Groove.h"

namespace jung
{
struct BassTonality
{
    bool active = false;          // false = the bass is silent
    int root = 0;                 // pitch class 0..11 (C = 0)
    Scale scale = Scale::minor;
    bool usePatternScale = true;  // no third: each pattern's own scale
};

class BassKeys
{
public:
    static constexpr int lowKey = 36, highKey = 59;   // C1..B2 in Logic

    static bool isBassKey (int note) { return note >= lowKey && note <= highKey; }

    void setHoldMode (bool hold) { holdMode = hold; }
    bool isHoldMode() const { return holdMode; }

    // A note-on / note-off on a bass key at song position `ppq` (t = this block's time).
    // `patternKeysHeld`: a pattern key is down (the drums play), which makes the latched set's lowest
    // key a stop key (see the top of this file).
    void noteOn (int note, double ppq, const BlockTime& t, bool patternKeysHeld = false)
    {
        const bool startsNewSet = numHeld == 0;
        if (! held[(size_t) (note - lowKey)])
            ++numHeld;   // a repeated note-on without its note-off counts once
        held[(size_t) (note - lowKey)] = true;
        if (! holdMode && startsNewSet && patternKeysHeld && ! silenced && latched != 0
            && note - lowKey == lowestBit (latched))
        {
            stopArmed = true;   // plays on (latched) while held, off after the release
            return;
        }
        stopArmed = false;     // another key joined: an ordinary set change
        silenced = false;
        if (startsNewSet)
            latched = 0;
        else if (collapsePending)
            latched = heldMask();   // a key was released and another pressed: the keys held now (0.40.0)
        collapsePending = false;
        latched |= 1u << (note - lowKey);
        schedule (holdMode ? fromMask (heldMask()) : fromMask (latched), ppq, t);
    }

    void noteOff (int note, double ppq, const BlockTime& t)
    {
        if (! held[(size_t) (note - lowKey)])
            return;
        held[(size_t) (note - lowKey)] = false;
        --numHeld;
        if (holdMode)
            schedule (fromMask (heldMask()), ppq, t);   // fewer keys, or none: silent
        else if (stopArmed && numHeld == 0)
        {
            stopArmed = false;
            silenced = true;
            schedule (BassTonality {}, ppq, t);        // Latch stop: silent from the next beat
        }
        else if (numHeld > 0)
        {
            collapsePending = true;                     // Latch (0.40.0): the keys still held, next beat
            schedule (fromMask (heldMask()), ppq, t, heldMask());
        }
        else if (collapsePending)
        {
            collapsePending = false;                    // all released within the beat: the set stays
            schedule (fromMask (latched), ppq, t);
        }
    }

    // Latch only: the bass was turned off with its lowest key (the strip shows "off").
    bool isSilenced() const { return ! holdMode && silenced; }

    // Applies a scheduled change whose beat has come (the processor calls this on every beat, and
    // once per block). Returns true if the bass just went silent (the sounding note is released).
    bool update (double ppq)
    {
        if (! hasPending || ppq < pendingPpq - 1.0e-9)
            return false;
        const bool wasActive = now.active;
        now = pending;
        hasPending = false;
        if (pendingCollapse != 0 && collapsePending)
        {
            latched = pendingCollapse;   // the keys still held at this beat are the set now
            collapsePending = false;
        }
        pendingCollapse = 0;
        return wasActive && ! now.active;
    }

    void moveBack (double by) { pendingPpq -= by; }   // 1.12.0: the song looped (PatternPlayer::jumpedBack)

    // 0.73.0: a change waiting for the next beat applies now (a bass key in the late window after a downbeat).
    bool applyPendingNow (double ppq)
    {
        if (! hasPending)
            return false;
        pendingPpq = ppq;
        update (ppq);
        return true;
    }

    const BassTonality& current() const { return now; }
    int heldCount() const { return numHeld; }   // bass keys down now (0.30.0: they also play the bass line)

    // Transport stop / prepare: in Hold mode nothing is held any more; a latched set stays.
    void reset()
    {
        held.fill (false);
        numHeld = 0;
        hasPending = false;
        stopArmed = collapsePending = false;
        pendingCollapse = 0;
        if (holdMode)
            now.active = false;
    }

    // Forget everything (a new instance, prepareToPlay).
    void clear()
    {
        held.fill (false);
        numHeld = 0;
        latched = 0;
        hasPending = false;
        stopArmed = silenced = collapsePending = false;
        pendingCollapse = 0;
        now = {};
    }

    // The scale for a set of keys: bit k of `intervals` = a key k semitones above the root.
    static bool scaleFor (uint32_t intervals, Scale& out)
    {
        const bool minor3 = (intervals >> 3) & 1, major3 = (intervals >> 4) & 1;
        static constexpr Scale majors[] { Scale::major, Scale::mixolydian, Scale::lydian };
        static constexpr Scale minors[] { Scale::minor, Scale::dorian, Scale::phrygian, Scale::harmonicMinor, Scale::locrian };
        static constexpr Scale all[] { Scale::minor, Scale::major, Scale::dorian, Scale::phrygian, Scale::mixolydian,
                                       Scale::lydian, Scale::harmonicMinor, Scale::locrian };
        auto best = [&] (const Scale* list, int n)
        {
            int bestScore = -1;
            Scale pick = list[0];
            for (int i = 0; i < n; ++i)
            {
                const uint32_t mask = scaleMask (list[i]);
                const int score = __builtin_popcount (intervals & mask) * 2 - (((intervals & ~mask) != 0) ? 1 : 0);
                if ((intervals & ~mask) == 0)
                    return list[i];   // holds every key: the first one wins
                if (score > bestScore) { bestScore = score; pick = list[i]; }
            }
            return pick;
        };
        if (major3 && ! minor3) { out = best (majors, 3); return true; }
        if (minor3 && ! major3) { out = best (minors, 5); return true; }
        if ((intervals & ~((1u << 0) | (1u << 7))) == 0)
            return false;   // no third, nothing but root and fifth: the pattern's scale
        out = best (all, 8);
        return true;
    }

private:
    static int lowestBit (uint32_t keys)
    {
        int k = 0;
        while (k < 24 && ((keys >> k) & 1) == 0)
            ++k;
        return k;
    }

    uint32_t heldMask() const
    {
        uint32_t m = 0;
        for (int k = 0; k < (int) held.size(); ++k)
            if (held[(size_t) k])
                m |= 1u << k;
        return m;
    }

    // Keys (bit k = note lowKey + k) -> root (the lowest key) and scale.
    static BassTonality fromMask (uint32_t keys)
    {
        BassTonality t;
        if (keys == 0)
            return t;   // silent
        int lowest = 0;
        while (((keys >> lowest) & 1) == 0)
            ++lowest;
        const int rootNote = lowKey + lowest;
        t.active = true;
        t.root = rootNote % 12;
        uint32_t intervals = 1;
        for (int k = lowest + 1; k < 24; ++k)
            if ((keys >> k) & 1)
                intervals |= 1u << (((lowKey + k) - rootNote) % 12);
        t.usePatternScale = ! scaleFor (intervals, t.scale);
        return t;
    }

    // collapseMask: the set this change makes latched when it applies (0 = it doesn't change the set).
    void schedule (const BassTonality& next, double ppq, const BlockTime& t, uint32_t collapseMask = 0)
    {
        pending = next;
        pendingCollapse = collapseMask;
        hasPending = true;
        pendingPpq = t.running ? Launcher_nextBeat (t, ppq) : -1.0e300;   // no clock: at once
        if (! t.running)
            update (ppq);
    }

    static double Launcher_nextBeat (const BlockTime& t, double ppq)
    {
        const double beats = std::ceil ((ppq - t.barStartPpq) / t.beatLengthPpq - 1.0e-6);
        return t.barStartPpq + beats * t.beatLengthPpq;
    }

    std::array<bool, 24> held {};
    int numHeld = 0;
    uint32_t latched = 0;
    bool holdMode = false;
    BassTonality now, pending;
    bool hasPending = false;
    double pendingPpq = 0.0;
    bool stopArmed = false, silenced = false;   // the Latch stop (0.31.0)
    bool collapsePending = false;               // 0.40.0: some keys released, the rest become the set
    uint32_t pendingCollapse = 0;
};
} // namespace jung
