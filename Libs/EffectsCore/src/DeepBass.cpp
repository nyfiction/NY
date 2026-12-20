// Deep Bass (1.13.0; liftsFor and responseDb 1.14.0): see include/EffectsCore/DeepBass.h for what it is and how it decides.
#include "EffectsCore/DeepBass.h"
#include "EffectsCore/Dsp.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

namespace fx
{
// ------------------------------------------------------------------------------------------------ the pitch
namespace
{
constexpr double clearDip = 0.20;        // a reading under this is a clear note
constexpr double firstDip = 0.12;        // the first dip this deep is the period (else the deepest)
constexpr double holdSeconds = 0.08;     // an unclear moment keeps the last note this long
constexpr double sameNote = 1.5;         // semitones: further than this, a reading must be heard again:
constexpr int againAtRest = 1;           //   once more for a note out of nothing (quick to start),
constexpr int againPlaying = 3;          //   three times within a note (an octaver's flickers to the octave are short)
constexpr double quietPower = 1e-6;      // quieter than -60 dBFS down there: no note
double semitones (double a, double b) { return 12.0 * std::log2 (a / b); }
} // namespace

double BassPitch::Section::run (double x)
{
    const double y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
}

void BassPitch::prepare (double rate)
{
    factor = std::max (1, (int) std::lround (rate / 4000.0));
    lowRate = rate / factor;
    // a fourth-order low-pass, also what keeps the decimated copy clean, and a high-pass under the lowest note
    const Biquad designs[3] { Biquad::lowPass (rate, 130.0), Biquad::lowPass (rate, 130.0), Biquad::highPass (rate, 28.0) };
    for (int i = 0; i < 3; ++i)
    {
        const auto& d = designs[i];
        filter[i] = { d.b0, d.b1, d.b2, d.a1, d.a2, 0, 0 };
    }
    longest = (int) std::ceil (lowRate / lowestHz) + 1;
    shortest = (int) std::floor (lowRate / highestHz);
    window = (int) std::lround (0.026 * lowRate);
    hop = std::max (1, (int) std::lround (0.005 * lowRate));
    holdReads = (int) std::lround (holdSeconds * lowRate / hop);
    ring.assign ((size_t) (window + longest), 0.0f);
    line.assign (ring.size(), 0.0f);
    dip.assign ((size_t) longest + 1, 1.0);
    reset();
}

void BassPitch::reset()
{
    for (auto& f : filter) f.s1 = f.s2 = 0;
    std::fill (ring.begin(), ring.end(), 0.0f);
    phase = at = sinceRead = heldReads = waited = 0;
    note = waiting = clear = 0;
    on = false;
}

bool BassPitch::push (float sample)
{
    const double low = filter[1].run (filter[0].run (filter[2].run (sample)));
    if (++phase < factor) return false;
    phase = 0;
    ring[(size_t) at] = (float) low;
    at = at + 1 == (int) ring.size() ? 0 : at + 1;
    if (++sinceRead < hop) return false;
    sinceRead = 0;
    read();
    return true;
}

void BassPitch::read()
{
    const int size = (int) ring.size();
    std::copy (ring.begin() + at, ring.end(), line.begin());
    std::copy (ring.begin(), ring.begin() + at, line.begin() + (size - at));
    double power = 0;
    for (int i = longest; i < size; ++i) power += (double) line[(size_t) i] * line[(size_t) i];
    power /= window;

    double best = 0, depth = 1;
    if (power > quietPower)
    {
        // YIN: how different the newest window is from itself a lag earlier, over the mean of that so far
        double sum = 0;
        dip[0] = 1;
        for (int lag = 1; lag <= longest; ++lag)
        {
            float d = 0;
            const float *x = line.data() + longest, *y = x - lag;
            for (int i = 0; i < window; ++i) { const float e = x[i] - y[i]; d += e * e; }
            sum += d;
            dip[(size_t) lag] = sum > 0 ? d * lag / sum : 1.0;
        }
        int lag = 0;
        for (int k = std::max (2, shortest); k < longest; ++k)
            if (dip[(size_t) k] < firstDip && dip[(size_t) k] <= dip[(size_t) k + 1]) { lag = k; break; }
        if (lag == 0)
        {
            lag = std::max (2, shortest);
            for (int k = lag; k < longest; ++k) if (dip[(size_t) k] < dip[(size_t) lag]) lag = k;
        }
        // a weak fundamental under a strong second harmonic dips at half the period too, but less deeply
        if (2 * lag + 2 < longest)
        {
            int twice = 2 * lag - 2;
            for (int k = twice; k <= 2 * lag + 2; ++k) if (dip[(size_t) k] < dip[(size_t) twice]) twice = k;
            if (dip[(size_t) lag] > 0.03 && dip[(size_t) twice] < 0.4 * dip[(size_t) lag]) lag = twice;
        }
        const double a = dip[(size_t) lag - 1], b = dip[(size_t) lag], c = dip[(size_t) lag + 1], curve = a - 2 * b + c;
        best = lowRate / (lag + (curve > 1e-9 ? std::clamp (0.5 * (a - c) / curve, -0.5, 0.5) : 0.0));
        depth = b;
    }
    clear = 1.0 - std::clamp (depth, 0.0, 1.0);

    if (best > 0 && depth < clearDip)
    {
        const bool known = on && note > 0 && std::abs (semitones (best, note)) < sameNote;
        waited = waited > 0 && std::abs (semitones (best, waiting)) < sameNote ? waited + 1 : 1;
        waiting = best;
        if (known || waited > (on ? againPlaying : againAtRest))
        {
            note = best;
            on = true;
            heldReads = waited = 0;
            return;
        }
    }
    else waited = 0;
    if (on && ++heldReads > holdReads) on = false;
}

// ------------------------------------------------------------------------------------------------ the effect
namespace
{
using namespace deep;

constexpr int partials = 12;
constexpr int step = 32;                   // samples between decisions
constexpr double lowestNote = 41.2034;     // a four-string bass's low E: nothing is added under it
constexpr double mostSubDb = 15.0, mostHarmonicDb = 12.0, mostBoomDb = 10.0;
constexpr double balanceDb[4] { 0.0, 0.0, -5.0, -10.0 };   // a real bass's partials 2-4 under its fundamental
constexpr double subAlone = 0.67;          // Sub over this goes past Boom (1.15.0: before, the knob did nothing from here up)
constexpr double boomFullHz = 82.4, boomEndHz = 110.0;     // Boom: the whole of it under E2, none from A2 up
// Smooth: a plucked string's partials fall evenly (the owner's basses: about 12 dB an octave from 150 Hz up); an
// octaver leaves holes and bumps and a tail that doesn't fall
constexpr double evenFromHz = 150.0, evenFallDb = 12.0, mostFillDb = 10.0, mostShaveDb = 18.0;
constexpr double gritDb = 12.0;            // what lies between the partials goes down by this at Smooth 100 %,
constexpr double tailHz = 900.0;           //   and the more the further over this
// Smooth leaves the balance of the mids against the bass as it was: both are measured either side of this, before and
// after Smooth alone, and a gentle shelf gives back what is left of the difference (the partials keep it themselves: decide())
constexpr double splitHz = 330.0, shelfHz = 330.0, mostBalanceDb = 12.0;
constexpr double halfwidth = 0.3;          // the partials' low-pass, as a share of the note's frequency
constexpr double tiny = 1e-9;

// One partial of one channel: the real and imaginary part, each through a third-order Butterworth low-pass (a one-pole
// and a state-variable section, both by the trapezoidal rule, so the cut-off may move while it runs)
struct Partial
{
    double one[2] {}, band[2] {}, low[2] {}, out[2] {};
    void clear() { *this = {}; }
    void run (double re, double im, double g)
    {
        const double in[2] { re, im }, h = 1.0 / (1.0 + g * (1.0 + g));   // (Q 1)
        for (int p = 0; p < 2; ++p)
        {
            const double v = (in[p] - one[p]) * g / (1.0 + g), x = v + one[p];
            one[p] = x + v;
            const double hi = (x - (1.0 + g) * band[p] - low[p]) * h, b = g * hi + band[p], l = g * b + low[p];
            band[p] = g * hi + b;
            low[p] = g * b + l;
            out[p] = l;
        }
    }
    double level() const { return 2.0 * std::sqrt (out[0] * out[0] + out[1] * out[1]); }
};

// eighth-order Butterworth low- and high-pass at splitHz (a strong partial 3 must not be heard as mids), and the power
// each lets through (smoothed)
struct Split
{
    struct Section
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
        void set (const Biquad& c) { b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2; s1 = s2 = 0; }
        double run (double x) { const double y = b0 * x + s1; s1 = b1 * x - a1 * y + s2; s2 = b2 * x - a2 * y; return y; }
    } lows[4], highs[4];
    double bass = 0, mids = 0;
    void prepare (double rate)
    {
        for (int i = 0; i < 4; ++i)
        {
            const double q = 0.5 / std::cos (pi * (2 * i + 1) / 16.0);
            lows[i].set (Biquad::lowPass (rate, splitHz, q));
            highs[i].set (Biquad::highPass (rate, splitHz, q));
        }
        bass = mids = 0;
    }
    void run (double x, double keep)
    {
        double l = x, h = x;
        for (auto& s : lows) l = s.run (l);
        for (auto& s : highs) h = s.run (h);
        bass = l * l + keep * (bass - l * l);
        mids = h * h + keep * (mids - h * h);
    }
    double ratioDb() const { return 10.0 * std::log10 ((mids + 1e-12) / (bass + 1e-12)); }
};

// a second-order high shelf (a state-variable section by the trapezoidal rule, so its gain may move while it runs);
// at 0 dB it is exactly nothing
struct Shelf
{
    struct Design
    {
        double a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
        void set (double rate, double hz, double gainDb)
        {
            const double a = std::pow (10.0, gainDb / 40.0), g = std::tan (pi * hz / rate) * std::sqrt (a), k = std::sqrt (2.0);
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            m0 = a * a;
            m1 = k * (1.0 - a) * a;
            m2 = 1.0 - a * a;
        }
    };
    double s1 = 0, s2 = 0;
    double run (double x, const Design& d)
    {
        const double v3 = x - s2, v1 = d.a1 * s1 + d.a2 * v3, v2 = s2 + d.a2 * s1 + d.a3 * v3;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        return d.m0 * x + d.m1 * v1 + d.m2 * v2;
    }
};

} // namespace

