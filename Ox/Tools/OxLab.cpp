// OxLab: a workbench for tuning Ox (Quick's modes, the factory presets) on real recordings, no host needed.
//
//   OxLab render  <in.wav> <out.wav> [Path=value ...]   the file through Ox, settings as plain values
//                                                       ("Compressor/Threshold=-20", "Quick/Mode=1", "EQ/On=0",
//                                                       "Preset=Kick - Thump"; "Key=kick.wav": that file on
//                                                       the sidechain, from the same start, for Duck and the
//                                                       External keys (0.14.0))
//   OxLab metrics <in.wav> <out.wav>                     what a processor did to a file (any processor's output,
//                                                       aligned with its input): a line of key=value
//
// Metrics (all from the two files, both stereo or mono):
//   lufs / lufsIn     integrated loudness (BS.1770: K-weighted, gated), out / in
//   tp                true peak of the output (dBTP, 4x); plr = tp - lufs (peak to loudness: how dense)
//   lra               loudness range-like spread of the output's 3 s loudness (p95 - p10, LU)
//   lraIn             the same for the input
//   grMed, grP90      how much the level was turned down in loud moments, in dB (positive: down): per 30 ms window,
//                     input minus output level, over windows within 30 dB of the loudest; median, 90th percentile;
//                     grSpread = p90 - p10 of the same (how much the gain moves: compression activity)
//   gateDrop          how much more quiet passages (over 30 dB below the loudest) were turned down than the whole,
//                     median dB (the gate / expander at work)
//   bands             output minus input level per octave band (63 .. 16k Hz), dB: what the EQ (and the dynamics'
//                     tone) did
//   inMono, outMono   1 when that file is mono (2026-12-23)
//   sideL, sideR      output minus input level of each side alone, dB (whole file): a change on one side shows here,
//                     where the numbers above add both sides' power together (a 6 dB cut on the left alone reads ~2 dB)
//   smIn, smOut       side over middle, dB: S = (L-R)/2 against M = (L+R)/2 (-99: no side at all, i.e. mono; 99: only side)
//   corrIn, corrOut   correlation of the two sides: +1 the same, 0 unrelated, -1 opposite (cancels when folded to mono)
// Mono input is played on both channels, as Ox plays it in a stereo track: so its lufsIn reads 3 dB above BS.1770's
// figure for the mono file on its own (one channel), on purpose: in and out are then measured alike. A WAV reader for float32 / PCM16 / PCM24 is enough for afconvert's and
// AVAudioFile's files.
#include "OxPlugin.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace ox;
using namespace ox::plugin;

namespace
{
struct Audio
{
    double rate = 48000;
    std::vector<std::vector<float>> ch;   // 1 or 2
    int frames() const { return ch.empty() ? 0 : (int) ch[0].size(); }
};

bool readWav (const std::string& path, Audio& a)
{
    std::ifstream f (path, std::ios::binary);
    if (! f) return false;
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    if (d.size() < 12 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0) return false;
    int fmtTag = 0, channels = 0, bits = 0;
    size_t pos = 12;
    auto u16 = [&] (size_t p) { return (int) (uint8_t) d[p] | ((int) (uint8_t) d[p + 1] << 8); };
    auto u32 = [&] (size_t p) { return (uint32_t) u16 (p) | ((uint32_t) u16 (p + 2) << 16); };
    while (pos + 8 <= d.size())
    {
        const std::string id (d.data() + pos, 4);
        const uint32_t size = u32 (pos + 4);
        const size_t body = pos + 8;
        if (id == "fmt ")
        {
            fmtTag = u16 (body);
            channels = u16 (body + 2);
            a.rate = u32 (body + 4);
            bits = u16 (body + 14);
            if (fmtTag == 0xFFFE && size >= 26) fmtTag = u16 (body + 24);   // extensible: its sub-format
        }
        else if (id == "data" && channels > 0)
        {
            const int bytes = bits / 8;
            const size_t n = std::min<size_t> (size, d.size() - body) / (size_t) (bytes * channels);
            a.ch.assign ((size_t) channels, std::vector<float> (n));
            for (size_t i = 0; i < n; ++i)
                for (int c = 0; c < channels; ++c)
                {
                    const char* s = d.data() + body + (i * (size_t) channels + (size_t) c) * (size_t) bytes;
                    float v = 0;
                    if (fmtTag == 3 && bits == 32) std::memcpy (&v, s, 4);
                    else if (bits == 16) v = (float) (int16_t) ((uint8_t) s[0] | ((uint8_t) s[1] << 8)) / 32768.0f;
                    else if (bits == 24)
                    {
                        int32_t x = (int32_t) ((uint32_t) (uint8_t) s[0] << 8 | (uint32_t) (uint8_t) s[1] << 16 | (uint32_t) (uint8_t) s[2] << 24);
                        v = (float) (x >> 8) / 8388608.0f;
                    }
                    a.ch[(size_t) c][i] = v;
                }
            return true;
        }
        pos = body + size + (size & 1);
    }
    return false;
}

bool writeWav (const std::string& path, const Audio& a)
{
    std::ofstream f (path, std::ios::binary);
    if (! f) return false;
    const uint32_t ch = (uint32_t) a.ch.size(), n = (uint32_t) a.frames(), bytes = n * ch * 4;
    auto put32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto put16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); put32 (36 + bytes); f.write ("WAVE", 4);
    f.write ("fmt ", 4); put32 (16); put16 (3); put16 ((uint16_t) ch); put32 ((uint32_t) a.rate);
    put32 ((uint32_t) a.rate * ch * 4); put16 ((uint16_t) (ch * 4)); put16 (32);
    f.write ("data", 4); put32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t c = 0; c < ch; ++c) f.write ((const char*) &a.ch[c][i], 4);
    return true;
}

