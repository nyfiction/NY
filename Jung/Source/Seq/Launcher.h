// Turns pattern-key MIDI into pattern launches (M5).
//
//   Keys (decision 1): every note from the lowest pattern key up is a pattern key, by pitch
//   class: every C = pattern 1, C# = 2, ... B = 12.
//
//   Launch: a pattern starts on the NEXT BEAT after the note (a beat = one denominator note,
//   counted from the bar start). A note exactly on a beat starts on that beat; there is no
//   tolerance for late notes (decision 7). Playback joins the pattern at the bar position, so a
//   note on beat 3 plays the pattern's beats 3-4, then its next bar.
//
//   Bars (1.10.0): while the host plays, the pattern's bar 1 is the bar whose first beat is closest to
//   the key press (originFor), so phrases and fills follow the player, not the song's bar numbers.
//   Until the switch, the previous pattern keeps playing.
//
//   Releasing the key of the playing pattern stops it on the next beat, or, if other pattern
//   keys are still held, switches to the most recently pressed of them - always, whether the
//   host plays, records or is stopped (0.13.1: the user asked twice that a release while Logic
//   plays behave as while it is stopped). Latch mode was removed; the old `keyMode` parameter is
//   kept for saved songs but ignored. Playing the key of the pattern already playing (or
//   pending) again, on another octave, only counts its bars anew.
//
//   Bass keys (0.30.0) play too: while bass keys are held and no pattern key, the bass line of
//   the last pattern played (pattern 1 at first) plays without its drums. Pressing a pattern key
//   then brings the drums in on the next beat (the bass goes on), and releasing it takes them out
//   (the bass goes on while a bass key is held). Releasing every key stops on the next beat.
//   Everything follows one clock, so drums and bass always fit, whichever starts first.
//
// No JUCE dependency, no allocation.

#pragma once

#include "PatternPlayer.h"

namespace jung
{
class Launcher
{
public:
    // 0.73.0: the downbeat just past when `ppq` is within the late window after it (else -1); see lateDownbeat.
    static double lateDownbeatOf (const BlockTime& t, double ppq) { return lateDownbeat (t, ppq); }

    // The Groove to play (audio thread, once per block). Switching keeps the playing pattern
    // number and its position: patterns are bar-locked, so the new Groove continues in phase.
    void setGroove (const Groove* g)
    {
        if (g == groove)
            return;
        const int cur = indexOf (player.getCurrent());
        const int pend = indexOf (player.getPending());
        groove = g;
        meterSet = groove != nullptr ? groove->meterSetFor (hostNumerator, hostDenominator) : -1;
        player.repoint (patternAt (cur), patternAt (pend));
    }

    // The host's meter (audio thread, every block, 0.25.0): picks the Groove's set of patterns
    // written for it. A change keeps the playing pattern number and its position, like a Groove
    // change: patterns are bar-locked, so the new meter's version continues in phase.
    void setMeter (int numerator, int denominator)
    {
        hostNumerator = numerator;
        hostDenominator = denominator;
        const int set = groove != nullptr ? groove->meterSetFor (numerator, denominator) : -1;
        if (set == meterSet)
            return;
        const int cur = indexOf (player.getCurrent());
        const int pend = indexOf (player.getPending());
        meterSet = set;
        player.repoint (patternAt (cur), patternAt (pend));
    }

    // The meter of the set playing (the main set's when the host's meter has none).
    int playingNumerator() const { return groove != nullptr ? groove->patternSet (meterSet)[0].numerator : hostNumerator; }
    int playingDenominator() const { return groove != nullptr ? groove->patternSet (meterSet)[0].denominator : hostDenominator; }

    // Every block, after the clock (1.10.0): when the song's meter changes, the bars go on being counted from the same
    // key press (the first bar in the new meter is simply the next one).
    void followBars (const BlockTime& t)
    {
        if (const double by = player.jumpedBack (t); by > 0.0)   // 1.12.0: a loop
        {
            for (int i = 0; i < numHeld; ++i)
                heldOrigin[(size_t) i] = player.movedOrigin (heldOrigin[(size_t) i], by, t);
            player.moveBack (by, t);
        }
        if (t.running && t.fromHost && lastBarLength > 0.0 && std::abs (t.barLengthPpq - lastBarLength) > 1.0e-9
            && t.barStartPpq >= lastBarStart - 1.0e-6 && t.barStartPpq <= lastBarStart + lastBarLength + 1.0e-6)
        {
            const int64_t step = t.barStartPpq > lastBarStart + 1.0e-6 ? 1 : 0;
            auto moved = [&] (double origin)
            {
                const auto count = PatternPlayer::countFrom (origin, lastBarStart, lastBarLength) + step;
                return t.barStartPpq - (double) count * t.barLengthPpq;
            };
            player.setOrigins (moved (player.getOrigin()), moved (player.getPendingOrigin()));
            for (int i = 0; i < numHeld; ++i)
                heldOrigin[(size_t) i] = moved (heldOrigin[(size_t) i]);
        }
        lastBarLength = t.running && t.fromHost ? t.barLengthPpq : 0.0;
        lastBarStart = t.barStartPpq;
    }

