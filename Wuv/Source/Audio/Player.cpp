#include "Player.h"

namespace wuv
{
void Player::setDocument (AudioDocument* d)
{
    if (doc.load() == d) return;
    playing = false;
    doc = d;
}

void Player::play (int64 from, int64 to, bool loop)
{
    auto* d = doc.load();
    if (d == nullptr || d->numSamples() == 0) return;
    if (from >= d->numSamples() || (to >= 0 && from >= to)) from = 0;
    rangeStart = from;
    rangeEnd = to;
    looping = loop;
    readPos = (double) from;
    playing = true;
}

void Player::stop() { playing = false; }

void Player::setPreviewEffect (std::shared_ptr<Effect> fx)
{
    if (fx != nullptr)
    {
        fx->prepare (rate.load(), 2, maxBlock);
        fx->reset();
    }
    std::shared_ptr<Effect> old;
    {
        const std::lock_guard<SpinLock> sl (previewLock);
        old = std::move (preview);
        preview = std::move (fx);
    }
    // `old` is released here, on the message thread, never on the audio thread
}

Player::Meter Player::takeMeter()
{
    Meter m;
    const int n = countAcc.exchange (0);
    m.channels = meterChannels.load();
    for (int c = 0; c < 2; ++c)
    {
        m.peak[c] = peakAcc[c].exchange (0.0f);
        const float s = sumSqAcc[c].exchange (0.0f);
        m.rms[c] = n > 0 ? std::sqrt (s / (float) n) : 0.0f;
    }
    m.shortTermLufs = shortTerm.load();
    return m;
}

void Player::copyRecent (float* dest, int n, int channel) const
{
    n = std::min (n, ringSize);
    const int w = ringWrite.load();
    const auto& from = channel < 0 ? ring : channelRing[(size_t) std::min (channel, 1)];
    for (int i = 0; i < n; ++i)
        dest[i] = from[(size_t) ((w - n + i + ringSize) % ringSize)];
}

void Player::prepare (double deviceRate, int blockSize)
{
    rate = deviceRate;
    for (auto& k : kw) k.prepare (rate.load());
    hopSize = std::max (1, (int) std::lround (rate.load() * 0.1));
    hopEnergy = 0.0; hopCount = 0; hopIndex = 0; hopsFilled = 0;
    maxBlock = std::max (4096, blockSize);
    const std::lock_guard<SpinLock> sl (previewLock);
    if (preview != nullptr) { preview->prepare (rate.load(), 2, maxBlock); preview->reset(); }
}

float Player::sampleAt (const float* data, int64 n, double pos) const
{
    // 4-point Hermite interpolation
    const int64 i = (int64) std::floor (pos);
    const float t = (float) (pos - (double) i);
    auto at = [&] (int64 k) { return k >= 0 && k < n ? data[k] : 0.0f; };
    const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
    const float c0 = y1, c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void Player::render (float* const* outputs, int numOutputs, int numSamples)
{
    for (int c = 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr)
            std::fill (outputs[c], outputs[c] + numSamples, 0.0f);

    auto* d = doc.load();
    int docChannels = 2;
    if (playing.load() && d != nullptr)
    {
        std::unique_lock<std::recursive_mutex> lock (d->audioLock, std::try_to_lock);
        if (lock.owns_lock())
        {
            const auto& audio = d->audio();
            const int64 n = audio.numFrames();
            docChannels = audio.numChannels();
            const double step = d->sampleRate() / rate.load();
            double pos = readPos.load();
            const int64 start = rangeStart.load();
            const int64 end = rangeEnd.load() >= 0 ? std::min (rangeEnd.load(), n) : n;
            const bool loop = looping.load();
            int i = 0;
            for (; i < numSamples; ++i)
            {
                if (pos >= (double) end)
                {
                    if (loop && end > start) pos = (double) start + (pos - (double) end);
                    else { playing = false; break; }
                }
                const int soloed = docChannels >= 2 ? solo.load() : -1;
                for (int c = 0; c < std::min (2, numOutputs); ++c)
                {
                    if (outputs[c] == nullptr) continue;
                    const int src = std::min (soloed >= 0 ? soloed : c, docChannels - 1);
                    outputs[c][i] = sampleAt (audio.readChannel (src), n, pos);
                }
                pos += step;
            }
            readPos = std::min (pos, (double) end);
        }
    }

    // the effect being previewed
    if (numOutputs >= 1 && outputs[0] != nullptr && ! previewBypass.load())
    {
        const std::unique_lock<SpinLock> sl (previewLock, std::try_to_lock);
        if (sl.owns_lock() && preview != nullptr && numSamples <= maxBlock)
        {
            float* chans[2] = { outputs[0], numOutputs > 1 && outputs[1] != nullptr ? outputs[1] : outputs[0] };
            Buffer view (chans, chans[1] == chans[0] ? 1 : 2, numSamples);
            processBlock (*preview, view);
        }
    }

    // meters on what goes out
    const int metered = std::min (2, numOutputs);
    meterChannels = std::min (2, docChannels);
    for (int c = 0; c < metered; ++c)
    {
        if (outputs[c] == nullptr) continue;
        float pk = 0.0f, sq = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float v = outputs[c][i];
            pk = std::max (pk, std::abs (v));
            sq += v * v;
        }
        if (pk > peakAcc[c].load()) peakAcc[c] = pk;
        sumSqAcc[c] = sumSqAcc[c].load() + sq;
    }
    countAcc = countAcc.load() + numSamples;
    // short-term loudness: K-weighted energy per 100 ms, 30 of them (mono files count once)
    for (int i = 0; i < numSamples; ++i)
    {
        double e = 0.0;
        for (int c = 0; c < std::min (metered, std::min (2, docChannels)); ++c)
        {
            if (outputs[c] == nullptr) continue;
            const float k = kw[c].process (outputs[c][i]);
            e += (double) k * k;
        }
        hopEnergy += e;
        if (++hopCount >= hopSize)
        {
            hops[(size_t) hopIndex] = hopEnergy / hopSize;
            hopIndex = (hopIndex + 1) % (int) hops.size();
            hopsFilled = std::min ((int) hops.size(), hopsFilled + 1);
            hopEnergy = 0.0; hopCount = 0;
            double sum = 0.0;
            for (int h = 0; h < hopsFilled; ++h) sum += hops[(size_t) h];
            const double ms = sum / (double) std::max (1, hopsFilled);
            shortTerm = ms > 1e-12 ? (float) (-0.691 + 10.0 * std::log10 (ms)) : -100.0f;
        }
    }
    // the spectrum's ring (mono mix)
    int w = ringWrite.load();
    for (int i = 0; i < numSamples; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < metered; ++c) if (outputs[c] != nullptr) v += outputs[c][i];
        ring[(size_t) w] = v / (float) std::max (1, metered);
        for (int c = 0; c < 2; ++c)
            channelRing[(size_t) c][(size_t) w] = c < metered && outputs[c] != nullptr ? outputs[c][i] : (outputs[0] != nullptr ? outputs[0][i] : 0.0f);
        w = (w + 1) % ringSize;
    }
    ringWrite = w;
}
} // namespace wuv
