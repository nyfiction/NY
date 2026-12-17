// WuvLab: measures audio files and tries Wuv's effects on them, for tuning (not shipped). Reads files only; writes
// results where it is told: a bare name goes to <build folder>/lab (Core/DevPaths.h); never into Google Drive.
//
//   WuvLab analyze <file>
//   WuvLab breaths <file> [sensitivity] [out.wav [keep dB | remove]]   (what Breath Reduction finds / does)
//   WuvLab frames <file>        (per 10 ms: level, pitch strength, flatness, low / mid-high share - breaths)
//   WuvLab effect <file> <out.wav> "<Effect name>" ["i=v,i=v"] [--profile <from s> <to s>] [--from s --to s]
//   WuvLab chain <file> <out.wav> "<Name>|i=v,..." "<Name>|..."      (effects one after another)
#include "Core/Basics.h"
#include "Core/Text.h"
#include <EffectsCore/Dsp.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>
#include "Core/FileIO.h"
#include "Core/Loudness.h"
#include "Core/Effects.h"
#include "Core/Restoration.h"
#include "Core/Presets.h"
#include "Core/Process.h"
#include "Core/RoomTone.h"
#include "Core/Chain.h"
#include "Core/Breaths.h"
#include "Core/EdgeClicks.h"
#include "Core/Analysis.h"
#include "Core/DevPaths.h"
#include <iostream>
#include <optional>
#include <iomanip>
#include <sstream>

using namespace wuv;

namespace
{
// numbers in arguments: leading text read as far as it goes, 0 if none
float floatOf (const std::string& s) { return std::strtof (s.c_str(), nullptr); }
double doubleOf (const std::string& s) { return std::strtod (s.c_str(), nullptr); }
int intOf (const std::string& s) { return std::atoi (s.c_str()); }
// the text before / after the first `sep` (all / nothing when it isn't there)
std::string before (const std::string& s, char sep) { return s.substr (0, s.find (sep)); }
std::string after (const std::string& s, char sep) { const auto at = s.find (sep); return at == std::string::npos ? std::string() : s.substr (at + 1); }
// where an argument is, or -1
int indexOf (const std::vector<std::string>& v, const std::string& x)
{
    const auto it = std::find (v.begin(), v.end(), x);
    return it == v.end() ? -1 : (int) (it - v.begin());
}
double nowMs() { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Levels of short (50 ms) windows, in dB: their spread shows the noise floor (quiet end) and speech (loud end)
std::vector<float> windowLevels (const Buffer& b, double rate)
{
    const int w = (int) (0.05 * rate);
    std::vector<float> out;
    for (int64 s = 0; s + w <= b.numFrames(); s += w)
        out.push_back (toDb (std::max (1.0e-9f, measure (b, s, w, -1).rms)));
    return out;
}
float percentile (std::vector<float> v, double p)
{
    if (v.empty()) return -200.0f;
    const size_t i = (size_t) std::clamp (p * (double) (v.size() - 1), 0.0, (double) v.size() - 1);
    std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) i, v.end());
    return v[i];
}
void report (const char* label, const Buffer& b, double rate)
{
    const auto lv = windowLevels (b, rate);
    const auto whole = measure (b, 0, b.numFrames(), -1);
    std::cout << std::fixed << std::setprecision (1) << label << ": peak " << toDb (whole.peak) << " dBFS, loudness "
              << integratedLufs (b, rate, 0, b.numFrames()) << " LUFS, noise floor (5th pct of 50 ms) "
              << percentile (lv, 0.05) << " dB, 10th " << percentile (lv, 0.10) << ", median " << percentile (lv, 0.5)
              << ", speech (90th) " << percentile (lv, 0.9) << " dB" << std::endl;
    // (1.0.15) the broadcast numbers: true peak (between the samples), loudness range, the loudest 3 s
    const auto lr = loudnessReport (b, rate, 0, b.numFrames());
    std::cout << "  true peak " << lr.truePeakDb << " dBTP, LRA " << lr.range << " LU, short-term max " << lr.shortTermMax
              << " LUFS, clipped samples " << lr.clippedSamples << std::endl;
}
void noiseSpectrum (const Buffer& b, double rate)
{
    auto p = captureNoiseProfile (b, rate, -1, true);
    if (p == nullptr) return;
    std::cout << "noise spectrum (quietest tenth), dB per band:";
    const double edges[] = { 20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000, 20000 };
    for (size_t e = 0; e + 1 < std::size (edges); ++e)
    {
        double sum = 0; int n = 0;
        for (size_t k = 1; k < p->magnitude.size(); ++k)
        {
            const double f = k * p->rate / p->fftSize;
            if (f >= edges[e] && f < edges[e + 1]) { sum += (double) p->magnitude[k] * p->magnitude[k]; ++n; }
        }
        std::cout << "  " << (int) edges[e] << "-" << (int) edges[e + 1] << ": "
                  << std::setprecision (0) << (n > 0 ? 10.0 * std::log10 (sum / n + 1e-20) : -200.0);
    }
    std::cout << std::endl;
}
// Hum check: strength at 50/60 Hz and harmonics against their neighbourhood
void humCheck (const Buffer& b, double rate)
{
    auto p = captureNoiseProfile (b, rate, -1, true);
    if (p == nullptr) return;
    auto at = [&] (double f) { return p->magnitude[(size_t) std::lround (f * p->fftSize / p->rate)]; };
    for (double base : { 50.0, 60.0 })
    {
        std::cout << "hum " << (int) base << " Hz (peak vs. +-40 Hz):";
        for (int h = 1; h <= 4; ++h)
        {
            const double f = base * h;
            const double ratio = at (f) / (0.5 * (at (f - 40) + at (f + 40)) + 1e-12);
            std::cout << "  x" << h << " " << std::setprecision (1) << 20.0 * std::log10 (ratio) << " dB";
        }
        std::cout << std::endl;
    }
}
std::optional<RoomTuning> roomTuning;   // set by a "Room Tone Analysis" step, for the High-pass / EQ after it

