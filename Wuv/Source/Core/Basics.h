#pragma once
// Small building blocks Wuv's core uses (0.40.0: in place of the framework's): a seeded random source, a spin lock for
// a short critical section the audio thread may only try, and a symmetric Hann window.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace wuv
{
// xorshift32, seeded: the same seed gives the same numbers (generated noise, dither)
class Random
{
public:
    explicit Random (std::uint64_t seed = 1) : state ((std::uint32_t) (seed ^ (seed >> 32)) | 1u) {}
    std::uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
    float nextFloat() { return (float) (next() >> 8) / 16777216.0f; }   // 0 .. < 1
    double nextDouble() { return (double) next() / 4294967296.0; }      // 0 .. < 1
private:
    std::uint32_t state;
};

// A spin lock: lock() / try_lock() / unlock(), so std::lock_guard and std::unique_lock (std::try_to_lock) work with it
class SpinLock
{
public:
    void lock() noexcept { while (flag.test_and_set (std::memory_order_acquire)) {} }
    bool try_lock() noexcept { return ! flag.test_and_set (std::memory_order_acquire); }
    void unlock() noexcept { flag.clear (std::memory_order_release); }
private:
    std::atomic_flag flag = ATOMIC_FLAG_INIT;
};

// Hann window over n points, symmetric (first and last 0)
inline std::vector<float> hannSymmetric (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / (n - 1)));
    return w;
}
} // namespace wuv
