#include <algorithm>
// EeqLab: Eeq on files, for AudioCompare (not shipped).
//   EeqLab learn  <in.wav> [source]                       what LEARN finds in a file (source: 0 General, 1 Voice,
//                                                         2 Acoustic guitar, 3 Snare / Tom, 4 Kick, 5 Bass, 6 Mix / Room)
//   EeqLab render <in.wav> <out.wav> [source] [Path=value ...]   LEARN on the whole file, then the file through Eeq
//                 (+Path=value: set after LEARN; --trace=<band>: that band's detector every block)
//                                                         with what it found (and any settings given, as plain values)
// Then: audiocompare resonances <in.wav> <out.wav>
#include "EeqPlugin.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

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

// The plug-in in a pretend host: blocks of `block` frames of the host's audio, in place
struct Host
{
    eeq::EeqPlugin plugin;
    MakeASound::ProcessContext context;
    MakeASound::BusLayout layout;
    double rate;
    std::map<std::string, MakeASound::Parameter*> byPath;
    explicit Host (int channels = 2, double r = 48000.0) : rate (r)
    {
        layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = layout.outputs[0].numChannels = channels;
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = 512;
        spec.layout = layout;
        plugin.prepare (spec);
        context.prepare (layout);
        plugin.parameters().forEach ([this] (MakeASound::Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                                     { byPath[std::string (id)] = &p; });
    }
    bool set (const std::string& path, float plain)
    {
        auto it = byPath.find (path);
        if (it == byPath.end()) return false;
        it->second->setValue (plain);
        return true;
    }
    float get (const std::string& path) { auto it = byPath.find (path); return it == byPath.end() ? -999.0f : it->second->getValue(); }
    // (between blocks: `between (pos)`, e.g. Learn's worker step or a panel tick)
    void run (std::vector<std::vector<float>>& ch, int block = 300, const std::function<void (int)>& between = {})
    {
        const int n = (int) ch[0].size(), c = (int) ch.size();
        for (int pos = 0; pos < n; pos += block)
        {
            const int len = std::min (block, n - pos);
            float* io[2] { ch[0].data() + pos, ch[(size_t) c - 1].data() + pos };
            context.inputs[0] = MakeASound::Buffer (io, c, len);
            context.outputs[0] = MakeASound::Buffer (io, c, len);
            plugin.process (context);
            if (between) between (pos);
        }
    }
    // Learn on these samples (threadless: the worker's steps between blocks), then apply; returns the bands set
    int learn (std::vector<std::vector<float>> audio, int source = 0)
    {
        set ("Learn/Source", (float) source);
        plugin.learner().threadless = true;
        plugin.startLearning();
        run (audio, 512, [this] (int pos) { if (pos % 2048 == 0) plugin.learner().workForTests(); });
        plugin.learner().stop();
        return plugin.applyIfReady();
    }
};
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: EeqLab learn <in.wav> [source] | EeqLab render <in.wav> <out.wav> [source] [Path=value ...]\n"); return 2; }
    const std::string cmd = argv[1];
    Audio a;
    if (! readWav (argv[2], a)) { std::fprintf (stderr, "can't read %s\n", argv[2]); return 1; }
    if (a.ch.size() > 2) a.ch.resize (2);
    const bool render = cmd == "render";
    int arg = render ? 4 : 3;
    int source = 0;
    if (argc > arg && std::strchr (argv[arg], '=') == nullptr) source = std::atoi (argv[arg++]);
    Host h ((int) a.ch.size(), a.rate);
    // settings given as Path=value: set before LEARN (so Learn/Sensitivity counts), and kept for the render
    for (int i = arg; i < argc; ++i)
    {
        const std::string s = argv[i];
        if (s == "--explain" || s.rfind ("--", 0) == 0 || s.rfind ("+", 0) == 0) continue;
        const auto eq = s.find ('=');
        if (eq == std::string::npos || ! h.set (s.substr (0, eq), std::stof (s.substr (eq + 1)))) { std::fprintf (stderr, "unknown setting %s\n", s.c_str()); return 2; }
    }
    h.learn (a.ch, source);
    // (LEARN clears all but Learn's settings first: every other Path=value is set again after it)
    for (int i = arg; i < argc; ++i)
    {
        const std::string s = argv[i];
        const auto eq = s.find ('=');
        if (s[0] == '+' || s[0] == '-' || eq == std::string::npos || s.rfind ("Learn/", 0) == 0) continue;
        h.set (s.substr (0, eq), std::stof (s.substr (eq + 1)));
    }
    // --qscale=x, --deeper=dB: every band Learn set, its Q times x and its cut that much deeper (to try wider or deeper)
    for (int i = 1; i < argc; ++i)
    {
        const bool q = std::strncmp (argv[i], "--qscale=", 9) == 0, d = std::strncmp (argv[i], "--deeper=", 9) == 0;
        if (! q && ! d) continue;
        const float v = std::stof (argv[i] + 9);
        for (int k = 1; k <= eeq::bandCount; ++k)
        {
            const std::string b = "Band " + std::to_string (k) + "/";
            if (h.get (b + "On") < 0.5f) continue;
            if (q) h.set (b + "Q", std::clamp (h.get (b + "Q") * v, 1.0f, 40.0f));
            else h.set (b + "Cut", std::max (-24.0f, h.get (b + "Cut") - v));
        }
    }
    // +Path=value: set after LEARN (to try a change on what it set: +Band 3/Mode=0)
    for (int i = arg; i < argc; ++i)
        if (argv[i][0] == '+')
        {
            const std::string s = argv[i] + 1;
            const auto eq = s.find ('=');
            if (eq == std::string::npos || ! h.set (s.substr (0, eq), std::stof (s.substr (eq + 1)))) { std::fprintf (stderr, "unknown setting %s\n", s.c_str()); return 2; }
        }
    int set = 0;
    for (int k = 0; k < eeq::bandCount; ++k) set += h.get ("Band " + std::to_string (k + 1) + "/On") >= 0.5f ? 1 : 0;
    std::printf ("%s: %.1f s heard, source %s; %d band%s set\n", argv[2], h.plugin.learner().secondsHeard(),
                 eeq::sourceNames()[(size_t) source].c_str(), set, set == 1 ? "" : "s");
    {
        const auto& l = h.plugin.learner();
        const auto r = l.recognised();
        std::printf ("  learned from %.1f s, %d clean hits%s; heard as %s (struck %.1f, low %.2f, pitched %.2f)\n",
                     l.secondsHeard(), l.hitsHeard(), l.stoppedByItself() ? ", stopped by itself" : "", rs::sourceName (r.source),
                     r.struckScore, r.lowShare, r.pitchedShare);
        std::printf ("  release %.0f ms\n", h.get ("EQ/Release"));
        if (source == (int) rs::Source::voice) std::printf ("  pops heard %d; POPS %s\n", l.popsHeard(), h.get ("Pops/Fix") > 0.0f ? "on" : "off");
    }
    for (int k = 0; k < eeq::bandCount; ++k)
    {
        const std::string b = "Band " + std::to_string (k + 1) + "/";
        if (h.get (b + "On") < 0.5f) continue;
        std::printf ("  band %d  %7.1f Hz  Q %4.1f  cut %5.1f dB  %s  thr %.0f  %s\n", k + 1, h.get (b + "Frequency"), h.get (b + "Q"),
                     h.get (b + "Cut"), h.get (b + "Mode") >= 0.5f ? "dynamic" : "static ", h.get (b + "Threshold"),
                     eeq::kindNames()[(size_t) h.get (b + "Kind")].c_str());
    }
    if (! render)
    {
        if (std::string (argv[argc - 1]) == "--explain")
        {
            // everything considered, on the whole file again (the plug-in only keeps the chosen ones)
            auto settings = rs::settingsFor ((rs::Source) source);
            rs::Scanner scan;
            scan.start (a.rate, settings);
            std::vector<const float*> ptr;
            for (auto& c : a.ch) ptr.push_back (c.data());
            scan.add (ptr.data(), (int) ptr.size(), a.frames());
            {
                const auto r = scan.recognised();
                std::printf ("whole file: heard as %s (struck %.1f: fall %.1f dB, rise %.1f dB over %d hits; low %.2f; pitched %.2f; clean hits %d)\n", rs::sourceName (r.source),
                             r.struckScore, r.meanFallDb, r.meanRiseDb, r.falls, r.lowShare, r.pitchedShare, r.cleanHits);
            }
            std::printf ("candidates (%d hits):\n", scan.hits());
            for (const auto& f : scan.candidates())
                std::printf ("  %7.1f Hz  width %6.1f Hz  Q %4.1f  out %5.1f  persist %.2f  ring %5.1f  %s%s  score %.1f\n", f.hz, f.widthHz, f.q,
                             f.standOutDb, f.persistence, f.ringDb, rs::kindName (f.kind), f.likelyNote ? " note" : "", f.score);
        }
        return 0;
    }
    h.plugin.reset();
    // how hard each band cut while the file played (dynamic bands move): mean and deepest, every 512 samples
    double sum[eeq::bandCount] {}, deepest[eeq::bandCount] {};
    int blocks = 0;
    auto* live = dynamic_cast<fx::ResonanceView*> (&h.plugin.eq());
    // --trace=<band>: that band's detector every block (time, how far it stands out, the cut now)
    int trace = -1;
    for (int i = 1; i < argc; ++i) if (std::strncmp (argv[i], "--trace=", 8) == 0) trace = std::atoi (argv[i] + 8) - 1;
    h.run (a.ch, 512, [&] (int pos)
    {
        if (trace >= 0 && trace < eeq::bandCount)
            std::printf ("  %7.3f s  stands out %6.1f dB  cut %6.1f dB\n", (pos + 512) / a.rate, live->standOutDb (trace), live->cutNowDb (trace));
        ++blocks;
        for (int k = 0; k < eeq::bandCount; ++k) { const double c = live->cutNowDb (k); sum[k] += c; deepest[k] = std::min (deepest[k], c); }
    });
    for (int k = 0; k < eeq::bandCount; ++k)
        if (h.get ("Band " + std::to_string (k + 1) + "/On") >= 0.5f)
            std::printf ("  band %d cut while playing: mean %5.1f dB, deepest %5.1f dB\n", k + 1, sum[k] / std::max (1, blocks), deepest[k]);
    if (! writeWav (argv[3], a)) { std::fprintf (stderr, "can't write %s\n", argv[3]); return 1; }
    std::printf ("wrote %s\n", argv[3]);
    return 0;
}