    // Where a key pressed at `ppq` counts its bars from (1.10.0, the owner): while the host plays, the bar's first beat
    // closest to the press (halfway: the one before); on Jung's own clock its bar 1. A key pressed late in a bar so plays
    // the pattern's last bar until that downbeat, as a pickup into its bar 1.
    static double originFor (const BlockTime& t, double ppq)
    {
        if (! t.fromHost || t.barLengthPpq <= 0.0)
            return 0.0;
        return t.barStartPpq + std::ceil ((ppq - t.barStartPpq) / t.barLengthPpq - 0.5 - 1.0e-6) * t.barLengthPpq;
    }

    void setLowestKey (int note) { lowestKey = note; }
    // "1st" (0.61.0): releasing every key plays to the next bar's beat 1 and ends there (PatternPlayer::stopAt).
    void setEndOnOne (bool on) { endOnOne = on; }

    bool isPatternKey (int note) const { return note >= lowestKey; }
    static int patternForNote (int note) { return ((note % 12) + 12) % 12; }

    // The song position of the next beat at or after `ppq`.
    static double nextBeat (const BlockTime& t, double ppq)
    {
        const double beats = std::ceil ((ppq - t.barStartPpq) / t.beatLengthPpq - 1.0e-6);
        return t.barStartPpq + beats * t.beatLengthPpq;
    }

    // Returns true if the playback schedule changed (the processor then re-collects the block).
    bool noteOn (int note, double ppq, const BlockTime& t)
    {
        if (! isPatternKey (note) || groove == nullptr || ! t.running)
            return false;
        removeHeld (note);
        if (numHeld < (int) held.size())
        {
            heldOrigin[(size_t) numHeld] = originFor (t, ppq);
            held[(size_t) numHeld++] = note;
        }
        return reschedule (ppq, t);
    }

    bool noteOff (int note, double ppq, const BlockTime& t)
    {
        if (! isPatternKey (note))
            return false;
        removeHeld (note);
        // A pattern plays only while its key (or a bass key) is held, with the host playing or stopped.
        return t.running && reschedule (ppq, t);
    }

    // How many bass keys are down (after a bass key's note-on or note-off).
    bool setBassKeysHeld (int count, double ppq, const BlockTime& t)
    {
        bassHeld = count;
        return t.running && groove != nullptr && reschedule (ppq, t);
    }

    // Transport stop (decision 7): silence now, forget held keys.
    void stopNow()
    {
        player.stop();
        numHeld = 0;
        bassHeld = 0;
    }

    // Drums playing (false while only the bass line plays), for the UI.
    bool drumsPlaying() const { return player.getCurrent() != nullptr && player.getDrums(); }

    PatternPlayer& getPlayer() { return player; }

    // For the UI: the playing pattern and the one waiting for its beat (-1 = none).
    int patternKeysHeld() const { return numHeld; }   // pattern keys down now (0.31.0: the bass stop)
    int currentPattern() const { return indexOf (player.getCurrent()); }
    int pendingPattern() const { return indexOf (player.getPending()); }
    bool isStopPending() const { return player.hasPendingSwitch() && player.getPending() == nullptr; }
    bool isEndingPending() const { return player.isEndingPending(); }   // 0.61.0

private:
    const Pattern* patternAt (int index) const
    {
        return groove != nullptr && index >= 0 && index < numPatterns ? &groove->patternSet (meterSet)[(size_t) index] : nullptr;
    }

    int indexOf (const Pattern* p) const
    {
        int set = -1, index = -1;
        return groove != nullptr && groove->locate (p, set, index) ? index : -1;
    }

