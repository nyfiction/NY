// An editable Groove for the step editor (M9b, message thread only).
//
// It mirrors the JSON grid format (see GrooveParser.h) cell by cell, so editing and saving never
// lose or reshape anything: every pattern has, per voice (8) and layer (base, +, ++), a string of
// bars x resolution characters ('X' accent, 'x', 'o', 'g' ghost, '.' rest), plus an optional
// slice string per voice for the base layer ('.' or 0-9a-v).
//
//   GrooveModel::fromJson -> edit -> toJson -> GrooveHolder::setFromJson (the audio thread
//   picks it up at the next block; the song saves the JSON).
//
// toJson writes the same layout as the factory files (bars separated by '|'), and only the
// lanes that have hits. (1.0.1: plain C++; the files it writes are the same as before.)

#pragma once

#include <filesystem>
#include <string>
#include <vector>
#include <array>
#include <optional>
#include "Groove.h"

namespace jung
{
struct PatternGrid
{
    static constexpr int numLayers = 3;
    std::string name;
    int bars = 1;
    int pressure = 0;                    // PressureStyle: 0 busy, 1 rolls, 2 double
    int poly = 0;                        // PolyKind: 0 triplets, 1 quintuplets
    std::vector<int> rollVoices;          // 1..8; empty = the default (2, 5, 6, 8)
    std::array<std::array<std::string, 8>, numLayers> lanes;   // [layer][voice]
    std::array<std::string, 8> slices;                          // base layer only; "" = none

    // The bass line (0.29.0, see GrooveParser.cpp parseBass): per layer a lane of note starts
    // (X x o g, S s = slide), holds (-) and rests (.); the note's degree / octave / accidental
    // strings ("" = none written); the pattern's scale and register.
    std::array<std::string, numLayers> bass;
    std::string bassDegrees, bassOctaves, bassAccidentals, bassKinds;   // bassKinds: lane "Bk" (0.89.0)
    int bassScale = 0;     // Scale (0 = minor)
    int bassLow = 28;      // the register's lowest root (MIDI)
};

// One meter's 12 patterns (0.25.0: a Groove has a main set and optional sets for other meters).
struct MeterGrids
{
    int numerator = 4, denominator = 4, resolution = 16;
    std::array<PatternGrid, numPatterns> patterns;
};

struct GrooveModel
{
    std::string id, name;
    double bpm = 174.0;
    // The meter set being edited: these fields are its live copy (everything below edits them).
    int numerator = 4, denominator = 4, resolution = 16;
    std::array<PatternGrid, numPatterns> patterns;

    // All meter sets, [0] = the main one (the file's "meter"). meterSets[activeSet] is stale while
    // it is active: its live copy is in the fields above.
    std::vector<MeterGrids> meterSets { MeterGrids{} };
    int activeSet = 0;

    int numMeterSets() const { return (int) meterSets.size(); }
    MeterGrids snapshot (int set) const;               // a set, with the live copy for the active one
    int findMeter (int num, int den) const;            // -1 = none
    void selectMeter (int set);                        // stores the live copy, loads `set`
    // Adds a set for num/den, made from the main set fitted to the new bar as playback fits it
    // (decision 5: extra beats cut, missing beats repeat the bar's last beat), so adding it changes
    // nothing audible until it is edited. Returns its index (the existing one if it exists).
    int addMeter (int num, int den);

    static constexpr const char* cellCycle = "Xxog";   // shift-click cycles through these
    static std::vector<std::string> pressureNames() { return { "busy", "rolls", "double" }; }
    static std::vector<std::string> polyNames() { return { "triplets", "quintuplets" }; }

    static std::optional<GrooveModel> fromJson (const std::string& json, std::string& error);
    std::string toJson() const;

    int steps (int pattern) const { return patterns[(size_t) pattern].bars * resolution; }
    int stepsPerBeat() const { return std::max (1, resolution / std::max (1, numerator)); }

    char cell (int pattern, int layer, int voice, int step) const;
    void setCell (int pattern, int layer, int voice, int step, char c);
    char slice (int pattern, int voice, int step) const;
    void setSlice (int pattern, int voice, int step, int slice);   // -1 = none

    // The bass line (0.29.0). A note = a start cell (velocity char, or S / s to slide in) and its
    // holds ('-'). Degree 0..6, octave -2..2, accidental -1..1.
    struct BassNote { int start = -1, length = 0; char velocity = 'x'; int degree = 0, octave = 0, accidental = 0; bool slide = false;
                      int kind = -1; int chordInterval = 0; };   // kind (0.89.0): zonekind::fall..chord, -1 none; interval (0.91.0)
    BassNote bassNoteAt (int pattern, int layer, int step) const;      // the note covering `step` (start -1 = none)
    void setBassNote (int pattern, int layer, const BassNote& note);   // replaces whatever it covers
    void removeBassNote (int pattern, int layer, int step);           // the note covering `step`
    static std::vector<std::string> scaleNames() { return { "minor", "major", "dorian", "phrygian", "mixolydian", "lydian", "harmonic", "locrian" }; }

    // Changes a pattern's length. Longer: the existing bars repeat; shorter: cut.
    void setBars (int pattern, int bars);
    void clearPattern (int pattern);
};

// Where the user's own Grooves are saved: $JUNG_USER_GROOVE_DIR (tests), else
// ~/Library/Application Support/NY/Jung/User Grooves. One file per Groove: <id>.json.
std::filesystem::path userGrooveFolder();

struct UserGroove
{
    std::string id, name, json;
    std::filesystem::path file;
};
std::vector<UserGroove> listUserGrooves();

// Saves `model` as a user Groove under a new id derived from its name ("user-<name>",
// made unique). Returns the saved file (and sets model.id), or an empty path and an error.
std::filesystem::path saveUserGroove (GrooveModel& model, std::string& error);
bool deleteUserGroove (const std::string& id);
} // namespace jung
