#include "PolarityScan/Scan.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

#include <signalsmith-linear/fft.h>

namespace ps
{
namespace
{
// second-order high- or low-pass, Butterworth Q (the textbook bilinear-transform design)
void design (double hz, double rate, bool high, double& b0, double& b1, double& b2, double& a1, double& a2)
{
    const double w = 2.0 * std::numbers::pi * std::clamp (hz, 1.0, rate * 0.45) / rate;
    const double c = std::cos (w), alpha = std::sin (w) / std::numbers::sqrt2;   // sin w / 2Q, Q = 1/sqrt2
    const double a0 = 1.0 + alpha;
    b0 = (high ? (1.0 + c) / 2.0 : (1.0 - c) / 2.0) / a0;
    b1 = (high ? -(1.0 + c) : (1.0 - c)) / a0;
    b2 = b0;
    a1 = -2.0 * c / a0;
    a2 = (1.0 - alpha) / a0;
}

// (1.4.0) what the two levels say about one pair of sounds: a track against the reference, or a stereo track's two
// sides against each other
struct PairVerdict
{
    double sharedAttack = 0.0, sharedLow = 0.0, attackPolarity = 0.0, lowPolarity = 0.0;
    double score = 0.0;        // + the same way up, - upside down
    double confidence = 0.0, shared = 0.0;
    double tau = 0.0;          // the second's delay against the first (decimated samples)
    bool timed = false, fromAttacks = false, sure = false;
    Reason reason = Reason::littleShared;
};

// The two levels from a pair's running sums (fill sxx, srr: each one's power, sxr: their cross-spectrum, per bin;
// then judge()). Allocates only in prepare().
struct PairJudge
{
    Settings set;
    int fftSize = 1024, bins = 513, lagMax = 0, aLo = 1, aHi = 1, bLo = 1, bHi = 1;
    std::unique_ptr<signalsmith::linear::Pow2FFT<double>> fft;
    std::vector<std::complex<double>> G, g, sxr;
    std::vector<double> sxx, srr, coh;

    void prepare (const Settings& s, double decRate, int n)
    {
        set = s; fftSize = n; bins = n / 2 + 1;
        const double binHz = decRate / fftSize;
        lagMax = std::min (fftSize / 2 - 2, (int) std::lround (set.maxOffsetMs * 0.001 * decRate));
        aLo = std::max (1, (int) (set.attackLowHz / binHz)); aHi = std::min (bins - 2, (int) (set.attackHighHz / binHz));
        bLo = std::max (1, (int) (set.bodyLowHz / binHz)); bHi = std::min (bins - 2, (int) (set.bodyHighHz / binHz));
        fft = std::make_unique<signalsmith::linear::Pow2FFT<double>> ((size_t) fftSize);
        G.assign ((size_t) fftSize, {}); g.assign ((size_t) fftSize, {});
        sxr.assign ((size_t) bins, {}); sxx.assign ((size_t) bins, 0.0); srr.assign ((size_t) bins, 0.0); coh.assign ((size_t) bins, 0.0);
    }

