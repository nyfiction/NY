// NOTES mode (1.11.0, the owner): every key plays one drum. The key map: General MIDI's drum keys (B0 = MIDI 35 up) and the keys
// Logic's acoustic drum kits add (their other hi-hat, snare, ride and crash-stop keys), each key given to one of the kit's 8 voices
// by what that voice's sound is (its sample's name, or a synth voice's place in the kit). A drum the kit hasn't got is played by its
// nearest one ("a stand-in"), or by nothing. Keys below the drums do nothing (the bass is JungBass's).
// Plain data and rules; the engine keeps the map (JungEngine::updateNoteMap), the window shows it.
#pragma once

#include "Sounds.h"
#include "Text.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace jung::notekeys
{
inline constexpr int lowestGmKey = 35, lowestLogicKey = 28, highestKey = 82;   // B0, E0, A#4
inline constexpr int standardVoice = -3, silent = -1;                          // in an Override / a Key

// What a key plays. Eight bytes, so the audio thread reads it in one go.
struct Key
{
    enum Flags : uint8_t { standIn = 1, closedHat = 2, stopsVoice = 4, rings = 8, rimTakes = 16 };   // rings: the hit before it fades away under it, else it is cut (ringsOn); rimTakes: playKey
    int8_t voice = silent;     // 0..7
    int8_t slice = -1;         // -1 = as the voice is set (and by the hit's strength)
    int8_t tune = 0;           // semitones
    uint8_t level = 100;       // % of the hit's strength
    uint16_t decayMs = 0;      // 0 = the sound's own length
    uint8_t flags = 0;
    uint8_t drum = 0;          // which drum of the kit it is (Sounds.h, drums::); follows from voice
    bool has (Flags f) const { return (flags & f) != 0; }
    bool operator== (const Key& o) const
    {
        return voice == o.voice && slice == o.slice && tune == o.tune && level == o.level && decayMs == o.decayMs && flags == o.flags;
    }
};
static_assert (sizeof (Key) == 8);

// What the player chose for a key instead (saved with the song): another sound, and / or a tuning added to the key's own.
struct Override
{
    int voice = standardVoice;   // standardVoice, silent, or 0..7
    int slice = -1;
    int tune = 0;                // -24..24
    bool isSet() const { return voice != standardVoice || tune != 0; }
};

// One of the kit's voices, as the map looks at it
struct Source
{
    std::string sample;   // the sample's id; empty = a synth voice
    int synthModel = 0;   // SynthModel
    bool none = false;    // 1.12.0: no drum of its own (its sounds are the map's, addSound; or the voice is free)
    bool operator== (const Source& o) const { return sample == o.sample && synthModel == o.synthModel && none == o.none; }
};

// The two short lines on a key ("Hi-hat" / "closed"), and the name in a sentence
struct Name { const char *line1, *line2, *full; };

inline Name nameOf (int note)
{
    switch (note)
    {
        case 28: return { "Stop", "crash 1", "Stop crash 1" };
        case 29: return { "Stop", "crash 2", "Stop crash 2" };
        case 31: return { "Foot", "splash", "Hi-hat foot splash" };
        case 32: return { "Rim", "edge", "Rimshot edge" };
        case 33: return { "Hi-hat", "pedal", "Hi-hat pedal" };
        case 34: return { "Snare", "edge", "Snare edge" };
        case 35: return { "Kick", "", "Kick" };
        case 36: return { "Kick", "", "Kick" };
        case 37: return { "Side", "stick", "Side stick" };
        case 38: return { "Snare", "", "Snare" };
        case 39: return { "Clap", "", "Clap" };
        case 40: return { "Rim-", "shot", "Rimshot" };
        case 41: return { "Low", "tom", "Low tom" };
        case 42: return { "Hi-hat", "closed", "Hi-hat closed" };
        case 43: return { "Low", "tom 2", "Low tom 2" };
        case 44: return { "Hi-hat", "pedal", "Hi-hat pedal" };
        case 45: return { "Mid tom", "low", "Mid tom low" };
        case 46: return { "Hi-hat", "open", "Hi-hat open" };
        case 47: return { "Mid tom", "high", "Mid tom high" };
        case 48: return { "High", "tom", "High tom" };
        case 49: return { "Crash", "1", "Crash 1" };
        case 50: return { "High", "tom 2", "High tom 2" };
        case 51: return { "Ride", "", "Ride" };
        case 52: return { "Ride", "edge", "Ride edge" };
        case 53: return { "Ride", "bell", "Ride bell" };
        case 54: return { "Tamb.", "", "Tambourine" };
        case 55: return { "Splash", "", "Splash" };
        case 56: return { "Cow-", "bell", "Cowbell" };
        case 57: return { "Crash", "2", "Crash 2" };
        case 58: return { "Vibra-", "slap", "Vibraslap" };
        case 59: return { "Ride", "in", "Ride in" };
        case 60: return { "Bongo", "high", "Bongo high" };
        case 61: return { "Bongo", "low", "Bongo low" };
        case 62: return { "Conga", "mute", "Conga mute" };
        case 63: return { "Conga", "high", "Conga high" };
        case 64: return { "Conga", "low", "Conga low" };
        case 65: return { "Timb.", "high", "Timbale high" };
        case 66: return { "Timb.", "low", "Timbale low" };
        case 67: return { "Agogo", "high", "Agogo high" };
        case 68: return { "Agogo", "low", "Agogo low" };
        case 69: return { "Cab-", "asa", "Cabasa" };
        case 70: return { "Shak-", "er", "Shaker" };
        case 71: return { "Whis-", "tle", "Whistle" };
        case 75: return { "Sticks", "", "Sticks" };
        default: return { "", "", "" };
    }
}

// The kit's drums by kind: the first voice that has each (-1 = none)
struct Drums
{
    int kick = -1, snare = -1, ghost = -1, rim = -1, clap = -1, hatClosed = -1, hatOpen = -1, ride = -1, crash = -1,
        tomHigh = -1, tomLow = -1, conga = -1, tambourine = -1, cowbell = -1, shaker = -1;
    int hatHalf = -1, hatPedal = -1, rideBell = -1, splash = -1, rimshot = -1;   // 1.12.0: only as sounds of their own
    bool pedalZone = false;       // the open hat's sound has the pedal as its second part
    bool rimAmongGhosts = false;  // the soft-snare voice holds strokes on the rim too (parts 3-4 medium, 5-6 hard)
};

inline Drums drumsOf (const std::array<Source, 8>& voices)
{
    Drums d;
    auto take = [] (int& slot, int v) { if (slot < 0) slot = v; };
    for (int v = 0; v < 8; ++v)
    {
        const auto& s = voices[(size_t) v];
        if (s.none)
            continue;
        const auto name = text::afterLast (s.sample, '/');
        auto has = [&name] (const char* w) { return text::containsWord (name, w); };
        const bool known = has ("Kick") || has ("Snare") || has ("Hihat") || has ("Hat") || has ("Ride") || has ("Crash") || has ("Tom")
                        || has ("Break") || has ("Clap") || has ("Rimshot") || has ("Conga") || has ("Tambourine") || has ("Cowbell") || has ("Shaker")
                        || has ("808") || has ("Block") || has ("Cymbal");
        if (s.sample.empty() || ! known)
        {   // a synth voice, or a sound of the player's own with no telling name: its place in the kit
            switch (v)
            {
                case 0: take (d.kick, v); break;
                case 1: take (d.snare, v); break;
                case 2: take (d.hatClosed, v); break;
                case 3: if (d.hatOpen < 0) { d.hatOpen = v; d.pedalZone = s.sample.empty() && s.synthModel == 2; } break;
                case 4: take (d.ghost, v); break;
                case 5: take (s.sample.empty() && s.synthModel != 0 ? d.clap : d.tomHigh, v); break;
                case 6: take (d.ride, v); break;
                default: if (s.sample.empty()) take (s.synthModel == 2 ? d.shaker : d.clap, v); break;
            }
            continue;
        }
        if (has ("Break"))
        {   // a whole break belongs to no key; a break split into its drums does
            if (text::endsWith (name, " Kick")) take (d.kick, v);
            else if (text::endsWith (name, " Snare")) take (d.snare, v);
            else if (text::endsWith (name, " Hats")) take (d.hatClosed, v);
            continue;
        }
        if (has ("Kick") || has ("808")) take (d.kick, v);
        else if (has ("Ghost") || has ("Ghosts"))
        {
            take (d.ghost, v);
            if (has ("Rimshots") && d.rim < 0) { d.rim = v; d.rimAmongGhosts = true; }
        }
        else if (has ("Rimshot")) take (d.rim, v);
        else if (has ("Clap")) take (d.clap, v);
        else if (has ("Snare")) { if (! has ("Roll")) take (d.snare, v); }
        else if (has ("Hihat") || has ("Hat"))
        {
            if (! has ("Open")) take (d.hatClosed, v);
            else if (d.hatOpen < 0) { d.hatOpen = v; d.pedalZone = has ("Pedal"); }
        }
        else if (has ("Ride") || has ("Cymbal")) take (d.ride, v);
        else if (has ("Crash")) take (d.crash, v);
        else if (has ("Tom")) take (has ("Floor") || has ("Low") ? d.tomLow : d.tomHigh, v);
        else if (has ("Conga")) take (d.conga, v);
        else if (has ("Tambourine")) take (d.tambourine, v);
        else if (has ("Cowbell")) take (d.cowbell, v);
        else if (has ("Shaker")) take (d.shaker, v);
    }
    return d;
}

// 1.12.0: a sound living in a voice, by its kind (Sounds.h); `player` = the number its keys carry
inline void addSound (Drums& d, const std::string& kind, int player)
{
    auto take = [player] (int& slot) { if (slot < 0) slot = player; };
    if (kind == "kick") take (d.kick);
    else if (kind == "snare") take (d.snare);
    else if (kind == "ghost") take (d.ghost);
    else if (kind == "sideStick") take (d.rim);
    else if (kind == "rimshot") take (d.rimshot);
    else if (kind == "clap") take (d.clap);
    else if (kind == "hatClosed") take (d.hatClosed);
    else if (kind == "hatHalf") take (d.hatHalf);
    else if (kind == "hatOpen") take (d.hatOpen);
    else if (kind == "hatPedal") take (d.hatPedal);
    else if (kind == "ride") take (d.ride);
    else if (kind == "rideBell") take (d.rideBell);
    else if (kind == "crash") take (d.crash);
    else if (kind == "splash") take (d.splash);
    else if (kind == "tomHigh") take (d.tomHigh);
    else if (kind == "tomLow") take (d.tomLow);
    else if (kind == "conga") take (d.conga);
    else if (kind == "tambourine") take (d.tambourine);
    else if (kind == "cowbell") take (d.cowbell);
    else if (kind == "shaker") take (d.shaker);
}

// Which drum a voice is (Sounds.h, drums::; a sound knows its own)
inline int drumOf (int voice, const Drums& d)
{
    if (voice < 0) return drums::own;
    if (voice == d.snare || voice == d.ghost || voice == d.rim || voice == d.rimshot) return drums::snare;
    if (voice == d.ride || voice == d.rideBell) return drums::ride;
    return voice == d.tomHigh ? drums::tomHigh : voice == d.tomLow ? drums::tomLow : voice == d.crash ? drums::crash : voice == d.splash ? drums::splash : drums::own;
}

// Whether a voice's last hit fades away under the next one (drums::fadeMs): cymbals, toms, snares, percussion. The kick's and the
// hi-hats' is cut at once, a break's too.
inline bool ringsOn (int voice, const Drums& d)
{
    if (voice < 0 || voice == d.kick || voice == d.hatClosed || voice == d.hatOpen)
        return false;
    for (const int v : { d.snare, d.ghost, d.rim, d.clap, d.ride, d.crash, d.tomHigh, d.tomLow, d.conga, d.tambourine, d.cowbell, d.shaker })
        if (v == voice)
            return true;
    return false;
}

// The standard map for a kit: what `note` plays before any choice of the player's. shank: G#1 is a hi-hat hit with the stick's
// side, as in Logic's kits (else the pedal, General MIDI's); E0..A#0 are the extra drums of Logic's kits.
inline Key standardKey (int note, const Drums& d, bool shank)
{
    if (note > highestKey || note < lowestLogicKey)
        return {};
    auto key = [] (int voice, int tune = 0, bool standIn = false, int slice = -1, int level = 100, int decayMs = 0, int flags = 0)
    {
        Key k;
        if (voice < 0)
            return k;
        k.voice = (int8_t) voice; k.slice = (int8_t) slice; k.tune = (int8_t) tune; k.level = (uint8_t) level; k.decayMs = (uint16_t) decayMs;
        k.flags = (uint8_t) (flags | (standIn ? Key::standIn : 0));
        return k;
    };
    const int snare = d.snare >= 0 ? d.snare : d.ghost;
    // Toms: two in the kit share the keys; one covers them all by its tuning; none: the kick, tuned up
    auto tom = [&] (int fromLow, int fromHigh, int fromOne, int fromKick, bool low)
    {
        if (d.tomLow >= 0 && d.tomHigh >= 0) return low ? key (d.tomLow, fromLow) : key (d.tomHigh, fromHigh);
        if (d.tomHigh >= 0) return key (d.tomHigh, fromOne);
        if (d.tomLow >= 0) return key (d.tomLow, fromOne + 7);
        return key (d.kick, fromKick, true);
    };
    auto hatClosed = [&] (bool standIn) { return key (d.hatClosed >= 0 ? d.hatClosed : d.hatOpen, 0, standIn || d.hatClosed < 0, -1, 100, d.hatClosed >= 0 ? 0 : 70, Key::closedHat); };
    auto hatPedal = [&]
    {
        if (d.hatPedal >= 0) return key (d.hatPedal);   // 1.12.0
        if (d.pedalZone) return key (d.hatOpen, 0, false, 1);
        auto k = hatClosed (true);   // no pedal in the kit: the closed hat, softer; the wheel doesn't open it
        k.level = 65;
        k.flags &= (uint8_t) ~Key::closedHat;
        return k;
    };
    const int openSlice = d.pedalZone ? 0 : -1;
    const int cymbal = d.crash >= 0 ? d.crash : d.ride;
    auto ride = [&] (bool standIn) { return key (d.ride >= 0 ? d.ride : d.crash, 0, standIn || d.ride < 0); };
    // The side stick: the kit's rim sound (among the ghosts: its takes in turn), else its soft snare. The rimshot, an accent with the
    // whole drum in it: a rim voice of its own, else the snare (1.11.1: the clicks among the ghosts are side sticks).
    auto sideStick = [&]
    {
        if (d.rim < 0) return key (d.ghost >= 0 ? d.ghost : snare, 0, true);
        return d.rimAmongGhosts ? key (d.rim, 0, false, 2, 100, 0, Key::rimTakes) : key (d.rim);
    };
    auto rimshot = [&]
    {
        if (d.rimshot >= 0) return key (d.rimshot);
        return d.rim >= 0 && d.rim < 8 && ! d.rimAmongGhosts ? key (d.rim) : key (snare, 0, true);   // (a sound's side stick is only that)
    };
    // Hand drums: the kit's conga, else its toms tuned up, short
    auto hand = [&] (int tune, bool low, int decay)
    {
        if (d.conga >= 0) return key (d.conga, tune - 4, note < 62 || note > 64, -1, 100, decay);
        const int t = low && d.tomLow >= 0 ? d.tomLow : d.tomHigh >= 0 ? d.tomHigh : d.tomLow;
        return key (t, tune, true, -1, 100, decay);
    };
    switch (note)
    {
        case 28: case 29: return key (cymbal, 0, d.crash < 0, -1, 0, 0, Key::stopsVoice);
        case 31: return key (d.hatOpen >= 0 ? d.hatOpen : d.hatClosed, 0, true, openSlice, 70, 350);
        case 32: case 40: return rimshot();
        case 33: return hatPedal();
        case 34: return key (snare, 0, true);   // 1.11.1: Logic's drummer plays its ghost notes here and on 38 by turns: one drum (the soft-snare voice has a loudness of its own)
        case 35: case 36: return key (d.kick);
        case 37: case 75: return sideStick();
        case 38: return key (snare, 0, d.snare < 0);
        case 39: return key (d.clap >= 0 ? d.clap : snare, 0, d.clap < 0);
        case 41: return tom (0, 0, -7, 5, true);
        case 42: return hatClosed (false);
        case 43: return tom (2, 0, -5, 7, true);
        case 44: return shank ? hatClosed (true) : hatPedal();
        case 45: return tom (0, -5, -4, 9, false);
        case 46: return key (d.hatOpen >= 0 ? d.hatOpen : d.hatClosed, 0, d.hatOpen < 0, openSlice);
        case 47: return tom (0, -3, -2, 11, false);
        case 48: return tom (0, 0, 0, 13, false);
        case 49: case 57: return key (cymbal, 0, d.crash < 0);
        case 50: return tom (0, 3, 3, 15, false);
        case 51: case 59: return ride (false);
        case 52: return ride (true);
        case 53: return d.rideBell >= 0 ? key (d.rideBell) : ride (true);
        case 54: return key (d.tambourine);
        case 55: return d.splash >= 0 ? key (d.splash) : key (cymbal, 5, true, -1, 100, 700);
        case 56: return key (d.cowbell);
        case 60: return hand (10, false, 180);
        case 61: return hand (6, false, 220);
        case 62: return hand (5, false, 90);
        case 63: return hand (4, false, 0);
        case 64: return hand (3, true, 0);
        case 65: return hand (7, false, 0);
        case 66: return hand (4, true, 0);
        case 69: return key (d.shaker, 0, true);
        case 70: case 82: return key (d.shaker);
        default: return {};
    }
}

inline Key withOverride (Key k, const Override& o)
{
    if (! o.isSet())
        return k;
    if (o.voice == silent)
        return {};
    if (o.voice >= 0)
    {
        k = {};
        k.voice = (int8_t) o.voice;
        k.slice = (int8_t) o.slice;
    }
    k.tune = (int8_t) std::max (-48, std::min (48, k.tune + o.tune));
    return k;
}
} // namespace jung::notekeys
