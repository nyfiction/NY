// Plays patterns in sync with the clock: turns the steps that fall inside an audio block into
// sample-accurate voice triggers.
//
// The pattern position is never accumulated: for every block it is recomputed from the clock's
// bar position, so the pattern stays locked to the host's bars through loops, jumps, tempo and
// meter changes. A pattern of N bars plays its bar (barIndex mod N) in each host bar. Bars are
// counted from the pattern's origin: while the host plays, the downbeat closest to the key press
// (1.10.0; before, the song's own bar numbers), so a 4-bar phrase starts where its key was played.
//
// Switching: play() and stopAt() take effect at a song position (the launcher passes the next
// beat). Until then the current pattern keeps playing; from then on the new one, joined at the
// position matching the bar ("a note on beat 3 plays the pattern's beats 3-4").
//
// Meter fitting (user decision 5): a pattern is written in its own meter. In each host bar,
//   - steps beyond the host bar's length are dropped        (4/4 pattern in 3/4: beat 4 is cut)
//   - if the host bar is longer, the pattern's last beat repeats to fill it
//                                                           (4/4 pattern in 5/4: beat 4 twice)
//
// Density layers (M7): steps with layer > densityLevel are skipped (unless the mod wheel brings
// them in). Since 0.9.0 the processor leaves densityLevel at 0: the + / ++ layers belong to the
// mod wheel. The pattern's style (rolls, double-time; Groove.h) plays at max(densityLevel,
// styleLevel); since 0.9.1 the processor sets styleLevel from the top of the mod wheel, on beats
// (styleLevelFor). Polyrhythm (aftertouch) wins over the style.
//
// Polyrhythm level (aftertouch, 0.9.0; see PolyKind in Groove.h and forEachPoly below):
//   1 = polyrhythm: hats and ride become tuplet pulses (3 or 5 per beat), the backbone stays
//       straight, other hits snap to the tuplets. In verses and choruses (0.11.0) the cymbals
//       (closed/open hat, ride) keep their written groove instead, swung: hits on the 8th-note
//       grid stay, the 16th between two 8ths moves to 2/3 of the 8th (triplet swing, 3:2 for
//       quintuplets), finer hits in proportion
//   2 = extra polyrhythm: as 1, and kicks, snares and break chops (voices 1, 2, 8) move onto BIG
//       tuplets: 3 (or 5) per 2 beats - triplets at halftime - and on the last bar of every
//       4 song bars, 3 (or 5) across the whole bar. In 3/4 that bar is a hemiola (2 over 3).
//
// Intensity (the mod wheel, 0.7.0), -1..1, 0 = as written (bit-identical to no intensity):
//   - below 0 thins the groove: each non-accent hit is dropped with a chance that grows with
//     -intensity and its role (ghosts first, then soft hits, hats/ride, then the rest: at -0.5
//     about half the groove plays).
//     Accents (velocity >= 0.95, the X backbone) always play. At -1 the backbone and a few hits are left.
//   - above 0 brings in the density layers hit by hit (layer + fully by 0.67, layer ++ from 0.4,
//     fully at 1) and lifts non-accent velocities by up to 25 %.
//   Which hits play is a hash of the hit's song position and voice, so a bar replays the same
//   way (loops, bounces) at the same intensity.
//
// Swing (0.15.0), 0.5..0.75, 0.5 = straight (the hits are not touched at all, bit-identical to
// before swing existed): on a fixed grid of 8th notes (0.5 quarter from the bar start, whatever the
// meter), the 16th in the middle of each 8th moves to `swing` of it (0.58 = the 16th lands at 58 %
// of the 8th), and every finer hit moves in proportion (Pushy's 32nds), so hits keep
// their order and never leave their 8th. Rolls and double-time are swung after they are built.
// With polyrhythm the tuplet grid takes over; in verses and choruses the cymbals keep their
// groove at the larger of this swing and the polyrhythm's (see forEachPoly).
//
// No JUCE dependency; process() does not allocate.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include "Clock.h"
#include "Groove.h"
#include "VariationStore.h"

namespace jung
{
// A step that falls in the current block.
struct SeqEvent
{
    enum Kind : int8_t { drum = 0, bassNote = 1, bassRelease = 2 };

    int offset = 0;          // sample within the block
    int voice = 0;
    float velocity = 1.0f;
    int slice = -1;
    double ppq = 0.0;        // its song position
    // Bass (0.29.0): a note to play (its step and pattern, for the pitch), or the end of the
    // sounding note (a pattern switch or stop).
    Kind kind = drum;
    bool late = false;       // 0.73.0: a late-caught bass note (played at a key press, a few ms after its step)
    const BassStep* bass = nullptr;
    const Pattern* pattern = nullptr;
};

class PatternPlayer
{
public:
    static constexpr int maxEventsPerBlock = 512;

    // Plays `p` from song position `atPpq` on (the current pattern, if any, plays until then).
    // `p` must stay valid while it is current or pending (see repoint()).
    // withDrums = false (0.30.0): only the pattern's bass line plays (bass keys held, no pattern key).
    // catchUntil (0.44.0, the late catch on beat 1): `atPpq` is a downbeat just past and the key came at
    // `catchUntil`: the pattern's events from the downbeat up to then play at `catchUntil` (a few ms late)
    // instead of being lost; drums the old pattern already hit since the downbeat are not hit again.
    void play (const Pattern* p, double atPpq, bool withDrums = true,
               double catchUntil = -std::numeric_limits<double>::infinity(), double origin = 0.0)
    {
        // origin (1.10.0): the downbeat that is the pattern's bar 1 (Launcher: the one closest to the key press while
        // the host plays; 0 = the song's own bars). Phrases, fills and every "4th bar" count from it.
        pendingOrigin = origin;
        // 0.51.0: a chorus that follows a break marks its first cycle start with the ride (see chorusDownbeat).
        pendingAfterBreak = current != nullptr && current->role == PatternRole::breakdown
                            && p != nullptr && p->role == PatternRole::chorus;
        pending = p;
        pendingDrums = withDrums;
        pendingEnding = false;   // 0.61.0: only stopAt (..., true) asks for the ending
        hasSwitch = true;
        switchPpq = atPpq;
        catchUntilPpq = catchUntil;
    }

    // Stops at `atPpq` (gate mode: the next beat after the key is released). ending (0.61.0, "1st"): the stop
    // itself plays an ending at `atPpq` (a bar's beat 1): an accented kick and ride if the drums were playing, and
    // the bass's root (held a beat) if the pattern has a bass line; the pattern's own hits there don't play.
    void stopAt (double atPpq, bool ending = false)
    {
        play (nullptr, atPpq);
        pendingEnding = ending;
    }
    bool isEndingPending() const { return hasSwitch && pending == nullptr && pendingEnding; }

