#include "RoomTone.h"
#include "TwoMics.h"
#include "Text.h"
#include "Effects.h"
#include <EffectsCore/Dsp.h>
#include <mutex>
#include <array>
#include <iostream>

namespace wuv
{
namespace
{
// windowed (in place), then each bin's magnitude into data[0 .. n / 2] (data holds 2 n floats)
void magnitudes (const fx::RealFFT& fft, const std::vector<float>& window, float* data)
{
    const int n = fft.getSize();
    for (int i = 0; i < n; ++i) data[i] *= window[(size_t) i];
    fft.forward (data);
    for (int k = 0; k <= n / 2; ++k) data[k] = std::hypot (data[2 * k], data[2 * k + 1]);
}
} // namespace

namespace
{
constexpr int fftOrder = 13, fftSize = 1 << fftOrder, hop = fftSize / 4;   // 8192: ~6 Hz per bin at 48 kHz

float toDb (double power) { return (float) (10.0 * std::log10 (power + 1e-20)); }

// Average power per bin over a band of +-`octaves` around each bin (a smoother view of the spectrum)
std::vector<float> smoothed (const std::vector<double>& power, double binHz, double octaves)
{
    std::vector<double> prefix (power.size() + 1, 0.0);
    for (size_t i = 0; i < power.size(); ++i) prefix[i + 1] = prefix[i] + power[i];
    std::vector<float> out (power.size());
    const double k = std::pow (2.0, octaves);
    for (size_t i = 0; i < power.size(); ++i)
    {
        const double f = std::max (binHz, (double) i * binHz);
        auto lo = (size_t) std::clamp (std::floor (f / k / binHz), 0.0, (double) power.size() - 1);
        auto hi = (size_t) std::clamp (std::ceil (f * k / binHz), (double) lo, (double) power.size() - 1);
        out[i] = toDb ((prefix[hi + 1] - prefix[lo]) / (double) (hi - lo + 1));
    }
    return out;
}

// The median (in dB) over +-`octaves` around each bin: the room tone's "floor" that a peak stands out of
std::vector<float> localMedian (const std::vector<float>& db, double binHz, double octaves)
{
    std::vector<float> out (db.size());
    const double k = std::pow (2.0, octaves);
    std::vector<float> win;
    for (size_t i = 0; i < db.size(); ++i)
    {
        const double f = std::max (binHz, (double) i * binHz);
        const auto lo = (size_t) std::clamp (std::floor (f / k / binHz), 0.0, (double) db.size() - 1);
        const auto hi = (size_t) std::clamp (std::ceil (f * k / binHz), (double) lo, (double) db.size() - 1);
        win.assign (db.begin() + (long) lo, db.begin() + (long) hi + 1);
        std::nth_element (win.begin(), win.begin() + (long) win.size() / 2, win.end());
        out[i] = win[win.size() / 2];
    }
    return out;
}
} // namespace

namespace { std::string arrow() { return std::string (" \xe2\x86\x92 "); } }
namespace { float sliceLevel (const Buffer&, const std::vector<int>& slices, double rate, double hz); }

RoomTuning analyseRoomTone (const Buffer& in, double rate, const RoomToneOptions& options)
{
    RoomToneOptions opt = options;
    if (currentVoiceSpans() != nullptr) opt.levelTargetDb += twoMicLevelOffsetDb;   // (1.2.0: one side is raised 3 dB more)
    RoomTuning t;
    const int n = in.numFrames(), chans = in.numChannels();
    if (n < fftSize * 2 || chans == 0) { t.summary = "Too short to analyse"; return t; }

    // 1. each slice's level (mono)
    auto mono = [&] (int pos, float* dest)
    {
        for (int i = 0; i < fftSize; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < chans; ++c) s += in.sampleAt (c, pos + i);
            dest[i] = s / (float) chans;
        }
    };
    std::vector<float> frame ((size_t) fftSize);
    struct Slice { float first; int pos; bool continuous; };
    std::vector<Slice> levels;
    for (int pos = 0; pos + fftSize <= n; pos += hop)
    {
        mono (pos, frame.data());
        double sum = 0.0, quietest = 1e9;
        for (int b = 0; b < fftSize; b += 512)
        {
            double part = 0.0;
            for (int i = b; i < b + 512; ++i) part += (double) frame[(size_t) i] * frame[(size_t) i];
            sum += part;
            quietest = std::min (quietest, part / 512.0);
        }
        // a slice with digital silence in it (a gate closing) is no room tone
        levels.push_back ({ toDb (sum / fftSize), pos, toDb (quietest) > -100.0f });
    }
    std::vector<float> sorted;
    for (auto& l : levels) if (l.first > -100.0f) sorted.push_back (l.first);   // not digital silence
    if (sorted.size() < 8) { t.summary = "No sound to analyse"; return t; }
    std::sort (sorted.begin(), sorted.end());
    auto pct = [&] (double p) { return sorted[(size_t) std::clamp (p * (double) (sorted.size() - 1), 0.0, (double) sorted.size() - 1)]; };
    const float quietUpTo = pct (0.10) + 3.0f;
    float voiceFrom = pct (0.70);
    t.voiceDb = pct (0.85);
    {   // the whole selection's RMS (slices overlap evenly, so their mean power is the file's)
        double power = 0.0;
        for (auto& l : levels) power += std::pow (10.0, l.first / 10.0);
        t.fileDb = (float) toDb (power / (double) levels.size());
    }
    // (1.2.0) one side of a two-microphone recording: the voice is this person's own turns (the other voice's spill
    // between them isn't), and so is what a Normalize step measures
    if (const auto* spans = currentVoiceSpans())
    {
        std::vector<float> mine;
        double power = 0.0;
        for (auto& l : levels)
            if (l.first > -100.0f && overlapsSpans (*spans, l.pos, fftSize)) { mine.push_back (l.first); power += std::pow (10.0, l.first / 10.0); }
        if (mine.size() >= 8)
        {
            std::sort (mine.begin(), mine.end());
            auto at = [&] (double p) { return mine[(size_t) std::clamp (p * (double) (mine.size() - 1), 0.0, (double) mine.size() - 1)]; };
            voiceFrom = at (0.5);
            t.voiceDb = at (0.75);
            t.fileDb = (float) toDb (power / (double) mine.size());
        }
    }

