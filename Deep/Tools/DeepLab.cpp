// DeepLab: a file through Deep's sound, offline (not shipped).
//   DeepLab render <in.wav> <out.wav> [Stage/Setting=value ...]   e.g. Bass/Sub=80 Level/On=0
//   DeepLab track  <in.wav>                                       the notes it hears (CSV: seconds, Hz, lifts 1-4)
//   options: --from s --seconds s (an excerpt), --match (the result at the input's BS.1770 loudness),
//   --preset "Deep - Round" (a factory preset's settings), --deep sub=60,even=40 (the panel's settings; the rest as Init)
#include "Chain.h"
#include "Presets.h"
#include "Wav.h"
#include <cmath>
#include <cstdio>

static double loudness (const wav::Audio& a)   // BS.1770 integrated, gated (EffectsCore's meter, read every 100 ms)
{
    fx::LoudnessMeter m;
    m.prepare (a.rate, (int) a.ch.size());
    std::vector<double> blocks;
    const int hop = (int) (a.rate * 0.1);
    std::vector<float*> p;
    for (auto& c : a.ch) p.push_back (const_cast<float*> (c.data()));
    for (int i = 0; i + hop <= a.frames(); i += hop)
    {
        fx::Buffer b (p.data(), (int) p.size(), i, hop);
        m.process (b);
        if (i >= 3 * hop) blocks.push_back (m.momentaryLufs());
    }
    double gate = -70, mean = -100;
    for (int round = 0; round < 2; ++round)
    {
        double sum = 0; int n = 0;
        for (double l : blocks) if (l > gate) { sum += std::pow (10, l / 10); ++n; }
        if (n == 0) return -100;
        mean = 10 * std::log10 (sum / n);
        gate = mean - 10;
    }
    return mean;
}

int main (int argc, char** argv)
{
    const std::string what = argc > 1 ? argv[1] : "";
    const bool render = what == "render";
    const int first = render ? 4 : 3;
    if ((! render && what != "track") || argc < first) { std::fprintf (stderr, "usage: DeepLab render <in> <out> [Stage/Setting=value ...] [--from s] [--seconds s] [--match] | DeepLab track <in>\n"); return 2; }
    wav::Audio a;
    if (! wav::readWav (argv[2], a)) { std::fprintf (stderr, "can't read %s\n", argv[2]); return 1; }
    deep::Chain chain;
    double from = 0, seconds = 1e9;
    bool match = false;
    for (int i = first; i < argc; ++i)
    {
        const std::string s = argv[i];
        const auto eq = s.find ('=');
        if (s == "--match") match = true;
        else if (s == "--preset" && i + 1 < argc)
        {
            const std::string name = argv[++i];
            bool found = false;
            for (const auto& p : deep::factoryPresets()) if (p.name == name) { chain.apply (p.settings); found = true; }
            if (! found) { std::fprintf (stderr, "no such preset: %s\n", name.c_str()); return 2; }
        }
        else if (s == "--deep" && i + 1 < argc)   // Deep's own settings, as the panel's: --deep sub=60,boom=70,even=40 (the rest as Init)
        {
            deep::Settings d;
            std::string list = argv[++i];
            for (size_t at = 0; at < list.size();)
            {
                const size_t end = std::min (list.find (',', at), list.size()), e = list.find ('=', at);
                const std::string k = list.substr (at, e - at);
                const float v = (float) std::atof (list.c_str() + e + 1);
                float deep::Settings::* f = k == "sub" ? &deep::Settings::sub : k == "boom" ? &deep::Settings::boom : k == "harmonics" ? &deep::Settings::harmonics
                    : k == "smooth" ? &deep::Settings::smooth : k == "octave" ? &deep::Settings::octave : k == "tone" ? &deep::Settings::tone
                    : k == "lowcut" ? &deep::Settings::lowCut : k == "mud" ? &deep::Settings::mud : k == "highs" ? &deep::Settings::highs
                    : k == "even" ? &deep::Settings::even : k == "output" ? &deep::Settings::output : nullptr;
                if (f == nullptr) { std::fprintf (stderr, "no such Deep setting: %s\n", k.c_str()); return 2; }
                d.*f = v;
                at = end + 1;
            }
            chain.apply (d);
        }
        else if (s == "--from" && i + 1 < argc) from = std::atof (argv[++i]);
        else if (s == "--seconds" && i + 1 < argc) seconds = std::atof (argv[++i]);
        else if (eq == std::string::npos || ! chain.set (s.substr (0, eq), (float) std::atof (s.c_str() + eq + 1))) { std::fprintf (stderr, "no such setting: %s\n", s.c_str()); return 2; }
    }
    for (auto& c : a.ch)
    {
        const size_t b = std::min (c.size(), (size_t) (from * a.rate)), n = (size_t) std::min ((double) (c.size() - b), seconds * a.rate);
        c = std::vector<float> (c.begin() + (long) b, c.begin() + (long) (b + n));
    }
    const double before = loudness (a);
    constexpr int size = 256;
    chain.prepare (a.rate, (int) a.ch.size(), size);
    std::vector<float*> p;
    for (auto& c : a.ch) p.push_back (c.data());
    double lowest = 1;
    for (int i = 0; i < a.frames(); i += size)
    {
        fx::Buffer b (p.data(), (int) p.size(), i, std::min (size, a.frames() - i));
        chain.process (b);
        lowest = std::min (lowest, (double) chain.takeLowestLevelGain());
        if (! render)
        {
            auto& v = chain.view();
            std::printf ("%.3f,%.2f,%.1f,%.1f,%.1f,%.1f\n", (i + size) / a.rate, v.noteHz(), v.liftDb (1), v.liftDb (2), v.liftDb (3), v.liftDb (4));
        }
    }
    if (! render) return 0;
    const double after = loudness (a);
    if (match) for (auto& c : a.ch) for (auto& x : c) x *= (float) std::pow (10, (before - after) / 20);
    float peak = 0;
    for (auto& c : a.ch) for (float x : c) peak = std::max (peak, std::abs (x));
    if (! wav::writeWav (argv[3], a)) { std::fprintf (stderr, "can't write %s\n", argv[3]); return 1; }
    std::printf ("%s: %.1f -> %.1f LUFS%s, peak %.1f dBFS, Level at most %.1f dB\n", argv[3], before, after, match ? " (matched)" : "", 20 * std::log10 (peak + 1e-9), 20 * std::log10 (lowest));
    return 0;
}