    PairVerdict judge()
    {
        PairVerdict v;
        const int B = bins;
        // level 1: how much is the same sound, bin by bin (coherence, over 5 neighbouring bins)
        for (int k = 0; k < B; ++k)
        {
            std::complex<double> c {}; double xx = 0.0, rr = 0.0;
            for (int j = std::max (0, k - 2); j <= std::min (B - 1, k + 2); ++j) { c += sxr[(size_t) j]; xx += sxx[(size_t) j]; rr += srr[(size_t) j]; }
            coh[(size_t) k] = xx > 0.0 && rr > 0.0 ? std::clamp (std::norm (c) / (xx * rr), 0.0, 1.0) : 0.0;
        }
        double shA = 0.0, shB = 0.0;
        for (int k = aLo; k <= aHi; ++k) shA += coh[(size_t) k];
        for (int k = bLo; k <= bHi; ++k) shB += coh[(size_t) k];
        v.sharedAttack = shA / std::max (1, aHi - aLo + 1);
        v.sharedLow = shB / std::max (1, bHi - bLo + 1);
        // level 2, timing: the cross-correlation of one range, each bin's phase only, weighted by how shared it
        // is; the attacks first (sharp), the low end if the attacks share too little (a kick without a click)
        auto timing = [&] (int lo, int hi, double& tauOut) -> double
        {
            std::fill (G.begin(), G.end(), std::complex<double> {});
            double wSum = 0.0;
            for (int k = lo; k <= hi; ++k)
            {
                const double m = std::abs (sxr[(size_t) k]);
                if (m <= 0.0) continue;
                const double c = coh[(size_t) k], w = c / (1.0 - c + 0.05);
                G[(size_t) k] = sxr[(size_t) k] / m * w;
                G[(size_t) (fftSize - k)] = std::conj (G[(size_t) k]);
                wSum += 2.0 * w;
            }
            if (wSum <= 0.0) { tauOut = 0.0; return 0.0; }
            fft->ifft (G.data(), g.data());
            int best = 0; double bestV = 0.0;
            for (int n = -lagMax; n <= lagMax; ++n)
            {
                const double val = g[(size_t) ((n + fftSize) % fftSize)].real();
                if (std::abs (val) > std::abs (bestV)) { bestV = val; best = n; }
            }
            tauOut = best;
            const double y0 = std::abs (g[(size_t) ((best - 1 + fftSize) % fftSize)].real()), y1 = std::abs (bestV),
                         y2 = std::abs (g[(size_t) ((best + 1 + fftSize) % fftSize)].real()), d = y0 - 2.0 * y1 + y2;
            if (d < 0.0) tauOut += std::clamp (0.5 * (y0 - y2) / d, -0.5, 0.5);
            return std::clamp (bestV / wSum, -1.0, 1.0);
        };
        double tau = 0.0;
        v.attackPolarity = (float) timing (aLo, aHi, tau);
        bool timed = std::abs (v.attackPolarity) >= 0.15 && v.sharedAttack >= set.littleShared;
        const bool fromAttacks = timed;
        if (! timed && v.sharedLow >= set.littleShared)
        {
            double lowTau = 0.0;
            const double p = timing (bLo, bHi, lowTau);
            if (std::abs (p) >= 0.15) { tau = lowTau; timed = true; }
        }
        if (! timed) tau = 0.0;   // (no clear timing: the low end is judged as it stands)
        // level 2, polarity in the low end, lined up by that offset (+1: the same way up)
        double num = 0.0, den = 0.0;
        for (int k = bLo; k <= bHi; ++k)
        {
            const double ang = 2.0 * std::numbers::pi * k * tau / fftSize;
            num += coh[(size_t) k] * std::real (sxr[(size_t) k] * std::complex<double> (std::cos (ang), std::sin (ang)));
            den += coh[(size_t) k] * std::abs (sxr[(size_t) k]);
        }
        v.lowPolarity = den > 0.0 ? std::clamp (num / den, -1.0, 1.0) : 0.0;
        // together: each says how it is turned, weighted by how much it shares
        const double wA = fromAttacks ? v.sharedAttack : 0.0, wL = v.sharedLow;
        v.score = wA + wL > 0.0 ? (wA * v.attackPolarity + wL * v.lowPolarity) / (wA + wL) : 0.0;
        v.shared = std::max (wA, wL);
        const bool contradict = fromAttacks && v.sharedLow >= set.littleShared && std::abs (v.attackPolarity) >= 0.3
                             && std::abs (v.lowPolarity) >= 0.3 && v.attackPolarity * v.lowPolarity < 0.0;
        v.confidence = std::clamp (std::abs (v.score) * std::min (1.0, std::sqrt (v.shared / 0.25)), 0.0, 1.0);
        v.reason = v.shared < set.littleShared ? Reason::littleShared : contradict ? Reason::disagree : Reason::none;
        v.sure = v.reason == Reason::none && v.confidence >= set.sureAt;
        v.timed = timed; v.fromAttacks = fromAttacks; v.tau = tau;
        return v;
    }
};
}

double Scan::Biquad::run (double v) noexcept
{
    const double y = b0 * v + z1;
    z1 = b1 * v - a1 * y + z2;
    z2 = b2 * v - a2 * y;
    return y;
}

// (1.3.0) the two levels' running summaries
struct Scan::Spectral
{
    int bins = fftSize / 2 + 1;
    signalsmith::linear::Pow2FFT<double> fft { (size_t) fftSize };
    std::vector<double> window;
    std::vector<Biquad> aa1, aa2;              // per signal: the low-pass before taking it down to ~12 kHz
    std::vector<double> now;                   // per signal: its low-passed sample now
    std::vector<double> ring;                  // signals x fftSize (decimated)
    int at = 0, sinceHop = 0, filled = 0;
    std::vector<std::complex<double>> in, out, spec;   // spec: signals x bins (this hop)
    std::vector<double> sLL, sRR, sLR;         // tracks x bins
    std::vector<std::complex<double>> cLR;     // (1.4.0) a stereo track's left against its right: tracks x bins
    // against each side of the reference (a stereo reference: its two mics hear each drum at different times, so
    // their sum would smear the attacks; a mono one: side 0 only): side x tracks x bins
    std::vector<double> rr;
    std::vector<std::complex<double>> xL, xR;
    std::vector<double> slow;                  // per track: its recent level (hits)
    double slowRef = 0.0;
    // (1.5.0) the same sums over each track's own hits only, and what finds them: its level against the reference's
    // (dB), its usual (a floor: falls in ~0.2 s, rises in ~8 s), whether an own hit lasts now, how many there were
    std::vector<double> oLL, oRR, oLR, orr;
    std::vector<std::complex<double>> ocLR, oxL, oxR;
    std::vector<double> ratioFloor, ownPeak;
    std::vector<char> floorSet, ownNow;
    std::vector<int> ownHits, ownFrames;
    std::vector<int> unheard;                  // per track: decimated samples until a gap leaves the window
};

void Scan::start (double sampleRate, const std::vector<bool>& stereoTracks, int reference, Settings settings)
{
    set = settings;
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    stereo = stereoTracks;
    ref = reference >= 0 && reference < (int) stereo.size() ? reference : -1;
    firstSignal.assign (stereo.size(), 0);
    signals = 0;
    for (size_t t = 0; t < stereo.size(); ++t) { firstSignal[t] = signals; signals += stereo[t] ? 2 : 1; }
    frame = std::max (64, (int) std::lround (256.0 * rate / 48000.0));
    decimate = std::max (1, (int) std::lround (rate / 12000.0));   // (the band ends near 800 Hz: 12 kHz is plenty)
    phase = 0; inFrame = 0;
    slowLevel.assign (stereo.size(), 0.0);
    trackFrame.assign (stereo.size(), 0.0);
    auto make = [&] (double hz, bool high)
    {
        Biquad b;
        design (hz, rate, high, b.b0, b.b1, b.b2, b.a1, b.a2);
        return std::vector<Biquad> ((size_t) signals, b);
    };
    hp1 = make (set.lowHz, true); hp2 = hp1;
    lp1 = make (set.highHz, false); lp2 = lp1;
    x.assign ((size_t) signals, 0.0);
    const size_t n2 = (size_t) signals * (size_t) signals;
    frameCov.assign (n2, 0.0); hitCov.assign (n2, 0.0); allCov.assign (n2, 0.0);
    frameEnergy.assign ((size_t) signals, 0.0);
    hitSeconds.assign ((size_t) signals, 0.0); allSeconds.assign ((size_t) signals, 0.0);
    heardFrame.assign ((size_t) signals, 1);
    lags = std::min (ringSize / 2 - 2, (int) std::lround (set.maxOffsetMs * 0.001 * rate / decimate));
    ringAt = 0;
    ring.assign (stereo.size() * ringSize, 0.0);
    const size_t nx = stereo.size() * (size_t) (2 * lags + 1);
    frameXc.assign (nx, 0.0); hitXc.assign (nx, 0.0); allXc.assign (nx, 0.0);
    frameXe.assign (stereo.size(), 0.0); allXe.assign (stereo.size(), 0.0); hitXe.assign (stereo.size(), 0.0);
    frameRe = allRe = hitRe = 0.0;
    // (1.3.0) the two levels
    sp.reset();
    if (ref >= 0)
    {
        sp = std::make_shared<Spectral>();
        auto& s = *sp;
        s.window.resize (fftSize);
        for (int i = 0; i < fftSize; ++i) s.window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (i + 0.5) / fftSize);
        Biquad aa;
        design (0.42 * rate / decimate, rate, false, aa.b0, aa.b1, aa.b2, aa.a1, aa.a2);
        s.aa1.assign ((size_t) signals, aa); s.aa2 = s.aa1;
        s.now.assign ((size_t) signals, 0.0);
        s.ring.assign ((size_t) signals * fftSize, 0.0);
        s.in.resize (fftSize); s.out.resize (fftSize);
        s.spec.assign ((size_t) signals * (size_t) s.bins, {});
        const size_t tb = stereo.size() * (size_t) s.bins;
        s.sLL.assign (tb, 0.0); s.sRR.assign (tb, 0.0); s.sLR.assign (tb, 0.0); s.cLR.assign (tb, {}); s.rr.assign (2 * tb, 0.0);
        s.xL.assign (2 * tb, {}); s.xR.assign (2 * tb, {});
        s.slow.assign (stereo.size(), 0.0);
        s.unheard.assign (stereo.size(), 0);
        s.oLL.assign (tb, 0.0); s.oRR.assign (tb, 0.0); s.oLR.assign (tb, 0.0); s.ocLR.assign (tb, {}); s.orr.assign (2 * tb, 0.0);
        s.oxL.assign (2 * tb, {}); s.oxR.assign (2 * tb, {});
        s.ratioFloor.assign (stereo.size(), 0.0); s.ownPeak.assign (stereo.size(), 0.0);
        s.floorSet.assign (stereo.size(), 0); s.ownNow.assign (stereo.size(), 0);
        s.ownHits.assign (stereo.size(), 0); s.ownFrames.assign (stereo.size(), 0);
    }
}