    // 2. average spectra of the room tone (quietest slices, well under the voice) and the voice (loudest 30 %)
    fx::RealFFT fft (fftOrder);
    const auto window = hannSymmetric (fftSize);
    const size_t bins = (size_t) fftSize / 2 + 1;
    std::vector<double> roomPower (bins, 0.0), voicePower (bins, 0.0);
    std::vector<float> work ((size_t) fftSize * 2);
    int roomFrames = 0, voiceFrames = 0;

    double roomSum = 0.0;
    // the room tone also in 4 quarters of the file: a real hum or whine is there all along, breaths aren't
    std::array<std::vector<double>, 4> roomQuarter;
    std::array<int, 4> quarterFrames {};
    for (auto& q : roomQuarter) q.assign (bins, 0.0);
    for (auto& [db, pos, continuous] : levels)
    {
        const bool room = continuous && db <= quietUpTo && db < voiceFrom - 15.0f;
        const bool voice = db >= voiceFrom && (currentVoiceSpans() == nullptr || overlapsSpans (*currentVoiceSpans(), pos, fftSize));
        if (! room && ! voice) continue;
        mono (pos, work.data());
        magnitudes (fft, window, work.data());
        auto& acc = room ? roomPower : voicePower;
        for (size_t b = 0; b < bins; ++b) acc[b] += (double) work[b] * work[b];
        if (room)
        {
            const int q = std::clamp ((int) ((std::int64_t) pos * 4 / n), 0, 3);
            for (size_t b = 0; b < bins; ++b) roomQuarter[(size_t) q][b] += (double) work[b] * work[b];
            ++quarterFrames[(size_t) q];
        }
        if (room) { ++roomFrames; roomSum += std::pow (10.0, db / 10.0); t.roomSlices.push_back (pos); }
        else
        {
            ++voiceFrames; t.voiceSlices.push_back (pos);
        }
    }
    t.roomSeconds = roomFrames * (double) hop / rate;
    if (roomFrames < (int) std::ceil (0.5 * rate / hop) || voiceFrames == 0)
    {
        t.summary = "No room tone between the words (the pauses are silent or too short): nothing changed";
        return t;
    }
    t.roomDb = toDb (roomSum / roomFrames);
    for (auto& p : roomPower) p /= roomFrames;
    for (auto& p : voicePower) p /= voiceFrames;
    t.found = true;

    const double binHz = rate / fftSize;
    const auto V = smoothed (voicePower, binHz, 1.0 / 12.0), R = smoothed (roomPower, binHz, 1.0 / 12.0);
    std::vector<float> Rraw (bins);
    for (size_t b = 0; b < bins; ++b) Rraw[b] = toDb (roomPower[b]);
    const auto Rfloor = localMedian (Rraw, binHz, 1.0 / 3.0);
    std::vector<std::vector<float>> Q, Qfloor;
    for (size_t q = 0; q < 4; ++q)
    {
        if (quarterFrames[q] == 0) continue;
        std::vector<float> d (bins);
        for (size_t b = 0; b < bins; ++b) d[b] = toDb (roomQuarter[q][b] / quarterFrames[q]);
        Qfloor.push_back (localMedian (d, binHz, 1.0 / 3.0));
        Q.push_back (std::move (d));
    }
    // steady: standing out (4 dB) in 3 of 4 quarters (all of them when fewer have room tone)
    auto steady = [&] (size_t b)
    {
        int yes = 0;
        for (size_t q = 0; q < Q.size(); ++q)
        {
            float best = -300.0f;   // (the peak may sit a bin away)
            for (size_t k = b > 0 ? b - 1 : b; k <= b + 1 && k < bins; ++k) best = std::max (best, Q[q][k] - Qfloor[q][k]);
            if (best >= 4.0f) ++yes;
        }
        return yes >= std::min (3, (int) Q.size());
    };
    auto binOf = [&] (double hz) { return (size_t) std::clamp (std::round (hz / binHz), 1.0, (double) bins - 1); };

    // 3. where the voice starts: the lowest frequency where it is within 30 dB of its strongest and 10 dB over the room
    float voicePeak = -300.0f;
    for (size_t b = binOf (70); b <= binOf (4000); ++b) voicePeak = std::max (voicePeak, V[b]);
    t.voiceLowHz = opt.maxHighPassHz;
    for (size_t b = binOf (20); b <= binOf (opt.maxHighPassHz); ++b)
        if (V[b] >= voicePeak - 30.0f && V[b] - R[b] >= 10.0f) { t.voiceLowHz = (float) (b * binHz); break; }
    t.highPassHz = std::clamp (t.voiceLowHz * 0.8f, opt.minHighPassHz, opt.maxHighPassHz);   // a little room under the voice

