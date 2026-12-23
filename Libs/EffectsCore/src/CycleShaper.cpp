#include "EffectsCore/CycleShaper.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>

namespace fx::cycleshaper
{
namespace
{
constexpr double pi = 3.14159265358979323846;
float db (float v) { return std::pow (10.0f, v / 20.0f); }

void fft (std::vector<std::complex<double>>& a, bool back)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const auto turn = std::polar (1.0, (back ? 2 : -2) * pi / (double) len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j, w *= turn)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
            }
        }
    }
    if (back) for (auto& v : a) v /= (double) n;
}

// the standard way: a windowed sinc, its phase made minimal through the cepstrum, summed up into a step
const std::vector<float>& stepTable()
{
    static const std::vector<float> table = []
    {
        constexpr int L = Steps::length, F = Steps::fine, n = L * F;
        size_t size = 1;
        while (size < (size_t) n * 8) size <<= 1;
        std::vector<std::complex<double>> a (size);
        const double corner = 0.84;   // of half the sample rate
        for (int i = 0; i < n; ++i)
        {
            const double t = (i - n / 2.0) / F, x = pi * t * corner, p = 2 * pi * i / n;
            a[(size_t) i] = (std::abs (x) < 1e-9 ? 1.0 : std::sin (x) / x) * (0.35875 - 0.48829 * std::cos (p) + 0.14128 * std::cos (2 * p) - 0.01168 * std::cos (3 * p));
        }
        fft (a, false);
        for (auto& v : a) v = std::log (std::max (std::abs (v), 1e-7));
        fft (a, true);
        for (size_t i = 1; i < size / 2; ++i) a[i] = 2.0 * a[i].real();
        for (size_t i = size / 2 + 1; i < size; ++i) a[i] = 0;
        fft (a, false);
        for (auto& v : a) v = std::exp (v);
        fft (a, true);
        std::vector<float> t ((size_t) n + F + 1, 0.0f);
        double total = 0, sum = 0;
        for (int i = 0; i < n; ++i) total += a[(size_t) i].real();
        for (int i = 0; i < n; ++i) { t[(size_t) i] = (float) (sum / total - 1.0); sum += a[(size_t) i].real(); }
        return t;
    }();
    return table;
}

// a cycle of each shape, p 0..1 with its middle at 0.5; every one starts upwards
float drawn (int shape, float p)
{
    switch (shape)
    {
        case sine:     return std::sin ((float) (2 * pi) * p);
        case triangle: return p < 0.25f ? 4 * p : p < 0.75f ? 2 - 4 * p : 4 * p - 4;
        case pulse:    return p < 0.5f ? 1.0f : -1.0f;
        default:       return 1 - 2 * p;
    }
}
float seamShape (float left) { return left * left * (3 - 2 * left); }
float halfMean (int shape) { return shape == sine ? (float) (2 / pi) : shape == pulse ? 1.0f : 0.5f; }
float power (int shape) { return shape == sine ? 0.5f : shape == pulse ? 1.0f : 1.0f / 3.0f; }
} // namespace

Steps::Steps() : table (stepTable().data()) {}

void Steps::add (float ago, float height)
{
    if (height == 0) return;
    float place = std::clamp (ago, 0.0f, 1.0f) * fine;
    const int whole = (int) place;
    const float part = place - (float) whole;
    const float* t = table + whole;
    for (int i = 0; i < length; ++i, t += fine)
        ring[(at + i) % length] += height * (t[0] + part * (t[1] - t[0]));
}

void Engine::prepare (double sampleRate)
{
    rate = sampleRate;
    int size = 1;
    while (size < rate * 0.25) size <<= 1;
    past.assign ((size_t) size, 0.0f);
    mask = size - 1;
    every8 = std::max (1, (int) std::lround (rate / 8000));
    const auto longest = (size_t) (rate / every8 / 28 * 2.25 + 16);
    soft.assign (longest, 0.0f);
    line.assign (longest, 0.0f);
    sums.assign (longest + 1, 0.0);
    reset();
}

