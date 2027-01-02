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
    highs.assign (longest, 0.0f);
    sums.assign (longest + 1, 0.0);
    reset();
}

void Engine::reset()
{
    std::fill (past.begin(), past.end(), 0.0f);
    std::fill (soft.begin(), soft.end(), 0.0f);
    std::fill (highs.begin(), highs.end(), 0.0f);
    highest8 = 0;
    joined = Joined();
    slid = Slide();
    ownLag = 0;
    ownClear = 0;
    follows = shutting = false;
    touched = 0;
    softAt = softCount = sinceLook = 0;
    locked = ready = false;
    candidate = readyAt = period = gap = 0;
    seen = age = 0;
    heard = sinceAttack = sinceLost = 0;
    crossing = -1e9;
    ladder.reset();
    now = 0;
    lowCut = s1 = s2 = before = wave = dip = topLevel = lowLevel = loud = 0;
    listenHz = 180;
    armed = gateOpen = false;
    lastStart = openedAt = -1e9;
    length = energy = counted = 0;
    turn = 0;
    one = two = Layer();
    twoLives = waiting = false;
    lead = 0;
    phaseNow = std::clamp (wanted.phase, -90.0f, 90.0f) / 360;
    balanceNow = std::clamp (wanted.balance, 0.0f, 100.0f) / 100;
    setBalance();
    soft1[0] = soft1[1] = soft2[0] = soft2[1] = soft3[0] = soft3[1] = 0;
    dull = 1;
    hiss = false;
    brightMean = brightPeak = 0;
    shapedSoft = passedSoft = 0;
    filterHz = 20000;
    lastPeriod = 0;
    lostAt = -1e9;
    body1 = body2 = body3 = bodyLevel = 0;
    trust = level = shaped = passed = gateGain = loudness = pitchOct = dcIn = dcOut = 0;
    cut = std::log2 (std::clamp (wanted.cutoff, 20.0f, 20000.0f));
    k = 0.038f * wanted.emphasis;
    wet = wanted.mix / 100;
    out = db (wanted.output);
    cycleNow = 0;
    stage = resting;
    sinceNote = sinceLfo = 0;
    envelope = stageTime = 0;
    byLoudness = loudnessAlone() ? 1.0f : 0.0f;
    touchNow = wanted.touch / 100;
    playedDb = loudestDb = -100;
    envNow = stageTimeNow = openedNow = 0;
    stageNow = resting;
    lfoOn = lfoWorks (wanted);
    lfoPhase = lfoTime = 0;
    lfoNow = 0;
    lfoShown = 0;
}

float lfoAt (int shape, double phase)
{
    const auto p = (float) phase;
    return shape == lfoSaw ? 1 - 2 * p : shape == lfoSawUp ? 2 * p - 1 : shape == lfoPulse ? (p < 0.5f ? 1.0f : -1.0f) : (float) std::sin (2 * pi * phase);
}

void Engine::moveLfo (float seconds)
{
    if (! lfoOn) { lfoTime = 1e6; lfoPhase = 0; lfoNow = 0; return; }      // (turned up while a note sounds: it begins there, at full rate)
    float to = 0;
    if (gateOpen)
    {
        to = lfoAt (wanted.lfoShape, lfoPhase);
        const double gone = lfoTime * 1000, u = gone < wanted.lfoDelay ? gone / wanted.lfoDelay : 1;
        lfoPhase += std::clamp (wanted.lfoRate, 0.01f, 40.0f) * seconds * (u * u * (3 - 2 * u));     // (its rate rises along an S curve)
        lfoPhase -= std::floor (lfoPhase);
        lfoTime += seconds;
    }
    lfoNow += std::min (1.0f, seconds / 0.003f) * (to - lfoNow);           // (its jumps, and a new note's, take 3 ms)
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
    if (d.shape == voice) return fade * d.gain / d.rms * inputAt ((half ? d.start + (t - d.start) * 0.5 : t) - d.late);
    const float a = (float) std::clamp (at, 0.0, 1.0);
    const float p = a < d.w ? 0.5f * a / d.w : 0.5f + 0.5f * (a - d.w) / (1 - d.w);
    const float mean = halfMean (d.shape) * (2 * d.w - 1);
    return fade * d.gain * (drawn (d.shape, p) - mean) / std::sqrt (power (d.shape) - mean * mean);
}

float Engine::riseAt (const Rise& rise, double t)
{
    if (rise.from == 1) return 1;
    return rise.from + (1 - rise.from) * seamShape ((float) std::clamp ((t - rise.start) / rise.length, 0.0, 1.0));
}

