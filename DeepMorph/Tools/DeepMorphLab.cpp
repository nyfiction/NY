// DeepMorphLab loudness <in.wav> ...: how much louder each factory preset makes them (LU; to set their Output by)
// DeepMorphLab render <in.wav> <out.wav> [setting=value ...] [cycles=<file>]: the engine on a file (its channels averaged), offline
#include "EffectsCore/CycleShaper.h"
#include "Settings.h"
#include "Presets.h"
#include <EffectsCore/Analysis.h>
#include <algorithm>
#include <cmath>
#include "Wav.h"
#include <cstdio>
// the mean of the momentary loudness (as power), where the input sounds; both measured at the same moments
static double louderBy (const std::vector<float>& in, double rate, const fx::cycleshaper::Settings& s)
{
    auto y = in; auto x = in;
    fx::cycleshaper::Engine e; e.set (s); e.prepare (rate);
    fx::LoudnessMeter a, b; a.prepare (rate, 1); b.prepare (rate, 1);
    double pa = 0, pb = 0;
    const int step = (int) (rate / 10);
    for (int i = 0; i + step <= (int) y.size(); i += step)
    {
        float* px = x.data() + i; float* py = y.data() + i;
        for (int k = 0; k < step; k += 256) e.process (py + k, std::min (256, step - k));
        a.process (fx::Buffer (&px, 1, 0, step)); b.process (fx::Buffer (&py, 1, 0, step));
        if (i > 4 * step && a.momentaryLufs() > -50) { pa += std::pow (10, a.momentaryLufs() / 10); pb += std::pow (10, b.momentaryLufs() / 10); }
    }
    return 10 * std::log10 (pb / pa);
}
static int loudness (int n, char** v)
{
    std::vector<wav::Audio> all;
    for (int i = 2; i < n; ++i)
    {
        wav::Audio a;
        if (! wav::readWav (v[i], a)) { std::printf ("cannot read %s\n", v[i]); return 1; }
        if (a.ch.size() > 1) for (size_t k = 0; k < a.ch[0].size(); ++k) a.ch[0][k] = 0.5f * (a.ch[0][k] + a.ch[1][k]);
        a.ch[0].resize (std::min (a.ch[0].size(), (size_t) (20 * a.rate)));
        all.push_back (a);
    }
    for (const auto& p : deepmorph::factoryPresets())
    {
        std::printf ("%-32s", p.name.c_str());
        for (const auto& a : all) std::printf (" %6.1f", louderBy (a.ch[0], a.rate, p.settings));
        std::puts ("");
    }
    return 0;
}
int main (int n, char** v)
{
    if (n > 2 && std::string (v[1]) == "loudness") return loudness (n, v);
    if (n < 4 || std::string (v[1]) != "render") { std::puts ("DeepMorphLab render in.wav out.wav [setting=value ...] [cycles=file]"); return 1; }
    wav::Audio a;
    if (! wav::readWav (v[2], a)) { std::puts ("cannot read"); return 1; }
    fx::cycleshaper::Settings s;
    FILE* f = nullptr;
    for (int i = 4; i < n; ++i)
    {
        const std::string t = v[i];
        if (t.rfind ("cycles=", 0) == 0) f = std::fopen (t.substr (7).c_str(), "w");
        else if (! setByName (s, t)) { std::printf ("unknown: %s\n", v[i]); return 1; }
    }
    auto& x = a.ch[0];
    if (a.ch.size() > 1) for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (x[i] + a.ch[1][i]);
    a.ch.resize (1);
    fx::cycleshaper::Engine e;
    e.set (s);
    e.prepare (a.rate);
    if (f) { e.onCycleData = f; e.onCycle = [] (void* p, double t, bool ok, bool) { std::fprintf ((FILE*) p, "%.3f %d\n", t, ok ? 1 : 0); }; }
    for (int i = 0; i < a.frames(); i += 64) e.process (x.data() + i, std::min (64, a.frames() - i));
    if (f) std::fclose (f);
    return wav::writeWav (v[3], a) ? 0 : 1;
}