void Engine::reset()
{
    std::fill (past.begin(), past.end(), 0.0f);
    std::fill (soft.begin(), soft.end(), 0.0f);
    softAt = softCount = sinceLook = 0;
    locked = ready = false;
    candidate = readyAt = period = gap = 0;
    seen = age = 0;
    crossing = -1e9;
    steps.reset();
    ladder.reset();
    now = 0;
    lowCut = s1 = s2 = before = wave = dip = topLevel = lowLevel = loud = 0;
    listenHz = 180;
    armed = gateOpen = false;
    lastStart = openedAt = -1e9;
    length = energy = counted = 0;
    turn = 0;
    blendGain = blendSide = 1;
    seam = soft1[0] = soft1[1] = soft2[0] = soft2[1] = soft3[0] = soft3[1] = 0;
    seamLeft = 0;
    dull = 1;
    hiss = false;
    brightMean = brightPeak = 0;
    rise = {};
    loudDrawn = shapedSoft = passedSoft = 0;
    filterHz = 20000;
    lastPeriod = 0;
    lostAt = -1e9;
    body1 = body2 = body3 = bodyLevel = 0;
    trust = level = shaped = passed = gateGain = loudness = pitchOct = dcIn = dcOut = 0;
    plain = wide = Drawn();
    cut = std::log2 (std::clamp (wanted.cutoff, 20.0f, 20000.0f));
    k = 0.038f * wanted.emphasis;
    wet = wanted.mix / 100;
    out = db (wanted.output);
    cycleNow = 0;
}

float Engine::inputAt (double t) const
{
    t = std::clamp (t, (double) now - mask + 1, (double) now);
    if (t < 0) return 0;
    const auto i = (long long) t;
    const float f = (float) (t - (double) i);
    const float a = past[(size_t) (i & mask)], b = past[(size_t) (std::min (i + 1, now) & mask)];
    return a + f * (b - a);
}

float Engine::valueAt (const Drawn& d, double t, bool half) const
{
    if (d.gain == 0) return 0;
    const double at = (t - d.start) / d.length;
    // a cycle that never came to its end: held a little, then let go
    const float fade = at > 1.25 ? (float) std::exp (-(at - 1.25) * 8) : 1.0f;
    if (d.shape == voice) return fade * d.gain / d.rms * inputAt (half ? d.start + (t - d.start) * 0.5 : t);
    const float a = (float) std::clamp (at, 0.0, 1.0);
    const float p = a < d.w ? 0.5f * a / d.w : 0.5f + 0.5f * (a - d.w) / (1 - d.w);
    const float mean = halfMean (d.shape) * (2 * d.w - 1);
    return fade * d.gain * (drawn (d.shape, p) - mean) / std::sqrt (power (d.shape) - mean * mean);
}

float Engine::riseAt (double t) const
{
    if (rise.from == 1) return 1;
    return rise.from + (1 - rise.from) * seamShape ((float) std::clamp ((t - rise.start) / rise.length, 0.0, 1.0));
}

// What the two together have to be turned by, to be as loud as the one and the other alone: their sum over two cycles of this
// shape (the voice's own: of the cycle just heard)
void Engine::evenBlend (const Drawn& d, double t, float removed, float stretched)
{
    constexpr int points = 32;
    const float h = wanted.howMuch / 100, both = 1 / std::sqrt ((1 - h) * (1 - h) + h * h), kept = std::sqrt (2 / (1 + (1 - h) * (1 - h)));
    Drawn one = d;
    one.gain = 1;
    if (d.shape == voice) one.start = t - d.length;
    double alone0 = 0, alone1 = 0, together = 0;
    std::complex<double> low0 = 0, low1 = 0;      // the note an octave down, in each
    for (int i = 0; i < points; ++i)
    {
        const double u = (i + 0.5) / points;
        auto at = [&] (double p) { return valueAt (one, one.start + p * one.length, false); };
        const float x = at (u);
        for (int second = 0; second < 2; ++second)
        {
            const float r = x * kept * (second ? 1 - h : 1.0f), s = both * ((1 - h) * x + h * at (0.5 * (u + second)));
            alone0 += r * r;
            alone1 += s * s;
            together += r * s;
            const auto turned = std::polar (1.0, -pi * (u + second));
            low0 += (double) r * turned;
            low1 += (double) s * turned;
        }
    }
    const double part = std::clamp (wanted.stretch / 100, 0.0f, 1.0f);
    // (turned over only when it clearly helps: a voice changes all the time)
    const double agree = (low0 * std::conj (low1)).real() / std::max (std::abs (low0) * std::abs (low1), 1e-9);
    if (blendSide * agree < -0.25) blendSide = -blendSide;
    const double sum = removed * removed * alone0 + stretched * stretched * alone1 + 2 * blendSide * removed * stretched * together;
    blendGain = (float) std::clamp (std::sqrt (((1 - part) * alone0 + part * alone1) / std::max (sum, 1e-9)), 0.5, 2.0);
}

