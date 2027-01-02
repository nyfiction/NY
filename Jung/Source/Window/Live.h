// Everything in the window that moves with the sound (1.5.1): the lights, the pads, the playhead, the meters, Showoff.
// A music app processes audio ahead of the moment it is heard, so drawing the newest values at once shows every hit early
// (measured in Logic at blocks of 1024: 54 ms, 352 ms in a song with one slow plug-in on some track). The window reads them all once per tick and draws the reading whose sound
// is being heard now (DEV/Libs/HeardTime). Nothing here touches the sound.
//
// NOT here, because they follow the user's hand or Logic's position, not the sound: parameters, the loaded preset / kit /
// Groove, the meter Logic reports for the Groove editor, the sample editor's audition.
#pragma once
#include "../JungEngine.h"

#include <array>
#include <chrono>

namespace jung::window
{
struct Live
{
    int playingPattern = -1, pendingPattern = -1;
    bool drumsPlaying = false, stopPending = false;
    int playheadPattern = -1, playingMeter = 404;
    float playheadPosition = 0.0f;
    float patternPressure = 0.0f, bassPressure = 0.0f;
    int densityLevel = 0, bassPressureLevel = 0, polyKind = 0, styleLevel = 0;
    float grooveIntensity = 0.0f, modWheel = 0.0f, pitchWheel = 0.0f;
    std::array<uint32_t, numVoices> voiceTriggers {};
    std::array<float, numVoices> voiceVelocity {};
    std::array<uint32_t, numVoices> partTriggers {};   // 1.12.0: by drum, for Showoff
    std::array<float, numVoices> partVelocity {};
    std::array<uint32_t, maxSounds> soundTriggers {};
    uint32_t bassTriggers = 0, bassKeyPresses = 0;
    int bassNote = -1, bassTonality = -1;
    int lastNoteKey = -1;   // NOTES mode (1.11.0)
    uint32_t noteKeyCount = 0;
    float bassExpression = 0.0f, sideChain = 0.0f;   // JungBass
    std::array<uint64_t, 2> noteKeysHeld {};

    // The window got to this reading late and passes over the one before it: nothing is lost (hits are counted, the rest
    // are states).
    void absorb (const Live&) {}

    static Live read (const JungEngine& e)
    {
        Live l;
        l.playingPattern = e.playingPattern.load();
        l.pendingPattern = e.pendingPattern.load();
        l.drumsPlaying = e.drumsPlaying.load();
        l.stopPending = e.stopPending.load();
        l.playheadPattern = e.playheadPattern.load();
        l.playheadPosition = e.playheadPosition.load();
        l.playingMeter = e.playingMeter.load();
        l.patternPressure = e.patternPressure.load();
        l.bassPressure = e.bassPressure.load();
        l.densityLevel = e.densityLevel.load();
        l.bassPressureLevel = e.bassPressureLevel.load();
        l.polyKind = e.polyKind.load();
        l.styleLevel = e.styleLevel.load();
        l.grooveIntensity = e.grooveIntensity.load();
        l.modWheel = e.modWheelPosition.load();
        l.pitchWheel = e.pitchWheelPosition.load();
        for (size_t v = 0; v < (size_t) numVoices; ++v)
        {
            l.voiceTriggers[v] = e.voiceTriggers[v].load (std::memory_order_relaxed);
            l.voiceVelocity[v] = e.voiceVelocity[v].load (std::memory_order_relaxed);
            l.partTriggers[v] = e.partTriggers[v].load (std::memory_order_relaxed);
            l.partVelocity[v] = e.partVelocity[v].load (std::memory_order_relaxed);
        }
        for (size_t k = 0; k < l.soundTriggers.size(); ++k)
            l.soundTriggers[k] = e.soundTriggers[k].load (std::memory_order_relaxed);
        l.bassTriggers = e.bassTriggers.load (std::memory_order_relaxed);
        l.bassKeyPresses = e.bassKeyPresses.load();
        l.bassNote = e.bassNoteNow.load (std::memory_order_relaxed);
        l.bassTonality = e.bassTonality.load (std::memory_order_relaxed);
        l.lastNoteKey = e.lastNoteKey.load (std::memory_order_relaxed);
        l.noteKeyCount = e.noteKeyCount.load (std::memory_order_relaxed);
        l.bassExpression = e.bassExpression.load (std::memory_order_relaxed);
        l.sideChain = e.sideChainLevel.load (std::memory_order_relaxed);
        for (size_t i = 0; i < 2; ++i)
            l.noteKeysHeld[i] = e.noteKeysHeld[i].load (std::memory_order_relaxed);
        return l;
    }
};

// What waits for its beat shows at once, it answers the player's key: a pad's outline goes on as soon as the key is
// pressed and stays until the change is heard, also when the change is processed long before that.
class Waiting
{
public:
    using Time = std::chrono::steady_clock::time_point;
    void apply (Live& shown, const Live& newest, double waitSeconds, Time at)
    {
        const auto until = at + std::chrono::duration_cast<std::chrono::steady_clock::duration> (std::chrono::duration<double> (waitSeconds));
        if (newest.pendingPattern >= 0) { pattern = newest.pendingPattern; patternUntil = until; }
        if (newest.stopPending) { stop = true; stopUntil = until; }
        if (pattern >= 0 && at > patternUntil) pattern = -1;
        if (stop && at > stopUntil) stop = false;
        if (pattern >= 0 && (pattern != shown.playingPattern || newest.pendingPattern >= 0)) shown.pendingPattern = pattern;
        if (stop) shown.stopPending = true;
    }

private:
    int pattern = -1;
    bool stop = false;
    Time patternUntil {}, stopUntil {};
};
} // namespace jung::window
