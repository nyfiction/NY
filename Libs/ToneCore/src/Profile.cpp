#include "ToneCore/Profile.h"
#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>

namespace tonecore
{
double bandCentre (int k) { return 1000.0 * std::exp2 ((k - 17) / 3.0); }

int bandNearest (double hz)
{
    const int k = (int) std::lround (17.0 + 3.0 * std::log2 (std::max (1.0, hz) / 1000.0));
    return std::clamp (k, 0, numBands - 1);
}

double Profile::regionDb (double lowHz, double highHz) const
{
    double sum = 0.0;
    for (int k = 0; k < numBands; ++k)
        if (const double c = bandCentre (k); c >= lowHz && c < highHz)
            sum += std::pow (10.0, bandDb[(size_t) k] / 10.0);
    return sum > 0.0 ? 10.0 * std::log10 (sum) : -120.0;
}

namespace
{
    std::vector<float> monoOf (const std::vector<std::vector<float>>& ch)
    {
        if (ch.empty())
            return {};
        std::vector<float> m (ch[0].size(), 0.0f);
        for (const auto& c : ch)
            for (size_t i = 0; i < m.size() && i < c.size(); ++i)
                m[i] += c[i] / (float) ch.size();
        return m;
    }

    int fftSizeFor (double rate)   // ~0.34 s: 16384 at 48 kHz (2.9 Hz bins: E1 is 41 Hz)
    {
        int n = 1024;
        while (n < (int) (rate * 0.34))
            n *= 2;
        return n;
    }

