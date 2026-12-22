// Bass kits (0.93.0, the owner's design): the bass voice's setup (a sample or the synth, and every bass setting but the
// playing choices KEYS and PB) as a kit of its own, so a bass can be used with any drum kit. Every drum kit points to
// its bass kit: choosing a drum kit (or a preset) applies the kit's bass kit; the BASS KIT menu changes only the bass,
// and "Kit's own bass" goes back to the drum kit's.
//
// Factory bass kits are the basses of the factory drum kits (factoryKitBass in Kits.h, unchanged), one per distinct bass:
// kits that share a bass point to the same bass kit. Ids are a contract with songs and user kits: only append.
// User bass kits: KitStore.h ("user-bass-..."); an imported recording becomes one.

#pragma once

#include "Kits.h"
#include <initializer_list>
#include <string>
#include <string_view>

namespace jung
{
struct FactoryBassKit
{
    const char* id;          // stable, "bass-..."
    const char* name;        // shown in the BASS KIT menu
    const char* fromKit;     // the drum kit whose factoryKitBass it is (or a bass-only id there)
    std::vector<const char*> kits;   // every factory drum kit that points to it
};

inline const std::vector<FactoryBassKit>& factoryBassKits()
{
    static const std::vector<FactoryBassKit> list = [] {
    std::vector<FactoryBassKit> list {
        { "bass-fretless-flats-extra", "Fretless Flats Extra (slides, chords)", "pushy", { "pushy" } },
        { "bass-fretless-flats-steady", "Fretless Flats (steady)", "acoustic", { "acoustic", "acoustic-jazzstep" } },
        { "bass-fretless-fodera-bridge", "Fretless (bridge)", "produce", { "produce", "pushy2" } },   // 0.95.0; 0.100.0: Pushy II
        { "bass-upright-jazz", "Upright Jazz", "bigapple", { "bigapple", "tinapple" } },
        // 1.2.0: "bass-electric-funk" (Electric Funk (flatwounds), 0.93.0) removed: no preset played it; the tower kit points
        // to the P-Bass (Tower of Shower's since 0.113.0).
        { "bass-precision-fingers", "Precious Fingers", "brandnewbag", { "brandnewbag", "tower" } },
        { "bass-jazz-ampsim", "Jazzbang (amp sim)", "metermaid", { "metermaid" } },
        { "bass-sine-sub", "Sine Sub (jungle)", "jungle94-acoustic", { "jungle94-acoustic", "jungle94", "jungle94-acoustic-shuffle" } },
        { "bass-reese", "Reese", "classic", { "classic", "classic-halftime" } },
        { "bass-cool-cat-saw", "Saw Sub (Cool Cat)", "coolcat", { "coolcat" } },
        { "bass-acid-square", "Acid Square", "synth", { "synth" } },
        { "bass-techstep-reese", "Techstep Reese", "techstep", { "techstep" } },
        { "bass-neuro-growl", "Neuro Growl", "neuro", { "neuro" } },
        { "bass-wobble", "Wobble", "wobble", { "wobble" } },
        { "bass-riddim", "Riddim", "riddim", { "riddim" } },
        { "bass-spector", "Specta", "spector", { "spector" } },   // 0.105.0: the owner's Specta (Jung's import)
        // 0.109.0: brighter jungle basses (1.7.0: named by their sound)
        { "bass-og-ragga", "Ragga Saw", "ragga-saw", {} },
        { "bass-og-reese", "Open Reese", "open-reese", {} },
        { "bass-og-dark-square", "Dark Square", "dark-square", {} },
    };
    return list;
    }();
    return list;
}

// 1.2.0: the bass kits removed then (their samples are no longer built), mapped to the nearest one still there, for songs
// and user kits that name them.
inline std::string currentBassKitId (std::string_view id)
{
    if (id == "bass-electric-funk")   return "bass-precision-fingers";
    if (id == "bass-fretless-fodera") return "bass-fretless-fodera-bridge";
    return std::string (id);
}

inline const FactoryBassKit* findFactoryBassKit (std::string_view requested)
{
    const auto id = currentBassKitId (requested);
    for (const auto& b : factoryBassKits())
        if (id == b.id)
            return &b;
    return nullptr;
}

// The bass kit a factory drum kit points to ("" for an unknown kit).
inline const char* factoryBassKitForKit (std::string_view kitId)
{
    for (const auto& b : factoryBassKits())
        for (const char* k : b.kits)
            if (kitId == k)
                return b.id;
    if (const auto* addOn = addons::findKit (std::string (kitId)))   // 1.7.1: an add-on pack's kit
        if (const auto* b = findFactoryBassKit (addOn->bassKit))
            return b->id;
    return "";
}

inline VoicePreset factoryBassKitPreset (const FactoryBassKit& b) { return factoryKitBass (b.fromKit); }
} // namespace jung
