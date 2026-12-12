#pragma once
// Markers and regions (M5). A marker is a named point; a region is a named stretch (a marker with a length). They
// belong to the document, follow its edits (audio inserted or removed before them moves them), are part of undo,
// and are saved in WAV files the standard way (cue points, labels, region lengths: Sound Forge and most editors
// read them) and as markers in AIFF.
#include <string>
#include <vector>
#include "EditOps.h"

namespace wuv
{
struct Marker
{
    int id = 0;                // stable while the file is open (which marker is being dragged, renamed...)
    std::int64_t position = 0;
    std::int64_t length = 0;          // > 0: a region
    std::string name;
    bool isRegion() const { return length > 0; }
    std::int64_t end() const { return position + length; }
    bool operator== (const Marker&) const = default;
};
using Markers = std::vector<Marker>;

void sortMarkers (Markers&);                 // by position (then length): the order they are numbered in
int nextMarkerId (const Markers&);
// After [start, start + removed) was replaced by `inserted` samples. Markers after it move by the difference;
// ones inside it stay put if the length didn't change, else go to the nearest point that still exists (scaled
// instead, if scaleInside: time stretch / speed change). Regions keep their ends in step the same way.
Markers markersAfterEdit (const Markers&, std::int64_t start, std::int64_t removed, std::int64_t inserted, bool scaleInside = false);
// After cropping to [start, start + length): moved to the new start; markers outside are dropped, regions cut down
Markers markersAfterCrop (const Markers&, std::int64_t start, std::int64_t length);
// After the whole file changed length by `ratio` (resampling)
Markers markersScaled (const Markers&, double ratio);
// A default name: "Marker 3" / "Region 2"
std::string defaultMarkerName (const Markers&, bool region);

// (WAV / AIFF marker chunks are read and written by AudioFiles.cpp)
} // namespace wuv
