#include "HeardTime/HeardTime.h"
#include <cmath>
#include <cstdio>

int main()
{
    int failed = 0, checks = 0;
    auto check = [&] (bool ok, const char* what) { ++checks; if (! ok) { ++failed; std::printf ("FAILED: %s\n", what); } };
    const ny::OutputDevice device { 512 / 48000.0, 5 / 48000.0 };
    const double measured = 0.054;   // Logic, 2026-12-20 (read to about 1 ms)
    const double s = ny::heardAfterSeconds (1024, 48000, device, true);
    check (std::abs (s - measured) < 0.0015, "as measured: blocks of 1024, a device buffer of 512");
    check (std::abs (ny::heardAfterSeconds (512, 48000, device, false) - 517 / 48000.0) < 1.0e-9, "a block per device buffer");
    check (ny::heardAfterSeconds (0, 48000, device, true) == 0.0, "nothing rendered yet");
    check (ny::ticksToWait (s, 1024 / 48000.0, 1 / 30.0) == 1, "one 30 Hz tick");
    check (ny::ticksToWait (s, 1024 / 48000.0, 1 / 60.0) == 2, "two 60 Hz ticks");
    check (ny::ticksToWait (0.005, 128 / 48000.0, 1 / 30.0) == 0, "small buffers: at once");
    ny::HeardDelay<int> delay;
    check (delay.push (1, 2) == 1 && delay.push (2, 2) == 1 && delay.push (3, 2) == 1 && delay.push (4, 2) == 2, "two ticks late");
    check (delay.push (5, 0) == 5 && delay.push (6, 1) == 5, "the wait may change");
    ny::HeardClock clock;
    check (clock.ticksToWait (48000, 1 / 30.0) == 0, "no sound yet: no wait");
    clock.rendered (256);
    clock.rendered (48000);
    clock.rendered (100);
    check (clock.ticksToWait (48000, 1 / 30.0) > 20, "the largest block counts");
    const auto d = ny::outputDevice();
    std::printf ("this machine: device buffer %.1f ms, latency %.1f ms\n%d checks, %d failed\n",
                 1000 * d.bufferSeconds, 1000 * d.latencySeconds, checks, failed);
    return failed;
}
