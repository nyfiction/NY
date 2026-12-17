// EchoScan's tests on synthetic mixes: a mono "voice" (gliding harmonic notes with vibrato) in the middle, with a
// two-time delay (each side its own time, level and feedback) or a ping-pong, under unrelated stereo material (noise
// drum hits, a pad that differs between the sides); and a mix with no delay at all.
#include "EchoScan/EchoScan.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

namespace
{
constexpr double rate = 44100.0;
constexpr double pi = 3.14159265358979323846;

std::vector<float> voice (double seconds, unsigned seed)
{
    const size_t n = (size_t) (seconds * rate);
    std::vector<float> v (n, 0.0f);
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    double t = 0.3;
    while (t < seconds - 1.0)
    {
        const double dur = 0.2 + 0.6 * u (rng), f0 = 110.0 * std::pow (2.0, 1.6 * u (rng)), glide = (u (rng) - 0.5) * 0.3;
        double phase = 0.0;
        const size_t s0 = (size_t) (t * rate), len = (size_t) (dur * rate);
        for (size_t i = 0; i < len && s0 + i < n; ++i)
        {
            const double tt = (double) i / rate;
            const double f = f0 * std::pow (2.0, glide * tt / dur) * (1.0 + 0.01 * std::sin (2.0 * pi * 5.5 * tt));
            phase += 2.0 * pi * f / rate;
            const double env = std::min ({ 1.0, tt / 0.03, (dur - tt) / 0.08 });
            double x = 0.0;
            for (int h = 1; h <= 20 && f * h < 9000.0; ++h) x += std::sin (h * phase) / h * (h > 3 && h < 8 ? 1.6 : 1.0);
            v[s0 + i] += (float) (0.25 * env * x);
        }
        t += dur + 0.1 + 0.5 * u (rng);
    }
    return v;
}

// echo[n] = level * sum_k fb^(k-1) src[n - k d]
void addDelay (std::vector<float>& out, const std::vector<float>& src, double ms, double levelDb, double fbDb, int repeats = 5)
{
    const size_t d = (size_t) std::llround (ms * 0.001 * rate);
    double g = std::pow (10.0, levelDb / 20.0);
    for (int k = 1; k <= repeats; ++k, g *= std::pow (10.0, fbDb / 20.0))
        for (size_t i = k * d; i < out.size(); ++i) out[i] += (float) (g * src[i - k * d]);
}

void addOthers (std::vector<float>& L, std::vector<float>& R, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> g (0.0, 1.0);
    const size_t n = L.size();
    for (size_t hit = 0; hit < n; hit += (size_t) (0.3 * rate))   // drum-like noise bursts, different on each side
        for (size_t i = 0; i < (size_t) (0.15 * rate) && hit + i < n; ++i)
        {
            const double e = 0.15 * std::exp (-(double) i / (0.03 * rate));
            L[hit + i] += (float) (e * g (rng)); R[hit + i] += (float) (e * g (rng));
        }
    const double notes[] = { 220.0, 277.2, 329.6, 440.0 };
    for (size_t i = 0; i < n; ++i)   // a pad, detuned differently on each side
        for (int k = 0; k < 4; ++k)
        {
            const double t = (double) i / rate;
            L[i] += (float) (0.03 * std::sin (2.0 * pi * notes[k] * 1.003 * t + k));
            R[i] += (float) (0.03 * std::sin (2.0 * pi * notes[k] * 0.997 * t + 2 * k));
        }
}

bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }
}

int main()
{
    const double seconds = 30.0;
    {   // two-time delay, each side repeating itself: left 600 ms -12 dB fb -6, right 450 ms -16 dB fb -9
        const auto v = voice (seconds, 1);
        std::vector<float> L (v), R (v);
        addDelay (L, v, 600.0, -12.0, -6.0);
        addDelay (R, v, 450.0, -16.0, -9.0);
        addOthers (L, R, 2);
        ny::echoscan::Settings set;
        set.bpm = 100.0;
        const auto r = ny::echoscan::scan (L.data(), R.data(), L.size(), rate, set);
        std::printf ("%s", ny::echoscan::report (r, set).c_str());
        CHECK (r.found);
        CHECK (near (r.left.ms, 600.0, 0.1));
        CHECK (near (r.right.ms, 450.0, 0.1));
        CHECK (near (r.left.repeats[0].levelDb, -12.0, 2.0));
        CHECK (near (r.right.repeats[0].levelDb, -16.0, 2.0));
        CHECK (near (r.left.feedbackDb, -6.0, 2.0));
        CHECK (near (r.right.feedbackDb, -9.0, 2.5));
        CHECK (r.left.note == "1/4" && r.right.note == "1/8 dotted");
        CHECK (! r.pingPong);
        CHECK (r.others.empty());
    }
    {   // the same from 10 s on only (sound before is history)
        const auto v = voice (seconds, 3);
        std::vector<float> L (v), R (v);
        addDelay (L, v, 600.0, -12.0, -6.0);
        addDelay (R, v, 743.0, -12.0, -6.0);
        addOthers (L, R, 4);
        ny::echoscan::Settings set;
        set.from = 10.0; set.to = 25.0; set.bpm = 100.0;
        const auto r = ny::echoscan::scan (L.data(), R.data(), L.size(), rate, set);
        std::printf ("%s", ny::echoscan::report (r, set).c_str());
        CHECK (near (r.left.ms, 600.0, 0.1) && near (r.right.ms, 743.0, 0.1));
        CHECK (near (r.left.repeats[0].levelDb, -12.0, 2.0) && near (r.right.repeats[0].levelDb, -12.0, 2.0));
        CHECK (r.right.note == "5/16 (1/4 + 1/16)" && near (r.right.noteErrorMs, -7.0, 0.2));   // off the grid
    }
    {   // ping-pong: the mono source into the left line (300 ms), its repeats bounce right, left, ...
        const auto v = voice (seconds, 5);
        std::vector<float> L (v), R (v);
        const size_t d = (size_t) (0.3 * rate);
        double g = std::pow (10.0, -10.0 / 20.0);
        for (int k = 1; k <= 6; ++k, g *= 0.5)
            for (size_t i = k * d; i < L.size(); ++i) (k % 2 ? L : R)[i] += (float) (g * v[i - k * d]);
        addOthers (L, R, 6);
        const auto r = ny::echoscan::scan (L.data(), R.data(), L.size(), rate, {});
        std::printf ("%s", ny::echoscan::report (r, {}).c_str());
        CHECK (near (r.left.ms, 300.0, 0.1) && near (r.right.ms, 600.0, 0.1));
        CHECK (r.pingPong);
    }
    {   // no delay at all
        const auto v = voice (seconds, 7);
        std::vector<float> L (v), R (v);
        addOthers (L, R, 8);
        const auto r = ny::echoscan::scan (L.data(), R.data(), L.size(), rate, {});
        std::printf ("%s", ny::echoscan::report (r, {}).c_str());
        CHECK (! r.found);
    }
    std::printf ("%d / %d checks passed\n", checks - failed, checks);
    return failed == 0 ? 0 : 1;
}
