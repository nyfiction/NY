// FuzLab: DeepFuzz's sound on files, offline (not shipped).
//   FuzLab render <in.wav> <out.wav> [Setting=value ...] [--preset "Classic - Grit"] [--only clean|synth|fuzz] [--lufs -14] [--from s] [--seconds s]
//   FuzLab track  <in.wav>                               CSV: s, Hz (0 = not known), oscillators in, plucks
//   FuzLab fit <in.wav> <target.wav> <from s> <to s> <top Hz> <rounds> [Setting=value ...] [--free Setting,lo,hi ...] [--lows <in.csv> <target.csv>]
//       searches the free settings for the smallest distance between the two third-octave spectra (both at equal power)
#include "FuzEngine.h"
#include "Presets.h"
#include "Wav.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <random>

using Samples = std::vector<float>;
using Field = float fuz::Settings::*;

static Samples mono (const wav::Audio& a)
{
    Samples m ((size_t) a.frames());
    for (auto& c : a.ch) for (size_t i = 0; i < m.size(); ++i) m[i] += c[i] / (float) a.ch.size();
    return m;
}

static Samples part (const Samples& v, double rate, double from, double seconds)
{
    const size_t b = std::min (v.size(), (size_t) (from * rate)), n = (size_t) std::min ((double) (v.size() - b), seconds * rate);
    return Samples (v.begin() + (long) b, v.begin() + (long) (b + n));
}

static double loudness (Samples x, double rate)   // BS.1770 integrated, gated
{
    fx::LoudnessMeter m;
    m.prepare (rate, 1);
    std::vector<double> blocks;
    const int hop = (int) (rate * 0.1);
    float* p = x.data();
    for (int i = 0; i + hop <= (int) x.size(); i += hop)
    {
        fx::Buffer b (&p, 1, i, hop);
        m.process (b);
        if (i >= 3 * hop) blocks.push_back (m.momentaryLufs());
    }
    double floor = -70, mean = -100;
    for (int round = 0; round < 2; ++round)
    {
        double sum = 0;
        int n = 0;
        for (double l : blocks) if (l > floor) { sum += std::pow (10, l / 10); ++n; }
        if (n == 0) return -100;
        mean = 10 * std::log10 (sum / n);
        floor = mean - 10;
    }
    return mean;
}

static void run (fuz::Engine& e, const fuz::Settings& s, Samples& x, double rate)
{
    e.set (s);
    e.prepare (rate, 128);
    for (size_t i = 0; i < x.size(); i += 128) e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i));
}

// third octaves from 40 Hz to top, dB, their power together = 0 dB
static std::vector<double> thirds (const Samples& x, double rate, double top)
{
    static fx::RealFFT fft (14);
    const int n = fft.getSize();
    std::vector<double> power ((size_t) n / 2 + 1);
    Samples d ((size_t) (2 * n));
    for (size_t at = 0; at + (size_t) n <= x.size(); at += (size_t) n / 2)
    {
        std::fill (d.begin(), d.end(), 0.0f);
        for (int i = 0; i < n; ++i) d[(size_t) i] = x[at + (size_t) i] * (float) (0.5 - 0.5 * std::cos (6.283185307 * i / n));
        fft.forward (d.data());
        for (size_t k = 0; k < power.size(); ++k) power[k] += d[2 * k] * d[2 * k] + d[2 * k + 1] * d[2 * k + 1];
    }
    std::vector<double> bands;
    double all = 0;
    for (double f = 39.7; f <= top; f *= std::pow (2.0, 1.0 / 3))
    {
        double s = 1e-12;
        for (int k = (int) (f / 1.1225 * n / rate) + 1; k <= (int) (f * 1.1225 * n / rate) && k <= n / 2; ++k) s += power[(size_t) k];
        bands.push_back (s);
        all += s;
    }
    for (auto& b : bands) b = 10 * std::log10 (b / all);
    return bands;
}

static double distance (const std::vector<double>& a, const std::vector<double>& b)
{
    double s = 0, w = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const double k = b[i] > -45 ? 1 : 0.3, d = std::min (20.0, std::abs (a[i] - b[i]));
        s += k * d * d;
        w += k;
    }
    return std::sqrt (s / w);
}