// what each partial is to be turned up or down by (the effect's own decision; a display asks it too)
deep::Lifts deep::liftsFor (double hz, const std::array<double, 12>& is, const Amounts& amounts)
{
    const auto [s, b, h, even] = amounts;
    std::array<double, partials> want {};
    // Smooth first: partials 2 up towards an even fall from the strongest of the first three
    const double top = std::max ({ is[0], is[1], is[2] });
    for (size_t k = 1; k < partials && even > 0; ++k)
    {
        const double f = hz * (double) (k + 1), fall = evenFallDb * std::max (0.0, std::log2 (f / evenFromHz));
        want[k] = even * std::clamp (top - fall - is[k], -mostShaveDb, k < 3 ? 0.0 : mostFillDb);
    }
    // but the mids' partials (over splitHz) only share out what they have: the even fall is moved up or down until
    // they add up to what they were (twice: one near the split moves only partly)
    for (int round = 0; round < 2 && even > 0; ++round)
    {
        double was = tiny * tiny, now = tiny * tiny;
        std::array<double, partials> share {};
        for (size_t k = 1; k < partials; ++k)
        {
            share[k] = 1.0 / (1.0 + std::pow (splitHz / (hz * (double) (k + 1)), 16.0));
            was += share[k] * std::pow (10.0, is[k] / 10.0);
            now += share[k] * std::pow (10.0, (is[k] + want[k]) / 10.0);
        }
        const double move = 10.0 * std::log10 (was / now);
        for (size_t k = 1; k < partials; ++k) want[k] += move * share[k];
    }
    const auto evenWant = want;
    // then Harmonics, from what that leaves
    for (size_t k = 1; k < 4 && h > 0; ++k)
        want[k] += std::clamp (h * (is[0] + balanceDb[k] - is[k] - want[k]), 0.0, mostHarmonicDb);
    // then the fundamental against them: Sub lifts a weak one (never a note under the low E), Boom holds a strong one
    const double strongest = std::max ({ is[1] + want[1], is[2] + want[2], is[3] + want[3] }), over = is[0] - strongest;
    double body = 0;   // partials 2-6 together
    for (size_t k = 1; k < 6; ++k) body += std::pow (10.0, (is[k] + want[k]) / 10.0);
    const double low = std::clamp (std::log2 (boomEndHz / hz) / std::log2 (boomEndHz / boomFullHz), 0.0, 1.0);
    double boomTo = 10.0 * std::log10 (body + tiny) - strongest + 6.0 - 12.0 * b;
    double subTo = -12.0 + 18.0 * s;
    // Sub asks for no more than Boom leaves, up to subAlone; from there on it raises Boom's line with it, all the way at 100 %
    boomTo += std::clamp ((s - subAlone) / (1.0 - subAlone), 0.0, 1.0) * std::max (0.0, subTo - boomTo);
    if (b > 0) subTo += low * std::min (0.0, boomTo - subTo);
    if (s > 0 && over < subTo) want[0] = std::min (subTo - over, mostSubDb) * std::clamp (semitones (hz, lowestNote) + 1.5, 0.0, 1.0);
    else if (b > 0 && over > boomTo) want[0] = -std::min (over - boomTo, mostBoomDb) * low;
    return { want, evenWant };
}