    // 4. the room tone's peaks: standing 6 dB or more out of its neighbourhood
    struct Peak { double hz; float prominence; size_t bin; };
    std::vector<Peak> peaks;
    for (size_t b = binOf (20); b + 1 < bins && b * binHz < std::min (12000.0, rate * 0.45); ++b)
    {
        const float p = Rraw[b] - Rfloor[b];
        if (p >= 6.0f && Rraw[b] >= Rraw[b - 1] && Rraw[b] > Rraw[b + 1] && steady (b))
            peaks.push_back ({ b * binHz, p, b });
    }
    std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.prominence > b.prominence; });
    // a hum between an octave under the voice and the voice: the high-pass goes just over it, at 48 dB/oct
    t.highPassSlope = 1;
    for (const auto& p : peaks)
        if (p.hz < t.voiceLowHz && p.hz >= t.voiceLowHz * 0.5)
        {
            t.highPassSlope = 2;
            t.humHz = (float) p.hz;
            t.highPassHz = std::clamp (std::min (t.voiceLowHz * 0.95f, (float) p.hz * 1.2f), opt.minHighPassHz, opt.maxHighPassHz);
            break;
        }
    const bool quietRoom = t.roomDb < -75.0f;   // nothing there anyone would hear: no cuts

    std::vector<std::string> cutText;
    for (const auto& p : peaks)
    {
        if ((int) t.cuts.size() >= opt.maxCuts || quietRoom) break;
        if (p.hz < t.highPassHz * 0.5) continue;                        // the high-pass takes it (-24 dB or more)
        if (V[p.bin] >= voicePeak - 12.0f) continue;                     // the voice is strong there: leave it
        bool near = false;
        for (const auto& c : t.cuts) near = near || std::abs (std::log2 (p.hz / c.hz)) < 1.0 / 6.0;
        if (near) continue;
        // its width where it falls 3 dB -> Q
        size_t lo = p.bin, hi = p.bin;
        while (lo > 1 && Rraw[lo - 1] > Rraw[p.bin] - 3.0f) --lo;
        while (hi + 2 < bins && Rraw[hi + 1] > Rraw[p.bin] - 3.0f) ++hi;
        const double width = std::max (binHz, (double) (hi - lo + 1) * binHz);
        if (std::getenv ("WUV_ROOM_DEBUG") != nullptr)
            std::cerr << "peak " << p.hz << " Hz prominence " << p.prominence << " width " << width << " Hz, voice " << (V[p.bin] - voicePeak) << " dB under its peak" << std::endl;
        if (p.hz / width < 5.0) continue;                                // broad: not a hum or a whine
        if (sliceLevel (in, t.roomSlices, rate, p.hz) < -80.0f) continue; // too quiet for anyone to hear
        RoomTuning::Cut c;
        c.hz = (float) p.hz;
        c.db = -std::min (opt.maxCutDb, p.prominence);
        c.q = (float) std::clamp (p.hz / width, 2.0, 10.0);   // (10 = the EQ's narrowest)
        t.cuts.push_back (c);
        cutText.push_back (std::to_string ((int) std::lround (c.hz)) + " Hz " + std::to_string ((int) std::lround (c.db)) + " dB");
    }
    // 0.24.0: how much noise reduction - the room tone after the level change and the compressor's lift, down to the floor
    t.roomAfterLevelDb = t.roomDb + (opt.levelTargetDb - t.fileDb) + opt.quietLiftDb;
    t.noiseReductionDb = (float) std::clamp ((double) std::ceil (t.roomAfterLevelDb - opt.floorTargetDb), (double) opt.minReductionDb, (double) opt.maxReductionDb);
    // 0.25.0: the compressor at the voice's own level; the de-esser at its louder s's
    t.compressorThresholdDb = std::clamp (std::round (t.voiceDb + opt.compressorOverDb), -40.0f, -10.0f);
    t.deEsserThresholdDb = std::clamp (std::round (t.voiceDb + opt.deEsserUnderVoiceDb), -50.0f, -10.0f);
    // 1.2.0: the voice's tone (the owner: boomy / boxy voices, and dull ones without raising the background)
    {
        // the long-term average speech spectrum (third octaves, dB; Byrne et al. 1994, both sexes)
        static const std::vector<std::pair<double, double>> ltass {
            { 100, 54.4 }, { 125, 57.7 }, { 160, 56.8 }, { 200, 58.2 }, { 250, 59.8 }, { 315, 60.1 }, { 400, 59.2 },
            { 500, 58.2 }, { 630, 56.0 }, { 800, 53.7 }, { 1000, 51.7 }, { 1250, 51.6 }, { 1600, 49.6 }, { 2000, 47.6 },
            { 2500, 46.9 }, { 3150, 45.6 }, { 4000, 45.6 }, { 5000, 44.0 }, { 6300, 42.2 }, { 8000, 40.4 }, { 10000, 38.4 } };
        // the voice without the room under it
        std::vector<double> clean (bins);
        for (size_t b = 0; b < bins; ++b) clean[b] = std::max (voicePower[b] - roomPower[b], 0.1 * voicePower[b]);
        auto band = [&] (const std::vector<double>& P, double lo, double hi)
        {
            double s = 0;
            for (size_t b = (size_t) std::max (1.0, std::ceil (lo / binHz)); b < bins && b * binHz < hi; ++b) s += P[b];
            return s;
        };
        auto third = [&] (const std::vector<double>& P, double f) { return band (P, f / std::pow (2.0, 1.0 / 6.0), f * std::pow (2.0, 1.0 / 6.0)); };
        auto ltassOf = [&] (double f) { for (auto& [hz, db] : ltass) if (hz == f) return std::pow (10.0, db / 10.0); return 0.0; };
        // how much more (+) or less (-) than the average voice a group of thirds is, next to a reference group: the
        // clarity band (800 Hz - 3.15 kHz) for boom and boxiness (a boxy voice is low mids strong next to it), the
        // mids (800 Hz - 1.25 kHz: over a higher voice's first resonance) for presence and air
        auto power = [&] (std::initializer_list<double> fs, bool measured)
        {
            double s = 0;
            for (double f : fs) s += measured ? third (clean, f) : ltassOf (f);
            return s / (double) fs.size();
        };
        const std::initializer_list<double> clarity { 800, 1000, 1250, 1600, 2000, 2500, 3150 }, mids { 800, 1000, 1250 };
        auto excess = [&] (std::initializer_list<double> fs, std::initializer_list<double> against)
        {
            const double m = power (fs, true), r = power (against, true);
            if (m <= 0 || r <= 0) return 0.0f;
            return (float) (10.0 * std::log10 ((m / r) / (power (fs, false) / power (against, false))));
        };
        const double ref = power (clarity, true);
        if (ref > 0 && rate >= 32000.0)
        {
            auto& tn = t.tone;
            tn.measured = true;
            tn.boomExcessDb = excess ({ 100, 125, 160 }, clarity);
            tn.boxExcessDb = -100.0f;
            // (200-400 Hz: boxiness; 500 Hz and up is a higher voice's own first resonance, not a box)
            const double lowMids[] = { 160, 200, 250, 315, 400, 500 };
            for (int i = 1; i + 1 < 6; ++i)   // the strongest third with its neighbours (a bump, not a single line)
                if (const float e = excess ({ lowMids[i - 1], lowMids[i], lowMids[i + 1] }, clarity); e > tn.boxExcessDb)
                { tn.boxExcessDb = e; tn.boxHz = (float) lowMids[i]; }
            tn.presenceExcessDb = excess ({ 2000, 2500, 3150, 4000 }, mids);
            tn.airExcessDb = excess ({ 6300, 8000, 10000 }, mids);
            // even it out, leaving a little of each (voices differ: a deep voice has more low end than the average)
            tn.boomDb = tn.boomExcessDb > opt.boomToleranceDb ? -std::min (opt.maxCutToneDb, tn.boomExcessDb - opt.boomToleranceDb + 1.0f) : 0.0f;
            tn.boxDb = tn.boxExcessDb > opt.boxToleranceDb ? -std::min (opt.maxBoxCutDb, tn.boxExcessDb - opt.boxToleranceDb + 1.0f) : 0.0f;
            tn.presenceDb = tn.presenceExcessDb < -opt.dullToleranceDb ? std::min (opt.maxPresenceDb, -tn.presenceExcessDb - opt.dullToleranceDb + 1.0f) : 0.0f;
            tn.airDb = tn.airExcessDb < -opt.airToleranceDb ? std::min (opt.maxAirDb, -tn.airExcessDb - opt.airToleranceDb + 1.0f) : 0.0f;
            // what the step does to the voice's and the room's level (power over 60 Hz - 16 kHz, through its curve)
            auto eq = createVoiceToneEffect();
            auto measureChange = [&]
            {
                eq->set (1, tn.boomDb); eq->set (2, tn.boxHz > 0 ? tn.boxHz : 300.0f); eq->set (3, tn.boxDb);
                eq->set (6, tn.presenceDb); eq->set (9, tn.airDb);
                double v0 = 0, v1 = 0, r0 = 0, r1 = 0;
                for (size_t b = (size_t) std::ceil (60.0 / binHz); b < bins && b * binHz < std::min (16000.0, rate * 0.45); ++b)
                {
                    const double m = eq->magnitudeAt (b * binHz, rate), g = m > 0 ? m * m : 1.0;
                    v0 += clean[b]; v1 += clean[b] * g; r0 += roomPower[b]; r1 += roomPower[b] * g;
                }
                tn.voiceChangeDb = v0 > 0 ? (float) (10.0 * std::log10 (v1 / v0)) : 0.0f;
                tn.roomChangeDb = r0 > 0 ? (float) (10.0 * std::log10 (r1 / r0)) : 0.0f;
                // (1.2.3) the cuts alone: what the compressor, between the two steps, hears
                double c1 = 0;
                eq->set (6, 0.0f); eq->set (9, 0.0f);
                for (size_t b = (size_t) std::ceil (60.0 / binHz); b < bins && b * binHz < std::min (16000.0, rate * 0.45); ++b)
                {
                    const double m = eq->magnitudeAt (b * binHz, rate);
                    c1 += clean[b] * (m > 0 ? m * m : 1.0);
                }
                tn.cutsVoiceChangeDb = v0 > 0 ? (float) (10.0 * std::log10 (c1 / v0)) : 0.0f;
            };
            measureChange();
            // the background stays where it was: the noise reduction takes off what the step adds to the room (relative to
            // the voice, which the level steps bring back); if it can't, the boosts shrink
            auto needed = [&] { return std::ceil (t.roomAfterLevelDb + tn.roomChangeDb - tn.voiceChangeDb - opt.floorTargetDb); };
            while ((tn.presenceDb > 0 || tn.airDb > 0) && needed() > opt.maxReductionDb && tn.roomChangeDb - tn.voiceChangeDb > 0.0f)
            {
                tn.presenceDb = std::max (0.0f, tn.presenceDb - 0.5f);
                tn.airDb = std::max (0.0f, tn.airDb - 0.5f);
                tn.boostsLimited = true;
                measureChange();
            }
            t.roomAfterLevelDb += tn.roomChangeDb - tn.voiceChangeDb;
            t.noiseReductionDb = (float) std::clamp ((double) std::ceil (t.roomAfterLevelDb - opt.floorTargetDb), (double) opt.minReductionDb, (double) opt.maxReductionDb);
            // the compressor comes after the cuts, the de-esser after the boosts too: each hears the voice at its new level
            t.compressorThresholdDb = std::clamp (std::round (t.voiceDb + tn.cutsVoiceChangeDb + opt.compressorOverDb), -40.0f, -10.0f);
            t.deEsserThresholdDb = std::clamp (std::round (t.voiceDb + tn.voiceChangeDb + opt.deEsserUnderVoiceDb), -50.0f, -10.0f);
        }
    }
    {
        // 0.25.1: the s sounds themselves - 20 ms frames with most of their energy over 4 kHz and clearly over the room
        // (an "s" is short and quieter than the vowels: the voice's loudest slices never hold one); their band over
        // opt.sibilanceHz, the louder ones (90th percentile)
        constexpr int sOrder = 10, sSize = 1 << sOrder;
        const int sHop = std::max (1, (int) (0.02 * rate));
        fx::RealFFT sfft (sOrder);
        const auto swin = hannSymmetric (sSize);
        std::vector<float> sw ((size_t) sSize * 2);
        std::vector<float> sibilance;
        const size_t from4k = (size_t) std::ceil (4000.0 * sSize / rate), fromS = (size_t) std::ceil (opt.sibilanceHz * sSize / rate);
        const double norm = 2.0 / ((double) sSize * sSize * 3.0 / 8.0);
        for (int pos = 0; pos + sSize <= n; pos += sHop)
        {
            std::fill (sw.begin(), sw.end(), 0.0f);
            for (int i = 0; i < sSize; ++i) { float x = 0.0f; for (int c = 0; c < chans; ++c) x += in.sampleAt (c, pos + i); sw[(size_t) i] = x / (float) chans; }
            magnitudes (sfft, swin, sw.data());
            double total = 0, high = 0, band = 0;
            for (size_t b = 1; b <= (size_t) sSize / 2; ++b)
            {
                const double p = (double) sw[b] * sw[b];
                total += p;
                if (b >= from4k) high += p;
                if (b >= fromS) band += p;
            }
            if (total <= 0 || high < 0.5 * total) continue;
            if (toDb (total * norm) < t.roomDb + 12.0f) continue;   // the room's own hiss
            sibilance.push_back ((float) toDb (band * norm));
        }
        if (! sibilance.empty())
        {
            std::sort (sibilance.begin(), sibilance.end());
            t.sibilanceDb = sibilance[(size_t) std::clamp ((int) std::lround (0.9 * (double) (sibilance.size() - 1)), 0, (int) sibilance.size() - 1)];
            // the compressor before the de-esser lifts the s's (they're under its threshold) by its make-up gain
            t.sibilanceOverThreshold = t.sibilanceDb + opt.quietLiftDb + opt.sibilanceCrestDb > t.deEsserThresholdDb;
        }
    }
    t.summary << "Room tone " << text::fixed (t.roomSeconds, 1) << " s at " << (int) std::lround (t.roomDb) << " dB; voice from "
              << (int) std::lround (t.voiceLowHz) << " Hz" << arrow() << "high-pass up to " << (int) std::lround (t.highPassHz) << " Hz ("
              << (t.highPassSlope == 2 ? "48" : "24") << " dB/oct)"
              << (quietRoom ? std::string ("; the room is quiet already: no cuts")
                  : cutText.empty() ? std::string ("; no steady, audible room peaks to cut") : "; cuts: " + text::join (cutText, ", "))
              << ".\nAfter the level change the room tone would sit at " << (int) std::lround (t.roomAfterLevelDb) << " dB" << arrow()
              << "noise reduction " << (int) std::lround (t.noiseReductionDb) << " dB (to get it under "
              << (int) std::lround (opt.floorTargetDb) << " dB)"
              << ".\nThe voice's loud parts at " << (int) std::lround (t.voiceDb) << " dB" << arrow() << "compressor threshold "
              << (int) std::lround (t.compressorThresholdDb) << " dB"
              << "; de-esser threshold " << (int) std::lround (t.deEsserThresholdDb) << " dB"
              << (t.sibilanceDb > -150.0f ? " (its louder s's are " + std::to_string ((int) std::lround (t.voiceDb - t.sibilanceDb)) + " dB under the voice: "
                                            + (t.sibilanceOverThreshold ? std::string ("they will come down)") : std::string ("mild, left alone)"))
                                          : std::string (" (no s sounds heard)"));
    if (t.tone.measured) t.summary << ".\n" << t.tone.text();
    return t;
}