    // The ending's bass note: the root, accented, held a beat (the processor resolves the pitch from the keys).
    static const BassStep& endingBassStep()
    {
        static const BassStep step { 0.0, 1.0, 0, 0, 0, 1.0f, 0, false, -1, 0.0f };
        return step;
    }

    // 1.12.0 (the owner: "sometimes when the playhead returns to the start the pattern doesn't play"): how far the song jumped
    // back since the last block (a loop), 0 = it didn't. A host may turn round in the MIDDLE of a block: the block then runs on
    // past the loop's end, and a key on the loop's first beat arrives there, at the end's position. Everything that waits for, or
    // counts from, such a position belongs to the new pass: it moves back with the song, or the pattern would be silent ("not
    // begun yet") until the loop's end comes round again.
    double jumpedBack (const BlockTime& t) const
    {
        const double by = lastBlockEnd - t.ppqStart;
        return t.running && by > 0.05 ? by : 0.0;
    }
    // A position kept from before the jump, in the new pass; one that lands within a sample or two of a beat is that beat.
    static double movedBack (double ppq, double by, const BlockTime& t)
    {
        const double at = ppq - by, beat = t.barStartPpq + std::round ((at - t.barStartPpq) / t.beatLengthPpq) * t.beatLengthPpq;
        return std::abs (at - beat) <= 2.0 * t.ppqPerSample ? beat : at;
    }
    // A count that starts at the loop's end starts at its beginning; an older one goes on by the song's own bars, so every pass is alike.
    double movedOrigin (double origin, double by, const BlockTime& t) const
    {
        return origin >= lastBlockStart - t.ppqPerSample ? movedBack (origin, by, t) : origin;
    }
    void moveBack (double by, const BlockTime& t)
    {
        currentOrigin = movedOrigin (currentOrigin, by, t);
        pendingOrigin = movedOrigin (pendingOrigin, by, t);
        joinPpq = movedBack (joinPpq, by, t);
        catchUntilPpq -= by;
        for (auto& played : voicePlayedPpq)
            played = movedBack (played, by, t);
        if (hasSwitch)
        {   // still on a beat, also when the song was moved by hand
            const double at = movedBack (switchPpq, by, t);
            switchPpq = t.barStartPpq + std::ceil ((at - t.barStartPpq) / t.beatLengthPpq - 1.0e-6) * t.beatLengthPpq;
        }
    }

    // Stops now (transport stop).
    void stop()
    {
        current = pending = nullptr;
        hasSwitch = false;
        currentAfterBreak = pendingAfterBreak = false;
    }

    // The Groove changed: point at the same patterns in the new Groove.
    void repoint (const Pattern* newCurrent, const Pattern* newPending)
    {
        current = newCurrent;
        if (hasSwitch)
            pending = newPending;
    }

    bool isPlaying() const { return current != nullptr || (hasSwitch && pending != nullptr); }

    // 0.73.0: a bass key that came just after a downbeat (the late window) while the pattern played and the bass was silent
    // (no key yet): the bass line's note(s) from `fromPpq` (the downbeat) up to `untilPpq` (the key press) play at the press
    // instead of being lost, unless a bass note already sounded since the downbeat. Cleared once passed, and on a loop.
    void catchBass (double fromPpq, double untilPpq)
    {
        bassCatchFromPpq = fromPpq;
        bassCatchUntilPpq = untilPpq;
    }
    const Pattern* getCurrent() const { return current; }
    const Pattern* getPending() const { return hasSwitch ? pending : nullptr; }
    bool hasPendingSwitch() const { return hasSwitch; }
    // Whether the drums play (false: the bass line alone), now and after the pending switch.
    bool getDrums() const { return drums; }
    bool getPendingDrums() const { return hasSwitch ? pendingDrums : drums; }
    double getSwitchPpq() const { return switchPpq; }
    double getOrigin() const { return currentOrigin; }
    double getTargetOrigin() const { return hasSwitch ? pendingOrigin : currentOrigin; }
    void setOrigins (double now, double afterSwitch) { currentOrigin = now; pendingOrigin = afterSwitch; }
    double getPendingOrigin() const { return pendingOrigin; }

    // A bar's number counted from an origin (0 = the bar that starts there; negative before it).
    static int64_t countFrom (double origin, double barStart, double barLength)
    {
        return (int64_t) std::llround ((barStart - origin) / barLength);
    }

    void setDensityLevel (int level) { densityLevel = level; }
    void setPolyLevel (int level) { polyLevel = std::clamp (level, 0, 2); }
    void setStyleLevel (int level) { styleLevel = std::clamp (level, 0, 2); }
    int getStyleLevel() const { return styleLevel; }

    // The mod wheel's top (0.9.1): rolls x2 / double-time from intensity 0.8, rolls x4 /
    // double-time ++ from 0.95. Below that the wheel only brings in the density layers.
    static int styleLevelFor (float intensity) { return intensity >= 0.95f ? 2 : intensity >= 0.8f ? 1 : 0; }
    int getPolyLevel() const { return polyLevel; }
    void setIntensity (float i) { intensity = std::clamp (i, -1.0f, 1.0f); }
    float getIntensity() const { return intensity; }
    // The bass line's own (1.10.0): the mod wheel moves both, aftertouch on a pattern key the drums', on a bass key the bass's.
    void setBassIntensity (float i) { bassIntensity = std::clamp (i, -1.0f, 1.0f); }
    float getBassIntensity() const { return bassIntensity; }
    int getDensityLevel() const { return densityLevel; }

    // Bass pressure (0.35.0): poly aftertouch on the bass keys -> 0, 1 = human, 2 = rolling (set on
    // beats by the processor, like the polyrhythm level). See addBassVariations().
    void setBassLevel (int level) { bassLevel = std::clamp (level, 0, 2); }
    int getBassLevel() const { return bassLevel; }

    // Swing (see the top). The processor changes it only on beats while a pattern plays.
    void setSwing (float s) { swing = std::clamp (s, 0.5f, 0.75f); }
    float getSwing() const { return swing; }
    static bool isStraight (float s) { return s < 0.5005f; }

    // Moves a position inside its 8th (0.5 quarter grid from the bar start): the middle goes to
    // `s` of the 8th, the rest in proportion.
    static double swingPosition (double q, double s)
    {
        constexpr double eighth = 0.5;
        const double e0 = std::floor (q / eighth + 1.0e-9) * eighth;
        const double x = std::clamp ((q - e0) / eighth, 0.0, 1.0);
        const double w = x <= 0.5 ? x * 2.0 * s : s + (x - 0.5) * 2.0 * (1.0 - s);
        return e0 + w * eighth;
    }