static Field find (const std::string& name)
{
    for (auto& p : fuz::settingNames()) if (p.first == name) return p.second;
    return nullptr;
}

// A line's portrait, for fitting: five views, each a list of dB values (nan: not enough notes), compared view by view, so
// that a fault in one is not hidden by the others (2026-12-19: a tone within 2.4 dB had boomy, dull note starts).
// The list: an `audiocompare notes` file; late: how much later than its starts the notes sound.
struct Portrait { std::vector<double> tone, lows, partials, between, moments; };
static const char* viewNames[5] { "tone", "lows", "partials", "between", "moments" };

static double powerAt (const Samples& x, long at, int n, double hz, double rate)
{
    const double c = 2 * std::cos (6.283185307179586 * hz / rate);
    double a = 0, b = 0;
    for (int i = 0; i < n; ++i) { const double v = x[(size_t) (at + i)] * (0.5 - 0.5 * std::cos (6.283185307179586 * i / n)) + c * a - b; b = a; a = v; }
    return a * a + b * b - c * a * b + 1e-12;
}
static double median (std::vector<double>& v)
{
    if (v.size() < 3) return std::nan ("");
    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}
static Portrait portraitOf (const Samples& x, double rate, double top, const std::string& list, double shift, double late)
{
    Portrait p;
    p.tone = thirds (x, rate, top);
    struct Note { double start, length, hz; int midi; };
    std::vector<Note> notes;
    std::ifstream f (list);
    std::string row;
    std::getline (f, row);
    while (std::getline (f, row))
    {
        Note n {};
        if (std::sscanf (row.c_str(), "%lf,%lf,%lf,%d", &n.start, &n.length, &n.hz, &n.midi) == 4 && n.length >= 0.2) { n.start += late - shift; notes.push_back (n); }
    }
    const int w = (int) (0.12 * rate);
    std::vector<double> low[4][3], part[4][12], gap[12];
    for (auto& n : notes)
    {
        const long at = (long) ((n.start + 0.06) * rate);
        if (at < 0 || at + w > (long) x.size()) continue;
        double h[12], sum = 0;
        for (int k = 0; k < 12; ++k) sum += h[k] = powerAt (x, at, w, n.hz * (k + 1), rate);
        const int g = n.midi < 32 ? 0 : n.midi < 36 ? 1 : n.midi < 40 ? 2 : 3;
        for (int k = 0; k < 3; ++k) low[g][k].push_back (10 * std::log10 (h[k + 1] / h[0]));
        for (int k = 0; k < 12; ++k) { part[g][k].push_back (10 * std::log10 (h[k] / sum)); gap[k].push_back (10 * std::log10 (powerAt (x, at, w, n.hz * (k + 1.5), rate) / sum)); }
    }
    for (auto& g : low) for (auto& v : g) p.lows.push_back (median (v));
    for (auto& g : part) for (auto& v : g) p.partials.push_back (median (v));
    for (auto& v : gap) p.between.push_back (median (v));
    // lows, mids and highs at four moments of a note, against the whole sound
    const double edge[4] { 25, 250, 1800, 7500 }, time[5] { 0.01, 0.04, 0.08, 0.14, 0.24 };
    double whole = 0;
    for (float v : x) whole += v * v;
    whole /= (double) x.size();
    for (int b = 0; b < 3; ++b)
    {
        fx::BiquadFilter c[4];
        c[0].set (fx::Biquad::highPass (rate, edge[b], 0.54)); c[1].set (fx::Biquad::highPass (rate, edge[b], 1.31));
        c[2].set (fx::Biquad::lowPass (rate, edge[b + 1], 0.54)); c[3].set (fx::Biquad::lowPass (rate, edge[b + 1], 1.31));
        std::vector<double> run (x.size() + 1);
        for (size_t i = 0; i < x.size(); ++i) { float v = x[i]; for (auto& q : c) v = q.process (v); run[i + 1] = run[i] + v * v; }
        for (int t = 0; t < 4; ++t)
        {
            std::vector<double> v;
            for (auto& n : notes)
            {
                const long from = (long) ((n.start + time[t]) * rate), to = (long) ((n.start + time[t + 1]) * rate);
                if (from >= 0 && to < (long) x.size() && n.length > time[t + 1] - 0.04) v.push_back (10 * std::log10 ((run[(size_t) to] - run[(size_t) from]) / (double) (to - from) / whole + 1e-12));
            }
            p.moments.push_back (median (v));
        }
    }
    return p;
}
static std::array<double, 5> differences (const Portrait& a, const Portrait& b)
{
    auto one = [] (const std::vector<double>& u, const std::vector<double>& v, double floor)
    {
        double s = 0; int n = 0;
        for (size_t i = 0; i < u.size(); ++i)
            if (std::isfinite (u[i]) && std::isfinite (v[i])) { const double d = std::min (15.0, std::abs (std::max (floor, u[i]) - std::max (floor, v[i]))); s += d * d; ++n; }
        return n ? std::sqrt (s / n) : 0.0;
    };
    return { one (a.tone, b.tone, -55), one (a.lows, b.lows, -40), one (a.partials, b.partials, -50), one (a.between, b.between, -70), one (a.moments, b.moments, -60) };
}
static std::string inList, targetList;    // --lows
static double listShift = 0, inLate = 0, targetLate = 0;

