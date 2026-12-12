#include <SamplePlay/RegionPlayer.h>
#include <SamplePlay/Sinc.h>
#include <algorithm>
#include <cmath>

namespace sampleplay
{
void RegionPlayer::prepare (double hostRate)
{
    if (hostRate > 0.0)
        host = hostRate;
    sinc::table();   // 1.21.0: made here, not on the audio thread
}

void RegionPlayer::setRecording (std::shared_ptr<const Recording> r)
{
    playing = false;
    lock.lock();
    frames = r != nullptr ? r->numFrames : 0;
    pending = std::move (r);
    hasPending = true;
    lock.unlock();
}

void RegionPlayer::releaseRetired()
{
    std::shared_ptr<const Recording> old;
    lock.lock();
    old = std::move (retired);
    lock.unlock();
}

void RegionPlayer::play (int fromFrame, int toFrame)
{
    const int n = frames.load();
    lock.lock();
    command.play = true;
    command.start = std::clamp (fromFrame, 0, n);
    command.end = std::clamp (toFrame, command.start, n);
    ++commandSeq;
    lock.unlock();
    pos = (double) std::clamp (fromFrame, 0, n);
    playing = true;
}

void RegionPlayer::stop()
{
    playing = false;
    lock.lock();
    command.play = false;
    ++commandSeq;
    lock.unlock();
}

void RegionPlayer::fadeOut (Voice& v)
{
    if (! v.on || (v.fadeLeft >= 0 && v.fadeLeft <= v.fadeLength))
        return;   // (already fading)
    v.fadeLength = std::max (1, (int) (0.010 * host.load()));
    v.fadeLeft = v.fadeLength;
}

void RegionPlayer::render (float* const* out, int numOut, int numFrames)
{
    if ((hasPending.load() || commandSeq.load() != seenSeq) && lock.tryLock())
    {
        if (hasPending.load())
        {
            retired = std::move (recording);   // freed later, off the audio thread
            recording = std::move (pending);
            hasPending = false;
            voices[0].on = voices[1].on = false;   // a new recording: what played is gone (as before: setRecording stops)
        }
        if (commandSeq.load() != seenSeq)
        {
            seenSeq = commandSeq.load();
            fadeOut (voices[current]);   // 1.20.0: the sounding one fades (it was cut off: a click)
            if (command.play)
            {
                current = 1 - current;
                voices[current] = Voice { true, command.start, command.end, (double) command.start, -1, 1 };
            }
        }
        lock.unlock();
    }
    if (recording == nullptr || recording->channels.empty() || numOut <= 0)
        return;
    for (int k = 0; k < 2; ++k)
        if (voices[k].on)
            renderVoice (voices[k], *recording, out, numOut, numFrames);
    const auto& v = voices[current];
    if (v.on && v.fadeLeft < 0)
        pos = v.pos;
    else if (commandSeq.load() == seenSeq)   // ended (or stopped), and nothing newer asked for
        playing = false;
}

void RegionPlayer::renderVoice (Voice& v, const Recording& r, float* const* out, int numOut, int numFrames)
{
    const int s = v.start, e = v.end, nch = (int) r.channels.size();
    const int fadeIn = std::max (1, (int) (0.001 * r.rate)), fadeOut = std::max (1, (int) (0.005 * r.rate));
    const double step = r.rate / host.load();
    const bool fold = numOut == 1 && nch >= 2;
    // 1.21.0: band-limited (Sinc.h) at another host rate (a lower host rate would otherwise fold the highs)
    auto readAt = [&] (const float* x, double p)
    {
        return sinc::read ([x] (int k) { return x[k]; }, s, e, p, step);
    };
    // 1.20.0: a voice let go (stopped or replaced) fades out over its last fadeLength output frames
    auto released = [&v]
    {
        if (v.fadeLeft < 0)
            return 1.0f;
        const float g = (float) v.fadeLeft / (float) v.fadeLength;
        --v.fadeLeft;
        return g;
    };
    double p = v.pos;
    int i = 0;
    if (std::abs (step - 1.0) < 1.0e-9)
    {
        // the recording's own rate: its frames as they are (Sample Cutter's preview since 0.5.0)
        int k = (int) p;
        for (; i < numFrames && k < e && v.fadeLeft != 0; ++i, ++k)
        {
            float g = released();
            if (k - s < fadeIn)
                g *= (float) (k - s) / (float) fadeIn;
            if (e - k < fadeOut)
                g *= (float) (e - k) / (float) fadeOut;
            for (int c = 0; c < numOut; ++c)
                out[c][i] += (fold ? 0.5f * (r.channels[0][k] + r.channels[1][k]) : r.channels[(size_t) std::min (c, nch - 1)][k]) * g;
        }
        p = k;
    }
    else
        for (; i < numFrames && p < e && v.fadeLeft != 0; ++i, p += step)
        {
            float g = released();
            if (p - s < fadeIn)
                g *= (float) ((p - s) / fadeIn);
            if (e - p < fadeOut)
                g *= (float) ((e - p) / fadeOut);
            for (int c = 0; c < numOut; ++c)
                out[c][i] += (fold ? 0.5f * (readAt (r.channels[0], p) + readAt (r.channels[1], p))
                                   : readAt (r.channels[(size_t) std::min (c, nch - 1)], p)) * g;
        }
    v.pos = p;
    if (p >= e || v.fadeLeft == 0)
        v.on = false;
}
} // namespace sampleplay
