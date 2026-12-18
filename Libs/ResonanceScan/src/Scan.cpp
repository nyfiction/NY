// ResonanceScan: see include/ResonanceScan/Scan.h
#include "ResonanceScan/Scan.h"
#include <signalsmith-linear/fft.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace rs
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr int shortHistory = 24;     // short spectra kept for the ringing (24 x 21 ms)
constexpr int lateFrom = 10, lateTo = 14;   // the "late" spectrum: the mean of 10..14 hops (~210-300 ms) after a hit's loudest
constexpr float excitedDb = 3.0f;
// recognising a drum (Source::general; see Impl::recognised)
constexpr int recogniseFalls = 4;
constexpr double drumPeakDb = 9.0;   // (1.5.0) a drum peak this strong is no note either
constexpr double drumRingDb = 8.0;   // (1.2.0; 1.5.0: 8, was 12) a drum ring this strong is no note
constexpr double kickRingDb = 6.0;   // (1.8.0) on a kick: 6
// (1.9.0, the owner: a singer's "boom poom" with its B and P pops was taken for a snare) a voice's syllables jump up and
// fall away like hits, but at its loudest each has a row of evenly spaced harmonics: a strong peak in the cepstrum
// (the spectrum of the log spectrum) at the note's period. Measured on the owner's examples: of a drum track's hits
// (every kit mic, both takes, the buses) 7-29% show one this strong; of a voice struck like a drum 48% or more
constexpr double pitchedDb = 13.0, pitchedShareFor = 0.4;
constexpr double struckScoreFor = 14.8, kickLowShare = 0.5, kickFallDb = -11.0;    // a frequency counts for a hit only if the hit raised it this much (not a held note or bleed)
constexpr double floorPower = 1.0e-9;   // -90 dB: "no sound around"

double toDb (double p) { return 10.0 * std::log10 (p + 1.0e-20); }

std::vector<double> hann (int n)
{
    std::vector<double> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / n);
    return w;
}

// A running median over a log-frequency grid (1/24 octave, `halfWidth` points each side, but never fewer than
// `minBins` analysis bins each side: at low frequencies a third of an octave is only a few bins, and a peak smeared
// over them by the window would lift its own outline), read back at any frequency
struct Outline
{
    std::vector<double> gridHz, gridDb;
    void make (const std::vector<double>& db, double binHz, double lowHz, double highHz, int halfWidth, int minBins = 12)
    {
        gridHz.clear();
        std::vector<double> raw, cell;
        for (double f = lowHz; f <= highHz; f *= std::pow (2.0, 1.0 / 24.0))
        {
            // the median level of the bins in this point's cell (a note's few loud bins don't lift it), or the level
            // between bins where cells are finer
            const double lo = f * std::pow (2.0, -1.0 / 48.0) / binHz, hi = f * std::pow (2.0, 1.0 / 48.0) / binHz;
            cell.clear();
            for (int k = (int) std::ceil (lo); k <= (int) std::floor (hi) && k < (int) db.size(); ++k) cell.push_back (db[(size_t) k]);
            double v;
            if (! cell.empty())
            {
                std::nth_element (cell.begin(), cell.begin() + (ptrdiff_t) cell.size() / 2, cell.end());
                v = cell[cell.size() / 2];
            }
            else
            {
                const double x = f / binHz;
                const int k = std::clamp ((int) x, 0, (int) db.size() - 2);
                v = db[(size_t) k] + (x - k) * (db[(size_t) k + 1] - db[(size_t) k]);
            }
            gridHz.push_back (f);
            raw.push_back (v);
        }
        gridDb.assign (raw.size(), 0.0);
        std::vector<double> window;
        for (int i = 0; i < (int) raw.size(); ++i)
        {
            window.clear();
            const double f = gridHz[(size_t) i], octaves = std::max (halfWidth / 24.0, std::log2 (1.0 + minBins * binHz / f));
            const int half = (int) std::ceil (octaves * 24.0);
            for (int j = std::max (0, i - half); j <= std::min ((int) raw.size() - 1, i + half); ++j) window.push_back (raw[(size_t) j]);
            std::nth_element (window.begin(), window.begin() + (ptrdiff_t) window.size() / 2, window.end());
            gridDb[(size_t) i] = window[window.size() / 2];
        }
    }
    double at (double hz) const
    {
        if (gridHz.empty()) return -200.0;
        if (hz <= gridHz.front()) return gridDb.front();
        if (hz >= gridHz.back()) return gridDb.back();
        const double x = std::log2 (hz / gridHz.front()) * 24.0;
        const int i = std::min ((int) x, (int) gridHz.size() - 2);
        return gridDb[(size_t) i] + (x - i) * (gridDb[(size_t) i + 1] - gridDb[(size_t) i]);
    }
};

// One windowed FFT over the newest `size` samples of a ring, as power per bin (a full-scale sine = 1)
struct Analyser
{
    int size = 0, hop = 0, bins = 0;
    std::vector<double> window;
    std::vector<std::complex<double>> in, out;
    std::unique_ptr<signalsmith::linear::Pow2FFT<double>> fft;
    void make (int n, int hopSize)
    {
        size = n; hop = hopSize; bins = n / 2 + 1;
        window = hann (n);
        in.assign ((size_t) n, {});
        out.assign ((size_t) n, {});
        fft = std::make_unique<signalsmith::linear::Pow2FFT<double>> ((size_t) n);
    }
    void power (const std::vector<double>& ring, int newest, double* p)   // newest: the index after the newest sample
    {
        const int r = (int) ring.size();
        for (int i = 0; i < size; ++i)
        {
            int j = newest - size + i;
            j = ((j % r) + r) % r;
            in[(size_t) i] = { ring[(size_t) j] * window[(size_t) i], 0.0 };
        }
        fft->fft (in.data(), out.data());
        const double norm = 16.0 / ((double) size * size);
        for (int k = 0; k < bins; ++k) p[k] = std::norm (out[(size_t) k]) * norm;
    }
};
} // namespace

const char* kindName (Kind k)
{
    switch (k)
    {
        case Kind::boom: return "Boom";
        case Kind::mud: return "Mud";
        case Kind::boxy: return "Boxy";
        case Kind::honk: return "Honk";
        case Kind::harsh: return "Harsh";
        case Kind::whistle: return "Whistle";
        case Kind::ring: return "Ring";
    }
    return "";
}

const char* sourceName (Source s)
{
    switch (s)
    {
        case Source::general: return "General";
        case Source::voice: return "Voice";
        case Source::acousticGuitar: return "Acoustic guitar";
        case Source::snareTom: return "Snare / Tom";
        case Source::kick: return "Kick";
        case Source::bass: return "Bass";
        case Source::mix: return "Mix / Room";
    }
    return "";
}

