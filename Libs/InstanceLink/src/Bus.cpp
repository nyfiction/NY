#include "InstanceLink/Bus.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>
#include <thread>

#include <map>
#include <mutex>
#include <new>

namespace il
{
namespace
{
constexpr uint64_t magicValue = 0x4e59494c696e6b31ull;   // "NYILink1"
constexpr size_t align (size_t n) { return (n + 63) & ~size_t (63); }
bool isPowerOfTwo (uint32_t n) { return n != 0 && (n & (n - 1)) == 0; }
}

struct Bus::Header
{
    std::atomic<uint64_t> magic { 0 };
    uint32_t slots = 0, channels = 0, frames = 0, reserved = 0;
    std::atomic<uint64_t> words[busWords] {};
};

struct alignas (64) Bus::Slot
{
    std::atomic<uint64_t> owner { 0 };
    std::atomic<int64_t> heartbeat { 0 };
    std::atomic<int64_t> writtenTo { 0 }, validFrom { 0 };
    std::atomic<uint32_t> generation { 0 };   // + 1 at each jump (a reader checks it did not change while it copied)
    std::atomic<uint32_t> nameSeq { 0 };      // odd while the description is being written
    uint32_t channels = 0;
    double sampleRate = 0.0;
    char name[nameBytes] {};
    std::atomic<uint64_t> words[slotWords] {};
};

static_assert (std::atomic<uint64_t>::is_always_lock_free && std::atomic<int64_t>::is_always_lock_free,
               "the audio thread's atomics must be lock-free");

int64_t Bus::steadyMs() noexcept
{
    using namespace std::chrono;
    return duration_cast<milliseconds> (steady_clock::now().time_since_epoch()).count();
}

uint64_t Bus::newId() noexcept
{
    std::random_device rd;
    uint64_t id = ((uint64_t) rd() << 32) ^ rd() ^ (uint64_t) std::chrono::high_resolution_clock::now().time_since_epoch().count();
    return id == 0 ? 1 : id;
}

Bus::Slot* Bus::slotAt (int slot) const noexcept
{
    auto* first = reinterpret_cast<char*> (base) + align (sizeof (Header));
    return reinterpret_cast<Slot*> (first + (size_t) slot * align (sizeof (Slot)));
}

float* Bus::ringAt (int slot, int channel) const noexcept
{
    auto* rings = reinterpret_cast<char*> (base) + align (sizeof (Header)) + (size_t) lay.slots * align (sizeof (Slot));
    return reinterpret_cast<float*> (rings) + ((size_t) slot * lay.channels + (size_t) channel) * lay.frames;
}

// The blocks of this process, by name: the first Bus::open of a name makes it, the last Bus to let go frees it.
// (A plug-in bundle keeps its own: Ox's instances meet Ox's, OxLite's meet OxLite's.)
struct Bus::Block
{
    std::unique_ptr<std::byte[]> storage;
    void* base = nullptr;
    size_t bytes = 0;
    Layout layout;
};

namespace
{
std::mutex& registryLock() { static std::mutex m; return m; }
std::map<std::string, std::weak_ptr<Bus::Block>>& registry() { static std::map<std::string, std::weak_ptr<Bus::Block>> r; return r; }
}

std::unique_ptr<Bus> Bus::open (std::string_view name, Layout layout)
{
    if (layout.slots == 0 || layout.channels == 0 || ! isPowerOfTwo (layout.frames)) return nullptr;
    std::lock_guard<std::mutex> lock (registryLock());
    auto& entry = registry()[std::string (name)];
    std::shared_ptr<Block> block = entry.lock();
    if (block != nullptr)
    {
        const auto& l = block->layout;
        if (l.slots != layout.slots || l.channels != layout.channels || l.frames != layout.frames) return nullptr;
    }
    else
    {
        const size_t bytes = align (sizeof (Header)) + (size_t) layout.slots * align (sizeof (Slot))
                           + (size_t) layout.slots * layout.channels * layout.frames * sizeof (float);
        block = std::make_shared<Block>();
        block->storage.reset (new (std::nothrow) std::byte[bytes + 64]());   // (zeroed)
        if (block->storage == nullptr) return nullptr;
        const auto at = reinterpret_cast<uintptr_t> (block->storage.get());
        block->base = reinterpret_cast<void*> ((at + 63) & ~uintptr_t (63));
        block->bytes = bytes;
        block->layout = layout;
        auto* h = new (block->base) Header();
        h->slots = layout.slots; h->channels = layout.channels; h->frames = layout.frames;
        for (uint32_t s = 0; s < layout.slots; ++s)
            new (reinterpret_cast<char*> (block->base) + align (sizeof (Header)) + (size_t) s * align (sizeof (Slot))) Slot();
        h->magic.store (magicValue, std::memory_order_release);
        entry = block;
    }
    std::unique_ptr<Bus> bus (new Bus());
    bus->lay = layout;
    bus->block = block;
    bus->base = block->base;
    bus->bytes = block->bytes;
    bus->header = reinterpret_cast<Header*> (block->base);
    return bus;
}

Bus::~Bus() = default;

void Bus::remove (std::string_view name)
{
    std::lock_guard<std::mutex> lock (registryLock());
    registry().erase (std::string (name));
}

int Bus::claim (uint64_t owner, int64_t staleMs)
{
    if (owner == 0) return -1;
    const int64_t now = steadyMs();
    for (int pass = 0; pass < 2; ++pass)   // free slots first, then stale ones
        for (int s = 0; s < (int) lay.slots; ++s)
        {
            auto* sl = slotAt (s);
            uint64_t seen = sl->owner.load (std::memory_order_acquire);
            if (pass == 0 && seen != 0) continue;
            if (pass == 1 && (seen == 0 || now - sl->heartbeat.load (std::memory_order_relaxed) < staleMs)) continue;
            if (! sl->owner.compare_exchange_strong (seen, owner, std::memory_order_acq_rel)) continue;
            sl->heartbeat.store (now, std::memory_order_relaxed);
            sl->writtenTo.store (0, std::memory_order_relaxed);
            sl->validFrom.store (0, std::memory_order_relaxed);
            sl->generation.fetch_add (1, std::memory_order_relaxed);
            for (auto& w : sl->words) w.store (0, std::memory_order_relaxed);
            describe (s, owner, "", 0, 0.0);
            return s;
        }
    return -1;
}

void Bus::release (int slot, uint64_t owner)
{
    if (slot < 0 || slot >= (int) lay.slots) return;
    auto* sl = slotAt (slot);
    uint64_t expected = owner;
    sl->owner.compare_exchange_strong (expected, 0, std::memory_order_acq_rel);
}

void Bus::beat (int slot, uint64_t owner)
{
    if (slot < 0 || slot >= (int) lay.slots) return;
    auto* sl = slotAt (slot);
    if (sl->owner.load (std::memory_order_acquire) == owner) sl->heartbeat.store (steadyMs(), std::memory_order_relaxed);
}

void Bus::describe (int slot, uint64_t owner, std::string_view name, uint32_t channels, double sampleRate)
{
    if (slot < 0 || slot >= (int) lay.slots) return;
    auto* sl = slotAt (slot);
    if (sl->owner.load (std::memory_order_acquire) != owner) return;
    sl->nameSeq.fetch_add (1, std::memory_order_acq_rel);   // odd: being written
    std::memset (sl->name, 0, sizeof (sl->name));
    size_t n = std::min (name.size(), sizeof (sl->name) - 1);
    while (n > 0 && (name[n] & 0xC0) == 0x80) --n;   // (cut between UTF-8 characters, not inside one)
    std::memcpy (sl->name, name.data(), n);
    sl->channels = channels;
    sl->sampleRate = sampleRate;
    sl->nameSeq.fetch_add (1, std::memory_order_acq_rel);   // even: done
}

SlotInfo Bus::info (int slot) const
{
    SlotInfo out;
    if (slot < 0 || slot >= (int) lay.slots) return out;
    auto* sl = slotAt (slot);
    for (int tries = 0; tries < 50; ++tries)
    {
        const uint32_t before = sl->nameSeq.load (std::memory_order_acquire);
        if (before & 1) { std::this_thread::yield(); continue; }
        out.slot = slot;
        out.owner = sl->owner.load (std::memory_order_acquire);
        out.heartbeatMs = sl->heartbeat.load (std::memory_order_relaxed);
        out.channels = sl->channels;
        out.sampleRate = sl->sampleRate;
        out.name.assign (sl->name, strnlen (sl->name, sizeof (sl->name)));
        std::atomic_thread_fence (std::memory_order_acquire);
        if (sl->nameSeq.load (std::memory_order_relaxed) == before) return out;
    }
    return out;
}

std::vector<SlotInfo> Bus::live (int64_t staleMs) const
{
    std::vector<SlotInfo> out;
    const int64_t now = steadyMs();
    for (int s = 0; s < (int) lay.slots; ++s)
    {
        auto* sl = slotAt (s);
        if (sl->owner.load (std::memory_order_acquire) == 0) continue;
        if (now - sl->heartbeat.load (std::memory_order_relaxed) >= staleMs) continue;
        out.push_back (info (s));
    }
    return out;
}

void Bus::write (int slot, int64_t at, const float* const* channels, int numChannels, int numFrames) noexcept
{
    if (slot < 0 || slot >= (int) lay.slots || numFrames <= 0) return;
    auto* sl = slotAt (slot);
    if (sl->writtenTo.load (std::memory_order_relaxed) != at)   // a jump: the kept stretch starts here
    {
        sl->generation.fetch_add (1, std::memory_order_release);
        sl->validFrom.store (at, std::memory_order_release);
    }
    const uint64_t mask = lay.frames - 1;
    for (int c = 0; c < (int) lay.channels; ++c)
    {
        float* ring = ringAt (slot, c);
        const float* src = c < numChannels ? channels[c] : nullptr;
        for (int i = 0; i < numFrames; ++i)
            ring[(uint64_t) (at + i) & mask] = src != nullptr ? src[i] : 0.0f;
    }
    sl->writtenTo.store (at + numFrames, std::memory_order_release);
}

int64_t Bus::writtenTo (int slot) const noexcept
{
    return slot >= 0 && slot < (int) lay.slots ? slotAt (slot)->writtenTo.load (std::memory_order_acquire) : 0;
}

int64_t Bus::validFrom (int slot) const noexcept
{
    return slot >= 0 && slot < (int) lay.slots ? slotAt (slot)->validFrom.load (std::memory_order_acquire) : 0;
}

bool Bus::read (int slot, int64_t from, int numFrames, float* const* out, int numChannels) const noexcept
{
    if (slot < 0 || slot >= (int) lay.slots || numFrames <= 0 || numFrames > (int) lay.frames / 2) return false;
    auto* sl = slotAt (slot);
    const int64_t margin = lay.frames / 4;   // (room for the block the writer may be writing meanwhile)
    auto inside = [&] (int64_t written, int64_t valid)
    { return from >= valid && from + numFrames <= written && from >= written - (int64_t) lay.frames + margin; };
    const uint32_t gen = sl->generation.load (std::memory_order_acquire);
    if (! inside (sl->writtenTo.load (std::memory_order_acquire), sl->validFrom.load (std::memory_order_acquire))) return false;
    const uint64_t mask = lay.frames - 1;
    for (int c = 0; c < numChannels; ++c)
    {
        if (out[c] == nullptr) continue;
        if (c >= (int) lay.channels) { std::fill (out[c], out[c] + numFrames, 0.0f); continue; }
        const float* ring = ringAt (slot, c);
        for (int i = 0; i < numFrames; ++i) out[c][i] = ring[(uint64_t) (from + i) & mask];
    }
    std::atomic_thread_fence (std::memory_order_acquire);
    return sl->generation.load (std::memory_order_acquire) == gen
        && inside (sl->writtenTo.load (std::memory_order_acquire), sl->validFrom.load (std::memory_order_acquire));
}

std::atomic<uint64_t>& Bus::word (int index) noexcept
{
    return header->words[std::clamp (index, 0, busWords - 1)];
}

std::atomic<uint64_t>& Bus::word (int slot, int index) noexcept
{
    return slotAt (std::clamp (slot, 0, (int) lay.slots - 1))->words[std::clamp (index, 0, slotWords - 1)];
}
} // namespace il