void Scan::feed (const float* const* left, const float* const* right, int numFrames)
{
    const int nt = (int) stereo.size();
    for (int t = 0; t < nt; ++t)
        if (left[t] == nullptr)
            for (int k = 0; k < (stereo[t] ? 2 : 1); ++k) heardFrame[(size_t) (firstSignal[t] + k)] = 0;
    for (int i = 0; i < numFrames; ++i)
    {
        for (int t = 0; t < nt; ++t)
        {
            const int a = firstSignal[t];
            const float* l = left[t];
            const float* r = stereo[t] ? (right[t] != nullptr ? right[t] : l) : nullptr;
            for (int k = 0; k < (stereo[t] ? 2 : 1); ++k)
            {
                const size_t s = (size_t) (a + k);
                const double v = l == nullptr ? 0.0 : (double) (k == 0 ? l[i] : r[i]);
                x[s] = lp2[s].run (lp1[s].run (hp2[s].run (hp1[s].run (v))));
                if (sp != nullptr) sp->now[s] = sp->aa2[s].run (sp->aa1[s].run (v));
            }
        }
        if (++phase >= decimate)
        {
            phase = 0;
            if (sp != nullptr)   // (1.3.0) the two levels' ~12 kHz copy, a spectrum every hop
            {
                auto& s = *sp;
                s.at = (s.at + 1) % fftSize;
                for (int a = 0; a < signals; ++a) s.ring[(size_t) a * fftSize + (size_t) s.at] = s.now[(size_t) a];
                for (int t = 0; t < nt; ++t)
                {
                    if (left[t] == nullptr) s.unheard[(size_t) t] = fftSize;
                    else if (s.unheard[(size_t) t] > 0) --s.unheard[(size_t) t];
                }
                s.filled = std::min (fftSize, s.filled + 1);
                if (++s.sinceHop >= hop && s.filled >= fftSize) { s.sinceHop = 0; spectralStep(); }
            }
            for (int a = 0; a < signals; ++a)
            {
                const double xa = x[(size_t) a];
                double* row = &frameCov[(size_t) a * (size_t) signals];
                for (int b = a; b < signals; ++b) row[b] += xa * x[(size_t) b];
            }
            // (1.2.0) the time offsets: a track's sample from `lags` ago against the reference at every shift around it
            if (ref >= 0)
            {
                const int mask = ringSize - 1;
                ringAt = (ringAt + 1) & mask;
                for (int t = 0; t < nt; ++t)
                {
                    const int a = firstSignal[(size_t) t];
                    ring[(size_t) t * ringSize + (size_t) ringAt] = x[(size_t) a] + (stereo[(size_t) t] ? x[(size_t) a + 1] : 0.0);
                }
                const double* rr = &ring[(size_t) ref * ringSize];
                const int centre = (ringAt - lags) & mask;
                const double rc = rr[centre];
                frameRe += rc * rc;
                const int width = 2 * lags + 1;
                for (int t = 0; t < nt; ++t)
                {
                    if (t == ref) continue;
                    const double xd = ring[(size_t) t * ringSize + (size_t) centre];
                    frameXe[(size_t) t] += xd * xd;
                    double* xc = &frameXc[(size_t) t * (size_t) width];
                    // shift k: the reference k samples before the track's (k > 0: the track is later)
                    for (int k = -lags; k <= lags; ++k) xc[k + lags] += xd * rr[(centre - k) & mask];
                }
            }
        }
        if (++inFrame >= frame) { endFrame(); inFrame = 0; }
    }
}