double deep::responseDb (double freq, double hz, const std::array<double, 12>& lifts, double smoothAmount, double shelf)
{
    using Complex = std::complex<double>;
    const double cut = 1.0 - std::pow (10.0, -gritDb * smoothAmount / 20.0);
    const Complex under = 1.0 / Complex (1.0, freq / tailHz);
    Complex sum = 1.0 + cut * (-1.0 + (1.0 - cut) * (under - 1.0));
    for (size_t k = 0; k < partials; ++k)
    {
        const double u = (freq - hz * (double) (k + 1)) / (halfwidth * hz);   // (each partial's low-pass, round its own frequency)
        const Complex pass = 1.0 / (Complex (1.0, u) * Complex (1.0 - u * u, u));
        sum += (std::pow (10.0, lifts[k] / 20.0) - 1.0 + cut) * pass;
    }
    return 20.0 * std::log10 (std::abs (sum) + tiny) + shelf * freq * freq / (freq * freq + shelfHz * shelfHz);
}

namespace
{
double approach (double seconds, double rate) { return std::exp (-1.0 / (seconds * rate)); }

class DeepBass final : public Effect, public DeepBassView
{
public:
    DeepBass() : Effect ("Deep Bass", { { "Sub", "%", 0, 100, 67, 0, {}, 0 },
                                         { "Boom", "%", 0, 100, 75, 0, {}, 0 },
                                         { "Harmonics", "%", 0, 100, 40, 0, {}, 0 },
                                         { "Smooth", "%", 0, 100, 60, 0, {}, 0 },
                                         { "Octave", "%", 0, 100, 0, 0, {}, 0 },
                                         { "Octave from", "Hz", 82.4f, 200, 82.4f, 0, {}, 1 } }) {}

