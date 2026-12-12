// The instance's current Groove, handed to the audio thread without locks (same scheme as
// SampleManager): the audio thread reads one atomic pointer per block; a replaced Groove is
// retired and freed on a non-audio thread once the audio thread has completed two blocks since
// the swap (the launcher repoints to the new Groove at the start of the next block).

#pragma once

#include <mutex>
#include <string>
#include <vector>
#include <atomic>
#include <memory>
#include "GrooveParser.h"

namespace jung
{
class GrooveHolder
{
public:
    // Message thread / state restore (never the audio thread).
    void set (std::unique_ptr<Groove> g)
    {
        {
            const std::lock_guard sl (lock);
            current.store (g.get(), std::memory_order_release);
            if (owned != nullptr)
                retired.push_back ({ std::move (owned), blocksDone.load() });
            owned = std::move (g);
            id = owned != nullptr ? owned->id : std::string();
            name = owned != nullptr ? owned->name : std::string();
            json = owned != nullptr ? owned->json : std::string();
            tempo = owned != nullptr ? Tempo { owned->bpm, owned->patterns[0].numerator, owned->patterns[0].denominator } : Tempo{};
            patternNames.clear();
            if (owned != nullptr)
                for (const auto& p : owned->patterns)
                    patternNames.push_back (p.name);
        }
        collectGarbage();
    }

    // Parses and sets. Returns false (and keeps the current Groove) on a parse error.
    bool setFromJson (const std::string& text, std::string& error)
    {
        auto g = parseGroove (text, error);
        if (g == nullptr)
            return false;
        set (std::move (g));
        return true;
    }

    // The Groove's recommended tempo and meter (shown in the window; the host sets the real ones).
    struct Tempo { double bpm = 0.0; int numerator = 4, denominator = 4; };
    Tempo getTempo() const { const std::lock_guard sl (lock); return tempo; }

    std::string getId() const   { const std::lock_guard sl (lock); return id; }
    std::string getName() const { const std::lock_guard sl (lock); return name; }
    std::string getJson() const { const std::lock_guard sl (lock); return json; }
    std::vector<std::string> getPatternNames() const { const std::lock_guard sl (lock); return patternNames; }

    // Audio thread.
    const Groove* getForAudio() const { return current.load (std::memory_order_acquire); }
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
    struct Retired { std::unique_ptr<Groove> groove; uint64_t at; };

    mutable std::mutex lock;   // never taken by the audio thread
    std::atomic<const Groove*> current { nullptr };
    std::unique_ptr<Groove> owned;
    std::vector<Retired> retired;
    std::string id, name, json;
    Tempo tempo;
    std::vector<std::string> patternNames;
    std::atomic<uint64_t> blocksDone { 0 };
    std::atomic<bool> audioRunning { false };
};
} // namespace jung