void Scan::endFrame()
{
    // each track's own level this frame; a hit: any track's level jumps 3 dB above its own recent average (1.1.0: so a
    // quiet tom's hits count, not only the kick's and snare's)
    const double samples = (double) std::max (1, frame / decimate);
    const double floor = 1.0e-13;   // (about -130 dBFS in the band: nothing there)
    bool sound = false, hit = false;
    const double coeff = std::exp (-frameSeconds() / 0.2);
    for (size_t t = 0; t < stereo.size(); ++t)
    {
        double e = 0.0;
        bool heard = true;
        for (int k = 0; k < (stereo[t] ? 2 : 1); ++k)
        {
            const int a = firstSignal[t] + k;
            heard = heard && heardFrame[(size_t) a];
            e += frameCov[(size_t) a * (size_t) signals + (size_t) a];
        }
        e = heard ? e / samples : 0.0;
        trackFrame[t] = e;
        if (e <= floor) { slowLevel[t] *= coeff; continue; }
        sound = true;
        hit = hit || e > 2.0 * slowLevel[t];
        slowLevel[t] = coeff * slowLevel[t] + (1.0 - coeff) * e;
    }
    if (sound)
        for (int a = 0; a < signals; ++a)
        {
            if (! heardFrame[(size_t) a]) continue;
            const double own = frameCov[(size_t) a * (size_t) signals + (size_t) a] / samples;
            const bool present = own > floor;
            if (present) allSeconds[(size_t) a] += frameSeconds();
            if (present && hit) hitSeconds[(size_t) a] += frameSeconds();
            for (int b = a; b < signals; ++b)
            {
                if (! heardFrame[(size_t) b]) continue;
                const size_t i = (size_t) a * (size_t) signals + (size_t) b;
                allCov[i] += frameCov[i];
                if (hit) hitCov[i] += 3.0 * frameCov[i];   // (hits count more; the rest still counts)
            }
        }
    if (ref >= 0 && sound)
    {
        const size_t width = (size_t) (2 * lags + 1);
        const bool refHeard = heardFrame[(size_t) firstSignal[(size_t) ref]];
        for (size_t t = 0; t < stereo.size(); ++t)
        {
            if ((int) t == ref || ! refHeard || ! heardFrame[(size_t) firstSignal[t]]) continue;
            for (size_t k = 0; k < width; ++k)
            {
                allXc[t * width + k] += frameXc[t * width + k];
                if (hit) hitXc[t * width + k] += 3.0 * frameXc[t * width + k];
            }
            allXe[t] += frameXe[t];
            if (hit) hitXe[t] += 3.0 * frameXe[t];
        }
        allRe += frameRe;
        if (hit) hitRe += 3.0 * frameRe;
    }
    std::fill (frameXc.begin(), frameXc.end(), 0.0);
    std::fill (frameXe.begin(), frameXe.end(), 0.0);
    frameRe = 0.0;
    std::fill (frameCov.begin(), frameCov.end(), 0.0);
    std::fill (heardFrame.begin(), heardFrame.end(), (char) 1);
}

void Scan::spectralStep()
{
    auto& s = *sp;
    const int nt = (int) stereo.size(), B = s.bins;
    const double binHz = rate / decimate / fftSize;
    // each signal's spectrum (its last fftSize samples, windowed)
    for (int a = 0; a < signals; ++a)
    {
        const double* rg = &s.ring[(size_t) a * fftSize];
        for (int i = 0; i < fftSize; ++i) s.in[(size_t) i] = { rg[(size_t) ((s.at + 1 + i) % fftSize)] * s.window[(size_t) i], 0.0 };
        s.fft.fft (s.in.data(), s.out.data());
        std::copy (s.out.begin(), s.out.begin() + B, s.spec.begin() + (ptrdiff_t) a * B);
    }
    // the reference's (its sides summed), and each track's level now: hits weigh more
    const int ra = firstSignal[(size_t) ref];
    auto refAt = [&] (int k) { return s.spec[(size_t) ra * B + (size_t) k] + (stereo[(size_t) ref] ? s.spec[(size_t) (ra + 1) * B + (size_t) k] : std::complex<double> {}); };
    const int k0 = std::max (1, (int) (set.bodyLowHz / binHz)), k1 = std::min (B - 1, (int) (set.attackHighHz / binHz));
    double eRef = 0.0;
    for (int k = k0; k <= k1; ++k) eRef += std::norm (refAt (k));
    const double coeff = std::exp (-(double) hop * decimate / rate / 0.2);
    const bool refHit = eRef > 2.0 * s.slowRef;
    s.slowRef = coeff * s.slowRef + (1.0 - coeff) * eRef;
    if (s.unheard[(size_t) ref] > 0) return;
    for (int t = 0; t < nt; ++t)
    {
        const int a = firstSignal[(size_t) t];
        const bool st = stereo[(size_t) t];
        double e = 0.0;
        for (int k = k0; k <= k1; ++k)
            e += std::norm (s.spec[(size_t) a * B + (size_t) k] + (st ? s.spec[(size_t) (a + 1) * B + (size_t) k] : std::complex<double> {}));
        const bool hitNow = e > 2.0 * s.slow[(size_t) t];
        s.slow[(size_t) t] = coeff * s.slow[(size_t) t] + (1.0 - coeff) * e;
        if (s.unheard[(size_t) t] > 0 || (e <= 1.0e-18 && eRef <= 1.0e-18)) continue;
        const double w = 1.0 + 2.0 * ((hitNow || refHit) ? 1.0 : 0.0);
        // (1.5.0) its own hit? its level against the reference's well above its usual
        bool own = false;
        if (t != ref && e > 1.0e-18 && eRef > 1.0e-18)
        {
            const double db = 10.0 * std::log10 (e / eRef);
            auto& fl = s.ratioFloor[(size_t) t];
            if (! s.floorSet[(size_t) t]) { fl = db; s.floorSet[(size_t) t] = 1; }
            auto& on = s.ownNow[(size_t) t];
            // (it ends when it fades, when another drum strikes (the track's level against the reference falls
            // ownDropDb from this hit's peak: the reference heard more of something else), or after ownMaxSeconds: the
            // stick's moment and the drum's body, not what rings on under the next hits)
            auto& since = s.ownFrames[(size_t) t];
            auto& peak = s.ownPeak[(size_t) t];
            const double hopS0 = (double) hop * decimate / rate;
            if (on)
            {
                peak = std::max (peak, db);
                on = db > fl + set.ownHoldDb && db > peak - set.ownDropDb && ++since * hopS0 < set.ownMaxSeconds;
            }
            else if (hitNow && db > fl + set.ownAboveDb) { on = 1; since = 0; peak = db; ++s.ownHits[(size_t) t]; }
            own = on;
            const double hopS = (double) hop * decimate / rate;
            fl += (db - fl) * (1.0 - std::exp (-hopS / (db < fl ? 0.2 : 8.0)));
        }
        else if (t != ref) s.ownNow[(size_t) t] = 0;
        if (t == ref)   // (1.4.0) the reference: only its own two sides against each other
        {
            if (st)
                for (int k = 0; k < B; ++k)
                {
                    const auto L = s.spec[(size_t) a * B + (size_t) k], Rt = s.spec[(size_t) (a + 1) * B + (size_t) k];
                    const size_t i = (size_t) t * B + (size_t) k;
                    s.sLL[i] += w * std::norm (L); s.sRR[i] += w * std::norm (Rt);
                    s.sLR[i] += w * std::real (L * std::conj (Rt)); s.cLR[i] += w * L * std::conj (Rt);
                }
            continue;
        }
        const size_t tb = stereo.size() * (size_t) B;
        const int refSides = stereo[(size_t) ref] ? 2 : 1;
        for (int k = 0; k < B; ++k)
        {
            const auto L = s.spec[(size_t) a * B + (size_t) k];
            const size_t i = (size_t) t * B + (size_t) k;
            s.sLL[i] += w * std::norm (L);
            std::complex<double> Rt {};
            if (st)
            {
                Rt = s.spec[(size_t) (a + 1) * B + (size_t) k];
                s.sRR[i] += w * std::norm (Rt);
                s.sLR[i] += w * std::real (L * std::conj (Rt));
                s.cLR[i] += w * L * std::conj (Rt);
            }
            for (int q = 0; q < refSides; ++q)
            {
                const auto R = s.spec[(size_t) (ra + q) * B + (size_t) k];
                s.xL[(size_t) q * tb + i] += w * L * std::conj (R);
                s.rr[(size_t) q * tb + i] += w * std::norm (R);
                if (st) s.xR[(size_t) q * tb + i] += w * Rt * std::conj (R);
            }
            if (own)   // (1.5.0) the same, over its own hits only
            {
                s.oLL[i] += std::norm (L);
                if (st) { s.oRR[i] += std::norm (Rt); s.oLR[i] += std::real (L * std::conj (Rt)); s.ocLR[i] += L * std::conj (Rt); }
                for (int q = 0; q < refSides; ++q)
                {
                    const auto R = s.spec[(size_t) (ra + q) * B + (size_t) k];
                    s.oxL[(size_t) q * tb + i] += L * std::conj (R);
                    s.orr[(size_t) q * tb + i] += std::norm (R);
                    if (st) s.oxR[(size_t) q * tb + i] += Rt * std::conj (R);
                }
            }
        }
    }
}

