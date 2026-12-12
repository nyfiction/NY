#include "AudioInputsMS/InputDetect.h"
#include "Text.h"
#include <cmath>

namespace audioinputs::ms
{
bool isAudioInterface (const std::string& name, const std::string& transport, int inputs)
{
    if (inputs <= 0)
        return false;
    const auto t = text::lower (transport);
    for (const char* no : { "built", "virtual", "bluetooth", "airplay", "continuity", "disp" })   // (disp: DisplayPort / HDMI)
        if (text::contains (t, no))
            return false;
    if (text::contains (t, "hdmi"))
        return false;
    const auto n = text::lower (name);
    // (0.50.2: webcams' microphones are USB too - the owner's "Insta360 Link 2C Pro" was taken for an interface)
    for (const char* no : { "display", "camera", "cam", "facetime", "iphone", "ipad", "airpods", "zoomaudio", "teams",
                            "blackhole", "loopback", "soundflower", "microphone", "insta360", "brio", "c920", "c922",
                            "c930", "obsbot", "elgato", "opal", "kiyo", "streamcam" })
        if (text::contains (n, no))
            return false;
    return true;
}

std::vector<int> skippedInputs (const std::string& device)
{
    if (device == "GoliathHD")   // the owner (2026-12-06): these carry playback all the time
        return { 31, 32, 64 };
    return {};
}

std::vector<int> ChannelDetector::Result::channelList() const
{
    if (channel < 0)
        return {};
    return stereo ? std::vector<int> { channel, channel + 1 } : std::vector<int> { channel };
}

void ChannelDetector::prepare (int channels, double rate)
{
    count = std::clamp (channels, 0, maxChannels);
    blockFrames = std::max (16, (int) std::lround (rate * blockSeconds));
    filled = 0;
    blocks = 0;
    heard = 0;
    for (auto& c : chans)
    {
        c.sum = 0.0;
        c.floorDb = 0.0f;
        c.started = false;
        c.skip = false;
        c.recentAt = c.recentCount = 0;
        c.level = -120.0f;
        c.score = 0.0f;
        c.rise = 0.0f;
        c.loud = -120.0f;
    }
}

void ChannelDetector::process (const float* const* in, int numChannels, int numFrames)
{
    const int n = std::min (numChannels, count);
    int done = 0;
    while (done < numFrames)
    {
        const int take = std::min (numFrames - done, blockFrames - filled);
        for (int c = 0; c < n; ++c)
            if (in[c] != nullptr)
            {
                double s = 0.0;
                for (int i = done; i < done + take; ++i)
                    s += (double) in[c][i] * in[c][i];
                chans[(size_t) c].sum += s;
            }
        filled += take;
        done += take;
        if (filled < blockFrames)
            break;
        // a block done: every channel's floor, score and level
        ++blocks;
        heard = blocks;
        for (int c = 0; c < n; ++c)
        {
            auto& ch = chans[(size_t) c];
            const float db = (float) (10.0 * std::log10 (ch.sum / blockFrames + 1.0e-14));
            ch.sum = 0.0;
            ch.level = db;
            if (blocks <= ignoreBlocks)   // the device starting: not even the floor
                continue;
            // 0.50.2: the last 0.5 s of levels (is it moving: plucks, strums, a voice - or steady: a hum, a drone?)
            ch.recent[(size_t) ch.recentAt] = db;
            ch.recentAt = (ch.recentAt + 1) % (int) ch.recent.size();
            ch.recentCount = std::min (ch.recentCount + 1, (int) ch.recent.size());
            float lo = db, hi = db;
            for (int k = 0; k < ch.recentCount; ++k)
            {
                lo = std::min (lo, ch.recent[(size_t) k]);
                hi = std::max (hi, ch.recent[(size_t) k]);
            }
            if (! ch.started)
            {
                ch.floorDb = db;
                ch.started = true;
            }
            else if (db < ch.floorDb)
                ch.floorDb = db;
            else
                ch.floorDb += 0.02f;   // 2 dB a second
            // hot: well over its floor (a sound out of quiet), or - when it was sounding from the start, with no quiet to
            // measure the floor in (0.50.2: plucks from the first moment never counted, the scan looped) - loud and moving
            const bool moving = ch.recentCount >= learnBlocks && hi - lo >= movingDb && db >= hi - movingDb;
            const bool hot = db > quietestDb && (db > ch.floorDb + hotOverFloorDb || (db >= loudEnoughDb && moving));
            ch.score = ch.score.load (std::memory_order_relaxed) * 0.98f + (hot ? 1.0f : 0.0f);
            if (hot)
                ch.rise = std::max (ch.rise.load (std::memory_order_relaxed) * 0.99f, db - ch.floorDb);
            // how loud it gets while it sounds: its hot blocks' level, held and falling 3 dB a second
            ch.loud = std::max (ch.loud.load (std::memory_order_relaxed) - 0.03f, hot ? db : -120.0f);
        }
        filled = 0;
    }
}

float ChannelDetector::levelDb (int c) const { return c >= 0 && c < count ? chans[(size_t) c].level.load() : -120.0f; }
void ChannelDetector::setSkipped (const std::vector<int>& channels)
{
    for (int c : channels)
        if (c >= 0 && c < maxChannels)
            chans[(size_t) c].skip = true;
}

int ChannelDetector::skippedChannels() const
{
    int n = 0;
    for (int c = 0; c < count; ++c)
        n += chans[(size_t) c].skip.load() ? 1 : 0;
    return n;
}

float ChannelDetector::score (int c) const { return c >= 0 && c < count ? chans[(size_t) c].score.load() : 0.0f; }

ChannelDetector::Result ChannelDetector::result() const
{
    // 0.50.0 (the owner: room mics on other inputs hear the same sound, "make sure the detection chooses a loud
    // signal and not just any weak signal"): of the inputs that clearly heard something, the LOUDEST (in dBFS), and
    // only when it is loud enough (-45 dBFS): the mic sung into or the bass amp, not the drum mics across the room
    Result r;
    r.loudDb = -120.0f;
    for (int c = 0; c < count; ++c)
    {
        const auto& ch = chans[(size_t) c];
        const float s = ch.score.load(), loud = ch.loud.load();
        if (! ch.skip.load() && s >= heardScore && loud >= loudEnoughDb && loud > r.loudDb)
        {
            r.channel = c;
            r.score = s;
            r.riseDb = ch.rise.load();
            r.loudDb = loud;
        }
    }
    if (r.channel < 0)
        return r;
    const int partner = r.channel ^ 1;   // inputs 1+2, 3+4... (0-based pairs 0+1, 2+3): as loud = a stereo source
    if (partner < count && ! chans[(size_t) partner].skip.load() && chans[(size_t) partner].score.load() >= heardScore
        && std::abs (chans[(size_t) partner].loud.load() - chans[(size_t) r.channel].loud.load()) <= pairWithinDb)
    {
        r.stereo = true;
        r.channel = std::min (r.channel, partner);
    }
    return r;
}
} // namespace audioinputs