    // Where bar variations come from (M6). nullptr = always play the patterns as written.
    void setVariations (Variations* v) { variations = v; }

    // Writes the steps inside this block (in time order) to `out` and returns how many.
    // Steps already played (see markPlayed) are not repeated, unless the song position jumped
    // backwards (a loop).
    int process (const BlockTime& t, int numSamples, SeqEvent* out, int capacity)
    {
        if (! t.running || numSamples <= 0 || t.ppqPerSample <= 0.0)
            return 0;

        genCount = 0;   // generated bass steps live until the next call (the processor plays them at once)
        const double p0 = t.ppqStart, p1 = t.ppqAt (numSamples);
        const bool sameBlock = std::abs (p0 - lastBlockStart) < 1.0e-9;   // re-collected after a launch
        if (! sameBlock && p0 < lastBlockEnd - 1.0e-6)
        {
            lastEmittedPpq = -std::numeric_limits<double>::infinity();   // jumped back: loop
            bassCatchUntilPpq = -std::numeric_limits<double>::infinity();
        }
        if (! sameBlock && p0 > bassCatchUntilPpq + 1.0e-9)
            bassCatchUntilPpq = -std::numeric_limits<double>::infinity();   // 0.73.0: the bass catch has played
        lastBlockStart = p0;
        lastBlockEnd = p1;

        // Which block a step (or switch) belongs to is decided ONLY by its sample: the first
        // sample at or after its position, offset = ceil ((pos - p0) / ppqPerSample - 1e-6). A step
        // usually falls between two samples; comparing ppq values against the block edges instead
        // could make BOTH neighbouring blocks reject it when a block starts on that next sample.
        // A switch whose sample has come becomes the current pattern.
        if (hasSwitch && sampleOffset (t, switchPpq) <= 0)
        {
            // The old pattern's bass note stops at the switch. If the switch fell INSIDE the previous block
            // (offset < 0), that block already sent the release (at its split); only a switch on this block's
            // first sample (offset == 0) sends it here. (0.45.0: it was sent again here too, cutting the new
            // pattern's first bass note off a few ms after it started: the "skipped" first beat.)
            if (current != nullptr && ! current->bass.empty() && ! sameBlock && newLine (t)
                && sampleOffset (t, switchPpq) == 0)
                switchedAt = 0;
            if (pending == nullptr && pendingEnding && sampleOffset (t, switchPpq) == 0 && switchPpq > lastEmittedPpq)
            {
                endingAt = 0;   // the ending of a stop on this block's first sample (emitted below)
                endingPattern = current;
                endingDrums = drums;
            }
            pendingEnding = false;
            currentFresh = newLine (t);   // a new pattern (not only the drums on / off)
            currentAfterBreak = pendingAfterBreak;
            current = pending;
            currentOrigin = pendingOrigin;
            drums = pendingDrums;
            joinPpq = switchPpq;
            hasSwitch = false;
            pending = nullptr;
        }

        int count = 0;
        const int split = hasSwitch ? std::clamp (sampleOffset (t, switchPpq), 0, numSamples) : numSamples;
        // The bass note of the pattern that ends stops there (the new pattern's notes take over).
        // Only the drums starting or stopping (the same pattern) leaves the bass line alone.
        if (switchedAt >= 0 && count < capacity)
            out[count++] = { switchedAt, 0, 0.0f, -1, p0, SeqEvent::bassRelease, false, nullptr, nullptr };
        switchedAt = -1;
        if (hasSwitch && split < numSamples && current != nullptr && ! current->bass.empty() && newLine (t)
            && count < capacity)
            out[count++] = { split, 0, 0.0f, -1, switchPpq, SeqEvent::bassRelease, false, nullptr, nullptr };
        if (current != nullptr)
            count = emitPattern (*current, t, numSamples, 0, split, joinPpq, drums, currentFresh, out, count, capacity,
                                 currentAfterBreak, currentOrigin);
        if (hasSwitch && pending != nullptr && split < numSamples)
            count = emitPattern (*pending, t, numSamples, split, numSamples, switchPpq, pendingDrums, newLine (t),
                                 out, count, capacity, pendingAfterBreak, pendingOrigin);
        // 0.61.0: the ending of a stop ("1st"), at the stop's sample: here when the stop falls inside this block, or
        // (endingAt == 0) when it fell on this block's first sample and was applied above. Not twice: a block collected
        // again after a launch skips it once the processor has played it (markPlayed).
        if (hasSwitch && pending == nullptr && pendingEnding && split < numSamples && switchPpq > lastEmittedPpq)
            count = emitEnding (current, drums, split, switchPpq, out, count, capacity);
        if (endingAt >= 0)
            count = emitEnding (endingPattern, endingDrums, endingAt, p0, out, count, capacity);
        endingAt = -1;

        // Time order (rolls and double-time emit out of order). Insertion sort: stable, in place.
        for (int i = 1; i < count; ++i)
        {
            const SeqEvent e = out[i];
            int j = i - 1;
            for (; j >= 0 && out[j].offset > e.offset; --j)
                out[j + 1] = out[j];
            out[j + 1] = e;
        }
        return count;
    }

    // The processor calls this for each event it actually triggers, so a second process() for
    // the same block (after a launch mid-block) only returns what has not been played yet.
    void markPlayed (double ppq, int voice = -1)
    {
        lastEmittedPpq = std::max (lastEmittedPpq, ppq);
        if (voice >= 0 && voice < (int) voicePlayedPpq.size())
            voicePlayedPpq[(size_t) voice] = ppq;   // for the late catch: what already sounded since the downbeat
    }

private:
    // Whether the pending switch starts another line: another pattern, or the same one at another of its bars (its key
    // pressed again, 1.10.0). Only the drums on / off, or the same bar again, lets the bass line go on undisturbed.
    bool newLine (const BlockTime& t) const
    {
        return pending != current
               || (current != nullptr && countFrom (currentOrigin, pendingOrigin, t.barLengthPpq) % std::max (1, current->bars) != 0);
    }