double percentile (std::vector<double> v, double p);

// ---------------------------------------------------------------------------------------------------- render
int render (const std::string& in, const std::string& out, const std::vector<std::string>& sets)
{
    Audio a;
    if (! readWav (in, a)) { std::fprintf (stderr, "can't read %s\n", in.c_str()); return 1; }
    if (a.ch.size() == 1) a.ch.push_back (a.ch[0]);
    a.ch.resize (2);
    const int frames = a.frames(), tail = (int) a.rate;   // a second after it (tails)
    for (auto& c : a.ch) c.resize ((size_t) (frames + tail), 0.0f);

    OxPlugin plugin (std::getenv ("OXLAB_LITE") != nullptr);   // OXLAB_LITE=1: OxLite (its presets, Quick always on)
    auto layout = plugin.getBusLayout();
    layout.inputs[0].numChannels = layout.outputs[0].numChannels = 2;
    MakeASound::ProcessSpec spec;
    spec.sampleRate = a.rate;
    spec.maxBlockSize = 512;
    spec.layout = layout;
    Audio keyFile;   // Key=<file>: the sidechain (silence after its end)
    std::map<std::string, MakeASound::Parameter*> byPath;
    plugin.params.forEach ([&] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                           { byPath[std::string (id)] = &p; });
    for (const auto& s : sets)
    {
        if (s.starts_with ("Key="))
        {
            if (! readWav (s.substr (4), keyFile)) { std::fprintf (stderr, "can't read %s\n", s.substr (4).c_str()); return 1; }
            if (keyFile.ch.size() == 1) keyFile.ch.push_back (keyFile.ch[0]);
            keyFile.ch.resize (2);
            for (auto& c : keyFile.ch) c.resize ((size_t) (frames + tail + 512), 0.0f);
            continue;
        }
        if (s.starts_with ("Preset="))   // a factory preset by name (first, then settings after it)
        {
            const auto name = s.substr (7);
            int found = -1;
            for (int i = 0; i < plugin.numPrograms(); ++i) if (plugin.programName (i) == name) found = i;
            if (found < 0) { std::fprintf (stderr, "no preset '%s'\n", name.c_str()); return 1; }
            plugin.setCurrentProgram (found);
            continue;
        }
        const auto eq = s.find ('=');
        auto it = eq == std::string::npos ? byPath.end() : byPath.find (s.substr (0, eq));
        if (it == byPath.end()) { std::fprintf (stderr, "no parameter in '%s'\n", s.c_str()); return 1; }
        const std::string v = s.substr (eq + 1);
        // a choice by its name ("Gate/Mode=Expander") or a number
        float value = 0;
        char* end = nullptr;
        value = std::strtof (v.c_str(), &end);
        if (end == v.c_str() || *end != 0)
        {
            bool found = false;
            for (int i = 0; i <= it->second->numSteps() && ! found; ++i)
                if (it->second->valueToText ((float) i) == v) { value = (float) i; found = true; }
            if (! found) { std::fprintf (stderr, "no value '%s' for %s\n", v.c_str(), it->first.c_str()); return 1; }
        }
        it->second->setValue (value);
    }
    plugin.prepare (spec);
    MakeASound::ProcessContext context;
    context.prepare (layout);
    static float silence[2][512] {};
    const int latency = plugin.latencySamples();
    // each block's input level and what the gate, the compressor and the limiter did (their deepest gain, dB)
    struct Block { double inDb, gate, comp, limit; };
    std::vector<Block> blocks;
    for (int pos = 0; pos < frames + tail; pos += 512)
    {
        const int n = std::min (512, frames + tail - pos);
        double e = 0;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) e += (double) a.ch[(size_t) c][(size_t) (pos + i)] * a.ch[(size_t) c][(size_t) (pos + i)];
        const double inDb = 10 * std::log10 (e / (2 * n) + 1e-20);
        float* io[2] { a.ch[0].data() + pos, a.ch[1].data() + pos };
        float* side[2] { silence[0], silence[1] };
        if (! keyFile.ch.empty()) { side[0] = keyFile.ch[0].data() + pos; side[1] = keyFile.ch[1].data() + pos; }
        context.inputs[0] = MakeASound::Buffer (io, 2, n);
        context.inputs[1] = MakeASound::Buffer (side, 2, n);
        context.outputs[0] = MakeASound::Buffer (io, 2, n);
        plugin.process (context);
        auto gr = [&] (Section s) { return -20 * std::log10 (std::max (1e-6f, plugin.strip().effect (s).takeLowestGain())); };
        if (pos < frames) blocks.push_back ({ inDb, gr (gate), gr (compressor), gr (limiter) });
    }
    for (auto& c : a.ch) c.erase (c.begin(), c.begin() + latency);   // aligned with the input
    // the reductions: the compressor and the limiter on the loud blocks (within 30 dB of the loudest), the gate on
    // the quiet ones
    double loudest = -200;
    for (const auto& b : blocks) loudest = std::max (loudest, b.inDb);
    std::vector<double> comp, limit, gateQuiet, gateLoud;
    for (const auto& b : blocks)
    {
        if (b.inDb > loudest - 30) { comp.push_back (b.comp); limit.push_back (b.limit); gateLoud.push_back (b.gate); }
        else if (b.inDb > -100) gateQuiet.push_back (b.gate);
    }
    std::printf ("compGR=%.1f compGRp90=%.1f limGRp90=%.1f gateLoud=%.1f gateQuiet=%.1f\n", percentile (comp, 0.5),
                 percentile (comp, 0.9), percentile (limit, 0.9), percentile (gateLoud, 0.5), percentile (gateQuiet, 0.5));
    return writeWav (out, a) ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------- metrics
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad bandpass (double hz, double q, double rate)
    {
        const double w = 2 * M_PI * hz / rate, al = std::sin (w) / (2 * q), a0 = 1 + al;
        Biquad f;
        f.b0 = al / a0; f.b1 = 0; f.b2 = -al / a0; f.a1 = -2 * std::cos (w) / a0; f.a2 = (1 - al) / a0;
        return f;
    }
    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};