    void prepare (double sampleRate, int channels, int) override
    {
        rate = sampleRate;
        pitch.prepare (rate);
        // the channels together first (what is measured), then each channel of its own if there are several
        taken.assign ((size_t) (channels > 1 ? channels + 1 : 1), {});
        tail.assign ((size_t) std::max (1, channels), 0.0);
        tailKeep = std::exp (-2 * pi * tailHz / rate);
        shelves.assign (tail.size(), {});
        powerKeep = approach (0.040, rate);
        levelKeep = approach (0.015, rate / step);
        liftUp = approach (0.020, rate / step);
        liftDown = approach (0.050, rate / step);
        glide = approach (0.006, rate / step);
        driftKeep = approach (0.008, rate / step);
        presenceUp = 1.0 / (0.015 * rate);
        presenceDown = 1.0 / (0.005 * rate);
        letGo = 1.0 / (0.080 * rate);
        reset();
    }

    void reset() override
    {
        pitch.reset();
        for (auto& t : taken) for (auto& p : t) p.clear();
        for (auto& l : levels) l = 0;
        for (int k = 0; k < partials; ++k) { liftNow[k] = 0; gain[k] = gainStep[k] = 0; shown[(size_t) k].store (0.0f); heardDb[(size_t) k].store (-120.0f); }
        for (auto& t : tail) t = 0;
        for (auto& l : shelves) l = {};
        monoShelf = {};
        design.set (rate, shelfHz, 0.0);
        for (auto* p : { &asIs, &smoothed, &given }) p->prepare (rate);
        monoTail = shelfDb = missing = 0;
        for (auto& g : evenGain) g = 0;
        for (auto& g : evenStep) g = 0;
        for (auto& l : evenLift) l = 0;
        for (auto& b : before) b = {};
        drift = ahead = aheadStep = dryCut = dryCutStep = 0;
        hz = turn = presence = octaveIn = octaveGain = octaveStep = lastAngle = halfTurn = 0;
        changing = running = false;
        counter = 0;
        shownHz.store (0.0f);
        shownOctave.store (0.0f);
        shownShelf.store (0.0f);
    }