// The shift at which the newest stretch of the sound is most like what came before it
Engine::Repeat Engine::findRepeat (double close)
{
    const double r = rate / every8;
    const int lo = std::max (3, (int) (r / (wanted.listen == low ? 700 : wanted.listen == mid ? 1250 : 1650)));
    const int hi = (int) (r / (wanted.listen == low ? 28 : wanted.listen == mid ? 55 : 90));
    const int shortest = (int) (0.006 * r);
    auto window = [shortest] (int lag) { return std::max (shortest, lag + lag / 4); };
    const int all = hi + 2 + window (hi + 1);
    const int size = (int) soft.size();
    for (int i = 0; i < all; ++i) line[(size_t) i] = soft[(size_t) ((softAt - 1 - i + 2 * size) % size)];   // newest first
    sums[0] = 0;
    for (int i = 0; i < all; ++i) sums[(size_t) i + 1] = sums[(size_t) i] + (double) line[(size_t) i] * line[(size_t) i];
    auto same = [&] (int lag)
    {
        const int n = window (lag);
        const float* p = line.data();
        const float* q = p + lag;
        float a = 0, b = 0, c = 0, d = 0;      // (four at a time: the compiler's vectors)
        int i = 0;
        for (; i + 4 <= n; i += 4) { a += p[i] * q[i]; b += p[i + 1] * q[i + 1]; c += p[i + 2] * q[i + 2]; d += p[i + 3] * q[i + 3]; }
        for (; i < n; ++i) a += p[i] * q[i];
        return (float) ((a + b + c + d) / std::sqrt (sums[(size_t) n] * (sums[(size_t) (n + lag)] - sums[(size_t) lag]) + 1e-20));
    };
    Repeat best;
    double at[96];
    float tops[96];
    int peaks = 0;
    float score = -10, x0 = same (lo - 1), x1 = same (lo);
    close /= every8;
    for (int lag = lo; lag <= hi; ++lag)
    {
        const float x2 = same (lag + 1);
        if (x1 > x0 && x1 >= x2)
        {
            const float bend = x0 - 2 * x1 + x2, off = bend < 0 ? 0.5f * (x0 - x2) / bend : 0.0f;
            const double exact = lag + off;
            const float top = x1 - 0.25f * (x0 - x2) * off;
            const bool isClose = close > 0 && std::abs (exact / close - 1) < 0.12;
            if (isClose && top > best.near) { best.near = top; best.nearLag = exact * every8; }
            if (peaks < (int) std::size (tops)) { at[peaks] = exact; tops[peaks++] = top; }
            const float points = top - 0.01f * std::log2 ((float) lag / (float) lo) + (isClose ? 0.025f : 0.0f);
            if (points > score) { score = points; best.lag = exact * every8; best.same = top; }
        }
        x0 = x1;
        x1 = x2;
    }
    // two or three cycles repeat as well as one does: the part of it that is nearly as good is the cycle
    const float nearly = best.same - (close > 0 ? 0.03f : 0.08f);
    const double whole = best.lag / every8;
    for (int parts = 4; parts > 1; --parts)
        for (int i = 0; i < peaks; ++i)
            if (std::abs (at[i] * parts / whole - 1) < 0.06 && tops[i] > nearly) { best.lag = at[i] * every8; best.same = tops[i]; parts = 1; break; }
    // short cycles: measured over several of them, as much finer
    auto finer = [&] (double& lag)
    {
        const double one = lag / every8;
        const int times = (int) (shortest / one);
        if (times < 2) return;
        const int near = (int) std::lround (one * times);
        const float a = same (near - 1), b = same (near), c = same (near + 1), bend = a - 2 * b + c;
        if (b > 0.9f && b >= a && b >= c && bend < 0) lag = (near + 0.5f * (a - c) / bend) / times * every8;
    };
    if (best.lag > 0) finer (best.lag);
    if (best.nearLag > 0) finer (best.nearLag);
    return best;
}

