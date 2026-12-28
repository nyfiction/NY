// Factory presets: a Groove plus the kit that plays it (Source/Kits.h) plus global settings.
// They are the plugin's "programs", so Logic lists them in its preset menu; the window has a
// PRESET menu too. A new Jung loads preset 0, "Flats Push" ("Pushy" until 0.105.0,
// "Fretless Push" until 0.109.0).
//
// Applying a preset first resets every parameter to its default, then sets the preset's
// globals, applies its kit and selects its Groove. Songs remember their preset by name since
// 0.15.0 (the menu label only: a song never re-applies its preset). 0.25.0 removed P34 and P54
// (Pushy in 3/4 and 5/4): every Groove now has 3/4, 5/4 and 7/4 versions, picked by the host's
// meter. Globals not listed keep their default, e.g.
// swing 50 % = straight.

#pragma once
#include <algorithm>
#include <array>

#include <string_view>
#include <utility>
#include <vector>
#include "Catalog.h"
#include "Kits.h"

namespace jung
{
struct Preset
{
    const char* name;
    const char* groove;             // factory Groove id
    const char* kit;                // factory kit id
    const char* bassKit;            // 0.112.0: factory bass kit id (the user: a preset names its bass kit; nullptr = the kit's)
    std::vector<std::pair<const char*, float>> globals;   // global parameter id -> value
    // 0.98.0: bass settings of this preset's own, set after its kit (and its bass kit); the bass counts as that bass kit,
    // not "(edited)". Produce II shares the Produce kit but plays its bass louder.
    std::vector<std::pair<const char*, float>> bassSettings {};
    // 1.8.0: this preset's own drum settings, set after its kit (still that kit, not "(edited)"): full parameter ids, meant
    // for VELOCITY, so presets sharing a kit can play a voice harder or softer: { { "v2_push", -20.0f } }. (The bass's own is
    // "bass_push" in bassSettings.)
    std::vector<std::pair<const char*, float>> voiceSettings {};
};

// 1.7.0 (the owner): the downloads have only these presets, Big Apple first (a new Jung's); the owner's own builds have
// them all (JUNG_LOCAL_PRESETS). Only their kits (publicKitIds, Kits.h), Grooves (CMakeLists.txt) and samples are shipped.
inline const std::vector<std::string_view>& publicPresetNames()
{
    static const std::vector<std::string_view> names {
        "Big Apple", "Two-Step (Classic Kit)", "Halftime (Classic Kit)", "Rollers (Classic Kit)", "Amino Jungle (Synth Kit)",
        "Techstep (Synth)", "Neuro Rollers (Synth)", "Two-Step (Synth Kit)", "Wobble Dubstep (Synth)", "Riddim Dubstep (Synth)" };
    return names;
}

inline const std::vector<Preset>& factoryPresets()
{
    // 0.10.0 and 0.12.0 reordered the list at the user's request (no songs used it yet).
    static const std::vector<Preset> list = [] {
    std::vector<Preset> list {
        // 0: mid-90s drill'n'bass style: fast funk-kit programming, 32nd edits and stutters.
        { "Flats Push",                 "pushy",          "pushy", "bass-fretless-flats-extra",   // 0.105.0: was "Pushy"; 0.109.0: was "Fretless Push"
             { { "varAmount", 0.45f }, { "masterVol", 3.0f } },   // 0.60.0: +4 dB (4 dB under the others); 1.10.0: 3, room for pressing hard (Triplets + Intensity peaked at 1.04)
          { { "bass_level", -15.8f } } },   // 0.103.0: -1 dB vs its kit (-14.8): bass +1.3 -> +0.3 LU over the drums (Fusion balance)
        { "Amino Jungle (Acoustic Kit)", "jungle",         "acoustic", "bass-fretless-flats-steady", {} },
        { "Two-Step (Classic Kit)",     "twostep",        "classic", "bass-reese",  { { "masterVol", -1.0f } } },   // 1.10.0: room for fills and pressing hard (as Rollers, Wobble, Brand New Bag)
        // Early ragga-jungle style: original patterns, real drums with the '94 sampler sound.
        { "Classic Jungle",             "classic-jungle", "jungle94-acoustic", "bass-sine-sub", { { "varAmount", 0.35f } } },
        { "Halftime (Classic Kit)",     "halftime",       "classic-halftime", "bass-reese",  {} },   // 0.80.0: its own break (was the Two-Step one)
        { "Rollers (Classic Kit)",      "rollers",        "classic", "bass-reese",  { { "masterVol", -1.0f } } },
        // Electronic drum&bass, every voice synthesized (0.10.0).
        { "Techstep (Synth)",           "twostep",        "techstep", "bass-techstep-reese", { { "varAmount", 0.25f } } },
        { "Neuro Rollers (Synth)",      "rollers",        "neuro", "bass-neuro-growl",    { { "varAmount", 0.2f }, { "masterVol", -1.0f } } },
        { "Two-Step (Synth Kit)",       "twostep",        "synth", "bass-acid-square",    { { "masterVol", -1.0f } } },   // 1.10.0: room for pressing hard (peaked at 1.0)
        { "Amino Jungle (Synth Kit)",    "jungle",         "synth", "bass-acid-square",    {} },
        // Swung (0.15.0): the SWING knob shuffles the 16ths. Jazzstep: late-90s jazzy drum&bass,
        // rolling acoustic kit; Shuffle Jungle: the '94 sampler kit over the classic jungle-style Groove.
        { "Jazzstep (Acoustic Kit)",    "rollers",        "acoustic-jazzstep", "bass-fretless-flats-steady", { { "swing", 0.62f }, { "varAmount", 0.4f }, { "masterVol", -1.0f } } },
        { "Shuffle Jungle",             "jungle",         "jungle94-acoustic-shuffle", "bass-sine-sub", { { "swing", 0.57f }, { "varAmount", 0.35f }, { "masterVol", -1.0f } },
          { { "bass_level", -13.2f } } },   // 0.103.0: +2 dB vs its kit's sub (-15.2): -6.4 -> -4.4 LU under the drums (Jungle balance)
        // Fast dubstep, all synth, each with its own kit and bass (0.33.0): halftime drums at 150 / 160 bpm.
        { "Wobble Dubstep (Synth)",     "dubstep",        "wobble", "bass-wobble",   { { "varAmount", 0.25f }, { "masterVol", -1.0f } } },
        { "Riddim Dubstep (Synth)",     "riddim",         "riddim", "bass-riddim",   { { "varAmount", 0.15f }, { "masterVol", -1.0f } } },   // 0.34.0: 1 dB headroom
        // Late-70s British jazz-rock (0.53.0): original patterns, natural kit, fretless.
        { "Fretless Fusion",            "produce",        "produce", "bass-fretless-fodera-bridge",   // 0.105.0: was "Produce"
           { { "varAmount", 0.3f } } },
        // Funk (0.55.0), real drums and basses (CC0 libraries): Big Apple (heavy, swung, an upright), Tower of Shower (tight
        // 16th-note funk, a busy bass).
        { "Big Apple",                  "bigapple",       "bigapple", "bass-upright-jazz", { { "swing", 0.56f }, { "varAmount", 0.3f }, { "masterVol", 2.5f } } },   // +2.5 dB: its peak was 0.47
        // 0.113.0 (the user): the owner's P-Bass played with the fingers (Brand New Bag's bass kit), cleared of mud for the busy
        // 16ths: a low shelf -6 dB at 70 Hz (sub rumble), MID +7 dB at 800 Hz (the notes' definition), low-pass 4 kHz; level
        // -14.5 keeps the old bass's place against the drums (-0.9 LU over verse 1 + chorus 1). Measured, octave bands vs the
        // bass's total: 31.5 Hz -12.1 -> -15.7 dB, 1 kHz -34.1 -> -28.1 (Meter Maid's -29). The tower kit's own bass is unchanged.
        { "Tower of Shower",            "tower",          "tower", "bass-precision-fingers", { { "varAmount", 0.25f }, { "masterVol", -1.5f } },   // 1.5 dB headroom (peak 0.97)
          // 0.114.0 (the user): LOW 0 dB (was -6: the shelf and its 70 Hz stay set, off)
          { { "bass_level", -14.5f }, { "bass_cutoff", 4000.0f }, { "bass_lowShape", 0.0f }, { "bass_lowGain", 0.0f },
            { "bass_lowFreq", 70.0f }, { "bass_midGain", 7.0f }, { "bass_midFreq", 800.0f } } },
        // Funk (0.66.0): Brand New Bag - late-60s funk drums with a melodic fingered bass; Meter Maid - New Orleans funk
        // (early 70s), lightly swung.
        { "Brand New Bag",              "brandnewbag",    "brandnewbag", "bass-precision-fingers", { { "varAmount", 0.3f }, { "masterVol", -1.0f } } },
        { "Meter Maid",                 "metermaid",      "metermaid", "bass-jazz-ampsim",   { { "swing", 0.56f }, { "varAmount", 0.3f } } },
        // 0.85.0: Cool Cat: a pushed breakbeat at 153 bpm, straight, a sliding B-flat-minor sub, a drumless breakdown.
        { "Cool Cat",                   "coolcat",        "coolcat", "bass-cool-cat-saw",     { { "varAmount", 0.3f }, { "masterVol", 2.5f } } },   // 0.86.0: +2.5 dB (peak 0.59)
        // Two presets that exist only in the owner's own builds (1.5.4: JUNG_LOCAL_PRESETS, see CMakeLists.txt): their
        // Grooves are not in this repository, and no download has them.
#if JUNG_LOCAL_PRESETS
        { "Produce",                    "produce2",   // 0.105.0: was "Produce II"
                "produce", "bass-fretless-fodera-bridge",     { { "varAmount", 0.3f } },
          { { "bass_level", -14.0f },   // 0.98.0: the user's level (the Produce kit's bass: -16)
            // 1.2.1 (the user: more presence): HiMID +4 dB at 1.1 kHz
            { "bass_hiMidGain", 4.0f }, { "bass_hiMidFreq", 1100.0f } } },
        { "Pushy",                      "pushy2",   // 0.105.0: was "Pushy II"
                  "pushy2", "bass-fretless-fodera-bridge",      { { "varAmount", 0.45f }, { "masterVol", 3.0f } },
          { { "bass_level", -16.5f } } },   // 0.100.0: -14.5; 0.103.0: -2 dB, bass +2.4 -> +0.4 LU over the drums (Fusion balance)
#endif
        // 0.105.0: Specta Funk - the owner's Specta bass (bass kit "Specta") over Tower's tight acoustic drums and a tambourine,
        // an original modern-funk Groove (16th-note bass syncopation, ghost notes, octave pops, open hats closed by the pedal)
        { "Specta Funk",               "spector",        "spector", "bass-spector",     { { "swing", 0.54f }, { "varAmount", 0.3f }, { "masterVol", -1.5f } } },
        // 1.6.0: Tin Apple - Big Apple with the Tin Apple drums (the owner's own recordings): the same Groove, bass and settings
        // MASTER +1.5 (Big Apple +2.5): each drum is within 0.2 dB of Big Apple's, but their attacks stack higher (whole-kit
        // peak 0.93 vs 0.78 with the same settings; up to 1.007 at full pressure with some variation seeds).
        { "Tin Apple",                  "bigapple",       "tinapple", "bass-upright-jazz", { { "swing", 0.56f }, { "varAmount", 0.3f }, { "masterVol", 1.5f } } },
    };
    if (catalog::publicOnly())
    {
        std::vector<Preset> shipped;
        for (const auto name : publicPresetNames())
            for (const auto& p : list)
                if (name == p.name)
                    shipped.push_back (p);
        list = shipped;
    }
    // 1.7.1: the presets of the add-on packs installed (AddOns.h), after Jung's own, in every build
    for (const auto& pack : addons::installed())
        for (const auto& d : pack.presets)
        {
            Preset p { d.name.c_str(), d.groove.c_str(), d.kit.c_str(), d.bassKit.empty() ? nullptr : d.bassKit.c_str(), {}, {} };
            for (const auto& [key, value] : d.globals)
                p.globals.push_back ({ key.c_str(), value });
            for (const auto& [key, value] : d.bassSettings)
                p.bassSettings.push_back ({ key.c_str(), value });
            for (const auto& [key, value] : d.voiceSettings)
                p.voiceSettings.push_back ({ key.c_str(), value });
            list.push_back (p);
        }
    return list;
    }();
    return list;
}

// The index of the preset with this name, or -1.
inline int presetIndex (std::string_view name)
{
    const auto& list = factoryPresets();
    for (size_t i = 0; i < list.size(); ++i)
        if (name == list[i].name)
            return (int) i;
    return -1;
}

// 1.1.4: the default SWITCHING table, C3..B3 (the owner's order). A name not found leaves its key empty.
inline const std::array<int, 12>& defaultPresetKeyOrder()
{
    static const std::array<int, 12> order = []
    {
        constexpr std::string_view names[12] = {
#if JUNG_LOCAL_PRESETS
            "Big Apple", "Amino Jungle (Acoustic Kit)", "Shuffle Jungle", "Meter Maid", "Produce", "Flats Push",
            "Cool Cat", "Neuro Rollers (Synth)", "Pushy", "Amino Jungle (Synth Kit)", "Wobble Dubstep (Synth)",
            "Riddim Dubstep (Synth)" };
#else   // 1.5.4: without those two
            "Big Apple", "Amino Jungle (Acoustic Kit)", "Shuffle Jungle", "Meter Maid", "Fretless Fusion", "Flats Push",
            "Cool Cat", "Neuro Rollers (Synth)", "Tower of Shower", "Amino Jungle (Synth Kit)", "Wobble Dubstep (Synth)",
            "Riddim Dubstep (Synth)" };
#endif
        // 1.7.0: the downloads' ten presets in menu order, A#3 and B3 empty
        constexpr std::string_view shippedNames[12] = {
            "Big Apple", "Two-Step (Classic Kit)", "Halftime (Classic Kit)", "Rollers (Classic Kit)", "Amino Jungle (Synth Kit)",
            "Techstep (Synth)", "Neuro Rollers (Synth)", "Two-Step (Synth Kit)", "Wobble Dubstep (Synth)", "Riddim Dubstep (Synth)",
            "", "" };
        std::array<int, 12> o {};
        for (size_t k = 0; k < o.size(); ++k)
            o[k] = presetIndex (catalog::publicOnly() ? shippedNames[k] : names[k]);
        return o;
    }();
    return order;
}