double percentile (std::vector<double> v, double p)
{
    if (v.empty()) return 0;
    std::sort (v.begin(), v.end());
    return v[(size_t) std::clamp ((int) std::lround (p * (double) (v.size() - 1)), 0, (int) v.size() - 1)];
}

// BS.1770 integrated loudness and the 3 s loudness series, from EffectsCore's meter (100 ms hops)
void loudnessOf (const Audio& a, double& integrated, std::vector<double>& shortTerm, double& truePeakDb)
{
    fx::LoudnessMeter m;
    const int ch = (int) a.ch.size(), hop = (int) (a.rate / 10);
    m.prepare (a.rate, ch);
    std::vector<double> momentary;
    shortTerm.clear();
    float peak = 0;
    std::vector<float> l (hop), r (hop);
    for (int pos = 0; pos + hop <= a.frames(); pos += hop)
    {
        std::vector<float*> p;
        for (int c = 0; c < ch; ++c) p.push_back (const_cast<float*> (a.ch[(size_t) c].data()) + pos);
        fx::Buffer b (p.data(), ch, 0, hop);
        m.process (b);
        peak = std::max (peak, m.takeTruePeak());
        if (pos >= (int) (0.4 * a.rate)) momentary.push_back (m.momentaryLufs());
        if (pos >= (int) (3.0 * a.rate)) shortTerm.push_back (m.shortTermLufs());
    }
    truePeakDb = 20 * std::log10 (std::max (1e-9f, peak));
    // gating: absolute -70, then relative -10 from the mean of what passed (energy mean)
    auto meanOf = [] (const std::vector<double>& v, double gate)
    {
        double e = 0; int n = 0;
        for (double x : v) if (x > gate) { e += std::pow (10.0, x / 10); ++n; }
        return n > 0 ? 10 * std::log10 (e / n) : -120.0;
    };
    const double first = meanOf (momentary, -70);
    integrated = meanOf (momentary, std::max (-70.0, first - 10));
    std::vector<double> gated;
    for (double x : shortTerm) if (x > std::max (-70.0, integrated - 20)) gated.push_back (x);
    shortTerm = gated;
}

