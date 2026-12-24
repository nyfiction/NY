// Bass Fuzz: see BassFuzz.h
#include "EffectsCore/BassFuzz.h"
#include <algorithm>
#include <cmath>

namespace fx::bassfuzz
{
namespace
{
constexpr double pi = 3.14159265358979323846;
float gainOf (float db) { return db <= -60 ? 0.0f : std::exp (db * 0.11512925f); }
float dbOf (float g) { return g > 1.0e-10f ? 20.0f * std::log10 (g) : -200.0f; }
float poleOf (double rate, double ms) { return (float) std::exp (-1000.0 / (std::max (0.05, ms) * rate)); }
double curveSum (double v)   // the integral of tanh: ln cosh
{
    const double a = std::abs (v);
    return a + std::log1p (std::exp (-2 * a)) - 0.69314718055994531;
}
// a saw's jump, smoothed over a sample each side
float edge (double t, double d)
{
    if (t < d) { const double u = t / d; return (float) (u + u - u * u - 1); }
    if (t > 1 - d) { const double u = (t - 1) / d; return (float) (u * u + u + u + 1); }
    return 0;
}
float saw (double t, double d) { return (float) (2 * t - 1) - edge (t, d); }
double wrap (double t) { return t >= 1 ? t - 1 : t; }
// one oscillator of the chosen waveform at its turn t (d: a sample's worth of it; width: the pulse's, 0.05-0.5). Every one has its fundamental
// where a saw's is, so the lock to the string holds whatever is chosen, and about a saw's loudness (the same RMS before the filter).
float oscillator (int wave, double t, double d, double width)
{
    switch (wave)
    {
        case pulseWave:   // two saws a width apart, placed so its fundamental is a saw's (at 50 %: a square)
        {
            const double from = 0.25 - width / 2, u = wrap (t + from + (from < 0 ? 1 : 0));
            return (float) (0.2886751 / std::sqrt (width * (1 - width))) * (saw (u, d) - saw (wrap (u + width), d));
        }
        case triangleWave: { const double u = wrap (t + 0.75); return (float) (1 - 4 * std::abs (u - 0.5)); }   // (no jumps: nothing to smooth under 2 kHz)
        default: return saw (t, d);
    }
}

// elliptic half-band all-pass coefficients (as EffectsCore's Console Drive)
std::vector<double> halfBand (int count, double transition)
{
    const double t = std::tan ((1 - 2 * transition) * pi / 4), k = t * t, kk = std::pow (1 - k * k, 0.25);
    const double e = 0.5 * (1 - kk) / (1 + kk), e4 = std::pow (e, 4), q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
    const int order = 2 * count + 1;
    std::vector<double> c;
    for (int m = 1; m <= count; ++m)
    {
        double num = 0, den = 0;
        for (int j = 0; j < 20; ++j) num += (j % 2 ? -1 : 1) * std::pow (q, j * (j + 1)) * std::sin ((2 * j + 1) * m * pi / order);
        for (int j = 1; j < 20; ++j) den += (j % 2 ? -1 : 1) * std::pow (q, j * j) * std::cos (2 * j * m * pi / order);
        const double w = 2 * std::pow (q, 0.25) * num / (1 + 2 * den), w2 = w * w;
        const double x = std::sqrt ((1 - w2 * k) * (1 - w2 / k)) / (1 + w2);
        c.push_back ((1 - x) / (1 + x));
    }
    return c;
}
} // namespace

const std::vector<std::pair<std::string, float Settings::*>>& settingNames()
{
    using S = Settings;
    static const std::vector<std::pair<std::string, float S::*>> list {
        { "Input", &S::input }, { "Leveler", &S::leveler }, { "Release", &S::release }, { "Clean", &S::cleanLevel }, { "Clean top", &S::cleanTop }, { "Clean low", &S::cleanLow }, { "Even", &S::cleanEven }, { "Warmth", &S::warmth },
        { "Synth", &S::synthLevel }, { "Detune", &S::detune }, { "Sub", &S::sub }, { "Cutoff", &S::cutoff },
        { "Resonance", &S::resonance }, { "Sweep", &S::sweep }, { "Sweep rise", &S::sweepRise }, { "Sweep fall", &S::sweepFall },
        { "Follow", &S::follow }, { "Fuzz", &S::fuzzLevel }, { "Source", &S::fuzzSource }, { "Low cut", &S::fuzzLowCut },
        { "Sustain", &S::sustain }, { "Tone", &S::tone }, { "Swell", &S::swell },
        { "Swell time", &S::swellTime }, { "Glue", &S::glue }, { "Output", &S::output }, { "Gate", &S::gateDb }, { "Wave", &S::wave }, { "Width", &S::width }, { "Mids", &S::mids }, { "Bias", &S::bias }, { "Octave", &S::octave }, { "Punch", &S::punch },
          { "Filter", &S::filterOn }, { "Filter on all", &S::filterAll }, { "Filter cutoff", &S::filterCutoff }, { "Filter depth", &S::filterDepth },
          { "Filter emphasis", &S::filterEmphasis }, { "Filter attack", &S::filterAttack }, { "Filter decay", &S::filterDecay },
          { "Filter sustain", &S::filterSustain }, { "Filter release", &S::filterRelease }, { "Filter touch", &S::filterTouch } };
    return list;
}

const std::vector<std::string>& waveNames()
{
    static const std::vector<std::string> names { "Saw", "Pulse", "Triangle" };
    return names;
}

ToneShape toneShape (float tone)
{
    struct At { float tone; ToneShape is; };
    static constexpr At points[] { { 0, { 120, 1700, -2, 0 } }, { 25, { 265, 3000, -1, 0 } }, { 75, { 2680, 4395, 4.3f, 0.12f } }, { 100, { 3400, 8000, 3, 0.2f } } };
    int i = 0;
    while (i < 2 && tone > points[i + 1].tone) ++i;
    const auto &a = points[i], &b = points[i + 1];
    const float t = std::clamp ((tone - a.tone) / (b.tone - a.tone), 0.0f, 1.0f);
    return { a.is.body * std::pow (b.is.body / a.is.body, t), a.is.top * std::pow (b.is.top / a.is.top, t), a.is.mids + t * (b.is.mids - a.is.mids), a.is.air + t * (b.is.air - a.is.air) };
}

int LayerTap::readLatest (std::vector<Frame>& out, int count) const
{
    const auto end = written.load (std::memory_order_acquire);
    const auto n = std::min<unsigned long long> ({ (unsigned long long) std::max (0, count), end, ring.size() / 2 });
    out.resize ((size_t) n);
    for (unsigned long long i = 0; i < n; ++i) out[(size_t) i] = ring[(size_t) ((end - n + i) % ring.size())];
    return (int) n;
}

// ------------------------------------------------------------------------------------------------ the note
void NoteFollower::prepare (double rate)
{
    factor = std::max (1, (int) std::lround (rate / 4400.0));
    low = rate / factor;
    design[0] = fx::Biquad::highPass (rate, 25.0);
    design[1] = design[2] = fx::Biquad::lowPass (rate, 420.0);
    longest = (int) std::ceil (low / 28.0);
    shortest = (int) std::floor (low / 700.0);   // (under the highest note's period, so its dip is seen before its peak)
    hop = std::max (1, (int) std::lround (0.0025 * low));
    ring.assign ((size_t) (2 * longest + 8), 0.0f);
    line.assign (ring.size(), 0.0f);
    like.assign ((size_t) longest + 3, 0.0);
    reset();
}

void NoteFollower::reset()
{
    for (auto& x : s) x[0] = x[1] = 0;
    std::fill (ring.begin(), ring.end(), 0.0f);
    phase = at = sinceRead = since = agreed = lost = 0;
    note = waiting = 0;
    strange = 0;
    sure = changed = broke = false;
}

bool NoteFollower::push (float in)
{
    double x = in;
    for (int i = 0; i < 3; ++i)
    {
        const auto& d = design[i];
        const double y = d.b0 * x + s[i][0];
        s[i][0] = d.b1 * x - d.a1 * y + s[i][1];
        s[i][1] = d.b2 * x - d.a2 * y;
        x = y;
    }
    if (++phase < factor) return false;
    phase = 0;
    ring[(size_t) at] = (float) x;
    at = at + 1 == (int) ring.size() ? 0 : at + 1;
    since = std::min (since + 1, 1 << 20);
    if (++sinceRead < hop) return false;
    sinceRead = 0;
    read();
    return true;
}

// how alike the newest stretch and the one a lag earlier are: 1 = the same
double NoteFollower::alike (int lag, int stretch) const
{
    const int size = (int) line.size(), w = std::min (size - lag, stretch);
    const float *a = line.data() + (size - w), *b = a - lag;
    float both = 0, power = 1.0e-9f;
    for (int i = 0; i < w; ++i) { both += a[i] * b[i]; power += a[i] * a[i] + b[i] * b[i]; }
    return 2.0 * both / power;
}

void NoteFollower::read()
{
    const int size = (int) ring.size();
    std::copy (ring.begin() + at, ring.end(), line.begin());
    std::copy (ring.begin(), ring.begin() + at, line.begin() + (size - at));
    // the note held so far: does its newest half period still repeat the one before? If not, another has begun, even without
    // a pluck to hear (a soft one, a hammer-on): start listening afresh at once instead of playing the old note on
    if (sure && note > 0)
    {
        const int lag = std::clamp ((int) std::lround (low / note), shortest, longest);
        const double same = alike (lag, std::max (lag / 2, 2 * hop));
        strange = same < 0.6 ? strange + 1 : 0;
        if (same < 0.35) { since = 2 * hop; agreed = strange = 0; sure = false; broke = true; return; }
        if (strange >= 2) { since = 3 * hop; agreed = strange = 0; sure = false; return; }
    }
    const int most = std::min (longest, (since - 4) / 2);   // only lags that fit twice in what was heard since the pluck
    double best = 0;
    if (most > shortest + 2)
    {
        double top = 0;
        for (int k = shortest; k <= most + 1; ++k) like[(size_t) k] = alike (k, std::max (k, (int) (0.008 * low)));
        bool dipped = false;
        struct Peak { double lag, height; };
        std::array<Peak, 24> peaks {};   // between the samples: a high note's period is only a dozen of them
        int n = 0;
        for (int k = shortest + 1; k <= most; ++k)
        {
            if (like[(size_t) k] < 0.5) dipped = true;
            if (dipped && n < 24 && like[(size_t) k] >= like[(size_t) k - 1] && like[(size_t) k] > like[(size_t) k + 1])
            {
                const double a = like[(size_t) k - 1], b = like[(size_t) k], d = like[(size_t) k + 1], bend = a - 2 * b + d;
                const double off = bend < -1e-9 ? std::clamp (0.5 * (a - d) / bend, -0.5, 0.5) : 0.0;
                peaks[(size_t) n] = { k + off, std::min (1.0, b - 0.25 * (a - d) * off) };
                top = std::max (top, peaks[(size_t) n++].height);
            }
        }
        if (top > 0.9)
            for (int i = 0; i < n; ++i)   // the shortest period that is about as good as the best
            {
                if (peaks[(size_t) i].height < top - 0.04) continue;
                best = low / peaks[(size_t) i].lag;
                break;
            }
    }
    if (best > 0)
    {
        auto near = [] (double a, double b) { return b > 0 && std::abs (std::log2 (a / b)) < 0.05; };
        agreed = near (best, waiting) ? agreed + 1 : 1;
        waiting = best;
        // a jump in the middle of a note (no pluck) must be heard longer: a slide or hammer-on is, a stumble is not
        const bool same = sure && near (best, note);
        if (same || agreed >= (sure ? 5 : 3))
        {
            changed = changed || ! near (best, note);
            note = same ? note + 0.3 * (best - note) : best;
            sure = true;
            lost = 0;
            return;
        }
    }
    if (sure && ++lost > 12) sure = false;   // 30 ms without a clear reading
}

// ------------------------------------------------------------------------------------------------ plucks
void PluckFinder::prepare (double rate)
{
    slotLength = std::max (1, (int) std::lround (rate / 1000));
    band[0].g = fx::filters::HighPass12::coefficient (250, rate);
    band[1].g = fx::filters::HighPass12::coefficient (900, rate);
    reset();
}

void PluckFinder::reset()
{
    for (auto& b : band) { b.cut.reset(); b.now = 0; std::fill (std::begin (b.past), std::end (b.past), 0.0f); }
    inSlot = at = 0;
    sinceLast = 1 << 20;
}

bool PluckFinder::push (float x, float quiet)
{
    for (auto& b : band) b.now = std::max (b.now, std::abs (b.cut.process (x, b.g)));
    sinceLast = std::min (sinceLast + 1, 1 << 20);
    if (++inSlot < slotLength) return false;
    inSlot = 0;
    // the newest 2 ms against the 3rd to the 45th before
    bool burst = false;
    const float more[2] { 1.4f, 1.8f }, least[2] { 0.25f * quiet, 0.08f * quiet };
    for (int i = 0; i < 2; ++i)
    {
        auto& b = band[i];
        b.past[at] = b.now;
        float before = 0;
        for (int k = 2; k < slots; ++k) before = std::max (before, b.past[(at + slots - k) % slots]);
        burst = burst || std::max (b.now, b.past[(at + slots - 1) % slots]) > more[i] * before + least[i];
        b.now = 0;
    }
    at = (at + 1) % slots;
    if (! burst || sinceLast < 50 * slotLength) return false;
    sinceLast = 0;
    return true;
}

// ------------------------------------------------------------------------------------------------ small parts
double Engine::Chain::run (double v)
{
    for (int i = 0; i < n; ++i)
    {
        const double o = c[i] * (v - y[i]) + x[i];
        x[i] = v;
        y[i] = o;
        v = o;
    }
    return v;
}
void Engine::Chain::clear() { for (int i = 0; i < 6; ++i) x[i] = y[i] = 0; }

Engine::Twice::Twice()
{
    static const auto c = halfBand (10, 0.0255);
    for (int i = 0; i < 10; ++i)
    {
        auto& u = i % 2 ? upB : upA;
        auto& d = i % 2 ? downB : downA;
        u.c[u.n++] = c[(size_t) i];
        d.c[d.n++] = c[(size_t) i];
    }
}
void Engine::Twice::clear() { upA.clear(); upB.clear(); downA.clear(); downB.clear(); held = 0; }
void Engine::Twice::up (double v, double& a, double& b) { a = upA.run (v); b = upB.run (v); }
double Engine::Twice::down (double a, double b)
{
    const double y = 0.5 * (downA.run (a) + downB.run (held));
    held = b;
    return y;
}

double Engine::Clip::run (double v)
{
    const double s = curveSum (v), d = v - last;
    const double y = std::abs (d) > 1e-5 ? (s - sum) / d : std::tanh (0.5 * (v + last));
    last = v;
    sum = s;
    return y;
}

// ------------------------------------------------------------------------------------------------ the engine
Engine::Engine() : limiter (fx::createEffect ("Channel Limiter")) {}

void Engine::prepare (double r, int maxBlock)
{
    rate = r;
    follower.prepare (r);
    plucked.prepare (r);
    limiter->set (limiter->paramIndex ("Ceiling"), -1.0f);
    limiter->set (limiter->paramIndex ("Mode"), 0.0f);
    limiter->prepare (r, 1, std::max (most, maxBlock));
    layers.prepare ((int) (0.8 * r));   // (the panel may look back over half of it)
    for (auto& k : knobs) k.pole = poleOf (r, 15);
    stringLow.set (fx::Biquad::lowPass (r, 700));
    airTop.set (fx::Biquad::lowPass (r, std::min (11000.0, 0.4 * r)));   // (the air ends where a bass amplifier's would: over it lies mostly what the clipping folds down)
    reset();
}

void Engine::reset()
{
    follower.reset();
    plucked.reset();
    limiter->reset();
    noteSize = brief = cleanGate = gateSize = 0;
    lift = 1;
    peak = gate = cleanGain = glueGain = stringDc = oscIn = 0;
    sinceOnset = 1;
    swellNow = 1;
    open = false;
    pluckCount = 0;
    preCut.reset(); postCut[0].reset(); postCut[1].reset();
    for (auto* f : { &cleanCut[0], &cleanCut[1], &cleanLow, &stringLow, &postTop[0], &postTop[1], &postMid, &airTop }) f->reset();
    ladder.reset();
    outer.clear(); inner[0].clear(); inner[1].clear();
    first = second = edges = warm = {};
    between = turn = turn2 = turnSub = octaveDc = 0;
    re[0] = re[1] = im[0] = im[1] = 0;
    oscHz = 55;
    stage = resting;
    env = envOpened = envHigh = stageTime = touchLevel = touchRef = filterTouchNow = filterOnNow = filterAllNow = 0;
    fuzzFilter.reset(); allFilter.reset();
    fresh = true;
}

void Engine::process (float* out, int count)
{
    for (int at = 0; at < count; at += most) block (out + at, std::min (most, count - at));
    stringNow.store (dbOf (gateSize), std::memory_order_relaxed);
    openNow.store (open, std::memory_order_relaxed);
    plucksNow.store (pluckCount, std::memory_order_relaxed);
    liftNow.store (dbOf (lift), std::memory_order_relaxed);
    hzNow.store ((float) noteHz(), std::memory_order_relaxed);
    lockedNow.store (oscIn > 0.5f, std::memory_order_relaxed);
    envNow.store (envOpened, std::memory_order_relaxed);
    shapeNow.store (env, std::memory_order_relaxed);
    for (float was = envHighNow.load (std::memory_order_relaxed); envHigh > was && ! envHighNow.compare_exchange_weak (was, envHigh, std::memory_order_relaxed);) {}
    envHigh = 0;
    stageNow.store ((int) stage, std::memory_order_relaxed);
    stageTimeNow.store (stageTime, std::memory_order_relaxed);
}

void Engine::block (float* out, int count)
{
    const Settings s = wanted;
    const auto tone = toneShape (s.tone);
    LayerTap::Frame seen[most];
    // filters that follow the knobs: redesigned in small steps, so turning one does not click
    auto glide = [this] (float& now, float to)
    {
        const float was = now;
        now = fresh ? to : now + 0.35f * (to - now);
        if (std::abs (now - to) < 0.002f * std::abs (to) + 0.001f) now = to;
        return fresh || now != was;
    };
    const double nyquist = 0.45 * rate;
    glide (bodyNow, tone.body);
    glide (preNow, s.fuzzLowCut);
    if (glide (cleanLowNow, s.cleanLow))
    {
        cleanCut[0].set (fx::Biquad::highPass (rate, cleanLowNow, 0.54));
        cleanCut[1].set (fx::Biquad::highPass (rate, cleanLowNow, 1.31));
    }
    if (glide (cleanTopNow, s.cleanTop)) cleanLow.set (fx::Biquad::lowPass (rate, cleanTopNow));
    if (glide (topNow, tone.top))
    {
        const double f = std::min (nyquist, (double) topNow);
        postTop[0].set (fx::Biquad::lowPass (rate, f, 0.54));
        postTop[1].set (fx::Biquad::lowPass (rate, f, 1.31));
    }
    if (glide (midNow, tone.mids + std::clamp (s.mids, -12.0f, 12.0f))) postMid.set (fx::Biquad::peak (rate, 1000, 0.9, std::pow (10.0, midNow / 20)));
    const float target[9] { gainOf (s.input), gainOf (s.cleanLevel), gainOf (s.synthLevel), gainOf (s.fuzzLevel), s.fuzzSource / 100,
                            s.sustain, gainOf (s.output), gainOf (s.sub), s.resonance };
    if (fresh)
    {
        for (size_t i = 0; i < knobs.size(); ++i) knobs[i].now = target[i];
        waveNow = waveWas = std::clamp ((int) std::lround (s.wave), 0, waveCount - 1);
        waveFade = 1;
        widthNow = std::clamp (s.width, 5.0f, 50.0f) / 100;
        biasNow = std::clamp (s.bias, 0.0f, 100.0f) / 100;
        octaveNow = std::clamp (s.octave, 0.0f, 100.0f) / 100;
        heard[0] = hear.clean ? 1.0f : 0.0f; heard[1] = hear.synth ? 1.0f : 0.0f; heard[2] = hear.fuzz ? 1.0f : 0.0f;
        cutNow = s.cutoff;
        airNow = tone.air;
        warmNow = s.warmth / 100;
        follow = s.follow / 100; even = s.cleanEven / 100; glue = s.glue / 100; swell = s.swell / 100; sweep = s.sweep; levelerNow = s.leveler / 100;
        filterOnNow = s.filterOn > 0.5f ? 1.0f : 0.0f;
        filterAllNow = s.filterAll > 0.5f ? 1.0f : 0.0f;
        filterHzNow = std::clamp (s.filterCutoff, 20.0f, 20000.0f);
        filterKNow = 0.04f * std::clamp (s.filterEmphasis, 0.0f, 100.0f);
        filterTouchNow = std::clamp (s.filterTouch, 0.0f, 100.0f) / 100;
    }
    fresh = false;

    const float gateRelease = poleOf (rate, 50), peakDown = poleOf (rate, 90);
    const float cleanUp = s.punch > 0 ? poleOf (rate, 4 + 0.56 * std::min (100.0f, s.punch)) : poleOf (rate, 4), cleanDown = poleOf (rate, 120), glueUp = poleOf (rate, 15), glueDown = poleOf (rate, 100);
    const float gateUp = poleOf (rate, 1.5), gateDown = poleOf (rate, s.release / 6), cleanDownSlow = poleOf (rate, s.release / 3), inStep = (float) (1 / (0.012 * rate)), outStep = (float) (1 / (0.003 * rate));
    const float briefDown = poleOf (rate, 35), sizePole = poleOf (rate, 5), noteDown = poleOf (rate, 2500), liftUp = poleOf (rate, 6), liftDown = poleOf (rate, 1.5);
    constexpr float usualPeak = 0.2f;   // a note of this size is left as it is (-14 dB: what the presets were made with)
    const float openAt = gainOf (s.gateDb), closeAt = openAt * 0.5f, dcPole = poleOf (rate, 12);
    const float preG = fx::filters::HighPass12::coefficient (preNow, rate), bodyG = fx::filters::HighPass12::coefficient (bodyNow, rate);
    const double coupling = 1 - std::exp (-2 * pi * 60 / (4 * rate)), apart = std::pow (2.0, s.detune / 1200.0);
    const float dt = (float) (1 / rate), cutPole = poleOf (rate, 4), swellFall = poleOf (rate, 1.2);   // (SWELL's fall at a new note: most of the way in 3.5 ms)
    if (const int w = std::clamp ((int) std::lround (s.wave), 0, waveCount - 1); w != waveNow) { waveWas = waveFade < 0.5f ? waveWas : waveNow; waveNow = w; waveFade = 0; }
    const float waveStep = (float) (1 / (0.02 * rate)), hearStep = (float) (1 / (0.01 * rate));   // a new waveform fades in over 20 ms, a muted layer out over 10: no click
    const bool hearing[3] { hear.clean, hear.synth, hear.fuzz };
    const float widthWanted = std::clamp (s.width, 5.0f, 50.0f) / 100;
    const float biasWanted = std::clamp (s.bias, 0.0f, 100.0f) / 100, octaveWanted = std::clamp (s.octave, 0.0f, 100.0f) / 100;
    const double octavePole = 1 - std::exp (-2 * pi * 15 / (4 * rate));   // (what the rectified string carries as a steady offset, at 4x)
    auto towards = [] (float& now, float wanted) { now += 0.002f * (wanted - now); if (std::abs (now - wanted) < 1e-4f) now = wanted; };
    // the envelope filter: switched on or off, or between the fuzz and everything, it fades over 10 ms; off, nothing of it runs
    const float filterOnWanted = s.filterOn > 0.5f ? 1.0f : 0.0f, filterAllWanted = s.filterAll > 0.5f ? 1.0f : 0.0f, filterStep = (float) (1 / (0.01 * rate));
    const bool filtering = filterOnWanted > 0 || filterOnNow > 0;
    const float filterHzWanted = std::clamp (s.filterCutoff, 20.0f, 20000.0f), filterKWanted = 0.04f * std::clamp (s.filterEmphasis, 0.0f, 100.0f);
    const float depth = std::clamp (s.filterDepth, 0.0f, 8.0f), held = std::clamp (s.filterSustain, 0.0f, 100.0f) / 100;
    const float rise = dt / (std::max (0.5f, s.filterAttack) * 0.001f);
    const float fall = poleOf (rate, std::max (1.0f, s.filterDecay) / 3), close = poleOf (rate, std::max (1.0f, s.filterRelease) / 3);   // (most of the way in the time set)
    // TOUCH: the string's level against the loudest of late (which sinks over seconds, so the scale finds the player's own),
    // in dB: 14 under it opens nothing, as loud opens all the depth (24 moved it too little: a held note hardly closed it)
    const float touchWanted = std::clamp (s.filterTouch, 0.0f, 100.0f) / 100, touchUp = poleOf (rate, 2), touchDown = poleOf (rate, 40), refDown = poleOf (rate, 6000), touchRange = 14;
    const float knobPole = poleOf (rate, 15), filterTop = (float) std::min (18000.0, 0.45 * rate);
    if (! filtering && stage != resting) { stage = resting; env = envOpened = stageTime = 0; }

    for (int i = 0; i < count; ++i)
    {
        float x = out[i] * knobs[0].to (target[0]);   // (the leveler's gain comes after the listening, below)
        for (auto [now, to] : { std::pair<float*, float> { &follow, s.follow / 100 }, { &even, s.cleanEven / 100 }, { &glue, s.glue / 100 }, { &swell, s.swell / 100 }, { &sweep, s.sweep }, { &levelerNow, s.leveler / 100 } })
            *now += 0.0015f * (to - *now);   // (these glide too: a preset chosen while a note rings must not click)

        // ---- the string: how loud, a new pluck?, which note
        const float size = std::abs (x);
        peak = size > peak ? size + 0.5f * (peak - size) : size + peakDown * (peak - size);
        sinceOnset += dt;
        // (the gate lets go sooner than the rest, yet not within a low B's period: that falls 5.5 dB, and it shuts 6 under where it opens)
        gateSize = size > gateSize ? peak : size + gateRelease * (gateSize - size);
        if (! open && gateSize > openAt) open = true;
        else if (open && gateSize < closeAt) open = false;
        const bool pluck = plucked.push (x, openAt) && open;
        if (pluck) follower.pluck();
        follower.push (x);
        // a new note without a pluck to hear (a hammer-on, a slide): its start is known only once the note is
        const bool other = follower.takeChange(), again = follower.takeBreak();
        if (pluck || (again && open && sinceOnset > 0.08f) || (other && open && sinceOnset > 0.12f))
        {
            sinceOnset = 0;
            ++pluckCount;
            if (filtering) { stage = attack; stageTime = 0; }   // (from where the envelope is: no jump)
        }
        gate = (open ? 1.0f : 0.0f) + (open ? gateUp : gateDown) * (gate - (open ? 1.0f : 0.0f));
        const bool known = open && follower.known();
        cleanGate = open ? 1 + gateUp * (cleanGate - 1) : cleanGate * cleanDownSlow;
        if (! open && cleanGate < 1.0e-3f) { cleanGate = 0; lift = 1; noteSize = 0; }   // all shut: this note's lift must not wait for the next
        // ---- LEVELER: how strong this note was plucked, and so how far all of it is turned up or down
        brief = size > brief ? size : size + briefDown * (brief - size);
        if (sinceOnset < 0.045f) noteSize = brief + sizePole * (noteSize - brief);                  // the pluck: take its measure
        else noteSize = std::max (brief, noteSize * noteDown);                                      // then only a slow fall
        const float wantedLift = ! open || noteSize < 1.0e-5f ? lift
            : std::exp (std::clamp (levelerNow * 0.85f * (std::log (usualPeak) - std::log (noteSize)), -1.4f, 2.8f));   // (-12 .. +24 dB)
        lift = wantedLift + (wantedLift < lift ? liftDown : liftUp) * (lift - wantedLift);
        x *= lift;
        const float loud = std::max (peak * lift, 1.0e-4f);

        // ---- CLEAN: an even, low-passed copy of the bass
        const float overClean = std::max (0.0f, dbOf (loud) + 32.0f) * 0.85f * even;
        cleanGain = overClean + (overClean > cleanGain ? cleanUp : cleanDown) * (cleanGain - overClean);
        // (the saturation sees the string at one size, loud or quiet, so its colour does not come and go with the playing)
        warmNow += 0.002f * (s.warmth / 100 - warmNow);
        const float steady = loud + 0.5f * openAt;
        const double hard = 0.5 + 5.5 * warmNow * warmNow, lean = 0.35 * warmNow;
        const float coloured = (float) ((warm.run (hard * x / steady + lean) - std::tanh (lean)) / std::tanh (hard)) * steady;
        const float body = x + std::min (1.0f, 4.0f * warmNow) * (coloured - x);
        const float clean = cleanGate * cleanLow.process (cleanCut[1].process (cleanCut[0].process (body * gainOf (14.0f * even - cleanGain))));

        // ---- SYNTH: the string's own waveform squared off, then the oscillators, locked to it
        if (known) oscHz = follower.hz();
        const double a = 2 * pi * turn, pole = 1 - std::exp (-2 * pi * 0.22 * oscHz / rate);
        re[0] += pole * (x * std::cos (a) - re[0]);
        im[0] += pole * (-x * std::sin (a) - im[0]);
        re[1] += pole * (re[0] - re[1]);
        im[1] += pole * (im[0] - im[1]);
        const double strength = std::sqrt (re[1] * re[1] + im[1] * im[1]);
        double off = strength > 1e-7 ? std::atan2 (im[1], re[1]) / (2 * pi) - 0.25 : 0;   // a saw's fundamental is a quarter turn ahead of a cosine
        off -= std::floor (off + 0.5);
        const double lock = known ? std::min (1.0, 8 * strength / loud) * off * 0.35 * oscHz : 0;
        const double d = std::clamp ((oscHz + std::clamp (lock, -0.12 * oscHz, 0.12 * oscHz)) / rate, 1e-5, 0.4), d2 = std::min (0.4, d * apart);
        playedHz = d * rate;
        turn = wrap (turn + d);
        turn2 = wrap (turn2 + d2);
        turnSub = wrap (turnSub + 0.5 * d);
        oscIn = known ? std::min (1.0f, oscIn + inStep) : std::max (0.0f, oscIn - outStep);
        float osc;
        if (waveNow == sawWave && waveFade >= 1) osc = s.detune > 0.05f ? 0.62f * (saw (turn, d) + saw (turn2, d2)) : saw (turn, d);   // (as before 1.17.0, bit for bit)
        else
        {
            widthNow += 0.002f * (widthWanted - widthNow);
            auto two = [&] (int w) { return s.detune > 0.05f ? 0.62f * (oscillator (w, turn, d, widthNow) + oscillator (w, turn2, d2, widthNow)) : oscillator (w, turn, d, widthNow); };
            osc = two (waveNow);
            if (waveFade < 1) { osc = waveFade * osc + (1 - waveFade) * two (waveWas); waveFade = std::min (1.0f, waveFade + waveStep); }
        }
        osc += knobs[7].to (target[7]) * (saw (turnSub, 0.5 * d) - saw (wrap (turnSub + 0.5), 0.5 * d));
        // (driven hard: its edges must be as sharp as a saw's, or the filter has nothing to open on until the oscillators are in)
        const float square = (float) edges.run (16.0 * stringLow.process (x) / (loud + 0.5f * openAt) + 2.0);
        stringDc = square + dcPole * (stringDc - square);
        const float wave = oscIn * osc + (1 - oscIn) * 0.8f * (square - stringDc);
        const float ms = sinceOnset * 1000;
        const float move = ms < s.sweepRise ? ms / std::max (0.1f, s.sweepRise) : std::exp (-(ms - s.sweepRise) / std::max (1.0f, s.sweepFall));
        const float aim = s.cutoff * std::exp2 (sweep * move + 0.4f * std::log2 ((float) oscHz / 55.0f));
        cutNow = aim + cutPole * (cutNow - aim);
        const float level = gate * 0.35f * std::pow (std::min (2.0f, loud * 3.0f), follow);
        const float synth = level * ladder.process (0.6f * wave, std::min (cutNow, (float) nyquist), 0.04f * knobs[8].to (target[8]), rate);

        // ---- FUZZ
        const float blend = knobs[4].to (target[4]), push = knobs[5].to (target[5]);
        const float source = preCut.process ((1 - blend) * x + blend * 1.5f * synth, preG);
        const double drive = gainOf (14.0f + 0.22f * push), drive2 = gainOf (6.0f + 0.16f * push);
        double h[2], q[4];
        outer.up (source, h[0], h[1]);
        inner[0].up (h[0], q[0], q[1]);
        inner[0].up (h[1], q[2], q[3]);
        towards (biasNow, biasWanted);
        towards (octaveNow, octaveWanted);
        for (double& v : q)
        {
            // OCTAVE: the string rectified (its steady offset taken out) goes in in its place: twice the note. BIAS: the first stage pushed off
            // its middle, so one side clips sooner (even harmonics; far up, small signals hardly pass: the sputter of a starved fuzz)
            const double rectified = std::abs (v);
            octaveDc += octavePole * (rectified - octaveDc);
            const double in = octaveNow > 0 ? v + octaveNow * octaveNow * octaveNow * (2.4 * (rectified - octaveDc) - v) : v;   // (cubed: the knob even to the ear)
            const double one = biasNow > 0 ? first.run (in * drive + 1.6 * biasNow) : first.run (in * drive);
            between += coupling * (one - between);
            v = second.run ((one - between) * drive2);
        }
        h[0] = inner[1].down (q[0], q[1]);
        h[1] = inner[1].down (q[2], q[3]);
        float fuzz = (float) outer.down (h[0], h[1]);
        fuzz = postCut[1].process (postCut[0].process (fuzz, bodyG), bodyG);
        const float under = postTop[1].process (postTop[0].process (fuzz));
        airNow += 0.002f * (tone.air - airNow);
        fuzz = postMid.process (under + airNow * (airTop.process (fuzz) - under));
        // SWELL: each note starts the fuzz low and lets it grow. A note starting while the last still sounds used to drop it in one
        // sample, a click (the owner heard it, 1.19.0): it now falls there over a few ms; out of silence (the gate shut) it starts there at once
        const float swellWanted = 1 - swell * std::exp (-ms / std::max (1.0f, s.swellTime));
        swellNow = swellWanted >= swellNow || gate < 0.05f ? swellWanted : swellWanted + swellFall * (swellNow - swellWanted);
        fuzz *= 0.35f * gate * swellNow;

        // ---- FILTER: the envelope (a note's start opens it, the gate shutting closes it), then the low-pass on the fuzz or on the sum below
        float filterHz = 0, filterGain = 2;
        if (filtering)
        {
            stageTime += dt;
            switch (stage)
            {
                case attack: env += rise; if (env >= 1) { env = 1; stage = decay; stageTime = 0; } break;
                case decay: env = held + fall * (env - held); if (env - held < 0.002f) { stage = sustaining; stageTime = 0; } break;
                case sustaining: env = held + fall * (env - held); break;   // (a sustain turned while a note is held glides there)
                case releasing: env *= close; if (env < 1e-4f) { env = 0; stage = resting; stageTime = 0; } break;
                case resting: env *= close; break;
            }
            if (! open && (stage == attack || stage == decay || stage == sustaining)) { stage = releasing; stageTime = 0; }
            filterOnNow = filterOnWanted > filterOnNow ? std::min (filterOnWanted, filterOnNow + filterStep) : std::max (filterOnWanted, filterOnNow - filterStep);
            filterAllNow = filterAllWanted > filterAllNow ? std::min (filterAllWanted, filterAllNow + filterStep) : std::max (filterAllWanted, filterAllNow - filterStep);
            filterHzNow = filterHzWanted + knobPole * (filterHzNow - filterHzWanted);
            filterKNow = filterKWanted + knobPole * (filterKNow - filterKWanted);
            touchLevel = size + (size > touchLevel ? touchUp : touchDown) * (touchLevel - size);
            touchRef = std::max ({ touchLevel, refDown * touchRef, openAt });
            filterTouchNow = touchWanted + knobPole * (filterTouchNow - touchWanted);
            const float played = std::clamp (1 + dbOf (std::max (touchLevel, 1.0e-6f) / touchRef) / touchRange, 0.0f, 1.0f);
            const float opened = env * (1 - filterTouchNow + filterTouchNow * played);
            envOpened = opened;
            envHigh = std::max (envHigh, opened);
            filterHz = std::min (filterTop, filterHzNow * std::exp2 (depth * opened));
            filterGain = 2.0f * (1 + filterKNow) / (1 + 0.35f * filterKNow);   // (in at half, out made up: what lies under the cutoff keeps its level, whatever the emphasis)
            if (const float w = filterOnNow * (1 - filterAllNow); w > 0) fuzz += w * (filterGain * fuzzFilter.process (0.5f * fuzz, filterHz, filterKNow, rate) - fuzz);
            else fuzzFilter.reset();
        }

        // ---- the sum
        const float levels[3] { knobs[1].to (target[1]), knobs[2].to (target[2]), knobs[3].to (target[3]) };
        for (int l = 0; l < 3; ++l) heard[l] = hearing[l] ? std::min (1.0f, heard[l] + hearStep) : std::max (0.0f, heard[l] - hearStep);
        float sum = levels[0] * clean * heard[0] + levels[1] * synth * heard[1] + levels[2] * fuzz * heard[2];   // (all heard: x 1, the sum as before 1.17.0)
        if (filtering)
        {
            if (const float w = filterOnNow * filterAllNow; w > 0) sum += w * (filterGain * allFilter.process (0.5f * sum, filterHz, filterKNow, rate) - sum);
            else allFilter.reset();
            if (filterOnNow <= 0) { fuzzFilter.reset(); allFilter.reset(); }
        }
        seen[i] = { x, levels[0] * clean, levels[1] * synth, levels[2] * fuzz, 0 };
        const float overGlue = std::max (0.0f, dbOf (std::abs (sum)) + 20.0f) * 0.5f * glue;
        glueGain = overGlue + (overGlue > glueGain ? glueUp : glueDown) * (glueGain - overGlue);
        out[i] = sum * gainOf (3.0f * glue - glueGain) * knobs[6].to (target[6]);
    }
    fx::Buffer block (&out, 1, 0, count);
    limiter->process (block);
    for (int i = 0; i < count; ++i)
    {
        seen[i][mix] = out[i];
        layers.push (seen[i]);
    }
}
} // namespace fx::bassfuzz