Buffer applyNamed (const Buffer& in, double rate, const std::string& name, const std::string& settings,
                   std::shared_ptr<const NoiseProfile> profile)
{
    if (name == "Room Tone Analysis")
    {
        roomTuning = analyseRoomTone (in, rate);
        std::cout << "room tone analysis: " << roomTuning->summary << std::endl;
        return in;
    }
    if (name == "RMS" || name == "LUFS")   // normalize: "RMS|-20", "LUFS|-16"
    {
        Buffer out = in;
        const float target = floatOf (settings);
        const float g = name == "RMS" ? rmsNormalizeGainDb (out, -1, target) : loudnessNormalizeGainDb (out, rate, -1, target);
        applyGain (out, -1, g);
        std::cout << "normalized " << name << " " << target << ": " << std::setprecision (1) << g << " dB" << std::endl;
        return out;
    }
    auto fx = createEffect (name);
    if (fx == nullptr) { std::cout << "no effect " << name << std::endl; return in; }
    if (text::startsWith (settings, "preset="))   // a factory preset by name
    {
        bool found = false;
        for (const auto& p : factoryPresets (name)) if (p.name == after (settings, '=')) { applyPreset (*fx, p); found = true; }
        if (! found) std::cout << "no preset " << settings << std::endl;
    }
    for (const auto& kv : text::split (settings, ','))
        if (text::contains (kv, "=") && ! text::startsWith (kv, "preset=")) fx->set (intOf (before (kv, '=')), floatOf (after (kv, '=')));
    if (roomTuning && applyRoomTuning (*fx, *roomTuning))
        std::cout << name << " tuned from the room tone" << std::endl;
    if (name == "Noise Reduction")
        setNoiseProfile (*fx, profile != nullptr ? profile : captureNoiseProfile (in, rate, -1, true));
    if (name == "Click Removal")
    {
        Buffer t = in;
        std::cout << "clicks repaired: " << repairClicks (t, rate, -1, fx->get (0), fx->get (1), false) << std::endl;
    }
    const auto t0 = nowMs();
    Buffer out = renderEffect (*fx, in, rate, false);
    std::cout << name << " took " << std::setprecision (0) << nowMs() - t0 << " ms" << std::endl;
    return out;
}
bool write (const Buffer& b, double rate, const std::filesystem::path& f)
{
    SaveOptions o;
    o.kind = FileKind::wav;
    o.bitsPerSample = 24;
    const auto err = saveAudioFile (b, rate, f, o);
    if (! err.empty()) std::cout << "write failed: " << err << std::endl;
    else std::cout << "wrote " << f.string() << std::endl;
    return err.empty();
}
} // namespace

