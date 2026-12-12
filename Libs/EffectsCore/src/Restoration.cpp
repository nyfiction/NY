#include "EffectsCore/Restoration.h"
#include <algorithm>
#include <cstdint>
#include <numeric>

namespace fx
{

// ------------------------------------------------------------------------------------------------ noise profile
std::shared_ptr<const NoiseProfile> captureNoiseProfile (const Buffer& audio, double rate, int channelMask, bool automatic)
{
    constexpr int n = SpectralDenoiser::fftSize, hop = SpectralDenoiser::hop, bins = n / 2 + 1;
    const std::int64_t length = audio.numFrames();
    if (length < n || audio.numChannels() == 0) return nullptr;
    const auto window = sqrtHann (n);
    RealFFT fft (SpectralDenoiser::fftOrder);
    std::vector<float> data ((size_t) n * 2);

    // with automatic, look at up to ~4000 slices spread over the range and keep the quietest tenth
    const std::int64_t frames = (length - n) / hop + 1;
    const std::int64_t step = std::max<std::int64_t> (1, frames / 4000);
    struct Frame { double energy; std::vector<float> mag; };
    std::vector<Frame> list;
    for (std::int64_t f = 0; f < frames; f += step)
    {
        Frame fr { 0.0, std::vector<float> ((size_t) bins, 0.0f) };
        int used = 0;
        for (int c = 0; c < audio.numChannels(); ++c)
        {
            if (channelMask != -1 && ! ((channelMask >> c) & 1)) continue;
            const float* src = audio.readChannel (c, (int) (f * hop));
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < n; ++i) data[(size_t) i] = src[i] * window[(size_t) i];
            fft.forward (data.data());
            for (int k = 0; k < bins; ++k)
            {
                const float m = std::hypot (data[(size_t) (2 * k)], data[(size_t) (2 * k + 1)]);
                fr.mag[(size_t) k] += m;
                fr.energy += (double) m * m;
            }
            ++used;
        }
        if (used == 0) return nullptr;
        for (auto& m : fr.mag) m /= (float) used;
        list.push_back (std::move (fr));
    }
    if (automatic && list.size() > 4)
    {
        // Leave out moments far quieter than the rest of the quiet ones (digital silence, or where the recorder
        // already gated the noise away): they would make the noise look weaker than what is heard in the pauses
        std::vector<double> energies;
        for (const auto& fr : list) energies.push_back (fr.energy);
        auto q = energies;
        std::nth_element (q.begin(), q.begin() + (std::ptrdiff_t) (q.size() / 4), q.end());
        const double floorEnergy = q[q.size() / 4] * 0.01;   // 20 dB under the quietest quarter's top
        std::vector<Frame> audible;
        for (auto& fr : list) if (fr.energy >= floorEnergy && fr.energy > 1.0e-12) audible.push_back (std::move (fr));
        if (audible.size() >= 4) list = std::move (audible);
        const size_t keep = std::max<size_t> (4, list.size() / 10);
        std::nth_element (list.begin(), list.begin() + (std::ptrdiff_t) keep, list.end(),
                          [] (const Frame& a, const Frame& b) { return a.energy < b.energy; });
        list.resize (keep);
    }
    auto p = std::make_shared<NoiseProfile>();
    p->rate = rate;
    p->fftSize = n;
    p->magnitude.assign ((size_t) bins, 0.0f);
    for (const auto& fr : list)
        for (int k = 0; k < bins; ++k) p->magnitude[(size_t) k] += fr.mag[(size_t) k] / (float) list.size();
    p->seconds = (double) length / rate;
    p->automatic = automatic;
    return p;
}

// ------------------------------------------------------------------------------------------------ denoiser
SpectralDenoiser::SpectralDenoiser()
    : window (sqrtHann (fftSize)), noise (fftSize / 2 + 1, 0.0f), fftData (fftSize * 2), rawGain (fftSize / 2 + 1),
      prefix (fftSize / 2 + 2)
{
}

