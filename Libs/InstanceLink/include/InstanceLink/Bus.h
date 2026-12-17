#pragma once
// InstanceLink: a bus that the instances of one plug-in use to hear one another: a named block of memory shared by
// every instance in the process (2026-12-16, the owner: in-process; the first open of a name makes the block, the
// last handle to let go frees it, nothing global outlives the instances). A plug-in bundle keeps its own blocks, so
// Ox's instances meet Ox's and OxLite's meet OxLite's. Instances a host runs in another process are not seen; a bridge
// between processes (eacp's IPC channels) could carry the same data later, behind this interface.
//
// In a bus:
//   - slots, one per instance that has claimed one: who it is (a 64-bit id, its track's name, its
//     channels and sample rate), a heartbeat, and a ring of its audio indexed by the HOST'S TIMELINE (the sample
//     position since the project's start): instances whose blocks come at different times and sizes (a live track's
//     small buffer, the others' large one) still line up sample for sample;
//   - words: 64-bit atomics that the plug-in gives its own meaning (a session, who leads it, results), a few for the
//     whole bus and a few per slot.
//
// Real time: write() is the only call for the audio thread (no locks, no allocation, no system calls). Everything
// else is for other threads. Plain C++20: every platform.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace il
{
struct Layout
{
    uint32_t slots = 64;         // instances the bus can hold
    uint32_t channels = 2;       // channels kept per slot
    uint32_t frames = 32768;     // samples per channel in a slot's ring (0.68 s at 48 kHz): a reader keeps up
};

inline constexpr int busWords = 16;    // words for the whole bus
inline constexpr int slotWords = 8;    // words per slot
inline constexpr int nameBytes = 64;   // a track's name (UTF-8, cut to fit)

// What a slot says about its instance (a copy, for listing)
struct SlotInfo
{
    int slot = -1;
    uint64_t owner = 0;          // the instance's id (0: free)
    int64_t heartbeatMs = 0;     // when it last said it is alive (steadyMs())
    uint32_t channels = 0;
    double sampleRate = 0.0;
    std::string name;
};

class Bus
{
public:
    // The bus of this name in this process (made by the first to ask; every user of a name must ask for the same
    // layout: nullptr otherwise, or if the memory can't be had).
    static std::unique_ptr<Bus> open (std::string_view name, Layout layout = {});
    // Takes the name away (users already in keep their block until they let go; the next open makes a new one)
    static void remove (std::string_view name);
    ~Bus();
    Bus (const Bus&) = delete;
    Bus& operator= (const Bus&) = delete;

    const Layout& layout() const noexcept { return lay; }
    static int64_t steadyMs() noexcept;   // a steady clock (milliseconds)
    static uint64_t newId() noexcept;     // a random id for an instance

    // Slots (not the audio thread). claim(): a free slot, or one whose owner stopped beating for staleMs; -1 if full.
    int claim (uint64_t owner, int64_t staleMs = 5000);
    void release (int slot, uint64_t owner);
    void beat (int slot, uint64_t owner);   // "still here": every second or so
    void describe (int slot, uint64_t owner, std::string_view name, uint32_t channels, double sampleRate);
    SlotInfo info (int slot) const;
    std::vector<SlotInfo> live (int64_t staleMs = 5000) const;   // every slot whose owner beat within staleMs

    // Audio. write(): the audio thread's call: this block's samples at timeline position `at` (channels beyond the
    // layout's are left out; fewer: the rest kept silent). A position that doesn't follow on from the last block (a
    // jump, a loop, a stop) starts the ring's valid stretch again.
    void write (int slot, int64_t at, const float* const* channels, int numChannels, int numFrames) noexcept;
    // What a slot holds: timeline positions [validFrom, writtenTo) are kept, less what the ring has overwritten
    // (writtenTo - frames).
    int64_t writtenTo (int slot) const noexcept;
    int64_t validFrom (int slot) const noexcept;
    // Copies [from, from + numFrames) of each kept channel into out[c]; false (nothing to trust) if any of it isn't
    // written yet, was overwritten meanwhile, or comes from before a jump.
    bool read (int slot, int64_t from, int numFrames, float* const* out, int numChannels) const noexcept;

    // Words the plug-in gives meaning to. Bus words 0 .. busWords-1, a slot's 0 .. slotWords-1.
    std::atomic<uint64_t>& word (int index) noexcept;
    std::atomic<uint64_t>& word (int slot, int index) noexcept;

    struct Block;

private:
    struct Header;
    struct Slot;
    Bus() = default;
    std::shared_ptr<Block> block;
    Layout lay;
    void* base = nullptr;
    size_t bytes = 0;
    Header* header = nullptr;
    Slot* slotAt (int slot) const noexcept;
    float* ringAt (int slot, int channel) const noexcept;
};
} // namespace il