struct Free { Field p; std::string name; float lo, hi; };

static int fit (const Samples& dry, double rate, const Samples& target, double targetRate, double top, int rounds, fuz::Settings s, const std::vector<Free>& free)
{
    fuz::Engine e;
    const auto goal = thirds (target, targetRate, top);
    const bool full = ! inList.empty();
    const auto want = full ? portraitOf (target, targetRate, top, targetList, listShift, targetLate) : Portrait();
    std::array<double, 5> views {};
    auto score = [&] (const fuz::Settings& v)
    {
        auto y = dry;
        run (e, v, y, rate);
        if (! full) return distance (thirds (y, rate, top), goal);
        views = differences (portraitOf (y, rate, top, inList, listShift, inLate), want);
        static const double weight[5] { 1.5, 1, 1, 0.4, 2 };
        double s2 = 0, w = 0;
        for (int i = 0; i < 5; ++i) { s2 += weight[i] * views[(size_t) i] * views[(size_t) i]; w += weight[i]; }
        return std::sqrt (s2 / w);
    };
    auto say = [&] { if (full) for (int i = 0; i < 5; ++i) std::printf (" %s %.2f", viewNames[i], views[(size_t) i]); };
    double best = score (s);
    std::printf ("start %.2f dB", best); say(); std::printf ("\n");
    std::mt19937 dice (std::getenv ("SEED") ? (unsigned) std::atoi (std::getenv ("SEED")) : 7u);
    std::normal_distribution<float> bell (0, 1);
    for (int r = 0; r < rounds; ++r)
    {
        auto v = s;
        const float width = (std::getenv ("WIDTH") ? (float) std::atof (std::getenv ("WIDTH")) : 0.28f) * std::pow (0.12f, (float) r / (float) rounds);
        for (auto& f : free)
        {
            if (dice() % 3) continue;
            const bool log = f.lo > 0 && f.hi / f.lo > 4;
            const float lo = log ? std::log (f.lo) : f.lo, hi = log ? std::log (f.hi) : f.hi, now = log ? std::log (v.*f.p) : v.*f.p;
            const float next = std::clamp (now + width * (hi - lo) * bell (dice), lo, hi);
            v.*f.p = log ? std::exp (next) : next;
        }
        const double d = score (v);
        if (d < best) { best = d; s = v; }
    }
    score (s);
    std::printf ("best %.2f dB rms", best); say(); std::printf (":");
    for (auto& f : free) std::printf (" \"%s=%.1f\"", f.name.c_str(), s.*f.p);
    auto y = dry;
    run (e, s, y, rate);
    const auto mine = thirds (y, rate, top);
    std::printf ("\n   Hz   target    fuz\n");
    for (size_t i = 0; i < goal.size(); ++i) std::printf ("%5.0f  %6.1f  %6.1f\n", 39.7 * std::pow (2.0, (double) i / 3), goal[i], mine[i]);
    return 0;
}

