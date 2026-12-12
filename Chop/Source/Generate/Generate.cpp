#include "Generate.h"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace sc::generate
{
namespace
{
// the group a note plays with: its kind, a chord by its quality; empty = not one that is generated
std::string groupOf (const Note& n)
{
    const auto k = kindOf (n);
    if (k == "chord")
        return n.chord.valid() ? "chord " + std::to_string (n.chord.quality) : std::string();
    if (k == "long" || k == "short" || k == "vibrato")
        return k;
    return {};
}
} // namespace

bool plays (const Note& n) { return ! n.excluded && n.root >= 0 && n.generatedShift == 0 && ! groupOf (n).empty(); }

std::vector<Target> plan (const Analysis& a)
{
    std::vector<Target> out;
    for (const auto& n : a.notes)
        if (n.generatedShift != 0)
            return out;   // made already (a preset's zone file): none more
    std::map<std::string, std::vector<size_t>> groups;   // by group, the notes in it
    std::vector<std::string> order;
    for (size_t i = 0; i < a.notes.size(); ++i)
        if (plays (a.notes[i]))
        {
            const auto g = groupOf (a.notes[i]);
            if (groups.find (g) == groups.end())
                order.push_back (g);
            groups[g].push_back (i);
        }
    for (const auto& g : order)
    {
        const auto& members = groups[g];
        std::set<int> roots;
        for (size_t i : members)
            roots.insert (a.notes[i].root);
        std::vector<int> want;   // the keys to make takes at
        const std::vector<int> rs (roots.begin(), roots.end());
        for (size_t k = 0; k + 1 < rs.size(); ++k)
        {
            // between a and b: m takes evenly, spaced no more than 2 x reach + 1 apart, so every key is within reach
            const int a0 = rs[k], b0 = rs[k + 1];
            const int m = (int) std::ceil ((double) (b0 - a0) / (2 * reach + 1)) - 1;
            for (int t = 1; t <= m; ++t)
                want.push_back (a0 + (int) std::lround ((double) (b0 - a0) * t / (m + 1)));
        }
        want.push_back (rs.front() - reach);   // one below the lowest, one above the highest
        want.push_back (rs.back() + reach);
        std::sort (want.begin(), want.end());
        for (int key : want)
        {
            if (key < 0 || key > 127 || roots.count (key) != 0)
                continue;
            // from the nearest recorded take of the group (equal: the one above it, a shift down; then the first)
            size_t best = members.front();
            int bestDistance = 1000;
            for (size_t i : members)
            {
                const int d = key - a.notes[i].root, distance = std::abs (d) * 2 + (d > 0 ? 1 : 0);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = i;
                }
            }
            out.push_back ({ best, key - a.notes[best].root });
        }
    }
    return out;
}

Channels shift (const Channels& in, double rate, double semitones, double baseHz, bool keepFormants)
{
    const int channels = (int) in.size(), frames = in.empty() ? 0 : (int) in[0].size();
    Channels out ((size_t) channels, std::vector<float> ((size_t) frames, 0.0f));
    if (frames == 0)
        return out;
    signalsmith::stretch::SignalsmithStretch<float> stretch (20261211L);   // (a fixed seed: the same result every time)
    // the analysis window: Signalsmith's default (0.12 s), longer for a low note - at least 6 cycles of the lower of
    // the two pitches (a 31 Hz B0 read in 0.12 s came out at the wrong pitch), at most 0.3 s; a hop of a quarter of it
    const double lowHz = std::min (baseHz, baseHz * std::exp2 (semitones / 12.0));
    const double block = std::clamp (6.0 / std::max (lowHz, 1.0), 0.12, 0.3);
    stretch.configure (channels, (int) (rate * block), (int) (rate * block / 4.0));
    stretch.setTransposeSemitones ((float) semitones);
    if (keepFormants)
    {
        stretch.setFormantFactor (1.0f, true);            // the formants stay where they were: no chipmunk, no giant
        stretch.setFormantBase ((float) (baseHz / rate)); // where to look for them: the note's pitch (a share of the rate)
    }
    // primed with the sound's own start, so the output lines up with the input; then the rest, then what is left inside
    const int seekLength = std::min (frames, stretch.outputSeekLength (1.0f));
    std::vector<const float*> inputs ((size_t) channels);
    std::vector<float*> outputs ((size_t) channels);
    for (int c = 0; c < channels; ++c)
        inputs[(size_t) c] = in[(size_t) c].data();
    stretch.outputSeek (inputs, seekLength);
    const int rest = frames - seekLength;
    for (int c = 0; c < channels; ++c)
    {
        inputs[(size_t) c] = in[(size_t) c].data() + seekLength;
        outputs[(size_t) c] = out[(size_t) c].data();
    }
    stretch.process (inputs, rest, outputs, rest);
    for (int c = 0; c < channels; ++c)
        outputs[(size_t) c] = out[(size_t) c].data() + rest;
    stretch.flush (outputs, frames - rest);
    return out;
}