Settings settingsFor (Source s)
{
    Settings t;
    t.source = s;
    switch (s)
    {
        case Source::general: t.lowHz = 40; t.highHz = 16000; t.maxCutDb = 12; break;
        case Source::voice: t.lowHz = 80; t.highHz = 12000; t.maxCutDb = 9; break;
        case Source::acousticGuitar: t.lowHz = 60; t.highHz = 10000; t.maxCutDb = 10; break;
        case Source::snareTom: t.lowHz = 60; t.highHz = 10000; t.maxCutDb = 15; t.ringWeight = 1.5f; t.ringHighHz = 2500; break;
        case Source::kick: t.lowHz = 30; t.highHz = 8000; t.maxCutDb = 15; t.ringWeight = 1.25f; t.ringHighHz = 1500; break;
        case Source::bass: t.lowHz = 30; t.highHz = 4000; t.maxCutDb = 9; break;
        case Source::mix: t.lowHz = 30; t.highHz = 16000; t.maxCutDb = 6; t.sensitivity = 0.8f; t.ringHighHz = 2000; break;
    }
    return t;
}

struct Scanner::Impl
{
    Settings settings;
    double rate = 48000.0;
    std::vector<double> ring;          // the newest input (mono)
    int at = 0;                        // where the next sample goes
    std::int64_t total = 0;
    int sinceLong = 0, sinceShort = 0;
    Analyser longFft, shortFft;
    // (1.9.0) each short spectrum's harmonic row: how far its cepstrum's peak (a period of 2.5-14 ms: 70-400 Hz) stands
    // over the cepstrum around it (dB)
    std::unique_ptr<signalsmith::linear::Pow2FFT<double>> cepFft;
    std::vector<std::complex<double>> cepIn, cepOut;
    std::array<float, shortHistory> harmonicDb {};
    int pitchedFalls = 0;
    double longBinHz = 1, shortBinHz = 1;
    int lowBin = 0, highBin = 0, shortLow = 0, shortHigh = 0;

    // the long spectra: average, persistence
    std::vector<double> power, sum, prefix;
    std::vector<float> persist, persistFrom;
    int soundFrames = 0;
    // the short spectra: hits and what is left after them
    std::vector<double> shortPower;
    std::vector<float> history;        // shortHistory x shortBins, dB
    std::array<double, shortHistory> energy {};
    int shortFrame = 0;
    int pendingPeak = -1;              // the short frame of a hit's loudest moment, waiting for its late frame
    std::vector<double> ringSum;
    std::vector<float> hitDecay, sorted;   // (one hit's decays; made in start())
    std::vector<int> hitBin;
    std::vector<int> ringCount;
    std::vector<double> lateSum;       // (1.6.1) every frequency's level late in each clean hit (power, summed): the tail as heard
    int hitCount = 0;
    // what the sound is (Source::general: detected()): every hit, and where each clean hit's energy is
    int onsetCount = 0;
    // how fast the whole sound falls after each hit (~100 ms on): a drum's falls 10-20 dB, a note's a few
    int fallFrom = -1, fallCount = 0, fastFalls = 0;
    double fallSum = 0.0, riseSum = 0.0, fallLow = 0.0, fallAll = 0.0;
    int bigRises = 0;

    void start (double r, const Settings& s)
    {
        settings = s;
        if (! s.keepRange)
        {
            const auto d = settingsFor (s.source);
            settings.lowHz = d.lowHz; settings.highHz = d.highHz;
        }
        rate = r;
        int n = 16384;
        while (rate / n > 3.5) n *= 2;               // ~3 Hz apart at any rate
        longFft.make (n, n / 8);
        shortFft.make (n / 4, n / 16);                 // ~85 ms, a new one every ~21 ms
        cepFft = std::make_unique<signalsmith::linear::Pow2FFT<double>> ((size_t) shortFft.size);
        cepIn.assign ((size_t) shortFft.size, {});
        cepOut.assign ((size_t) shortFft.size, {});
        harmonicDb.fill (0.0f);
        pitchedFalls = 0;
        longBinHz = rate / n;
        shortBinHz = rate / (n / 4);
        const double top = std::min ((double) settings.highHz, rate * 0.45);
        lowBin = std::max (2, (int) std::floor (settings.lowHz / longBinHz));
        highBin = std::min (longFft.bins - 2, (int) std::ceil (top / longBinHz));
        shortLow = std::max (1, (int) std::floor (settings.lowHz / shortBinHz));
        shortHigh = std::min (shortFft.bins - 2, (int) std::ceil (top / shortBinHz));
        ring.assign ((size_t) n, 0.0);
        at = 0; total = 0; sinceLong = 0; sinceShort = 0;
        power.assign ((size_t) longFft.bins, 0.0);
        sum.assign ((size_t) longFft.bins, 0.0);
        prefix.assign ((size_t) longFft.bins + 1, 0.0);
        persist.assign ((size_t) longFft.bins, 0.0f);
        persistFrom.assign ((size_t) longFft.bins, 0.0f);
        soundFrames = 0;
        shortPower.assign ((size_t) shortFft.bins, 0.0);
        history.assign ((size_t) shortHistory * (size_t) shortFft.bins, -200.0f);
        energy.fill (0.0);
        shortFrame = 0;
        pendingPeak = -1;
        ringSum.assign ((size_t) shortFft.bins, 0.0);
        hitDecay.assign ((size_t) shortFft.bins, 0.0f); sorted.assign ((size_t) shortFft.bins, 0.0f); hitBin.assign ((size_t) shortFft.bins, 0);
        ringCount.assign ((size_t) shortFft.bins, 0);
        lateSum.assign ((size_t) shortFft.bins, 0.0);
        hitCount = 0;
        onsetCount = 0;
        fallFrom = -1; fallCount = 0; fastFalls = 0; fallSum = 0.0; riseSum = 0.0; bigRises = 0; fallLow = 0.0; fallAll = 0.0;
        pitchedFalls = 0;
    }

    void add (const float* const* ch, int channels, int frames)
    {
        if (ring.empty() || channels <= 0) return;
        const int r = (int) ring.size();
        for (int i = 0; i < frames; ++i)
        {
            double m = 0.0;
            for (int c = 0; c < channels; ++c) m += ch[c][i];
            ring[(size_t) at] = m / channels;
            at = at + 1 == r ? 0 : at + 1;
            ++total;
            if (++sinceShort >= shortFft.hop) { sinceShort = 0; if (total >= shortFft.size) shortStep(); }
            if (++sinceLong >= longFft.hop) { sinceLong = 0; if (total >= longFft.size) longStep(); }
        }
    }

