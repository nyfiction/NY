// FuzLine: plays a list of notes with recorded single notes (not shipped): a test line for DeepFuzz's sound.
//   FuzLine <line.csv> <samples.wav> <samples.csv> <out.wav> [--rate 44100] [--longest seconds in the sample list, at least]
// Both lists are `audiocompare notes` files. Each note of the line takes the nearest long sample (at most two semitones off,
// moved by resampling), from its pluck on, and is damped in 12 ms when the next begins or its length is over.
#include "Wav.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

struct Note { double start, length, hz; int midi; double cents, level; };

static std::vector<Note> readNotes (const std::string& path)
{
    std::ifstream f (path);
    std::string row;
    std::getline (f, row);
    std::vector<Note> list;
    while (std::getline (f, row))
    {
        Note n {};
        if (std::sscanf (row.c_str(), "%lf,%lf,%lf,%d,%lf,%lf", &n.start, &n.length, &n.hz, &n.midi, &n.cents, &n.level) == 6) list.push_back (n);
    }
    return list;
}

int main (int argc, char** argv)
{
    if (argc < 5) { std::fprintf (stderr, "usage: FuzLine <line.csv> <samples.wav> <samples.csv> <out.wav>\n"); return 2; }
    const auto found = readNotes (argv[1]);
    wav::Audio s;
    if (! wav::readWav (argv[2], s) || found.empty()) { std::fprintf (stderr, "can't read the line or the samples\n"); return 1; }
    std::vector<float> src ((size_t) s.frames());
    for (auto& c : s.ch) for (size_t i = 0; i < src.size(); ++i) src[i] += c[i] / (float) s.ch.size();

    // a very short entry just before a note near its pitch is that note's pluck, not a note of its own
    std::vector<Note> line;
    for (size_t i = 0; i < found.size(); ++i)
    {
        Note n = found[i];
        while (n.length <= 0.1 && i + 1 < found.size() && std::abs (12 * std::log2 (found[i + 1].hz / n.hz)) < 1.6 && found[i + 1].start - n.start < 0.11)
        {
            const double start = n.start;
            n = found[++i];
            n.length += n.start - start;
            n.start = start;
        }
        line.push_back (n);
    }

    struct Source { size_t at; double hz, length; float gain; };
    std::vector<Source> sources;
    for (const auto& n : readNotes (argv[3]))
    {
        if (n.length < 1.9) continue;
        // the pluck: the first sample over a tenth of the loudest of the note's first 150 ms
        const size_t a = (size_t) std::max (0.0, (n.start - 0.05) * s.rate), b = std::min (src.size(), (size_t) ((n.start + 0.15) * s.rate));
        float top = 0;
        for (size_t i = a; i < b; ++i) top = std::max (top, std::abs (src[i]));
        size_t at = a;
        while (at < b && std::abs (src[at]) < 0.1f * top) ++at;
        double power = 0;
        const size_t e = std::min (src.size(), at + (size_t) (0.3 * s.rate));
        for (size_t i = at; i < e; ++i) power += src[i] * src[i];
        sources.push_back ({ at > 60 ? at - 60 : 0, n.hz, n.length, (float) (0.12 / std::sqrt (power / (double) (e - at) + 1e-12)) });
    }
    if (sources.empty()) { std::fprintf (stderr, "no long notes in the samples\n"); return 1; }

    wav::Audio out;
    out.rate = 44100;
    out.ch.assign (1, std::vector<float> ((size_t) ((line.back().start + line.back().length + 1) * out.rate)));
    double furthest = 0;
    unsigned dice = 1;
    for (size_t i = 0; i < line.size(); ++i)
    {
        const auto& n = line[i];
        const double hz = 440 * std::pow (2.0, (n.midi - 69) / 12.0);
        const Source* best = &sources[0];
        for (const auto& c : sources) if (std::abs (std::log2 (c.hz / hz)) < std::abs (std::log2 (best->hz / hz))) best = &c;
        furthest = std::max (furthest, std::abs (12 * std::log2 (best->hz / hz)));
        const double step = hz / best->hz * s.rate / out.rate;
        dice = dice * 1664525u + 1013904223u;
        const float touch = std::pow (10.0f, (float) ((dice >> 16) % 400) / 100.0f * -0.05f);   // plucks 0 to 4 dB apart
        double length = n.length;
        if (i + 1 < line.size()) length = std::min (length + 0.03, line[i + 1].start - n.start);
        const double damp = 0.012;
        for (int k = 0; k < (int) ((length + damp) * out.rate); ++k)
        {
            const double p = (double) best->at + k * step, t = k / out.rate;
            const size_t j = (size_t) p, o = (size_t) (n.start * out.rate) + (size_t) k;
            if (j < 1 || j + 3 >= src.size() || o >= out.ch[0].size()) break;
            const float x = (float) (p - (double) j), a = src[j - 1], b = src[j], c = src[j + 1], d = src[j + 2];
            const float v = b + 0.5f * x * (c - a + x * (2 * a - 5 * b + 4 * c - d + x * (3 * (b - c) + d - a)));   // cubic
            float fade = t > length ? (float) (1 - (t - length) / damp) : 1.0f;
            fade *= std::min (1.0f, (float) k / 40.0f);
            out.ch[0][o] += v * best->gain * touch * fade;
        }
    }
    if (! wav::writeWav (argv[4], out)) { std::fprintf (stderr, "can't write %s\n", argv[4]); return 1; }
    std::printf ("%zu notes from %zu samples, moved at most %.1f semitones -> %s\n", line.size(), sources.size(), furthest, argv[4]);
    return 0;
}
