#pragma once
// While recording (0.21.0, the owner): is something wrong with the level? It only warns; recording goes on.
// Fed the input's peak (all channels) a few dozen times a second - while listening too - it says which warning to show
// now (the first that applies):
//   - too loud: a sample at full scale (>= -0.01 dBFS); the warning stays up for `loudHoldSeconds` after the last clip
//   - noisy room (0.22.0, the owner): the room tone is over `roomTooLoudDb`; shown for `noisyShowSeconds` at the start
//     of a take (or from when the room was measured, if that was during the take), then not again in that take
//   - too quiet (0.22.0, the owner: compared with the room, not a fixed level): the loudest peak of the last
//     `quietWindowSeconds` is less than `quietMarginDb` above the room tone; gone at `quietClearMarginDb`. When the
//     pauses are digital silence (a gate: there is no room tone to compare with), a fixed level: peaks under
//     `quietBelowDb`, gone at `quietClearDb`. Only while there is sound (a peak 12 dB over the room and >= -70 dBFS):
//     pauses alone never count; nor while the room is over `roomTooLoudDb` (the room is the cause). Nothing in the
//     first `quietWindowSeconds` of a take. 0.23.1 (the owner): once a take has shown it and then reached a proper
//     level, it isn't shown again in that take.
// The room tone (0.28.0, the owner: measured once, then the thresholds stay put): `measureRoom()` - when the Record
// window opens an input, and again whenever the input or its channels change. 0.29.0 (the owner): a short snapshot -
// it skips the first `roomSkipSeconds` (the device settling), then listens for `roomMeasureSeconds` and takes the
// power average of the quieter half of what it heard (a click can't raise it). Until then there is no room: no noisy-room or too-quiet
// warning, no lines. A take (`startTake()`) keeps the room measured.
// 1.0.2 (the owner: the first Record window of a session said "Noisy room" in a quiet room): a first reading over
// `roomTooLoudDb` is checked for `roomConfirmSeconds` more (its quietest quarter: pauses between words count) and the quieter of the two kept - a device still settling
// (a rate change's thump or hum) or a page still busy starting (few, long ticks) fades; a noisy room stays noisy.
#include <algorithm>
#include <vector>

namespace wuv
{
class LevelWatch
{
public:
    enum class Warning { none, tooLoud, noisyRoom, tooQuiet };
    static constexpr float clipDb = -0.01f;
    static constexpr float roomTooLoudDb = -31.0f;   // 1.1.3 (the owner): 6 dB more room noise before "Noisy room" (was -37)
    static constexpr float quietMarginDb = 20.0f, quietClearMarginDb = 24.0f;
    static constexpr float quietBelowDb = -36.0f, quietClearDb = -30.0f;   // gated pauses only
    static constexpr float soundOverRoomDb = 12.0f, soundFloorDb = -70.0f, digitalSilenceDb = -100.0f;
    static constexpr double loudHoldSeconds = 3.0, quietWindowSeconds = 4.0, roomSkipSeconds = 0.1, roomMeasureSeconds = 0.3, noisyShowSeconds = 5.0,
                            roomConfirmSeconds = 1.5;

    void measureRoom();   // forget the room and measure it again (a new input)
    void startTake();     // a new take: its warnings start afresh; the room stays as measured
    // peak: the largest absolute sample (linear) since the last call, `seconds` ago
    Warning add (float peak, double seconds);
    Warning warning() const { return current; }
    bool roomMeasured() const { return measured; }
    float roomDb() const { return room; }                       // the room tone (dBFS), once measured
    double measuringProgress() const
    {
        if (measured) return 1.0;
        if (confirming) return std::min (1.0, std::max (0.0, measuredFor - roomSkipSeconds - roomMeasureSeconds) / roomConfirmSeconds);
        return std::min (1.0, std::max (0.0, measuredFor - roomSkipSeconds) / roomMeasureSeconds);
    }
    float recentPeakDb() const;                                 // the loudest peak of the last few seconds
    // the level a voice must reach not to be too quiet (0.27.0, a line on the Record window)
    float quietLineDb() const { return std::min (0.0f, room < digitalSilenceDb ? quietBelowDb : room + quietMarginDb); }

private:
    struct Tick { double t; float db; };
    std::vector<Tick> recent;            // the take's last quietWindowSeconds
    std::vector<float> measuring;        // the levels heard while measuring the room
    double now = 0.0, lastClip = -1.0e9, noisyFrom = -1.0e9, measuredFor = 0.0;
    float room = -120.0f, firstReading = 0.0f;   // firstReading: a noisy first reading, being checked
    bool confirming = false;
    bool measured = false, quiet = false, quietFixed = false;   // quietFixed: too quiet was shown, then the level was fine
    Warning current = Warning::none;
};
} // namespace wuv