    void longStep()
    {
        longFft.power (ring, at, power.data());
        double e = 0.0;
        for (int k = lowBin; k <= highBin; ++k) e += power[(size_t) k];
        if (e < floorPower * (highBin - lowBin + 1) * 1.0e-2) return;   // silence: not counted
        ++soundFrames;
        for (int k = 0; k < longFft.bins; ++k) sum[(size_t) k] += power[(size_t) k];
        // persistence: in this moment, does each frequency stand out of its neighbours (3 dB over a quarter of an
        // octave each side, the peak's own bins left out)? Averaged in dB, so a loud note nearby doesn't hide it.
        // Counted only where there was sound around it.
        for (int k = 0; k < longFft.bins; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + toDb (power[(size_t) k]);
        auto mean = [&] (int a, int b) { a = std::max (a, 0); b = std::min (b, longFft.bins - 1); return b >= a ? (prefix[(size_t) b + 1] - prefix[(size_t) a]) / (b - a + 1) : 0.0; };
        for (int k = lowBin; k <= highBin; ++k)
        {
            const int own = std::max (3, (int) (k * 0.03)), lo = std::min ((int) (k * 0.841), k - own - 6), hi = std::max ((int) (k * 1.189) + 1, k + own + 6);
            const double around = 0.5 * (mean (lo, k - own) + mean (k + own, hi));
            if (around < toDb (floorPower)) continue;
            persistFrom[(size_t) k] += 1.0f;
            if (mean (k - 1, k + 1) > around + 3.0) persist[(size_t) k] += 1.0f;
        }
    }

    // (1.9.0) the harmonic row of the short spectrum just made (shortPower)
    double harmonicRow()
    {
        const int N = shortFft.size, B = shortFft.bins;
        for (int k = 0; k < B; ++k)
        {
            const double v = std::log (shortPower[(size_t) k] + 1.0e-14);
            cepIn[(size_t) k] = { v, 0.0 };
            if (k > 0 && k < N - k) cepIn[(size_t) (N - k)] = { v, 0.0 };
        }
        cepFft->fft (cepIn.data(), cepOut.data());
        const int lo = std::max (2, (int) (rate / 400.0)), hi = std::min (N / 2 - 1, (int) (rate / 70.0));
        // a straight line through the cepstrum over that range (least squares); the peak over the line at the peak
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int best = lo;
        for (int q = lo; q < hi; ++q)
        {
            const double y = std::abs (cepOut[(size_t) q].real());
            sx += q; sy += y; sxx += (double) q * q; sxy += q * y;
            if (y > std::abs (cepOut[(size_t) best].real())) best = q;
        }
        const double m = hi - lo, slope = (m * sxy - sx * sy) / std::max (1.0e-30, m * sxx - sx * sx), cut = (sy - slope * sx) / m;
        const double base = cut + slope * best;
        return base > 0.0 ? 20.0 * std::log10 (std::abs (cepOut[(size_t) best].real()) / base) : 0.0;
    }

    void shortStep()
    {
        const int B = shortFft.bins;
        shortFft.power (ring, at, shortPower.data());
        double e = 0.0;
        for (int k = shortLow; k <= shortHigh; ++k) e += shortPower[(size_t) k];
        const int slot = shortFrame % shortHistory;
        float* h = &history[(size_t) slot * (size_t) B];
        // (each bin with its two neighbours: one bin's level varies by several dB from moment to moment)
        for (int k = 0; k < B; ++k)
            h[k] = (float) toDb ((shortPower[(size_t) std::max (0, k - 1)] + shortPower[(size_t) k] + shortPower[(size_t) std::min (B - 1, k + 1)]) / 3.0);
        energy[(size_t) slot] = e;
        harmonicDb[(size_t) slot] = (float) harmonicRow();
        // a hit: the sound jumps 9 dB over the quietest of the last three moments
        bool hit = false;
        if (shortFrame >= 3)
        {
            double before = 1.0e300;
            for (int j = 1; j <= 3; ++j) before = std::min (before, energy[(size_t) ((shortFrame - j) % shortHistory)]);
            hit = e > 8.0 * before && e > floorPower * (shortHigh - shortLow + 1);
        }
        // the fall: from a hit's loudest moment (within two frames of it) to the mean of 4..6 frames (~85-130 ms) on
        if (hit && (fallFrom < 0 || shortFrame - fallFrom > 2)) fallFrom = shortFrame;
        else if (fallFrom >= 0 && shortFrame - fallFrom <= 2 && e > energy[(size_t) (fallFrom % shortHistory)]) fallFrom = shortFrame;
        if (fallFrom >= 0 && shortFrame - fallFrom == 6)
        {
            const double peak = energy[(size_t) (fallFrom % shortHistory)];
            double late = 0.0;
            for (int j = 4; j <= 6; ++j) late += energy[(size_t) ((fallFrom + j) % shortHistory)];
            const double fall = std::max (-40.0, toDb (late / 3.0) - toDb (peak));
            fallSum += fall; ++fallCount;
            // and how far it rose: over the quietest of the three frames before
            double before = 1.0e300;
            for (int j = 1; j <= 3; ++j) before = std::min (before, energy[(size_t) ((fallFrom - j + 4 * shortHistory) % shortHistory)]);
            const double rise = std::min (60.0, toDb (peak) - toDb (before));
            riseSum += rise;
            if (rise >= 20.0) ++bigRises;
            // where the hit's energy is: a kick's mostly under 120 Hz
            {
                const float* pk = &history[(size_t) (fallFrom % shortHistory) * (size_t) B];
                double low = 0.0, all = 1.0e-30;
                for (int k = shortLow; k <= shortHigh; ++k)
                {
                    const double w = std::pow (10.0, pk[k] / 10.0);
                    all += w;
                    if (k * shortBinHz < 120.0) low += w;
                }
                fallLow += low; fallAll += all;   // (summed: the loud hits, the mic's own drum, count most)
            }
            if (fall <= -10.0) ++fastFalls;
            if (harmonicDb[(size_t) (fallFrom % shortHistory)] >= pitchedDb) ++pitchedFalls;
            fallFrom = -1;
        }
        if (hit)
        {
            if (pendingPeak < 0 || shortFrame - pendingPeak > 2) { pendingPeak = shortFrame; ++onsetCount; }   // a new hit (a tail cut short is dropped)
        }
        else if (pendingPeak >= 0 && shortFrame - pendingPeak <= 2 && e > energy[(size_t) (pendingPeak % shortHistory)])
            pendingPeak = shortFrame;                                                       // its loudest moment
        if (pendingPeak >= 0 && shortFrame - pendingPeak == lateTo)
        {
            auto frame = [&] (int f) { return &history[(size_t) (((f % shortHistory) + shortHistory) % shortHistory) * (size_t) B]; };
            const float* p = frame (pendingPeak);
            float top = -200.0f;
            for (int k = shortLow; k <= shortHigh; ++k) top = std::max (top, p[k]);
            // what is left of each frequency the hit struck (well over the quietest of the moments just before: struck,
            // not held), ~260 ms later (the mean of five moments)
            int struck = 0;
            if (pendingPeak >= 4)
                for (int k = shortLow; k <= shortHigh; ++k)
                {
                    float before = 1.0e9f;
                    for (int j = 2; j <= 4; ++j) before = std::min (before, frame (pendingPeak - j)[k]);
                    if (p[k] < top - 50.0f || p[k] - before < excitedDb) continue;
                    double late = 0.0;
                    for (int j = lateFrom; j <= lateTo; ++j) late += std::pow (10.0, frame (pendingPeak + j)[k] / 10.0);
                    hitDecay[(size_t) struck] = std::max (-80.0f, (float) toDb (late / (lateTo - lateFrom + 1)) - p[k]);
                    hitBin[(size_t) struck++] = k;
                }
            // a clean hit: most of what it struck has fallen 10 dB by then (a drum; a voice's syllable or a strummed
            // chord goes on sounding, and what is left of it is the music, not a ring). A ring is the few that stay.
            if (struck >= 8)
            {
                std::copy (hitDecay.begin(), hitDecay.begin() + struck, sorted.begin());
                std::nth_element (sorted.begin(), sorted.begin() + struck / 2, sorted.begin() + struck);
                if (sorted[(size_t) struck / 2] <= -10.0f)
                {
                    for (int i = 0; i < struck; ++i) { ringSum[(size_t) hitBin[(size_t) i]] += hitDecay[(size_t) i]; ++ringCount[(size_t) hitBin[(size_t) i]]; }
                    for (int k = shortLow; k <= shortHigh; ++k)
                        for (int j = lateFrom; j <= lateTo; ++j) lateSum[(size_t) k] += std::pow (10.0, frame (pendingPeak + j)[k] / 10.0);
                    ++hitCount;
                }
            }
            pendingPeak = -1;
        }
        ++shortFrame;
    }

    // ------------------------------------------------------------------------------------------------ the proposal
    struct Analysis
    {
        std::vector<double> db, prominence, decay, ringExcess, lateDb;
        Outline outline, decayOutline;
    };
    // ------------------------------------------------------------------------------------------------ what it is
    // Under Source::general the sound says what it is (the owner, 2026-12-16): a drum or a percussion part (hits that
    // mostly die away: a snare, a tom, a kick, a percussion bus) is proposed for as that source is, everything else
    // as General.
    Recognition recognised() const
    {
        Recognition r;
        const double seconds = soundFrames * (double) longFft.hop / rate;
        r.onsets = onsetCount;
        r.cleanHits = hitCount;
        r.hitsPerSecond = seconds > 0.0 ? hitCount / seconds : 0.0;
        r.cleanShare = onsetCount > 0 ? (double) hitCount / onsetCount : 0.0;
        r.falls = fallCount;
        r.meanFallDb = fallCount > 0 ? fallSum / fallCount : 0.0;
        r.fastFallShare = fallCount > 0 ? (double) fastFalls / fallCount : 0.0;
        r.fallsPerSecond = seconds > 0.0 ? fallCount / seconds : 0.0;
        r.meanRiseDb = fallCount > 0 ? riseSum / fallCount : 0.0;
        r.bigRiseShare = fallCount > 0 ? (double) bigRises / fallCount : 0.0;
        r.lowShare = fallAll > 0.0 ? fallLow / fallAll : 0.0;
        r.pitchedShare = fallCount > 0 ? (double) pitchedFalls / fallCount : 0.0;
        // struck: the sound jumps up and falls away fast, over and over (measured 2026-12-16 on the owner's kit, both
        // takes, and the Ox-tuning tracks: every drum mic and drum bus scores 15.2 or more, every voice, guitar, bass,
        // synth, piano and mix 14.3 or less, a lead vocal's phrases the closest). The fall counts most: a stick's
        // attack and a synth's both jump; only the drum drops 10-20 dB within ~100 ms
        r.struckScore = -1.5 * r.meanFallDb + 0.25 * r.meanRiseDb;
        r.source = Source::general;
        if (r.falls >= recogniseFalls && r.struckScore >= struckScoreFor && r.pitchedShare < pitchedShareFor)
            // a kick: most of its loud hits' energy under 120 Hz, and falling fast (a floor tom's mic hears the kick
            // loudly too, but its own hits ring on)
            r.source = r.lowShare >= kickLowShare && r.meanFallDb <= kickFallDb ? Source::kick : Source::snareTom;
        return r;
    }
    // what the proposal goes by: the settings, or, under General, those of the source it was recognised as (with
    // the user's sensitivity and limits)
    Settings effective() const
    {
        if (settings.source != Source::general) return settings;
        const Source found = recognised().source;
        if (found == Source::general) return settings;
        Settings t = settingsFor (found);
        t.sensitivity *= settings.sensitivity / settingsFor (Source::general).sensitivity;
        t.maxFindings = settings.maxFindings;
        t.minStandOutDb = settings.minStandOutDb; t.minPersistence = settings.minPersistence; t.minRingDb = settings.minRingDb;
        t.lowHz = std::max (t.lowHz, settings.lowHz); t.highHz = std::min (t.highHz, settings.highHz);
        return t;
    }

    Analysis analyse() const
    {
        const Settings use = effective();
        Analysis a;
        const int B = longFft.bins;
        a.db.assign ((size_t) B, -200.0);
        if (soundFrames > 0) for (int k = 0; k < B; ++k) a.db[(size_t) k] = toDb (sum[(size_t) k] / soundFrames);
        a.outline.make (a.db, longBinHz, 15.0, rate * 0.47, 8);
        a.prominence.assign ((size_t) B, 0.0);
        for (int k = 1; k < B; ++k) a.prominence[(size_t) k] = a.db[(size_t) k] - a.outline.at (k * longBinHz);
        // ringing: how much each frequency keeps after a hit, against the outline of that over its neighbours
        const int S = shortFft.bins;
        a.decay.assign ((size_t) S, -80.0);
        bool anyRing = false;
        for (int k = 0; k < S; ++k)
            if (ringCount[(size_t) k] > 0) { a.decay[(size_t) k] = ringSum[(size_t) k] / ringCount[(size_t) k]; anyRing = true; }
        a.ringExcess.assign ((size_t) S, 0.0);
        a.lateDb.assign ((size_t) S, -300.0);
        for (int k = 0; k < S; ++k)
            if (hitCount > 0 && lateSum[(size_t) k] > 0.0) a.lateDb[(size_t) k] = 10.0 * std::log10 (lateSum[(size_t) k] / hitCount);
        if (anyRing && hitCount >= 3)
        {
            a.decayOutline.make (a.decay, shortBinHz, std::max (15.0, (double) use.lowHz), std::min (rate * 0.47, (double) use.highHz), 8);
            const int ringTop = std::min (shortHigh, (int) (use.ringHighHz / shortBinHz));
            for (int k = shortLow; k <= ringTop; ++k)
                if (ringCount[(size_t) k] * 4 >= hitCount)
                    a.ringExcess[(size_t) k] = a.decay[(size_t) k] - a.decayOutline.at (k * shortBinHz);
        }
        return a;
    }

    double persistenceAt (int k) const
    {
        double best = 0.0;
        for (int j = std::max (0, k - 1); j <= std::min (longFft.bins - 1, k + 1); ++j)
            if (persistFrom[(size_t) j] > 0) best = std::max (best, (double) persist[(size_t) j] / persistFrom[(size_t) j]);
        return best;
    }
    double ringAt (const Analysis& a, double hz) const
    {
        // (1.5.0) within 2.5 % (at least a bin): a very loud ringing line can leave a hole of a few bins at its centre
        // (each hit hardly rises over the last one's ring there), with the ring measured all round it
        const int k = (int) std::lround (hz / shortBinHz), w = std::max (1, (int) std::lround (hz * 0.025 / shortBinHz));
        double best = 0.0;
        for (int j = std::max (0, k - w); j <= std::min (shortFft.bins - 1, k + w); ++j) best = std::max (best, a.ringExcess[(size_t) j]);
        return best;
    }
    double prominenceNear (const Analysis& a, double hz, double within) const
    {
        const int lo = std::max (1, (int) std::floor (hz * (1 - within) / longBinHz)), hi = std::min (longFft.bins - 1, (int) std::ceil (hz * (1 + within) / longBinHz));
        double best = -100.0;
        for (int k = lo; k <= hi; ++k) best = std::max (best, a.prominence[(size_t) k]);
        return best;
    }

    // a peak's width in Hz 6 dB under its top (for telling a note's line from a resonance: at half a tall line's height
    // the window's skirts make it look wide)
    double topWidthAt (const Analysis& a, int k) const
    {
        const double level = a.db[(size_t) k] - 6.0;
        auto edge = [&] (int dir)
        {
            int j = k;
            while (j + dir > 0 && j + dir < longFft.bins && a.db[(size_t) (j + dir)] > level && std::abs (j - k) < 2000) j += dir;
            const double inside = a.db[(size_t) j], outside = a.db[(size_t) std::clamp (j + dir, 0, longFft.bins - 1)];
            const double t = inside > outside ? (inside - level) / (inside - outside) : 0.5;
            return (j + dir * std::clamp (t, 0.0, 1.0)) * longBinHz;
        };
        return std::max (longBinHz, edge (1) - edge (-1));
    }

    // a peak's width in Hz at half its height (in dB over the outline)
    double widthAt (const Analysis& a, int k) const
    {
        const double half = 0.5 * a.prominence[(size_t) k];
        auto edge = [&] (int dir)
        {
            int j = k;
            while (j + dir > 0 && j + dir < longFft.bins && a.prominence[(size_t) (j + dir)] > half && std::abs (j - k) < 2000) j += dir;
            const double inside = a.prominence[(size_t) j], outside = a.prominence[(size_t) std::clamp (j + dir, 0, longFft.bins - 1)];
            const double t = inside > outside ? (inside - half) / (inside - outside) : 0.5;
            return (j + dir * std::clamp (t, 0.0, 1.0)) * longBinHz;
        };
        return std::max (longBinHz, edge (1) - edge (-1));
    }

    std::vector<Finding> findings (std::vector<Finding>* every = nullptr) const
    {
        std::vector<Finding> out;
        if (soundFrames < 4) return out;
        const auto a = analyse();
        const Settings use = effective();
        const double sens = std::clamp ((double) use.sensitivity, 0.25, 4.0);
        // ringing is measured on few hits: the bar rises when there were few (each hit's measure varies by ~3.5 dB)
        const double needPeak = use.minStandOutDb / sens,
                     needRing = std::max ((double) use.minRingDb, hitCount > 0 ? 10.0 / std::sqrt ((double) hitCount) : 99.0) / sens;
        std::vector<Finding> candidates, considered;
        auto describe = [&] (Finding& f)
        {
            // likely a note's harmonic: a line (no wider than a steady tone looks through the window), and for some
            // fundamental f / h (h = 1..6) of at least 40 Hz at least two of the other harmonics (1..6) stand out too.
            // A resonance has a width of its own and is seldom part of a harmonic series; a held note is.
            // (a line: at half its height or 6 dB under its top narrower than f / 40 (or 4 bins) - body and room resonances are wider; harmonics up
            // to the 16th, 1.5 % apart for a string's stretch; three partners)
            f.likelyNote = false;
            // (1.2.0) on a drum, a frequency that rings on far past the hit (8 dB over the rest; 1.5.0: was 12, which missed
            // the owner's snare's ~800 Hz ring, 8-12 dB in 12 s stretches of a longer take) is the drum's own
            // ringing overtone, never a held note's harmonic (a snare's many overtones can line up like a series by
            // chance; the owner's "Snare High Overtone": its 935 Hz ring, 24 dB, was taken for a note and dropped)
            // (1.5.0) and so is a peak that stands out far in a drum's average (9 dB: the owner's snare's 857 Hz, 12.9 dB
            // nearly all the time, was taken for a note too and was what "still rings around 800 Hz")
            // (tried 2026-12-16: everything the ringing finds on a drum skips the note tests: every kit track then filled
            // all 8 bands, and weak rings pushed out the snare's 809 Hz one)
            // (1.6.0, the owner: "does a strong overtone have overtones an octave above it?") yes: a drum's strong ring
            // sounds its own harmonics (the snare's 809 Hz at 1608, 937 Hz at 1906); the note tests found exactly that
            // series and dropped them. A frequency twice or three times a strong ring's is that ring's, not a note's
            auto ringBelow = [&]
            {
                for (int h = 2; h <= 3; ++h) if (ringAt (a, f.hz / h) >= drumRingDb) return true;
                return false;
            };
            // (1.8.0, the owner: "Eeq on the kick failed finding the low ringing") a kick plays no notes: its rings 6 dB
            // over their neighbours are the drum's (the owner's kick, 20 s stretches of a song: its ~210 Hz ring stood
            // 6.5-7 dB out in 4 of 14, under the 8, and with the kick's other rings near 320 and 640 Hz it was taken
            // for a held note's second harmonic and dropped)
            const double drumRingBar = use.source == Source::kick ? kickRingDb : drumRingDb;
            const bool drumNow = (use.source == Source::snareTom || use.source == Source::kick)
                                 && (f.ringDb >= drumRingBar || f.standOutDb >= drumPeakDb || ringBelow());
            const int at = std::clamp ((int) std::lround (f.hz / longBinHz), 1, longFft.bins - 2);
            const double top = f.widthHz > 0.0f ? topWidthAt (a, at) : 1.0e9;
            const double narrowest = std::max (4.0 * longBinHz, f.hz / 40.0);   // (f / 40: a sung note's vibrato)
            const bool line = top < narrowest || (f.widthHz > 0.0f && f.widthHz < narrowest);
            for (int h = 1; h <= 16 && line && ! drumNow && ! f.likelyNote; ++h)
            {
                const double f0 = f.hz / h;
                if (f0 < 40.0) break;
                int partners = 0;
                for (int m = 1; m <= 16; ++m)
                    if (m != h && f0 * m < rate * 0.45 && prominenceNear (a, f0 * m, 0.015) >= 3.0) ++partners;
                f.likelyNote = partners >= 3;
            }
            // a held note with vibrato smears its harmonics wider than a line (up to f / 30 6 dB under the top): a
            // strong, lasting series counts then. For some f / h (h = 2..16) a neighbour in the series (h - 1 or h + 1) and at least
            // two more of its harmonics stand out 6 dB (2 % apart) and last as it does (persistence): a melody's
            // harmonics come and go, so a resonance under a melody is not taken for one of its notes
            for (int h = 2; h <= 16 && ! drumNow && ! f.likelyNote && f.persistence >= use.minPersistence && top < std::max (4.0 * longBinHz, f.hz / 30.0); ++h)
            {
                const double f0 = f.hz / h;
                if (f0 < 60.0) break;
                auto stands = [&] (int m)
                {
                    if (m < 1 || f0 * m >= rate * 0.45) return false;
                    const int lo = std::max (1, (int) std::floor (f0 * m * 0.98 / longBinHz)), hi = std::min (longFft.bins - 2, (int) std::ceil (f0 * m * 1.02 / longBinHz));
                    for (int k = lo; k <= hi; ++k)
                        if (a.prominence[(size_t) k] >= 6.0 && persistenceAt (k) >= use.minPersistence) return true;
                    return false;
                };
                if (! stands (h - 1) && ! stands (h + 1)) continue;
                int others = 0;
                for (int m = 1; m <= 16; ++m) if (m != h && stands (m)) ++others;
                f.likelyNote = others >= 3;
            }
            if (f.ringDb >= needRing && ! drumNow)
            {
                // rings that line up as harmonics of one note (for some f / h, h = 1..16, at least three of its other
                // harmonics outlast the hits too, 2 % apart): a sung or played note sustaining, not a resonance
                for (int h = 1; h <= 16 && ! f.likelyNote; ++h)
                {
                    const double f0 = f.hz / h;
                    if (f0 < 60.0) break;
                    int partners = 0;
                    for (int m = 1; m <= 16; ++m)
                    {
                        if (m == h || f0 * m > use.ringHighHz) continue;
                        const int lo3 = std::max (shortLow, (int) std::floor (f0 * m * 0.98 / shortBinHz)), hi3 = std::min (shortHigh, (int) std::ceil (f0 * m * 1.02 / shortBinHz));
                        // (a ring peak of its own there: a broad stretch that outlasts the hits, a drum's body, is no partner)
                        bool peak = false;
                        for (int j = std::max (lo3, shortLow + 2); j <= std::min (hi3, shortHigh - 2) && ! peak; ++j)
                        {
                            const double r = a.ringExcess[(size_t) j];
                            peak = r >= needRing && r >= a.ringExcess[(size_t) j - 1] && r >= a.ringExcess[(size_t) j + 1]
                                   && r - 3.0 > std::min (a.ringExcess[(size_t) j - 2], a.ringExcess[(size_t) j + 2]);
                        }
                        if (peak) ++partners;
                    }
                    f.likelyNote = partners >= 3;
                }
            }
            // a line in no series found (a harmonic too high to place, bleed, a whistle): only a real whistle, standing
            // far out and never stopping, is proposed
            f.lineOnly = line && ! f.likelyNote;
            if (f.likelyNote) f.ringDb = 0.0f;   // (a held note keeps sounding: that is the music, not a ring)
            const double ring = f.ringDb >= needRing ? f.ringDb : 0.0f;
            // (1.6.0) on a drum a peak is held to how much of the time it stands out less: between hits there is little
            // to stand out of (the owner's snare's 1026 Hz, 12 dB out, came 13th of 12 and its tail was the loudest left)
            const bool drumScore = use.source == Source::snareTom || use.source == Source::kick;
            const double held = drumScore ? 0.5 + 0.5 * f.persistence : 0.1 + 0.9 * f.persistence;
            f.score = (float) (std::min (18.0f, std::max (0.0f, f.standOutDb)) * held * (f.likelyNote ? 0.4 : 1.0)
                               + use.ringWeight * ring);
            if (ring >= 6.0 || (ring >= 4.0 && ring >= 0.5 * f.standOutDb)) f.kind = Kind::ring;
            else f.kind = f.hz < 150 ? Kind::boom : f.hz < 400 ? Kind::mud : f.hz < 900 ? Kind::boxy
                        : f.hz < 2000 ? Kind::honk : f.hz < 6000 ? Kind::harsh : Kind::whistle;
            // (1.4.0, the owner: "lower the cut by 1-3 dB more when detecting a ring / honk / mud") those cut 2 dB deeper:
            // on the owner's snare the 810 Hz ring went from 4.8 to 6.3 dB down in its tail, and with Static to 9.8
            // (1.7.0, the owner: "wider Q and slightly deeper cuts", measured on the owner's snare) on a drum every band 2 dB
            // deeper still (to 15 dB at most: settingsFor) and its Q a third wider (x 0.75): the rings' tails 13.8 dB down
            // instead of 10.7, the snare's tone moving 2.0 dB (third-octave mean) instead of 1.4; halving Q took up to 13
            // dB out of 1 kHz's third-octave for 2 dB more
            // (only from 400 Hz up: under it lies the drum's body, and wider, deeper cuts there took up to 13 dB out of the
            // snare bus's 317 Hz third-octave)
            // (1.7.1) a kick's body is its thump (~50-80 Hz): over 120 Hz it is the kick's rings (the owner's kick, a
            // ring at ~205 Hz 20 dB over its neighbours in the tail, was cut 5-7 dB); a snare / tom keeps 400 Hz
            const float bodyTop = use.source == Source::kick ? 120.0f : 400.0f;
            const bool drumCut = (use.source == Source::snareTom || use.source == Source::kick) && f.hz >= bodyTop;
            if (drumCut) f.q = (float) std::clamp (f.q * 0.75, 2.0, 40.0);
            // (1.7.1) and a kick's rings 2 dB deeper again (its ~200 Hz ring: 9 dB down in the tail, 11 with these 2)
            const double kickRing = use.source == Source::kick && f.kind == Kind::ring ? 2.0 : 0.0;
            const double extra = (f.kind == Kind::ring || f.kind == Kind::honk || f.kind == Kind::mud ? 2.0 : 0.0) + (drumCut ? 2.0 : 0.0) + kickRing;
            const double depth = (0.75 * std::max (0.0f, f.standOutDb) + 0.5 * std::min (ring, 12.0)) * sens + extra;
            f.cutDb = (float) -std::clamp (std::round (depth * 2.0) / 2.0, 2.0, (double) use.maxCutDb);
            f.dynamic = f.kind == Kind::ring || f.likelyNote || f.persistence < 0.35f;
            f.thresholdDb = f.kind == Kind::ring ? 3.0f : (float) std::clamp (std::round (f.standOutDb - 6.0), 2.0, 12.0);
            // (1.4.0, the owner asked; measured on the owner's snare) on a drum every band is Static: a Dynamic band
            // judges how far its frequency stands out, and each hit fills the band's surroundings for a moment, so it
            // lets go just as the ring is loudest (810 Hz: 2.4 dB down at the hit Dynamic, 7.4 Static; 934 Hz: 6.9 and
            // 10.4), while the narrow cuts change the rest of the drum's tone by 0.6 dB rms. (Before: every drum band
            // Dynamic, the owner's first kit test, so a cut would not thin the drum between hits.) The threshold is set
            // for a band the user turns Dynamic: a ring from 0 dB on (it stands out only a few dB over the drum's other
            // rings), the rest from 3
            const bool drum = use.source == Source::snareTom || use.source == Source::kick;
            if (drum)
            {
                f.dynamic = false;
                f.thresholdDb = f.kind == Kind::ring ? 0.0f : 3.0f;
            }
        };
        // peaks of the average spectrum over its outline
        for (int k = lowBin + 2; k <= highBin - 2; ++k)
        {
            const double p = a.prominence[(size_t) k];
            if (p < needPeak * 0.5) continue;
            bool top = true;
            for (int j = k - 2; j <= k + 2 && top; ++j) if (j != k && a.prominence[(size_t) j] > p) top = false;
            if (! top) continue;
            Finding f;
            // the peak between bins (a parabola through three), its width at half its height in dB
            const double l = a.db[(size_t) k - 1], c = a.db[(size_t) k], r = a.db[(size_t) k + 1], den = l - 2 * c + r;
            const double offset = den < 0 ? std::clamp (0.5 * (l - r) / den, -0.5, 0.5) : 0.0;
            f.hz = (float) ((k + offset) * longBinHz);
            const double width = widthAt (a, k);
            f.widthHz = (float) width;
            f.q = (float) std::clamp (f.hz / width, 2.0, 40.0);
            f.standOutDb = (float) p;
            f.persistence = (float) persistenceAt (k);
            f.ringDb = (float) ringAt (a, f.hz);
            describe (f);
            considered.push_back (f);
            // a peak must stand out most of the time it has sound around it (a melody's harmonics come and go), unless
            // it rings
            // (1.6.0) on a drum, a narrow line that rings after the hits is one of the drum's modes, not a whistle or bleed
            // (the owner's snare: 1087, 1131, 1196 Hz were dropped so, and rang on 13-16 dB over their neighbours)
            // (and one standing far out, as for the note tests: the snare's 1026 Hz, 12 dB)
            const bool drumLine = (use.source == Source::snareTom || use.source == Source::kick)
                                  && (f.ringDb >= needRing || f.standOutDb >= drumPeakDb);
            const bool whistle = ! f.lineOnly || drumLine || (f.standOutDb >= 12.0 / sens && f.persistence >= 0.8f);
            if (! f.likelyNote && whistle && ((f.standOutDb >= needPeak && f.persistence >= use.minPersistence) || f.ringDb >= needRing)) candidates.push_back (f);
        }
        // ringing with little or no peak in the average (a drum's ring between hits): placed at the average's highest
        // point nearby
        for (int k = shortLow + 1; k < shortHigh; ++k)
        {
            const double e = a.ringExcess[(size_t) k];
            if (e < needRing || e < a.ringExcess[(size_t) k - 1] || e < a.ringExcess[(size_t) k + 1]) continue;
            const double centre = k * shortBinHz;
            bool known = false;
            // (1.6.0) on a drum a ring this near one already found is a ring of its own only if the ringing dips 6 dB
            // between them (two rings, 777 and 809 Hz on the owner's snare), not if it is one wide ring's shoulder
            const bool drumSrc = use.source == Source::snareTom || use.source == Source::kick;
            for (const auto& c : candidates)
            {
                if (std::abs (std::log2 (c.hz / centre)) >= 1.0 / 12.0) continue;
                if (! drumSrc) { known = true; break; }
                const int from = std::clamp ((int) std::lround (c.hz / shortBinHz), shortLow, shortHigh);
                double dip = e;
                for (int j = std::min (from, k); j <= std::max (from, k); ++j) dip = std::min (dip, a.ringExcess[(size_t) j]);
                if (dip > e - 6.0) { known = true; break; }
            }
            if (known) continue;
            int best = (int) std::lround (centre / longBinHz);
            const int lo = std::max (lowBin, (int) ((centre - shortBinHz) / longBinHz)), hi = std::min (highBin, (int) ((centre + shortBinHz) / longBinHz));
            for (int j = lo; j <= hi; ++j) if (a.db[(size_t) j] > a.db[(size_t) best]) best = j;
            // narrow: its width at half its height at most a quarter of its frequency (a broad stretch that outlasts
            // the rest, cymbal bleed say, is not something a narrow band should take out)
            int lo2 = k, hi2 = k;
            while (lo2 > shortLow && a.ringExcess[(size_t) lo2 - 1] > e / 2) --lo2;
            while (hi2 < shortHigh && a.ringExcess[(size_t) hi2 + 1] > e / 2) ++hi2;
            const double ringWidth = (hi2 - lo2 + 1) * shortBinHz;
            if (ringWidth > centre / 4.0) continue;
            Finding f;
            f.hz = (float) (best * longBinHz);
            // (1.5.0) no line in the average there (a ring heard only in the tail, the owner's snare at ~800 Hz): the
            // band goes on the ring's own centre (a parabola through its three ring bins), not on the average's highest
            // point nearby, which put it 10 Hz off the ring
            if (a.prominence[(size_t) best] < 3.0)
            {
                const double l = a.ringExcess[(size_t) k - 1], c = e, r = a.ringExcess[(size_t) k + 1], den = l - 2 * c + r;
                const double offset = den < 0 ? std::clamp (0.5 * (l - r) / den, -0.5, 0.5) : 0.0;
                f.hz = (float) ((k + offset) * shortBinHz);
                best = std::clamp ((int) std::lround (f.hz / longBinHz), lowBin, highBin);
            }
            f.q = (float) std::clamp (centre / ringWidth, 2.0, 40.0);
            f.standOutDb = (float) std::max (0.0, a.prominence[(size_t) best]);
            f.persistence = (float) persistenceAt (best);
            f.ringDb = (float) e;
            if (a.prominence[(size_t) best] >= 3.0) f.widthHz = (float) widthAt (a, best);   // (a line there: maybe a held note)
            describe (f);
            considered.push_back (f);
            if (! f.likelyNote) candidates.push_back (f);
        }
        if (every) *every = considered;
        // a drum's own body (its loudest frequency under 400 Hz: the shell's fundamental, the kick's thump) is the drum,
        // not a resonance to take out: none is proposed within a sixth of an octave of it
        if (use.source == Source::snareTom || use.source == Source::kick)
        {
            int body = lowBin;
            for (int k = lowBin; k <= std::min (highBin, (int) (400.0 / longBinHz)); ++k) if (a.db[(size_t) k] > a.db[(size_t) body]) body = k;
            const double bodyHz = body * longBinHz;
            candidates.erase (std::remove_if (candidates.begin(), candidates.end(),
                                              [bodyHz] (const Finding& c) { return std::abs (std::log2 (c.hz / bodyHz)) < 1.0 / 6.0; }), candidates.end());
        }
        // the strongest first; one per twelfth of an octave (a note's harmonic doesn't hide a resonance next to it:
        // the resonance is kept, and the note only if it is clear of it)
        std::sort (candidates.begin(), candidates.end(), [] (const Finding& x, const Finding& y)
        {
            if (x.likelyNote != y.likelyNote) return ! x.likelyNote;
            return x.score > y.score;
        });
        for (const auto& c : candidates)
        {
            if ((int) out.size() >= use.maxFindings) break;
            if (c.score < needPeak) continue;
            // (1.6.0) a drum's rings are narrow and can lie close (the owner's snare: 777 and 809 Hz, 1052 and 1088, each
            // ringing on its own): on a drum one per 24th of an octave
            // ... if the ringing dips 6 dB between them (else one wide ring: one band)
            const bool drumSrc = use.source == Source::snareTom || use.source == Source::kick;
            auto lateAt = [&] (double hz)
            {
                const int k = std::clamp ((int) std::lround (hz / shortBinHz), shortLow, shortHigh);
                double l = -300.0;
                for (int j = std::max (shortLow, k - 1); j <= std::min (shortHigh, k + 1); ++j) l = std::max (l, a.lateDb[(size_t) j]);
                return l;
            };
            auto oneRing = [&] (const Finding& x, const Finding& y)
            {
                // (a peak that doesn't ring is never part of a ring next to it: the snare's 1026 Hz beside 1088)
                if (x.ringDb < needRing || y.ringDb < needRing) return false;
                const double f1 = x.hz, f2 = y.hz;
                // (between them, leaving out 2.5 % round each: a very loud line's ring reads a hole at its centre, no dip)
                const double lo = std::min (f1, f2) * 1.025, hi = std::max (f1, f2) / 1.025;
                const int b1 = std::clamp ((int) std::ceil (lo / shortBinHz), shortLow, shortHigh), b2 = std::clamp ((int) std::floor (hi / shortBinHz), shortLow, shortHigh);
                const double top = std::max (ringAt (a, f1), ringAt (a, f2));
                double dip = 1.0e9;
                for (int j = b1; j <= b2; ++j) dip = std::min (dip, a.ringExcess[(size_t) j]);
                if (top > 0.0 && b1 <= b2 && dip <= top - 6.0) return false;
                // (1.6.1) or the tail itself dips 6 dB between them (each frequency's level late in the hits, by the
                // short frames' bins, the two rings' own bins and their neighbours left out): the ring measure is how
                // slowly each frequency dies, and a quiet frequency between two rings can die as slowly, while the
                // average spectrum hides a ring under the hits' attack (the owner's snare: 1088 and 1130 Hz, 23 dB
                // quieter at 1100-1110 Hz late in the hits, were taken for one ring and 1088 went unbanded)
                const int s1 = (int) std::lround (std::min (f1, f2) / shortBinHz) + 2, s2 = (int) std::lround (std::max (f1, f2) / shortBinHz) - 2;
                double low = 1.0e9;
                for (int j = std::max (s1, shortLow); j <= std::min (s2, shortHigh); ++j) low = std::min (low, a.lateDb[(size_t) j]);
                return ! (s1 <= s2 && low <= std::min (lateAt (f1), lateAt (f2)) - 6.0);
            };
            bool near = false;
            for (auto& o : out)
            {
                const double apart = std::abs (std::log2 (o.hz / c.hz));
                const bool close = apart < (drumSrc ? 1.0 / 24.0 : 1.0 / 12.0), same = ! close && drumSrc && apart < 1.0 / 12.0 && oneRing (o, c);
                // (1.7.1) on a kick, a peak in the average and the ring found in the tail next to it are one: the band
                // keeps the peak's centre (the average's fine bins; the ring's are ~11 Hz) and takes the ring's width (the
                // owner's kick: a narrow peak at 202 Hz won the band over the ring found at 211 Hz, Q 6.7, and cut only
                // part of its ~195-215 Hz ring)
                const bool ringOnly = c.widthHz <= 0.0f && c.standOutDb < 3.0f && c.ringDb >= needRing;
                if ((close || same) && use.source == Source::kick && ringOnly && o.widthHz > 0.0f && std::abs (apart) < 1.0 / 12.0)
                {
                    o.q = std::min (o.q, c.q);
                    o.cutDb = std::min (o.cutDb, c.cutDb);
                    o.ringDb = std::max (o.ringDb, c.ringDb);
                    o.widthHz = 0.0f;   // (now the ring's)
                    near = true;
                    continue;
                }
                if (close) near = true;
                else if (same)
                {
                    near = true;
                    // (1.6.1) one ring: the band goes where it is loudest in the tail (the owner's snare: 1130 Hz, -78 dB
                    // late in the hits, had the band and the 1088 Hz ring beside it, -60 dB, the "high note" heard, none)
                    if (lateAt (c.hz) >= lateAt (o.hz) + 6.0) o = c;
                }
            }
            if (! near) out.push_back (c);
        }
        // (a recognised source looks at its own range: the scan itself covered General's, wider)
        out.erase (std::remove_if (out.begin(), out.end(), [&use] (const Finding& f) { return f.hz < use.lowHz || f.hz > use.highHz; }), out.end());
        std::sort (out.begin(), out.end(), [] (const Finding& x, const Finding& y) { return x.hz < y.hz; });
        return out;
    }

    Spectrum spectrum (int points) const
    {
        Spectrum s;
        if (soundFrames == 0 || points < 2) return s;
        const auto a = analyse();
        for (int i = 0; i < points; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, i / (points - 1.0));
            if (f > rate * 0.47) break;
            const double x = f / longBinHz;
            const int k = std::min ((int) x, longFft.bins - 2);
            s.hz.push_back ((float) f);
            s.levelDb.push_back ((float) (a.db[(size_t) k] + (x - k) * (a.db[(size_t) k + 1] - a.db[(size_t) k])));
            s.outlineDb.push_back ((float) a.outline.at (f));
            s.ringDb.push_back ((float) ringAt (a, f));
        }
        return s;
    }
};