void Engine::lose (double t)
{
    if (locked && onCycle) onCycle (onCycleData, t, false, false);
    if (locked && age > 3) { lastPeriod = period; lostAt = t; }
    locked = ready = false;
    trust = 0;
    candidate = 0;
    seen = 0;
    listenHz = wanted.listen == low ? 90.0f : wanted.listen == mid ? 150.0f : 420.0f;
    cycleNow.store (0.0f, std::memory_order_relaxed);
}

void Engine::cycleStarts (double t, float ago)
{
    const bool tonal = bodyLevel > 0.3f * topLevel;        // how much of the sound lies under 1.5 kHz: little in an s
    const bool first = ! locked;
    if (first)
    {
        locked = true;
        ready = false;
        trust = 1;
        period = candidate;
        candidate = 0;
        seen = age = 0;
        turn = 1;            // (a note begins on a cycle that is kept, and on a new stretched one)
        // as loud as the last stretch of this length was
        double sum = 0, square = 0;
        const int n = std::max (1, (int) period);
        for (int i = 0; i < n; ++i) { const double v = past[(size_t) ((now - i) & mask)]; sum += v; square += v * v; }
        level = (float) std::sqrt (std::max (square / n - sum * sum / n / n, 0.0));
    }
    else
    {
        const auto found = findRepeat (period);
        level = (float) std::sqrt (std::max (energy, 0.0) / std::max (counted, 1.0));
        const bool other = found.same > 0.8f && std::abs (found.lag / period - 1) >= 0.12
            && (found.near < 0.7f || found.same > found.near + (found.lag > period ? 0.08f : -0.02f));   // (two cycles repeat as well as one)
        if (! other) seen = 0;
        else if (candidate > 0 && std::abs (found.lag / candidate - 1) < 0.12) ++seen;
        else seen = 1;
        // a new note is seen twice, or at once if the old one is gone; an octave more often: a changing vowel looks like one
        // for a moment, and pops ring high
        const double ratio = found.lag / period;
        const bool octave = std::abs (ratio - 2) < 0.2 || std::abs (ratio - 3) < 0.25 || ratio < 0.6;
        ++age;
        if (seen > (ratio < 0.6 && found.lag < rate / 450 ? 4 : octave ? (ratio < 0.6 && found.same > 0.95f ? 1 : 2) : found.near < 0.5f ? 0 : 1))
        {
            period = found.lag;
            candidate = 0;
            seen = 0;
            trust = 1;
            age = 3;
        }
        else
        {
            candidate = other ? found.lag : 0;
            if (found.near > 0.6f)
            {
                double measured = found.nearLag;
                // a steady sound: from one zero to the next is the finer measure, where the two agree
                const double agree = std::clamp (2 - std::abs (gap / measured - 1) / 0.007, 0.0, 1.0);
                measured += agree * (gap - measured);
                const double change = measured / period - 1;
                // small differences are mostly the measuring: evened out. And the less the sound is like itself (a mouth closing
                // or opening), the less a new length is believed
                const double sure = std::clamp ((found.near - 0.85) / 0.13, 0.0, 1.0);
                const double part = std::max (std::clamp (std::abs (change) / 0.01, 0.1, 1.0), agree);
                period *= 1 + std::clamp (change * part, -0.035, 0.035) * sure;
            }
            trust = std::clamp (trust + (! tonal ? -0.5f : found.near > 0.6f ? 0.5f : found.near < 0.35f ? -0.35f : -0.15f), 0.0f, 1.0f);
        }
        if (age < 3 && found.near < 0.35f) trust = 0;      // (begun on what was no note)
        if (trust <= 0) { lose (t); return; }
    }
    listenHz += 0.4f * ((float) std::clamp (1.3 * rate / period, 50.0, 1300.0) - listenHz);
    // where in the cycle the input rises through zero, against the drawn one: followed gently
    double lead = (crossing - t) / period;
    lead = lead > -1.6 ? lead - std::round (lead) : 0;
    length = period * (1 + std::clamp (0.08 * lead, -0.008, 0.008));
    lastStart = t;
    turn ^= 1;
    if (onCycle) onCycle (onCycleData, t, true, turn == 1);
    cycleNow.store ((float) period, std::memory_order_relaxed);

    // the new cycle, in place of the old one: one step from the one's value to the other's
    const float loudWas = loudDrawn * riseAt (t);
    const float was = (valueAt (plain, t, false) + valueAt (wide, t, true)) * riseAt (t);
    const float steady = db (-18.0f), loudOne = std::max (level, 1e-5f);
    const float g = steady * std::pow (loudOne / steady, wanted.dynamics / 100);
    const bool soft = wanted.shape == sine || wanted.shape == triangle;
    rise = { t, std::min (length, 0.003 * rate), soft && ! first && loudWas > 0 ? loudWas / g : 1.0f };
    loudDrawn = g;
    const float h = wanted.howMuch / 100;
    Drawn d;
    d.start = t;
    d.length = length;
    d.w = std::clamp (wanted.width / 100, 0.05f, 0.95f);
    d.shape = wanted.shape;
    d.rms = loudOne;
    d.gain = g;
    if (wanted.every == octaveDown)
    {
        // removed and stretched cycles, mixed (each alone at the ends)
        const float blend = std::clamp (wanted.stretch / 100, 0.0f, 1.0f);
        const float removed = blend <= 0 ? 1.0f : blend >= 1 ? 0.0f : std::cos (0.5f * (float) pi * blend);
        const float stretched = blend <= 0 ? 0.0f : blend >= 1 ? 1.0f : std::sin (0.5f * (float) pi * blend);
        const float even = 1 / std::sqrt ((1 - h) * (1 - h) + h * h);
        if (removed == 0 || stretched == 0) blendGain = blendSide = 1;
        else if (turn == 0) evenBlend (d, t, removed, stretched);
        d.gain *= blendGain * (blendSide * removed * ((turn ? 1 - h : 1.0f) * std::sqrt (2 / (1 + (1 - h) * (1 - h)))) + stretched * ((1 - h) * even));
        if (turn == 0) { wide = d; wide.length = 2 * length; }
        else if (wide.shape != voice && wide.gain != 0)
        {
            // its second cycle may be of another length: from where it is now, on to its end
            const double at = std::clamp ((t - wide.start) / wide.length, 0.0, 0.9);
            wide.length = length / (1 - at);
            wide.start = t - at * wide.length;
        }
        // (just turned up, in a 2nd cycle: from the next first one)
        wide.gain = turn == 1 && wide.gain == 0 ? 0.0f : g * h * even * stretched * blendGain;
        wide.rms = loudOne;
    }
    else wide.gain = 0;
    plain = d;
    const float jump = (valueAt (plain, t, false) + valueAt (wide, t, true)) * rise.from - was;
    if (wanted.shape == voice)
    {
        // a voice has no corners of its own here: from piece to piece it glides
        const float left = seamLeft > 0 ? seam * seamShape ((float) seamLeft / (float) seamLength) : 0.0f;
        seam = left - jump;
        seamLength = seamLeft = std::max (1, (int) std::min (0.002 * rate, 0.3 * length));
    }
    else steps.add (ago, jump);
}

