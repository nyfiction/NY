// Learn: Eeq listening to the sound and finding its resonances (ResonanceScan), without touching the audio thread's
// time or the panel's. No framework.
//
//   audio thread   push() hands each block (the input, before the EQ) to a lock-free tap while listening
//   worker thread  reads what is new in the tap every 50 ms and feeds the scanner; every half second it publishes the
//                  findings so far (for the panel) and decides whether it has learned enough: then it stops by itself
//                  (the owner, 2026-12-16: "stop on its own after it learned: a few seconds, or a few hits if it's a
//                  drum"); it also does the last analysis when listening ends, so the panel never waits for it
//   message thread start(), stop() (finish: returns at once; the worker makes the findings ready), cancel(), and
//                  takeReady() to apply them
//
// Nothing here allocates on the audio thread; the worker may (it is not the audio thread).
#pragma once

#include <EffectsCore/Analysis.h>
#include <ResonanceScan/Scan.h>
#include <EffectsCore/PopGuard.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace eeq
{
class Learner
{
public:
    // finishing: listening ended, the worker is making the last analysis (the panel shows it working)
    enum class Phase { idle, listening, finishing, ready };
    static constexpr double maxSeconds = 20.0;   // of sound: it stops by itself by then whatever it heard
    static constexpr double minSeconds = 2.0;    // stopping before this much sound cancels (nothing to go on)
    // when it has learned enough (checked every half second): its proposal has stayed the same for a while, and
    static constexpr int drumHits = 6;           //   a drum: this many clean hits (or twice as many: done anyway)
    static constexpr double drumSeconds = 3.0;   //     and this much sound
    static constexpr double drumMaxSeconds = 12.0;   // a drum: done by then (its mic hears others' hits), if it has
    static constexpr int drumRingHits = 3;           //   this many clean hits (rings are measured on them; else on to maxSeconds)
    static constexpr double otherSeconds = 8.0;  //   anything else: this much sound
    static constexpr double steadySeconds = 1.5; //   the proposal unchanged this long

    Learner();
    ~Learner();
    void prepare (double sampleRate);            // not the audio thread
    double sampleRate() const { return rate; }

    // audio thread: one block (right may be nullptr)
    void push (const float* left, const float* right, int frames) noexcept
    {
        if (listening.load (std::memory_order_relaxed)) tap.push (left, right, frames);
    }
    bool isListening() const noexcept { return listening.load (std::memory_order_relaxed); }

    // message thread
    void start (const rs::Settings&);
    void stop();      // finish listening: the findings become ready soon (or, under minSeconds, it cancels)
    void cancel();    // forget it
    Phase phase() const noexcept { return currentPhase.load(); }
    bool stoppedByItself() const noexcept { return byItself.load(); }
    bool tooShort() const noexcept { return wasTooShort.load(); }   // the last Learn ended with too little sound
    double secondsHeard() const noexcept { return heard.load (std::memory_order_relaxed); }
    int hitsHeard() const noexcept { return hits.load (std::memory_order_relaxed); }
    std::vector<rs::Finding> latest() const;               // what it has found so far
    rs::Recognition recognised() const;                    // what the sound is (General: recognised; else as set)
    bool takeReady (std::vector<rs::Finding>& findings);   // once, when ready: the result to apply
    double releaseMs() const;                              // (0.5.0) and the release it proposes with it (ms)
    // (0.8.0) on Voice: the B / P pops it heard (EffectsCore's Pop Guard, listening as POPS 50% would); this many or
    // more and LEARN turns POPS on
    int popsHeard() const noexcept { return popCount.load (std::memory_order_relaxed); }
    static constexpr int popsForFix = 3;

    // tests: the worker's steps run here, on the caller's thread, instead of on a thread of its own
    bool threadless = false;
    void workForTests();

private:
    fx::SampleTap tap;
    double rate = 48000.0;
    std::atomic<bool> listening { false }, quit { false }, byItself { false }, wasTooShort { false };
    std::atomic<Phase> currentPhase { Phase::idle };
    std::atomic<double> heard { 0.0 };
    std::atomic<int> hits { 0 }, popCount { 0 };
    std::unique_ptr<fx::Effect> popEar;   // (0.8.0) the worker's: counts pops on Voice (nullptr otherwise)
    std::thread worker;
    rs::Scanner scanner;
    rs::Settings asked;
    std::uint64_t consumed = 0;
    std::vector<float> chunk;
    mutable std::mutex lock;          // the findings (worker <-> message thread; never the audio thread)
    std::vector<rs::Finding> found;
    rs::Recognition recognition;
    double proposedRelease = rs::Scanner::releaseDefaultMs;
    double lastPublished = 0.0, steadySince = 0.0;
    void step();                      // read what is new, analyse, publish, decide whether that is enough
    bool learnedEnough (const std::vector<rs::Finding>& now, const rs::Recognition&);
    void finish();
    void countPops (int count);   // (0.8.0) the chunk just scanned, through the pop ear
    void join();
};
} // namespace eeq
