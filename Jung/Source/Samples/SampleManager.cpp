#include "SampleManager.h"
#include "../Engine/ZoneKinds.h"
#include "../Text.h"
#include <SampleCore/Audio.h>
#include <chrono>
#if defined (__APPLE__)
 #include <pthread.h>
#endif

namespace jung
{
namespace
{
    // longer files are refused (memory). 0.91.0: 6 minutes (was 2): a bass multi-sample of every take a recording holds
    // (the owner's fretless "5 Flats Extra" zone file is 153 s)
    constexpr double maxSeconds = 360.0;
}

SampleManager::SampleManager (const SampleLibrary& lib) : library (lib)
{
    loader = std::thread ([this] { loaderLoop(); });
}

SampleManager::~SampleManager()
{
    {
        const std::lock_guard g (queueLock);
        stopping = true;
        pendingJobs -= (int) queue.size();
        queue.clear();   // loads not started are dropped; the one running finishes
    }
    queueSignal.notify_all();
    loader.join();
    // The kit (and its hits) must already be gone; everything is freed with the slots.
}

void SampleManager::loaderLoop()
{
#if defined (__APPLE__)
    pthread_setname_np ("Jung sample loader");
#endif
    for (;;)
    {
        std::function<void()> job;
        {
            std::unique_lock g (queueLock);
            queueSignal.wait (g, [this] { return stopping || ! queue.empty(); });
            if (stopping)
                return;
            job = std::move (queue.front());
            queue.pop_front();
        }
        job();
    }
}

std::string SampleManager::getSampleId (int voice) const
{
    const std::lock_guard sl (lock);
    return slots[(size_t) voice].id;
}

std::string SampleManager::getError (int voice) const
{
    const std::lock_guard sl (lock);
    return slots[(size_t) voice].error;
}

std::unique_ptr<SampleData> SampleManager::load (const SampleInfo& info, std::string& error)
{
    const auto fileName = jung::platform::utf8 (info.file.filename());
    samplecore::Audio audio;
    std::string readError;
    if (! samplecore::loadAudio (info.file, audio, readError))
    {
        error = "can't read " + fileName;
        return nullptr;
    }
    if (audio.frames() <= 0 || audio.rate <= 0 || (double) audio.frames() > maxSeconds * audio.rate)
    {
        error = fileName + " is empty or longer than 6 minutes";
        return nullptr;
    }

    const int frames = audio.frames();
    const int channels = std::clamp (audio.numChannels(), 1, 2);   // a file with more channels: its first two
    auto data = std::make_unique<SampleData>();
    data->id = info.id;
    data->numChannels = channels;
    data->numFrames = frames;
    data->sampleRate = audio.rate;
    data->markers = info.markers;
    data->roots = info.roots;
    data->articulations = info.articulations;
    data->articulationReach = info.articulationReach;
    data->strengths = info.strengths;   // 1.8.0
    data->zoneScheme = info.zoneScheme;   // 0.89.0
    data->kinds = info.kinds;
    data->chordNotes = info.chordNotes;
    data->heldChoice = info.heldChoice;
    if (data->hasKinds() && data->roots.size() >= data->kinds.size())   // the tags follow the kinds (the owner's choice)
        data->articulations = zonekind::heldTags (data->roots, data->kinds, data->heldChoice >= 0 ? data->heldChoice : zonekind::heldVibrato);
    for (int ch = 0; ch < channels; ++ch)
        data->channels[ch] = std::move (audio.channels[(size_t) ch]);
    return data;
}

void SampleManager::setSampleAsync (int voice, const std::string& id)
{
    auto& slot = slots[(size_t) voice];
    const int gen = ++slot.generation;
    {
        const std::lock_guard sl (lock);
        slot.id = id;
        slot.error = {};
    }
    if (id.empty())
    {
        publish (voice, nullptr, Status::empty, {}, gen);
        return;
    }
    slot.status = (int) Status::loading;
    ++pendingJobs;
    {
        const std::lock_guard g (queueLock);
        queue.push_back ([this, voice, id, gen]
        {
            loadAndPublish (voice, id, gen);
            --pendingJobs;
        });
    }
    queueSignal.notify_one();
}

void SampleManager::publishEdited (int voice, std::unique_ptr<SampleData> data)
{
    const int gen = ++slots[(size_t) voice].generation;
    publish (voice, std::move (data), Status::ok, {}, gen);
}

void SampleManager::setSampleSync (int voice, const std::string& id)
{
    auto& slot = slots[(size_t) voice];
    const int gen = ++slot.generation;
    {
        const std::lock_guard sl (lock);
        slot.id = id;
        slot.error = {};
    }
    if (id.empty())
        publish (voice, nullptr, Status::empty, {}, gen);
    else
        loadAndPublish (voice, id, gen);
}

void SampleManager::loadAndPublish (int voice, const std::string& id, int gen)
{
    if (slots[(size_t) voice].generation.load() != gen)
        return;   // a newer request replaced this one

    const auto info = library.find (id);
    if (! info)
    {
        publish (voice, nullptr, Status::missing, "sample not installed: " + id, gen);
        return;
    }
    std::string error;
    auto data = load (*info, error);
    if (data == nullptr)
        publish (voice, nullptr, std::filesystem::is_regular_file (info->file) ? Status::error : Status::missing, error, gen);
    else
        publish (voice, std::move (data), Status::ok, {}, gen);
}

void SampleManager::publish (int voice, std::unique_ptr<SampleData> data, Status status,
                             const std::string& error, int gen)
{
    auto& slot = slots[(size_t) voice];
    if (data != nullptr && ! data->bassViewReady)
        data->buildBassView();   // 0.101.0: the bass instrument's view, before the audio thread can see it
    if (data != nullptr && data->loudness.size() != data->strengths.size())
        data->measureLoudness();   // 1.12.0
    {
        const std::lock_guard sl (lock);
        if (slot.generation.load() != gen)
            return;   // stale: the user already picked something else

        slot.current.store (data.get(), std::memory_order_release);
        if (slot.owned != nullptr)
            retired.push_back ({ std::move (slot.owned), blocksDone.load() });
        slot.owned = std::move (data);
        slot.error = error;
        slot.status = (int) status;
    }
    collectGarbage();
}

int SampleManager::collectGarbage()
{
    const std::lock_guard sl (lock);
    const auto now = blocksDone.load();
    const bool running = audioRunning.load();
    std::erase_if (retired, [&] (const Retired& r)
    {
        // `now >= retiredAtBlock + 2`: a block that started after the swap has completed.
        const bool audioMovedOn = ! running || now >= r.retiredAtBlock + 2;
        return audioMovedOn && r.data->playingHits.load() == 0;
    });
    return (int) retired.size();
}

bool SampleManager::waitUntilIdle (int timeoutMs)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs);
    while (pendingJobs.load() > 0)
    {
        if (std::chrono::steady_clock::now() > end)
            return false;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return true;
}
} // namespace jung