std::string RoomTuning::Tone::text() const
{
    if (! measured) return {};
    auto sign = [] (float v) { return (v >= 0 ? "+" : "") + text::fixed (v, 1); };
    std::vector<std::string> found, did;
    if (boomDb < 0) { found.push_back ("boomy (" + sign (boomExcessDb) + " dB at 100-160 Hz)"); did.push_back ("low end " + sign (boomDb) + " dB"); }
    if (boxDb < 0) { found.push_back ("boxy (" + sign (boxExcessDb) + " dB around " + std::to_string ((int) boxHz) + " Hz)"); did.push_back (std::to_string ((int) boxHz) + " Hz " + sign (boxDb) + " dB"); }
    if (presenceDb > 0) { found.push_back ("little presence (" + sign (presenceExcessDb) + " dB at 2-4 kHz)"); did.push_back ("presence " + sign (presenceDb) + " dB"); }
    if (airDb > 0) { found.push_back ("little air (" + sign (airExcessDb) + " dB at 6-10 kHz)"); did.push_back ("air " + sign (airDb) + " dB"); }
    std::string s = "The voice's tone, next to an average voice: low end " + sign (boomExcessDb) + " dB, low mids " + sign (boxExcessDb)
                  + " dB (" + std::to_string ((int) boxHz) + " Hz), presence " + sign (presenceExcessDb) + " dB, air " + sign (airExcessDb) + " dB";
    if (did.empty()) return s + ": balanced, Voice Tone and Voice Presence left flat";
    s += ": " + text::join (found, ", ") + " \xe2\x86\x92 " + text::join (did, ", ")
       + " (cuts in Voice Tone, before the compressor; boosts in Voice Presence, after it)";
    if (boostsLimited) s += " (boosts kept small: the noise reduction couldn't take off what more would add to the background)";
    else if (presenceDb > 0 || airDb > 0) s += " (the noise reduction takes off what the boosts add to the background)";
    return s;
}

