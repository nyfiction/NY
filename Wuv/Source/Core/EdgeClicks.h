#pragma once
// Start / stop clicks (1.0.17, the owner: "in many recordings you can hear clicks at the very beginning and very end of
// the file - the user clicking a button or a keyboard to start / stop the recording; cut them before even displaying
// the file").
//
// At each end of the file, within its first / last 2 s: the room's level (the quietest tenth of its 10 ms slices) - a
// noisy room or music (over -55 dB) is left alone - and where the voice begins (30 ms within 25 dB of the voice's
// level and 20 over the room). A click: a 10 ms peak 18 dB over the room that jumps 10 dB from the slice before,
// within 0.5 s of the edge (where a key or a mouse button is). After the last one, the sound must come back to the
// room - 100 ms whose average is within 4 dB of it, since a key rattles and a hand leaves it - before the voice. The cut:
// from the edge to 20 ms after that, never closer than 150 ms to the voice; nothing if there's no click or its noise
// runs into the voice. The new ends get 5 ms fades.
#include "AudioDocument.h"
#include <cstdint>
#include <string>

namespace wuv
{
struct EdgeTrim
{
    std::int64_t start = 0, end = 0;   // samples to cut at each end
    bool any() const { return start > 0 || end > 0; }
    std::string text (double rate) const;   // for Notes
};

EdgeTrim findEdgeClicks (const Buffer&, double rate);
// The audio without them (5 ms fades at the new ends)
Buffer withoutEdges (const Buffer&, const EdgeTrim&, double rate);
// Finds and cuts them in a document - one undo step, markers moved with the audio. Returns what it cut.
EdgeTrim trimEdgeClicks (AudioDocument&);
} // namespace wuv
