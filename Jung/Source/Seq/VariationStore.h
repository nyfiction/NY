// Where generated variations live (see Variation.h), and the provider the pattern player asks
// for "the variation of this pattern in this bar".
//
// VariationStore: a fixed-size open-addressing hash table of 4096 bars, allocated once off the
// audio thread. Keys are (pattern, key, generation); "Clear" bumps a pattern's generation, which
// turns its old entries stale (their slots are reused). Only the audio thread writes; each entry
// has a sequence lock so the message thread can copy entries for saving while audio runs.
// When the table is full, new bars play unstored variations (generated again each time, still
// deterministic) - 4096 bars is about 95 minutes at 170 bpm.
//
// No JUCE dependency, no allocation after construction.

#pragma once

#include <numeric>
#include "Variation.h"

namespace jung
{
class VariationStore
{
public:
    static constexpr int capacity = 4096;

    explicit VariationStore (uint64_t instanceSeed) : seed (instanceSeed), entries (new Entry[capacity]) {}

    uint64_t getSeed() const { return seed; }

    // ---- Clearing: any thread requests, the audio thread applies at the start of a block.
    void requestClear (int pattern) { clearRequests[(size_t) pattern].fetch_add (1, std::memory_order_acq_rel); }
    void requestClearAll()
    {
        for (int p = 0; p < numPatterns; ++p)
            requestClear (p);
    }
    void applyClearRequests()   // audio thread
    {
        for (int p = 0; p < numPatterns; ++p)
        {
            const auto requested = clearRequests[(size_t) p].load (std::memory_order_acquire);
            if (requested != appliedClears[(size_t) p])
            {
                generations[(size_t) p].fetch_add (requested - appliedClears[(size_t) p], std::memory_order_acq_rel);
                appliedClears[(size_t) p] = requested;
            }
        }
    }
    uint32_t generation (int pattern) const { return generations[(size_t) pattern].load (std::memory_order_acquire); }

    // ---- Audio thread (or a store that is not published yet).
    const VarBar* find (int pattern, int64_t key) const
    {
        const uint32_t gen = generation (pattern);
        for (int i = 0, slot = slotFor (pattern, key); i < capacity; ++i, slot = (slot + 1) % capacity)
        {
            const auto& e = entries[(size_t) slot];
            if (! e.used)
                return nullptr;
            if (e.pattern == pattern && e.key == key && e.generation == gen)
                return &e.bar;
        }
        return nullptr;
    }

    // Stores `bar` (call only after find() failed). Returns the stored copy, or nullptr if full.
    const VarBar* insert (int pattern, int64_t key, const VarBar& bar)
    {
        const uint32_t gen = generation (pattern);
        for (int i = 0, slot = slotFor (pattern, key); i < capacity; ++i, slot = (slot + 1) % capacity)
        {
            auto& e = entries[(size_t) slot];
            const bool stale = e.used && e.generation != generation (e.pattern);
            if (e.used && ! stale)
                continue;
            e.version.fetch_add (1, std::memory_order_acq_rel);   // odd: being written
            e.pattern = (int8_t) pattern;
            e.key = key;
            e.generation = gen;
            e.bar.count = bar.count;
            for (int h = 0; h < bar.count; ++h)
                e.bar.hits[(size_t) h] = bar.hits[(size_t) h];
            e.used = true;
            e.version.fetch_add (1, std::memory_order_release);   // even: stable
            return &e.bar;
        }
        return nullptr;
    }

    // Restoring a saved song (before the store is published).
    void setGeneration (int pattern, uint32_t g) { generations[(size_t) pattern].store (g); }

    // ---- Any thread: copies of the current (non-stale) entries, e.g. for saving.
    template <typename Fn>   // fn (int pattern, int64_t key, const VarBar&)
    void forEachValid (Fn&& fn) const
    {
        VarBar copy;
        for (int i = 0; i < capacity; ++i)
        {
            const auto& e = entries[(size_t) i];
            for (int attempt = 0; attempt < 100; ++attempt)
            {
                const auto v1 = e.version.load (std::memory_order_acquire);
                if (v1 % 2 != 0)
                    continue;   // being written right now
                const bool used = e.used;
                const int pattern = e.pattern;
                const int64_t key = e.key;
                const uint32_t gen = e.generation;
                copy.count = std::clamp (e.bar.count, 0, VarBar::maxHits);
                for (int h = 0; h < copy.count; ++h)
                    copy.hits[(size_t) h] = e.bar.hits[(size_t) h];
                std::atomic_thread_fence (std::memory_order_acquire);
                if (e.version.load (std::memory_order_relaxed) != v1)
                    continue;   // changed while copying: read again
                if (used && pattern >= 0 && pattern < numPatterns && gen == generation (pattern))
                    fn (pattern, key, copy);
                break;
            }
        }
    }

    // How many current variations each pattern has (cheap: reads only entry headers).
    std::array<int, numPatterns> counts() const
    {
        std::array<int, numPatterns> n {};
        for (int i = 0; i < capacity; ++i)
        {
            const auto& e = entries[(size_t) i];
            const auto v1 = e.version.load (std::memory_order_acquire);
            const bool used = e.used;
            const int pattern = e.pattern;
            const uint32_t gen = e.generation;
            std::atomic_thread_fence (std::memory_order_acquire);
            if (v1 % 2 == 0 && e.version.load (std::memory_order_relaxed) == v1 && used
                && pattern >= 0 && pattern < numPatterns && gen == generation (pattern))
                ++n[(size_t) pattern];
        }
        return n;
    }

private:
    struct Entry
    {
        std::atomic<uint32_t> version { 0 };
        bool used = false;              // ever written: probing continues past it
        int8_t pattern = -1;
        uint32_t generation = 0;
        int64_t key = 0;
        VarBar bar;
    };

