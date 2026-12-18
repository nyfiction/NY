// ResonanceScan's tests: synthetic sounds whose resonances are known (a bell on noise, a ringing drum, a whistle), and
// sounds that must NOT be cut (plain noise, a melody whose harmonics move)
#include "ResonanceScan/Scan.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <random>
#include <vector>

static bool counting = false;
static int allocations = 0;
void* operator new (std::size_t n)
{
    if (counting) ++allocations;
    if (void* p = std::malloc (n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
constexpr double pi = 3.14159265358979323846;

// an RBJ peaking bell, to put a known resonance on a test sound
struct Bell
{
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    Bell (double rate, double f, double q, double db)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2 * pi * f / rate, al = std::sin (w) / (2 * q), a0 = 1 + al / A;
        b0 = (1 + al * A) / a0; b1 = -2 * std::cos (w) / a0; b2 = (1 - al * A) / a0; a1 = b1; a2 = (1 - al / A) / a0;
    }
    float run (float x)
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return (float) y;
    }
};

static std::vector<rs::Finding> scan (const std::vector<float>& s, double rate, rs::Source src = rs::Source::general)
{
    rs::Scanner sc;
    sc.start (rate, rs::settingsFor (src));
    for (size_t p = 0; p < s.size(); p += 512) sc.add (s.data() + p, (int) std::min<size_t> (512, s.size() - p));
    return sc.findings();
}
static void show (const char* what, const std::vector<rs::Finding>& f)
{
    std::printf ("%s:\n", what);
    for (const auto& x : f)
        std::printf ("  %7.1f Hz  Q %4.1f  out %5.1f dB  persist %.2f  ring %5.1f dB  %s%s  cut %5.1f %s thr %.0f  score %.1f\n", x.hz, x.q,
                     x.standOutDb, x.persistence, x.ringDb, rs::kindName (x.kind), x.likelyNote ? " (note)" : "", x.cutDb,
                     x.dynamic ? "dyn" : "static", x.thresholdDb, x.score);
}
static const rs::Finding* near (const std::vector<rs::Finding>& f, double hz, double tolerance)
{
    for (const auto& x : f) if (std::abs (x.hz / hz - 1.0) < tolerance) return &x;
    return nullptr;
}
static int strongNonNotes (const std::vector<rs::Finding>& f)
{
    int n = 0;
    for (const auto& x : f) if (! x.likelyNote && x.cutDb <= -4.0f) ++n;
    return n;
}

static std::vector<float> noise (int n, float sigma, unsigned seed, bool pinkish)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> g (0, sigma);
    std::vector<float> s ((size_t) n);
    float lp = 0;
    for (auto& v : s) { const float w = g (rng); lp = 0.97f * lp + 0.03f * w; v = pinkish ? 0.5f * w + 4.0f * lp : w; }
    return s;
}
// notes of a melody: 5 harmonics, each note 0.4 s, pitches chosen from two octaves
static std::vector<float> melody (int n, double rate, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_int_distribution<int> semis (0, 23);
    std::vector<float> s ((size_t) n);
    const int len = (int) (0.4 * rate);
    for (int start = 0; start < n; start += len)
    {
        const double f0 = 130.81 * std::pow (2.0, semis (rng) / 12.0);
        for (int i = 0; i < len && start + i < n; ++i)
        {
            const double t = i / rate, env = std::min (1.0, t / 0.01) * std::exp (-t * 2.0);
            double v = 0;
            for (int h = 1; h <= 5; ++h) v += std::sin (2 * pi * f0 * h * t) / h;
            s[(size_t) (start + i)] = (float) (0.2 * env * v);
        }
    }
    return s;
}