void SpectralDenoiser::prepare (double r, int channels, std::shared_ptr<const NoiseProfile> profile)
{
    rate = r;
    constexpr int bins = fftSize / 2 + 1;
    std::fill (noise.begin(), noise.end(), 0.0f);
    if (profile != nullptr && ! profile->magnitude.empty())
    {
        // the profile may come from another rate: look each frequency up in it
        const int pb = (int) profile->magnitude.size();
        const double scale = (double) fftSize / profile->fftSize;   // a longer FFT sums more samples per bin
        for (int k = 0; k < bins; ++k)
        {
            const double pos = (k * rate / fftSize) * profile->fftSize / profile->rate;
            const int i = (int) pos;
            const float frac = (float) (pos - i);
            const float a = profile->magnitude[(size_t) std::min (i, pb - 1)];
            const float b = profile->magnitude[(size_t) std::min (i + 1, pb - 1)];
            noise[(size_t) k] = (a + (b - a) * frac) * (float) std::sqrt (scale);
        }
    }
    chans.assign ((size_t) std::max (1, channels), {});
    for (auto& c : chans)
    {
        c.input.assign (fftSize, 0.0f);
        c.newInput.assign (hop, 0.0f);
        c.output.assign (fftSize, 0.0f);
        c.gain.assign (bins, 1.0f);
        c.spectrum.assign (fftSize * 2, 0.0f);
        for (auto& m : c.mag) m.assign (bins, 0.0f);
    }
    hopPos = 0;
}

void SpectralDenoiser::reset()
{
    for (auto& c : chans)
    {
        std::fill (c.input.begin(), c.input.end(), 0.0f);
        std::fill (c.output.begin(), c.output.end(), 0.0f);
        std::fill (c.gain.begin(), c.gain.end(), 1.0f);
        std::fill (c.spectrum.begin(), c.spectrum.end(), 0.0f);
        for (auto& m : c.mag) std::fill (m.begin(), m.end(), 0.0f);
    }
    hopPos = 0;
}

void SpectralDenoiser::process (Buffer& block, const Settings& s)
{
    const int n = block.numFrames();
    const int channels = std::min (block.numChannels(), (int) chans.size());
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < channels; ++c)
        {
            auto& ch = chans[(size_t) c];
            float* p = block.writeChannel (c);
            ch.newInput[(size_t) hopPos] = p[i];
            p[i] = ch.output[(size_t) hopPos];
        }
        if (++hopPos == hop)
        {
            for (int c = 0; c < channels; ++c) frame (chans[(size_t) c], s);
            hopPos = 0;
        }
    }
}

