// Pop Guard (1.12.0): see include/EffectsCore/PopGuard.h for what it is and how it decides.
#include "EffectsCore/PopGuard.h"
#include "EffectsCore/Dsp.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace fx
{
namespace
{
using namespace pops;

constexpr int step = 16;                 // samples between decisions (a third of a millisecond)
constexpr double onsetDb = 9.0;          // a burst starts by jumping this far over the low part's recent level
constexpr double startOverDb = 3.0;      //   and standing this far over the margin
constexpr double floorPower = 1e-5;      // and louder than -50 dBFS down there (quieter thumps go unheard)
constexpr double subHz = 60.0;           // a blast of air reaches under any voice's lowest note
constexpr double blastShareDb = -6.0;    // a blast: under subHz at least a quarter of the low part (a voice's: ~1/100)
constexpr double blastEndDb = -10.0;     //   and it is over when that share falls under a tenth
constexpr double armSeconds = 0.06;      // after such a jump, this long to grow loud enough:
constexpr double nearVoiceDb = -12.0;    //   no further under the voice now than this,
constexpr double underSingerDb = -24.0;  //   or than the singer's loudest of late (a pop in a pause)
constexpr double maxBurstSeconds = 0.15;   // (a pop lasts 20-100 ms)
constexpr double tiny = 1e-12;

// a second-order section in double precision (a low cut-off at a high rate stays exact)
struct Section
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
    void set (const Biquad& c) { b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2; }
    void clear() { s1 = s2 = 0; }
    double run (double x)
    {
        const double y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }
};

// two Butterworth halves: a fourth-order low-pass whose -6 dB point is the frequency
struct LowPass4
{
    Section a, b;
    void design (double rate, double hz) { a.set (Biquad::lowPass (rate, hz)); b.set (Biquad::lowPass (rate, hz)); }
    void clear() { a.clear(); b.clear(); }
    double run (double x) { return b.run (a.run (x)); }
};

// the cut: two low shelves (Robert Bristow-Johnson's, slope 1: no bump anywhere), each half of it, turning over at
// the frequency; at 0 dB each is exactly nothing, and while no burst is cut they are not run at all
struct Shelves
{
    Section a, b;
    void design (double rate, double hz, double cutDb)
    {
        const auto c = Biquad::lowShelf (rate, hz, 1.0 / std::sqrt (2.0), std::pow (10.0, -cutDb / 40.0));
        a.set (c); b.set (c);
    }
    void clear() { a.clear(); b.clear(); }
    double run (double x) { return b.run (a.run (x)); }
};

double coefficient (double seconds, double rate) { return std::exp (-1.0 / (seconds * rate)); }

class PopGuard final : public Effect, public PopView
{
public:
    PopGuard() : Effect ("Pop Guard", { { "Amount", "%", 0, 100, 50, 0, {}, 0 },
                                         { "Frequency", "Hz", 60, 300, 150, 0, {}, 0 } }) {}

    void prepare (double sampleRate, int channels, int) override
    {
        rate = sampleRate;
        cut.assign ((size_t) std::max (1, channels), {});
        fastUp = coefficient (0.001, rate);
        fastDown = coefficient (0.030, rate);
        midDown = coefficient (0.008, rate);   // (the voice's level lets go fast: a pop often follows a word's end)
        slow = coefficient (0.250, rate);   // (the recent level: a voiced B swells over ~50 ms)
        singerDown = coefficient (1.5, rate);
        cutUp = coefficient (0.001, rate / step);
        cutDown = coefficient (0.015, rate / step);
        // (fourth order under 300 Hz: a low voice's own loud fundamental must not leak into "the voice")
        mid[0].set (Biquad::highPass (rate, 300.0));
        mid[1].set (Biquad::highPass (rate, 300.0));
        mid[2].set (Biquad::lowPass (rate, 3000.0));
        subWatch.design (rate, subHz);
        designedHz = -1;
        reset();
    }

    void reset() override
    {
        for (auto& s : cut) s.clear();
        lowWatch.clear();
        subWatch.clear();
        for (auto& m : mid) m.clear();
        lowFast = lowSlow = midFast = subFast = subSlow = singer = 0;
        inBurst = blast = false;
        armedSamples = boomArmed = -1;
        burstSamples = 0;
        cutDb = 0;
        counter = 0;
        shelving = running = false;
        nowDb.store (0.0f, std::memory_order_relaxed);
        pops.store (0, std::memory_order_relaxed);
    }

    void process (Buffer& block) override
    {
        const int n = block.numFrames(), chans = std::min (block.numChannels(), (int) cut.size());
        if (n <= 0 || chans <= 0) return;
        const double a = get (amount) / 100.0;
        if (a <= 0.0 && cutDb <= 0.0)
        {
            if (running) reset();   // (off: the input as it is; it starts afresh when turned on)
            return;
        }
        running = true;
        const double hz = std::min ((double) get (frequency), rate * 0.45);
        if (hz != designedHz)
        {
            lowWatch.design (rate, hz);
            designedHz = hz;
        }
        const double margin = 16.0 - 12.0 * a, deepest = a > 0.0 ? 6.0 + 24.0 * a : 0.0;
        const double maxBurst = maxBurstSeconds * rate;
        float* ch[2] = { block.writeChannel (0), chans > 1 ? block.writeChannel (1) : nullptr };
        for (int i = 0; i < n; ++i)
        {
            // the detector hears the channels together
            double m = 0;
            for (int c = 0; c < chans; ++c) m += (c < 2 ? ch[c][i] : block.writeChannel (c)[i]);
            m /= chans;
            const double lo = lowWatch.run (m), md = mid[2].run (mid[1].run (mid[0].run (m))), sb = subWatch.run (m);
            const double pl = lo * lo, pm = md * md, ps = sb * sb;
            subFast = ps + (ps > subFast ? fastUp : fastDown) * (subFast - ps);
            subSlow = ps + slow * (subSlow - ps);
            lowFast = pl + (pl > lowFast ? fastUp : fastDown) * (lowFast - pl);
            midFast = pm + (pm > midFast ? fastUp : midDown) * (midFast - pm);
            singer = midFast > singer ? midFast : midFast + singerDown * (singer - midFast);
            lowSlow = pl + slow * (lowSlow - pl);
            if (++counter >= step)
            {
                counter = 0;
                decide (a, margin, deepest, maxBurst);
                if (cutDb > 0.0)
                {
                    for (auto& c : cut) c.design (rate, hz, cutDb);
                    shelving = true;
                }
                else if (shelving)   // (back to nothing: the input as it is from here)
                {
                    for (auto& c : cut) c.clear();
                    shelving = false;
                }
            }
            if (shelving)
                for (int c = 0; c < chans; ++c)
                {
                    float* d = c < 2 ? ch[c] : block.writeChannel (c);
                    d[i] = (float) cut[(size_t) c].run (d[i]);
                }
        }
    }

    float reductionDb() const override { return nowDb.load (std::memory_order_relaxed); }
    int popsHeard() const override { return pops.load (std::memory_order_relaxed); }

private:
    double rate = 48000, designedHz = -1;
    std::vector<Shelves> cut;      // each channel's
    LowPass4 lowWatch, subWatch;   // the detector's (the channels together): the low part, and under subHz
    Section mid[3];
    double fastUp = 0, fastDown = 0, midDown = 0, slow = 0, singerDown = 0, singer = 0, armedSamples = -1, boomArmed = -1, cutUp = 0, cutDown = 0;
    double lowFast = 0, lowSlow = 0, midFast = 0, subFast = 0, subSlow = 0, cutDb = 0;
    bool inBurst = false, blast = false, running = false, shelving = false;   // blast: a burst of air (else a booming low)
    double burstSamples = 0;
    int counter = 0;
    std::atomic<float> nowDb { 0.0f };
    std::atomic<int> pops { 0 };

    // two kinds of burst, each starting suddenly (its level jumps onsetDb over its own recent level):
    //  - a blast of air (a P, or a B with air in it): sound under subHz, where no voice reaches, a good share of the
    //    low part; the low part comes down by the whole depth while it lasts
    //  - a booming low (a B sung with the lips on the microphone): the low part far over the voice; it comes down to
    //    the margin over the voice
    void decide (double a, double margin, double deepest, double maxBurst)
    {
        auto db = [] (double p, double q) { return 10.0 * std::log10 ((p + tiny) / (q + tiny)); };
        const double over = db (lowFast, midFast), jump = db (lowFast, lowSlow);
        const double subShare = db (subFast, lowFast), subJump = db (subFast, subSlow);
        if (! inBurst && a > 0.0)
        {
            // a blast: a sudden jump under subHz arms it; it starts once it is loud enough next to the voice (faint
            // rumble jumps too)
            if (subJump >= onsetDb && subShare >= blastShareDb) armedSamples = 0;
            else if (armedSamples >= 0 && (armedSamples += step) > armSeconds * rate) armedSamples = -1;
            const double needed = std::max ({ floorPower, midFast * std::pow (10.0, nearVoiceDb / 10.0), singer * std::pow (10.0, underSingerDb / 10.0) });
            const bool air = armedSamples >= 0 && subShare >= blastShareDb && subFast >= needed;
            // a booming low: a sudden jump of the low part arms it; it starts once the low part stands far over the voice
            if (jump >= onsetDb) boomArmed = 0;
            else if (boomArmed >= 0 && (boomArmed += step) > armSeconds * rate) boomArmed = -1;
            const bool boom = boomArmed >= 0 && over >= margin + startOverDb && lowFast >= floorPower
                              && lowFast >= singer * std::pow (10.0, underSingerDb / 10.0);
            if (air || boom)
            {
                inBurst = true;
                blast = air;
                armedSamples = boomArmed = -1;
                burstSamples = 0;
                pops.fetch_add (1, std::memory_order_relaxed);
            }
        }
        else if (inBurst)
        {
            burstSamples += step;
            const bool goesOn = blast ? subShare >= blastEndDb && subFast >= floorPower * 0.1 : over >= margin;
            if (! goesOn || burstSamples > maxBurst || a <= 0.0) inBurst = false;
        }
        const double target = ! inBurst ? 0.0 : blast ? deepest : std::clamp (over - margin, 0.0, deepest);
        cutDb = target + (target > cutDb ? cutUp : cutDown) * (cutDb - target);
        if (cutDb < 0.05 && target <= 0.0) cutDb = 0.0;
        nowDb.store ((float) cutDb, std::memory_order_relaxed);
    }
};
} // namespace

std::unique_ptr<Effect> createPopGuard() { return std::make_unique<PopGuard>(); }
} // namespace fx