// ------------------------------------------------------------------------------------------------ as an effect
namespace fx
{
namespace
{
class BassFuzz : public Effect
{
public:
    BassFuzz() : Effect ("Bass Fuzz", specsOf()) {}
    void prepare (double rate, int, int maxBlock) override
    {
        one.assign ((size_t) std::max (1, maxBlock), 0.0f);
        engine.set (now());
        engine.prepare (rate, maxBlock);
    }
    void reset() override { engine.reset(); }
    double tailSeconds() const override { return 0.3; }
    float takeLowestGain() override { return engine.takeLowestLimiterGain(); }
    // the bass is one sound: the channels are summed, and each gets the result
    void process (Buffer& b) override
    {
        const int n = b.numFrames(), channels = b.numChannels();
        if (channels <= 0) return;
        engine.set (now());
        for (int i = 0; i < n; ++i)
        {
            float v = 0;
            for (int c = 0; c < channels; ++c) v += b.sampleAt (c, i);
            one[(size_t) i] = v / (float) channels;
        }
        engine.process (one.data(), n);
        for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) b.setSampleAt (c, i, one[(size_t) i]);
    }
private:
    bassfuzz::Engine engine;
    std::vector<float> one;
    bassfuzz::Settings now() const
    {
        bassfuzz::Settings s;
        const auto& names = bassfuzz::settingNames();
        for (size_t i = 0; i < names.size(); ++i) s.*names[i].second = get ((int) i);
        return s;
    }
    static std::vector<ParamSpec> specsOf()
    {
        struct Range { const char *name, *unit; float lo, hi; int decimals; };
        static const Range ranges[] {
            { "Input", "dB", -24, 24, 1 }, { "Leveler", "%", 0, 100, 0 }, { "Release", "ms", 40, 2000, 0 }, { "Clean", "dB", -60, 6, 1 }, { "Clean top", "Hz", 70, 3000, 0 },
            { "Clean low", "Hz", 25, 150, 0 }, { "Even", "%", 0, 100, 0 }, { "Warmth", "%", 0, 100, 0 }, { "Synth", "dB", -60, 6, 1 }, { "Detune", "cents", 0, 20, 1 }, { "Sub", "dB", -60, 0, 1 },
            { "Cutoff", "Hz", 200, 4000, 0 }, { "Resonance", "%", 0, 80, 0 }, { "Sweep", "oct", -2, 4, 1 }, { "Sweep rise", "ms", 1, 300, 0 }, { "Sweep fall", "ms", 20, 1000, 0 },
            { "Follow", "%", 0, 100, 0 }, { "Fuzz", "dB", -60, 6, 1 }, { "Source", "%", 0, 100, 0 }, { "Low cut", "Hz", 60, 400, 0 }, { "Sustain", "%", 0, 100, 0 }, { "Tone", "%", 0, 100, 0 },
            { "Swell", "%", 0, 100, 0 }, { "Swell time", "ms", 10, 400, 0 }, { "Glue", "%", 0, 100, 0 }, { "Output", "dB", -24, 12, 1 }, { "Gate", "dB", -75, -20, 0 }, { "Wave", "", 0, (float) (bassfuzz::waveCount - 1), 0 }, { "Width", "%", 5, 50, 0 }, { "Mids", "dB", -12, 12, 1 }, { "Bias", "%", 0, 100, 0 }, { "Octave", "%", 0, 100, 0 }, { "Punch", "%", 0, 100, 0 },
            { "Filter", "", 0, 1, 0 }, { "Filter on all", "", 0, 1, 0 }, { "Filter cutoff", "Hz", 40, 4000, 0 }, { "Filter depth", "oct", 0, 6, 1 }, { "Filter emphasis", "%", 0, 100, 0 },
            { "Filter attack", "ms", 0.5f, 500, 1 }, { "Filter decay", "ms", 5, 3000, 0 }, { "Filter sustain", "%", 0, 100, 0 }, { "Filter release", "ms", 5, 3000, 0 }, { "Filter touch", "%", 0, 100, 0 } };
        std::vector<ParamSpec> specs;
        const bassfuzz::Settings start;
        for (const auto& [name, field] : bassfuzz::settingNames())
            for (const auto& r : ranges)
                if (name == r.name) specs.push_back ({ name, r.unit, r.lo, r.hi, start.*field, 0, name == "Wave" ? bassfuzz::waveNames() : name == "Filter" ? std::vector<std::string> { "Off", "On" } : name == "Filter on all" ? std::vector<std::string> { "Fuzz", "All" } : std::vector<std::string> {}, r.decimals });
        return specs;
    }
};
} // namespace

std::unique_ptr<Effect> createBassFuzz() { return std::make_unique<BassFuzz>(); }
} // namespace fx
