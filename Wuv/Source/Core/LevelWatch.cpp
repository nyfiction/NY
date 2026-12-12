#include "LevelWatch.h"
#include <cmath>

namespace wuv
{
void LevelWatch::measureRoom()
{
    measuring.clear();
    measured = false; measuredFor = 0.0; room = -120.0f;
    confirming = false; firstReading = 0.0f;
    quiet = false; noisyFrom = -1.0e9;
}

void LevelWatch::startTake()
{
    recent.clear();
    now = 0.0; lastClip = -1.0e9; quiet = quietFixed = false; current = Warning::none;
    noisyFrom = measured ? 0.0 : -1.0e9;
}

float LevelWatch::recentPeakDb() const
{
    float p = -120.0f;
    for (const auto& k : recent) p = std::max (p, k.db);
    return p;
}

LevelWatch::Warning LevelWatch::add (float peak, double seconds)
{
    seconds = std::max (0.0, seconds);
    now += seconds;
    const float db = peak > 0.0f ? 20.0f * std::log10 (peak) : -120.0f;
    if (db >= clipDb) lastClip = now;
    recent.push_back ({ now, db });
    recent.erase (recent.begin(), std::find_if (recent.begin(), recent.end(), [&] (const Tick& k) { return k.t > now - quietWindowSeconds; }));

    if (! measured)
    {   // the room tone: after roomSkipSeconds, roomMeasureSeconds of it; the quieter half, averaged as power
        if (measuredFor >= roomSkipSeconds) measuring.push_back (db);
        measuredFor += seconds;
        const double until = roomSkipSeconds + roomMeasureSeconds + (confirming ? roomConfirmSeconds : 0.0);
        if (measuredFor >= until - 1.0e-6 && ! measuring.empty())
        {
            std::sort (measuring.begin(), measuring.end());
            // the quieter half; the longer check: the quietest quarter (someone may start speaking: the pauses count)
            const size_t n = std::max<size_t> (1, measuring.size() / (confirming ? 4 : 2));
            double power = 0.0;
            for (size_t i = 0; i < n; ++i) power += std::pow (10.0, measuring[i] / 10.0);
            const float reading = (float) (10.0 * std::log10 (std::max (1.0e-12, power / (double) n)));
            measuring.clear();
            if (! confirming && reading > roomTooLoudDb)
            {   // 1.0.2: noisy at first? Listen longer before saying so
                confirming = true;
                firstReading = reading;
            }
            else
            {
                room = confirming ? std::min (firstReading, reading) : reading;
                confirming = false;
                measured = true;
                noisyFrom = now;   // (a take under way: the noisy-room warning from now)
            }
        }
    }

    const bool noisy = measured && room > roomTooLoudDb;
    if (measured && ! noisy)
    {   // too quiet: the sound compared with the room tone (a fixed level when the pauses are digital silence)
        const float windowPeak = recentPeakDb();
        const bool sounding = windowPeak >= room + soundOverRoomDb && windowPeak >= soundFloorDb;
        const bool gated = room < digitalSilenceDb;
        const bool fine = sounding && (gated ? windowPeak >= quietClearDb : windowPeak - room >= quietClearMarginDb);
        const bool low = sounding && (gated ? windowPeak < quietBelowDb : windowPeak - room < quietMarginDb);
        if (quiet && fine) quietFixed = true;   // shown, then a proper level: not again in this take
        if (! sounding || fine) quiet = false;
        else if (now >= quietWindowSeconds && low && ! quietFixed) quiet = true;
    }
    else quiet = false;   // (a noisy room is the cause, not the voice)

    current = now - lastClip <= loudHoldSeconds ? Warning::tooLoud
            : noisy && now - noisyFrom <= noisyShowSeconds ? Warning::noisyRoom
            : quiet ? Warning::tooQuiet : Warning::none;
    return current;
}
} // namespace wuv
