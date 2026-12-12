// Playing from the computer's keys (2.14.0, the owner: "the key scheme is the same one used by Logic Pro and Ableton
// Live ... pressing shift plays an octave higher"). The home row is the white keys from C, the row above the black
// ones: A W S E D F T G Y H U J K O L P ; ' = C C# D D# E F F# G G# A A# B C C# D D# E F. Z / X move the octave
// down / up, C / V the velocity (Ableton's steps). Shift plays an octave higher (these keys only, never a MIDI
// keyboard). Keys by their position (eacp's KeyCode, the Mac's virtual key codes), so any layout plays the same notes.
#pragma once

#include <array>
#include <cstdint>

namespace sc::gui::typing
{
// the keys' codes: eacp's KeyCode (the Mac's virtual key codes), written out so the tests need no window
// (MainView.cpp checks them against eacp's)
namespace code
{
inline constexpr uint16_t A = 0x00, S = 0x01, D = 0x02, F = 0x03, H = 0x04, G = 0x05, Z = 0x06, X = 0x07, C = 0x08,
                          V = 0x09, W = 0x0D, E = 0x0E, R = 0x0F, Y = 0x10, T = 0x11, O = 0x1F, U = 0x20, I = 0x22,
                          P = 0x23, L = 0x25, J = 0x26, Quote = 0x27, K = 0x28, Semicolon = 0x29;
}

struct NoteKey
{
    uint16_t code;
    const char* label;   // as printed on a US keyboard
    int semitone;        // from the base C
};

inline constexpr std::array<NoteKey, 18> noteKeys { {
    { code::A, "A", 0 },  { code::W, "W", 1 },  { code::S, "S", 2 },  { code::E, "E", 3 },
    { code::D, "D", 4 },  { code::F, "F", 5 },  { code::T, "T", 6 },  { code::G, "G", 7 },
    { code::Y, "Y", 8 },  { code::H, "H", 9 },  { code::U, "U", 10 }, { code::J, "J", 11 },
    { code::K, "K", 12 }, { code::O, "O", 13 }, { code::L, "L", 14 }, { code::P, "P", 15 },
    { code::Semicolon, ";", 16 }, { code::Quote, "'", 17 },
} };

inline int semitoneOf (uint16_t key)   // -1: not a note key
{
    for (const auto& k : noteKeys)
        if (k.code == key)
            return k.semitone;
    return -1;
}

inline constexpr uint16_t octaveDown = code::Z, octaveUp = code::X, velocityDown = code::C,
                          velocityUp = code::V;
inline constexpr std::array<int, 7> velocities { 1, 20, 40, 60, 80, 100, 127 };   // C / V step through these
inline constexpr int defaultVelocityStep = 5;                                    // 100
} // namespace sc::gui::typing
