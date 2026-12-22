// The factory samples' names before 0.47.0 and after (the owner's naming, 2026-11-24):
// "<Instrument> <Type> <Character> [Number]", e.g. "Drum Snare Ghost Funky", "Drum Break Jungle 3",
// "Bass Fretless C" (a bass sample also names its pitch). The number appears only where the same
// type and character repeat. Folders are unchanged.
//
// Songs and user kits saved before 0.47.0 store the OLD ids (factory: plus an old path, such as Pushy/Kick): they are
// translated on load (currentSampleId), so they play unchanged; their next save stores the new id.
// Never remove a row (1.2.0: rows map removed samples to a replacement too; every target must exist). The library tool also lists the old files (legacyFactoryFiles) so the
// installers can delete them from a library installed by an earlier version.
// The old paths are written here WITHOUT the "factory:" prefix on purpose: the installer's check
// of every sample the plugin names greps for quoted "factory:..." ids.

#pragma once

#include <string>
#include <utility>

namespace jung
{
inline const std::pair<const char*, const char*>* legacySampleNames (int& count)
{
    static const std::pair<const char*, const char*> table[] {
        { "Jungle94_Acoustic/Kick", "Jungle94_Acoustic/Drum Kick Jungle" },
        { "Jungle94_Acoustic/Snare", "Jungle94_Acoustic/Drum Snare Jungle" },
        { "Jungle94_Acoustic/Snare_Ghost", "Jungle94_Acoustic/Drum Snare Ghost Jungle" },
        { "Jungle94_Acoustic/Hat_Closed", "Jungle94_Acoustic/Drum Hihat Closed Jungle" },
        { "Jungle94_Acoustic/Hat_Open", "Jungle94_Acoustic/Drum Hihat Open Jungle" },
        { "Jungle94_Acoustic/Ride", "Jungle94_Acoustic/Drum Ride Jungle" },
        { "Jungle94/Kick", "Jungle94/Drum Kick Lo-Fi" },
        { "Jungle94/Snare", "Jungle94/Drum Snare Lo-Fi" },
        { "Jungle94/Snare_Ghost", "Jungle94/Drum Snare Ghost Lo-Fi" },
        { "Jungle94/Hat_Closed", "Jungle94/Drum Hihat Closed Lo-Fi" },
        { "Jungle94/Hat_Open", "Jungle94/Drum Hihat Open Lo-Fi" },
        { "Jungle94/Ride", "Jungle94/Drum Ride Lo-Fi" },
        { "Acoustic/Kick", "Acoustic/Drum Kick Acoustic" },
        { "Acoustic/Snare", "Acoustic/Drum Snare Acoustic" },
        { "Acoustic/Snare_Ghost", "Acoustic/Drum Snare Ghost Acoustic" },
        { "Acoustic/Hat_Closed", "Acoustic/Drum Hihat Closed Acoustic" },
        { "Acoustic/Hat_Open", "Acoustic/Drum Hihat Open Acoustic" },
        { "Acoustic/Ride", "Acoustic/Drum Ride Acoustic" },
        { "Acoustic/Tom", "Acoustic/Drum Tom Acoustic" },
        { "Acoustic/Rim", "Acoustic/Drum Rimshot Acoustic" },
        { "Pushy/Kick", "Pushy/Drum Kick Funky" },
        { "Pushy/Snare", "Pushy/Drum Snare Funky" },
        { "Pushy/Snare_Ghost", "Pushy/Drum Snare Ghost Funky" },
        { "Pushy/Hat_Closed", "Pushy/Drum Hihat Closed Funky" },
        { "Pushy/Hat_Open", "Pushy/Drum Hihat Open Funky" },
        { "Pushy/Ride", "Pushy/Drum Ride Funky" },
        { "Pushy/Snare_Roll", "Pushy/Drum Snare Roll Funky" },
        { "Classic/Kick", "Classic/Drum Kick Classic" },
        { "Classic/Snare", "Classic/Drum Snare Classic" },
        { "Classic/Snare_Ghost", "Classic/Drum Snare Ghost Classic" },
        { "Classic/Hat_Closed", "Classic/Drum Hihat Closed Classic" },
        { "Classic/Hat_Open", "Classic/Drum Hihat Open Classic" },
        { "Classic/Ride", "Classic/Drum Ride Classic" },
        { "Classic/Tom", "Classic/Drum Tom Classic" },
        { "Classic/Kick_Soft", "Classic/Drum Kick Soft" },
        { "Kicks/Kick_Boom", "Kicks/Drum Kick Boomy" },
        { "Kicks/Kick_Deep", "Kicks/Drum Kick Deep" },
        { "Kicks/Kick_Dusty", "Kicks/Drum Kick Dusty" },
        { "Kicks/Kick_Punch", "Kicks/Drum Kick Punchy" },
        { "Kicks/Kick_Thud", "Kicks/Drum Kick Thudding" },
        { "Kicks/Kick_Tight", "Kicks/Drum Kick Tight" },
        { "Snares/Snare_Crack", "Snares/Drum Snare Cracking" },
        { "Snares/Snare_Dusty", "Snares/Drum Snare Dusty" },
        { "Snares/Snare_Fat", "Snares/Drum Snare Fat" },
        { "Snares/Snare_Tight", "Snares/Drum Snare Tight" },
        { "Snares/Rim", "Snares/Drum Rimshot Synth" },
        { "Snares/Clap", "Snares/Drum Clap Synth" },
        { "Hats/Hat_Closed", "Hats/Drum Hihat Closed Synth" },
        { "Hats/Hat_Closed_Bright", "Hats/Drum Hihat Closed Bright" },
        { "Hats/Hat_Open", "Hats/Drum Hihat Open Synth" },
        { "Hats/Hat_Open_Long", "Hats/Drum Hihat Open Long" },
        { "Hats/Hat_Pedal", "Hats/Drum Hihat Pedal Synth" },
        { "Hats/Ride", "Hats/Drum Ride Synth" },
        { "Hats/Shaker", "Hats/Drum Shaker Synth" },
        { "Percussion/Tom_Low", "Percussion/Drum Tom Low" },
        { "Percussion/Tom_Mid", "Percussion/Drum Tom Mid" },
        { "Percussion/Tom_High", "Percussion/Drum Tom High" },
        { "Percussion/Conga", "Percussion/Drum Conga Synth" },
        { "Percussion/Block", "Percussion/Drum Block Synth" },
        { "Percussion/Sub_808", "Percussion/Drum Kick 808 Sub" },
        { "Breaks/Break_Jungle_165", "Breaks/Drum Break Jungle 1" },
        { "Breaks/Classic_Break_B_165", "Breaks/Drum Break Jungle 2" },
        { "Breaks/Acoustic_Break_B_165", "Breaks/Drum Break Jungle 3" },
        { "Breaks/Jungle94_Acoustic_Main_166", "Breaks/Drum Break Jungle 4" },
        { "Breaks/Jungle94_Main_166", "Breaks/Drum Break Jungle 5" },
        { "Breaks/Break_TwoStep_174", "Breaks/Drum Break Two-Step 1" },
        { "Breaks/Classic_Break_A_168", "Breaks/Drum Break Two-Step 2" },
        { "Breaks/Break_Halftime_170", "Breaks/Drum Break Halftime 1" },
        { "Breaks/Classic_Break_C_170", "Breaks/Drum Break Halftime 2" },
        { "Breaks/Break_Chopped_165", "Breaks/Drum Break Chopped" },
        { "Breaks/Break_Roller_174", "Breaks/Drum Break Roller" },
        { "Breaks/Break_Think_160", "Breaks/Drum Break Funk" },
        { "Breaks/Jungle94_Ride_166", "Breaks/Drum Break Ride 1" },
        { "Breaks/Jungle94_Acoustic_Ride_166", "Breaks/Drum Break Ride 2" },
        { "Breaks/Pushy_Break_B_180", "Breaks/Drum Break Ride 3" },
        { "Breaks/Pushy_Break_A_180", "Breaks/Drum Break Funky 1" },
        { "Breaks/Pushy_Break_34_180", "Breaks/Drum Break Funky 2" },
        { "Breaks/Pushy_Break_54_180", "Breaks/Drum Break Funky 3" },
        { "Breaks/Pushy_Break_A_Hats_180", "Breaks/Drum Break Hihat Funky" },
        { "Bass/Fretless", "Bass/Bass Fretless Flats Multi Steady" },   // 0.91.0: straight to the current name (1.2.0: Flats C gone)
        // 0.67.0: the downloaded basses of 0.66.0 (Brand New Bag, Meter Maid) replaced by the owner's own recordings.
        { "Bass/Bass Electric Motown", "Bass/Bass Precious Fingers" },
        { "Bass/Bass Electric Strut", "Bass/Bass Jazzbang AmpSim" },   // 1.2.0: Jazz Fingers gone
        // 0.91.0: the owner's own fretless recordings were all on flatwound strings: "Fretless Flats" (the owner's naming).
        { "Bass/Bass Fretless C", "Bass/Bass Fretless Flats Multi Steady" },   // 1.2.0: Flats C gone
        { "Bass/Bass Fretless Multi", "Bass/Bass Fretless Flats Multi Steady" },   // 1.2.0: Flats Multi gone
        { "Bass/Bass Fretless Multi Steady", "Bass/Bass Fretless Flats Multi Steady" },
        { "Bass/Bass Fretless Extra", "Bass/Bass Fretless Flats Extra" },
        // 1.2.0 (the owner: a smaller installer): bass samples no preset played are no longer built; a song or user kit naming
        // one plays the nearest bass still there, and the installer deletes the old files.
        { "Bass/Bass Fretless Flats C", "Bass/Bass Fretless Flats Multi Steady" },
        { "Bass/Bass Fretless Flats Multi", "Bass/Bass Fretless Flats Multi Steady" },
        { "Bass/Bass Fretless Fusion", "Bass/Bass Fretless Bridge" },
        { "Bass/Bass Fretless Fodera", "Bass/Bass Fretless Bridge" },
        { "Bass/Bass Electric Funk", "Bass/Bass Precious Fingers" },
        { "Bass/Bass Precision Thumb", "Bass/Bass Precious Fingers" },
        { "Bass/Bass Jazz Fingers", "Bass/Bass Jazzbang AmpSim" },
        { "Bass/Bass Jazz AmpSim A String", "Bass/Bass Jazzbang AmpSim" },
        { "Bass/Bass Jazz AmpSim E String", "Bass/Bass Jazzbang AmpSim" },
        // 1.5.4 (the owner: no makers' names): the same samples under new names.
        { "Bass/Bass Precision Fingers", "Bass/Bass Precious Fingers" },
        { "Bass/Bass Jazz AmpSim", "Bass/Bass Jazzbang AmpSim" },
        { "Bass/Bass Fretless Fodera Bridge", "Bass/Bass Fretless Bridge" },
        { "Bass/Bass Spector", "Bass/Bass Specta" },
    };
    count = (int) (sizeof (table) / sizeof (table[0]));
    return table;
}

// "factory:<old path>" -> "factory:<new path>"; any other id is returned unchanged.
inline std::string currentSampleId (const std::string& id)
{
    if (id.rfind ("factory:", 0) != 0)
        return id;
    const auto path = id.substr (8);
    int n = 0;
    const auto* table = legacySampleNames (n);
    for (int i = 0; i < n; ++i)
        if (path == table[i].first)
            return std::string ("factory:") + table[i].second;
    return id;
}
} // namespace jung
