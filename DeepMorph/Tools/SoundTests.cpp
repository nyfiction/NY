// DeepMorph's offline tests of the sound. Each line: what, the figure, the limit.
#include "ResultShape.h"
#include "EffectsCore/CycleShaper.h"
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <random>
#include <string>
static long allocations = 0;
void* operator new (size_t n) { ++allocations; if (void* p = std::malloc (n)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, size_t) noexcept { std::free (p); }
using namespace fx::cycleshaper;
using Sound = std::vector<float>;
static int passed = 0, failed = 0;
static void check (bool ok, const std::string& what, double figure, const char* limit)
{
    (ok ? passed : failed)++;
    std::printf ("%s %-66s %10.3f   (%s)\n", ok ? "ok  " : "FAIL", what.c_str(), figure, limit);
}
static const double tau = 6.283185307179586;
static Sound run (Sound x, const Settings& s, double rate = 48000, int block = 64)
{
    Engine e; e.set (s); e.prepare (rate);
    for (int i = 0; i < (int) x.size(); i += block) e.process (x.data() + i, std::min (block, (int) x.size() - i));
    return x;
}
static Sound tone (double hz, double seconds, double rate = 48000, float level = 0.3f)
{
    Sound x ((size_t) (seconds * rate));
    for (size_t i = 0; i < x.size(); ++i) x[i] = level * (float) std::sin (tau * hz * (double) i / rate);
    return x;
}
// like a sung vowel: harmonics under three resonances
static Sound vowel (std::function<double (double)> hz, double seconds, double rate = 48000)
{
    Sound x ((size_t) (seconds * rate));
    double p = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double f = hz ((double) i / rate);
        p += f / rate;
        double v = 0;
        for (int h = 1; h * f < 5000; ++h)
        {
            const double q = h * f, r = 1 / (1 + std::pow ((q - 500) / 90, 2)) + 0.6 / (1 + std::pow ((q - 1100) / 110, 2)) + 0.25 / (1 + std::pow ((q - 2600) / 160, 2));
            v += (0.06 + r) / h * 2 * std::sin (tau * h * p + 0.7 * h);
        }
        x[i] = (float) (0.12 * v * std::min (1.0, (double) i / rate / 0.005));
    }
    return x;
}
static double rms (const Sound& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += x[i] * x[i]; return std::sqrt (s / (double) (b - a)); }
static double dB (double v) { return 20 * std::log10 (std::max (v, 1e-12)); }
static double part (const Sound& x, size_t a, size_t n, double hz, double rate)
{
    std::complex<double> s = 0; double w = 0;
    for (size_t i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos (tau * (double) i / (double) n); s += (double) x[a + i] * h * std::polar (1.0, -tau * hz * (double) i / rate); w += h; }
    return 2 * std::abs (s) / w;
}
// what is left when every harmonic of hz is taken out by least squares, one after the other, against the whole
static double between (const Sound& y, double hz, double rate)
{
    const size_t a = (size_t) rate / 2, n = (size_t) rate;
    double all = 0, inside = 0;
    for (size_t i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos (tau * (double) i / (double) n); all += std::pow (y[a + i] * h, 2); }
    for (double f = hz; f < rate / 2; f += hz) inside += std::pow (part (y, a, n, f, rate), 2) / 2 * 0.375 * (double) n;
    return 10 * std::log10 (std::max (all - inside, 1e-12 * all) / all);
}
int main()
{
    Settings plain;
    plain.gate = -60;
    const char* names[] { "voice", "sine", "triangle", "saw", "pulse" };

    std::puts ("-- the shape");
    for (int s = sine; s < shapeCount; ++s)
        for (double hz : { 110.0, 441.0, 997.0 })
        {
            auto q = plain; q.shape = s; q.width = 30;     // (bent: even a sine then has a second harmonic, so the input left alone can't pass)
            const auto y = run (tone (hz, 2), q);
            const double second = dB (part (y, 48000, 48000, 2 * hz, 48000) / part (y, 48000, 48000, hz, 48000));
            check (second > -20, std::string (names[s]) + " at " + std::to_string ((int) hz) + " Hz: redrawn (its second harmonic, dB)", second, "> -20");
            const double b = between (y, hz, 48000);
            check (b < (s == triangle || (s == sine && hz > 900) ? -45 : -60), "   false tones, dB", b, "< -60; soft corners -45");
            const double l = dB (rms (y, 48000, 90000) / rms (tone (hz, 2), 48000, 90000));
            check (std::abs (l) < 1, "   as loud as the input, dB", l, "+-1");
        }
    { auto q = plain; q.shape = saw; const auto y = run (tone (200, 2), q);
      const double r = part (y, 48000, 48000, 400, 48000) / part (y, 48000, 48000, 200, 48000), r3 = part (y, 48000, 48000, 600, 48000) / part (y, 48000, 48000, 200, 48000);
      check (std::abs (r - 0.5) < 0.02 && std::abs (r3 - 0.333) < 0.02, "a saw's second harmonic is half the first", r, "0.5"); }
    { auto q = plain; q.shape = pulse; const auto y = run (tone (200, 2), q);
      const double r = part (y, 48000, 48000, 400, 48000) / part (y, 48000, 48000, 200, 48000);
      check (r < 0.02, "a 50 % pulse has no second harmonic", r, "< 0.02"); }
    { auto q = plain; q.shape = voice; auto x = vowel ([] (double) { return 140.0; }, 2); const auto y = run (x, q);
      double d = 0; for (size_t i = 20000; i < 90000; ++i) d += std::pow (y[i] - x[i], 2);
      check (dB (std::sqrt (d / 70000) / rms (x, 20000, 90000)) < -30, "voice, every cycle kept: the input itself, dB apart", dB (std::sqrt (d / 70000) / rms (x, 20000, 90000)), "< -30"); }

    std::puts ("-- every 2nd cycle");
    for (float mixed : { 0.0f, 50.0f, 100.0f })
        for (int s : { (int) voice, (int) saw, (int) pulse })
        {
            auto q = plain; q.shape = s; q.every = octaveDown; q.stretch = mixed;
            auto x = vowel ([] (double) { return 200.0; }, 2);
            const auto y = run (x, q);
            const double under = dB (part (y, 48000, 48000, 100, 48000) / part (y, 48000, 48000, 200, 48000));
            check (under > -8, std::string (names[s]) + (mixed == 0 ? " removed" : mixed == 100 ? " stretched" : " half and half") + ": the octave under against the note, dB", under, "> -8");
            const double l = dB (rms (y, 48000, 90000) / rms (x, 48000, 90000));
            check (std::abs (l) < 1.5, "   as loud as the input, dB", l, "+-1.5");
        }

    for (int s : { (int) voice, (int) sine, (int) triangle, (int) saw, (int) pulse })
    {
        // REMOVE to STRETCH: evenly loud all the way, and neither eats the other's low note
        const auto x = vowel ([] (double) { return 160.0; }, 1.5);
        double off = 0, hole = 100, ends[2] {}, low[2] {};
        for (double width : { 50.0, 12.0 })
        {
            auto q = plain; q.shape = s; q.width = (float) width; q.every = octaveDown;
            auto look = [&] (float mixed, double& level, double& under) { q.stretch = mixed; const auto y = run (x, q); level = dB (rms (y, 24000, 70000)); under = dB (part (y, 24000, 48000, 80, 48000)); };
            look (0, ends[0], low[0]); look (100, ends[1], low[1]);
            for (float m : { 10.0f, 30.0f, 50.0f, 70.0f, 90.0f })
            {
                double level, under; look (m, level, under);
                off = std::max (off, std::abs (level - (ends[0] + (ends[1] - ends[0]) * m / 100)));
                hole = std::min (hole, under - std::min (low[0], low[1]));
            }
        }
        check (off < 0.6, std::string (names[s]) + ", from removed to stretched: farthest from evenly loud, dB", off, "< 0.6");
        check (hole > -2, "   the low note against the weaker end's, dB", hole, "> -2");
    }

    for (int s : { (int) sine, (int) triangle, (int) saw })
    {
        // a tick of the mouth 20 ms before a note, after a smaller one that opens the gate: softened. An s in the same place: bright
        const auto note = vowel ([] (double) { return 140.0; }, 0.4);
        Sound x (4800, 0.0f), hiss (9600, 0.0f);
        x.insert (x.end(), note.begin(), note.end());
        unsigned seed = 7;
        auto noise = [&] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1; };
        for (int i = 0; i < 48; ++i) { x[(size_t) (3400 + i)] += 0.015f * noise(); x[(size_t) (3840 + i)] += 0.05f * noise(); }
        float before = 0;
        for (size_t i = 2400; i < 7200; ++i) { const float w = noise(); hiss[i] = 0.05f * (w - before); before = w; }
        auto q = plain; q.gate = -52; q.shape = s; q.every = octaveDown; q.stretch = 80; q.cutoff = 7700;
        auto high = [] (Sound y) { for (int n = 0; n < 4; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1300 / 48000); for (auto& v : y) { l += g * (v - l); v -= l; } } return y; };
        auto peak = [] (const Sound& y, size_t a, size_t b) { double p = 0; for (; a < b; ++a) p = std::max (p, (double) std::abs (y[a])); return p; };
        const double tick = dB (peak (high (run (x, q)), 3800, 4200) / peak (high (x), 3800, 4200));
        const double want = s == saw ? -4 : -15;
        check (tick < want, std::string (names[s]) + ": the highs of a mouth's tick before a note, dB", tick, s == saw ? "< -4" : "< -15");
        const double kept = dB (rms (high (run (hiss, q)), 3600, 7000) / rms (high (hiss), 3600, 7000));
        check (kept > -1.5, "   and of an s, dB", kept, "> -1.5");
    }
    for (int s : { (int) sine, (int) triangle })
        for (float mixed : { -1.0f, 100.0f })
        {
            // a sound with no highs of its own, begun gently, then six times louder within a cycle: no corner where the shape
            // takes its place, none where the loudness changes
            Sound x (4800, 0.0f);
            double phase = 0;
            for (int i = 0; i < 48000; ++i)
            {
                phase += tau * 140 / 48000;
                const double loud = 0.05 * std::min (1.0, i / 1200.0) * (1 + 5 * std::clamp ((i - 24000) / 340.0, 0.0, 1.0));
                x.push_back ((float) (loud * (std::sin (phase) + 0.5 * std::sin (2 * phase + 1))));
            }
            auto q = plain; q.shape = s; q.every = mixed < 0 ? keep : octaveDown; q.stretch = std::max (0.0f, mixed);
            const auto y = run (x, q);
            auto h = y;
            for (int n = 0; n < 4; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1300 / 48000); for (auto& v : h) { l += g * (v - l); v -= l; } }
            auto peak = [] (const Sound& v, int a, int b) { double p = 0; for (; a < b; ++a) p = std::max (p, (double) std::abs (v[(size_t) a])); return p; };
            const double begin = dB (peak (h, 4800, 9600) / peak (y, 14400, 24000)), louder = dB (peak (h, 28500, 31000) / peak (y, 38000, 48000));
            const double own = dB (peak (h, 40000, 48000) / peak (y, 40000, 48000)), most = s == sine ? -58 : own + 6;     // (a triangle has some of its own)
            check (begin < most, std::string (names[s]) + (mixed < 0 ? "" : " stretched") + ": highs where it begins, dB under the sound", begin, s == sine ? "< -58" : "< its own + 6");
            check (louder < most, "   and where it gets louder", louder, s == sine ? "< -58" : "< its own + 6");
        }
    for (int s : { (int) sine, (int) triangle })
    {   // softer corners, but not a late note: a sound that gets six times louder at once is that loud in the output as soon as with a saw
        Sound x;
        double phase = 0;
        for (int i = 0; i < 48000; ++i) { phase += tau * 140 / 48000; x.push_back ((float) ((i < 24000 ? 0.05 : 0.3) * (std::sin (phase) + 0.5 * std::sin (2 * phase + 1)))); }
        auto reached = [&] (int shape)
        {
            auto q = plain; q.shape = shape;
            const auto y = run (x, q);
            const int n = 48000 / 140;
            auto energy = [&] (int i) { double e = 0; for (int k = i - n; k < i; ++k) e += y[(size_t) k] * y[(size_t) k]; return e; };
            const double full = energy (40000);
            int i = 24000; while (i < 40000 && energy (i) < 0.6 * full) ++i;
            return (i - 24000) / 48.0;
        };
        const double late = reached (s) - reached (saw);
        check (late < 2.5, std::string (names[s]) + ": gets louder this much later than a saw, ms", late, "< 2.5");
    }
    // the picture on the OCTAVE DOWN key is what the engine makes (VOICE's is an example: nothing to compare)
    for (int s : { (int) sine, (int) triangle, (int) saw, (int) pulse })
    {
        double worst = 1;
        for (float mixed : { 0.0f, 25.0f, 50.0f, 80.0f, 100.0f })
        {
            auto q = plain; q.shape = s; q.every = octaveDown; q.stretch = mixed;
            const auto y = run (vowel ([] (double) { return 100.0; }, 1.5), q);
            const deepmorph::ResultShape picture (s, mixed);
            double best = 0;
            for (int shift = 0; shift < 960; ++shift)
            {
                double xy = 0, xx = 0, yy = 0;
                for (int i = 0; i < 960; i += 4) { const double a = y[(size_t) (48000 + shift + i)], b = picture.at (((float) i + 0.5f) / 480); xy += a * b; xx += a * a; yy += b * b; }
                best = std::max (best, xy / std::sqrt (std::max (xx * yy, 1e-12)));
            }
            worst = std::min (worst, best);
        }
        check (worst > 0.97, std::string (names[s]) + ": the key's picture against the sound made, likeness", worst, "> 0.97");
    }

    std::puts ("-- notes that follow each other without a break");
    {
        // how often the envelope starts, and the latest it comes after a note's beginning (ms; 999: a note without one)
        struct Heard { int starts = 0; double latest = 0; };
        auto hear = [] (const Sound& notes, int listen, double each, int count)
        {
            Sound x (4800, 0.0f); x.insert (x.end(), notes.begin(), notes.end());
            Settings s; s.listen = listen; s.shape = saw; s.cutoff = 300; s.open = 3; s.attack = 5; s.decay = 150; s.sustain = 20; s.touch = 0;
            Engine e; e.set (s); e.prepare (48000);
            std::vector<double> at; float since = 1e9f;
            for (size_t i = 0; i + 48 <= x.size(); i += 48)
            {
                e.process (x.data() + i, 48);
                const float t = e.shownStageTime(); const bool rising = e.shownStage() == Engine::attacking;
                if (rising && t < since && t < 0.0011f) at.push_back ((double) i / 48 - 100);
                since = rising ? t : 1e9f;
            }
            Heard h; h.starts = (int) at.size();
            for (int n = 0; n < count; ++n)
            {
                double first = 999;
                for (double t : at) if (t >= n * each - 10 && t < n * each + 150) { first = t - n * each; break; }
                h.latest = std::max (h.latest, first);
            }
            return h;
        };
        const double steps[] { 0, 2, 4, 5, 7, 5, 3, 2, 0, 7, 12, 0 };        // semitones; a new note every 350 ms, 30 ms from one to the next, as loud
        for (auto [hz, listen, name] : { std::tuple { 55.0, (int) low, "LOW, 55 Hz" }, { 130.0, (int) mid, "MID, 130 Hz" }, { 440.0, (int) mid, "MID, 440 Hz" }, { 440.0, (int) high, "HIGH, 440 Hz" } })
        {
            auto line = [&] (double t)
            {
                const int n = std::min (11, (int) (t / 0.35)); const double in = t - 0.35 * n, from = n == 0 ? steps[0] : steps[n - 1];
                return hz * std::exp2 ((from + (steps[n] - from) * std::min (1.0, in / 0.03)) / 12);
            };
            const auto h = hear (vowel (line, 4.2), listen, 350, 12);
            check (h.starts == 12, std::string (name) + ": twelve joined notes, the envelope starts", h.starts, "12");
            check (h.latest < 100 + 2000 / hz, "   the latest, ms after the note begins", h.latest, "< 100 and two cycles");      // (a semitone; most come in 20 .. 50)
            const double wavers = hear (vowel ([hz = hz] (double t) { return hz * std::exp2 (0.7 / 12 * std::sin (tau * 5.5 * t)); }, 4), listen, 0, 1).starts;
            check (wavers == 1, "   vibrato, 70 cents each way: one note", wavers, "1");
            const double slides = hear (vowel ([hz = hz] (double t) { return hz * std::exp2 (3 * t / 12); }, 4), listen, 0, 1).starts;
            check (slides == 1, "   a slow slide over an octave: one note", slides, "1");
        }
        auto sung = vowel ([] (double) { return 150.0; }, 4);                 // la la la on one pitch: 8 dB down between them, and back
        for (size_t i = 0; i < sung.size(); ++i) { const double t = (double) i / 48000, n = std::round (t / 0.4); if (n > 0) sung[i] *= (float) (1 - 0.6 * std::exp (-std::pow ((t - 0.4 * n + 0.03) / 0.02, 2))); }
        const auto h = hear (sung, mid, 400, 10);
        check (h.starts == 10 && h.latest < 40, "one pitch, 8 dB down and up again between the notes: starts", h.starts, "10");
        // a pluck whose measured length still glides on from the note before (that one rings on under it): one note, not two
        for (auto [listen, name] : { std::pair { (int) low, "LOW" }, { (int) mid, "MID" } })
            for (double apart : { 3.0, 5.0, -4.0 })
            {
                auto plucks = vowel ([apart] (double t)
                {
                    const int n = (int) (t / 0.5); const double in = t - 0.5 * n, to = n % 2 ? apart : 0, from = n == 0 ? to : apart - to;
                    return 110 * std::exp2 ((to + (from - to) * std::exp (-in / 0.06)) / 12);
                }, 4);
                for (size_t i = 0; i < plucks.size(); ++i) plucks[i] *= (float) std::exp (-std::fmod ((double) i / 48000, 0.5) * 4);
                const double starts = hear (plucks, listen, 500, 8).starts;
                check (starts == 8, std::string (name) + ", eight plucks " + std::to_string ((int) apart) + " semitones apart, the pitch arriving late: starts", starts, "8");
            }
        // hammer-ons: the pitch jumps within 8 ms, no attack; the envelope starts soon after, not in the middle of the note
        for (auto [hz, listen, frets, name, most] : { std::tuple { 73.0, (int) low, 1, "LOW, 73 Hz", 70.0 }, { 165.0, (int) mid, 1, "MID, 165 Hz", 50.0 },
                                                      { 330.0, (int) mid, 5, "MID, 330 Hz", 90.0 }, { 523.0, (int) high, 7, "HIGH, 523 Hz", 140.0 } })
        {
            const auto on = hear (vowel ([hz = hz, frets = frets] (double t)
            {
                const int n = (int) (t / 0.3); const double in = std::min (1.0, (t - 0.3 * n) / 0.008);
                return hz * std::exp2 (frets * (n == 0 ? 0 : n % 2 ? in : 1 - in) / 12);
            }, 3), listen, 300, 10);
            check (on.starts == 10, std::string (name) + ": ten joined notes, frets apart: " + std::to_string (frets) + ", the envelope starts", on.starts, "10");
            check (on.latest < most, "   the latest, ms after the note begins", on.latest, ("< " + std::to_string ((int) most)).c_str());
        }
        // a slide over seven frets with a slow attack: the filter stays open, its first fret doesn't shut it for the rest of the way
        for (auto [hz, listen, name] : { std::tuple { 65.4, (int) low, "LOW, 65 Hz" }, { 165.0, (int) mid, "MID, 165 Hz" } })
        {
            auto x = vowel ([hz = hz] (double t) { return hz * std::exp2 (std::round (7 * std::clamp ((t - 0.6) / 0.4, 0.0, 1.0)) / 12); }, 1.4);
            Settings s; s.listen = listen; s.shape = saw; s.cutoff = 300; s.open = 3; s.attack = 400; s.sustain = 100; s.touch = 0;
            Engine e; e.set (s); e.prepare (48000);
            double sum = 0; int n = 0;
            for (size_t i = 0; i + 48 <= x.size(); i += 48) { e.process (x.data() + i, 48); if (i >= 28800 && i < 57600) { sum += e.shownEnvelope(); ++n; } }
            check (sum / n > 0.8, std::string (name) + ": a slide, how open the filter stays (0..1)", sum / n, "> 0.8");
        }
        // however open the filter is held, each note shuts it and opens it again, all of the attack
        struct Set { const char* name; float attack, decay, sustain, touch; };
        for (const Set& set : { Set { "S 100", 50, 300, 100, 0 }, { "S 70", 50, 300, 70, 0 }, { "a follower: S 100, TOUCH 100", 20, 200, 100, 100 } })
        {
            Settings s; s.shape = saw; s.cutoff = 300; s.open = 3; s.attack = set.attack; s.decay = set.decay; s.sustain = set.sustain; s.touch = set.touch;
            Engine e; e.set (s); e.prepare (48000);
            auto x = sung; std::vector<float> shut (10, 1.0f), open (10, 0.0f);
            for (size_t i = 0; i + 48 <= x.size(); i += 48)
            {
                e.process (x.data() + i, 48);
                const double t = (double) i / 48; const int n = (int) std::round (t / 400);
                if (n > 0 && n < 10 && std::abs (t - 400 * n) < 60) shut[(size_t) n] = std::min (shut[(size_t) n], e.shownEnvelope());
                if (const int in = (int) (t / 400); in < 10 && t - 400 * in > 20) open[(size_t) in] = std::max (open[(size_t) in], e.shownEnvelope());
            }
            const float least = *std::max_element (shut.begin() + 1, shut.end()), most = *std::min_element (open.begin(), open.end());
            check (least < 0.06f && most > 0.97f, std::string ("   ") + set.name + ": each note shuts the envelope, to", least, "< 0.06, and opens it all the way");
        }
    }
    std::puts ("-- the filter's envelope");
    {
        // notes with a dip between them, never silent: loud, soft, loud, soft
        Sound x (4800, 0.0f);
        const auto v = vowel ([] (double) { return 140.0; }, 2.4);
        const float loud[] { 1, 0.15f, 1, 0.15f };
        for (size_t i = 0; i < v.size(); ++i)
        {
            const size_t note = std::min<size_t> (3, i / 28800), in = i % 28800;
            const double t = (double) in / 48000;
            x.push_back ((float) (v[i] * loud[note] * (0.02 + 0.98 * std::min (1.0, t / 0.003) * std::min (1.0, std::max (0.0, (0.55 - t) / 0.03)))));
        }
        auto q = plain; q.cutoff = 200; q.open = 4;
        auto same = q; same.decay = 20; same.release = 10;
        const auto a = run (x, q), b = run (x, same);
        double d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max (d, (double) std::abs (a[i] - b[i]));
        check (d == 0, "S 100, TOUCH 50, A at its least: loudness alone, D and R change nothing", d, "0");
        struct Seen { int starts = 0; std::vector<float> most, late; };
        auto look = [&] (Settings s)
        {
            Seen seen; Engine e; e.set (s); e.prepare (48000); auto y = x; float since = 1e9f; seen.most.assign (4, 0.0f); seen.late.assign (4, 0.0f);
            for (size_t i = 0; i + 48 <= y.size(); i += 48)
            {
                e.process (y.data() + i, 48);
                const float t = e.shownStageTime(), high = e.takeOpened();
                const int stage = e.shownStage();
                if (stage == Engine::attacking && t < since && t < 0.0011f) ++seen.starts;
                since = stage == Engine::attacking ? t : 1e9f;
                if (i < 4800) continue;
                const size_t note = std::min<size_t> (3, (i - 4800) / 28800), in = (i - 4800) % 28800;
                seen.most[note] = std::max (seen.most[note], high);
                if (in > 21000 && in < 24000) seen.late[note] = std::max (seen.late[note], high);
            }
            return seen;
        };
        auto pluck = q; pluck.attack = 5; pluck.decay = 150; pluck.sustain = 20; pluck.touch = 0;
        const auto even = look (pluck);
        check (even.starts >= 4 && even.starts <= 5, "four notes, never silent between them: the envelope starts", even.starts, "4 .. 5");
        check (*std::min_element (even.most.begin(), even.most.end()) > 0.99f, "   TOUCH 0: the least opened note, loud and soft alike", *std::min_element (even.most.begin(), even.most.end()), "> 0.99");
        check (*std::max_element (even.late.begin(), even.late.end()) < 0.23f, "   later in the note: down to SUSTAIN (0.2)", *std::max_element (even.late.begin(), even.late.end()), "< 0.23");
        pluck.touch = 100;
        const auto felt = look (pluck);
        check (felt.most[0] > 0.8f && felt.most[1] < 0.3f && felt.most[2] > 0.8f && felt.most[3] < 0.3f, "   TOUCH 100: loud notes open it all the way, a soft one (-16 dB)", felt.most[1], "< 0.3");
        // it is heard: the highs just after a note begins, against later
        pluck.touch = 0; pluck.sustain = 0;
        const auto y = run (x, pluck);
        Sound h = y; for (int n = 0; n < 2; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1200 / 48000); for (auto& s : h) { l += g * (s - l); s -= l; } }
        const double falls = dB (rms (h, 4800 + 1500, 4800 + 4000) / rms (h, 4800 + 20000, 4800 + 25000));
        check (falls > 12, "   heard: highs at the start against later, dB", falls, "> 12");
        // a sine has no highs: a filter thrown open under it must not make any
        for (float attack : { 0.5f, 5.0f })
        {
            auto s = pluck; s.shape = sine; s.attack = attack;
            auto open = s; open.sustain = 100; open.attack = 0.5f; open.touch = 50;
            auto corners = [] (const Sound& z) { double most = 0, a1 = 0, a2 = 0, a3 = 0; for (size_t i = 0; i < z.size(); ++i) { most = std::max (most, std::abs (z[i] - 3 * a1 + 3 * a2 - a3)); a3 = a2; a2 = a1; a1 = z[i]; } return most; };
            const double c = dB (corners (run (x, s))), before = dB (corners (run (x, open)));
            check (c < std::max (before + 6, -50.0), "   under a sine, A " + std::to_string (attack).substr (0, 3) + " ms: sharpest corner, dB", c, "< -50, or loudness alone's + 6");
        }
    }

    std::puts ("-- how late");
    for (double hz : { 82.0, 110.0, 220.0, 440.0 })
    {
        struct Got { std::vector<double> t; } got;
        Engine e; auto q = plain; q.listen = hz < 100 ? low : mid; e.set (q); e.prepare (48000);
        e.onCycleData = &got; e.onCycle = [] (void* p, double t, bool, bool) { ((Got*) p)->t.push_back (t); };
        auto x = tone (hz, 1); e.process (x.data(), (int) x.size());
        double p = std::fmod (got.t.back() / 48000 * hz, 1.0); if (p > 0.5) p -= 1;
        check (p / hz * 1000 < 1.5, "a steady " + std::to_string ((int) hz) + " Hz: ms after the cycle begins", p / hz * 1000, "< 1.5");
    }
    for (double hz : { 82.0, 110.0, 220.0, 440.0, 880.0 })
    {
        Sound x (9600, 0.0f); const auto v = vowel ([hz] (double) { return hz; }, 0.5); x.insert (x.end(), v.begin(), v.end());
        const auto y = run (x, plain);
        const float level = 0.25f * (float) rms (x, 20000, 30000);
        size_t a = 9600, b = 9600; while (std::abs (x[a]) < level) ++a; while (std::abs (y[b]) < level) ++b;
        const double ms = ((double) b - (double) a) / 48;
        check (ms < 1.5, "a note begins at " + std::to_string ((int) hz) + " Hz: ms until it is heard", ms, "< 1.5");
    }

    {   // LISTEN FOR LOW: plucked low notes, one after the other. How soon each has its shape, and is anything missing before that
        const double notes[] { 41.2, 55.0, 41.2, 41.2, 73.4, 48.99 };
        const size_t each = 28800;
        Sound x (4800, 0.0f);
        for (double hz : notes)
            for (size_t i = 0; i < each; ++i)
            {
                const double t = (double) i / 48000; double v = 0;
                for (int h = 1; h <= 24; ++h) v += std::sin (3.0 * h / 7) / h * std::exp (-t * (1.5 + 0.7 * h)) * std::sin (tau * hz * h * t);
                x.push_back ((float) (0.5 * v * std::min (1.0, t / 0.001)));
            }
        struct Got { Engine* e; std::vector<std::pair<double, double>> t; } got;   // when a cycle was begun, and where
        Engine e; auto q = plain; q.listen = low; q.consonants = -12; got.e = &e; e.set (q); e.prepare (48000);
        e.onCycleData = &got; e.onCycle = [] (void* p, double t, bool ok, bool) { auto& g = *(Got*) p; if (ok) g.t.push_back ({ (double) g.e->time(), t }); };
        auto y = x; e.process (y.data(), (int) y.size());
        double slowest = 0, hole = 0;
        for (int n = 0; n < (int) std::size (notes); ++n)
        {
            const double from = 4800 + (double) each * n, cycle = 48000 / notes[n];
            double at = 1e9;
            for (size_t i = 0; i + 1 < got.t.size(); ++i)
                if (got.t[i].first >= from && got.t[i].first < from + each - 2 * cycle)
                {
                    const bool right = std::abs ((got.t[i + 1].second - got.t[i].second) / cycle - 1) < 0.08;
                    if (! right) at = 1e9; else if (at > 1e8) at = got.t[i].first;
                }
            slowest = std::max (slowest, (at - from) / cycle);
            const auto a = (size_t) from, w = (size_t) cycle;
            const double usual = dB (rms (y, a + 14400, a + 14400 + 4 * w) / rms (x, a + 14400, a + 14400 + 4 * w));
            for (size_t i = a; i < a + 7200; i += 240) hole = std::min (hole, dB (rms (y, i, i + w) / rms (x, i, i + w)) - usual);
        }
        check (slowest < 1.7, "LOW, plucked: the slowest note has its shape after, cycles", slowest, "< 1.7");
        check (hole > -4, "   the quietest moment of a note's start, against later on, dB", hole, "> -4");
    }

    std::puts ("-- when cycles change");
    {
        // gliding and jumping notes: how much of the time the cycle found is the right one
        struct Got { std::vector<double> t; } got;
        auto f = [] (double t) { return t < 1 ? 110 * std::exp2 (t) : t < 1.5 ? 110.0 : t < 2 ? 330.0 : t < 2.5 ? 146.0 : 294.0; };
        auto x = vowel (f, 3);
        Engine e; e.set (plain); e.prepare (48000); e.onCycleData = &got; e.onCycle = [] (void* p, double t, bool, bool) { ((Got*) p)->t.push_back (t); };
        e.process (x.data(), (int) x.size());
        double good = 0, all = 0;
        for (size_t i = 1; i < got.t.size(); ++i) { const double L = got.t[i] - got.t[i - 1], m = f (got.t[i - 1] / 48000); all += L; if (std::abs (L * m / 48000 - 1) < 0.12) good += L; }
        check (100 * good / all > 97, "a glide and four jumps: % of the time the right cycle", 100 * good / all, "> 97");
        double top = 0; for (auto v : x) top = std::max (top, (double) std::abs (v));
        check (top < 1.2, "   and its highest peak", top, "< 1.2");
    }
    for (double hz : { 130.0, 230.0 })
    {
        // one held note, its vowel changing five times a second (ah - oo - ee): the zero crossings wander, the note doesn't
        Sound x (144000); double p = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / 48000, a = 0.5 + 0.5 * std::tanh (4 * std::sin (tau * 2.5 * t)), f1 = 280 + 450 * a, f2 = 2200 - 1100 * a;
            p += hz / 48000; double v = 0;
            for (int h = 1; h * hz < 4000; ++h)
            {
                // (each harmonic through two resonances, phase and all)
                auto peak = [q = h * hz] (double f, double w) { return f * f / std::complex<double> (f * f - q * q, q * w); };
                v += (peak (f1, 80) * peak (f2, 120) * std::polar (1.0 / h, tau * h * p)).imag();
            }
            x[i] = (float) (0.04 * v);
        }
        struct Got { std::vector<double> t; int lost = 0; } got;
        Engine e; e.set (plain); e.prepare (48000); e.onCycleData = &got;
        e.onCycle = [] (void* q, double t, bool ok, bool) { auto& g = *(Got*) q; if (t > 9600) { g.t.push_back (t); g.lost += ! ok; } };
        e.process (x.data(), (int) x.size());
        double worst = 0; for (size_t i = 1; i < got.t.size(); ++i) worst = std::max (worst, std::abs (1200 * std::log2 ((got.t[i] - got.t[i - 1]) * hz / 48000)));
        check (worst < 60 && got.lost == 0, "a held " + std::to_string ((int) hz) + " Hz, its vowel changing: farthest from the note, cents", worst, "< 60");
    }
    for (int s : { (int) voice, (int) sine, (int) triangle })
        for (float mixed : { -1.0f, 0.0f, 80.0f, 100.0f })     // (-1: all kept)
        {
            // syllables, each on another note, most with a short closing between them: the highs at every attack against
            // those of the held notes (a click is what sticks out)
            if (s == voice && mixed < 0) continue;      // (that is the input itself)
            Sound x;
            for (double hz : { 200.0, 225.0, 210.0, 240.0, 190.0, 200.0 })
            {
                auto v = vowel ([hz] (double) { return hz; }, 0.3);
                for (size_t i = v.size() - 480; i < v.size(); ++i) v[i] *= (float) (v.size() - i) / 480;
                x.insert (x.end(), v.begin(), v.end());
                x.insert (x.end(), hz == 210 ? 0 : 1440, 0.0f);
            }
            auto q = plain; q.shape = s; q.every = mixed < 0 ? keep : octaveDown; q.stretch = std::max (0.0f, mixed);
            auto y = run (x, q);
            const double loud = rms (y, 0, y.size());
            // over 3 kHz (four in a row)
            for (int n = 0; n < 4; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1300 / 48000); for (auto& v : y) { l += g * (v - l); v -= l; } }
            double held = 0, attack = 0; size_t at = 0;
            for (double hz : { 200.0, 225.0, 210.0, 240.0, 190.0, 200.0 })
            {
                for (size_t i = 0; i < 14400; ++i) { auto& to = i < 4800 ? attack : held; if (i < 4800 || (i > 7200 && i < 12000)) to = std::max (to, (double) std::abs (y[at + i])); }
                at += hz == 210 ? 14400 : 15840;
            }
            check (dB (attack / held) < 8 || dB (attack / loud) < -28, std::string (names[s]) + (mixed < 0 ? "" : mixed == 0 ? " removed" : mixed == 100 ? " stretched" : " mostly stretched") + ", attacks: highs over the held note's, dB", dB (attack / held), "< 8, or 28 dB under the sound");
        }
    { Sound x (96000, 0.0f); const auto y = run (x, plain); check (rms (y, 0, 96000) == 0, "silence in, silence out", rms (y, 0, 96000), "0"); }
    { auto x = tone (150, 1); x.resize (96000, 0.0f); const auto y = run (x, plain); check (dB (rms (y, 60000, 96000)) < -100, "a note stops: dBFS 250 ms later", dB (rms (y, 60000, 96000)), "< -100"); }
    {
        std::mt19937 r (3); std::normal_distribution<float> n (0, 0.05f);
        Sound x (96000); float z = 0; for (auto& v : x) { const float w = n (r); v = w - z; z = w; }   // hiss, brighter than white
        auto q = plain; auto y = run (x, q);
        double d = 0; for (size_t i = 9600; i < 96000; ++i) d += std::pow (y[i] - x[i], 2);
        const double apart = dB (std::sqrt (d / 86400) / rms (x, 9600, 96000));
        check (apart < -30, "hiss (an s) passes as it is: dB apart", apart, "< -30");
        q.consonants = -60; y = run (x, q);
        check (dB (rms (y, 9600, 96000) / rms (x, 9600, 96000)) < -30, "   and is gone with CONSONANTS off, dB", dB (rms (y, 9600, 96000) / rms (x, 9600, 96000)), "< -30");
    }

    {
        // a breath: noise through a mouth's resonances, nothing in it repeats
        std::mt19937 r (7); std::normal_distribution<float> n (0, 1);
        Sound x (480000); double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        for (auto& v : x)
        {
            const double w = n (r), a = w + 1.93 * a1 - 0.94 * a2, b = w + 1.90 * b1 - 0.925 * b2;    // about 700 and 1100 Hz, broad
            a2 = a1; a1 = a; b2 = b1; b1 = b; v = (float) (0.002 * (a - a2) + 0.002 * (b - b2) + 0.01 * w);
        }
        struct Got { double last = 0, drawn = 0; bool was = false; } got;
        Engine e; e.set (plain); e.prepare (48000); e.onCycleData = &got;
        e.onCycle = [] (void* p, double t, bool ok, bool) { auto& g = *(Got*) p; if (g.was) g.drawn += t - g.last; g.last = t; g.was = ok; };
        e.process (x.data(), (int) x.size());
        check (100 * got.drawn / 480000 < 10, "a breath: % of it taken for cycles", 100 * got.drawn / 480000, "< 10");
    }

    std::puts ("-- the second shape");
    {
        // both shapes by themselves, as the panel shows them
        auto both = [] (Sound x, const Settings& s, Sound& a, Sound& b, double rate = 48000)
        {
            Engine e; e.set (s); e.prepare (rate); a.assign (x.size(), 0.0f); b = a;
            for (size_t i = 0; i < x.size(); i += 128) { e.showShapes (a.data() + i, b.data() + i); e.process (x.data() + i, (int) std::min<size_t> (128, x.size() - i)); }
            return x;
        };
        auto highs = [] (Sound y)      // over 3 kHz: the loudest 4 ms against the whole sound, dB
        {
            const double all = rms (y, 0, y.size());
            for (int n = 0; n < 4; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1300 / 48000); for (auto& v : y) { l += g * (v - l); v -= l; } }
            double top = 0; for (size_t i = 0; i + 192 < y.size(); i += 192) top = std::max (top, rms (y, i, i + 192));
            return dB (top / all);
        };
        const auto steady = vowel ([] (double) { return 150.0; }, 1.5), sung = vowel ([] (double t) { return 170 + 25 * std::sin (tau * 5 * t) + 40 * t; }, 2.5);
        Sound a, b;
        for (int s = voice; s < shapeCount; ++s)
        {
            // the same as the first: the same sound, wherever BALANCE is (both alike in the middle: 3 dB louder)
            auto q = plain; q.shape = q.shape2 = s; q.width = q.width2 = 35; q.every = q.every2 = octaveDown; q.stretch = q.stretch2 = 70; q.howMuch = q.howMuch2 = 60;
            const auto x = run (sung, q); q.balance = 100; const auto y = run (sung, q);
            double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (x[i] - y[i]));
            check (d < 1e-5, std::string (names[s]) + ": only 2, set as 1 is: the same sound, highest difference", d, "< 0.00001");
        }
        for (float phase : { -90.0f, -45.0f, 45.0f, 90.0f })
            for (int down : { (int) keep, (int) octaveDown })
            {
                // where its lowest note lies against the first's: a sine's
                auto q = plain; q.shape = q.shape2 = sine; q.every = q.every2 = down; q.phase = phase; q.balance = 50;
                both (steady, q, a, b);
                const double hz = down ? 75 : 150; std::complex<double> pa = 0, pb = 0;
                for (size_t i = 24000; i < 24000 + 32000; ++i) { const auto w = std::polar (1.0, -tau * hz * (double) i / 48000); pa += (double) a[i] * w; pb += (double) b[i] * w; }
                const double later = -std::arg (pb / pa) * 360 / tau * (down ? 2 : 1);
                check (std::abs (later - phase) < 3 && std::abs (dB (std::abs (pb / pa))) < 0.2, "PHASE " + std::to_string ((int) phase) + (down ? ", an octave down" : "") + ": later by, degrees", later, "as set, +-3");
            }
        for (int s : { (int) sine, (int) triangle, (int) voice })
            for (int down : { (int) keep, (int) octaveDown })
            {
                // no clicks of its own: on a note that slides and wavers, at any phase, as smooth as the first
                double worst = -200;
                auto q = plain; q.shape = q.shape2 = s; q.every = q.every2 = down;
                both (sung, q, a, b); const double one = highs (a);
                q.balance = 50;
                for (float phase : { -90.0f, -50.0f, -5.0f, 5.0f, 50.0f, 90.0f }) { q.phase = phase; both (sung, q, a, b); worst = std::max (worst, highs (b)); }
                check (worst < std::max (one + 3, -45.0), std::string (names[s]) + (down ? " stretched" : "") + ", a sliding note, any PHASE: highs, dB (the first's " + std::to_string ((int) std::lround (one)) + ")", worst, "+3 at most, or < -45");
            }
        {
            // BALANCE and PHASE turned under a held note
            auto q = plain; q.shape = q.shape2 = sine; q.every2 = octaveDown; auto x = steady; x.insert (x.end(), steady.begin(), steady.end());
            Engine e; e.set (q); e.prepare (48000);
            for (size_t i = 0; i < x.size(); i += 64) { q.balance = i < 30000 ? 0.0f : (i / 9600) % 3 * 50.0f; q.phase = (i / 14400) % 2 ? 90.0f : -90.0f; e.set (q); e.process (x.data() + i, 64 < x.size() - i ? 64 : (int) (x.size() - i)); }
            const double h = highs ([&x] { Sound y (x.begin() + 20000, x.begin() + 120000); for (int i = 0; i < 2000; ++i) y[(size_t) i] *= 0.5f - 0.5f * (float) std::cos (tau * i / 4000); return y; }());
            check (h < -45, "BALANCE and PHASE turned under a sine: highs, dB", h, "< -45");
        }
        {
            auto q = plain; q.listen = low; q.shape = saw; q.shape2 = pulse; q.width2 = 30; q.every2 = octaveDown; q.phase = -60;
            double off = 0; const auto x = vowel ([] (double) { return 90.0; }, 2); q.balance = 0; const double was = dB (rms (run (x, q), 48000, 90000));
            for (float m : { 25.0f, 50.0f, 75.0f, 100.0f }) { q.balance = m; off = std::max (off, std::abs (dB (rms (run (x, q), 48000, 90000)) - was)); }
            check (off < 1.5, "saw to a pulse an octave down: as loud all the way, dB off", off, "< 1.5");
            q.balance = 50; const auto u = run (sung, q, 48000, 64), v = run (sung, q, 48000, 1), w = run (sung, q, 48000, 977);
            double d = 0; for (size_t i = 0; i < u.size(); ++i) d = std::max ({ d, (double) std::abs (u[i] - v[i]), (double) std::abs (u[i] - w[i]) });
            check (d == 0, "two shapes: the same whatever the host's buffer size", d, "0");
        }
        {
            // a pulse's false tones, moved in time
            auto q = plain; q.shape2 = pulse; q.width2 = 30; q.phase = 70; q.balance = 100;
            for (double hz : { 110.0, 441.0, 997.0 }) { const double f = between (run (tone (hz, 2), q), hz, 48000); check (f < -58, "pulse 2 at " + std::to_string ((int) hz) + " Hz, 70 degrees later: false tones, dB", f, "< -58"); }
        }
    }

    std::puts ("-- live use");
    {
        const auto x = vowel ([] (double t) { return 160 + 20 * std::sin (tau * 5 * t); }, 2);
        const auto a = run (x, plain, 48000, 64), b = run (x, plain, 48000, 1), c = run (x, plain, 48000, 977);
        double d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max ({ d, (double) std::abs (a[i] - b[i]), (double) std::abs (a[i] - c[i]) });
        check (d == 0, "the same whatever the host's buffer size", d, "0");
    }
    for (double rate : { 44100.0, 96000.0, 192000.0 })
    { const auto x = tone (220, 1.5, rate); auto y = run (x, plain, rate); const double l = dB (rms (y, (size_t) rate / 2, (size_t) rate) / rms (x, (size_t) rate / 2, (size_t) rate)); check (std::abs (l) < 0.7, "at " + std::to_string ((int) rate) + " Hz: level, dB", l, "+-0.7"); }
    {
        // every setting thrown about under a held note: no allocation, nothing wild
        auto x = vowel ([] (double) { return 180.0; }, 6); std::mt19937 r (5); auto u = [&r] { return (float) (r() % 1001) / 1000; };
        Engine e; e.set (plain); e.prepare (48000);
        const long before = allocations;
        for (size_t i = 0; i + 256 <= x.size(); i += 256)
        {
            Settings s; s.listen = (int) (u() * 2.99f); s.shape = (int) (u() * 4.99f); s.every = (int) (u() * 1.99f); s.stretch = 100 * u(); s.width = u() * 100; s.dynamics = u() * 100; s.consonants = -60 + 60 * u(); s.howMuch = 100 * u();
            s.shape2 = (int) (u() * 4.99f); s.every2 = (int) (u() * 1.99f); s.stretch2 = 100 * u(); s.howMuch2 = 100 * u(); s.width2 = 100 * u(); s.phase = -90 + 180 * u(); s.balance = 100 * u();
            s.cutoff = 20 * std::pow (1000.0f, u()); s.emphasis = 100 * u(); s.follow = 100 * u(); s.open = 4 * u(); s.attack = 0.5f + 100 * u(); s.decay = 5 + 500 * u(); s.sustain = 100 * std::round (u()); s.release = 5 + 500 * u(); s.touch = 100 * std::round (u()); s.mix = 100 * u();
            s.lfoShape = (int) (u() * 3.99f); s.lfoRate = 0.1f + 20 * u(); s.lfoDelay = 200 * u(); s.lfoAmount = 100 * u(); s.lfoWidth1 = (int) (u() * 1.99f); s.lfoWidth2 = (int) (u() * 1.99f); s.lfoPhase2 = (int) (u() * 1.99f);
            e.set (s); e.process (x.data() + i, 256);
        }
        const long made = allocations - before;
        check (made == 0, "settings thrown about: allocations in process()", (double) made, "0");
        double top = 0; bool sane = true; for (auto v : x) { sane &= std::isfinite (v); top = std::max (top, (double) std::abs (v)); }
        check (sane && top < 3, "   highest peak", top, "< 3");
    }
    std::puts ("-- the LFO");
    {
        auto follow = [] (Sound x, const Settings& s, Sound* one = nullptr, Sound* two = nullptr)      // where the wave is, every ms
        {
            Engine e; e.set (s); e.prepare (48000); Sound at, a (x.size()), b (x.size());
            for (size_t i = 0; i + 48 <= x.size(); i += 48) { e.showShapes (a.data() + i, b.data() + i); e.process (x.data() + i, 48); at.push_back (e.shownLfo()); }
            if (one) *one = a;
            if (two) *two = b;
            return at;
        };
        const auto held = vowel ([] (double) { return 150.0; }, 2);
        auto q = plain; q.shape = q.shape2 = pulse; q.balance = 50; q.lfoAmount = 100; q.lfoRate = 2;
        const char* waves[] { "sine", "saw", "inverted saw", "pulse" };
        for (int w = 0; w < lfoShapeCount; ++w)
            for (float delay : { 0.0f, 300.0f, 1500.0f })
            {
                // the whole course: from standstill to RATE along an S curve, within DELAY; then on at RATE
                q.lfoShape = w; q.lfoDelay = delay;
                const auto at = follow (held, q);
                auto phase = [&] (double ms) { const double T = delay, u = T > 0 ? std::clamp (ms / T, 0.0, 1.0) : 1; return q.lfoRate / 1000 * (T * (u * u * u - u * u * u * u / 2) + std::max (0.0, ms - T)); };
                auto off = [&] (int late, bool even) { int n = 0, bad = 0; for (size_t i = 30; i < at.size(); ++i, ++n) { const double ms = std::max (0.0, (double) i - late), p = even && ms < delay ? q.lfoRate / 1000 * ms * ms / 2 / delay : phase (ms); bad += std::abs (at[i] - lfoAt (w, p - std::floor (p))) > 0.06; } return 100.0 * bad / n; };
                double best = 100, straight = 100; for (int late = 0; late < 10; ++late) { best = std::min (best, off (late, false)); if (delay > 0) straight = std::min (straight, off (late, true)); }
                const std::string name = std::string (waves[w]) + ", DELAY " + std::to_string ((int) delay) + " ms";
                check (best < 5, name + ": speeds up to RATE along the S curve, % of the time off it", best, "< 5: a jump takes 3 ms, a pulse has up to 8");
                if (delay > 1000 && w == lfoSine) check (straight > 10, "   (and a straight line isn't taken for it, %)", straight, "> 10");
            }
        {
            // four notes, no silence between: each starts it again
            auto notes = held; for (size_t i = 0; i < notes.size(); ++i) notes[i] *= (float) std::exp (-(double) (i % 24000) / 5000);
            q.lfoShape = lfoSine; q.lfoRate = 0.7f; q.lfoDelay = 100;
            for (int l : { (int) low, (int) mid })
            {
                q.listen = l;
                const auto at = follow (notes, q); double worst = 0;
                for (int n = 1; n < 4; ++n) worst = std::max ({ worst, (double) std::abs (at[(size_t) (n * 500 + 60)] - std::sin (tau * 0.7 * 0.01)), std::abs (at[(size_t) (n * 500 + 300)] - std::sin (tau * 0.7 * 0.25)) });
                check (worst < 0.06, std::string (l == low ? "LOW" : "MID") + ", plucked, no silence between: each note starts it afresh, off by", worst, "< 0.06");
            }
            q.listen = mid;
        }
        {
            // what is drawn: the widest and narrowest pulse, and only the shape asked for moves
            auto widths = [] (const Sound& y) { std::pair<double, double> r { 1, 0 }; for (size_t i = 24000; i + 960 < y.size(); i += 320) { int up = 0; for (size_t k = 0; k < 960; ++k) up += y[i + k] > 0; r.first = std::min (r.first, up / 960.0); r.second = std::max (r.second, up / 960.0); } return r; };
            q.lfoDelay = 0; q.lfoRate = 1; q.width = q.width2 = 50; Sound a, b;
            for (float amount : { 100.0f, 40.0f })
                for (int which : { 0, 1 })
                {
                    q.lfoAmount = amount; q.lfoWidth1 = which == 0; q.lfoWidth2 = which == 1; q.lfoPhase2 = 0;
                    follow (held, q, &a, &b);
                    const auto [lo, hi] = widths (which ? b : a); const auto [lo0, hi0] = widths (which ? a : b);
                    const double want = 0.45 * amount / 100, off = std::max ({ std::abs (lo - 0.5 + want), std::abs (hi - 0.5 - want), std::abs (lo0 - 0.5), std::abs (hi0 - 0.5) });
                    check (off < 0.03, "WIDTH " + std::to_string (which + 1) + ", AMOUNT " + std::to_string ((int) amount) + ": moves as far as it should, the other stays, off by", off, "< 0.03");
                }
            // PHASE: shape 2's lowest note against shape 1's, at the wave's top and bottom
            q.shape = q.shape2 = sine; q.lfoWidth1 = q.lfoWidth2 = 0; q.lfoPhase2 = 1; q.lfoAmount = 50; q.lfoRate = 0.5f; follow (held, q, &a, &b);
            auto later = [&] (size_t from) { std::complex<double> pa = 0, pb = 0; for (size_t i = from; i < from + 1920; ++i) { const auto w = std::polar (1.0, -tau * 150 * (double) i / 48000); pa += (double) a[i] * w; pb += (double) b[i] * w; } return -std::arg (pb / pa) * 360 / tau; };
            const double top = later (23040), bottom = later (71040);
            check (std::abs (top - 45) < 4 && std::abs (bottom + 45) < 4, "PHASE 2, AMOUNT 50: its latest, degrees", top, "45, and -45 half a wave on");
        }
        {
            q = plain; auto x = held; q.lfoShape = lfoPulse; q.lfoRate = 7; q.lfoAmount = 0; q.lfoWidth1 = q.lfoWidth2 = q.lfoPhase2 = 1; q.balance = 50;
            auto none = plain; none.balance = 50; const auto y = run (x, q), z = run (x, none);
            q.lfoAmount = 80; const auto one = run (x, q, 48000, 1), many = run (x, q, 48000, 977);
            double d = 0, e = 0; for (size_t i = 0; i < x.size(); ++i) { d = std::max (d, (double) std::abs (y[i] - z[i])); e = std::max (e, (double) std::abs (one[i] - many[i])); }
            check (d == 0, "AMOUNT 0: as without it", d, "0");
            check (e == 0, "the same whatever the host's buffer size", e, "0");
        }
        auto highs = [] (Sound y) { const double all = rms (y, 0, y.size()); for (int n = 0; n < 4; ++n) { float l = 0; const float g = 1 - (float) std::exp (-tau * 1300 / 48000); for (auto& v : y) { l += g * (v - l); v -= l; } }
                                    double top = 0; for (size_t i = 4800; i + 192 < y.size(); i += 192) top = std::max (top, rms (y, i, i + 192)); return dB (top / all); };
        for (int w = 0; w < lfoShapeCount; ++w)      // no clicks of its own under a sine: against the same sound with WIDTH held at its farthest
        {
            q = plain; q.shape = q.shape2 = sine; q.balance = 50; q.width = q.width2 = 50; q.lfoShape = w; q.lfoRate = 6; q.lfoAmount = 40; q.lfoWidth1 = q.lfoWidth2 = q.lfoPhase2 = 1;
            auto still = q; still.lfoAmount = 0; still.width = still.width2 = 32;
            const double h = highs (run (held, q)), far = highs (run (held, still));
            check (h < std::max (far + 6, -45.0), std::string (waves[w]) + " at 6 Hz under a sine: highs, dB (held at its end: " + std::to_string ((int) std::lround (far)) + ")", h, "+6 at most, or < -45");
        }
    }
    {
        // turning CUTOFF, MIX and OUTPUT under a held sine: what appears over 8 kHz
        auto x = tone (200, 2); auto s = plain; s.shape = sine; Engine e; e.set (s); e.prepare (48000);
        for (size_t i = 0; i < x.size(); i += 64) { if (i > 40000) { s.cutoff = (i / 9600) % 2 ? 6000 : 1500; s.mix = (i / 14400) % 2 ? 40 : 100; s.output = (i / 6400) % 2 ? -12 : 0; } e.set (s); e.process (x.data() + i, 64); }
        double h = 0, a1 = 0, a2 = 0, a3 = 0; for (size_t i = 41000; i < 95000; ++i) { h = std::max (h, std::abs (x[i] - 3 * a1 + 3 * a2 - a3)); a3 = a2; a2 = a1; a1 = x[i]; if (i < 41010) h = 0; }
        check (dB (h) < -50, "knobs turned under a sine: sharpest corner, dB", dB (h), "< -50");
    }
    {
        auto x = vowel ([] (double) { return 180.0; }, 20); auto s = plain; s.cutoff = 3000; s.every = octaveDown; s.stretch = 60; s.howMuch = 50; s.every2 = octaveDown; s.stretch2 = 40; s.balance = 50; Engine e; e.set (s); e.prepare (48000);
        const auto t = std::chrono::steady_clock::now(); for (size_t i = 0; i + 128 <= x.size(); i += 128) e.process (x.data() + i, 128);
        const double pc = 100 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count() / 20;
        check (pc < 2, "processor, % of one core", pc, "< 2");
    }
    std::printf ("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