    void process (Buffer& block) override
    {
        const int n = block.numFrames(), chans = std::min (block.numChannels(), taken.size() > 1 ? (int) taken.size() - 1 : 1);
        if (n <= 0 || chans <= 0) return;
        const bool wanted = get (sub) > 0 || get (boom) > 0 || get (harmonics) > 0 || get (smooth) > 0 || get (octave) > 0;
        if (! wanted && ! (running && adding()))
        {
            if (running) reset();   // (off: the input as it is; it starts afresh when turned on)
            return;
        }
        running = true;
        const bool apart = chans > 1;
        for (int i = 0; i < n; ++i)
        {
            double m = 0;
            for (int c = 0; c < chans; ++c) m += block.sampleAt (c, i);
            m /= chans;
            pitch.push ((float) m);
            if (--counter <= 0) { counter = step; decide(); }
            if (hz <= 0) continue;

            // the note far from the last one: out quickly, change, in again
            if (changing) presence = std::max (0.0, presence - presenceDown);
            else if (pitch.sounding()) presence = std::min (1.0, presence + presenceUp);
            else presence = std::max (0.0, presence - letGo);

            turn += 2 * pi * hz / rate;
            if (turn > 2 * pi) turn -= 2 * pi;
            std::array<double, partials> co, si;
            co[0] = std::cos (turn); si[0] = std::sin (turn);
            for (size_t k = 1; k < partials; ++k)
            {
                co[k] = co[k - 1] * co[0] - si[k - 1] * si[0];
                si[k] = si[k - 1] * co[0] + co[k - 1] * si[0];
            }
            for (int k = 0; k < partials; ++k) { gain[k] += gainStep[k]; evenGain[k] += evenStep[k]; }
            octaveGain += octaveStep;
            dryCut += dryCutStep;
            ahead += aheadStep;
            // the partials are put back a little ahead in angle: their low-pass is ~16 ms late, and a sliding note has
            // moved on by then
            std::array<double, partials> cb, sb;
            cb[0] = std::cos (turn + ahead); sb[0] = std::sin (turn + ahead);
            for (size_t k = 1; k < partials; ++k)
            {
                cb[k] = cb[k - 1] * cb[0] - sb[k - 1] * sb[0];
                sb[k] = sb[k - 1] * cb[0] + cb[k - 1] * sb[0];
            }
            const double grit = dryCut * presence;

            auto& all = taken[0];
            for (size_t k = 0; k < partials; ++k) all[k].run (m * co[k], -m * si[k], filterG);
            // the fundamental's own angle, followed round, halved: an octave down, always in step with it
            const double angle = turn + std::atan2 (all[0].out[1], all[0].out[0]);
            halfTurn += std::remainder (angle - lastAngle, 2 * pi) * 0.5;
            lastAngle = angle;
            if (std::abs (halfTurn) > 2 * pi) halfTurn = std::remainder (halfTurn, 2 * pi);
            const double under = octaveGain > 0 ? octaveGain * presence * all[0].level() * std::cos (halfTurn) : 0.0;

            // what Smooth alone does to the channels together, to know what it took from the mids or gave them
            const bool balancing = dryCut > 1e-5 || shelfDb != 0.0;
            if (balancing)
            {
                monoTail = m + tailKeep * (monoTail - m);
                double y = 0;
                for (size_t k = 0; k < partials; ++k) y += (evenGain[k] + dryCut) * 2.0 * (all[k].out[0] * cb[k] - all[k].out[1] * sb[k]);
                y = m + grit * (-m + (1.0 - grit) * (monoTail - m)) + y * presence;
                asIs.run (m, powerKeep);
                smoothed.run (y, powerKeep);
                given.run (monoShelf.run (y, design), powerKeep);
            }

            for (int c = 0; c < chans; ++c)
            {
                auto& own = apart ? taken[(size_t) c + 1] : all;
                const double x = block.sampleAt (c, i);
                // Smooth: the sound is turned down and its partials put back whole: what is left down is what lies
                // between and over them
                tail[(size_t) c] = x + tailKeep * (tail[(size_t) c] - x);
                double add = grit * (-x + (1.0 - grit) * (tail[(size_t) c] - x));
                double lifted = 0;
                for (size_t k = 0; k < partials; ++k)
                {
                    if (apart) own[k].run (x * co[k], -x * si[k], filterG);
                    lifted += (gain[k] + dryCut) * 2.0 * (own[k].out[0] * cb[k] - own[k].out[1] * sb[k]);
                }
                add += lifted * presence + under;
                if (balancing) add = shelves[(size_t) c].run (x + add, design) - x;
                if (add != 0.0) block.setSampleAt (c, i, (float) (x + add));
            }
        }
    }

