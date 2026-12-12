#pragma once
// Batch processing (M8): many files through the same steps - an effect chain (a recipe: podcast, audiobook,
// mastering... or your own), then optionally Normalize, then saved in a chosen format to a chosen folder. The
// originals are never touched; nothing is overwritten (" (2)" is added to a name that's taken). Markers go along.
#include "FileIO.h"
#include "Chain.h"

namespace wuv
{
struct BatchSettings
{
    std::optional<ChainPreset> chain;      // none: no effects
    int normalizeMode = -1;                // -1 none, 0 peak (dBFS), 1 loudness (LUFS), 2 RMS (dB)
    float normalizeTarget = -16.0f;
    SaveOptions save;                      // format (markers are taken from each file)
    std::filesystem::path folder;
    std::string suffix;                    // added to each name ("" = the same name, in the other folder)
};

struct BatchResult
{
    std::filesystem::path source, written;
    std::string error;                     // empty: done
    double seconds = 0;
    double lufsAfter = -INFINITY;
};
// One file (on the message thread: a chain may hold Audio Units)
BatchResult processFile (const std::filesystem::path&, const BatchSettings&, const UserPresets* user = nullptr);
} // namespace wuv