    static int slotFor (int pattern, int64_t key)
    {
        return (int) (variation::mix ((uint64_t) pattern + 1, (uint64_t) key) % (uint64_t) capacity);
    }

    const uint64_t seed;
    std::unique_ptr<Entry[]> entries;
    std::array<std::atomic<uint32_t>, numPatterns> generations {};
    std::array<std::atomic<uint32_t>, numPatterns> clearRequests {};
    std::array<uint32_t, numPatterns> appliedClears {};   // audio thread only
};

// Answers "which hits does pattern p play in song bar b?" for the pattern player (audio thread).
class Variations
{
public:
    enum class Mode { patternAndBar = 0, patternOnly = 1 };

    void setStore (VariationStore* s) { store = s; }
    void setGroove (const Groove* g) { groove = g; }
    void setAmount (float a) { amount = a; }
    void setFills (float f) { fills = f; }   // 1.10.0: the chance of a fill in every 4th bar (variation::fillBeats)
    void setMode (Mode m) { mode = m; }
    void setCycle (int bars) { cycle = std::max (1, bars); }

    // The cycle's length: a multiple of the pattern's.
    static int64_t cycleFor (int cycleBars, int patternBars)
    {
        const int64_t bars = std::max (1, patternBars);
        return ((std::max (1, cycleBars) + bars - 1) / bars) * bars;
    }

    // The storage key for a bar (also used by tests and the UI).
    static int64_t keyFor (Mode mode, int cycleBars, int patternBars, int64_t barIndex)
    {
        if (mode == Mode::patternAndBar)
            return barIndex;
        const int64_t cyc = cycleFor (cycleBars, patternBars);
        const int64_t k = ((barIndex % cyc) + cyc) % cyc;
        return -(cyc * 1000 + k + 1);   // negative: never equal to a Pattern + Bar key
    }

    // nullptr = play the pattern as written (Amount 0 and no fill, no store, or an empty pattern).
    // The returned bar is valid until the next call.
    // songBar: the bar's number in the song; barIndex: counted from the key press (1.10.0, PatternPlayer::play): it says
    // which bar of the pattern and of the phrase (fills) this is. hostBar: the host's bar length in quarter notes.
    const VarBar* forBar (const Pattern* p, int64_t songBar) { return forBar (p, songBar, songBar, p != nullptr ? p->barLength() : 4.0); }
    const VarBar* forBar (const Pattern* p, int64_t songBar, int64_t barIndex, double hostBar)
    {
        if ((amount <= 0.0f && fills <= 0.0f) || store == nullptr || groove == nullptr || p == nullptr || p->steps.empty())
            return nullptr;
        int set = -1, pattern = -1;
        if (! groove->locate (p, set, pattern))
            return nullptr;
        const int64_t bars = std::max (1, p->bars);
        if (mode == Mode::patternOnly)   // the cycle repeats, its fills too
        {
            const int64_t cyc = cycleFor (cycle, p->bars);
            barIndex = ((barIndex % cyc) + cyc) % cyc;
        }
        // 0.25.0: each meter's version of a pattern has its own variations (set -1 = the main
        // set keeps the old keys, so songs saved before keep theirs).
        // 1.10.0: a song bar counted another way (its key pressed in another bar) is another variation, or a fill stored
        // for a phrase's end would come back in its middle. Counted as the song's own bars = the plain key. So is a host
        // bar of another length than the pattern's (the fill sits elsewhere).
        const int64_t phrase = std::lcm ((int64_t) 8, bars);
        const int64_t shift = mode == Mode::patternAndBar ? (((songBar - barIndex) % phrase) + phrase) % phrase : 0;
        const int64_t fitted = std::abs (hostBar - p->barLength()) > 1.0e-6 ? std::clamp ((int64_t) std::llround (hostBar * 8.0), (int64_t) 1, (int64_t) 1023) : 0;
        int64_t key = keyFor (mode, cycle, p->bars, mode == Mode::patternAndBar ? songBar : barIndex)
                      + (int64_t) (set + 1) * ((int64_t) 1 << 40) + shift * ((int64_t) 1 << 44) + fitted * ((int64_t) 1 << 52);
        const uint64_t seed = variation::mix (variation::mix (store->getSeed(), (uint64_t) pattern + 1),
                                              variation::mix ((uint64_t) key, store->generation (pattern)));
        const int patternBar = (int) (((barIndex % bars) + bars) % bars);

        // The fill is drawn anew every time, from the bar's own number, so FILLS works at once, also on bars stored
        // before; the bar with its fill is stored beside the one without.
        const float draw = variation::Rng (variation::mix (seed, 0xF111ull)).uniform();
        const int fill = variation::fillBeats (*p, patternBar, barIndex, hostBar, fills, draw);
        if (amount <= 0.0f)
        {
            if (fill == 0)
                return nullptr;
            variation::generate (*p, pattern, patternBar, 0.0f, seed, scratch, fill, hostBar);
            return &scratch;   // as written but for its fill: nothing to store
        }
        if (fill > 0)
            key += (int64_t) 1 << 62;

        if (const auto* stored = store->find (pattern, key))
            return stored;
        variation::generate (*p, pattern, patternBar, amount, seed, scratch, fill, hostBar);
        if (const auto* stored = store->insert (pattern, key, scratch))
            return stored;
        return &scratch;   // table full: play it unstored
    }

private:
    VariationStore* store = nullptr;
    const Groove* groove = nullptr;
    float amount = 0.0f, fills = 0.0f;
    Mode mode = Mode::patternAndBar;
    int cycle = 8;
    VarBar scratch;
};
} // namespace jung