    float noteHz() const override { return shownHz.load (std::memory_order_relaxed); }
    float liftDb (int partial) const override { return partial >= 1 && partial <= partials ? shown[(size_t) partial - 1].load (std::memory_order_relaxed) : 0.0f; }
    float partialDb (int partial) const override { return partial >= 1 && partial <= partials ? heardDb[(size_t) partial - 1].load (std::memory_order_relaxed) : -120.0f; }
    float balanceDb() const override { return shownShelf.load (std::memory_order_relaxed); }
    float octaveNow() const override { return shownOctave.load (std::memory_order_relaxed); }

private:
    double rate = 48000;
    BassPitch pitch;
    std::vector<std::array<Partial, partials>> taken;
    double levels[partials] {}, liftNow[partials] {}, gain[partials] {}, gainStep[partials] {};
    double hz = 0, turn = 0, filterG = 0.01, presence = 0, octaveIn = 0, octaveGain = 0, octaveStep = 0, lastAngle = 0, halfTurn = 0;
    std::vector<double> tail;                       // each channel's lows, for Smooth
    std::array<std::array<double, 2>, 3> before {};  // partials 1-3 a step ago: how fast the note moves off hz
    Split asIs, smoothed, given;   // the sound, after Smooth alone, and after the shelf
    std::vector<Shelf> shelves;
    Shelf monoShelf;
    Shelf::Design design;
    double evenGain[partials] {}, evenStep[partials] {}, evenLift[partials] {};   // Smooth's own part of the partials' gains
    double monoTail = 0, powerKeep = 0, shelfDb = 0, missing = 0;
    double tailKeep = 0, driftKeep = 0, drift = 0, ahead = 0, aheadStep = 0, dryCut = 0, dryCutStep = 0;
    double levelKeep = 0, liftUp = 0, liftDown = 0, glide = 0, presenceUp = 0, presenceDown = 0, letGo = 0;
    bool changing = false, running = false;
    int counter = 0;
    std::atomic<float> shownHz { 0.0f }, shownOctave { 0.0f }, shownShelf { 0.0f };
    std::array<std::atomic<float>, partials> shown {}, heardDb {};

    bool adding() const
    {
        if (octaveGain > 1e-5 || dryCut > 1e-5 || shelfDb != 0.0) return true;
        for (double g : gain) if (std::abs (g) > 1e-5) return true;
        return false;
    }