float Scan::secondsHeard (int track) const noexcept
{
    if (track < 0 || track >= (int) stereo.size()) return 0.0f;
    return (float) hitSeconds[(size_t) firstSignal[(size_t) track]];
}

float Scan::secondsWithSound (int track) const noexcept
{
    if (track < 0 || track >= (int) stereo.size()) return 0.0f;
    return (float) allSeconds[(size_t) firstSignal[(size_t) track]];
}

std::vector<TrackResult> Scan::result() const
{
    const int nt = (int) stereo.size();
    std::vector<TrackResult> out ((size_t) nt);
    if (nt == 0) return out;
    // the covariance used: hits weighted up, everything with sound counted (full symmetric matrix)
    std::vector<double> c ((size_t) signals * (size_t) signals, 0.0);
    for (int a = 0; a < signals; ++a)
        for (int b = a; b < signals; ++b)
        {
            const size_t i = (size_t) a * (size_t) signals + (size_t) b;
            const double v = allCov[i] + hitCov[i];
            c[i] = v; c[(size_t) b * (size_t) signals + (size_t) a] = v;
        }
    // every track brought to the same level (1.1.0): its signals scaled by 1 / sqrt (its energy); a stereo track's two
    // sides keep their balance
    {
        std::vector<double> scale ((size_t) signals, 1.0);
        for (int t = 0; t < nt; ++t)
        {
            const int a = firstSignal[(size_t) t], n = stereo[(size_t) t] ? 2 : 1;
            double e = 0.0;
            for (int k = 0; k < n; ++k) e += c[(size_t) (a + k) * (size_t) signals + (size_t) (a + k)];
            for (int k = 0; k < n; ++k) scale[(size_t) (a + k)] = e > 0.0 ? 1.0 / std::sqrt (e) : 0.0;
        }
        for (int a = 0; a < signals; ++a)
            for (int b = 0; b < signals; ++b) c[(size_t) a * (size_t) signals + (size_t) b] *= scale[(size_t) a] * scale[(size_t) b];
    }
    auto cov = [&] (int a, int b) { return c[(size_t) a * (size_t) signals + (size_t) b]; };

    // which tracks take part, and the sign options each has: (left, right) for stereo
    struct Option { int l, r; };
    std::vector<std::vector<Option>> options ((size_t) nt);
    std::vector<char> active ((size_t) nt, 0);
    for (int t = 0; t < nt; ++t)
    {
        auto& r = out[(size_t) t];
        const int a = firstSignal[(size_t) t];
        const double heard = std::max (hitSeconds[(size_t) a], allSeconds[(size_t) a] / 3.0);
        r.hasSignal = heard >= set.minSeconds && cov (a, a) > 0.0;
        {   // its level in the band while it sounds (from the raw energy, before the level-matching)
            double e = 0.0;
            for (int k = 0; k < (stereo[(size_t) t] ? 2 : 1); ++k) e += allCov[(size_t) (a + k) * (size_t) signals + (size_t) (a + k)];
            const double n = allSeconds[(size_t) a] * rate / decimate;
            r.levelDb = e > 0.0 && n > 0.0 ? (float) (10.0 * std::log10 (e / n)) : -200.0f;
            r.quiet = r.hasSignal && r.levelDb < set.quietBelowDb;
        }
        if (stereo[(size_t) t] && cov (a, a) > 0.0 && cov (a + 1, a + 1) > 0.0)
            r.leftRight = (float) (cov (a, a + 1) / std::sqrt (cov (a, a) * cov (a + 1, a + 1)));
        active[(size_t) t] = r.hasSignal;
        const bool split = stereo[(size_t) t] && r.leftRight < set.splitBelow;
        if (! stereo[(size_t) t]) options[(size_t) t] = { { 1, 1 }, { -1, -1 } };
        else if (split) options[(size_t) t] = { { 1, -1 }, { -1, 1 } };
        else options[(size_t) t] = { { 1, 1 }, { -1, -1 } };
    }
    int fixed = ref >= 0 && active[(size_t) ref] ? ref : -1;
    if (fixed < 0) for (int t = 0; t < nt && fixed < 0; ++t) if (active[(size_t) t]) fixed = t;

    std::vector<int> choice ((size_t) nt, 0);
    std::vector<double> sign ((size_t) signals, 0.0);   // 0: not taking part
    auto setSigns = [&]
    {
        for (int t = 0; t < nt; ++t)
        {
            const int a = firstSignal[(size_t) t];
            const Option o = options[(size_t) t][(size_t) choice[(size_t) t]];
            sign[(size_t) a] = active[(size_t) t] ? o.l : 0;
            if (stereo[(size_t) t]) sign[(size_t) a + 1] = active[(size_t) t] ? o.r : 0;
        }
    };
    auto objective = [&]
    {
        double f = 0.0;
        for (int a = 0; a < signals; ++a)
        {
            if (sign[(size_t) a] == 0.0) continue;
            for (int b = 0; b < signals; ++b) f += sign[(size_t) a] * sign[(size_t) b] * cov (a, b);
        }
        return f;
    };
    std::vector<int> free;
    for (int t = 0; t < nt; ++t) if (active[(size_t) t] && t != fixed) free.push_back (t);
    if (free.size() <= 16)
    {
        double best = -1.0e300;
        int bestMask = 0;
        for (int mask = 0; mask < (1 << free.size()); ++mask)
        {
            for (size_t k = 0; k < free.size(); ++k) choice[(size_t) free[k]] = (mask >> k) & 1;
            setSigns();
            const double f = objective();
            if (f > best) { best = f; bestMask = mask; }
        }
        for (size_t k = 0; k < free.size(); ++k) choice[(size_t) free[k]] = (bestMask >> k) & 1;
    }
    else   // many tracks: improve one at a time until nothing helps
    {
        setSigns();
        double f = objective();
        for (bool better = true; better;)
        {
            better = false;
            for (int t : free)
            {
                choice[(size_t) t] ^= 1; setSigns();
                const double g = objective();
                if (g > f + 1e-12) { f = g; better = true; } else { choice[(size_t) t] ^= 1; setSigns(); }
            }
        }
    }
    setSigns();
    const double fBest = objective();

    for (int t = 0; t < nt; ++t)
    {
        auto& r = out[(size_t) t];
        if (! active[(size_t) t]) continue;
        const int a = firstSignal[(size_t) t], n = stereo[(size_t) t] ? 2 : 1;
        double cross = 0.0, own = 0.0, rest = 0.0;
        for (int i = 0; i < signals; ++i)
            for (int j = 0; j < signals; ++j)
            {
                const double v = sign[(size_t) i] * sign[(size_t) j] * cov (i, j);
                const bool inI = i >= a && i < a + n, inJ = j >= a && j < a + n;
                if (inI && inJ) own += v;
                else if (! inI && ! inJ) rest += v;
                else if (inI) cross += v;
            }
        r.confidence = own > 0.0 && rest > 0.0 ? (float) std::clamp (cross / std::sqrt (own * rest), -1.0, 1.0) : 0.0f;
        r.sure = r.confidence >= set.sureAt;
        // the low end without this track's proposal (the track as it was: its other option)
        const int keep = choice[(size_t) t];
        choice[(size_t) t] = keep ^ 1; setSigns();
        const double fOther = objective();
        choice[(size_t) t] = keep; setSigns();
        r.lowGainDb = fOther > 0.0 && fBest > 0.0 ? (float) (10.0 * std::log10 (fBest / fOther)) : 0.0f;

        Option o = options[(size_t) t][(size_t) keep];
        const bool split = o.l != o.r;
        if (! split && ! r.sure && t != fixed) o = { 1, 1 };   // not sure: leave it as it is
        if (o.l == 1 && o.r == 1) { r.invert = false; r.side = Side::both; }
        else if (o.l == -1 && o.r == -1) { r.invert = true; r.side = Side::both; }
        else { r.invert = true; r.side = o.l == -1 ? Side::left : Side::right; }
        if (t == fixed) r.sure = true;
    }
    // (1.3.0) the two levels: with a reference, each track's polarity at its own offset, where it shares sound
    if (sp != nullptr && ref >= 0 && active[(size_t) ref])
    {
        auto& S = *sp;
        const int B = S.bins;
        const double decRate = rate / decimate;
        PairJudge J;
        J.prepare (set, decRate, fftSize);
        const size_t tb = stereo.size() * (size_t) B;
        const int refSides = stereo[(size_t) ref] ? 2 : 1;
        // (1.4.0) a stereo track's two sides against each other
        auto sidesOf = [&] (int t)
        {
            for (int k = 0; k < B; ++k)
            {
                const size_t i = (size_t) t * B + (size_t) k;
                J.sxx[(size_t) k] = S.sLL[i]; J.srr[(size_t) k] = S.sRR[i]; J.sxr[(size_t) k] = S.cLR[i];
            }
            return J.judge();
        };
        // a track (a split one: its right side counted upside down) against one side of the reference
        // (1.5.0) own: over the track's own hits only
        auto against = [&] (int t, int q, bool split, bool own = false)
        {
            const auto& LL = own ? S.oLL : S.sLL; const auto& RR = own ? S.oRR : S.sRR; const auto& LR = own ? S.oLR : S.sLR;
            const auto& XL = own ? S.oxL : S.xL; const auto& XR = own ? S.oxR : S.xR; const auto& RRf = own ? S.orr : S.rr;
            const bool st = stereo[(size_t) t];
            const double side = split ? -1.0 : 1.0;
            for (int k = 0; k < B; ++k)
            {
                const size_t i = (size_t) t * B + (size_t) k, iq = (size_t) q * tb + i;
                J.sxx[(size_t) k] = LL[i] + (st ? RR[i] + 2.0 * side * LR[i] : 0.0);
                J.sxr[(size_t) k] = XL[iq] + (st ? side * XR[iq] : std::complex<double> {});
                J.srr[(size_t) k] = RRf[iq];
            }
            return J.judge();
        };
        // how much a track shares with one side of the reference (a stereo reference: its two mics hear each drum at
        // different times, so the side sharing more is used)
        auto shareWith = [&] (int t, int q, bool split, bool own = false)
        {
            const auto& LL = own ? S.oLL : S.sLL; const auto& RR = own ? S.oRR : S.sRR; const auto& LR = own ? S.oLR : S.sLR;
            const auto& XL = own ? S.oxL : S.xL; const auto& XR = own ? S.oxR : S.xR; const auto& RRf = own ? S.orr : S.rr;
            const bool st = stereo[(size_t) t];
            const double side = split ? -1.0 : 1.0;
            double share = 0.0, xx = 0.0, rr = 0.0;
            for (int k = J.bLo; k <= J.aHi; ++k)
            {
                const size_t i = (size_t) t * B + (size_t) k, iq = (size_t) q * tb + i;
                const auto x = XL[iq] + (st ? side * XR[iq] : std::complex<double> {});
                share += std::abs (x); xx += LL[i] + (st ? RR[i] + 2.0 * side * LR[i] : 0.0); rr += RRf[iq];
            }
            return xx > 0.0 && rr > 0.0 ? share / std::sqrt (xx * rr) : 0.0;
        };
        // every stereo track's (and the reference's) sides: opposite when they share enough and one is clearly upside
        // down against the other; too little shared: the level-0 left-right correlation decides, as before
        std::vector<char> split ((size_t) nt, 0);
        for (int t = 0; t < nt; ++t)
        {
            auto& r = out[(size_t) t];
            if (! stereo[(size_t) t] || ! r.hasSignal) continue;
            const PairVerdict v = sidesOf (t);
            r.sidesKnown = v.sure;
            r.sidesOpposite = v.sure && v.score < 0.0;
            r.sidesConfidence = (float) v.confidence;
            r.sidesOffsetMs = v.timed ? (float) (v.tau / decRate * 1000.0) : 0.0f;
            split[(size_t) t] = v.reason == Reason::none ? r.sidesOpposite : r.leftRight < set.splitBelow;
        }
        // the reference's own sides opposite: the one that disagrees with most of the other tracks (as they are) flips
        int refFlip = -1;   // 0 its left side, 1 its right
        if (refSides == 2 && out[(size_t) ref].sidesOpposite)
        {
            double vote = 0.0;   // + the others side with its left
            for (int t = 0; t < nt; ++t)
            {
                if (t == ref || ! out[(size_t) t].hasSignal) continue;
                const PairVerdict l = against (t, 0, split[(size_t) t]);
                const PairVerdict rgt = against (t, 1, split[(size_t) t]);
                vote += l.shared * l.score - rgt.shared * rgt.score;
            }
            refFlip = vote >= 0.0 ? 1 : 0;
        }
        for (int t = 0; t < nt; ++t)
        {
            auto& r = out[(size_t) t];
            if (t == ref)
            {
                r.reason = Reason::none; r.sure = true;
                r.invert = refFlip >= 0;
                r.side = refFlip == 0 ? Side::left : refFlip == 1 ? Side::right : Side::both;
                if (refFlip >= 0) r.confidence = r.sidesConfidence;
                continue;
            }
            if (! r.hasSignal) { r.reason = Reason::noSignal; r.sure = false; r.invert = false; continue; }
            const bool sp2 = split[(size_t) t];
            const double side = sp2 ? -1.0 : 1.0;
            int bestSide = 0; double bestShare = -1.0;
            for (int q = 0; q < refSides; ++q)
            {
                const double share = shareWith (t, q, sp2);
                if (share > bestShare) { bestShare = share; bestSide = q; }
            }
            PairVerdict v = against (t, bestSide, sp2);
            // (1.5.0) enough of its own hits: they decide (when they are clear), not the spill around them
            r.ownHits = S.ownHits[(size_t) t];
            if (r.ownHits >= set.ownHitsNeeded)
            {
                int ownSide = 0; double ownShare = -1.0;
                for (int q = 0; q < refSides; ++q)
                {
                    const double share = shareWith (t, q, sp2, true);
                    if (share > ownShare) { ownShare = share; ownSide = q; }
                }
                const PairVerdict o = against (t, ownSide, sp2, true);
                if (o.sure) { v = o; bestSide = ownSide; r.fromOwnHits = true; }
            }
            if (bestSide == refFlip) { v.score = -v.score; v.attackPolarity = -v.attackPolarity; v.lowPolarity = -v.lowPolarity; }
            r.sharedAttack = (float) v.sharedAttack;
            r.sharedLow = (float) v.sharedLow;
            r.attackPolarity = (float) v.attackPolarity;
            r.lowPolarity = (float) v.lowPolarity;
            r.confidence = (float) v.confidence;
            r.reason = v.reason;
            r.sure = v.sure;
            const bool flip = v.score < 0.0;
            if (r.sure || sp2)
            {
                const int sl = flip ? -1 : 1, sr = (int) (flip ? -side : side);
                if (sl == 1 && sr == 1) { r.invert = false; r.side = Side::both; }
                else if (sl == -1 && sr == -1) { r.invert = true; r.side = Side::both; }
                else { r.invert = true; r.side = sl == -1 ? Side::left : Side::right; }
            }
            else { r.invert = false; r.side = Side::both; }
            r.offsetKnown = v.timed;
            r.offsetMs = v.timed ? (float) (v.tau / decRate * 1000.0) : 0.0f;
            r.offsetCorrelation = (float) (v.fromAttacks ? v.attackPolarity : v.lowPolarity);
        }
        return out;   // (the level-0 offsets below are for runs without the two levels)
    }

    // (1.2.0) the time offsets, a readout: the shift where track and reference line up best (either way up)
    if (ref >= 0)
    {
        const int width = 2 * lags + 1;
        const double decRate = rate / decimate;
        for (int t = 0; t < nt; ++t)
        {
            auto& r = out[(size_t) t];
            if (t == ref || ! r.hasSignal) continue;
            const double* xc = &allXc[(size_t) t * (size_t) width];
            const double* hx = &hitXc[(size_t) t * (size_t) width];
            int best = lags;
            for (int k = 0; k < width; ++k) if (std::abs (xc[k] + hx[k]) > std::abs (xc[best] + hx[best])) best = k;
            const double e = (allXe[(size_t) t] + hitXe[(size_t) t]) * (allRe + hitRe);
            if (e <= 0.0) continue;
            const double peak = xc[best] + hx[best];
            double shift = best - lags;
            if (best > 0 && best < width - 1)   // between samples: a parabola through the peak and its neighbours
            {
                const double y0 = std::abs (xc[best - 1] + hx[best - 1]), y1 = std::abs (peak), y2 = std::abs (xc[best + 1] + hx[best + 1]);
                const double d = y0 - 2.0 * y1 + y2;
                if (d < 0.0) shift += std::clamp (0.5 * (y0 - y2) / d, -0.5, 0.5);
            }
            r.offsetCorrelation = (float) std::clamp (peak / std::sqrt (e), -1.0, 1.0);
            r.offsetMs = (float) (shift / decRate * 1000.0);
            r.offsetKnown = std::abs (r.offsetCorrelation) >= set.sureAt;
        }
    }
    return out;
}
// ------------------------------------------------------------------------------------------------ PairWatch (1.4.0)
struct PairWatch::Impl
{
    // (the owner: it runs all the time, so it must stay light) spectra side by side, not overlapping: one every 85 ms
    static constexpr int fftSize = 1024, hop = 1024;
    int bins = fftSize / 2 + 1, decimate = 4, phase = 0, at = 0, filled = 0, sinceHop = 0, k0 = 1, k1 = 1;
    double rate = 48000.0, decay = 1.0, hopSeconds = 0.0, seconds = 0.0, slow = 0.0;
    std::unique_ptr<signalsmith::linear::Pow2FFT<double>> fft;
    std::vector<double> window, ring;           // 2 x fftSize (decimated)
    double aa[2][2][4] {};                      // the low-pass before taking it down: per side, two stages (b0 b1 b2 a1 a2 in coef)
    double coef[5] {};
    double sum[2] {};                           // (light: the samples of each step summed, then filtered at ~12 kHz)
    std::vector<std::complex<double>> in, outL, outR;
    PairJudge judge;                            // its sxx (left), srr (right), sxr (left x right) are the running sums