void Engine::process (float* const* channels, int numChannels, int count)
{
    const auto r = (float) rate;
    auto glide = [r] (float seconds) { return 1 - std::exp (-1 / (seconds * r)); };
    const float opens = glide (0.008f), closes = glide (0.001f);
    const float lowCutG = 1 - std::exp (-2 * (float) pi * 45 / r), fall = std::exp (-1 / (0.012f * r)), dipFall = std::exp (-1 / (0.012f * r));
    const float quick = glide (0.0015f), slow = glide (0.02f), closing = glide (0.03f), opening = glide (0.0005f), env = glide (0.004f), envDown = glide (0.12f), lasting = glide (0.006f);
    const float bodyG = 1 - std::exp (-2 * (float) pi * 2900 / r);   // (three in a row: -3 dB at 1.5 kHz)
    const float dcG = 1 - std::exp (-2 * (float) pi * 8 / r);
    const float gateLevel = db (wanted.gate), depth = 0.55f;
    const float consonantGain = wanted.consonants <= -60 ? 0 : db (wanted.consonants);

    for (int i = 0; i < count; ++i)
    {
        const float x = numChannels > 1 ? 0.5f * (channels[0][i] + channels[1][i]) : channels[0][i];
        past[(size_t) (now & mask)] = x;

        // listening: the sound under a low-pass that sits just over the cycles found so far
        lowCut += lowCutG * (x - lowCut);
        const float in = x - lowCut;
        const float g = std::tan ((float) pi * std::min (listenHz, 0.4f * r) / r);
        const float hp = (in - (1.41421356f + g) * s1 - s2) / (1 + 1.41421356f * g + g * g);
        const float bp = g * hp + s1;
        s1 = g * hp + bp;
        wave = g * bp + s2;
        s2 = g * bp + wave;
        topLevel = std::max (std::abs (in), topLevel * fall);
        lowLevel = std::max (std::abs (wave), lowLevel * dipFall);
        dcIn += dcG * (x - dcIn);
        const float strength = (x - dcIn) * (x - dcIn);
        energy += strength;
        counted += 1;
        body1 += bodyG * (in - body1);
        body2 += bodyG * (body1 - body2);
        body3 += bodyG * (body2 - body3);
        bodyLevel = std::max (std::abs (body3), bodyLevel * fall);
        const float bright = std::abs (in - body3);
        brightPeak = std::max (bright, brightPeak * fall);
        brightMean += lasting * (bright - brightMean);
        if (! gateOpen && topLevel > gateLevel) { gateOpen = true; openedAt = (double) now; }
        else if (gateOpen && topLevel < gateLevel * 0.5f) { gateOpen = false; armed = false; }

        if (++softCount >= every8)
        {
            softCount = 0;
            soft[(size_t) softAt] = body3;
            softAt = (softAt + 1) % (int) soft.size();
            if (! gateOpen) sinceLook = 0;
            else if (! locked && ++sinceLook >= (wanted.listen == low ? 40 : 20))
            {
                // no cycles yet: every few ms, does it repeat? The same length twice running, and the next one may begin
                sinceLook = 0;
                const auto found = findRepeat (0);
                const bool good = found.same > 0.85f && bodyLevel > 0.3f * topLevel;
                seen = good && candidate > 0 && std::abs (found.lag / candidate - 1) < 0.04 ? seen + 1 : 0;
                const bool known = good && (double) now - lostAt < 0.4 * rate && std::abs (found.lag / lastPeriod - 1) < 0.12;
                const bool again = seen >= (known ? 0 : found.lag < rate / 450 ? 4 : 2);      // (a pop rings high, but not for long)
                candidate = good ? found.lag : 0;
                if (again && ! ready) { readyAt = (double) now; listenHz = (float) std::clamp (1.3 * rate / candidate, 50.0, 1300.0); }
                ready = again;
            }
        }
        if (! gateOpen && (locked || ready)) lose ((double) now);

        if (wave < -depth * lowLevel) armed = true;
        bool begins = false;
        float ago = 0;
        if (gateOpen && armed && before <= 0 && wave > 0)
        {
            armed = false;
            ago = wave / (wave - before);
            gap = (double) now - ago - crossing;
            crossing = (double) now - ago;
            begins = ready && ! locked;
        }
        if (ready && ! locked && ! begins && (double) now - readyAt > 1.1 * candidate) { begins = true; ago = 0; }
        if (locked && (double) now >= lastStart + length) { begins = true; ago = std::min (1.0f, (float) ((double) now - lastStart - length)); }
        if (begins)
        {
            energy -= ago * strength; counted -= ago;     // the sample it falls in belongs to both cycles, each its share
            cycleStarts ((double) now - ago, ago);
            energy = ago * strength; counted = ago;
        }
        before = wave;

        // drawing; a pulse's second edge falls between the samples too
        const auto t = (double) now;
        for (auto* d : { &plain, &wide })
            if (d->shape == pulse && d->gain != 0)
            {
                const double e = edge (*d), ago = t - e;
                if (ago >= 0 && ago < 1 && e > d->start)
                {
                    const float s = 2 / std::sqrt (1 - (2 * d->w - 1) * (2 * d->w - 1));
                    steps.add ((float) ago, -d->gain * s);
                }
            }
        float y = (valueAt (plain, t, false) + valueAt (wide, t, true)) * riseAt (t) + steps.next();
        if (seamLeft > 0) y += seam * seamShape ((float) seamLeft-- / (float) seamLength);
        dcOut += dcG * (y - dcOut);
        y -= dcOut;

        // the shape where there are cycles, the sound itself where there are none
        const bool cycles = gateOpen && locked;
        shaped += quick * ((cycles ? 1.0f : 0.0f) - shaped);
        const bool noteStart = t - openedAt < 0.045 * rate && bodyLevel > 0.3f * topLevel;
        passed += quick * ((cycles ? 0.0f : noteStart ? 1.0f : consonantGain) - passed);
        const bool rounded = wanted.shape == sine || wanted.shape == triangle;
        shapedSoft += quick * (shaped - shapedSoft);
        passedSoft += quick * (passed - passedSoft);
        gateGain += (gateOpen ? opening : closing) * ((gateOpen ? 1.0f : 0.0f) - gateGain);

        // the filter
        const float loudNow = std::clamp ((20 * std::log10 (std::max (topLevel, 1e-5f)) + 48) / 36, 0.0f, 1.0f);
        loudness += (loudNow > loudness ? env : envDown) * (loudNow - loudness);
        if (cycles) pitchOct += slow * ((float) std::log2 (rate / length / 220) - pitchOct);
        const float base = std::log2 (std::clamp (wanted.cutoff, 20.0f, 20000.0f));
        cut += slow * (base - cut);
        k += slow * (0.038f * wanted.emphasis - k);
        const float octaves = cut + wanted.follow / 100 * pitchOct + wanted.open * loudness;
        const float hz = std::clamp (std::exp2 (octaves), 20.0f, 20000.0f);
        filterHz = hz;
        const float off = std::clamp ((hz - 16000) / 3000, 0.0f, 1.0f);
        const float filtered = 2 * ladder.process (0.5f * y, hz, k, rate) / (1 + 0.35f * k) * (1 + 0.5f * k);
        y = filtered + off * (y - filtered);

        // a real s stays bright (its highs last; a tick of the lips or tongue, all highs too, is over in a few ms: left bright, it
        // stands alone before a soft shape); everything else that is heard without cycles is softened
        hiss = bodyLevel < 0.3f * topLevel && brightMean > (hiss ? 0.1f : 0.2f) * brightPeak;
        dull += (hiss ? opens : closes) * ((hiss ? 0.0f : 1.0f) - dull);
        const float own = wanted.shape == sine ? 350.0f : wanted.shape == triangle ? 600.0f : wanted.shape == voice && wanted.every == keep ? 20000.0f : 3000.0f;
        const float softHz = std::min (wanted.listen == high ? 2 * own : own, filterHz);
        const float softG = softHz > 16000 ? 1.0f : 1 - std::exp (-2 * (float) pi * softHz * 1.55f / r);    // (two in a row)

        wet += slow * (wanted.mix / 100 - wet);
        out += slow * (db (wanted.output) - out);
        for (int c = 0; c < numChannels; ++c)
        {
            const float dry = channels[c][i];
            soft1[c] += softG * (dry - soft1[c]);
            soft2[c] += softG * (soft1[c] - soft2[c]);
            soft3[c] += softG * (soft2[c] - soft3[c]);
            const float softened = wanted.shape == sine ? soft3[c] : soft2[c];     // (a sine: once more, it has no highs at all)
            const float effect = (y * (rounded ? shapedSoft : shaped) + (dry + dull * (softened - dry)) * (rounded ? passedSoft : passed)) * gateGain;
            channels[c][i] = (dry + wet * (effect - dry)) * out;
        }
        ++now;
    }
}
} // namespace fx::cycleshaper