    void decide()
    {
        const double heard = pitch.hz();
        if (heard > 0)
        {
            if (hz <= 0 || (presence <= 0 && std::abs (semitones (heard, hz)) >= sameNote))
            {
                // a fresh start on this note: what was taken out of the last one means nothing here
                hz = heard;
                changing = false;
                for (auto& t : taken) for (auto& p : t) p.clear();
                for (int k = 0; k < partials; ++k) { levels[k] = 0; liftNow[k] = 0; gain[k] = 0; evenLift[k] = 0; evenGain[k] = 0; }
                octaveIn = octaveGain = 0;
                drift = ahead = 0;
                for (auto& b : before) b = {};
            }
            else if (std::abs (semitones (heard, hz)) >= sameNote) changing = true;
            else { changing = false; hz = heard + glide * (hz - heard); }
            filterG = std::tan (pi * std::min (0.45, halfwidth * hz / rate));
        }
        if (hz <= 0) return;

        for (int k = 0; k < partials; ++k) levels[k] = taken[0][(size_t) k].level() + levelKeep * (levels[k] - taken[0][(size_t) k].level());
        // how far the note is off the oscillator (a slide, a vibrato), from the angles the first three partials turned by
        double weight = 0, turned = 0;
        for (size_t k = 0; k < before.size(); ++k)
        {
            const auto& now = taken[0][k].out;
            const double re = now[0] * before[k][0] + now[1] * before[k][1], im = now[1] * before[k][0] - now[0] * before[k][1];
            const double w = std::abs (re) + std::abs (im);
            if (w > 1e-12) { turned += w * std::atan2 (im, re) / (double) (k + 1); weight += w; }
            before[k] = { now[0], now[1] };
        }
        if (weight > 0)
        {
            const double perSecond = std::clamp (turned / weight * rate / step, -0.06 * 2 * pi * hz, 0.06 * 2 * pi * hz);
            drift = perSecond + driftKeep * (drift - perSecond);
        }
        aheadStep = (drift * 2.0 / (2 * pi * halfwidth * hz) - ahead) / step;

        auto db = [] (double v) { return 20.0 * std::log10 (v + tiny); };
        const bool note = pitch.sounding() && ! changing;
        const double s = get (sub) / 100.0, b = get (boom) / 100.0, h = get (harmonics) / 100.0, even = get (smooth) / 100.0;
        std::array<double, partials> is;
        for (size_t k = 0; k < partials; ++k) is[k] = db (levels[k]);
        const auto [want, evenWant] = liftsFor (hz, is, { s, b, h, even });
        for (size_t k = 0; k < partials; ++k)
        {
            const double w = want[k];
            if (note || std::abs (w) < std::abs (liftNow[k])) liftNow[k] = w + (w > liftNow[k] ? liftUp : liftDown) * (liftNow[k] - w);
            if (std::abs (liftNow[k]) < 0.01 && w == 0) liftNow[k] = 0;
            gainStep[k] = (std::pow (10.0, liftNow[k] / 20.0) - 1.0 - gain[k]) / step;
            // (for a display: with the part of Smooth's shelf it gets)
            const double f = hz * (double) (k + 1), shelved = shelfDb * f * f / (f * f + shelfHz * shelfHz);
            shown[k].store ((float) ((liftNow[k] + shelved) * presence), std::memory_order_relaxed);
            if (note) heardDb[k].store ((float) std::max (-120.0, is[k]), std::memory_order_relaxed);
        }
        for (size_t k = 0; k < partials; ++k)
        {
            const double w = evenWant[k];
            if (note || std::abs (w) < std::abs (evenLift[k])) evenLift[k] = w + (w > evenLift[k] ? liftUp : liftDown) * (evenLift[k] - w);
            evenStep[k] = (std::pow (10.0, evenLift[k] / 20.0) - 1.0 - evenGain[k]) / step;
        }
        // the shelf: what Smooth changed, plus a slow correction for what the shelf itself missed
        if (even > 0)
        {
            const double open = asIs.ratioDb() - smoothed.ratioDb(), missed = asIs.ratioDb() - given.ratioDb();
            missing = std::clamp (missing + missed * step / (0.10 * rate), -6.0, 6.0);
            const double wanted = std::clamp (open + missing, -mostBalanceDb, mostBalanceDb);
            shelfDb = wanted + glide * (shelfDb - wanted);
        }
        else
        {
            missing = 0;
            shelfDb = std::abs (shelfDb) < 0.01 ? 0.0 : glide * shelfDb;
        }
        design.set (rate, shelfHz, shelfDb);
        shownShelf.store ((float) shelfDb, std::memory_order_relaxed);
        dryCutStep = (1.0 - std::pow (10.0, -gritDb * even / 20.0) - dryCut) / step;
        // the octave: only where it is the low E or higher
        const double above = std::clamp (semitones (hz, std::max ((double) get (octaveFrom), 2.0 * lowestNote)) + 0.5, 0.0, 1.0);
        octaveIn = above + liftUp * (octaveIn - above);
        octaveStep = (octaveIn * get (octave) / 100.0 - octaveGain) / step;
        shownOctave.store ((float) (octaveIn * presence * (get (octave) > 0 ? 1.0 : 0.0)), std::memory_order_relaxed);
        shownHz.store (note ? (float) hz : 0.0f, std::memory_order_relaxed);
    }
};
} // namespace

const std::vector<EffectInfo>& bassEffects()
{
    static const std::vector<EffectInfo> list { { "Bass", "Deep Bass" }, { "Bass", "Bass Fuzz" } };
    return list;
}

std::unique_ptr<Effect> createDeepBass() { return std::make_unique<DeepBass>(); }
} // namespace fx