// 0.105.0: four presets were renamed (the user's request): Pushy -> Fretless Push, Pushy II -> Pushy, Produce ->
// Fretless Fusion, Produce II -> Produce. Songs name their preset and their key tables' presets by name, so a song saved
// before 0.105.0 (savedBy "0.104.0" or older, or none) means the OLD names: translated here, so "Pushy" in an old song is
// Fretless Push, not the new Pushy. Program numbers (Logic's preset menu) never changed.
inline bool savedBefore (std::string_view savedBy, int major, int minor, int patch)
{
    int v[3] = { 0, 0, 0 }, part = 0;
    bool any = false;
    for (char c : savedBy)
    {
        if (c >= '0' && c <= '9') { v[part] = v[part] * 10 + (c - '0'); any = true; }
        else if (c == '.' && part < 2) ++part;
        else break;
    }
    if (! any)
        return true;   // no version: older than versioned saves
    const int a[3] = { major, minor, patch };
    for (int i = 0; i < 3; ++i)
        if (v[i] != a[i])
            return v[i] < a[i];
    return false;
}

// 0.109.0: Fretless Push -> Flats Push (the user's request), so a song saved before 0.109.0 naming "Fretless Push" (or,
// before 0.105.0, "Pushy") means Flats Push.
inline int presetIndexSavedBy (std::string_view name, std::string_view savedBy)
{
    if (savedBefore (savedBy, 0, 105, 0))
    {
        static constexpr std::pair<std::string_view, std::string_view> renamed[] {
            { "Pushy", "Fretless Push" }, { "Pushy II", "Pushy" }, { "Produce", "Fretless Fusion" }, { "Produce II", "Produce" } };
        for (const auto& [before, now] : renamed)
            if (name == before)
            {
                name = now;
                break;
            }
    }
    if (savedBefore (savedBy, 0, 109, 0) && name == "Fretless Push")
        name = "Flats Push";
    if (name == "Spector Funk")   // 1.5.4: renamed
        name = "Specta Funk";
    // 1.7.2: renamed (the owner's decision); a song saved earlier names the old preset.
    if (name == "Amen Jungle (Acoustic Kit)") name = "Amino Jungle (Acoustic Kit)";
    if (name == "Amen Jungle (Synth Kit)")    name = "Amino Jungle (Synth Kit)";
    return presetIndex (name);
}