bool applyRoomTuning (Effect& fx, const RoomTuning& t)
{
    if (! t.found) return false;
    auto index = [&] (const char* name) { for (size_t i = 0; i < fx.params().size(); ++i) if (fx.params()[i].name == name) return (int) i; return -1; };
    if (fx.name() == "High-pass")
    {
        // only ever raised: the step's own setting (a preset's 80 Hz rumble filter) is the floor
        if (t.highPassHz <= fx.get (index ("Frequency"))) return false;
        fx.set (index ("Frequency"), t.highPassHz);
        fx.set (index ("Slope"), std::max (fx.get (index ("Slope")), (float) t.highPassSlope));
        return true;
    }
    if (fx.name() == "Parametric EQ")
    {
        size_t next = 0;
        for (auto [f, g, q] : { std::tuple { "Mid 1", "Mid 1 gain", "Mid 1 Q" }, { "Mid 2", "Mid 2 gain", "Mid 2 Q" } })
        {
            // a band of the analysis' own (a cut) or a flat one; one boosted by a preset stays
            if (fx.get (index (g)) > 0.0f) continue;
            if (next < t.cuts.size())
            {
                fx.set (index (f), t.cuts[next].hz);
                fx.set (index (g), t.cuts[next].db);
                fx.set (index (q), t.cuts[next].q);
                ++next;
            }
            else fx.set (index (g), 0.0f);
        }
        return next > 0;   // (no cuts: not "tuned")
    }
    if (fx.name() == voiceToneName && t.tone.measured)   // the cuts (1.2.3)
    {
        fx.set (index ("Low gain"), t.tone.boomDb);
        if (t.tone.boxHz > 0) fx.set (index ("Mid 1"), t.tone.boxHz);
        fx.set (index ("Mid 1 gain"), t.tone.boxDb);
        return t.tone.boomDb != 0 || t.tone.boxDb != 0;
    }
    if (fx.name() == voicePresenceName && t.tone.measured)   // the boosts
    {
        fx.set (index ("Mid 2 gain"), t.tone.presenceDb);
        fx.set (index ("High gain"), t.tone.airDb);
        return t.tone.presenceDb != 0 || t.tone.airDb != 0;
    }
    if (fx.name() == "Compressor" && t.compressorThresholdDb != 0.0f) { fx.set (index ("Threshold"), t.compressorThresholdDb); return true; }
    if (fx.name() == "De-esser" && t.deEsserThresholdDb != 0.0f) { fx.set (index ("Threshold"), t.deEsserThresholdDb); return true; }
    if (fx.name() == "Noise Reduction" && t.noiseReductionDb > 0.0f)
    {
        fx.set (index ("Reduction"), t.noiseReductionDb);   // exactly: a quiet room gets less (fewer artefacts)
        return true;
    }
    return false;
}