    double clarityOf (const std::vector<float>& m, const NoteSpan& n, double rate)
    {
        if (n.root < 0)
            return 0.0;
        const int from = n.start + (int) (0.03 * rate);
        const int len = std::min (n.end, n.start + (int) (0.4 * rate)) - from;
        if (len < (int) (0.08 * rate) || from < 0 || from + len > (int) m.size())
            return 0.0;
        int fft = 1024;
        while (fft < 4 * len)
            fft *= 2;
        const auto p = samplecore::pitch::powerSpectrum (m.data() + from, len, fft);
        const double f0 = samplecore::pitch::midiToHz (n.root), bin = rate / fft;
        auto energy = [&] (double hz)
        {
            double e = 0.0;
            const int a = (int) std::floor (hz * 0.97 / bin), b = (int) std::ceil (hz * 1.03 / bin);
            for (int i = std::max (1, a); i <= b && i < (int) p.size(); ++i)
                e += p[(size_t) i];
            return e;
        };
        const double fundamental = energy (f0);
        double harmonics = 0.0;
        for (int h = 2; h <= 6; ++h)
            if (h * f0 < 0.45 * rate)
                harmonics += energy (h * f0);
        return 10.0 * std::log10 ((harmonics + 1.0e-20) / (fundamental + 1.0e-20));
    }
}

Profile measure (const std::vector<std::vector<float>>& channels, double rate, const std::vector<NoteSpan>& notes)
{
    Profile pr;
    pr.rate = rate;
    pr.bandDb.fill (-120.0);
    const auto m = monoOf (channels);
    if (m.empty() || rate <= 0.0)
        return pr;

    double sq = 0.0;
    for (float v : m)
        sq += (double) v * v;
    pr.rmsDb = 10.0 * std::log10 (sq / (double) m.size() + 1.0e-24);
    if (pr.rmsDb < -119.0)
        return pr;

    const int fft = fftSizeFor (rate), hop = fft / 2;
    std::vector<double> spec ((size_t) fft / 2 + 1, 0.0);
    for (int start = 0; start < (int) m.size(); start += hop)
    {
        const int len = std::min (fft, (int) m.size() - start);
        if (len < fft / 4)
            break;
        const auto p = samplecore::pitch::powerSpectrum (m.data() + start, len, fft);
        for (size_t i = 0; i < spec.size(); ++i)
            spec[i] += p[i];
    }
    const double bin = rate / fft;
    double total = 0.0, moment = 0.0;
    std::array<double, numBands> e {};
    for (size_t i = 1; i < spec.size(); ++i)
    {
        const double hz = (double) i * bin;
        if (hz < 17.5 || hz > 20000.0)
            continue;
        total += spec[i];
        moment += spec[i] * hz;
        const int k = (int) std::floor (17.0 + 3.0 * std::log2 (hz / 1000.0) + 0.5);
        if (k >= 0 && k < numBands)
            e[(size_t) k] += spec[i];
    }
    if (total <= 0.0)
        return pr;
    for (int k = 0; k < numBands; ++k)
        pr.bandDb[(size_t) k] = e[(size_t) k] > 0.0 ? 10.0 * std::log10 (e[(size_t) k] / total) : -120.0;
    pr.centroidHz = moment / total;
    pr.loudnessLufs = loudness (channels, rate);

    std::vector<double> clar;
    for (const auto& n : notes)
        if (n.root >= 0)
        {
            const double c = clarityOf (m, n, rate);
            pr.notes.push_back ({ n.root, c });
            clar.push_back (c);
        }
    if (! clar.empty())
    {
        std::sort (clar.begin(), clar.end());
        pr.clarityDb = clar[clar.size() / 2];
        pr.hasClarity = true;
    }
    return pr;
}

double loudness (const std::vector<std::vector<float>>& channels, double rate)
{
    if (channels.empty() || channels[0].empty() || rate <= 0.0)
        return -120.0;
    // K-weighting: a high shelf (+4 dB above ~1.7 kHz) then a high-pass (~38 Hz), per BS.1770, for any rate.
    const double pi = 3.14159265358979323846;
    double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    double K = std::tan (pi * f0 / rate), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
    double a0 = 1.0 + K / Q + K * K;
    const double sb0 = (Vh + Vb * K / Q + K * K) / a0, sb1 = 2.0 * (K * K - Vh) / a0, sb2 = (Vh - Vb * K / Q + K * K) / a0;
    const double sa1 = 2.0 * (K * K - 1.0) / a0, sa2 = (1.0 - K / Q + K * K) / a0;
    f0 = 38.13547087602444; Q = 0.5003270373238773; K = std::tan (pi * f0 / rate);
    a0 = 1.0 + K / Q + K * K;
    const double ha1 = 2.0 * (K * K - 1.0) / a0, ha2 = (1.0 - K / Q + K * K) / a0;

    const int n = (int) channels[0].size();
    std::vector<double> sq ((size_t) n, 0.0);
    for (const auto& c : channels)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, w1 = 0, w2 = 0;
        for (int i = 0; i < n && i < (int) c.size(); ++i)
        {
            const double x = c[(size_t) i];
            const double y = sb0 * x + sb1 * x1 + sb2 * x2 - sa1 * y1 - sa2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            const double w = y - 2.0 * u1 + u2 - ha1 * w1 - ha2 * w2;
            u2 = u1; u1 = y; w2 = w1; w1 = w;
            sq[(size_t) i] += w * w;   // channel weights 1 (L, R, or mono)
        }
    }
    if (channels.size() == 1)
        for (auto& v : sq)
            v *= 2.0;   // a mono file counts as played on both speakers (as the Python measurements did)
    const int block = (int) (0.4 * rate), step = (int) (0.1 * rate);
    std::vector<double> z;
    for (int s = 0; s + block <= n; s += step)
    {
        double acc = 0.0;
        for (int i = s; i < s + block; ++i)
            acc += sq[(size_t) i];
        z.push_back (acc / block);
    }
    if (z.empty())
    {
        double acc = 0.0;
        for (double v : sq)
            acc += v;
        z.push_back (acc / n);
    }
    auto lk = [] (double v) { return -0.691 + 10.0 * std::log10 (v + 1.0e-24); };
    double sum = 0.0;
    int cnt = 0;
    for (double v : z)
        if (lk (v) > -70.0) { sum += v; ++cnt; }
    if (cnt == 0)
        return -120.0;
    const double rel = lk (sum / cnt) - 10.0;
    sum = 0.0;
    cnt = 0;
    for (double v : z)
        if (lk (v) > -70.0 && lk (v) > rel) { sum += v; ++cnt; }
    return cnt == 0 ? -120.0 : lk (sum / cnt);
}

Profile reshape (const Profile& p, const std::array<double, numBands>& delta)
{
    Profile r = p;
    double total = 0.0;
    std::array<double, numBands> e {};
    for (int k = 0; k < numBands; ++k)
    {
        e[(size_t) k] = p.bandDb[(size_t) k] <= -119.0 ? 0.0 : std::pow (10.0, (p.bandDb[(size_t) k] + delta[(size_t) k]) / 10.0);
        total += e[(size_t) k];
    }
    if (total <= 0.0)
        return r;
    double moment = 0.0;
    for (int k = 0; k < numBands; ++k)
    {
        r.bandDb[(size_t) k] = e[(size_t) k] > 0.0 ? 10.0 * std::log10 (e[(size_t) k] / total) : -120.0;
        moment += e[(size_t) k] * bandCentre (k);
    }
    r.centroidHz = moment / total;
    return r;
}
} // namespace tonecore
