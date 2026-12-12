// Holds one heap object that the audio thread reads through an atomic pointer, and that other
// threads may replace. A replaced object is retired and freed (never on the audio thread) once
// the audio thread has completed two blocks since the swap, so it can no longer be in use.
// Same scheme as GrooveHolder and SampleManager.

#pragma once

#include <mutex>
#include <string>
#include <vector>
#include <atomic>
#include <memory>
#include <vector>

namespace jung
{
template <typename T>
class RetiringHolder
{
public:
    // Any thread except audio.
    void set (std::unique_ptr<T> object)
    {
        {
            const std::lock_guard sl (lock);
            current.store (object.get(), std::memory_order_release);
            if (owned != nullptr)
                retired.push_back ({ std::move (owned), blocksDone.load() });
            owned = std::move (object);
        }
        collectGarbage();
    }

    // The current object, for non-audio threads (valid until the next set()).
    T* get() const { return current.load (std::memory_order_acquire); }

    // Audio thread.
    T* getForAudio() const { return current.load (std::memory_order_acquire); }
    void audioBlockDone() { blocksDone.fetch_add (1, std::memory_order_acq_rel); }
    void setAudioRunning (bool running) { audioRunning.store (running); }

    int collectGarbage()
    {
        const std::lock_guard sl (lock);
        const auto now = blocksDone.load();
        const bool running = audioRunning.load();
        std::erase_if (retired, [&] (const Retired& r) { return ! running || now >= r.at + 2; });
        return (int) retired.size();
    }

private:
    struct Retired { std::unique_ptr<T> object; uint64_t at; };

    mutable std::mutex lock;   // never taken by the audio thread
    std::atomic<T*> current { nullptr };
    std::unique_ptr<T> owned;
    std::vector<Retired> retired;
    std::atomic<uint64_t> blocksDone { 0 };
    std::atomic<bool> audioRunning { false };
};
} // namespace jung
