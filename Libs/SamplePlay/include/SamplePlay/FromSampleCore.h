// SampleCore -> SamplePlay: a ZoneSet (Sample Cutter's takes) prepared for an instrument, and a recording for the
// RegionPlayer. Nothing is copied: the prepared set keeps the ZoneSet alive. Not on the audio thread (prepare scans
// the audio for loop points).

#pragma once

#include <SampleCore/SampleCore.h>
#include "BassSample.h"
#include "RegionPlayer.h"
#include "Zones.h"
#include "Loops.h"

namespace sampleplay
{
inline std::shared_ptr<const PreparedZones> prepareZones (std::shared_ptr<const samplecore::ZoneSet> zs, const LoopOptions& loops = {},
                                                          const std::function<void (float)>& progress = {})
{
    struct Holder
    {
        std::shared_ptr<const samplecore::ZoneSet> zones;
        std::vector<const float*> channels;
        std::vector<int> intervals;
    };
    auto h = std::make_shared<Holder>();
    h->zones = std::move (zs);
    const auto& z = *h->zones;
    for (const auto& c : z.channels)
        h->channels.push_back (c.data());
    for (const auto& cn : z.chordNotes)
        h->intervals.push_back (cn.size() == 2 ? cn[1] - cn[0] : 0);
    ZoneSetView v;
    v.channels = h->channels.data();
    v.numChannels = (int) h->channels.size();
    v.numFrames = z.frames();
    v.rate = z.rate;
    v.count = z.zones();
    v.starts = z.slices.data();
    v.roots = z.roots.data();
    v.tags = z.tags.data();
    v.chordIntervals = h->intervals.data();
    v.noteIndex = z.noteIndex.data();
    return prepare (v, h, loops, progress);
}

// A zone file's zone set (SampleCore renderZones: tags = the held choice's 1 / 0, kinds, chord notes) as the bass
// instrument's sample, the way Jung's library loads a zone file (articulations = zonekind::heldTags of the kinds and
// the held choice). The returned object keeps the ZoneSet alive; BassSample points into it.
struct PreparedBass
{
    BassSample sample;
    std::shared_ptr<const samplecore::ZoneSet> zones;
};
// 1.12.0: withLoops = each zone's loop points too (BassSample::loops, for BassPlaySettings::loop; scans the audio).
// 1.17.0: `knownLoops` (one per zone, in the zone set's order) are used as they are instead of searching again (Chop
// already found them for the same takes in the general instrument's order)
inline std::shared_ptr<const PreparedBass> bassSampleOf (std::shared_ptr<const samplecore::ZoneSet> zs, samplecore::HeldChoice held,
                                                         bool withLoops = false, const std::vector<LoopPoints>* knownLoops = nullptr)
{
    auto p = std::make_shared<PreparedBass>();
    p->zones = std::move (zs);
    const auto& z = *p->zones;
    auto& s = p->sample;
    s.numChannels = std::min (2, (int) z.channels.size());
    for (int c = 0; c < s.numChannels; ++c)
        s.channels[c] = z.channels[(size_t) c].data();
    s.numFrames = z.frames();
    s.sampleRate = z.rate;
    s.markers = z.slices;
    s.roots = z.roots;
    s.kinds = z.kinds;
    for (const auto& cn : z.chordNotes)
        s.chordNotes.push_back (cn.size() == 2 ? std::array<int, 2> { cn[0], cn[1] } : std::array<int, 2> { -1, -1 });
    s.articulations = zonekind::heldTags (s.roots, s.kinds, held == samplecore::HeldChoice::longPlainOnly ? zonekind::heldPlain
                                                                                                         : zonekind::heldVibrato);
    if (withLoops && knownLoops != nullptr && (int) knownLoops->size() == z.zones())
        s.loops = *knownLoops;
    else if (withLoops)
        s.loops = prepareZones (p->zones)->loops;
    return p;
}

inline std::shared_ptr<const Recording> recordingOf (std::shared_ptr<const samplecore::Audio> audio)
{
    auto r = std::make_shared<Recording>();
    if (audio == nullptr)
        return r;
    for (const auto& c : audio->channels)
        r->channels.push_back (c.data());
    r->numFrames = audio->frames();
    r->rate = audio->rate;
    r->owner = std::move (audio);
    return r;
}
} // namespace sampleplay
