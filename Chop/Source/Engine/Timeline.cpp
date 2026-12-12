#include "Timeline.h"
#include <algorithm>
#include <cmath>

namespace sc
{
const TakeTimeline::Place* TakeTimeline::of (const Note& n) const
{
    const auto it = std::lower_bound (places.begin(), places.end(), n.onset, [] (const Place& p, int o) { return p.onset < o; });
    return it != places.end() && it->onset == n.onset ? &*it : nullptr;
}

std::shared_ptr<const TakeTimeline> layOutTakes (const ZoneSet& takes, const Analysis& cutFrom, const Audio& recording,
                                                 int recordedFrames, int firstAdded)
{
    auto t = std::make_shared<TakeTimeline>();
    t->recordedFrames = recordedFrames >= 0 ? recordedFrames : recording.frames();
    for (size_t i = firstAdded >= 0 ? (size_t) firstAdded : cutFrom.notes.size(); i < cutFrom.notes.size(); ++i)
        t->generated.push_back (cutFrom.notes[i]);
    auto audio = std::make_shared<Audio>();
    audio->rate = recording.rate;
    audio->bits = recording.bits;
    audio->isFloat = recording.isFloat;
    const int frames = recording.frames();
    audio->channels.assign (takes.channels.size(), std::vector<float> ((size_t) frames, 0.0f));
    struct Item { TakeTimeline::Place place; int start; };
    std::vector<Item> items;
    for (int z = 0; z < takes.zones(); ++z)
    {
        const int k = takes.noteIndex[(size_t) z];
        if (k < 0 || k >= (int) cutFrom.notes.size())
            continue;
        const auto& n = cutFrom.notes[(size_t) k];
        TakeTimeline::Place p;
        p.onset = n.onset;
        p.from = std::max (0, n.attack - (int) std::lround (0.002 * recording.rate));   // SampleCore's pre-roll
        p.length = std::min (takes.zoneEnd (z) - takes.slices[(size_t) z], frames - p.from);
        if (p.length <= 0)
            continue;
        if (! n.processed && n.root >= 0 && n.tunedNote > 0.0)
            p.speed = std::exp2 ((n.root - n.tunedNote) / 12.0);
        items.push_back ({ p, takes.slices[(size_t) z] });
    }
    std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.place.onset < b.place.onset; });
    // in time order: a later take over a lengthened earlier one's last frames
    for (const auto& it : items)
    {
        t->places.push_back (it.place);
        for (size_t c = 0; c < takes.channels.size(); ++c)
            for (int i = 0; i < it.place.length; ++i)
                audio->channels[c][(size_t) (it.place.from + i)] = takes.channels[c][(size_t) (it.start + i)];
    }
    t->audio = std::move (audio);
    return t;
}
} // namespace sc
