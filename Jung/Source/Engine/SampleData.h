// A decoded sample in memory, shared between the loader (which creates it), the sample
// manager (which owns and eventually frees it) and the audio thread (which only reads it).
//
// The audio thread never allocates or frees SampleData. It counts the hits that are playing a
// sample (playingHits), so the manager knows when an old sample can be freed safely.

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>
#include <array>
#include <SamplePlay/BassSample.h>   // 0.101.0: the bass instrument's view of a sample (plain C++)

namespace jung
{
struct SampleData
{
    std::string id;                    // stable library ID, e.g. "factory:Breaks/DevBreak_170"
    std::vector<float> channels[2];    // 1 (mono) or 2 (stereo) channels are filled
    int numChannels = 0;
    int numFrames = 0;
    double sampleRate = 44100.0;
    std::vector<int> markers;          // slice start frames from the library (sorted), may be empty
    std::vector<int> roots;            // 0.29.0, pitched (bass) samples: each zone's root note (MIDI),
                                       // one per marker; or one for a whole sample
    std::vector<int> articulations;    // 0.63.0, optional: each zone's articulation (0 plain, 1 vibrato)
    std::vector<float> strengths;      // 1.8.0, optional: how hard each slice was hit (0..1): a hit plays the recording that fits
    std::vector<float> loudness;       // 1.12.0: each of those recordings' loudness in dB (measureLoudness)
    float articulationReach = 0.0f;    // 0.72.0, optional: how many extra semitones a note may go for its kind (0 = default)
    // 0.89.0, zone scheme 2 (Engine/ZoneKinds.h), optional. With kinds, `articulations` = zonekind::heldTags (computed).
    int zoneScheme = 0;
    std::vector<int> kinds;
    std::vector<std::array<int, 2>> chordNotes;
    int heldChoice = -1;
    bool hasKinds() const { return ! kinds.empty() && kinds.size() >= markers.size() && ! markers.empty(); }

    mutable std::atomic<int> playingHits { 0 };   // changed by the audio thread only (through const pointers)

    const float* channel (int c) const { return channels[std::min (c, numChannels - 1)].data(); }

    // 0.101.0: this sample as SamplePlay's bass instrument sees it (Jung's bass plays through sampleplay::BassInstrument):
    // the channels point into this object, the zone vectors are copies, playingHits is this object's counter (so the
    // manager still frees a sample only when nothing plays it). Built once, off the audio thread, when the sample is
    // published (SampleManager::publish) or loaded; never changed afterwards. Copies its fields: call it after they are set.
    sampleplay::BassSample bassView;
    bool bassViewReady = false;

    void buildBassView()
    {
        bassView = makeBassView();
        bassViewReady = true;
    }

    sampleplay::BassSample makeBassView() const
    {
        sampleplay::BassSample v;
        v.numChannels = numChannels;
        for (int c = 0; c < std::min (numChannels, 2); ++c)
            v.channels[c] = channels[c].data();
        v.numFrames = numFrames;
        v.sampleRate = sampleRate;
        v.markers = markers;
        v.roots = roots;
        v.articulations = articulations;
        v.articulationReach = articulationReach;
        v.kinds = kinds;
        v.chordNotes = chordNotes;
        v.playingHits = &playingHits;
        return v;
    }

    // 1.12.0: how loud each recording with a strength is: its loudest 50 ms, weighted roughly as ears do (the lowest lows
    // count less, the highs a little more). Once, off the audio thread, with buildBassView.
    void measureLoudness()
    {
        loudness.clear();
        for (size_t k = 0; k < strengths.size(); ++k)
        {
            int from = 0, to = 0;
            region (-1, (int) k, from, to);
            const int window = std::max (1, (int) (0.05 * sampleRate));
            const double low = 1.0 - std::exp (-6.2831853 * 60.0 / sampleRate), high = 1.0 - std::exp (-6.2831853 * 1500.0 / sampleRate);
            std::vector<double> power ((size_t) std::max (0, to - from), 0.0);
            for (int c = 0; c < numChannels; ++c)
            {
                double a = 0.0, b = 0.0;
                for (int i = from; i < to; ++i)
                {
                    const double x = channels[c][(size_t) i];
                    a += low * (x - a);
                    b += high * (x - b);
                    const double y = (x - a) + 0.58 * (x - b);
                    power[(size_t) (i - from)] += y * y / numChannels;
                }
            }
            double sum = 0.0, top = 0.0;
            for (size_t i = 0; i < power.size(); ++i)
            {
                sum += power[i] - (i >= (size_t) window ? power[i - (size_t) window] : 0.0);
                top = std::max (top, sum);
            }
            loudness.push_back ((float) (10.0 * std::log10 (top / window + 1.0e-12)));
        }
    }

    // The frame range [start, end) of one slice.
    //   sliceCount 0  = the whole sample
    //   sliceCount -1 = the library's markers (whole sample if there are none)
    //   sliceCount N  = N equal parts
    // The slice index wraps around, so a sequencer step can ask for any slice number.
    void region (int sliceCount, int slice, int& start, int& end) const
    {
        start = 0;
        end = numFrames;
        if (numFrames <= 0)
            return;

        if (sliceCount < 0)
        {
            const int n = (int) markers.size();
            if (n == 0)
                return;
            const int s = ((slice % n) + n) % n;
            start = std::clamp (markers[(size_t) s], 0, numFrames);
            end = s + 1 < n ? std::clamp (markers[(size_t) s + 1], start, numFrames) : numFrames;
        }
        else if (sliceCount > 1)
        {
            const int s = ((slice % sliceCount) + sliceCount) % sliceCount;
            start = (int) ((long long) numFrames * s / sliceCount);
            end = (int) ((long long) numFrames * (s + 1) / sliceCount);
        }
    }
};
} // namespace jung