    double run (int side, double v) noexcept
    {
        for (int st = 0; st < 2; ++st)
        {
            double* z = aa[side][st];
            const double y = coef[0] * v + z[0];
            z[0] = coef[1] * v - coef[3] * y + z[1];
            z[1] = coef[2] * v - coef[4] * y;
            v = y;
        }
        return v;
    }

    void step() noexcept
    {
        double quiet = 0.0;   // (silence, a stopped song: no spectra at all)
        for (int i = 0; i < 2 * fftSize; ++i) quiet += ring[(size_t) i] * ring[(size_t) i];
        if (quiet <= 1.0e-8) return;   // (about -110 dBFS)
        for (int side = 0; side < 2; ++side)
        {
            const double* rg = &ring[(size_t) side * fftSize];
            for (int i = 0; i < fftSize; ++i) in[(size_t) i] = { rg[(size_t) ((at + 1 + i) % fftSize)] * window[(size_t) i], 0.0 };
            fft->fft (in.data(), side == 0 ? outL.data() : outR.data());
        }
        double e = 0.0;
        for (int k = k0; k <= k1; ++k) e += std::norm (outL[(size_t) k]) + std::norm (outR[(size_t) k]);
        const double coeff = std::exp (-hopSeconds / 0.2);
        const bool hit = e > 2.0 * slow;
        slow = coeff * slow + (1.0 - coeff) * e;
        if (e <= 1.0e-6) return;   // (about -110 dBFS: silence changes nothing)
        const double w = hit ? 3.0 : 1.0;
        for (int k = 0; k < bins; ++k)
        {
            const auto L = outL[(size_t) k], R = outR[(size_t) k];
            judge.sxx[(size_t) k] = decay * judge.sxx[(size_t) k] + w * std::norm (L);
            judge.srr[(size_t) k] = decay * judge.srr[(size_t) k] + w * std::norm (R);
            judge.sxr[(size_t) k] = decay * judge.sxr[(size_t) k] + w * L * std::conj (R);
        }
        seconds = std::min (seconds + hopSeconds, 3600.0);
    }
};