    // What should play now that the keys changed: the most recent pattern key held, with drums;
    // else, with bass keys held, the last pattern's bass line alone; else nothing. A change starts
    // on the next beat. Returns true if the schedule changed.
    bool reschedule (double ppq, const BlockTime& t)
    {
        int index = -1;
        bool withDrums = false;
        const int target = targetPattern();
        // The bass line alone goes on counting as it was; a bass key that starts it counts from its own press.
        double origin = target >= 0 ? player.getTargetOrigin() : originFor (t, ppq);
        if (numHeld > 0)
        {
            origin = heldOrigin[(size_t) numHeld - 1];
            index = patternForNote (held[(size_t) numHeld - 1]);
            withDrums = true;
            lastPattern = index;
        }
        else if (bassHeld > 0)
            index = lastPattern;

        if (index == target && (index < 0 || (withDrums == player.getPendingDrums()
                                              && std::abs (origin - player.getTargetOrigin()) < 1.0e-6)))
            return false;   // already playing that way, or about to
        // 0.43.0: a stop, or the drums going off, never lands on a bar's first beat: the last pattern plays
        // that downbeat (drums and bass) and the change comes a beat later. So releasing the keys just before
        // beat 1 and pressing a new one just after it never leaves the downbeat silent (the new pattern takes
        // over on beat 2), and a stop ends on the downbeat hit.
        const bool removes = index < 0 || (index == target && ! withDrums);
        const double at = removes ? afterDownbeat (t, nextBeat (t, ppq)) : nextBeat (t, ppq);
        if (index < 0 && endOnOne && player.getCurrent() != nullptr)
            player.stopAt (nextBar (t, ppq), true);   // 0.61.0: end on the next bar's beat 1, with the ending
        else if (index < 0)
            player.stopAt (at);
        else if (const double downbeat = lateDownbeat (t, ppq); downbeat >= 0.0)
            player.play (patternAt (index), downbeat, withDrums, ppq, origin);   // the late catch on beat 1 (0.44.0)
        else
            player.play (patternAt (index), at, withDrums, -std::numeric_limits<double>::infinity(), origin);
        return true;
    }

    // The late catch (0.44.0): a key that arrives just after a bar's first beat (up to 80 ms, at most a
    // quarter of a beat: a hand on the beat, plus the host's audio delay) counts as on that beat. Returns
    // that downbeat, or -1. Every other beat keeps the exact rule (a late key waits for the next beat).
    static double lateDownbeat (const BlockTime& t, double ppq)
    {
        if (! t.running || t.barLengthPpq <= 0.0)
            return -1.0;
        const double sinceBar = std::fmod (ppq - t.barStartPpq, t.barLengthPpq);
        const double window = std::min (0.08 * t.bpm / 60.0, 0.25 * t.beatLengthPpq);
        return sinceBar > 1.0e-9 && sinceBar <= window ? ppq - sinceBar : -1.0;
    }

    // The next bar's first beat at or after `ppq` (0.61.0). A release exactly on a downbeat ends there.
    static double nextBar (const BlockTime& t, double ppq)
    {
        if (t.barLengthPpq <= 0.0)
            return nextBeat (t, ppq);
        const double bars = std::ceil ((ppq - t.barStartPpq) / t.barLengthPpq - 1.0e-6);
        return t.barStartPpq + bars * t.barLengthPpq;
    }

    // A beat that is a bar's first beat (while something plays) moves one beat later.
    double afterDownbeat (const BlockTime& t, double beat) const
    {
        if (player.getCurrent() == nullptr || t.barLengthPpq <= 0.0)
            return beat;
        const double rem = std::fmod (beat - t.barStartPpq, t.barLengthPpq);
        const bool downbeat = rem < 1.0e-6 || t.barLengthPpq - rem < 1.0e-6;
        return downbeat ? beat + t.beatLengthPpq : beat;
    }

    // The pattern that is playing, or will be once the pending switch happens.
    int targetPattern() const
    {
        return player.hasPendingSwitch() ? indexOf (player.getPending()) : indexOf (player.getCurrent());
    }

    void removeHeld (int note)
    {
        int w = 0;
        for (int r = 0; r < numHeld; ++r)
            if (held[(size_t) r] != note)
            {
                heldOrigin[(size_t) w] = heldOrigin[(size_t) r];
                held[(size_t) w++] = held[(size_t) r];
            }
        numHeld = w;
    }

    PatternPlayer player;
    const Groove* groove = nullptr;
    int meterSet = -1, hostNumerator = 4, hostDenominator = 4;
    int lowestKey = 60;
    bool endOnOne = false;
    std::array<int, 32> held {};
    std::array<double, 32> heldOrigin {};   // each held key's own count (originFor)
    double lastBarLength = 0.0, lastBarStart = 0.0;
    int numHeld = 0;
    int bassHeld = 0;
    int lastPattern = 0;   // the bass keys alone play this pattern's bass line
};
} // namespace jung