Scanner::Scanner() : impl (std::make_unique<Impl>()) {}
Scanner::~Scanner() = default;
void Scanner::start (double rate, const Settings& s) { impl->start (rate, s); }
void Scanner::add (const float* const* ch, int n, int frames) { impl->add (ch, n, frames); }
double Scanner::secondsHeard() const { return impl->soundFrames * (double) impl->longFft.hop / impl->rate; }
int Scanner::hits() const { return impl->hitCount; }
std::vector<Finding> Scanner::findings() const { return impl->findings(); }
std::vector<Finding> Scanner::candidates() const { std::vector<Finding> all; impl->findings (&all); return all; }
Recognition Scanner::recognised() const { return impl->recognised(); }
double Scanner::releaseMs (const std::vector<Finding>& proposal) const
{
    const auto use = impl->effective();
    if (use.source != Source::snareTom && use.source != Source::kick) return releaseDefaultMs;
    bool rings = false;
    for (const auto& f : proposal) rings = rings || f.kind == Kind::ring;   // (Static on a drum: for when it is turned Dynamic)
    const double seconds = secondsHeard();
    if (! rings || impl->onsetCount < 2 || seconds <= 0.0) return releaseDefaultMs;
    const double between = seconds / impl->onsetCount;
    return std::clamp (std::round (1.5 * between * 1000.0 / 10.0) * 10.0, 300.0, 800.0);
}
Spectrum Scanner::spectrum (int points) const { return impl->spectrum (points); }
const Settings& Scanner::settings() const { return impl->settings; }
} // namespace rs