void PairWatch::start (double sampleRate, Settings settings, float memorySeconds)
{
    impl = std::make_shared<Impl>();
    auto& m = *impl;
    m.rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    m.decimate = std::max (1, (int) std::lround (m.rate / 12000.0));
    const double decRate = m.rate / m.decimate;
    m.hopSeconds = Impl::hop / decRate;
    m.decay = std::exp (-m.hopSeconds / std::max (0.5, (double) memorySeconds));
    design (0.38 * decRate, decRate, false, m.coef[0], m.coef[1], m.coef[2], m.coef[3], m.coef[4]);   // (at the lower rate: cheap)
    m.fft = std::make_unique<signalsmith::linear::Pow2FFT<double>> ((size_t) Impl::fftSize);
    m.window.resize (Impl::fftSize);
    for (int i = 0; i < Impl::fftSize; ++i) m.window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (i + 0.5) / Impl::fftSize);
    m.ring.assign (2 * (size_t) Impl::fftSize, 0.0);
    m.in.resize (Impl::fftSize); m.outL.resize (Impl::fftSize); m.outR.resize (Impl::fftSize);
    m.judge.prepare (settings, decRate, Impl::fftSize);
    const double binHz = decRate / Impl::fftSize;
    m.k0 = std::max (1, (int) (settings.bodyLowHz / binHz));
    m.k1 = std::min (m.bins - 1, (int) (settings.attackHighHz / binHz));
}

