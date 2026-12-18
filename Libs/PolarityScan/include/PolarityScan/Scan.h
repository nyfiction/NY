#pragma once
// PolarityScan: which tracks of a multi-mic recording (a drum kit's kick, snare, toms, overheads...) to turn upside
// down so they add up in the low end instead of cancelling. Pure analysis: no threads, no files, no allocation after
// start(); fed with the tracks' samples lined up in time (the caller's job), it proposes, per track:
//   - Normal or Inverted, as the mix sums them (lag 0), the reference track kept as it is;
//   - for a stereo track whose left and right are clearly opposite, which ONE side to flip;
//   - how sure it is, and whether the track had enough signal at all.
//
// How: each track is band-limited to the drums' body (about 50-800 Hz), the frames where the kit hits (any track's own
// level jumps) are weighted up (they hold the direct sound; the ring and the room between hits hold less of it), and
// the covariance of every pair is gathered. Every track is then brought to the same level (1.1.0, the owner: a quiet
// track at Ox's input may be turned up later at the fader, so it gets an equal say; nothing anyone hears changes), and
// the signs that make the band's sum loudest (s'Cs) are found by trying them all (up to 16 tracks), else by improving
// one track at a time. A track's confidence is how strongly it correlates with the sum of the others as chosen.
// 1.3.0, the owner's "two levels of listening", with a reference: level 1 learns, range by range, how much of each
// track is the same sound as the reference (its coherence: drums both mics hear, not spill or the drum's own ring);
// level 2 finds the track's own time offset from the attacks where they share sound (cross-correlation weighted by
// that, phase transform), then its polarity there: in the attacks, and in the low end once lined up. That is the mic's
// real polarity, free of its distance and of spill; the level-0 covariance above still gives the level, the stereo
// one-side check and the low-end figure. Running summaries (short-time spectra every 21 ms): no recording kept.
// 1.4.0: every stereo track's own sides are judged by the same two levels (the reference's too, which may get a one-side
// flip of its own), and PairWatch does that for a single stereo track, live.
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace ps
{
enum class Side { both, left, right };   // which side an inversion flips (left / right: a stereo track's one side)
// (1.3.0) why a track got no sure answer
enum class Reason { none, noSignal, littleShared, disagree };

struct TrackResult
{
    bool hasSignal = false;     // enough of it in the band, while the kit played
    bool invert = false;        // the proposal (false when not sure)
    Side side = Side::both;
    float confidence = 0.0f;    // 0..1: its correlation with the rest of the kit as proposed
    bool sure = false;          // confidence at or above Settings::sureAt (else: leave it Normal, ask the user to look)
    float lowGainDb = 0.0f;     // how much louder the kit's low end is with the proposal than with this track not
                                // flipped (1.1.0: with every track at the same level)
    float leftRight = 0.0f;     // a stereo track's own left-right correlation in the band (-1..1)
    float levelDb = -200.0f;    // its level in the band while it sounds (dBFS RMS)
    bool quiet = false;         // below Settings::quietBelowDb: decided all the same (tracks are level-matched)
    // (1.2.0, a readout only: nothing is decided from it) how far the track sits in time from the reference: the shift
    // within +-Settings::maxOffsetMs where the two line up best in the band; + later than the reference, - earlier.
    // offsetKnown when they line up clearly enough there (|offsetCorrelation| at or above Settings::sureAt)
    bool offsetKnown = false;
    float offsetMs = 0.0f;
    float offsetCorrelation = 0.0f;   // their correlation at that shift (negative: lined up, but upside down)
    // (1.3.0) the two levels: how much of the track is the same sound as the reference (0..1) in the attacks and in
    // the low end, the polarity each says at the track's own offset (+ the same way up), and why it isn't sure
    float sharedAttack = 0.0f, sharedLow = 0.0f;
    float attackPolarity = 0.0f, lowPolarity = 0.0f;
    Reason reason = Reason::none;
    // (1.4.0, the owner) a stereo track's two sides against each other, the reference's too, by the same two levels
    // (their own time offset first: a spaced pair hears each drum at different times): sidesKnown when they share
    // enough sound to tell, sidesOpposite when one is clearly upside down against the other (then exactly one side
    // flips: `side` says which). For the reference that is its whole proposal: its side that disagrees with most of
    // the other tracks (else the right) flips, the rest stays as it is.
    bool sidesKnown = false, sidesOpposite = false;
    float sidesConfidence = 0.0f, sidesOffsetMs = 0.0f;   // (+: the right side later than the left)
    // (1.5.0, the owner: a tom mic that is mostly other drums' spill) the track's OWN hits heard: moments it suddenly gets
    // much louder against the reference than it usually is (its drum struck, not another one leaking in). With
    // Settings::ownHitsNeeded of them its polarity is judged from those moments alone (fromOwnHits), else from
    // everything it heard, as before (spill included: the mic's wiring shows in spill too, but a mic's rear pickup and
    // another drum's distance can point the other way)
    int ownHits = 0;
    bool fromOwnHits = false;
};

struct Settings
{
    float lowHz = 50.0f, highHz = 800.0f;   // the band listened to
    float sureAt = 0.2f;                    // confidence needed to propose an inversion
    float splitBelow = -0.5f;               // a stereo track's L-R correlation below which one side is flipped
    float minSeconds = 1.0f;                // signal needed (in hit frames, or failing that, frames with sound)
    float quietBelowDb = -50.0f;            // a track this quiet in the band is marked quiet (1.1.0)
    float maxOffsetMs = 12.0f;              // the time offsets looked at (1.2.0)
    // (1.3.0) the two levels: the attacks' range (timing) and the low end's (polarity), and how little shared sound
    // still counts
    float attackLowHz = 400.0f, attackHighHz = 5000.0f;
    float bodyLowHz = 40.0f, bodyHighHz = 400.0f;
    float littleShared = 0.06f;
    // (1.5.0) a track's own hit: its level against the reference's jumps this far above its usual (its floor), and
    // lasts while it stays within ownHoldDb of that; this many decide the track's polarity by themselves
    float ownAboveDb = 10.0f, ownHoldDb = 6.0f, ownDropDb = 4.0f, ownMaxSeconds = 0.3f;
    int ownHitsNeeded = 4;
};

// (1.4.0, the owner) one stereo track on its own, live: whether its two sides are upside down against each other. Fed
// continuously (no reference, no other track); it remembers about `memorySeconds` of sound (silence changes nothing).
// Not for the audio thread (an FFT every 21 ms), but nothing allocates after start().
class PairWatch
{
public:
    struct Verdict
    {
        bool known = false;        // enough shared sound heard to tell either way
        bool opposite = false;     // known, and one side is upside down against the other
        bool same = false;         // known, and both sides are the same way up
        float confidence = 0.0f;   // 0..1
        float offsetMs = 0.0f;     // the right side's delay against the left
        float seconds = 0.0f;      // sound heard so far (capped)
    };
    void start (double sampleRate, Settings settings = {}, float memorySeconds = 8.0f);
    void reset();                  // forget what it heard
    void feed (const float* left, const float* right, int numFrames);
    Verdict verdict();
    float minSeconds = 3.0f;       // sound needed before any verdict
private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};

class Scan
{
public:
    // stereo[i]: track i has two channels; reference: the track kept as it is (-1: none)
    void start (double sampleRate, const std::vector<bool>& stereo, int reference, Settings settings = {});
    // The next numFrames of every track, lined up in time; right[i] is ignored (may be null) for a mono track.
    // A track not heard for this stretch: left[i] null (it is skipped there, the others still count).
    void feed (const float* const* left, const float* const* right, int numFrames);
    int tracks() const noexcept { return (int) stereo.size(); }
    float secondsHeard (int track) const noexcept;   // usable signal so far (hit frames)
    float secondsWithSound (int track) const noexcept;   // how long the track had sound in the band at all
    std::vector<TrackResult> result() const;

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; double run (double x) noexcept; };
    Settings set;
    double rate = 48000.0;
    int ref = -1, frame = 256, decimate = 4, phase = 0, inFrame = 0;
    std::vector<bool> stereo;
    std::vector<int> firstSignal;            // track -> its first signal (L, then R for stereo)
    int signals = 0;
    std::vector<Biquad> hp1, hp2, lp1, lp2;  // per signal
    std::vector<double> x;                   // the current sample of each signal (filtered)
    std::vector<double> frameCov, hitCov, allCov;   // signals x signals
    std::vector<double> frameEnergy;         // per signal, this frame
    std::vector<double> hitSeconds, allSeconds;     // per signal
    std::vector<char> heardFrame;            // per signal: fed throughout this frame
    std::vector<double> slowLevel;           // per track: its recent level (a hit: its own level jumps)
    std::vector<double> trackFrame;          // per track, this frame
    // (1.2.0) time offsets: each track's band (its sides summed) against the reference's, at every shift within
    // +-lags decimated samples; a ring of recent samples per track; frame sums added in on frames with sound
    int lags = 0, ringAt = 0;
    static constexpr int ringSize = 1024;
    std::vector<double> ring;                // tracks x ringSize
    std::vector<double> frameXc, hitXc, allXc;   // tracks x (2 lags + 1)
    std::vector<double> frameXe, allXe, hitXe;   // per track: its own energy over the same samples (and the reference's)
    double frameRe = 0.0, allRe = 0.0, hitRe = 0.0;
    // (1.3.0) the two levels: every signal low-passed and taken down to about 12 kHz, its last fftSize samples kept;
    // every hop, its spectrum; summed per track against the reference's (weighted up where either hits)
    static constexpr int fftSize = 1024, hop = 256;
    struct Spectral;
    std::shared_ptr<Spectral> sp;
    void spectralStep();
    double frameSeconds() const noexcept { return frame / rate; }
    void endFrame();
};
} // namespace ps