// What the two together have to be turned by, to be as loud as the one and the other alone: their sum over two cycles of this
// shape (the voice's own: of the cycle just heard)
void Engine::evenBlend (Layer& a, const Look& look, const Drawn& d, double t, float removed, float stretched)
{
    constexpr int points = 32;
    const float h = look.howMuch / 100, both = 1 / std::sqrt ((1 - h) * (1 - h) + h * h), kept = std::sqrt (2 / (1 + (1 - h) * (1 - h)));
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
    const double part = std::clamp (look.stretch / 100, 0.0f, 1.0f);
    // (turned over only when it clearly helps: a voice changes all the time)
    const double agree = (low0 * std::conj (low1)).real() / std::max (std::abs (low0) * std::abs (low1), 1e-9);
    if (a.blendSide * agree < -0.25) a.blendSide = -a.blendSide;
    const double sum = removed * removed * alone0 + stretched * stretched * alone1 + 2 * a.blendSide * removed * stretched * together;
    a.blendGain = (float) std::clamp (std::sqrt (((1 - part) * alone0 + part * alone1) / std::max (sum, 1e-9)), 0.5, 2.0);
}

// The shift at which the newest stretch of the sound is most like what came before it
Engine::Repeat Engine::findRepeat (double close)
{
    const double r = rate / every8;
    const int lo = std::max (3, (int) (r / (wanted.listen == low ? 700 : wanted.listen == mid ? 1250 : 1650)));
    const int hi = (int) (r / (wanted.listen == low ? 28 : wanted.listen == mid ? 55 : 90));
    const int shortest = (int) (0.006 * r);
    auto window = [shortest] (int lag) { return std::max (shortest, lag + lag / 4); };
    const bool deep = wanted.listen == low;
    const int all = hi + 2 + window (hi + 1);
    const int size = (int) soft.size();
    for (int i = 0; i < all; ++i) line[(size_t) i] = soft[(size_t) ((softAt - 1 - i + 2 * size) % size)];   // newest first
    sums[0] = 0;
    for (int i = 0; i < all; ++i) sums[(size_t) i + 1] = sums[(size_t) i] + (double) line[(size_t) i] * line[(size_t) i];
    auto same = [&] (int lag)
    {
        int n = window (lag);
        if (deep && heard < lag + n)
        {
            // a note that has just begun: judged by what there is of it, if that holds enough of its strength
            n = heard - lag;
            if (n < std::max (40, (int) (0.3f * (float) lag))) return 0.0f;
            const double fair = 0.5f * sums[(size_t) heard] * n / heard;
            if (sums[(size_t) n] < fair || sums[(size_t) (n + lag)] - sums[(size_t) lag] < 0.5 * fair) return 0.0f;
        }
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
    if (locked) sinceLost = 0;
    if (locked && age > 3) { lastPeriod = period; lostAt = t; }
    locked = ready = twoLives = waiting = false;
    trust = 0;
    candidate = 0;
    seen = 0;
    listenHz = wanted.listen == low ? 90.0f : wanted.listen == mid ? 150.0f : 420.0f;
    cycleNow.store (0.0f, std::memory_order_relaxed);
}

// A new attack while the sound goes on: its newest 3 ms far louder than anything in the cycle before them
bool Engine::noteStarts() const
{
    const int size = (int) soft.size(), fresh = 24;
    const int back = locked ? std::clamp ((int) (1.2 * period / every8), 100, size - fresh - 1) : 240;
    float newest = 0, before3 = 0;
    for (int i = 0; i < fresh + back; ++i)
    {
        const float v = std::abs (soft[(size_t) ((softAt - 1 - i + 2 * size) % size)]);
        if (i < fresh) newest = std::max (newest, v); else before3 = std::max (before3, v);
    }
    return newest > 1.6f * before3;
}

// The same string plucked again, no louder than it still rings: a burst of highs, which were nearly gone
bool Engine::pluckedAgain() const
{
    const int size = (int) highs.size(), fresh = 16;
    const int back = locked ? std::clamp ((int) (1.2 * period / every8), 100, size - fresh - 1) : 240;
    float newest = 0, before3 = 0;
    for (int i = 0; i < fresh + back; ++i)
    {
        const float v = highs[(size_t) ((softAt - 1 - i + 2 * size) % size)];
        if (i < fresh) newest = std::max (newest, v); else before3 = std::max (before3, v);
    }
    return newest > 2 * before3 && newest > 0.2f * std::max (topLevel, db (joined.loud));
}

// At every cycle: is this another note than the one that began last? A new note's pitch settles; vibrato only turns round at its ends, a slow
// slide takes `pitch` along, and an octave is believed only after a while (a changing vowel can look like one)
void Engine::noteFollows()
{
    const double p = -12 * std::log2 (period), seconds = period / rate, raw = ownLag > 0 ? -12 * std::log2 (ownLag) : p;
    auto stays = [p, seconds] (Joined::Flat& f, double within)
    {
        f.lowest = std::min (f.lowest, p);
        f.highest = std::max (f.highest, p);
        if (f.highest - f.lowest <= within) f.since += seconds; else f = { p, p, 0 };
    };
    stays (joined.calm, 0.1);
    // (the drawn length glides on to a new note, and says so late: whether the pitch has moved is judged by the cycle's own length)
    {
        auto& f = joined.still;
        f.lowest = std::min (f.lowest, raw);
        f.highest = std::max (f.highest, raw);
        if (ownClear > 0.85f && f.highest - f.lowest <= 0.4) f.since += seconds; else f = { raw, raw, 0 };
        const double from = std::abs (raw - joined.pitch);
        if (joined.known && from < 0.5) joined.heldFor = std::max (joined.heldFor, f.since);
        if (! joined.known || from <= 0.5) joined.awayFor = 0;
        else if (joined.loud > joined.usual - 4) joined.awayFor += seconds;      // (much quieter all at once: it is judged below only when that has passed)
    }
    stays (joined.near, 0.6);
    // a note found by its pitch may be the first fret of a slide, which can't be known at once: if the pitch goes on the same way (about a fret's
    // step within 85 ms), the start is taken back
    if (slid.watched)
    {
        const double settling = std::max (0.02, 1.5 * seconds), moved = slid.way * (raw - slid.from);
        slid.since += seconds;
        if (! slid.going && slid.since <= settling) { if (std::abs (moved) < 4) slid.from = raw; }
        else if (moved > 0.75 && moved < (slid.since < 0.035 ? 3.0 : 1.3) && ownClear > 0.85f)
        {
            if (! slid.going) slid.goingBack = true;
            slid.going = true;
            slid.from = raw;
            slid.since = 0;
        }
        else if (slid.since > 0.085) slid.watched = slid.going = false;
        if (slid.going) joined.pitch = p;
    }
    const double off = std::abs (p - joined.pitch);
    if (! joined.known || sinceNote < 640)      // (80 ms: a plucked note's own pitch is found only after its attack, and is no second note)
    {
        if (joined.byPitch) { if (joined.near.since >= 0.03) { joined.known = true; joined.pitch = p; } }
        else
        {
            // (begun by an attack: the first cycles still hold some of the note before, and the length glides on to the new one for up to 0.15 s.
            // What it had reached after 80 ms counted as this note once, and the rest of the way as another: the filter opened twice)
            joined.pitch = p;
            joined.known = sinceNote >= 640 && (joined.calm.since >= std::max (0.045, 1.6 * seconds) || joined.still.since >= 0.045 || sinceNote > 2400);
        }
    }
    else if (off < 0.8) joined.pitch += (1 - std::exp (-seconds / 0.1)) * (p - joined.pitch);
    else if (off > 11 && std::abs (off / 12 - std::round (off / 12)) < 0.06)
    {
        if (sinceNote < 1600) joined.pitch = p;         // (a note that has only begun was heard an octave off)
        else follows |= joined.near.since >= 0.045;
    }
    else if (joined.loud > joined.usual - 4)            // (a string that is being stopped bends its last cycles)
    {
        // (the note before was held: longer than a wide vibrato stays at its ends. And not a string that is being stopped: quieter, and bent down a little)
        if (joined.awayFor < 0.12) follows |= joined.heldFor >= 0.075 && (raw > joined.pitch || raw < joined.pitch - 2.5 || joined.loud > joined.usual - 2)
            && ((std::abs (raw - joined.pitch) > 0.8 && joined.still.since >= 0.012) || (off > 1.8 && joined.near.since >= 0.012));
        else if (joined.near.since >= 0.03) { joined.pitch = p; joined.awayFor = 0; }
    }
    joined.movedOn = follows = follows && level > 0.05f * topLevel;      // (not while a sound that has ended dies away)
    const float loud = 20 * std::log10 (std::max (level, 1e-5f));
    joined.loud += (1 - (float) std::exp (-seconds / 0.006)) * (loud - joined.loud);
    joined.usual += (1 - (float) std::exp (-seconds / 0.1)) * (joined.loud - joined.usual);
    if (sinceNote < 1200) joined.dip = joined.loud;     // (0.15 s: a note that begins gets louder)
    joined.dip = std::min (joined.dip + 60 * (float) seconds, joined.loud);
    follows |= joined.loud > joined.dip + 4.5f;
}

// A start is taken back: within some 15 ms the envelope is where it would have been without it
void Engine::comeBack (float rises, float falls, float held, float dt)
{
    if (slid.stage == attacking) { slid.envelope += rises; if (slid.envelope >= 1) { slid.envelope = 1; slid.stage = decaying; } }
    else if (slid.stage == decaying || slid.stage == sustaining) slid.envelope = held + falls * (slid.envelope - held);
    if (slid.goingBack && gateOpen && stage != releasing)
    {
        shutting = false;
        envelope = std::max (envelope, 0.0f) + dt / 0.015f;
        stage = attacking;
        if (envelope >= slid.envelope) { envelope = slid.envelope; stage = decltype (stage) (slid.stage); stageTime = 0; slid.goingBack = false; }
    }
    else if (slid.goingBack) slid.goingBack = false;
}

// The filter's envelope begins again. Only the filter's: the slow wave moves the shapes, and keeps to the gate and to new attacks
void Engine::startNote()
{
    sinceNote = 0;
    follows = false;
    touched = 0;
    joined.byPitch = false;
    joined.known = false;
    joined.near = {};
    joined.heldFor = joined.awayFor = 0;
    if (! loudnessAlone()) { stage = attacking; stageTime = 0; shutting = envelope > 0; }
}

// LOW, at 8 kHz. A new attack: what was drawn belongs to the note before, and what came before says nothing about this one. The same when
// the sound no longer repeats at the drawn length (a new note without an attack). The sound itself is heard until its cycles are known.
void Engine::listenLow()
{
    for (int* n : { &heard, &sinceAttack, &sinceLost }) *n = std::min (*n + 1, forever);
    if (softAt % 8 != 0 || ! gateOpen) return;
    const int size = (int) soft.size(), fresh = 24;
    auto ago = [&] (int i) { return soft[(size_t) ((softAt - 1 - i + 2 * size) % size)]; };
    const int back = locked ? std::clamp ((int) (1.2 * period / every8), 100, size - fresh - 1) : 240;
    float now3 = 0, before3 = 0;
    for (int i = 0; i < fresh; ++i) now3 = std::max (now3, std::abs (ago (i)));
    for (int i = fresh; i < fresh + back; ++i) before3 = std::max (before3, std::abs (ago (i)));
    if (now3 > 1.6f * before3 && sinceAttack > 320)
    {
        sinceAttack = sinceLost = 0;
        heard = fresh;
        if (locked || ready) lose ((double) now);
        candidate = 0;
        seen = 0;
        return;
    }
    if (! locked) return;
    const int lag = (int) std::lround (period / every8), n = std::max (48, lag * 3 / 4);
    if (heard < lag + n || lag + n >= size) return;
    double ab = 0, aa = 0, bb = 0;
    for (int i = 0; i < n; ++i) { const double a = ago (i), b = ago (i + lag); ab += a * b; aa += a * a; bb += b * b; }
    if (ab < 0.2f * std::sqrt (aa * bb)) { heard = std::min (heard, n); lose ((double) now); }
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
        ownLag = found.near > 0.6f ? found.nearLag : found.same > 0.8f ? found.lag : 0;
        ownClear = found.near;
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
    noteFollows();

    draw (one, look1(), t, ago, length, turn, first, 0);
    if (wanted.balance > 0 || balanceNow > 0) secondStarts (t, ago, first || ! twoLives);
    else twoLives = waiting = false;
}

// A shape's next cycle, `cycle` samples long from t on (`ago` samples before now); second: the 2nd of two
void Engine::draw (Layer& a, const Look& look, double t, float ago, double cycle, int second, bool first, double late)
{
    // the new cycle, in place of the old one: one step from the one's value to the other's
    const float loudWas = a.loudDrawn * riseAt (a.rise, t);
    const bool within = first && wanted.listen == low;      // begun inside a cycle, perhaps while the note before still fades: no step, a glide
    const double joint = within ? (double) now : t;
    const float was = (valueAt (a.plain, joint, false) + valueAt (a.wide, joint, true)) * riseAt (a.rise, joint);
    const float steady = db (-18.0f), loudOne = std::max (level, 1e-5f);
    const float g = steady * std::pow (loudOne / steady, wanted.dynamics / 100);
    const bool soft = look.shape == sine || look.shape == triangle;
    a.rise = Rise { t, std::min (cycle, 0.003 * rate), soft && ! first && loudWas > 0 ? loudWas / g : 1.0f };
    a.loudDrawn = g;
    const float h = look.howMuch / 100;
    Drawn d;
    d.start = t;
    d.length = cycle;
    d.w = std::clamp (look.width / 100, 0.05f, 0.95f);
    d.shape = look.shape;
    d.rms = loudOne;
    d.gain = g;
    d.late = late;
    d.edged = d.start + d.length * d.w <= joint && within;
    if (look.every == octaveDown)
    {
        // removed and stretched cycles, mixed (each alone at the ends)
        const float blend = std::clamp (look.stretch / 100, 0.0f, 1.0f);
        const float removed = blend <= 0 ? 1.0f : blend >= 1 ? 0.0f : std::cos (0.5f * (float) pi * blend);
        const float stretched = blend <= 0 ? 0.0f : blend >= 1 ? 1.0f : std::sin (0.5f * (float) pi * blend);
        const float even = 1 / std::sqrt ((1 - h) * (1 - h) + h * h);
        if (removed == 0 || stretched == 0) a.blendGain = a.blendSide = 1;
        else if (second == 0) evenBlend (a, look, d, t, removed, stretched);
        d.gain *= a.blendGain * (a.blendSide * removed * ((second ? 1 - h : 1.0f) * std::sqrt (2 / (1 + (1 - h) * (1 - h)))) + stretched * ((1 - h) * even));
        if (second == 0) { a.wide = d; a.wide.length = 2 * cycle; a.wide.edged = edge (a.wide) <= joint && within; }
        else if (a.wide.shape != voice && a.wide.gain != 0)
        {
            // its second cycle may be of another length: from where it is now, on to its end
            const double at = std::clamp ((t - a.wide.start) / a.wide.length, 0.0, 0.9);
            a.wide.length = cycle / (1 - at);
            a.wide.start = t - at * a.wide.length;
        }
        // (just turned up, in a 2nd cycle: from the next first one)
        a.wide.gain = second == 1 && a.wide.gain == 0 ? 0.0f : g * h * even * stretched * a.blendGain;
        a.wide.rms = loudOne;
    }
    else a.wide.gain = 0;
    a.plain = d;
    const float jump = (valueAt (a.plain, joint, false) + valueAt (a.wide, joint, true)) * a.rise.from - was;
    const bool swung = soft && lfoOn && ! within;           // (another width sits higher or lower: under a sine that step is a click)
    if (look.shape == voice || within || swung)
    {
        // a voice has no corners of its own here: from piece to piece it glides
        const float left = a.seamLeft > 0 ? a.seam * seamShape ((float) a.seamLeft / (float) a.seamLength) : 0.0f;
        a.seam = left - jump;
        a.seamLength = a.seamLeft = std::max (1, (int) std::min ((swung ? 0.005 : within ? 0.003 : 0.002) * rate, (swung ? 0.8 : 0.3) * cycle));
    }
    else a.steps.add (ago, jump);
}

// The second shape, at the start of one of the sound's cycles (t, `length` from here on): its own cycle begins now, or later in this one.
// What it is drawing is timed anew, to end just where its next one begins: it never breaks off and never waits, however the note moves.
void Engine::secondStarts (double t, float ago, bool first)
{
    const auto look = look2();
    const double wish = moved (std::clamp (wanted.phase, -90.0f, 90.0f), wanted.lfoPhase2, lfoPhaseSwing, -90, 90) / 360;
    if (first)
    {
        if (balanceNow <= 0) two = Layer();      // (nothing left of when it was last heard)
        phaseNow = wish;
        lead = -1;
        twoLives = true;
    }
    else
    {
        // PHASE turned: a little each cycle, and by way of 0
        const double to = phaseNow + std::clamp (wish - phaseNow, -0.03, 0.03);
        phaseNow = to * phaseNow < 0 ? 0 : to;
        --lead;
    }
    waiting = false;
    if (lead < 0 && (first || phaseNow <= 0))
    {
        // (a note's first one begins with the note, and is as much longer or shorter)
        draw (two, look, t, ago, (1 + phaseNow) * length, turn, first, look.shape == voice && phaseNow < 0 ? (1 + phaseNow) * length : std::max (0.0, phaseNow) * length);
        if (two.wide.shape != voice && turn == 0) two.wide.length = (2 + phaseNow) * length;
        lead = 0;
        if (phaseNow < 0) { waiting = true; nextAt = t + (1 + phaseNow) * length; nextSecond = turn ^ 1; }
        return;
    }
    const int running = lead < 0 ? turn ^ 1 : turn;            // (which of two it is in)
    waiting = lead < 0 || phaseNow < 0;
    nextAt = t + (lead < 0 ? phaseNow : 1 + phaseNow) * length;
    nextSecond = lead < 0 ? turn : turn ^ 1;
    auto endAt = [t] (Drawn& d, double end)
    {
        const double at = (t - d.start) / d.length;
        if (d.shape == voice || d.gain == 0 || at < 0 || at > 0.9999 || end <= t) return;
        d.length = (end - t) / (1 - at);
        d.start = t - at * d.length;
    };
    endAt (two.plain, nextAt);
    endAt (two.wide, running == 0 ? nextAt + length : nextAt);
}

// Its next cycle, begun while one of the sound's runs
void Engine::secondGoesOn()
{
    waiting = false;
    ++lead;
    const double late = phaseNow < 0 ? (1 + phaseNow) * length : phaseNow * length;
    draw (two, look2(), nextAt, (float) std::clamp ((double) now - nextAt, 0.0, 1.0), length, nextSecond, false, late);
}

// A shape's value now. A pulse's second edge falls between the samples too (retimed: it may have moved, so it is ticked off)
float Engine::next (Layer& a, double t, bool retimed)
{
    for (auto* d : { &a.plain, &a.wide })
        if (d->shape == pulse && d->gain != 0)
        {
            const double e = edge (*d), ago = t - e;
            if (ago >= 0 && (retimed ? ! d->edged : ago < 1) && e > d->start)
            {
                const float s = 2 / std::sqrt (1 - (2 * d->w - 1) * (2 * d->w - 1));
                a.steps.add ((float) ago, -d->gain * s);
                d->edged = true;
            }
        }
    float y = (valueAt (a.plain, t, false) + valueAt (a.wide, t, true)) * riseAt (a.rise, t) + a.steps.next();
    if (a.seamLeft > 0) y += a.seam * seamShape ((float) a.seamLeft-- / (float) a.seamLength);
    return y;
}

// Two shapes that differ add up in power: as loud all the way from the one to the other
void Engine::setBalance()
{
    const float b = balanceNow, all = std::sqrt ((1 - b) * (1 - b) + b * b);
    gain1 = b <= 0 ? 1.0f : (1 - b) / all;
    gain2 = b <= 0 ? 0.0f : b / all;
}

void Engine::process (float* const* channels, int numChannels, int count)
{
    const auto r = (float) rate;
    auto glide = [r] (float seconds) { return 1 - std::exp (-1 / (seconds * r)); };
    const float opens = glide (0.008f), closes = glide (0.001f);
    const float lowCutG = 1 - std::exp (-2 * (float) pi * 45 / r), fall = std::exp (-1 / (0.012f * r)), dipFall = std::exp (-1 / (0.012f * r));
    const float quick = glide (0.0015f), slow = glide (0.02f), closing = glide (0.03f), opening = glide (0.0005f), env = glide (0.004f), envDown = glide (0.12f), sinks = glide (0.08f), lasting = glide (0.006f);
    const float bodyG = 1 - std::exp (-2 * (float) pi * 2900 / r);   // (three in a row: -3 dB at 1.5 kHz)
    const float dcG = 1 - std::exp (-2 * (float) pi * 8 / r);
    const float gateLevel = db (wanted.gate), depth = 0.55f;
    const float consonantGain = wanted.consonants <= -60 ? 0 : db (wanted.consonants);

    const bool deep = wanted.listen == low;

    // the filter's envelope
    const bool alone = loudnessAlone();
    lfoOn = lfoWorks (wanted);
    const float dt = 1 / r, slide = dt / 0.04f, rises = dt / (std::max (0.5f, wanted.attack) * 0.001f), knob = dt / 0.015f;
    const float falls = std::exp (-3000 * dt / std::max (1.0f, wanted.decay)), lets = std::exp (-3000 * dt / std::max (1.0f, wanted.release));   // (most of the way in the time set)
    const float held = std::clamp (wanted.sustain, 0.0f, 100.0f) / 100, touching = std::clamp (wanted.touch, 0.0f, 100.0f) / 100;
    auto towards = [knob] (float from, float to) { return from + std::clamp (to - from, -knob, knob); };
    float highest = 0;
    const float balanced = std::clamp (wanted.balance, 0.0f, 100.0f) / 100;
    auto isRound = [] (int shape) { return shape == sine || shape == triangle; };
    auto softFor = [] (int shape, int every) { return shape == sine ? 350.0f : shape == triangle ? 600.0f : shape == voice && every == keep ? 20000.0f : 3000.0f; };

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
        highest8 = std::max (highest8, bright);
        if (! gateOpen && topLevel > gateLevel) { gateOpen = true; openedAt = (double) now; heard = sinceAttack = sinceLost = 0; startNote(); stage = attacking; stageTime = 0; lfoNoteStarts(); }
        else if (gateOpen && topLevel < gateLevel * 0.5f) { gateOpen = false; armed = false; }

        if (++softCount >= every8)
        {
            softCount = 0;
            soft[(size_t) softAt] = body3;
            highs[(size_t) softAt] = highest8;
            highest8 = 0;
            softAt = (softAt + 1) % (int) soft.size();
            if (deep) listenLow();
            else heard = sinceAttack = sinceLost = forever;      // (all of the sound counts)
            const bool attacked = (! alone || lfoOn) && gateOpen && softAt % 8 == 0 && noteStarts();
            if (sinceLfo < 320) ++sinceLfo;
            else if (attacked) { sinceLfo = 0; lfoNoteStarts(); }
            sinceNote = std::min (sinceNote + 1, forever);
            if (sinceNote > 320 && ! alone && gateOpen && softAt % 8 == 0)      // (40 ms: one attack is one note)
            {
                if (touched > 0 && ++touched > std::clamp (1300 * period / rate, 20.0, 45.0))      // (a good cycle later: a stopped string has become quieter, a plucked one hasn't)
                {
                    follows |= joined.loud > touchedAt - 1.0f && joined.loud > joined.usual - 1.5f;
                    touched = 0;
                }
                if (touched == 0 && locked && sinceNote > 640 && pluckedAgain()) { touched = 1; touchedAt = joined.loud; }
                if (attacked || (sinceNote > 640 && follows))
                {
                    const double to = ownLag > 0 ? -12 * std::log2 (ownLag) : -12 * std::log2 (period), way = to - joined.pitch;
                    const bool byPitchOnly = ! attacked && joined.known && locked && std::abs (way) > 0.4 && std::abs (way) < 4;
                    if (byPitchOnly && ! slid.goingBack) { slid.envelope = envelope; slid.stage = (int) stage; }
                    slid.watched = byPitchOnly;
                    slid.going = slid.goingBack = false;
                    slid.way = way > 0 ? 1 : -1;
                    slid.from = to;
                    slid.since = 0;
                    startNote();
                    joined.byPitch = joined.movedOn && ! attacked;
                }
            }
            if (softAt % 8 == 0) follows = joined.movedOn = false;
            moveLfo ((float) every8 / r);
            if (! gateOpen) sinceLook = 0;
            else if (! locked && ++sinceLook >= 20)
            {
                // no cycles yet: every few ms, does it repeat? The same length twice running, and the next one may begin
                sinceLook = 0;
                const auto found = findRepeat (0);
                const bool good = found.same > (! deep ? 0.85f : heard < 2.25 * found.lag / every8 ? 0.75f : 0.9f) && bodyLevel > 0.3f * topLevel;
                seen = good && candidate > 0 && std::abs (found.lag / candidate - 1) < 0.04 ? seen + 1 : 0;
                const bool known = good && (double) now - lostAt < 0.4 * rate && std::abs (found.lag / lastPeriod - 1) < 0.12;
                const bool again = seen >= (known ? 0 : found.lag < rate / 450 ? 4 : deep ? 1 : 2);      // (a pop rings high, but not for long)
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
        if (deep && ready && ! locked && ! begins && candidate > 0)
        {
            // at once, in the middle of the cycle the sound is in
            begins = true;
            const double in = ((double) now - crossing) / candidate;
            ago = in < 2 ? (float) ((in - std::floor (in)) * candidate) : 0.0f;
        }
        if (waiting && (double) now >= nextAt) secondGoesOn();
        if (locked && (double) now >= lastStart + length) { begins = true; ago = std::min (1.0f, (float) ((double) now - lastStart - length)); }
        if (begins)
        {
            const float share = std::min (ago, 1.0f);
            energy -= share * strength; counted -= share;     // the sample it falls in belongs to both cycles, each its share
            cycleStarts ((double) now - ago, ago);
            energy = share * strength; counted = share;
            if (waiting && (double) now >= nextAt) secondGoesOn();
        }
        before = wave;

        // drawing
        const auto t = (double) now;
        const float first = next (one, t, false);
        float y = first, second = 0;
        // (BALANCE waits until the second shape is there, if it is turned up in the middle of a note)
        const float wish = locked && ! twoLives ? 0.0f : balanced;
        if (balanceNow != wish) { balanceNow += std::clamp (wish - balanceNow, -slide, slide); setBalance(); }
        if (twoLives || balanceNow > 0) second = next (two, t, true);     // (a note that has ended fades out in both)
        if (balanceNow > 0) y = gain1 * first + gain2 * second;
        dcOut += dcG * (y - dcOut);
        y -= dcOut;

        // the shape where there are cycles, the sound itself where there are none
        const bool cycles = gateOpen && locked;
        shaped += quick * ((cycles ? 1.0f : 0.0f) - shaped);
        const bool noteStart = (deep ? sinceLost < 1200 /* 0.15 s */ : t - openedAt < 0.045 * rate) && bodyLevel > 0.3f * topLevel;
        passed += quick * ((cycles ? 0.0f : noteStart ? 1.0f : consonantGain) - passed);
        const bool rounded = isRound (wanted.shape);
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
        stageTime += dt;
        if (slid.watched || slid.goingBack) comeBack (rises, falls, held, dt);
        switch (stage)
        {
            case attacking:
                if (shutting)
                {
                    stageTime = 0;
                    envelope -= dt / 0.004f;
                    if (envelope > 0) break;
                    envelope = 0;
                    shutting = false;
                }
                envelope += rises; if (envelope >= 1) { envelope = 1; stage = decaying; stageTime = 0; } break;
            case decaying: envelope = held + falls * (envelope - held); if (std::abs (envelope - held) < 0.002f) { stage = sustaining; stageTime = 0; } break;
            case sustaining: envelope = held + falls * (envelope - held); break;   // (SUSTAIN turned while a note is held glides there)
            case releasing: envelope *= lets; if (envelope < 1e-4f) { envelope = 0; stage = resting; stageTime = 0; } break;
            default: break;
        }
        if (! gateOpen && stage != resting && stage != releasing) { stage = releasing; stageTime = 0; }
        byLoudness = towards (byLoudness, alone ? 1.0f : 0.0f);
        touchNow = towards (touchNow, touching);
        float opened = loudness;                   // (loudness alone: exactly that)
        const float levelDb = 20 * std::log10 (std::max (topLevel, 1e-5f));     // (not shared with loudNow: its last bits are what older songs sound like)
        playedDb += (levelDb > playedDb ? quick : sinks) * (levelDb - playedDb);
        loudestDb = std::max ({ playedDb, loudestDb - 1.5f * dt, wanted.gate });    // (sinks slowly: the scale finds the player's own)
        if (byLoudness < 1 || touchNow != 0.5f)
        {
            const float counts = std::min (1.0f, 2 * touchNow), steep = std::max (0.0f, 2 * touchNow - 1);
            const float strong = std::clamp (1 + (playedDb - loudestDb) / 14, 0.0f, 1.0f), felt = loudness + steep * (strong - loudness);
            opened = (envelope + byLoudness * (1 - envelope)) * (1 - counts + counts * felt);
        }
        highest = std::max (highest, opened);
        const float octaves = cut + wanted.follow / 100 * pitchOct + wanted.open * opened;
        const float hz = std::clamp (std::exp2 (octaves), 20.0f, 20000.0f);
        filterHz = hz;
        const float off = std::clamp ((hz - 16000) / 3000, 0.0f, 1.0f);
        const float filtered = 2 * ladder.process (0.5f * y, hz, k, rate) / (1 + 0.35f * k) * (1 + 0.5f * k);
        y = filtered + off * (y - filtered);

        // a real s stays bright (its highs last; a tick of the lips or tongue, all highs too, is over in a few ms: left bright, it
        // stands alone before a soft shape); everything else that is heard without cycles is softened
        hiss = bodyLevel < 0.3f * topLevel && brightMean > (hiss ? 0.1f : 0.2f) * brightPeak;
        dull += (hiss ? opens : closes) * ((hiss ? 0.0f : 1.0f) - dull);
        float own = softFor (wanted.shape, wanted.every);
        float shapedNow = rounded ? shapedSoft : shaped, passedNow = rounded ? passedSoft : passed, thrice = wanted.shape == sine ? 1.0f : 0.0f;
        if (balanceNow > 0)
        {
            // two shapes: between what suits the one and the other
            const float own2 = softFor (wanted.shape2, wanted.every2), b = balanceNow, soft = b * (isRound (wanted.shape2) ? 1.0f : 0.0f) + (1 - b) * (rounded ? 1.0f : 0.0f);
            if (own2 != own) own *= std::pow (own2 / own, b);
            shapedNow = shaped + soft * (shapedSoft - shaped);
            passedNow = passed + soft * (passedSoft - passed);
            thrice = b * (wanted.shape2 == sine ? 1.0f : 0.0f) + (1 - b) * thrice;
        }
        if (shown1 != nullptr) { shown1[i] = first * shaped * gateGain; shown2[i] = second * shaped * gateGain; }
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
            const float softened = thrice >= 1 ? soft3[c] : thrice <= 0 ? soft2[c] : soft2[c] + thrice * (soft3[c] - soft2[c]);     // (a sine: once more, it has no highs at all)
            const float effect = (y * shapedNow + (dry + dull * (softened - dry)) * passedNow) * gateGain;
            channels[c][i] = (dry + wet * (effect - dry)) * out;
        }
        ++now;
    }
    shown1 = shown2 = nullptr;
    envNow.store (envelope, std::memory_order_relaxed);
    lfoShown.store (lfoNow, std::memory_order_relaxed);
    stageNow.store (stage, std::memory_order_relaxed);
    stageTimeNow.store (stageTime, std::memory_order_relaxed);
    openedNow.store (std::max (gateOpen ? highest : 0.0f, openedNow.load (std::memory_order_relaxed)), std::memory_order_relaxed);   // (a reading taken in between shows again: harmless)
}
} // namespace fx::cycleshaper
