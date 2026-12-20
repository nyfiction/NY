#include "HeardTime/HeardTime.h"
#include <cmath>
#include <cstdio>

namespace
{
struct Reading
{
    int id = 0;
    float peak = 0.0f;
    void absorb (const Reading& before) { peak = std::max (peak, before.peak); }
};
} // namespace

int main()
{
    int failed = 0, checks = 0;
    auto check = [&] (bool ok, const char* what) { ++checks; if (! ok) { ++failed; std::printf ("FAILED: %s\n", what); } };
    auto near = [] (double a, double b, double within) { return std::abs (a - b) <= within; };
    const ny::OutputDevice device { 512 / 48000.0, 5 / 48000.0 };
    // as measured in Logic, 2026-12-20 (blocks of 1024, a device buffer of 512)
    check (near (ny::heardAfterSeconds (1024, 48000, device, true), 0.054, 0.0015), "54 ms, no slow plug-ins, the host silent");
    check (near (ny::heardAfterSeconds (1024, 48000, device, true, 0.0110833), 0.054, 0.0015), "54 ms, the host says 11");
    check (near (ny::heardAfterSeconds (1024, 48000, device, true, 0.3016042), 0.3525, 0.010), "352 ms, the host says 302");
    check (near (ny::heardAfterSeconds (512, 48000, device, false), 517 / 48000.0, 1.0e-9), "a block per device buffer");
    check (ny::heardAfterSeconds (0, 48000, device, true) == 0.0, "nothing rendered yet");
    check (ny::secondsToWait (0.005, 128 / 48000.0, 1 / 30.0) == 0.0, "small buffers: at once");
    ny::HeardClock clock;
    check (clock.secondsToWait (48000, 1 / 30.0) == 0.0, "no sound yet: no wait");
    clock.rendered (256);
    clock.rendered (48000);
    clock.rendered (100);
    const double before = clock.secondsToWait (48000, 1 / 30.0);
    clock.hostSays (0.5);
    check (before > 0.9 && clock.secondsToWait (48000, 1 / 30.0) > 1.4, "the largest block counts; the host's figure at once");
    {   // VST3 (1.2.0): a host's figure in samples counts as the seconds do; none (0) leaves the wait as without it
        ny::HeardClock a, b;
        a.rendered (512);
        b.rendered (512);
        const double without = a.secondsToWait (48000, 1 / 30.0);
        a.hostSaysSamples (0);
        check (a.secondsToWait (48000, 1 / 30.0) == without, "VST3: 0 samples = unknown, as before");
        b.hostSaysSamples (48000 * 0.3);
        check (near (b.secondsToWait (48000, 1 / 30.0), ny::secondsToWait (0.3, 512 / 48000.0, 1 / 30.0), 1.0e-9), "VST3: 300 ms in samples");
    }

    using namespace std::chrono_literals;
    const ny::HeardDelay<Reading>::Time t0 {};
    {
        ny::HeardDelay<Reading> delay;   // 100 ms at 30 Hz
        bool right = true;
        for (int i = 0; i < 30; ++i) right = right && delay.push ({ i, 0.0f }, 0.1, t0 + i * 33ms).id == std::max (0, i - 3);
        check (right, "three ticks late");
    }
    {
        ny::HeardDelay<Reading> delay;   // a timer that stalls: the skipped reading's peak shows in the next
        delay.push ({ 0, 0.1f }, 0.05, t0);
        delay.push ({ 1, 0.9f }, 0.05, t0 + 33ms);
        delay.push ({ 2, 0.2f }, 0.05, t0 + 66ms);
        const auto shown = delay.push ({ 3, 0.0f }, 0.05, t0 + 166ms);
        check (shown.id == 2 && shown.peak == 0.9f, "a stalled timer loses no peak");
    }
    {
        ny::HeardDelay<Reading> delay;
        check (delay.push ({ 1, 0.0f }, 0.0, t0).id == 1 && delay.push ({ 2, 0.0f }, 0.0, t0 + 1us).id == 2, "no wait: the newest");
    }
    {   // 1.0.0's way, unchanged
        const double s = ny::heardAfterSeconds (1024, 48000, device, true);
        check (ny::ticksToWait (s, 1024 / 48000.0, 1 / 30.0) == 1 && ny::ticksToWait (s, 1024 / 48000.0, 1 / 60.0) == 2, "1.0.0: ticks");
        ny::HeardDelay<int> delay;
        check (delay.push (1, 2) == 1 && delay.push (2, 2) == 1 && delay.push (3, 2) == 1 && delay.push (4, 2) == 2 && delay.push (5, 0) == 5
                   && delay.push (6, 1) == 5, "1.0.0: two ticks late");
    }
    const auto d = ny::outputDevice();
    std::printf ("this machine: device buffer %.1f ms, latency %.1f ms\n%d checks, %d failed\n",
                 1000 * d.bufferSeconds, 1000 * d.latencySeconds, checks, failed);
    return failed;
}