void SpectralDenoiser::frame (Channel& ch, const Settings& s)
{
    constexpr int bins = fftSize / 2 + 1;
    // slide the input and output on by one hop
    std::copy (ch.input.begin() + hop, ch.input.end(), ch.input.begin());
    std::copy (ch.newInput.begin(), ch.newInput.end(), ch.input.end() - hop);
    std::copy (ch.output.begin() + hop, ch.output.end(), ch.output.begin());
    std::fill (ch.output.end() - hop, ch.output.end(), 0.0f);

    // this slice's frequencies; the gains are decided for the slice before (so it can look one slice ahead)
    std::fill (fftData.begin(), fftData.end(), 0.0f);
    for (int i = 0; i < fftSize; ++i) fftData[(size_t) i] = ch.input[(size_t) i] * window[(size_t) i];
    fft.forward (fftData.data());
    std::copy (ch.mag[1].begin(), ch.mag[1].end(), ch.mag[0].begin());
    std::copy (ch.mag[2].begin(), ch.mag[2].end(), ch.mag[1].begin());
    for (int k = 0; k < bins; ++k) ch.mag[2][(size_t) k] = std::hypot (fftData[(size_t) (2 * k)], fftData[(size_t) (2 * k + 1)]);
    std::swap (ch.spectrum, fftData);   // fftData now holds the slice before, which is the one put out

    // 1: each frequency on its own: kept if clearly above the noise in the middle one of three neighbouring slices
    //    (real sound lasts; noise only pokes above the threshold now and then), else turned down. Opens fully at
    //    twice the threshold.
    const float floorGain = dbToGain (-s.reductionDb);
    const float threshold = dbToGain (s.thresholdDb);
    for (int k = 0; k < bins; ++k)
    {
        const float a = ch.mag[0][(size_t) k], b = ch.mag[1][(size_t) k], c = ch.mag[2][(size_t) k];
        const float mid = std::max (std::min (a, b), std::min (std::max (a, b), c));
        const float thr = noise[(size_t) k] * threshold;
        const float over = thr > 0.0f ? std::clamp ((mid - thr) / thr, 0.0f, 1.0f) : 1.0f;
        rawGain[(size_t) k] = floorGain + (1.0f - floorGain) * over;
    }
    // 2: averaged with the neighbouring frequencies (fewer isolated "twinkles")
    const int w = std::clamp ((int) std::lround (s.smoothingHz / (rate / fftSize) * 0.5), 0, 64);
    prefix[0] = 0.0f;
    for (int k = 0; k < bins; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + rawGain[(size_t) k];
    // 3: over time: opens at once, closes over the release time
    const float release = (float) std::exp (-hop / std::max (1.0, s.releaseMs * 0.001 * rate));
    for (int k = 0; k < bins; ++k)
    {
        const int lo = std::max (0, k - w), hi = std::min (bins - 1, k + w);
        const float target = (prefix[(size_t) hi + 1] - prefix[(size_t) lo]) / (float) (hi - lo + 1);
        float& g = ch.gain[(size_t) k];
        g = target >= g ? target : g * release + target * (1.0f - release);
        const float applied = s.outputNoise ? 1.0f - g : g;
        fftData[(size_t) (2 * k)] *= applied;
        fftData[(size_t) (2 * k + 1)] *= applied;
    }
    fft.inverse (fftData.data());
    for (int i = 0; i < fftSize; ++i) ch.output[(size_t) i] += fftData[(size_t) i] * window[(size_t) i] * 0.5f;
}

// ------------------------------------------------------------------------------------------------ clicks
namespace
{
constexpr int lpcOrder = 24, lpcBlock = 2048;

// Linear prediction coefficients (x[n] ~ sum a[k] x[n-k], k = 1..order) for a windowed stretch (autocorrelation +
// Levinson-Durbin); false if the stretch is silent
bool lpc (const float* x, int n, std::array<double, lpcOrder + 1>& a, std::pmr::vector<double>& w)
{
    w.resize ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = x[i] * (0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / n));
    std::array<double, lpcOrder + 1> r {};
    for (int lag = 0; lag <= lpcOrder; ++lag)
        for (int i = lag; i < n; ++i) r[(size_t) lag] += w[(size_t) i] * w[(size_t) (i - lag)];
    if (r[0] <= 1.0e-12) return false;
    r[0] *= 1.0 + 1.0e-6;   // a touch of "white noise" keeps it stable
    std::array<double, lpcOrder + 1> c {}, prev {};
    double err = r[0];
    for (int i = 1; i <= lpcOrder; ++i)
    {
        double acc = r[(size_t) i];
        for (int j = 1; j < i; ++j) acc -= c[(size_t) j] * r[(size_t) (i - j)];
        const double k = acc / err;
        prev = c;
        c[(size_t) i] = k;
        for (int j = 1; j < i; ++j) c[(size_t) j] = prev[(size_t) j] - k * prev[(size_t) (i - j)];
        err *= 1.0 - k * k;
        if (err <= 0.0) return false;
    }
    a = c;
    return true;
}
} // namespace