void PairWatch::reset()
{
    if (impl == nullptr) return;
    auto& m = *impl;
    std::fill (m.judge.sxx.begin(), m.judge.sxx.end(), 0.0);
    std::fill (m.judge.srr.begin(), m.judge.srr.end(), 0.0);
    std::fill (m.judge.sxr.begin(), m.judge.sxr.end(), std::complex<double> {});
    m.seconds = 0.0;
}

void PairWatch::feed (const float* left, const float* right, int numFrames)
{
    if (impl == nullptr || left == nullptr || right == nullptr) return;
    auto& m = *impl;
    for (int i = 0; i < numFrames; ++i)
    {
        m.sum[0] += left[i];
        m.sum[1] += right[i];
        if (++m.phase < m.decimate) continue;
        m.phase = 0;
        m.at = (m.at + 1) % Impl::fftSize;
        m.ring[(size_t) m.at] = m.run (0, m.sum[0] / m.decimate);
        m.ring[(size_t) Impl::fftSize + (size_t) m.at] = m.run (1, m.sum[1] / m.decimate);
        m.sum[0] = m.sum[1] = 0.0;
        m.filled = std::min (Impl::fftSize, m.filled + 1);
        if (++m.sinceHop >= Impl::hop && m.filled >= Impl::fftSize) { m.sinceHop = 0; m.step(); }
    }
}

PairWatch::Verdict PairWatch::verdict()
{
    Verdict v;
    if (impl == nullptr) return v;
    auto& m = *impl;
    v.seconds = (float) m.seconds;
    if (m.seconds < minSeconds) return v;
    const PairVerdict p = m.judge.judge();
    v.known = p.sure;
    v.opposite = p.sure && p.score < 0.0;
    v.same = p.sure && p.score > 0.0;
    v.confidence = (float) p.confidence;
    v.offsetMs = p.timed ? (float) (p.tau / (m.rate / m.decimate) * 1000.0) : 0.0f;
    return v;
}
} // namespace ps
