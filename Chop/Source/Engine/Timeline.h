// 2.2.0 (the owner: "the sample display ... to reflect only the processed samples"; "Chop never to play an
// unprocessed sample"): the takes as the keys play them (renderTakes: tuned, high-passed, faded, levelled, the whole at
// -1 dBFS) laid out on the recording's timeline, each where its note is (from 2 ms before its attack, as it was cut; a
// retuned take is a little longer or shorter than its note), silence elsewhere. The window draws it and the note
// preview plays it, so nothing in Chop shows or sounds the unprocessed recording.

#pragma once

#include "../Core.h"
#include <memory>
#include <vector>

namespace sc
{
struct TakeTimeline
{
    struct Place
    {
        int onset = 0;        // its note's onset (how a note finds its take)
        int from = 0;         // where it starts on the timeline
        int length = 0;       // frames of the take
        double speed = 1.0;   // frames of the recording per frame of the take (its retuning)
        int end() const { return from + length; }
    };
    std::shared_ptr<const Audio> audio;   // the recording's length, rate and channels (2.16.0: + the generated ones' audio)
    std::vector<Place> places;            // by onset
    int recordedFrames = 0;               // 2.16.0: where the recording ends; past it, the generated takes
    std::vector<Note> generated;          // 2.16.0: the notes generation added (not in the window's list; a preset's own
                                          // generated notes are in it, as notes)
    const Place* of (const Note& n) const;
    // a frame of the recording -> where its sound is in the take as laid out
    static double toShown (const Place& p, double frame) { return p.from + (frame - p.from) / p.speed; }
};

std::shared_ptr<const TakeTimeline> layOutTakes (const ZoneSet& takes, const Analysis& cutFrom, const Audio& recording,
                                                 int recordedFrames = -1,    // (-1: the whole of `recording`)
                                                 int firstAdded = -1);       // cutFrom's notes from here were added by generation
} // namespace sc