    int emitEnding (const Pattern* p, bool withDrums, int offset, double ppq, SeqEvent* out, int count, int capacity)
    {
        if (withDrums && count + 1 < capacity)
        {
            out[count++] = { offset, 0, 1.0f, -1, ppq, SeqEvent::drum, false, nullptr, nullptr };   // kick
            out[count++] = { offset, 6, 1.0f, -1, ppq, SeqEvent::drum, false, nullptr, nullptr };   // ride
        }
        if (p != nullptr && ! p->bass.empty() && count < capacity)
            out[count++] = { offset, 0, 1.0f, -1, ppq, SeqEvent::bassNote, false, &endingBassStep(), p };
        return count;
    }

    // A stable 0..1 value per hit (song position, voice): which hits the intensity keeps.
    static float hash01 (double pos, int voice)
    {
        auto x = (uint64_t) std::llround (pos * 3840.0) * 0x9E3779B97F4A7C15ull ^ (uint64_t) (voice + 1) * 0xC2B2AE3D27D4EB4Full;
        x ^= x >> 31;
        x *= 0xBF58476D1CE4E5B9ull;
        x ^= x >> 29;
        return (float) (x >> 40) / 16777216.0f;
    }

    // The block sample a song position falls on (see process()).
    static int sampleOffset (const BlockTime& t, double ppq)
    {
        return (int) std::ceil ((ppq - t.ppqStart) / t.ppqPerSample - 1.0e-6);
    }