std::string RoomTuning::shortText() const
{
    if (! found) return summary;
    return "Room " + std::to_string ((int) std::lround (roomDb)) + " dB, voice from " + std::to_string ((int) std::lround (voiceLowHz))
           + " Hz, " + (cuts.empty() ? std::string ("no cuts") : std::to_string ((int) cuts.size()) + (cuts.size() == 1 ? " cut" : " cuts"))
           + (noiseReductionDb > 0 ? ", noise reduction " + std::to_string ((int) std::lround (noiseReductionDb)) + " dB" : std::string());
}

namespace
{
// The level (dB) of the slices, all channels mixed; at `hz` only (a narrow band, Goertzel) when hz > 0
float sliceLevel (const Buffer& b, const std::vector<int>& slices, double rate, double hz)
{
    double sum = 0.0;
    std::int64_t count = 0;
    const int chans = b.numChannels();
    for (int pos : slices)
    {
        if (pos + fftSize > b.numFrames()) continue;
        double re = 0, im = 0, power = 0;
        for (int i = 0; i < fftSize; ++i)
        {
            float x = 0.0f;
            for (int c = 0; c < chans; ++c) x += b.sampleAt (c, pos + i);
            x /= (float) chans;
            if (hz > 0)
            {
                const double w = 2.0 * wuv::pi * hz * (pos + i) / rate;
                const double win = 0.5 - 0.5 * std::cos (2.0 * wuv::pi * i / (fftSize - 1));
                re += x * win * std::cos (w);
                im += x * win * std::sin (w);
            }
            else power += (double) x * x;
        }
        // Hann-windowed: a sine of amplitude A gives |X| = A N / 4, so its RMS^2 (A^2 / 2) = 8 |X|^2 / N^2
        if (hz > 0) { sum += 8.0 * (re * re + im * im) / ((double) fftSize * fftSize); ++count; }
        else { sum += power; count += fftSize; }
    }
    if (count == 0) return -200.0f;
    return toDb (sum / (double) count);   // RMS, dB (a tone: its own RMS)
}

std::string db (float v) { return std::to_string ((int) std::lround (v)) + " dB"; }
} // namespace