int main (int argc, char** argv)
{
    const std::string what = argc > 1 ? argv[1] : "";
    const int need = what == "render" ? 4 : what == "track" ? 3 : what == "fit" ? 8 : 99;
    if (argc < need) { std::fprintf (stderr, "usage: FuzLab render|track|fit ... (see the top of FuzLab.cpp)\n"); return 2; }
    wav::Audio a;
    if (! wav::readWav (argv[2], a)) { std::fprintf (stderr, "can't read %s\n", argv[2]); return 1; }
    auto x = mono (a);
    fuz::Settings s;
    fuz::Engine e;
    std::vector<Free> free;
    double lufs = 0, from = 0, seconds = 1e9;
    for (int i = need; i < argc; ++i)
    {
        const std::string t = argv[i], next = i + 1 < argc ? argv[i + 1] : "";
        const auto eq = t.find ('=');
        if (t == "--only") { e.hear = { next == "clean", next == "synth", next == "fuzz" }; ++i; }
        else if (t == "--preset")
        {
            bool found = false;
            for (auto& p : fuz::factoryPresets()) if (p.name == next || p.name.substr (p.name.find (" - ") + 3) == next) { s = p.settings; found = true; }
            if (! found) { std::fprintf (stderr, "no such preset: %s\n", next.c_str()); return 2; }
            ++i;
        }
        else if (t == "--lufs") { lufs = std::atof (next.c_str()); ++i; }
        else if (t == "--from") { from = std::atof (next.c_str()); ++i; }
        else if (t == "--seconds") { seconds = std::atof (next.c_str()); ++i; }
        else if (t == "--lows" && i + 2 < argc) { inList = next; targetList = argv[i + 2]; i += 2; }
        else if (t == "--late") { inLate = std::atof (next.c_str()); ++i; }   // the input's notes sound this much after its list's starts (s)   // <in's notes.csv> <target's notes.csv>: fit these too
        else if (t == "--free")
        {
            char n[64];
            float lo, hi;
            if (std::sscanf (next.c_str(), "%63[^,],%f,%f", n, &lo, &hi) != 3 || ! find (n)) { std::fprintf (stderr, "bad --free %s\n", next.c_str()); return 2; }
            free.push_back ({ find (n), n, lo, hi });
            ++i;
        }
        else if (eq != std::string::npos && find (t.substr (0, eq))) s.*find (t.substr (0, eq)) = (float) std::atof (t.c_str() + eq + 1);
        else { std::fprintf (stderr, "no such setting: %s\n", t.c_str()); return 2; }
    }

    if (what == "fit")
    {
        wav::Audio t;
        if (! wav::readWav (argv[3], t)) { std::fprintf (stderr, "can't read %s\n", argv[3]); return 1; }
        const double b = listShift = std::atof (argv[4]), len = std::atof (argv[5]) - b;
        return fit (part (x, a.rate, b, len), a.rate, part (mono (t), t.rate, b, len), t.rate, std::atof (argv[6]), std::atoi (argv[7]), s, free);
    }

    x = part (x, a.rate, from, seconds);
    if (what == "track")
    {
        e.set (s);
        e.prepare (a.rate, 64);
        std::printf ("s,hz,osc,plucks\n");
        for (size_t i = 0; i + 64 <= x.size(); i += 64)
        {
            e.process (x.data() + i, 64);
            std::printf ("%.4f,%.2f,%.2f,%ld\n", (double) (i + 64) / a.rate, e.noteHz(), e.oscillatorsIn(), e.plucks());
        }
        return 0;
    }
    run (e, s, x, a.rate);
    const double l = loudness (x, a.rate);
    if (lufs < 0) for (auto& v : x) v *= (float) std::pow (10, (lufs - l) / 20);
    float peak = 0;
    for (float v : x) peak = std::max (peak, std::abs (v));
    a.ch.assign (1, x);
    if (! wav::writeWav (argv[3], a)) { std::fprintf (stderr, "can't write %s\n", argv[3]); return 1; }
    std::printf ("%s: %.1f LUFS%s, peak %.1f dBFS\n", argv[3], l, lufs < 0 ? " (then set)" : "", 20 * std::log10 (peak + 1e-9));
    return 0;
}