int repairClicks (Buffer& b, double rate, int channelMask, float sensitivity, float maxClickMs, bool outputClicks,
                  std::pmr::memory_resource* memory)
{
    if (memory == nullptr) memory = std::pmr::get_default_resource();
    const int n = b.numFrames();
    const int maxLen = std::max (1, (int) std::lround (maxClickMs * 0.001 * rate));
    // sensitivity 0 %: only errors 14x the typical one count; 100 %: 4x
    const double factor = 14.0 - 0.1 * std::clamp (sensitivity, 0.0f, 100.0f);
    int repaired = 0;
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (channelMask != -1 && ! ((channelMask >> c) & 1)) continue;
        float* x = b.writeChannel (c);
        // (its working memory from `memory`, each array made once at its largest: a fixed amount per call)
        const std::pmr::vector<float> original (x, x + n, memory);
        std::pmr::vector<float> err ((size_t) n, 0.0f, memory);
        std::pmr::vector<std::array<double, lpcOrder + 1>> coefs (memory);
        coefs.reserve ((size_t) (n / lpcBlock + 1));
        std::pmr::vector<char> flag ((size_t) n, 0, memory);
        std::pmr::vector<float> scratch (memory);
        scratch.reserve ((size_t) lpcBlock);
        std::pmr::vector<double> windowed (memory);
        windowed.reserve ((size_t) lpcBlock);
        for (int start = 0; start < n; start += lpcBlock)
        {
            const int len = std::min (lpcBlock, n - start);
            std::array<double, lpcOrder + 1> a {};
            const bool ok = len > lpcOrder * 4 && lpc (x + start, len, a, windowed);
            coefs.push_back (a);
            if (! ok) continue;
            scratch.clear();
            for (int i = std::max (start, lpcOrder); i < start + len; ++i)
            {
                double guess = 0.0;
                for (int k = 1; k <= lpcOrder; ++k) guess += a[(size_t) k] * x[i - k];
                err[(size_t) i] = (float) (x[i] - guess);
                scratch.push_back (std::abs (err[(size_t) i]));
            }
            if (scratch.size() < 16) continue;
            // the block's typical error, robustly (the median isn't pulled up by the clicks themselves)
            std::nth_element (scratch.begin(), scratch.begin() + (std::ptrdiff_t) (scratch.size() / 2), scratch.end());
            const double sigma = scratch[scratch.size() / 2] / 0.6745;
            if (sigma < 1.0e-6) continue;
            for (int i = std::max (start, lpcOrder); i < start + len; ++i)
                if (std::abs (err[(size_t) i]) > factor * sigma) flag[(size_t) i] = 1;
        }
        // A click stands alone; a voice's vocal-cord pulses also upset the prediction, but every few milliseconds with
        // much the same size. So a candidate must also be well above the largest error around it (+-15 ms, leaving
        // out the candidate's own few samples). The ratio falls from 3x to 1.5x as sensitivity rises.
        {
            const int span = (int) std::lround (0.015 * rate), own = lpcOrder / 3 + 2;   // deep voices: a pulse every 12.5 ms
            const float ratio = 3.0f - 0.015f * std::clamp (sensitivity, 0.0f, 100.0f);
            std::pmr::vector<char> keep ((size_t) n, 0, memory);
            for (int i = 0; i < n; ++i)
            {
                if (! flag[(size_t) i]) continue;
                float around = 0.0f;
                for (int j = std::max (0, i - span); j < std::min (n, i + span); ++j)
                    if (j < i - own || j > i + own) around = std::max (around, std::abs (err[(size_t) j]));
                if (std::abs (err[(size_t) i]) > ratio * around) keep[(size_t) i] = 1;
            }
            // the samples just after a kept one belong to the same click
            for (int i = 0; i < n; ++i)
                if (flag[(size_t) i] && ! keep[(size_t) i])
                {
                    bool near = false;
                    for (int j = std::max (0, i - own); j < i && ! near; ++j) near = keep[(size_t) j] != 0;
                    flag[(size_t) i] = near ? 1 : 0;
                }
        }
        // group flagged samples into clicks (a click also upsets the error for a few samples after it)
        std::pmr::vector<double> fwd ((size_t) (maxLen + 3), memory), bwd ((size_t) (maxLen + 3), memory);
        std::pmr::vector<double> y ((size_t) (lpcOrder + maxLen + 3 + lpcOrder), memory);
        for (int i = 0; i < n; ++i)
        {
            if (! flag[(size_t) i]) continue;
            int last = i;
            for (int j = i + 1; j < n && j <= last + lpcOrder / 3; ++j)
                if (flag[(size_t) j]) last = j;
            const int from = i - 1, to = last + 2;   // repair [from, to)
            i = last;
            const int len = to - from;
            if (len > maxLen + 3 || from < lpcOrder || to + lpcOrder > n) continue;   // too long (music), or at an edge
            const auto& a = coefs[(size_t) (from / lpcBlock)];
            // forward from before the click, backward from after it, blended across
            for (int k = 0; k < lpcOrder; ++k) y[(size_t) k] = x[from - lpcOrder + k];
            for (int t = 0; t < len; ++t)
            {
                double g = 0.0;
                for (int k = 1; k <= lpcOrder; ++k) g += a[(size_t) k] * y[(size_t) (lpcOrder + t - k)];
                y[(size_t) (lpcOrder + t)] = g;
                fwd[(size_t) t] = g;
            }
            for (int k = 0; k < lpcOrder; ++k) y[(size_t) (lpcOrder + len + k)] = x[to + k];
            for (int t = len - 1; t >= 0; --t)
            {
                double g = 0.0;
                for (int k = 1; k <= lpcOrder; ++k) g += a[(size_t) k] * y[(size_t) (lpcOrder + t + k)];
                y[(size_t) (lpcOrder + t)] = g;
                bwd[(size_t) t] = g;
            }
            for (int t = 0; t < len; ++t)
            {
                const double wgt = (t + 1.0) / (len + 1.0);
                x[from + t] = (float) std::clamp ((1.0 - wgt) * fwd[(size_t) t] + wgt * bwd[(size_t) t], -4.0, 4.0);
            }
            ++repaired;
        }
        if (outputClicks)
            for (int i = 0; i < n; ++i) x[i] = original[(size_t) i] - x[i];
    }
    return repaired;
}