// 0.57.0: the preset menus (the window's preset menu and the SWITCHING key table) group the presets by genre, 2 to 6
// per group (the user's rule; a test checks it and that every preset is in exactly one). Display only: the program
// numbers (the factoryPresets() order) are unchanged. A new preset goes in a group here too.
struct PresetGroup
{
    const char* name;
    std::vector<const char*> presets;   // preset names, in menu order
};

inline const std::vector<PresetGroup>& presetGroups()
{
    static const std::vector<PresetGroup> list = [] {
    std::vector<PresetGroup> list {
        // 0.80.0: Funk first (the user's order)
        { "Funk",              { "Big Apple", "Tin Apple", "Tower of Shower", "Brand New Bag", "Meter Maid", "Specta Funk" } },   // 0.105.0: Specta Funk; 1.6.0: Tin Apple
#if JUNG_LOCAL_PRESETS
        { "Fusion",            { "Produce", "Pushy", "Flats Push", "Fretless Fusion" } },   // 0.109.0: Produce, Pushy first (the user's order)
#else
        { "Fusion",            { "Flats Push", "Fretless Fusion" } },
#endif
        { "Jungle",            { "Amino Jungle (Acoustic Kit)", "Classic Jungle", "Shuffle Jungle", "Amino Jungle (Synth Kit)" } },
        { "Drum & Bass",       { "Two-Step (Classic Kit)", "Halftime (Classic Kit)", "Rollers (Classic Kit)", "Jazzstep (Acoustic Kit)",
                                 "Cool Cat" } },   // 0.85.0
        { "Electronic D&B",    { "Techstep (Synth)", "Neuro Rollers (Synth)", "Two-Step (Synth Kit)" } },
        { "Dubstep",           { "Wobble Dubstep (Synth)", "Riddim Dubstep (Synth)" } },
    };
    if (catalog::publicOnly())   // 1.7.0: the downloads' presets only (Funk and Jungle have one each there); empty groups go
    {
        for (auto& g : list)
            g.presets.erase (std::remove_if (g.presets.begin(), g.presets.end(), [] (const char* n) { return presetIndex (n) < 0; }),
                             g.presets.end());
        list.erase (std::remove_if (list.begin(), list.end(), [] (const PresetGroup& g) { return g.presets.empty(); }), list.end());
    }
    for (const auto& pack : addons::installed())   // 1.7.1: one group per add-on pack, last
    {
        PresetGroup g { pack.group.c_str(), {} };
        for (const auto& d : pack.presets)
            g.presets.push_back (d.name.c_str());
        if (! g.presets.empty())
            list.push_back (g);
    }
    return list;
    }();
    return list;
}
} // namespace jung