    // Emits the steps of `p` whose sample offset is in [fromOffset, toOffset).
    // fresh: the pattern starts at `join` (another pattern or none played before): the bass note it
    // would be holding there starts at `join` (0.42.0), so the bass doesn't wait for its next note.
    int emitPattern (const Pattern& p, const BlockTime& t, int numSamples, int fromOffset, int toOffset, double join,
                     bool withDrums, bool fresh, SeqEvent* out, int count, int capacity, bool afterBreak, double origin)
    {
        const double hi = t.ppqAt (numSamples) + t.ppqPerSample;   // bars to look at end here
        const double hostBar = t.barLengthPpq;
        const double patBar = p.barLength();
        const double patBeat = p.beatLength();
        const double pulse = p.pulse();   // 1.5.0: a quarter in x/8
        const BeatGrid grid (p);
        const int64_t bars = std::max (1, p.bars);

        // The late catch (0.44.0): an event between the join (a downbeat just past) and the key press plays at
        // the key press. Its event ppq is the press, so once played it is not emitted again.
        const bool catching = catchUntilPpq > join + 1.0e-9;
        auto caughtUp = [&] (double pos) { return catching && pos < catchUntilPpq - 1.0e-9; };
        auto emit = [&] (double pos, int voice, float velocity, int slice, int layer)
        {
            if (pos < join - 1.0e-9 || count >= capacity)
                return;
            const bool late = caughtUp (pos);
            if (late ? (catchUntilPpq <= lastEmittedPpq + 1.0e-9
                        || voicePlayedPpq[(size_t) std::clamp (voice, 0, 8)] >= join - 1.0e-9)   // the old pattern hit it
                     : pos <= lastEmittedPpq + 1.0e-9)
                return;
            if (layer > densityLevel)
            {
                // Above the pressure level: only the mod wheel can bring this hit in.
                const float chance = layer == 1 ? intensity * 1.5f : (intensity - 0.4f) / 0.6f;
                if (intensity <= 0.0f || hash01 (pos, voice) >= chance)
                    return;
            }
            else if (intensity < 0.0f && velocity < 0.95f)
            {
                const bool cymbal = voice == 2 || voice == 3 || voice == 6;   // closed/open hat, ride
                const float weight = velocity <= 0.4f ? 1.6f : cymbal ? 1.0f : velocity <= 0.65f ? 1.2f : 0.7f;
                if (hash01 (pos, voice) < -intensity * weight)
                    return;
            }
            if (intensity > 0.0f && velocity < 0.95f)
                velocity = std::min (1.0f, velocity * (1.0f + 0.25f * intensity));
            const int offset = sampleOffset (t, late ? catchUntilPpq : pos);
            if (offset < fromOffset || offset >= toOffset)
                return;
            out[count++] = { offset, voice, velocity, slice, late ? catchUntilPpq : pos };
        };

        const bool polyrhythm = polyLevel >= 1;
        const int style = std::max (densityLevel, styleLevel);
        const bool doubled = ! polyrhythm && p.pressure == PressureStyle::doubleTime && style >= 1;
        const int ratchets = ! polyrhythm && p.pressure == PressureStyle::rolls && style >= 1 ? (style >= 2 ? 4 : 2) : 1;
        const double sixteenth = pulse / 4.0;
        const bool swung = ! isStraight (swing);

        // From the bar before (its last step may fall on this block's first sample).
        // barIndex: the bar's number counted from the pattern's origin; songBar: its number in the song (1.10.0).
        int64_t barIndex = countFrom (origin, t.barStartPpq, hostBar) - 1;
        const int64_t songBarOffset = t.barIndex - 1 - barIndex;
        for (double barStart = t.barStartPpq - hostBar; barStart < hi; barStart += hostBar, ++barIndex)
        {
            // Only bars with a sample in this emit range, and not wholly before the launch (so a
            // variation is generated only for bars that really play).
            if (sampleOffset (t, barStart + hostBar) < 0 || sampleOffset (t, barStart) >= toOffset
                || barStart + hostBar <= join + 1.0e-9)
                continue;
            const double patternBarStart = (double) (((barIndex % bars) + bars) % bars) * patBar;

            // This bar's hits: its stored variation, or the pattern bar as written.
            // fn (positionInBar, voice, velocity, slice, layer)
            // (No drums, no variation: none is generated for a bar where only the bass plays.)
            const VarBar* var = withDrums && variations != nullptr ? variations->forBar (&p, barIndex + songBarOffset, barIndex, hostBar) : nullptr;

            // The chorus downbeat (0.51.0): beat 1 of a chorus cycle (the pattern's first bar) gets an accented
            // ride - the first cycle start after a break, and every cycle start while the mod wheel is above
            // 20 % (0.53.0; 50 % in 0.51.0). A ride already there is raised to an accent; else one is added. No kit has a crash, so the
            // ride marks it. Only where beat 1 really plays (not a cycle joined after its downbeat).
            const bool cycleStart = (((barIndex % bars) + bars) % bars) == 0;
            const bool firstAfterBreak = afterBreak && barStart < join + bars * hostBar - 1.0e-9;
            const bool chorusDownbeat = withDrums && p.role == PatternRole::chorus && cycleStart
                                        && barStart >= join - 1.0e-9 && (firstAfterBreak || intensity > 0.2f);
            auto forEachWritten = [&] (auto&& fn)
            {
                if (var != nullptr)
                {
                    for (int i = 0; i < var->count; ++i)
                    {
                        const auto& h = var->hits[(size_t) i];
                        fn ((double) h.pos, (int) h.voice, h.velocity, (int) h.slice, (int) h.layer);
                    }
                    return;
                }
                for (const auto& s : p.steps)
                {
                    const double q = s.pos - patternBarStart;
                    if (q >= -1.0e-9 && q < patBar - 1.0e-9)
                        fn (std::max (0.0, q), s.voice, s.velocity, s.slice, s.layer);
                }
            };
            auto forEachRaw = [&] (auto&& fn)
            {
                if (! chorusDownbeat)
                {
                    forEachWritten (fn);
                    return;
                }
                bool rideOnOne = false;
                forEachWritten ([&] (double q, int voice, float vel, int slice, int layer)
                {
                    if (voice == 6 && q < 1.0e-9)
                    {
                        if (! rideOnOne)
                            fn (q, voice, std::max (vel, 1.0f), slice, 0);   // accented, and always played
                        rideOnOne = true;
                        return;
                    }
                    fn (q, voice, vel, slice, layer);
                });
                if (! rideOnOne)
                    fn (0.0, 6, 1.0f, -1, 0);
            };

            // Polyrhythm levels 1 and 2 (no allocation: fixed tables on the stack).
            //   - closed hat (voice 3) and ride (voice 7): every beat that has them plays a pulse of
            //     d tuplets (3 or 5), the first one louder: 3 or 5 against the straight 4
            //   - level 1: accents (velocity >= 0.95, the backbone) stay where they are
            //   - level 2: kick, snare and break (voices 1, 2, 8), accents too, move to the nearest
            //     BIG tuplet of their span (see bigSlots), one per voice and slot
            //   - every other hit moves to the nearest tuplet of its beat (one per voice and tuplet)
            auto forEachPoly = [&] (auto&& fn)
            {
                constexpr int maxBeats = BeatGrid::maxBeats, maxD = 5;
                const int d = p.poly == PolyKind::quintuplets ? 5 : 3;
                const int beats = grid.count;
                const bool extra = polyLevel >= 2;
                const bool keepCymbals = p.role != PatternRole::breakdown;   // verses and choruses
                const double eighth = pulse / 2;
                const double cymbalSwing = std::max (d == 5 ? 0.6 : 2.0 / 3.0, (double) swing);
                // Big tuplets: spans of 2 beats (the bar's last span may be 1), or the whole bar on
                // the last bar of every 4. A span of S beats gets the first of d, 2 (S <= 3) or the
                // other tuplet that does NOT divide S, so the slots really cross the beat.
                const int spanBeats = (((barIndex % 4) + 4) % 4) == 3 ? beats : std::min (2, beats);
                const int spans = (beats + spanBeats - 1) / spanBeats;
                std::array<uint8_t, maxBeats> cymbals {};               // bit v = voice v has hits
                std::array<float, maxBeats> cymbalAccent {};            // the loudest accent, if any
                std::array<uint8_t, maxBeats * maxD> taken {};          // bit v = voice v placed
                std::array<uint8_t, maxBeats * maxD> takenBig {};
                forEachRaw ([&] (double q, int voice, float vel, int slice, int layer)
                {
                    int beat = grid.beatAt (q);
                    if (keepCymbals && (voice == 2 || voice == 3 || voice == 6))
                    {
                        // The groove stays, swung: 8ths as written; the middle of each 8th moves
                        // to 2/3 of it for triplets, 3/5 for quintuplets (or the SWING knob's value
                        // if larger) and finer hits in proportion. Every hit plays, in the same order.
                        const double e0 = std::floor (q / eighth + 1.0e-9) * eighth;
                        const double x = std::clamp ((q - e0) / eighth, 0.0, 1.0);
                        const double w = x <= 0.5 ? x * 2.0 * cymbalSwing : cymbalSwing + (x - 0.5) * 2.0 * (1.0 - cymbalSwing);
                        fn (e0 + w * eighth, voice, vel, slice, layer);
                        return;
                    }
                    if (voice == 2 || voice == 6)
                    {
                        cymbals[(size_t) beat] |= (uint8_t) (1u << voice);
                        if (vel >= 0.95f)
                            cymbalAccent[(size_t) beat] = std::max (cymbalAccent[(size_t) beat], vel);
                        return;
                    }
                    if (extra && (voice == 0 || voice == 1 || voice == 7))
                    {
                        const int span = std::clamp (beat / spanBeats, 0, spans - 1);
                        const int first = span * spanBeats, last = std::min (beats, first + spanBeats);
                        const int n = grid.bigTupletsIn (first, last, d);
                        const double start = grid.start[(size_t) first];
                        const double len = (grid.start[(size_t) last] - start) / n;
                        const int slot = std::clamp ((int) std::lround ((q - start) / len), 0, n - 1);
                        auto& cell = takenBig[(size_t) (span * maxD + slot)];
                        if ((cell >> voice) & 1)
                            return;
                        cell = (uint8_t) (cell | (1u << voice));
                        fn (start + slot * len, voice, vel, slice, layer);
                        return;
                    }
                    if (vel >= 0.95f)
                    {
                        fn (q, voice, vel, slice, layer);   // the backbone stays straight
                        return;
                    }
                    int slot = (int) std::lround ((q - grid.start[(size_t) beat]) / (grid.length (beat) / grid.tupletsIn (beat, d)));
                    if (slot >= grid.tupletsIn (beat, d))
                    {
                        slot = 0;
                        if (++beat >= beats)
                            return;
                    }
                    auto& cell = taken[(size_t) (beat * maxD + slot)];
                    if ((cell >> voice) & 1)
                        return;
                    cell = (uint8_t) (cell | (1u << voice));
                    fn (grid.start[(size_t) beat] + slot * (grid.length (beat) / grid.tupletsIn (beat, d)), voice, vel, slice, layer);
                });
                for (int beat = 0; beat < beats; ++beat)
                    for (int voice : { 2, 6 })
                        if ((cymbals[(size_t) beat] >> voice) & 1)
                            for (int k = 0; k < grid.tupletsIn (beat, d); ++k)
                                fn (grid.start[(size_t) beat] + k * (grid.length (beat) / grid.tupletsIn (beat, d)), voice,
                                    k == 0 ? std::max (0.8f, cymbalAccent[(size_t) beat]) : 0.55f, -1, 0);
            };

            // The pattern's pressure style on top (see Groove.h): double-time compresses the bar into
            // each half; rolls repeat the roll voices' hits inside their 16th.
            auto forEachHit = [&] (auto&& fn)
            {
                if (polyrhythm)
                {
                    forEachPoly (fn);
                    return;
                }
                auto styled = [&] (double q, int voice, float vel, int slice, int layer)
                {
                    const int n = ratchets > 1 && ((p.rollVoices >> (voice & 7)) & 1) != 0 ? ratchets : 1;
                    for (int k = 0; k < n; ++k)
                    {
                        const double at = q + k * sixteenth / n;
                        fn (swung ? swingPosition (at, swing) : at, voice, k == 0 ? vel : vel * (1.0f - 0.1f * (float) k), slice, layer);
                    }
                };
                if (doubled)
                    for (int half = 0; half < 2; ++half)
                        forEachRaw ([&] (double q, int voice, float vel, int slice, int layer)
                                    { styled (q * 0.5 + half * patBar * 0.5, voice, vel, slice, layer); });
                else
                    forEachRaw (styled);
            };

            // The bar itself, cut to the host bar.
            if (withDrums)
            forEachHit ([&] (double q, int voice, float vel, int slice, int layer)
            {
                if (q < hostBar - 1.0e-9)
                    emit (barStart + q, voice, vel, slice, layer);
            });
            // A longer host bar: repeat the last beat.
            for (double fill = patBar; withDrums && fill < hostBar - 1.0e-9; fill += patBeat)
                forEachHit ([&] (double q, int voice, float vel, int slice, int layer)
                {
                    const double inLastBeat = q - (patBar - patBeat);
                    if (inLastBeat >= -1.0e-9 && fill + inLastBeat < hostBar - 1.0e-9)
                        emit (barStart + fill + std::max (0.0, inLastBeat), voice, vel, slice, layer);
                });

            // The bass line (0.29.0). Swing applies; variations don't (they never move a kick or a
            // snare); the mod wheel brings in its + / ++ notes like the drums'; rolls and double-time
            // don't apply. Under polyrhythm the notes written with a kick or snare move exactly as
            // that hit does (the same math as forEachPoly), so the bass still lands with the drums;
            // the others stay on the straight grid, as the anchor.
            auto bassPosition = [&] (const BassStep& b, double q)
            {
                if (polyrhythm && b.lockVoice >= 0)
                {
                    const int d = p.poly == PolyKind::quintuplets ? 5 : 3;
                    const int beats = grid.count;
                    const int beat = grid.beatAt (q);
                    if (polyLevel >= 2)
                    {
                        const int spanBeats = (((barIndex % 4) + 4) % 4) == 3 ? beats : std::min (2, beats);
                        const int spans = (beats + spanBeats - 1) / spanBeats;
                        const int span = std::clamp (beat / spanBeats, 0, spans - 1);
                        const int first = span * spanBeats, last = std::min (beats, first + spanBeats);
                        const int n = grid.bigTupletsIn (first, last, d);
                        const double start = grid.start[(size_t) first];
                        const double slotLen = (grid.start[(size_t) last] - start) / n;
                        return start + std::clamp ((int) std::lround ((q - start) / slotLen), 0, n - 1) * slotLen;
                    }
                    if (b.lockVelocity >= 0.95f)
                        return q;   // the backbone stays straight
                    const int n = grid.tupletsIn (beat, d);
                    const double tuplet = grid.length (beat) / n;
                    const int slot = (int) std::lround ((q - grid.start[(size_t) beat]) / tuplet);
                    return slot >= n ? grid.start[(size_t) beat + 1] : grid.start[(size_t) beat] + slot * tuplet;
                }
                return swung ? swingPosition (q, swing) : q;
            };
            auto emitBass = [&] (const BassStep& b, double at)
            {
                // Late: the pattern's catch on beat 1 (0.44.0), or a bass key's (0.73.0). The event is marked late; the processor
                // then never plucks twice (0.73.0: a bass key just before the pattern key plucked the downbeat note twice): the
                // same pitch keeps the ringing note, another pitch takes it over (BassVoice::takeOver).
                const bool patternLate = caughtUp (at);
                const bool bassLate = ! patternLate && at >= bassCatchFromPpq - 1.0e-9 && at < bassCatchUntilPpq - 1.0e-9;
                const bool late = patternLate || bassLate;
                const double lateAt = patternLate ? catchUntilPpq : bassCatchUntilPpq;
                if (at < join - 1.0e-9 || count >= capacity || (late ? lateAt : at) <= lastEmittedPpq + 1.0e-9)
                    return;
                if (bassLate && voicePlayedPpq[8] >= bassCatchFromPpq - 1.0e-9)
                    return;   // a bass note already sounded since the downbeat
                if (late && at + b.length - lateAt < 0.04 * t.bpm / 60.0)
                    return;   // 0.74.0: under 40 ms of it left: the next note comes in a moment (else two plucks a few ms apart)
                float vel = b.velocity;
                if (b.layer > densityLevel)
                {
                    const float chance = b.layer == 1 ? bassIntensity * 1.5f : (bassIntensity - 0.4f) / 0.6f;
                    if (bassIntensity <= 0.0f || hash01 (at, 8) >= chance)
                        return;
                }
                if (bassIntensity > 0.0f && vel < 0.95f)
                    vel = std::min (1.0f, vel * (1.0f + 0.25f * bassIntensity));
                if (bassLevel >= 1 && vel < 0.95f)   // bass pressure: a player's uneven touch (+-12 %)
                    vel = std::clamp (vel * (1.0f + 0.24f * (hash01 (at, 9) - 0.5f)), 0.05f, 1.0f);
                const int offset = sampleOffset (t, late ? lateAt : at);
                if (offset < fromOffset || offset >= toOffset)
                    return;
                out[count++] = { offset, 8, vel, -1, late ? lateAt : at, SeqEvent::bassNote, late, &b, &p };
            };
            auto layerPlays = [&] (const BassStep& b, double at)
            {
                if (b.layer <= densityLevel)
                    return true;
                const float chance = b.layer == 1 ? bassIntensity * 1.5f : (bassIntensity - 0.4f) / 0.6f;
                return bassIntensity > 0.0f && hash01 (at, 8) < chance;
            };
            for (const auto& b : p.bass)
            {
                const double q = b.pos - patternBarStart;
                if (q < -1.0e-9 || q >= patBar - 1.0e-9)
                    continue;
                const double at = bassPosition (b, std::max (0.0, q));
                if (at < hostBar - 1.0e-9)
                    emitBass (b, barStart + at);
                // 0.42.0: a note that began before the pattern did and still sounds at the join plays from
                // there for the rest of its length (else a pattern change left the bass silent until the
                // line's next note: the "hesitation").
                // 0.74.0: "still sounds" by its WRITTEN end (q + length): with swing (or polyrhythm) the moved start plus the
                // length reached past the beat for a 16th that ends on it, and the beat's own note was plucked twice.
                if (fresh && at < hostBar - 1.0e-9 && barStart + at < join - 1.0e-9 && barStart + q + b.length > join + 1.0e-6
                    && layerPlays (b, barStart + at) && genCount < (int) genPool.size())
                {
                    auto& g = genPool[(size_t) genCount++];
                    g = b;
                    g.length = barStart + q + b.length - join;
                    g.glide = false;
                    g.layer = 0;
                    emitBass (g, join);
                }
                for (double fill = patBar; fill < hostBar - 1.0e-9; fill += patBeat)
                {
                    const double inLastBeat = q - (patBar - patBeat);
                    if (inLastBeat >= -1.0e-9 && fill + inLastBeat < hostBar - 1.0e-9)
                        emitBass (b, barStart + fill + std::max (0.0, inLastBeat));
                }
            }
            if (bassLevel >= 1 && ! p.bass.empty())
                addBassVariations (p, patBar, pulse, grid, std::min (patBar, hostBar), patternBarStart, barStart, barIndex,
                                   layerPlays, bassPosition, emitBass);
        }
        return count;
    }