RoomInfluence measureRoomInfluence (const Buffer& before, const Buffer& after, double rate, const RoomTuning& t)
{
    RoomInfluence r;
    if (! t.found) return r;
    r.roomBefore = sliceLevel (before, t.roomSlices, rate, 0);
    r.roomAfter = sliceLevel (after, t.roomSlices, rate, 0);
    r.voiceBefore = sliceLevel (before, t.voiceSlices, rate, 0);
    r.voiceAfter = sliceLevel (after, t.voiceSlices, rate, 0);
    std::vector<float> freqs;
    if (t.humHz > 0) freqs.push_back (t.humHz);
    for (const auto& c : t.cuts)
        if (std::find_if (freqs.begin(), freqs.end(), [&] (float f) { return std::abs (f - c.hz) < 10.0f; }) == freqs.end()) freqs.push_back (c.hz);
    for (float f : freqs)
        r.tones.push_back ({ f, sliceLevel (before, t.roomSlices, rate, f), sliceLevel (after, t.roomSlices, rate, f) });
    return r;
}

std::string RoomInfluence::text() const
{
    std::string s;
    s << "Room tone in the pauses: " << db (roomBefore) << arrow() << db (roomAfter) << " (" << text::fixed (roomAfter - roomBefore, 1) << " dB)\n";
    for (const auto& t : tones)
        s << "  " << (int) std::lround (t.hz) << " Hz in the pauses: " << db (t.before) << arrow() << db (t.after) << " ("
          << text::fixed (t.after - t.before, 1) << " dB)\n";
    s << "The voice: " << text::fixed (voiceBefore, 1) << arrow() << text::fixed (voiceAfter, 1) << " dB ("
      << text::fixed (voiceAfter - voiceBefore, 1) << " dB)";
    return s;
}

std::string RoomReport::text() const
{
    if (generation == 0) return "Not run yet: press Analyse, Preview, or Apply the chain.";
    std::string s = tuning.summary;
    if (tuning.found)
    {
        s << "\n\nWhat the high-pass and EQ did (same pauses and voice, before" + arrow() + "after them; the noise reduction comes later):\n";
        s << (measured ? influence.text() : std::string ("(measured when the chain is applied)"));
    }
    return s;
}