int removeMouthClicks (Buffer& b, double rate, int channelMask, float sensitivity, bool outputClicks,
                       std::pmr::memory_resource* memory)
{
    if (memory == nullptr) memory = std::pmr::get_default_resource();
    using Floats = std::pmr::vector<float>;
    const int n = b.numFrames();
    std::pmr::vector<int> chans (memory);
    for (int c = 0; c < b.numChannels(); ++c) if (channelMask == -1 || ((channelMask >> c) & 1)) chans.push_back (c);
    const int ms = std::max (1, (int) std::lround (rate / 1000.0));
    const int frames = n / ms, tens = frames / 10;
    if (chans.empty() || frames < 300) return 0;   // too short to judge pauses
    // 3 bands over 120 Hz (complementary splits: rumble + bands = the original exactly): a click is turned down
    // in each band to that band's own room level (a bright click in a dark room, a "tock" in a hissy one)
    constexpr int nb = 3;
    const float splits[nb + 1] = { 120.0f, 1000.0f, 4000.0f, 0.0f };
    std::pmr::vector<std::pmr::vector<Floats>> band (chans.size(), memory);   // [channel][band]
    for (auto& bs : band) bs.resize ((size_t) nb);
    Floats rest (memory);
    for (size_t k = 0; k < chans.size(); ++k)
    {
        const float* x = b.readChannel (chans[k]);
        rest.assign (x, x + n);
        BiquadFilter lp0;
        lp0.set (Biquad::lowPass (rate, splits[0]));
        for (auto& v : rest) v -= lp0.process (v);   // above 120 Hz
        for (int q = 0; q < nb; ++q)
        {
            auto& out = band[k][(size_t) q];
            if (q == nb - 1) { out = rest; break; }
            BiquadFilter lp;
            lp.set (Biquad::lowPass (rate, splits[q + 1]));
            out.resize ((size_t) n);
            for (int i = 0; i < n; ++i) { out[(size_t) i] = lp.process (rest[(size_t) i]); rest[(size_t) i] -= out[(size_t) i]; }
        }
    }
    auto toDb = [] (double p) { return (float) (10.0 * std::log10 (p + 1.0e-20)); };
    // 1 ms levels per band (channels together), and their 10 ms levels
    std::pmr::vector<Floats> e ((size_t) nb, memory), e10 ((size_t) nb, memory), room10 ((size_t) nb, memory);
    Floats all10 ((size_t) tens, memory), win (memory);
    win.reserve (17);
    for (int q = 0; q < nb; ++q)
    {
        e[(size_t) q].resize ((size_t) frames);
        for (int f = 0; f < frames; ++f)
        {
            double p = 0.0;
            for (const auto& bs : band) for (int i = f * ms; i < (f + 1) * ms; ++i) p += (double) bs[(size_t) q][(size_t) i] * bs[(size_t) q][(size_t) i];
            e[(size_t) q][(size_t) f] = toDb (p / ((double) ms * (double) band.size()));
        }
        e10[(size_t) q].resize ((size_t) tens);
        for (int t = 0; t < tens; ++t)
        {
            double p = 0.0;
            for (int f = t * 10; f < t * 10 + 10; ++f) p += std::pow (10.0, e[(size_t) q][(size_t) f] / 10.0);
            e10[(size_t) q][(size_t) t] = toDb (p / 10.0);
            all10[(size_t) t] += (float) (p / 10.0);
        }
        // the room around each 10 ms: the quieter quarter of +-80 ms (leaving out its own +-10 ms)
        room10[(size_t) q].assign ((size_t) tens, -200.0f);
        for (int t = 8; t + 8 < tens; ++t)
        {
            win.clear();
            for (int u = t - 8; u <= t + 8; ++u) if (std::abs (u - t) > 1) win.push_back (e10[(size_t) q][(size_t) u]);
            std::nth_element (win.begin(), win.begin() + (std::ptrdiff_t) (win.size() / 4), win.end());
            room10[(size_t) q][(size_t) t] = win[win.size() / 4];
        }
    }
    for (auto& v : all10) v = toDb (v);
    // "is there a voice here": 20 dB over the pause level (the quietest tenth: mostly-speech recordings too)
    Floats sorted (all10, memory);
    std::sort (sorted.begin(), sorted.end());
    const float voice = sorted[sorted.size() / 10] + 20.0f;
    const float over = 20.0f - 0.12f * std::clamp (sensitivity, 0.0f, 100.0f);
    // found by the bands over 1 kHz only (a click is strong there; the room's rumble wobbles below), fixed in all
    auto rise = [&] (int f) { float d = -200.0f; for (int q = 1; q < nb; ++q) d = std::max (d, e[(size_t) q][(size_t) f] - room10[(size_t) q][(size_t) (f / 10)]); return d; };
    // a click starts at once: some band jumps 10 dB or more within 2 ms (a breath or a word's tail swells slowly)
    auto sharp = [&] (int f) { for (int q = 1; q < nb; ++q) for (int k = 0; k <= 2; ++k) if (e[(size_t) q][(size_t) (f + k)] - e[(size_t) q][(size_t) (f - 2)] >= 10.0f) return true; return false; };
    std::pmr::vector<Floats> gainDb ((size_t) nb, memory);
    for (auto& g : gainDb) g.assign ((size_t) frames, 0.0f);
    int found = 0;
    for (int f = 110; f + 120 < frames; ++f)
    {
        if (rise (f) < over) continue;
        int coreEnd = f;   // the click itself...
        while (coreEnd + 1 < frames && rise (coreEnd + 1) >= over) ++coreEnd;
        int end = coreEnd; // ...and its decay
        while (end + 1 < frames && end - coreEnd < 30 && rise (end + 1) > 6.0f) ++end;
        const int next = end + 1;
        if (coreEnd - f + 1 > 30 || end + 70 >= frames || ! sharp (f)) { f = next; continue; }   // longer or slow: not a click
        // in a pause: no voice from 100 ms before it to 60 ms after it (the click's own frames left out)
        // and in real room tone: pauses gated to digital silence have none to match (the method doesn't apply)
        bool quiet = true;
        for (int t = (f - 100) / 10; t <= (f - 3) / 10 - 1 && quiet; ++t) quiet = all10[(size_t) t] < voice && all10[(size_t) t] > -100.0f;
        for (int t = (end + 3) / 10 + 1; t <= (end + 60) / 10 && t < tens && quiet; ++t) quiet = all10[(size_t) t] < voice;
        if (quiet)
        {
            const int t0 = std::max (0, f / 10 - 1);   // each band down to its room (+3 dB) from before the click, never up
            for (int q = 0; q < nb; ++q)
                for (int g = f - 2; g <= end + 2; ++g)
                    gainDb[(size_t) q][(size_t) g] = std::min (gainDb[(size_t) q][(size_t) g],
                                                                std::min (0.0f, room10[(size_t) q][(size_t) t0] + 3.0f - e[(size_t) q][(size_t) g]));
            ++found;
        }
        f = next;
    }
    if (found == 0) { if (outputClicks) for (int c : chans) b.clear (c, 0, n); return 0; }
    // per band, the gain per sample: frame values joined, smoothed over 2 ms (no clicks of its own)
    const float a = std::exp (-1.0f / (float) (2 * ms));
    Floats g ((size_t) n, memory);
    std::pmr::vector<Floats> removed (chans.size(), memory);
    for (auto& r : removed) r.assign ((size_t) n, 0.0f);
    for (int q = 0; q < nb; ++q)
    {
        for (int i = 0; i < n; ++i)
        {
            const float fpos = (float) i / (float) ms - 0.5f;
            const int f0 = std::clamp ((int) std::floor (fpos), 0, frames - 1), f1 = std::min (frames - 1, f0 + 1);
            const float t = std::clamp (fpos - (float) f0, 0.0f, 1.0f);
            g[(size_t) i] = dbToGain (gainDb[(size_t) q][(size_t) f0] * (1.0f - t) + gainDb[(size_t) q][(size_t) f1] * t, -200.0f);
        }
        for (int i = 1; i < n; ++i) g[(size_t) i] = std::min (g[(size_t) i], a * g[(size_t) i - 1] + (1.0f - a) * g[(size_t) i]);
        for (int i = n - 2; i >= 0; --i) g[(size_t) i] = std::min (g[(size_t) i], a * g[(size_t) i + 1] + (1.0f - a) * g[(size_t) i]);
        for (size_t k = 0; k < chans.size(); ++k)
            for (int i = 0; i < n; ++i) removed[k][(size_t) i] += (1.0f - g[(size_t) i]) * band[k][(size_t) q][(size_t) i];
    }
    for (size_t k = 0; k < chans.size(); ++k)
    {
        float* x = b.writeChannel (chans[k]);
        for (int i = 0; i < n; ++i) x[i] = outputClicks ? removed[k][(size_t) i] : x[i] - removed[k][(size_t) i];
    }
    return found;
}
} // namespace fx