    // Bass pressure (0.35.0): more of a player's variation on top of the written line and the mod
    // wheel's + / ++ notes, never in place of them. Deterministic: every choice is a hash of the
    // song position, so a bar plays the same way again (loops, bounces) at the same level.
    //   1 human  : uneven touch (velocities, in emitBass); before a note that changes pitch, an
    //              approach note a 16th early (chromatic from below, or the scale step above);
    //              else sometimes a ghosted dead note there, as a bass player's left hand does
    //   2 rolling: also walking lines through the gaps, a figure on long notes (syncopated
    //              re-strikes, an octave-below bounce or the fifth below), grace-note hammer-ons on busy
    //              lines, and every 2nd bar a 16th run into the next bar
    //              (0.39.0; 0.35.0's random octave/arpeggio jumps and 32nd flicks are gone)
    //   Notes written with a kick or snare are never touched, and nothing is added on a step
    //   where the line already starts a note.
    template <typename LayerPlays, typename Position, typename Emit>
    void addBassVariations (const Pattern& p, double patBar, double pulse, const BeatGrid& grid, double barEnd, double patternBarStart,
                            double barStart, int64_t barIndex, LayerPlays& layerPlays, Position& position, Emit& emit)
    {
        struct N { double q, end; const BassStep* b; };
        std::array<N, 64> ns {};
        int nn = 0;
        for (const auto& b : p.bass)
        {
            const double q = b.pos - patternBarStart;
            if (q < -1.0e-9 || q >= patBar - 1.0e-9 || nn >= (int) ns.size() || ! layerPlays (b, barStart + q))
                continue;
            int i = nn++;
            while (i > 0 && ns[(size_t) i - 1].q > q) { ns[(size_t) i] = ns[(size_t) i - 1]; --i; }
            ns[(size_t) i] = { q, q + b.length, &b };
        }
        if (nn == 0)
            return;
        const double six = pulse / 4.0;
        auto startsAt = [&] (double q)
        {
            for (int i = 0; i < nn; ++i)
                if (std::abs (ns[(size_t) i].q - q) < 1.0e-6)
                    return true;
            return false;
        };
        std::array<double, 64> added {};   // steps already given a generated note in this bar
        int numAdded = 0;
        auto add = [&] (double q, double length, int degree, int octave, int accidental, float velocity)
        {
            if (q < -1.0e-9 || q >= barEnd - 1.0e-9 || genCount >= (int) genPool.size() || startsAt (q))
                return;
            for (int k = 0; k < numAdded; ++k)
                if (std::abs (added[(size_t) k] - q) < 1.0e-6)
                    return;   // one added note per step (0.39.0)
            if (numAdded < (int) added.size())
                added[(size_t) numAdded++] = q;
            while (degree > 6) { degree -= 7; ++octave; }
            while (degree < 0) { degree += 7; --octave; }
            auto& g = genPool[(size_t) genCount++];
            g = BassStep {};
            g.pos = patternBarStart + q;
            g.length = std::max (1.0e-3, length);
            g.degree = degree;
            g.octave = octave;
            g.accidental = accidental;
            g.velocity = velocity;
            emit (g, barStart + position (g, q));
        };
        auto rnd = [&] (double q, int salt) { return hash01 (barStart + q, 16 + salt); };

        // 1: approach notes and ghosts in the 16th before each next note.
        for (int i = 0; i + 1 < nn; ++i)
        {
            const auto& a = *ns[(size_t) i].b;
            const auto& n = *ns[(size_t) i + 1].b;
            const double slot = ns[(size_t) i + 1].q - six;
            if (slot < ns[(size_t) i].end - 1.0e-9 || slot <= ns[(size_t) i].q + 1.0e-9)
                continue;   // no room: the note before is still sounding there
            const bool changes = a.degree != n.degree || a.octave != n.octave || a.accidental != n.accidental;
            if (changes && rnd (slot, 1) < 0.55f)
            {
                if (rnd (slot, 2) < 0.5f)
                    add (slot, six * 0.9, n.degree, n.octave, n.accidental - 1, 0.55f);   // chromatic, from below
                else
                    add (slot, six * 0.9, n.degree + 1, n.octave, 0, 0.55f);              // the scale step above
            }
            else if (rnd (slot, 3) < 0.4f)
                add (slot, six * 0.5, a.degree, a.octave, a.accidental, 0.3f);            // a ghosted dead note
        }
        if (bassLevel < 2)
            return;

        // 2 (0.39.0, more musical: no random octave or arpeggio jumps any more):
        //   - walking lines: a gap of 3+ 16ths between two notes is filled stepwise through the scale
        //     from the note before toward the next one (16ths, or 8ths in long gaps), staying in the
        //     line's register; the last 16th is left to level 1's approach note
        //   - a figure on long notes (4+ 16ths), one per note: syncopated re-strikes (3-3-2), an
        //     octave-below bounce on the 8ths, or the fifth below and back (never higher)
        auto steps = [] (const BassStep& b) { return b.octave * 7 + b.degree; };   // scale steps, accidentals aside
        auto addStep = [&] (double at, double len, int st, float vel)
        {
            const int octave = (int) std::floor ((double) st / 7.0);
            add (at, len, st - octave * 7, octave, 0, vel);
        };
        for (int i = 0; i + 1 < nn; ++i)
        {
            const auto& a = *ns[(size_t) i].b;
            const auto& n = *ns[(size_t) i + 1].b;
            const double from = std::ceil (std::max (ns[(size_t) i].end, ns[(size_t) i].q + six) / six - 1.0e-6) * six;
            const double last = ns[(size_t) i + 1].q - 2.0 * six;   // the slot before is level 1's approach
            if (last < from - 1.0e-9 || ns[(size_t) i + 1].q - ns[(size_t) i].end < 3.0 * six - 1.0e-9 || rnd (from, 7) >= 0.75f)
                continue;
            const int slots = (int) std::lround ((last - from) / six) + 1;
            const double stride = slots >= 5 ? 2.0 * six : six;   // long gaps walk in 8ths
            const int target = steps (n);
            int cur = steps (a);
            int k = 0;
            for (double at = from; at <= last + 1.0e-9; at += stride, ++k)
            {
                if (std::abs (target - cur) > 1)
                    cur += target > cur ? 1 : -1;              // a step toward the next note
                else
                    cur = (k % 2 == 0) ? target - 1 : target + 1;   // close already: neighbour notes around it
                addStep (at, stride * 0.85, cur, grid.onBeat (at) ? 0.6f : 0.45f);
            }
        }
        //   - grace notes on busy lines: a short note on an 8th (not a kick/snare note) sometimes gets a
        //     hammer-on from the scale step below, a 32nd before it
        for (int i = 1; i < nn; ++i)
        {
            const auto& b = *ns[(size_t) i].b;
            const double q = ns[(size_t) i].q;
            const bool on8th = std::abs (q / (2.0 * six) - std::round (q / (2.0 * six))) < 1.0e-6;
            if (ns[(size_t) i].end - q < 3.0 * six - 1.0e-9 && on8th && b.lockVoice < 0 && ! b.glide
                && q - six * 0.5 > ns[(size_t) i - 1].q + 1.0e-9 && rnd (q, 8) < 0.4f)
                addStep (q - six * 0.5, six * 0.45, steps (b) - 1, 0.4f);
        }
        for (int i = 0; i < nn; ++i)
        {
            const auto& b = *ns[(size_t) i].b;
            const double q = ns[(size_t) i].q;
            const double end = std::min (ns[(size_t) i].end, i + 1 < nn ? ns[(size_t) i + 1].q : barEnd);
            if (end - q < 4.0 * six - 1.0e-9 || rnd (q, 4) >= 0.7f)
                continue;
            // One figure per long note, a few notes only (16ths after the note's start), never higher:
            //   syncopated: the note again on 3 and 6 (and 11, 14 when it is that long): 3-3-2 feel
            //   bounce    : the octave below on 2, the note on 4, the octave below on 6 ...
            //   fifth     : the fifth below on 4, the note back on 6
            const float kind = rnd (q, 9);
            const int len16 = (int) std::floor ((end - q) / six + 1.0e-6);
            const int lower = b.octave > -1 ? -1 : 0;   // an octave down while the register allows it
            auto strike = [&] (int at16, int st, float vel)
            {
                if (at16 < len16)
                    addStep (q + at16 * six, std::min (2.0, (double) (len16 - at16)) * six * 0.9, st, vel);
            };
            if (kind < 0.4f)
            {
                for (int at16 : { 3, 6, 11, 14 })
                    strike (at16, steps (b), at16 == 6 || at16 == 14 ? 0.6f : 0.45f);
            }
            else if (kind < 0.75f)
            {
                for (int at16 = 2; at16 < len16; at16 += 2)
                    strike (at16, steps (b) + ((at16 / 2) % 2 == 1 ? 7 * lower : 0), 0.5f);
            }
            else
            {
                strike (4, steps (b) - 3, 0.55f);
                strike (6, steps (b), 0.5f);
            }
        }
        // 2: every 2nd bar, a 16th run down into the next bar's first note.
        if (((barIndex % 2) + 2) % 2 == 1 && barEnd >= pulse)
        {
            const double from = barEnd - pulse;
            bool locked = false;
            for (int i = 0; i < nn; ++i)
                locked = locked || (ns[(size_t) i].b->lockVoice >= 0 && ns[(size_t) i].q >= from - 1.0e-9);
            if (! locked)
            {
                const auto& target = *ns[0].b;   // the line's first note: the next bar starts there (a loop of bars)
                const bool up = rnd (from, 5) < 0.5f;
                const int steps[] { 3, 2, 1 };
                for (int k = 0; k < 3; ++k)
                    add (from + k * six, six * 0.9, target.degree + (up ? -steps[k] : steps[k]), target.octave, 0, 0.65f);
                add (from + 3 * six, six * 0.9, target.degree, target.octave, target.accidental - 1, 0.6f);
            }
        }
    }

