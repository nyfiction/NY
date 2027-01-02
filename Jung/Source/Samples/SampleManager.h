// Which sample each voice plays, loading samples off the audio thread, and handing them to
// the audio thread safely.
//
// Threads:
//   - message thread : setSampleAsync() (UI), getSampleId()/getStatus() (UI)
//   - state restore   : setSampleSync() loads on the calling thread (never the audio thread),
//                       so a song is fully loaded before it plays or bounces
//   - loader thread   : decodes files for setSampleAsync()
//   - audio thread    : getForAudio() once per block, audioBlockDone() at the end of a block
//
// Hand-over without locks on the audio thread: each voice slot has an atomic pointer the
// audio thread reads. When a new sample is published, the old one goes to a "retired" list.
// It is freed only when (a) the audio thread has finished at least one whole block since the
// swap, so it can no longer pick up the old pointer, and (b) no hit is still playing it
// (SampleData::playingHits == 0). Freeing happens on the loader/message thread, never on the
// audio thread.
//
// A voice keeps its sample ID even when the file is missing, so a song opened on a machine
// without that sample saves the reference unchanged; the voice is just silent (status missing).

#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "SampleLibrary.h"
#include "../Engine/SampleData.h"
#include "../Engine/VoiceSettings.h"
#include "../Sounds.h"

namespace jung
{
class SampleManager
{
public:
    enum class Status { empty = 0, loading, ok, missing, error };
    static constexpr int bassSlot = numVoices;   // the bass voice's sample (0.29.0)
    static constexpr int firstSoundSlot = numVoices + 1;   // 1.12.0: then the sounds living in the voices (Sounds.h)
    static constexpr int numSlots = firstSoundSlot + maxSounds;

    explicit SampleManager (const SampleLibrary&);
    ~SampleManager();

    // Message thread. Empty ID = no sample.
    void setSampleAsync (int voice, const std::string& id);
    // Any non-audio thread. Returns when the sample is loaded (or found missing).
    void setSampleSync (int voice, const std::string& id);

    // Message thread (0.76.0, the sample editor): plays `data` (an edit of the slot's sample) from the next block,
    // keeping the slot's ID. Choosing a sample again (or Revert) loads the file as usual.
    void publishEdited (int voice, std::unique_ptr<SampleData> data);

    std::string getSampleId (int voice) const;
    Status getStatus (int voice) const { return (Status) slots[(size_t) voice].status.load(); }
    std::string getError (int voice) const;

    // Audio thread.
    const SampleData* getForAudio (int voice) const
    {
        return slots[(size_t) voice].current.load (std::memory_order_acquire);
    }
    void audioBlockDone() { blocksDone.fetch_add (1, std::memory_order_acq_rel); }

    // Whether the audio thread is running (between prepareToPlay and releaseResources).
    // While it isn't, retired samples can be freed right away.
    void setAudioRunning (bool running) { audioRunning.store (running); }

    // Frees retired samples that nothing uses any more. Called after every publish; tests
    // may call it directly. Returns how many samples are still waiting.
    int collectGarbage();

    // Tests: waits until no load is pending.
    bool waitUntilIdle (int timeoutMs);

    // Decodes one file (any thread). Exposed for tests and tools.
    static std::unique_ptr<SampleData> load (const SampleInfo&, std::string& error);

private:
    struct Slot
    {
        std::atomic<const SampleData*> current { nullptr };
        std::unique_ptr<SampleData> owned;     // what `current` points to
        std::string id, error;                 // guarded by `lock`
        std::atomic<int> status { (int) Status::empty };
        std::atomic<int> generation { 0 };      // bumped by every request; stale loads are dropped
    };

    struct Retired
    {
        std::unique_ptr<SampleData> data;
        uint64_t retiredAtBlock;
    };

    void loadAndPublish (int voice, const std::string& id, int generation);
    void publish (int voice, std::unique_ptr<SampleData>, Status, const std::string& error, int generation);

    const SampleLibrary& library;
    std::array<Slot, numSlots> slots;   // the 8 drum voices, the bass (bassSlot), the sounds
    mutable std::mutex lock;   // never taken by the audio thread
    std::vector<Retired> retired;
    std::atomic<uint64_t> blocksDone { 0 };
    std::atomic<bool> audioRunning { false };
    std::atomic<int> pendingJobs { 0 };

    // The loader: one thread working through the queued loads in order ("Jung sample loader").
    std::mutex queueLock;
    std::condition_variable queueSignal;
    std::deque<std::function<void()>> queue;
    bool stopping = false;
    std::thread loader;
    void loaderLoop();
};
} // namespace jung
