#include <SamplePlay/Loops.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <complex>
#include <thread>

namespace sampleplay
{
namespace
{
// an in-place radix-2 FFT (size a power of 2); inverse = unscaled
void fft (std::vector<std::complex<double>>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * 3.14159265358979323846 / (double) len * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// c[k] = sum_i t[i] s[k + i], k = 0 .. s.size() - t.size()
std::vector<double> correlate (const std::vector<double>& s, const std::vector<double>& t)
{
    size_t n = 1;
    while (n < s.size() + t.size())
        n <<= 1;
    std::vector<std::complex<double>> a (n), b (n);
    for (size_t i = 0; i < s.size(); ++i)
        a[i] = s[i];
    for (size_t i = 0; i < t.size(); ++i)
        b[(n - i) % n] = t[i];   // reversed: a correlation
    fft (a, false);
    fft (b, false);
    for (size_t i = 0; i < n; ++i)
        a[i] *= b[i];
    fft (a, true);
    std::vector<double> c (s.size() - t.size() + 1);
    for (size_t k = 0; k < c.size(); ++k)
        c[k] = a[k].real() / (double) n;
    return c;
}
} // namespace

double zonePeriod (const ZoneSetView& zs, int z)
{
    const double f = 440.0 * std::exp2 ((zs.roots[z] - 69.0) / 12.0);
    double p = zs.rate / f;
    // a chord repeats at its common series: a fifth (2:3) every 2 periods of its lower note, a fourth (3:4) 3...
    if (zs.chordIntervals != nullptr && zs.chordIntervals[z] > 0)
    {
        const int iv = zs.chordIntervals[z];
        const int a = iv == 7 ? 2 : iv == 5 ? 3 : iv == 4 ? 4 : iv == 3 ? 5 : iv == 9 ? 3 : iv == 8 ? 5 : 1;
        if (p * a < 0.1 * zs.rate)
            p *= a;
    }
    return p;
}

LoopPoints findLoop (const ZoneSetView& zs, int z, const LoopOptions& opt)
{
    LoopPoints lp;
    const int a = zs.zoneStart (z), n = zs.zoneEnd (z) - a;
    const double rate = zs.rate, period = zonePeriod (zs, z);
    if (n < (int) (0.06 * rate))
        return lp;
    // (every early return below keeps the level curve: Dynamic uses it even when the take doesn't loop)
    int steadyFrame = 0;
    auto noLoop = [&] (const std::vector<float>& level, int blk) { LoopPoints none; none.level = level; none.block = blk; none.steady = steadyFrame; return none; };
    // the mono take
    std::vector<float> x ((size_t) n, 0.0f);
    for (int ch = 0; ch < zs.numChannels; ++ch)
        for (int i = 0; i < n; ++i)
            x[(size_t) i] += zs.channels[ch][a + i] / (float) zs.numChannels;
    // its 10 ms RMS envelope
    const int block = std::max (1, (int) (0.01 * rate)), blocks = n / block;
    std::vector<float> env ((size_t) std::max (1, blocks), 0.0f);
    for (int b = 0; b < blocks; ++b)
    {
        double ss = 0.0;
        for (int i = b * block; i < (b + 1) * block; ++i)
            ss += (double) x[(size_t) i] * x[(size_t) i];
        env[(size_t) b] = (float) std::sqrt (ss / block);
    }
    // smoothed over 100 ms (the loop's end search and its gain curve: a beat or a vibrato's swell isn't the decay)
    std::vector<float> smooth ((size_t) blocks, 0.0f);
    for (int b = 0; b < blocks; ++b)
    {
        double s = 0.0;
        int k = 0;
        for (int j = std::max (0, b - 5); j <= std::min (blocks - 1, b + 5); ++j, ++k)
            s += env[(size_t) j];
        smooth[(size_t) b] = (float) (s / std::max (1, k));
    }
    const int peakBlock = (int) (std::max_element (env.begin(), env.end()) - env.begin());
    const int endLimit = n - (int) (0.02 * rate);   // before the take's own 5 ms fade-out
    // the start: 100 ms after the attack (the envelope's peak, or for a note that swells, where it first comes within
    // 3 dB of its loudest), at least 3 periods in
    const float loudest = *std::max_element (smooth.begin(), smooth.end());
    int firstNear = peakBlock;
    for (int b = 0; b < blocks; ++b)
        if (smooth[(size_t) b] >= 0.708f * loudest)
        {
            firstNear = b;
            break;
        }
    const int steady = (std::min (peakBlock, firstNear) + 1) * block + (int) (0.05 * rate);   // past the attack
    steadyFrame = std::clamp (steady, 0, std::max (0, n / 2));   // (a short take: at most half-way in)
    int start = std::max (steady + (int) (opt.startAfter * rate), (int) std::ceil (3.0 * period));
    int end = endLimit;
    if (start < endLimit && start / block < blocks)
    {
        const float floor = smooth[(size_t) (start / block)] * (opt.rangeDb == 12.0 ? 0.251f : (float) std::pow (10.0, -opt.rangeDb / 20.0));   // -12 dB (rangeDb; the default exactly as before)
        int lastBlock = start / block;
        for (int b = lastBlock; b < blocks && smooth[(size_t) b] >= floor; ++b)
            lastBlock = b;
        end = std::min (endLimit, (lastBlock + 1) * block);
    }
    if (end - start < (int) (0.15 * rate))
    {
        // short: loop (almost) all of it, after a little of the attack
        start = std::min ((peakBlock + 1) * block + (int) (0.02 * rate), n / 3);
        end = endLimit;
        if (end - start < (int) (0.04 * rate))
            return noLoop (smooth, block);
    }
    // 1.6.0: the crossfade and the end, chosen together. For each fade length (250, 150, 80 ms; at most 30 % of the
    // longest loop) the end = where the waveform best matches the stretch before `start` over the whole fade
    // (normalised correlation), searched over EVERY possible end from start + 2 fades (and 10 periods) to the -12 dB
    // point, not only near that point: the closest match in pitch, phase, vibrato and tone. First at a quarter of the rate
    // (an FFT correlation), then its 12 best peaks exactly (to the frame). The longest fade wins unless a shorter one
    // matches clearly better (by 0.1): two alike stretches can blend for long; unlike ones (a vibrato out of step)
    // would beat and swoosh for the whole fade, so they get a shorter one.
    if (end - start < (int) (0.02 * rate))
        return noLoop (smooth, block);
    // 1.7.0 (the owner's sung vibratos: "a bump at the crossfade"): the waveform alone chose a C3 loop of 1.5 vibrato
    // cycles (a pitch jump of the whole vibrato at every seam). A pitch track (every 5 ms, at a quarter of the rate:
    // the best period within -20 / +25 % of the zone's, by normalised autocorrelation) lets each candidate end be judged
    // by its pitch path too: the 250 ms before it must follow the 250 ms before the start (the same vibrato phase and
    // shape), so playback carries on in step across the seam. Score = correlation - (RMS pitch difference) / 100 c.
    const int hop = std::max (1, (int) (0.005 * rate));
    std::vector<float> track;   // cents from the zone's root, per hop
    {
        const int q = std::max (4, (int) (period / 32.0));   // ~32 samples a period: cheap for low notes too
        std::vector<float> xq ((size_t) (n / q));
        for (size_t i = 0; i < xq.size(); ++i)
        {
            float sum = 0.0f;
            for (int k = 0; k < q; ++k)
                sum += x[i * (size_t) q + (size_t) k];
            xq[i] = sum / (float) q;
        }
        const double pq = period / q;
        const int lagLo = std::max (2, (int) std::floor (pq * 0.8)), lagHi = (int) std::ceil (pq * 1.25) + 1;
        const int win = std::max (8, (int) std::ceil (2.0 * pq));
        float last = 0.0f;
        for (int at = 0; at < n; at += hop)
        {
            const int c = at / q - win / 2;
            float cents = last;
            if (c >= 0 && c + win + lagHi + 1 < (int) xq.size())
            {
                std::vector<double> r ((size_t) (lagHi + 2), -2.0);
                for (int lag = lagLo - 1; lag <= lagHi + 1; ++lag)
                {
                    double xy = 0.0, xx = 0.0, yy = 0.0;
                    for (int i = 0; i < win; ++i)
                    {
                        const double u = xq[(size_t) (c + i)], v = xq[(size_t) (c + i + lag)];
                        xy += u * v; xx += u * u; yy += v * v;
                    }
                    r[(size_t) lag] = xx > 0.0 && yy > 0.0 ? xy / std::sqrt (xx * yy) : -2.0;
                }
                int best = lagLo;
                for (int lag = lagLo; lag <= lagHi; ++lag)
                    if (r[(size_t) lag] > r[(size_t) best])
                        best = lag;
                if (r[(size_t) best] > 0.6)
                {
                    const double ra = r[(size_t) best - 1], rb = r[(size_t) best], rc = r[(size_t) best + 1];
                    const double den = ra - 2.0 * rb + rc;
                    const double lag = best + (std::abs (den) > 1.0e-12 ? 0.5 * (ra - rc) / den : 0.0);
                    cents = (float) (1200.0 * std::log2 (pq / lag));
                }
            }
            track.push_back (cents);
            last = cents;
        }
    }
    auto pathCost = [&] (int e, int st)   // RMS pitch difference (cents, each point at most 100): 250 ms before, 100 after
    {
        const int len = (int) (0.25 * rate) / hop, ahead = (int) (0.1 * rate) / hop;
        double ss = 0.0;
        int k = 0;
        for (int i = -ahead; i <= len; ++i)
        {
            const int a1 = e / hop - i, b1 = st / hop - i;
            if (a1 < 0 || b1 < 0 || a1 >= (int) track.size() || b1 >= (int) track.size())
                continue;
            const double dd = std::min (100.0, (double) std::abs (track[(size_t) a1] - track[(size_t) b1]));
            ss += dd * dd;
            ++k;
        }
        return k > 0 ? std::sqrt (ss / k) / 100.0 : 0.0;
    };
    struct Choice { int fade = 0, start = 0, end = 0; double score = -2.0, ncc = -2.0; };
    // a wide vibrato (the pitch spreading 50 c+ while the note holds): no loop shorter than two cycles (0.4 s at 5 Hz),
    // or every seam would break its swing
    float spread = 0.0f;
    {
        std::vector<float> held;
        for (int i = start / hop; i < end / hop && i < (int) track.size(); ++i)
            held.push_back (track[(size_t) i]);
        std::sort (held.begin(), held.end());
        spread = held.size() > 10 ? held[held.size() * 9 / 10] - held[held.size() / 10] : 0.0f;
    }
    const bool wideVibrato = spread >= 50.0f && opt.vibratoLoops;   // 1.16.0: not for chords (LoopOptions)
    const int vibratoLoop = wideVibrato ? (int) (0.4 * rate) : 0;
    auto search = [&] (int fadeWanted, int later)
    {
        Choice ch;
        int fd = std::min (fadeWanted, (int) (opt.fadeShare * (end - start)));
        int st = std::max (start, fd);   // the crossfade reads the stretch before the start: past the attack too
        if (start > steady)
            st = std::max (st, std::min (steady + fd, end - 3 * fd));
        st += later;
        if (fd < (int) (0.005 * rate) || end - st < 2 * fd)
            return ch;
        const int w = fd;
        auto score = [&] (int e, int stride = 1)
        {
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (int i = 0; i < w; i += stride)
            {
                const double p = x[(size_t) (e - w + i)], q = x[(size_t) (st - w + i)];
                xy += p * q;
                xx += p * p;
                yy += q * q;
            }
            return xx > 0.0 && yy > 0.0 ? xy / std::sqrt (xx * yy) : -1.0;
        };
        // the shortest loop: 2 fades and 10 periods (a short take: down to 3 periods, so there is room to search)
        const int minPeriods = (int) std::ceil (std::clamp (0.4 * (end - st) / period, 3.0, 10.0) * period);
        const int lo = std::min (end, st + std::max ({ 2 * fd + 1, minPeriods, vibratoLoop }));
        std::vector<int> candidates { end };
        constexpr int d = 4;
        const int wq = w / d, from = lo - w, count = (end - from) / d;
        if (count > wq + 2)
        {
            auto half = [&] (int at, int len)   // 4-sample means (a little anti-aliasing)
            {
                std::vector<double> q ((size_t) len);
                for (int i = 0; i < len; ++i)
                    q[(size_t) i] = 0.25 * (x[(size_t) (at + d * i)] + x[(size_t) (at + d * i + 1)] + x[(size_t) (at + d * i + 2)] + x[(size_t) (at + d * i + 3)]);
                return q;
            };
            const auto t = half (st - w, wq);
            const auto sq = half (from, count);
            const auto c = correlate (sq, t);
            double tt = 0.0;
            for (double v : t)
                tt += v * v;
            std::vector<double> prefix ((size_t) count + 1, 0.0);
            for (int i = 0; i < count; ++i)
                prefix[(size_t) i + 1] = prefix[(size_t) i] + sq[(size_t) i] * sq[(size_t) i];
            std::vector<std::pair<double, int>> peaks;
            for (size_t k = 0; k < c.size(); ++k)
            {
                const double ss = prefix[k + (size_t) wq] - prefix[k];
                const double v = ss > 0.0 && tt > 0.0 ? c[k] / std::sqrt (ss * tt) : -1.0;
                const double prev = k > 0 ? c[k - 1] : -1.0e300, next = k + 1 < c.size() ? c[k + 1] : -1.0e300;
                if (c[k] >= prev && c[k] >= next)   // local peaks of the correlation
                    peaks.push_back ({ v, from + d * (int) k + w });
            }
            std::sort (peaks.begin(), peaks.end(), [] (auto& p, auto& q) { return p.first > q.first; });
            for (size_t i = 0; i < std::min<size_t> (24, peaks.size()); ++i)
                candidates.push_back (std::min (end, peaks[i].second));
        }
        // each candidate's neighbourhood roughly (every 3rd frame), then the 3 best exactly, to the frame
        std::vector<std::pair<double, int>> rough;
        for (int e0 : candidates)
        {
            std::pair<double, int> b { -2.0, e0 };
            for (int e = std::min (end, e0 + d); e >= std::max (lo, e0 - d); --e)
                if (const double sc = score (e, 3); sc > b.first)
                    b = { sc, e };
            b.first -= pathCost (b.second, st);
            rough.push_back (b);
        }
        std::sort (rough.begin(), rough.end(), [] (auto& p, auto& q) { return p.first > q.first; });
        for (size_t i = 0; i < std::min<size_t> (3, rough.size()); ++i)
            for (int e = std::min (end, rough[i].second + 1); e >= std::max (lo, rough[i].second - 1); --e)
                if (const double sc = score (e) - pathCost (e, st); sc > ch.score + 1.0e-9 || (sc > ch.score - 0.005 && e > ch.end))
                    ch = { fd, st, e, std::max (sc, ch.score), 0.0 };
        if (ch.end > 0)
        {
            ch.ncc = score (ch.end);
            ch.score = ch.ncc - pathCost (ch.end, st);
        }
        return ch;
    };
    // ... and the start: as early as it can be, or 100 / 200 ms later if that matches clearly better (by 0.05)
    Choice chosen;
    for (double seconds : opt.fades)
    {
        Choice forFade;
        for (double later : { 0.0, 0.1, 0.2 })
        {
            if (forFade.end > 0 && forFade.score >= 0.95)
                break;   // nothing later can beat it by 0.05
            if (const auto c = search ((int) (seconds * rate), (int) (later * rate)); c.end > 0 && (forFade.end == 0 || c.score > forFade.score + 0.05))
                forFade = c;
        }
        if (forFade.end > 0 && (chosen.end == 0 || forFade.score > chosen.score + 0.1))
            chosen = forFade;
        if (chosen.end > 0 && chosen.score >= 0.9)
            break;       // no shorter fade can beat it by 0.1
    }
    // 1.7.0: a take with a wide vibrato (its pitch spreading 50 c+ while it holds; a voice's may grow from narrow to
    // wide, as the owner's C3: +-30 c at 0.4 s, +-150 c at 2 s) may loop better later and longer: every start (25 ms
    // apart) and end (5 ms) at least 0.4 s apart (two cycles at 5 Hz) judged by the pitch path alone (cheap), a little
    // in favour of longer loops; the 5 best pairs then matched to the frame by the waveform (within a period). The
    // crossfade: 150, 80, 40 ms or 3 periods - in a wide vibrato the two sides of a long fade drift apart in pitch and
    // beat, so a shorter one where they agree wins if it matches clearly better (by 0.1). Taken if it scores better
    // than the search above.
    if (wideVibrato)
    {
        const int minLoop = std::max ((int) (0.4 * rate), (int) (0.3 * rate));
        const int first = std::max (start, steady + (int) (0.15 * rate));
        struct Pair { double cost; int s, e; };
        std::vector<Pair> top;
        if (end - first > minLoop)
        {
            std::vector<Pair> pairs;
            for (int st = first; st + minLoop <= end; st += 5 * hop)
                for (int e = st + minLoop; e <= end; e += hop)
                    pairs.push_back ({ pathCost (e, st) - 0.03 * (e - st) / rate, st, e });
            std::sort (pairs.begin(), pairs.end(), [] (const Pair& p, const Pair& q) { return p.cost < q.cost; });
            for (const auto& pr : pairs)
            {
                bool near = false;
                for (const auto& t : top)
                    near = near || (std::abs (t.s - pr.s) < (int) (0.05 * rate) && std::abs (t.e - pr.e) < (int) (0.05 * rate));
                if (! near)
                    top.push_back (pr);
                if (top.size() >= 5)
                    break;
            }
        }
        Choice alt;
        for (const int fd : { (int) (0.15 * rate), (int) (0.08 * rate), (int) (0.04 * rate), (int) std::ceil (3.0 * period) })
        {
            Choice forFade;
            for (const auto& t : top)
            {
                if (t.s < fd)
                    continue;
                auto ncc = [&] (int e, int stride)
                {
                    double xy = 0.0, xx = 0.0, yy = 0.0;
                    for (int i = 0; i < fd; i += stride)
                    {
                        const double p = x[(size_t) (e - fd + i)], q = x[(size_t) (t.s - fd + i)];
                        xy += p * q; xx += p * p; yy += q * q;
                    }
                    return xx > 0.0 && yy > 0.0 ? xy / std::sqrt (xx * yy) : -1.0;
                };
                int bestE = t.e;
                double bestN = -2.0;
                const int span = (int) std::ceil (period) + 2;
                for (int e = std::max (t.s + minLoop, t.e - span); e <= std::min (end, t.e + span); ++e)
                    if (const double v = ncc (e, fd > 2000 ? 3 : 1); v > bestN)
                    {
                        bestN = v;
                        bestE = e;
                    }
                for (int e = std::max (t.s + minLoop, bestE - 2); e <= std::min (end, bestE + 2); ++e)
                    if (const double v = ncc (e, 1); v > bestN + 1.0e-12)
                    {
                        bestN = v;
                        bestE = e;
                    }
                const double exact = ncc (bestE, 1);
                const double total = exact - pathCost (bestE, t.s);
                if (forFade.end == 0 || total > forFade.score)
                    forFade = { fd, t.s, bestE, total, exact };
            }
            if (forFade.end > 0 && (alt.end == 0 || forFade.score > alt.score + 0.1))
                alt = forFade;
        }
        if (alt.end > 0 && (chosen.end == 0 || alt.score > chosen.score || chosen.end - chosen.start < (int) (0.4 * rate)))
            chosen = alt;
    }
    if (chosen.end == 0)
        return noLoop (smooth, block);
    start = chosen.start;
    const int best = chosen.end, fade = chosen.fade;
    const double bestScore = chosen.ncc;   // the waveform match (the crossfade's shape)
    lp.start = start;
    lp.end = best;
    lp.fade = std::min (fade, (lp.end - lp.start) / 2);
    lp.match = (float) bestScore;
    // the gain curve: hold the level of the loop's start (the envelope smoothed over 100 ms; at most +12 dB)
    lp.block = block;
    lp.level = smooth;
    lp.steady = steadyFrame;
    const int sb = std::min (blocks - 1, lp.start / block);
    const float target = smooth[(size_t) sb];
    lp.gain.assign ((size_t) blocks, 1.0f);
    for (int b = sb; b < blocks; ++b)
    {
        const float most = opt.maxGainDb == 12.0 ? 4.0f : (float) std::pow (10.0, opt.maxGainDb / 20.0);   // 1.15.0: +12 dB = 4x, as before
        lp.gain[(size_t) b] = smooth[(size_t) b] > 1.0e-6f ? std::clamp (target / smooth[(size_t) b], 0.25f, most) : most;
    }
    return lp;
}

std::shared_ptr<const PreparedZones> prepare (const ZoneSetView& view, std::shared_ptr<const void> owner)
{
    return prepare (view, std::move (owner), LoopOptions {});
}

std::shared_ptr<const PreparedZones> prepare (const ZoneSetView& view, std::shared_ptr<const void> owner, const LoopOptions& options)
{
    return prepare (view, std::move (owner), options, {});
}

std::shared_ptr<const PreparedZones> prepare (const ZoneSetView& view, std::shared_ptr<const void> owner, const LoopOptions& options,
                                              const std::function<void (float)>& progress)
{
    auto p = std::make_shared<PreparedZones>();
    p->view = view;
    p->owner = std::move (owner);
    p->loops.assign ((size_t) std::max (0, view.count), {});
    p->periods.assign ((size_t) std::max (0, view.count), 0.0);
    // 1.17.0: every zone's loop is found on its own, so the cores share them out (a zone at a time, from a counter);
    // the calling thread works too and reports the progress
    std::atomic<int> next { 0 }, done { 0 };
    auto work = [&]
    {
        for (int z = next++; z < view.count; z = next++)
        {
            p->loops[(size_t) z] = findLoop (view, z, options);
            p->periods[(size_t) z] = zonePeriod (view, z);
            ++done;
        }
    };
    const int helpers = std::clamp ((int) std::thread::hardware_concurrency() - 1, 0, 15);
    std::vector<std::thread> threads;
    for (int i = 0; i < std::min (helpers, view.count - 1); ++i)
        threads.emplace_back (work);
    for (int z = next++; z < view.count; z = next++)
    {
        p->loops[(size_t) z] = findLoop (view, z, options);
        p->periods[(size_t) z] = zonePeriod (view, z);
        ++done;
        if (progress)
            progress ((float) done.load() / (float) std::max (1, view.count));
    }
    for (auto& t : threads)
        t.join();
    if (progress)
        progress (1.0f);
    return p;
}
} // namespace sampleplay