int metrics (const std::string& inPath, const std::string& outPath)
{
    Audio in, out;
    if (! readWav (inPath, in) || ! readWav (outPath, out)) { std::fprintf (stderr, "can't read the files\n"); return 1; }
    const bool inMono = in.ch.size() == 1, outMono = out.ch.size() == 1;
    if (inMono) in.ch.push_back (in.ch[0]);
    if (outMono) out.ch.push_back (out.ch[0]);
    const int n = std::min (in.frames(), out.frames());
    for (auto* a : { &in, &out }) for (auto& c : a->ch) c.resize ((size_t) n);

    double lIn, lOut, tpIn, tpOut;
    std::vector<double> stIn, stOut;
    loudnessOf (in, lIn, stIn, tpIn);
    loudnessOf (out, lOut, stOut, tpOut);

    // level per 30 ms window, in and out (both channels' power)
    const int w = (int) (0.03 * in.rate);
    std::vector<double> pin, pout;
    for (int pos = 0; pos + w <= n; pos += w)
    {
        double ei = 0, eo = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = pos; i < pos + w; ++i)
            {
                ei += (double) in.ch[(size_t) c][(size_t) i] * in.ch[(size_t) c][(size_t) i];
                eo += (double) out.ch[(size_t) c][(size_t) i] * out.ch[(size_t) c][(size_t) i];
            }
        pin.push_back (10 * std::log10 (ei / (2 * w) + 1e-20));
        pout.push_back (10 * std::log10 (eo / (2 * w) + 1e-20));
    }
    const double loudest = pin.empty() ? -120 : *std::max_element (pin.begin(), pin.end());
    std::vector<double> loudGain, quietGain;
    for (size_t i = 0; i < pin.size(); ++i)
    {
        if (pin[i] < -90) continue;
        const double down = pin[i] - pout[i];
        (pin[i] > loudest - 30 ? loudGain : quietGain).push_back (down);
    }
    // octave bands: output minus input
    const double centres[] = { 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    std::string bands;
    for (double hz : centres)
    {
        if (hz > in.rate * 0.45) break;
        double ei = 0, eo = 0;
        for (int c = 0; c < 2; ++c)
        {
            auto fi = Biquad::bandpass (hz, 1.41, in.rate), fo = Biquad::bandpass (hz, 1.41, in.rate);
            for (int i = 0; i < n; ++i)
            {
                const double a = fi.run (in.ch[(size_t) c][(size_t) i]), b = fo.run (out.ch[(size_t) c][(size_t) i]);
                ei += a * a; eo += b * b;
            }
        }
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%s%+.1f", bands.empty() ? "" : ",", 10 * std::log10 ((eo + 1e-20) / (ei + 1e-20)));
        bands += buf;
    }
    const double gainAll = lIn - lOut;   // the overall level change (loudness)
    // each side, and how the two sides relate (2026-12-23)
    struct Sides { double l = 0, r = 0, lr = 0, mid = 0, side = 0; };
    auto sidesOf = [n] (const Audio& a)
    {
        Sides s;
        for (int i = 0; i < n; ++i)
        {
            const double l = a.ch[0][(size_t) i], r = a.ch[1][(size_t) i];
            s.l += l * l; s.r += r * r; s.lr += l * r; s.mid += 0.25 * (l + r) * (l + r); s.side += 0.25 * (l - r) * (l - r);
        }
        return s;
    };
    const Sides si = sidesOf (in), so = sidesOf (out);
    auto ratioDb = [] (double a, double b) { return a <= 1e-20 ? -99.0 : std::clamp (10 * std::log10 (a / std::max (b, 1e-20)), -99.0, 99.0); };
    auto corrOf = [] (const Sides& s) { return s.lr / std::max (std::sqrt (s.l * s.r), 1e-20); };
    std::printf ("lufs=%.1f lufsIn=%.1f tp=%.1f tpIn=%.1f plr=%.1f plrIn=%.1f lra=%.1f lraIn=%.1f grMed=%.1f grP90=%.1f "
                 "grSpread=%.1f gateDrop=%.1f bands=%s inMono=%d outMono=%d sideL=%.1f sideR=%.1f smIn=%.1f smOut=%.1f "
                 "corrIn=%.2f corrOut=%.2f\n",
                 lOut, lIn, tpOut, tpIn, tpOut - lOut, tpIn - lIn, percentile (stOut, 0.95) - percentile (stOut, 0.10),
                 percentile (stIn, 0.95) - percentile (stIn, 0.10), percentile (loudGain, 0.5), percentile (loudGain, 0.9),
                 percentile (loudGain, 0.9) - percentile (loudGain, 0.1),
                 quietGain.empty() ? 0.0 : percentile (quietGain, 0.5) - gainAll, bands.c_str(), inMono ? 1 : 0, outMono ? 1 : 0,
                 ratioDb (so.l, si.l), ratioDb (so.r, si.r), ratioDb (si.side, si.mid), ratioDb (so.side, so.mid), corrOf (si), corrOf (so));
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc >= 4 && std::string (argv[1]) == "render")
        return render (argv[2], argv[3], std::vector<std::string> (argv + 4, argv + argc));
    if (argc == 4 && std::string (argv[1]) == "metrics") return metrics (argv[2], argv[3]);
    if (argc == 2 && std::string (argv[1]) == "presets")   // the factory presets' names, one a line
    {
        for (const auto& p : factoryPresets()) std::printf ("%s\n", std::string (p.name).c_str());
        return 0;
    }
    if (argc == 3 && std::string (argv[1]) == "preset")   // one factory preset's settings, path=value a line (OXLAB_LITE: OxLite's)
    {
        const auto& list = std::getenv ("OXLAB_LITE") != nullptr ? litePresets() : factoryPresets();
        for (const auto& p : list)
            if (p.name == std::string_view (argv[2]))
            {
                for (const auto& v : p.values) std::printf ("%s=%g\n", std::string (v.path).c_str(), v.value);
                return 0;
            }
        std::fprintf (stderr, "no preset '%s'\n", argv[2]);
        return 1;
    }
    if (argc == 2 && std::string (argv[1]) == "params")   // every parameter: id, range, default, choices
    {
        OxPlugin plugin (std::getenv ("OXLAB_LITE") != nullptr);   // OXLAB_LITE=1: OxLite (its presets, Quick always on)
        plugin.params.forEach ([] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
        {
            std::printf ("%-34s %g .. %g  default %s", std::string (id).c_str(), p.minValue(), p.maxValue(),
                         p.valueToText (p.defaultValue()).c_str());
            if (p.numSteps() > 0 && p.numSteps() < 12)
                for (int i = 0; i <= p.numSteps(); ++i) std::printf (" [%s]", p.valueToText ((float) i).c_str());
            std::printf ("\n");
        });
        return 0;
    }
    std::fprintf (stderr, "usage: OxLab render <in.wav> <out.wav> [Path=value ...] | OxLab metrics <in.wav> <out.wav>\n");
    return 2;
}