namespace
{
class RoomToneStep : public Effect
{
public:
    RoomToneStep() : Effect ("Room Tone Analysis", {
        { "Highest high-pass", "Hz", 80, 300, 200, 0, {}, 0 },
        { "Room peaks to cut", "", 0, 2, 2, 0, {}, 0 },
        { "Deepest cut", "dB", 3, 18, 12, 0, {}, 0 },
        // (1.0.15) where the chain takes the voice (RMS): the noise reduction is set to keep the room under the floor
        // there - a loud chain ("Max") needs more of it than the podcast level -20
        { "Level after the chain", "dB", -30, -6, -20, 0, {}, 0 } }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (fx::Buffer&) override {}
    bool renderWhole (const fx::Buffer& in, double, fx::Buffer& out, bool) const override { out = in; return true; }
    std::string summary() const override
    {
        const auto r = get();
        return r.generation == 0 ? std::string ("Sets the steps after it from your recording: press Analyse") : r.tuning.shortText();
    }
    std::string note() const override
    {
        return "Listens to the pauses (the room tone) and the voice, then sets the High-pass, Parametric EQ, Noise Reduction, Compressor and De-esser after it (the first of each).\n" + get().text();
    }
    void copyStateFrom (const Effect& o) override
    {
        if (auto* r = dynamic_cast<const RoomToneStep*> (&o)) shared = r->shared;   // the copy reports to the same place
    }
    struct Shared { std::mutex m; RoomReport report; };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    RoomReport get() const { std::lock_guard<std::mutex> l (shared->m); return shared->report; }
};
} // namespace

namespace
{
// A Parametric EQ under its own name, so a chain's analysis finds it (and only it) to set the voice's tone
class VoiceToneStep : public Effect
{
public:
    explicit VoiceToneStep (const char* name = voiceToneName) : Effect (name, specs()) {}
    static std::vector<fx::ParamSpec> specs()
    {
        auto p = fx::createBuiltIn ("Parametric EQ")->params();
        p[0].def = 160;   // low shelf: boom
        p[2].def = 300;   // Mid 1: boxiness (the analysis moves it to the bump)
        p[4].def = 1.4f;
        p[5].def = 3200;  // Mid 2: presence
        p[7].def = 0.8f;
        p[8].def = 7000;  // high shelf: air
        return p;
    }
    void prepare (double r, int ch, int max) override { sync(); eq->prepare (r, ch, max); }
    void reset() override { eq->reset(); }
    void process (fx::Buffer& b) override { sync(); eq->process (b); }
    double magnitudeAt (double f, double r) const override { sync(); return eq->magnitudeAt (f, r); }
    std::string summary() const override
    {
        sync();
        const auto s = eq->summary();
        return s.empty() ? std::string ("flat (Room Tone Analysis sets it)") : s;
    }
    std::string note() const override
    {
        return name() == voicePresenceName
            ? "Gives a dull voice presence (Mid 2) and air (high shelf), after the compressor. A Room Tone Analysis before it "
              "sets it from your recording - only as far as the noise reduction can keep the background where it was."
            : "Takes boom (low shelf) and boxiness (Mid 1) off the voice, before the compressor. A Room Tone Analysis before it "
              "sets it from your recording.";
    }
private:
    std::unique_ptr<Effect> eq = fx::createBuiltIn ("Parametric EQ");
    void sync() const { for (int i = 0; i < (int) params().size(); ++i) if (eq->get (i) != get (i)) eq->set (i, get (i)); }
};
} // namespace

std::unique_ptr<Effect> createVoiceToneEffect() { return std::make_unique<VoiceToneStep>(); }
std::unique_ptr<Effect> createVoicePresenceEffect() { return std::make_unique<VoiceToneStep> (voicePresenceName); }

std::array<std::string, 2> voiceToneParts (const Effect& fx)
{
    auto db = [] (float v) { return (v > 0 ? "+" : "") + text::fixed (v, 1) + " dB"; };
    auto hz = [] (float v) { return v >= 1000 ? text::fixed (v / 1000.0f, 1) + " kHz" : std::to_string ((int) std::lround (v)) + " Hz"; };
    std::vector<std::string> low, high;
    if (std::abs (fx.get (1)) >= 0.05f) low.push_back ("low shelf " + hz (fx.get (0)) + " " + db (fx.get (1)));
    if (std::abs (fx.get (3)) >= 0.05f) low.push_back (hz (fx.get (2)) + " " + db (fx.get (3)) + " (Q " + text::fixed (fx.get (4), 1) + ")");
    if (std::abs (fx.get (6)) >= 0.05f) high.push_back (hz (fx.get (5)) + " " + db (fx.get (6)) + " (Q " + text::fixed (fx.get (7), 1) + ")");
    if (std::abs (fx.get (9)) >= 0.05f) high.push_back ("high shelf " + hz (fx.get (8)) + " " + db (fx.get (9)));
    return { low.empty() ? std::string ("none") : text::join (low, ", "), high.empty() ? std::string ("none") : text::join (high, ", ") };
}

std::unique_ptr<Effect> createRoomToneEffect() { return std::make_unique<RoomToneStep>(); }

RoomToneOptions roomToneOptionsOf (const Effect& fx)
{
    RoomToneOptions o;
    if (fx.params().size() >= 3)
    {
        o.maxHighPassHz = fx.get (0);
        o.maxCuts = (int) std::lround (fx.get (1));
        o.maxCutDb = fx.get (2);
    }
    if (fx.params().size() >= 4) o.levelTargetDb = fx.get (3);
    return o;
}

void setLastRoomTuning (const Effect& fx, const RoomTuning& t)
{
    if (auto* r = dynamic_cast<const RoomToneStep*> (&fx))
    {
        std::lock_guard<std::mutex> l (r->shared->m);
        auto& rep = r->shared->report;
        ++rep.generation;
        rep.tuning = t;
        rep.tuning.roomSlices.clear();    // (not needed after: keep the report small)
        rep.tuning.voiceSlices.clear();
        rep.measured = false;
    }
}

void setRoomInfluence (const Effect& fx, const RoomInfluence& i)
{
    if (auto* r = dynamic_cast<const RoomToneStep*> (&fx)) { std::lock_guard<std::mutex> l (r->shared->m); r->shared->report.influence = i; r->shared->report.measured = true; }
}

RoomReport roomReportOf (const Effect& fx)
{
    if (auto* r = dynamic_cast<const RoomToneStep*> (&fx)) return r->get();
    return {};
}
} // namespace wuv