int main()
{
    for (const double rate : { 48000.0, 96000.0 })
    {
        const int n = (int) (rate * 20);
        // plain noise: nothing to cut
        {
            const auto f = scan (noise (n, 0.05f, 1, false), rate);
            show ("white noise", f);
            CHECK (strongNonNotes (f) == 0);
            const auto p = scan (noise (n, 0.05f, 2, true), rate);
            show ("pinkish noise", p);
            CHECK (strongNonNotes (p) == 0);
        }
        // a +10 dB Q 15 resonance at 450 Hz on pinkish noise: found, about that narrow, about that deep, always there
        {
            auto s = noise (n, 0.05f, 3, true);
            Bell b (rate, 450, 15, 10);
            for (auto& v : s) v = b.run (v);
            const auto f = scan (s, rate);
            show ("noise + 450 Hz resonance", f);
            const auto* x = near (f, 450, 0.02);
            CHECK (x != nullptr);
            if (x)
            {
                CHECK (x->q > 7 && x->q < 30);
                CHECK (x->cutDb <= -5.0f && x->cutDb >= -10.0f);
                CHECK (x->kind == rs::Kind::boxy && ! x->dynamic && ! x->likelyNote);
            }
            CHECK (strongNonNotes (f) == 1);
        }
        // a melody (moving harmonics) on a little noise: no strong cut on anything but notes
        {
            auto s = melody (n, rate, 4);
            const auto bed = noise (n, 0.02f, 5, true);   // (an instrument's own noise: breath, bow, pick)
            for (size_t i = 0; i < s.size(); ++i) s[i] += bed[i];
            const auto f = scan (s, rate);
            show ("melody", f);
            CHECK (strongNonNotes (f) == 0);
            // ... and the same melody through a fixed +9 dB Q 12 resonance at 1800 Hz: that one is found
            Bell b (rate, 1800, 12, 9);
            for (auto& v : s) v = b.run (v);
            const auto g = scan (s, rate);
            show ("melody + 1800 Hz resonance", g);
            const auto* r = near (g, 1800, 0.015);
            CHECK (r != nullptr);
            if (r) CHECK (! r->likelyNote && r->cutDb <= -4.0f);
        }
        // a drum: a noise burst every 0.5 s, its body at 180 Hz (loud, gone in ~80 ms) and an overtone at 410 Hz that
        // rings on (a 350 ms decay): the ring found (Ring; 1.4.0: Static, as every band on a drum), the body left alone
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (6);
            std::normal_distribution<float> g (0, 0.3f);
            const int every = (int) (0.5 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                s[(size_t) i] = (float) (g (rng) * std::exp (-t / 0.015) + 0.6 * std::sin (2 * pi * 180 * t) * std::exp (-t / 0.08)
                                         + 0.12 * std::sin (2 * pi * 410 * t) * std::exp (-t / 0.35)) + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::snareTom));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("ringing drum", f);
            CHECK (sc.hits() >= 30);
            const auto* x = near (f, 410, 0.03);
            CHECK (x != nullptr);
            if (x) CHECK (x->kind == rs::Kind::ring && ! x->dynamic && x->ringDb > 6.0f);
            CHECK (near (f, 180, 0.08) == nullptr);
        }
        // (1.2.0, the owner's "Snare High Overtone") a snare whose overtones line up like a note's harmonics (200 Hz
        // body, 400 / 600 / 800 Hz gone at once) and one of them, 1000 Hz, ringing on: the ring is the drum's, not a
        // held note's, and is found
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (8);
            std::normal_distribution<float> g (0, 0.3f);
            const int every = (int) (0.4 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                double v = g (rng) * std::exp (-t / 0.012) + 0.6 * std::sin (2 * pi * 200 * t) * std::exp (-t / 0.06);
                for (int h = 2; h <= 4; ++h) v += 0.15 * std::sin (2 * pi * 200 * h * t) * std::exp (-t / 0.05);
                v += 0.1 * std::sin (2 * pi * 1000 * t) * std::exp (-t / 0.4);
                s[(size_t) i] = (float) v + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::snareTom));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("snare, overtones in a series, 1000 Hz ringing", f);
            const auto* x = near (f, 1000, 0.03);
            CHECK (x != nullptr);
            if (x) CHECK (x->kind == rs::Kind::ring && ! x->likelyNote && ! x->dynamic);
            // (1.3.0) a ring cuts from 0 dB on, and the release holds from hit to hit (a hit every 0.4 s: 1.5 x = 600 ms)
            if (x) CHECK (x->thresholdDb == 0.0f);
            const double rel = sc.releaseMs (f);
            std::printf ("  release %.0f ms\n", rel);
            CHECK (rel >= 500.0 && rel <= 700.0);
        }
        // (1.5.0) the same snare, its 1000 Hz overtone loud in every hit but dying soon (120 ms): it stands out far in the
        // average, so it is the drum's own, not a note's harmonic, and is found
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (8);
            std::normal_distribution<float> g (0, 0.3f);
            const int every = (int) (0.4 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                double v = g (rng) * std::exp (-t / 0.012) + 0.6 * std::sin (2 * pi * 200 * t) * std::exp (-t / 0.06);
                for (int h = 2; h <= 4; ++h) v += 0.15 * std::sin (2 * pi * 200 * h * t) * std::exp (-t / 0.05);
                v += 0.25 * std::sin (2 * pi * 1000 * t) * std::exp (-t / 0.12);
                s[(size_t) i] = (float) v + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::snareTom));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("snare, overtones in a series, 1000 Hz loud and short", f);
            const auto* x = near (f, 1000, 0.03);
            CHECK (x != nullptr);
            if (x) CHECK (! x->likelyNote);
        }
        // (1.6.0, the owner: "does a strong overtone have overtones an octave above it?") a snare whose 700 Hz ring sounds
        // its own octave (1400 Hz, ringing too, 4.5x quieter) among overtones in a series: the octave is the ring's, not a
        // note's, and is found as well
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (9);
            std::normal_distribution<float> g (0, 0.3f);
            const int every = (int) (0.4 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                double v = g (rng) * std::exp (-t / 0.012) + 0.6 * std::sin (2 * pi * 175 * t) * std::exp (-t / 0.06);
                for (int h = 2; h <= 3; ++h) v += 0.15 * std::sin (2 * pi * 175 * h * t) * std::exp (-t / 0.05);
                v += 0.12 * std::sin (2 * pi * 700 * t) * std::exp (-t / 0.4) + 0.027 * std::sin (2 * pi * 1400 * t) * std::exp (-t / 0.3);
                s[(size_t) i] = (float) v + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::snareTom));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("snare, a 700 Hz ring and its octave", f);
            CHECK (near (f, 700, 0.03) != nullptr);
            const auto* x = near (f, 1400, 0.03);
            CHECK (x != nullptr);
            if (x) CHECK (! x->likelyNote);
        }
        // (1.6.1, the owner's snare's 1.09 kHz "high note") a loud ring at 1000 Hz and, 4 % above it, a faint one that dies
        // more slowly (1040 Hz, 20 dB quieter): the band goes on the loud one
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (10);
            std::normal_distribution<float> g (0, 0.3f);
            const int every = (int) (0.4 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                double v = g (rng) * std::exp (-t / 0.012) + 0.6 * std::sin (2 * pi * 190 * t) * std::exp (-t / 0.06);
                v += 0.1 * std::sin (2 * pi * 1000 * t) * std::exp (-t / 0.25) + 0.01 * std::sin (2 * pi * 1040 * t) * std::exp (-t / 0.6);
                s[(size_t) i] = (float) v + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::snareTom));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("snare, a loud ring at 1000 Hz, a faint slow one at 1040", f);
            CHECK (near (f, 1000, 0.01) != nullptr);
        }
        // (1.7.1, the owner's kick: a strong ring at ~205 Hz) a kick, its thump at 55 Hz gone in 40 ms, a ring at 202 Hz
        // lasting: found, on its frequency, and as a kick's ring cut deeper (wider, 2 + 2 + 2 dB extra) than a snare's
        {
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (11);
            std::normal_distribution<float> g (0, 0.05f);
            const int every = (int) (0.5 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                s[(size_t) i] = (float) (g (rng) * std::exp (-t / 0.01) + 1.5 * std::sin (2 * pi * 55 * t) * std::exp (-t / 0.04)
                                         + 0.08 * std::sin (2 * pi * 202 * t) * std::exp (-t / 0.3)) + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::kick));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("kick, a ring at 202 Hz", f);
            const auto* x = near (f, 202, 0.03);
            CHECK (x != nullptr);
            if (x) CHECK (x->kind == rs::Kind::ring && x->cutDb <= -10.0f && ! x->dynamic);
            CHECK (near (f, 55, 0.1) == nullptr);   // (its thump left alone)
        }
        // (1.8.0, the owner's kick in a song: "failed finding the low ringing") a kick ringing at 210 Hz only 6-8 dB over
        // its neighbours, with rings at 315 and 630 Hz too (a series of 105 Hz, like a held note's 2nd, 3rd and 6th):
        // a kick plays no notes, its ring is found (before: taken for a note's harmonic and dropped)
        {
            // (a noise tail 0.5, rings 0.004: the 210 Hz ring 6-8 dB out; with 8 dB as the kick's mark too it was dropped)
            const double amp = 0.004, tailN = 0.5;
            std::vector<float> s ((size_t) n);
            std::mt19937 rng (12);
            std::normal_distribution<float> g (0, 0.05f);
            const int every = (int) (0.5 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double t = (i % every) / rate;
                double v = g (rng) * std::exp (-t / 0.01) + 1.5 * std::sin (2 * pi * 55 * t) * std::exp (-t / 0.04) + tailN * g (rng) * std::exp (-t / 0.25);
                for (double hz : { 210.0, 315.0, 420.0, 630.0 }) v += amp * std::sin (2 * pi * hz * t) * std::exp (-t / 0.25);
                s[(size_t) i] = (float) v + 0.0005f * g (rng);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::kick));
            for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
            const auto f = sc.findings();
            show ("kick, rings at 210, 315, 420, 630 Hz (a series of 105)", f);
            const auto* x = near (f, 210, 0.03);
            CHECK (x != nullptr);
        }
        // under General the sound says what it is: the drum above is a snare / tom; the same hits with their energy
        // low and falling fast (a 55 Hz thump, gone in ~40 ms) a kick; and a held, sung note (below) and plain noise stay General
        {
            auto drum = [&] (double bodyHz, double bodyAmp, double noiseAmp, double bodyDecay = 0.08)
            {
                std::vector<float> s ((size_t) n);
                std::mt19937 rng (6);
                std::normal_distribution<float> g (0, 1.0f);
                const int every = (int) (0.5 * rate);
                for (int i = 0; i < n; ++i)
                {
                    const double t = (i % every) / rate;
                    s[(size_t) i] = (float) (noiseAmp * g (rng) * std::exp (-t / 0.015) + bodyAmp * std::sin (2 * pi * bodyHz * t) * std::exp (-t / bodyDecay)
                                             + 0.12 * std::sin (2 * pi * 410 * t) * std::exp (-t / 0.35)) + 0.0005f * g (rng);
                }
                return s;
            };
            auto heard = [&] (const std::vector<float>& s)
            {
                rs::Scanner sc;
                sc.start (rate, rs::settingsFor (rs::Source::general));
                for (size_t p = 0; p < s.size(); p += 300) sc.add (s.data() + p, (int) std::min<size_t> (300, s.size() - p));
                const auto r = sc.recognised();
                std::printf ("heard as %s: struck %.1f (fall %.1f dB, rise %.1f dB, %d hits), low %.2f\n", rs::sourceName (r.source),
                             r.struckScore, r.meanFallDb, r.meanRiseDb, r.falls, r.lowShare);
                return std::make_pair (r.source, sc.findings());
            };
            const auto [snare, sf] = heard (drum (180, 0.6, 0.3));
            CHECK (snare == rs::Source::snareTom);
            // (proposed for as a snare / tom: its body left alone, its ring a band; Static, as on any drum)
            CHECK (near (sf, 180, 0.08) == nullptr);
            if (const auto* x = near (sf, 410, 0.03)) CHECK (! x->dynamic && x->thresholdDb == 0.0f); else CHECK (false);
            CHECK (heard (drum (55, 1.5, 0.05, 0.04)).first == rs::Source::kick);   // (a kick's thump: gone in ~40 ms)
            CHECK (heard (noise (n, 0.05f, 7, true)).first == rs::Source::general);
        }
        // a singer: a 220 Hz note with vibrato and 12 harmonics, sung for 0.6 s every 0.8 s, on a little breath noise:
        // its harmonics outlast each onset (they are the note), so nothing rings and nothing is cut
        {
            auto s = noise (n, 0.003f, 9, true);
            double phase = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = std::fmod (i / rate, 0.8);
                const double env = t < 0.6 ? std::min (1.0, t / 0.03) * std::min (1.0, (0.6 - t) / 0.05) : 0.0;
                phase += 2 * pi * 220.0 * (1.0 + 0.012 * std::sin (2 * pi * 5.5 * i / rate)) / rate;
                double v = 0;
                for (int h = 1; h <= 12; ++h) v += std::sin (h * phase) / (h * h * 0.5 + 0.5);
                s[(size_t) i] += (float) (0.15 * env * v);
            }
            const auto f = scan (s, rate, rs::Source::voice);
            show ("singer", f);
            {
                rs::Scanner sc;
                sc.start (rate, rs::settingsFor (rs::Source::general));
                for (size_t p = 0; p < s.size(); p += 512) sc.add (s.data() + p, (int) std::min<size_t> (512, s.size() - p));
                CHECK (sc.recognised().source == rs::Source::general);   // a voice is not a drum
            }
            int rings = 0;
            for (const auto& x : f) if (x.kind == rs::Kind::ring) ++rings;
            CHECK (rings == 0 && strongNonNotes (f) == 0);
        }
        // (1.9.0, the owner: a singer's "boom poom", each syllable short, with B / P pops, was heard as a snare) short
        // sung syllables jump and fall like hits, but each is a note (a row of harmonics): no drum
        {
            auto s = noise (n, 0.002f, 11, true);
            for (int i = 0; i < n; ++i)
            {
                const double t = std::fmod (i / rate, 0.4);
                const double env = std::min (1.0, t / 0.005) * (t < 0.03 ? 1.0 : std::exp (-(t - 0.03) / 0.035));
                double v = 0;
                for (int h = 1; h <= 10; ++h) v += std::sin (2 * pi * 130.0 * h * i / rate) / h;
                const double pop = t < 0.04 ? 0.3 * std::sin (pi * t / 0.04) * std::sin (2 * pi * 45 * t) : 0.0;   // (a B's thump)
                s[(size_t) i] += (float) (0.2 * env * v + pop);
            }
            rs::Scanner sc;
            sc.start (rate, rs::settingsFor (rs::Source::general));
            for (size_t p = 0; p < s.size(); p += 512) sc.add (s.data() + p, (int) std::min<size_t> (512, s.size() - p));
            const auto r = sc.recognised();
            std::printf ("staccato singer: heard as %s, struck %.1f, pitched %.2f\n", rs::sourceName (r.source), r.struckScore, r.pitchedShare);
            CHECK (r.struckScore >= 14.8);   // (struck like a drum: before 1.9.0 heard as one)
            CHECK (r.pitchedShare >= 0.4 && r.source == rs::Source::general);
        }
        // a steady whistle at 3150 Hz, 10 dB under the noise: found, harsh, static
        {
            auto s = noise (n, 0.05f, 7, true);
            for (int i = 0; i < n; ++i) s[(size_t) i] += (float) (0.01 * std::sin (2 * pi * 3150 * i / rate));
            const auto f = scan (s, rate);
            show ("whistle", f);
            const auto* x = near (f, 3150, 0.01);
            CHECK (x != nullptr);
            if (x) CHECK (x->kind == rs::Kind::harsh && ! x->dynamic);
        }
    }
    // add() never allocates (it may be fed from a thread that must not)
    {
        rs::Scanner sc;
        sc.start (48000, {});
        const auto s = noise (48000 * 3, 0.1f, 8, false);
        counting = true;
        allocations = 0;
        for (size_t p = 0; p < s.size(); p += 256) sc.add (s.data() + p, 256);
        counting = false;
        CHECK (allocations == 0);
        CHECK (std::abs (sc.secondsHeard() - 3.0) < 0.5);
        const auto sp = sc.spectrum (120);
        CHECK (sp.hz.size() > 100 && sp.levelDb.size() == sp.hz.size());
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
