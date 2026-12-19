// Deep Bass (EffectsCore 1.13.0, 2026-12-18; made for Deep, the owner's plug-in for bass parts that were sung and put
// through an octaver): gives each note the part of a bass it lacks.
//
// Measured on the owner's sung basses against his real ones: under about E2 a sung bass's fundamental is weaker than
// the harmonics just over it; from E2 up it is the other way round, the harmonics are missing. So it follows the pitch:
//  - BassPitch finds the note from the low end alone (30-190 Hz), with the standard YIN difference function on a
//    decimated copy, every 5 ms. An octaver's sound is rough between notes: an unclear moment holds the last note for
//    a little while, then lets go; a new note must be heard twice, a jump within a note four times.
//  - each channel's first twelve partials are taken out by shifting them down to 0 Hz (a complex oscillator at the
//    note's frequency and a third-order low-pass), so each has its own level, and more (or less) of a partial is simply
//    added to the sound, in step with it: an equaliser that moves with the note.
//  - Sub: how near the fundamental is brought to the strongest of partials 2-4 (0 = off; 67 % = as strong; at most
//    +15 dB). A note that has it already is left alone, and one under a four-string bass's low E (41.2 Hz) is never lifted.
//  - Boom: a fundamental under about E2 that outweighs the body of the note (partials 2-6 together) is held down (50 % =
//    as strong as the body, 75 % = 3 dB under it, where real basses' low notes mostly sit; at most -10 dB; none from A2
//    up). Sub lifts past it only over 67 %, all the way at 100 % (1.15.0).
//  - Harmonics: partials 2-4 brought towards a real bass's balance under the fundamental (0, -5 and -10 dB), by this
//    share of what is missing (at most +12 dB).
//  - Octave: a sine an octave under notes above Octave from, in step with the fundamental, this share of its level;
//    never under the low E.
//  - Smooth: an octaver leaves holes and bumps among the partials (its fourth often 15-20 dB down, as a narrow pulse
//    wave's) and a buzz on top that doesn't fall as a string's. Partials 2-12 are brought towards an even fall (12 dB an
//    octave from 150 Hz), what lies between them comes down (by 12 dB at 100 %), and more over 900 Hz. The mids as a whole (over 330 Hz) keep their
//    level against the bass: what Smooth takes or gives is put back by a shelf, so the balance is the EQ's to set. Only while a note
//    is known: the first moments of a note, consonants and breaths pass as they are.
// No delay is added to the sound itself; a note is usually known ~50 ms after it starts (a breathy or sliding start: later), and its lift follows. All at 0: the input, bit
// for bit. Nothing allocated in process().
#pragma once

#include "EffectsCore/Effect.h"
#include <array>

namespace fx
{
// The pitch of a bass line, as it plays (no allocation after prepare())
class BassPitch
{
public:
    void prepare (double sampleRate);
    void reset();
    bool push (float sample);             // true: a new reading (every ~5 ms)
    double hz() const { return note; }    // the note now; while it is unclear, the last one; 0 = none yet
    bool sounding() const { return on; }  // a note is heard (or was, within the hold time)
    double clarity() const { return clear; }   // 1 = perfectly periodic
    static constexpr double lowestHz = 32.0, highestHz = 190.0;

private:
    struct Section { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0; double run (double x); };
    Section filter[3];
    std::vector<float> ring, line;
    std::vector<double> dip;
    double lowRate = 4000, note = 0, waiting = 0, clear = 0;
    int factor = 12, phase = 0, at = 0, window = 0, longest = 0, shortest = 0, hop = 20, sinceRead = 0, heldReads = 0, holdReads = 0, waited = 0;
    bool on = false;
    void read();
};

// What Deep Bass is doing, for a display
class DeepBassView
{
public:
    virtual ~DeepBassView() = default;
    virtual float noteHz() const = 0;             // 0: no note now
    virtual float liftDb (int partial) const = 0; // partials 1-12: its gain now (dB)
    virtual float partialDb (int partial) const = 0;   // partials 1-12: its level in the input (dBFS; the last note's while none sounds)
    virtual float balanceDb() const = 0;          // the shelf that keeps the mids' level while Smooth works (dB, over 330 Hz)
    virtual float octaveNow() const = 0;          // 0-1: how far the octave is in
};

const std::vector<EffectInfo>& bassEffects();     // kept out of builtInEffects() (the apps' menus), as the channel strip
std::unique_ptr<Effect> createDeepBass();

namespace deep
{
enum Param { sub, boom, harmonics, smooth, octave, octaveFrom, count };

// For a display (1.14.0): what Deep Bass decides for a note, and what that does over the whole range. The effect calls
// liftsFor itself, so a picture drawn from it is what is heard once the gains have settled.
struct Amounts { double sub = 0, boom = 0, harmonics = 0, smooth = 0; };          // 0-1
struct Lifts { std::array<double, 12> all {}, smooth {}; };                        // dB for partials 1-12; smooth: Smooth's own part
Lifts liftsFor (double noteHz, const std::array<double, 12>& levelsDb, const Amounts&);
// dB at freq, for a note at noteHz: the partials' lifts, what Smooth takes from between and over them, and its shelf
double responseDb (double freq, double noteHz, const std::array<double, 12>& liftsDb, double smooth, double shelfDb);
}
} // namespace fx