std::shared_ptr<const Piece> Cache::find (const Audio* a, int onset, int s, bool formants)
{
    std::lock_guard<std::mutex> l (lock);
    if (a != audio)
        return nullptr;
    const auto it = pieces.find ({ onset, s, formants });
    return it != pieces.end() ? it->second : nullptr;
}

void Cache::put (const Audio* a, int onset, int s, std::shared_ptr<const Piece> c, bool formants)
{
    std::lock_guard<std::mutex> l (lock);
    if (a != audio)
    {
        pieces.clear();   // another recording: the old pieces go
        audio = a;
    }
    pieces[{ onset, s, formants }] = std::move (c);
}

Result extend (std::shared_ptr<const Audio> audio, const Analysis& a, Cache& cache, const std::function<bool()>& cancelled,
               bool keepFormants)
{
    Result r;
    r.audio = audio;
    r.analysis = a;
    r.recordedFrames = audio != nullptr ? audio->frames() : 0;
    if (audio == nullptr || audio->frames() == 0)
        return r;
    const auto targets = plan (a);
    if (targets.empty())
        return r;
    const double rate = audio->rate;
    const int gap = (int) (0.25 * rate), pre = (int) (0.01 * rate);
    auto grown = std::make_shared<Audio> (*audio);
    for (auto& ch : grown->channels)
        ch.resize (ch.size() + (size_t) gap, 0.0f);
    for (const auto& t : targets)
    {
        if (cancelled && cancelled())
            return r;   // (the caller drops it)
        const auto& n = a.notes[t.source];
        const int from = std::max (0, n.onset - pre), to = std::min (audio->frames(), n.end);
        if (to - from < 2)
            continue;
        auto piece = cache.find (audio.get(), n.onset, t.shift, keepFormants);
        if (piece == nullptr)
        {
            Channels part;
            for (const auto& ch : audio->channels)
                part.emplace_back (ch.begin() + from, ch.begin() + to);
            const double hz = 440.0 * std::exp2 ((n.root - 69.0) / 12.0);
            auto made = std::make_shared<Piece>();
            made->audio = shift (part, rate, t.shift, hz, keepFormants);
            // where its pitch landed: both read the same way (the first note found near where each should be)
            auto read = [rate] (const Channels& c, double near)
            {
                Audio p;
                p.rate = rate;
                p.channels = c;
                for (const auto& m : analyse (p).notes)
                    if (m.tunedNote > 0.0 && std::abs (m.tunedNote - near) < 0.6)
                        return m.tunedNote;
                return 0.0;
            };
            const double expected = n.tunedNote > 0.0 ? n.tunedNote : n.root;
            const double was = read (part, expected), now = read (made->audio, expected + t.shift);
            if (was > 0.0 && now > 0.0 && std::abs (now - was - t.shift) < 0.25)
                made->error = now - was - t.shift;
            piece = made;
            cache.put (audio.get(), n.onset, t.shift, piece, keepFormants);
        }
        // the note, moved: where its audio now is, every pitch shifted
        const int at = grown->frames();
        const int move = at - from;
        Note g = n;
        g.onset += move;
        g.attack += move;
        g.end += move;
        if (g.endClick >= 0)
            g.endClick += move;
        for (auto& p : g.track)
        {
            p.time += move / rate;
            p.note += t.shift;
        }
        const double by = t.shift + piece->error;   // (the pitch as it landed)
        for (auto& p : g.track)
            p.note += piece->error;
        auto up = [by] (double& v) { if (v > 0.0) v += by; };
        up (g.trackNote);
        up (g.tunedNote);
        up (g.measuredNote);
        g.cents += (float) (piece->error * 100.0);
        g.chord.cents += (float) (piece->error * 100.0);
        g.root += t.shift;
        if (g.guessRoot >= 0) g.guessRoot += t.shift;
        if (g.slideTo >= 0) g.slideTo += t.shift;
        if (g.measuredSlideTo >= 0) g.measuredSlideTo += t.shift;
        for (auto& c : g.chordNotes) c += t.shift;
        if (g.chord.valid())
        {
            g.chord.root = ((g.chord.root + t.shift) % 12 + 12) % 12;
            g.chord.rootNote += t.shift;
            g.chord.bass += t.shift;
            g.chord.top += t.shift;
            g.chord.position += t.shift;
            for (auto& c : g.chord.notes) c += t.shift;
        }
        g.generatedShift = t.shift;
        g.excluded = false;
        g.reason.clear();
        for (size_t c = 0; c < grown->channels.size(); ++c)
        {
            const auto& src = piece->audio[std::min (c, piece->audio.size() - 1)];
            grown->channels[c].insert (grown->channels[c].end(), src.begin(), src.end());
            grown->channels[c].resize (grown->channels[c].size() + (size_t) gap, 0.0f);
        }
        r.analysis.notes.push_back (std::move (g));
        ++r.generatedCount;
    }
    r.analysis.frames = grown->frames();
    r.audio = std::move (grown);
    return r;
}
} // namespace sc::generate