int main (int argc, char** argv)
{
    std::vector<std::string> args (argv + 1, argv + argc);
    const int argCount = (int) args.size();
    if (argCount < 2) { std::cout << "usage: see the comment at the top of Tools/WuvLab.cpp" << std::endl; return 1; }
    auto loaded = loadAudioFile (std::filesystem::path (args[1]));
    if (! loaded.ok()) { std::cout << loaded.error << std::endl; return 1; }
    const Buffer& in = loaded.audio;
    const double rate = loaded.sampleRate;
    std::cout << args[1] << ": " << in.numChannels() << " ch, " << rate << " Hz, "
              << std::setprecision (2) << in.numFrames() / rate << " s" << std::endl;
    if (args[0] == "mouth")   // mouth <file> [sensitivity]: where mouth-click removal acts, and how much it takes
    {
        const float sens = argCount > 2 ? floatOf (args[2]) : 70.0f;
        Buffer removed = in;
        const int count = removeMouthClicks (removed, rate, -1, sens, true);
        std::cout << "mouth clicks at " << sens << "%: " << count << " at";
        const int n = in.numFrames();
        int prev = -100000;
        for (int i = 0; i < n; ++i)
            if (std::abs (removed.sampleAt (0, i)) > 1.0e-6f) { if (i - prev > (int) (0.05 * rate)) std::cout << " " << std::setprecision (4) << i / rate; prev = i; }
        std::cout << std::endl;
        // the loudest 30 % of 50 ms blocks = the voice: how much was taken from it
        const int blk = (int) (0.05 * rate);
        std::vector<std::pair<double, int>> blocks;
        for (int s0 = 0; s0 + blk <= n; s0 += blk) { double p = 0; for (int c = 0; c < in.numChannels(); ++c) for (int i = s0; i < s0 + blk; ++i) p += in.sampleAt (c, i) * in.sampleAt (c, i); blocks.push_back ({ p, s0 }); }
        std::sort (blocks.rbegin(), blocks.rend());
        double voice = 0, taken = 0;
        for (size_t k = 0; k < blocks.size() * 3 / 10; ++k)
            for (int c = 0; c < in.numChannels(); ++c) for (int i = blocks[k].second; i < blocks[k].second + blk; ++i) { voice += in.sampleAt (c, i) * in.sampleAt (c, i); taken += removed.sampleAt (c, i) * removed.sampleAt (c, i); }
        std::cout << std::setprecision (3) << "taken from the voice (loudest 30 %): " << (taken > 0 ? 10 * std::log10 (taken / voice) : -999.0) << " dB relative to it" << std::endl;
        return 0;
    }
    if (args[0] == "transients")   // transients <file>: short high-frequency bursts (mouth clicks?) and what Click Removal repairs
    {
        const int n = in.numFrames(), ms = (int) (rate / 1000.0);
        std::vector<float> mono ((size_t) n);
        for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < in.numChannels(); ++c) v += in.sampleAt (c, i); mono[(size_t) i] = v / in.numChannels(); }
        // high band: a 2nd-order high-pass at 3 kHz
        fx::BiquadFilter hp; hp.set (fx::Biquad::highPass (rate, 3000.0));
        std::vector<float> hf (mono); for (auto& v : hf) v = hp.process (v);
        const int frames = n / ms;
        std::vector<float> hdb ((size_t) frames), fdb ((size_t) frames);
        for (int f = 0; f < frames; ++f)
        {
            double h = 0, a2 = 0; for (int i = f * ms; i < (f + 1) * ms; ++i) { h += hf[(size_t) i] * hf[(size_t) i]; a2 += mono[(size_t) i] * mono[(size_t) i]; }
            hdb[(size_t) f] = (float) (10 * std::log10 (h / ms + 1e-20)); fdb[(size_t) f] = (float) (10 * std::log10 (a2 / ms + 1e-20));
        }
        std::cout << "1 ms frames whose 3 kHz+ level is >= 12 dB over the median of +-25 ms (time s, hf dB, over, full-band dB):" << std::endl;
        int last = -100;
        for (int f = 25; f + 25 < frames; ++f)
        {
            std::vector<float> around; for (int g = f - 25; g <= f + 25; ++g) if (std::abs (g - f) > 3) around.push_back (hdb[(size_t) g]);
            std::nth_element (around.begin(), around.begin() + (long) around.size() / 2, around.end());
            const float over = hdb[(size_t) f] - around[around.size() / 2];
            if (over >= 12.0f && f - last > 5) { std::cout << std::setprecision (4) << "  " << f / 1000.0 << " s  hf " << std::setprecision (3) << hdb[(size_t) f] << "  +" << over << "  full " << fdb[(size_t) f] << std::endl; last = f; }
        }
        // around given times: "--at 2.14,3.22": the 3 kHz+ / full-band level in 2 ms steps from -30 to +60 ms
        if (const int k = indexOf (args, "--at"); k > 0 && k + 1 < argCount)
            for (const auto& t : text::split (args[(size_t) k + 1], ','))
            {
                const int f0 = (int) (doubleOf (t) * 1000.0);
                std::cout << t << " s (hf/full, 2 ms steps from -30 ms):";
                for (int f = f0 - 30; f < f0 + 60 && f + 1 < frames; f += 2)
                    if (f >= 0) std::cout << " " << (int) std::max (hdb[(size_t) f], hdb[(size_t) f + 1]) << "/" << (int) std::max (fdb[(size_t) f], fdb[(size_t) f + 1]);
                std::cout << std::endl;
            }
        for (auto [sens, len] : { std::pair { 40.0f, 1.0f }, std::pair { 50.0f, 5.0f }, std::pair { 70.0f, 5.0f } })
        {
            Buffer b = in;
            const int count = repairClicks (b, rate, -1, sens, len, true);
            std::cout << "Click Removal " << sens << "% / " << len << " ms: " << count << " repairs at";
            int prev = -100000;
            for (int i = 0; i < n; ++i) if (std::abs (b.sampleAt (0, i)) > 1e-7f) { if (i - prev > ms * 3) std::cout << " " << std::setprecision (4) << i / rate; prev = i; }
            std::cout << std::endl;
        }
        return 0;
    }
    if (args[0] == "bands")   // bands <file>: 20 ms frames whose highs dominate (s sounds): band levels, dB (0.25.1)
    {
        constexpr int order = 10, size = 1 << order, hop = 960;
        const fx::RealFFT fft (order);
        const auto win = hannSymmetric (size);   // (not normalised)
        std::vector<float> w ((size_t) size * 2 + 2);
        const double edges[] = { 0, 1000, 2000, 4000, 6000, 8000, 12000, 20000 };
        struct Row { double t; float total; std::array<float, 7> band; float ratio; };
        std::vector<Row> rows;
        for (int pos = 0; pos + size <= in.numFrames(); pos += hop)
        {
            std::fill (w.begin(), w.end(), 0.0f);
            for (int i = 0; i < size; ++i) { float x = 0; for (int c = 0; c < in.numChannels(); ++c) x += in.sampleAt (c, pos + i); w[(size_t) i] = x / in.numChannels(); }
            for (int i = 0; i < size; ++i) w[(size_t) i] *= win[(size_t) i];
            fft.forward (w.data());
            for (int b = 0; b <= size / 2; ++b) w[(size_t) b] = std::hypot (w[2 * (size_t) b], w[2 * (size_t) b + 1]);   // magnitudes
            Row r { pos / rate, 0, {}, 0 };
            double tot = 0; std::array<double, 7> e {};
            for (int b = 1; b <= size / 2; ++b)
            {
                const double hz = b * rate / size, p = (double) w[(size_t) b] * w[(size_t) b];
                tot += p;
                for (int k = 0; k < 7; ++k) if (hz >= edges[k] && hz < edges[k + 1]) e[(size_t) k] += p;
            }
            const double norm = 2.0 / ((double) size * size * 3.0 / 8.0);
            r.total = (float) (10 * std::log10 (tot * norm + 1e-20));
            for (int k = 0; k < 7; ++k) r.band[(size_t) k] = (float) (10 * std::log10 (e[(size_t) k] * norm + 1e-20));
            r.ratio = (float) (10 * std::log10 ((e[3] + e[4] + e[5] + e[6]) / (tot + 1e-20) + 1e-20));
            rows.push_back (r);
        }
        std::sort (rows.begin(), rows.end(), [] (auto& a, auto& b) { return a.ratio > b.ratio; });
        std::cout << "time   total | 0-1k  1-2k  2-4k  4-6k  6-8k  8-12k 12k+ | share over 4k" << std::endl;
        int shown = 0;
        for (auto& r : rows)
        {
            if (r.total < -55.0f) continue;
            std::cout << std::fixed << std::setprecision (2) << r.t << "  " << std::setprecision (0) << r.total << " |";
            for (float b : r.band) std::cout << " " << std::setw (5) << b;
            std::cout << " | " << std::setprecision (1) << r.ratio << std::endl;
            if (++shown >= 20) break;
        }
        return 0;
    }
    if (args[0] == "breaths")   // breaths <file> [sensitivity] [out.wav [keep dB | remove]]: what Breath Reduction finds (1.0.9)
    {
        BreathOptions o;
        if (argCount > 2) o.sensitivity = floatOf (args[2]);
        const auto t0 = nowMs();
        const auto found = findBreaths (in, rate, o);
        std::cout << found.text() << "  (" << std::setprecision (0) << std::fixed << nowMs() - t0 << " ms)" << std::endl;
        for (const auto& e : found.events)
            std::cout << std::setprecision (2) << "  " << (e.thump ? "thump  " : e.breath ? "breath " : "mouth  ") << e.start / rate << " - " << e.end / rate
                      << " s  (" << std::setprecision (0) << (e.end - e.start) / rate * 1000 << " ms, loudest " << e.levelDb << " dB)" << std::endl;
        if (argCount > 3)
        {
            Buffer out = in;
            const float keep = argCount > 4 ? (args[4] == "remove" ? -120.0f : -std::fabs (floatOf (args[4]))) : -18.0f;
            std::cout << "clicks repaired in hissy word edges: " << reduceBreaths (out, rate, found, keep) << " (edges: " << found.hissyEdges.size() << ")" << std::endl;
            const auto f = devOutputFile (args[3], "lab");
            if (! temporaryOutputAllowed (f, "breaths")) return 1;
            SaveOptions so; so.bitsPerSample = 24; so.dither = false;   // (no dither: the untouched samples stay bit-identical)
            const auto err = saveAudioFile (out, rate, f, so);
            std::cout << (err.empty() ? "wrote " + f.string() : err) << std::endl;
        }
        return 0;
    }
    if (args[0] == "frames")   // frames <file>: per 10 ms - level, pitch strength, flatness, low / mid-high share (breaths, 1.0.9)
    {
        constexpr int order = 10, size = 1 << order;
        const int hop = (int) std::lround (rate * 0.01);
        const fx::RealFFT fft (order), fftLong (12);
        const auto win = hannSymmetric (size), winLong = hannSymmetric (4096);
        std::vector<float> wl (4096 * 2 + 2);
        std::vector<float> w ((size_t) size * 2 + 2), x ((size_t) size);
        std::cout << "  time   dB  pitch flat  low%  mid%  sub%  hi%   f0  u60%" << std::endl;
        for (int64 pos = 0; pos + size <= in.numFrames(); pos += hop)
        {
            for (int i = 0; i < size; ++i) { float v = 0; for (int c = 0; c < in.numChannels(); ++c) v += in.sampleAt (c, pos + i); x[(size_t) i] = v / in.numChannels(); }
            // level of the middle 10 ms
            double e = 0; for (int i = size / 2 - hop / 2; i < size / 2 + hop / 2; ++i) e += (double) x[(size_t) i] * x[(size_t) i];
            const float db = (float) (10 * std::log10 (e / hop + 1e-20));
            // pitch strength: the best normalised autocorrelation for 80-400 Hz
            const int lo = (int) (rate / 400), hi = (int) (rate / 80);
            // (1.0.10) only a real peak counts: a slow, smooth sound (a breath hitting the mic) matches itself best at the
            // shortest shift, with no peak - that isn't a pitch
            std::vector<double> nc ((size_t) hi + 2, 0.0);
            for (int lag = lo - 1; lag <= hi + 1; ++lag)
            {
                double xy = 0, xx = 0, yy = 0;
                for (int i = 0; i + lag < size; ++i) { xy += (double) x[(size_t) i] * x[(size_t) (i + lag)]; xx += (double) x[(size_t) i] * x[(size_t) i]; yy += (double) x[(size_t) (i + lag)] * x[(size_t) (i + lag)]; }
                if (lag >= 0 && lag < (int) nc.size()) nc[(size_t) lag] = xx > 0 && yy > 0 ? xy / std::sqrt (xx * yy) : 0.0;
            }
            double best = 0;
            int bestLag = 0;
            for (int lag = lo; lag <= hi; ++lag)
                if (nc[(size_t) lag] > nc[(size_t) lag - 1] && nc[(size_t) lag] >= nc[(size_t) lag + 1] && nc[(size_t) lag] > best) { best = nc[(size_t) lag]; bestLag = lag; }
            for (int i = 0; i < size; ++i) w[(size_t) i] = x[(size_t) i] * win[(size_t) i];
            std::fill (w.begin() + size, w.end(), 0.0f);
            fft.forward (w.data());
            double lg = 0, ar = 0, n = 0, low = 0, mid = 0, tot = 0, sub = 0, top = 0;
            for (int b = 1; b <= size / 2; ++b)
            {
                const double hz = b * rate / size, pw = (double) w[2 * (size_t) b] * w[2 * (size_t) b] + (double) w[2 * (size_t) b + 1] * w[2 * (size_t) b + 1] + 1e-24;
                tot += pw;
                if (hz < 500) low += pw;
                if (hz < 150) sub += pw;
                if (hz >= 6000) top += pw;
                if (hz >= 1000 && hz < 6000) mid += pw;
                if (hz >= 200 && hz < 8000) { lg += std::log (pw); ar += pw; ++n; }
            }
            double u60 = 0, totL = 0;
            {   // share under 60 Hz, from 4096 samples around the same middle (12 Hz bins at 48 kHz)
                const int64 st = pos + size / 2 - 2048;
                for (int i = 0; i < 4096; ++i)
                {
                    float v = 0;
                    if (st + i >= 0 && st + i < in.numFrames()) for (int c = 0; c < in.numChannels(); ++c) v += in.sampleAt (c, st + i);
                    wl[(size_t) i] = v / in.numChannels() * winLong[(size_t) i];
                }
                std::fill (wl.begin() + 4096, wl.end(), 0.0f);
                fftLong.forward (wl.data());
                for (int b = 1; b <= 2048; ++b)
                {
                    const double hz = b * rate / 4096, pw = (double) wl[2 * (size_t) b] * wl[2 * (size_t) b] + (double) wl[2 * (size_t) b + 1] * wl[2 * (size_t) b + 1];
                    if (hz < 20) continue;
                    totL += pw; if (hz < 60) u60 += pw;
                }
            }
            const double flat = n > 0 ? std::exp (lg / n) / (ar / n) : 0;
            std::cout << std::fixed << std::setw (6) << std::setprecision (2) << (pos + size / 2) / rate << " " << std::setw (4) << std::setprecision (0) << db
                      << "  " << std::setprecision (2) << best << "  " << flat << "  " << std::setw (3) << std::setprecision (0) << 100 * low / tot
                      << "  " << std::setw (3) << 100 * mid / tot << "  " << std::setw (3) << 100 * sub / tot << "  " << std::setw (3) << 100 * top / tot << "  " << std::setw (4) << (bestLag > 0 ? rate / bestLag : 0) << "  " << std::setw (3) << (totL > 0 ? 100 * u60 / totL : 0) << std::endl;
        }
        return 0;
    }
    if (args[0] == "twomics")   // twomics <file>: is it two microphones, one per side? (1.2.0)
    {
        const auto f = findTwoMics (in, rate);
        std::cout << f.text() << std::endl;
        for (int c = 0; c < 2 && f.found; ++c)
            std::cout << (c == 0 ? "left" : "right") << " turns: " << f.turns[(size_t) c].size() << std::endl;
        return 0;
    }
    if (args[0] == "edges")   // edges <file> [out.wav]: the start / stop clicks it would cut (1.0.17)
    {
        const auto t = findEdgeClicks (in, rate);
        std::cout << std::fixed << std::setprecision (3) << "cut at the start " << t.start / rate << " s, at the end " << t.end / rate << " s" << std::endl;
        if (t.any()) std::cout << t.text (rate) << std::endl;
        if (args.size() > 2 && t.any())
        {
            const auto out = withoutEdges (in, t, rate);
            const auto f = devOutputFile (args[2], "lab");
            if (! temporaryOutputAllowed (f, "edges")) return 1;
            SaveOptions so; so.bitsPerSample = 24; so.dither = false;
            const auto err = saveAudioFile (out, rate, f, so);
            std::cout << (err.empty() ? "wrote " + f.string() : err) << std::endl;
        }
        return 0;
    }
    if (args[0] == "room")   // room <file>: what Room Tone Analysis finds (0.16.0)
    {
        std::cout << analyseRoomTone (in, rate).summary << std::endl;
        return 0;
    }
    if (args[0] == "analyze")
    {
        report ("original", in, rate);
        noiseSpectrum (in, rate);
        {
            const auto acx = acxCheck (in, rate);
            std::cout << std::setprecision (1) << "ACX: " << (acx.passes() ? "passes" : "does not pass") << " - RMS " << acx.rmsDb
                      << (acx.rmsOk ? " ok" : " NO") << ", peak " << acx.peakDb << (acx.peakOk ? " ok" : " NO") << ", noise floor "
                      << acx.noiseFloorDb << (acx.noiseOk ? " ok" : " NO") << (acx.digitalSilence ? " (digital silence)" : "") << std::endl;
        }
        {
            const auto lv = windowLevels (in, rate);
            std::cout << "50 ms levels, share of the file per 6 dB:";
            for (int top = 0; top >= -120; top -= 6)
            {
                const auto n = std::count_if (lv.begin(), lv.end(), [top] (float v) { return v <= (float) top && v > (float) (top - 6); });
                if (n > 0) std::cout << "  " << top << ": " << std::setprecision (0) << 100.0 * (double) n / (double) lv.size() << "%";
            }
            std::cout << std::endl;
            // where the quiet stretches are (for choosing a noise profile)
            std::cout << "quiet stretches (< -60 dB, >= 0.3 s):";
            const int w = (int) (0.05 * rate);
            int runStart = -1;
            for (size_t i = 0; i <= lv.size(); ++i)
            {
                const bool quiet = i < lv.size() && lv[i] < -60.0f;
                if (quiet && runStart < 0) runStart = (int) i;
                if (! quiet && runStart >= 0)
                {
                    if ((int) i - runStart >= 6)
                    {
                        float lo = 0, hi = -200;
                        for (size_t j = (size_t) runStart; j < i; ++j) { lo = std::min (lo, lv[j]); hi = std::max (hi, lv[j]); }
                        std::cout << "  " << std::setprecision (2) << runStart * w / rate << "-" << i * w / rate
                                  << std::setprecision (0) << " (" << lo << ".." << hi << ")";
                    }
                    runStart = -1;
                }
            }
            std::cout << std::endl;
        }
        humCheck (in, rate);
        for (float sens : { 30.0f, 50.0f, 70.0f })
        {
            Buffer t = in;
            std::cout << "clicks at sensitivity " << (int) sens << "%: " << repairClicks (t, rate, -1, sens, 1.5f, false) << std::endl;
        }
        return 0;
    }
    if (argCount < 4) return 1;
    const auto out = devOutputFile (args[2], "lab");
    if (! temporaryOutputAllowed (out, "WuvLab output")) return 2;
    std::error_code made;
    std::filesystem::create_directories (out.parent_path(), made);
    std::shared_ptr<const NoiseProfile> profile;
    const int pk = indexOf (args, "--profile");
    if (pk > 0 && pk + 2 < argCount)
    {
        const auto a = (int64) (doubleOf (args[(size_t) pk + 1]) * rate), b = (int64) (doubleOf (args[(size_t) pk + 2]) * rate);
        profile = captureNoiseProfile (copyRange (in, a, b - a), rate, -1, false);
        std::cout << "profile from " << args[(size_t) pk + 1] << "-" << args[(size_t) pk + 2] << " s" << std::endl;
    }
    report ("before", in, rate);
    Buffer result = in;
    if (args[0] == "effect")
        result = applyNamed (in, rate, args[3], argCount > 4 && ! text::startsWith (args[4], "--") ? args[4] : std::string(), profile);
    else if (args[0] == "ready")   // ready <file> <out.wav> <chain name>: a ready chain, as Apply runs it (0.32.0)
    {
        EffectChain chain;
        for (const auto& c : factoryChains()) if (c.name == args[3]) buildChain (chain, c);
        if (chain.steps().empty()) { std::cout << "no chain " << args[3] << std::endl; return 1; }
        for (const auto& st : chain.steps())
            if (st.effect->name() == "Noise Reduction") setNoiseProfile (*st.effect, profile != nullptr ? profile
                : captureNoiseProfile (in, rate, -1, true));
        if (std::getenv ("WUV_NO_TONE") != nullptr)   // (1.2.0: as before Voice Tone)
            for (int i = 0; i < (int) chain.steps().size(); ++i) if (chain.steps()[(size_t) i].effect->name() == voiceToneName) chain.setOn (i, false);
        if (const char* e = std::getenv ("WUV_TWOMICS"); e != nullptr && std::string (e) == "0") chain.twoMics = std::make_shared<TwoMicFinding>();   // as before 1.2.0
        if (const char* e = std::getenv ("WUV_SPREAD")) chain.twoMicSpread = (TwoMicSpread) std::stoi (e);   // 1.2.0: 0 keep, 1 narrow, 2 centre
        result = renderEffect (chain, in, rate, true);
        if (chain.twoMicResult->used) std::cout << "TWO MICROPHONES\n" << chain.twoMicResult->text() << std::endl;
        else std::cout << eqBlock (*chain.eqApplied) << std::endl;   // (1.2.2)
        std::cout << "integrated loudness after: " << integratedLufs (result, rate, 0, result.numFrames()) << " LUFS" << std::endl;
    }
    else if (args[0] == "stages")   // stages <file> <out.wav> <chain name>: a ready chain step by step (1.0.16): level in /
    {                                // out, and the gain change in the loudest 10 ms slices (how hard each stage squeezes)
        EffectChain chain;
        for (const auto& c : factoryChains()) if (c.name == args[3]) buildChain (chain, c);
        if (chain.steps().empty()) { std::cout << "no chain " << args[3] << std::endl; return 1; }
        for (const auto& st : chain.steps())
            if (st.effect->name() == "Noise Reduction") setNoiseProfile (*st.effect, captureNoiseProfile (in, rate, -1, true));
        for (int i = 0; i < (int) chain.steps().size(); ++i)
            if (chain.steps()[(size_t) i].effect->name() == "Room Tone Analysis") chain.tuneFromRoomTone (i, in, rate);
        // WUV_STEP="<n>:<param>=<value>,<param>=<value>" (tuning): step n's values for this run
        if (const char* e = std::getenv ("WUV_STEP"))
            for (const auto& spec : text::split (e, ';'))   // (several: "7:Attack=15;10:Ratio=3")
        {
            const int n = std::stoi (before (spec, ':'));
            auto& fx = *chain.steps()[(size_t) n].effect;
            for (const auto& kv : text::split (after (spec, ':'), ','))
                for (size_t k = 0; k < fx.params().size(); ++k)
                    if (fx.params()[k].name == before (kv, '=')) fx.set ((int) k, std::stof (after (kv, '=')));
            std::cout << "step " << n << " (" << fx.name() << "): " << fx.summary() << std::endl;
        }
        auto slices = [&] (const Buffer& b)
        {
            const int64 hop = (int64) (rate * 0.01);
            std::vector<float> db;
            for (int64 p = 0; p + hop <= b.numFrames(); p += hop)
            {
                double e = 0;
                for (int c = 0; c < b.numChannels(); ++c) for (int64 k = p; k < p + hop; ++k) e += (double) b.sampleAt (c, (int) k) * b.sampleAt (c, (int) k);
                db.push_back ((float) (10 * std::log10 (e / (double) (hop * b.numChannels()) + 1e-20)));
            }
            return db;
        };
        Buffer cur = in;
        std::cout << std::fixed << std::setprecision (1);
        double worst = -200;
        std::string worstName;
        for (const auto& st : chain.steps())
        {
            if (! st.on || st.effect->name() == "Room Tone Analysis") continue;
            Buffer out = renderEffect (*st.effect, cur, rate, false);
            if (out.numFrames() > cur.numFrames()) out.resize (out.numChannels(), (int) cur.numFrames());
            const auto a = slices (cur), b = slices (out);
            const float loud = percentile (a, 0.7);
            std::vector<float> d;
            for (size_t k = 0; k < std::min (a.size(), b.size()); ++k) if (a[k] >= loud) d.push_back (b[k] - a[k]);
            std::sort (d.begin(), d.end());
            const float med = d.empty() ? 0 : d[d.size() / 2], deep = d.empty() ? 0 : d[d.size() / 50];
            // distortion (dynamics only): what's left of the output once a smooth gain (2 ms steps, linearly joined) is
            // taken out - the waveform bent by gain changing within a cycle; dB under the output, in the loud slices
            std::string distortion;
            if (st.effect->name() == "Compressor" || st.effect->name().find ("Limiter") != std::string::npos
                || st.effect->name() == "Noise Gate" || st.effect->name() == "Saturation" || st.effect->name() == "Brickwall")
            {
                const int64 g = (int64) (rate * 0.002);
                std::vector<double> gain;
                for (int64 p = 0; p + g <= out.numFrames(); p += g)
                {
                    double xy = 0, xx = 0;
                    for (int64 k = p; k < p + g; ++k) { xy += (double) cur.sampleAt (0, (int) k) * out.sampleAt (0, (int) k); xx += (double) cur.sampleAt (0, (int) k) * cur.sampleAt (0, (int) k); }
                    gain.push_back (xx > 1e-12 ? xy / xx : 0.0);
                }
                double res = 0, tot = 0;
                const float loudIn = percentile (a, 0.7);
                for (size_t k = 0; k + 1 < gain.size(); ++k)
                {
                    const size_t slice = (size_t) ((int64) k * g / (int64) (rate * 0.01));
                    if (slice >= a.size() || a[slice] < loudIn) continue;
                    for (int64 j = 0; j < g; ++j)
                    {
                        const int64 i = (int64) k * g + g / 2 + j;
                        if (i >= out.numFrames()) break;
                        const double t = (double) j / (double) g, gg = gain[k] * (1 - t) + gain[k + 1] * t;
                        const double e = out.sampleAt (0, (int) i) - gg * cur.sampleAt (0, (int) i);
                        res += e * e; tot += (double) out.sampleAt (0, (int) i) * out.sampleAt (0, (int) i);
                    }
                }
                std::ostringstream o;
                const double dist = 10 * std::log10 (res / (tot + 1e-20) + 1e-20);
                if (dist > worst) { worst = dist; worstName = st.effect->name(); }
                o << std::fixed << std::setprecision (1) << ", distortion " << dist << " dB";
                distortion = o.str();
            }
            if (std::getenv ("WUV_EDGES"))   // the first / last 10 ms against the 50 ms after / before them (dB)
            {
                const int64 e = (int64) (rate * 0.01), m = (int64) (rate * 0.05), n2 = out.numFrames();
                auto pk = [&] (const Buffer& x, int64 a, int64 len) { return toDb (measure (x, a, len, -1).peak); };
                std::cout << "   [edges] " << std::setw (20) << std::left << st.effect->name() << std::right << " start " << pk (out, 0, e) << " vs " << pk (out, e, m)
                          << ", end " << pk (out, n2 - e, e) << " vs " << pk (out, n2 - e - m, m) << std::endl;
            }
            std::cout << std::setw (22) << std::left << st.effect->name() << std::right << " peak " << std::setw (5) << toDb (measure (cur, 0, cur.numFrames(), -1).peak)
                      << " -> " << std::setw (5) << toDb (measure (out, 0, out.numFrames(), -1).peak) << " dBFS, loud slices: typical "
                      << std::setw (5) << med << " dB, deepest (2 %) " << std::setw (5) << deep << " dB, so it squeezes by up to "
                      << std::setw (4) << (med - deep) << " dB" << distortion << std::endl;
            cur = out;
        }
        result = cur;
        const auto lr = loudnessReport (result, rate, 0, result.numFrames());
        std::cout << "SUMMARY worst distortion " << worst << " dB (" << worstName << "), " << lr.integrated << " LUFS, true peak "
                  << lr.truePeakDb << " dBTP, clipped " << lr.clippedSamples << std::endl;
    }
    else if (args[0] == "chain")
        for (size_t i = 3; i < args.size() && ! text::startsWith (args[i], "--"); ++i)
            result = applyNamed (result, rate, before (args[i], '|'), after (args[i], '|'), profile);
    report ("after ", result, rate);
    {
        const auto acx = acxCheck (result, rate);
        std::cout << std::setprecision (1) << "ACX after: " << (acx.passes() ? "passes" : "does not pass") << " - RMS " << acx.rmsDb
                  << ", peak " << acx.peakDb << ", noise floor " << acx.noiseFloorDb << std::endl;
    }
    if (result.numFrames() == in.numFrames() && result.numChannels() == in.numChannels())
    {
        // what was taken out, measured where the voice is (the loudest 30 % of 50 ms windows): high = the voice is hurt
        Buffer diff = in;
        for (int c = 0; c < diff.numChannels(); ++c) diff.addIn (c, 0, result, c, 0, result.numFrames(), -1.0f);
        const auto lvIn = windowLevels (in, rate), lvDiff = windowLevels (diff, rate);
        const float loud = percentile (lvIn, 0.7);
        double sumIn = 0, sumDiff = 0; int n = 0;
        for (size_t i = 0; i < lvIn.size(); ++i)
            if (lvIn[i] >= loud) { sumIn += std::pow (10.0, lvIn[i] / 10.0); sumDiff += std::pow (10.0, lvDiff[i] / 10.0); ++n; }
        std::cout << std::setprecision (1) << "removed from the voice: " << 10.0 * std::log10 (sumDiff / sumIn + 1e-20)
                  << " dB relative to it (below -30 is inaudible-ish)" << std::endl;
    }
    write (result, rate, out);
    return 0;
}