    const Pattern* current = nullptr;
    const Pattern* pending = nullptr;
    int switchedAt = -1;
    bool pendingEnding = false;          // 0.61.0: the pending stop plays the ending
    int endingAt = -1;                   // an ending applied at a block's first sample, to emit in that call
    const Pattern* endingPattern = nullptr;
    bool endingDrums = true;
    bool hasSwitch = false;
    bool drums = true, pendingDrums = true;
    bool currentFresh = true;   // the current pattern started fresh at joinPpq (0.42.0)
    bool currentAfterBreak = false, pendingAfterBreak = false;   // a chorus following a break (0.51.0)
    double catchUntilPpq = -std::numeric_limits<double>::infinity();   // the late catch (0.44.0)
    double bassCatchFromPpq = 0.0, bassCatchUntilPpq = -std::numeric_limits<double>::infinity();   // a bass key's (0.73.0)
    std::array<double, 9> voicePlayedPpq { -1.0e300, -1.0e300, -1.0e300, -1.0e300, -1.0e300, -1.0e300, -1.0e300, -1.0e300, -1.0e300 };
    double switchPpq = 0.0, joinPpq = 0.0;
    double currentOrigin = 0.0, pendingOrigin = 0.0;   // see play()
    int densityLevel = 0, polyLevel = 0, styleLevel = 0, bassLevel = 0;
    std::array<BassStep, 256> genPool {};   // bass pressure's notes, rebuilt every process() call (0.35.0)
    int genCount = 0;
    float intensity = 0.0f, bassIntensity = 0.0f;
    float swing = 0.5f;
    Variations* variations = nullptr;
    double lastEmittedPpq = -std::numeric_limits<double>::infinity();
    double lastBlockStart = std::numeric_limits<double>::quiet_NaN();
    double lastBlockEnd = -std::numeric_limits<double>::infinity();
};
} // namespace jung
