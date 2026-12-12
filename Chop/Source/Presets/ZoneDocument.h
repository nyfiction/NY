// A zone file as a document (0.36.0, the owner: presets hold "not my original files, but rather the zoned files and
// json files created by Chop after processing my original files").
//
// A preset is its "<name> Multi.wav" + ".json" (and preset.json); there is no recording in it. To open one, the
// Multi.wav is the recording and each zone becomes a note straight from the JSON - no analysis (analysing a zone file
// finds its notes only nearly: 108 for 107 zones, 6 for 7): onset = the zone's start, attack 2 ms later (zones start
// 2 ms before their attack), end = the next zone, root = its root, in tune (the zones are retuned already), the kind
// and a chord's notes from the JSON, and the fields the label rules read set so that applyLabels gives the kind back
// (a vibrato's swing, a slide's target, a rise's / fall's direction, a harmonic's thin attack). The instruments then
// cut the takes from it as they are (SampleCore 1.7.0 `Note::processed`: no second high-pass, fades or levelling).
// Core only (the tests, the tool and the processor use it).

#pragma once

#include "../Core.h"

namespace sc
{
bool isZoneFile (const std::filesystem::path& wav);   // a WAV with its zone JSON beside it ("file" names it, "slices")
// The Multi.wav as `audio`, its zones as `analysis`'s notes; false + error if it can't be read.
bool loadZoneDocument (const std::filesystem::path& wav, Audio& audio, Analysis& analysis, std::string& error);
} // namespace sc
