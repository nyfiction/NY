// Generated sources for the tests and the window's snapshots: a test pattern (colour bars, a moving white bar and a
// frame counter in binary along the bottom), a still picture from a file (the guide's sample pictures) and a test tone
// (a sine at -12 dBFS, written in real time).
#include "Capture.h"
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#include <atomic>
#include <cstring>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace wuvi::testsources
{
namespace
{
// A clap as a camera sees it (tests): a white bar (an eighth of the width) on grey, moving fast from the right to the
// middle in 0.15 s and stopping there at each whole second (the "clap": its leading, left edge reaches the middle then,
// so the middle turns white at that moment), resting 0.35 s, then going back slowly (0.5 s). `seen`: the moment shown.
void drawClap (std::uint8_t* base, size_t row, int w, int h, double seen)
{
    const double p = std::fmod (seen, 1.0);
    const double bw = w / 8.0, centre = w / 2.0, from = (double) w;
    double x;
    if (p >= 0.85) x = from + (p - 0.85) / 0.15 * (centre - from);
    else if (p < 0.35) x = centre;
    else x = centre + (p - 0.35) / 0.5 * (from - centre);
    for (int y = 0; y < h; ++y)
    {
        auto* r = base + (size_t) y * row;
        for (int px = 0; px < w; ++px)
        {
            const std::uint8_t v = (px >= x && px < x + bw) ? 255 : 30;
            r[px * 4] = r[px * 4 + 1] = r[px * 4 + 2] = v;
            r[px * 4 + 3] = 255;
        }
    }
}
} // namespace

namespace
{
class Pattern : public VideoCapture
{
public:
    explicit Pattern (const std::string& device)
    {
        if (device.rfind ("picture:", 0) == 0)
        {
            // picture:<screen|camera>|<file>: the file's picture, still, at its own size
            const auto bar = device.find ('|');
            loadPicture (bar == std::string::npos ? std::string() : device.substr (bar + 1));
        }
        else if (device.rfind ("flash", 0) == 0 || device.rfind ("lag", 0) == 0 || device.rfind ("grey", 0) == 0)
        {
            // (grey:<ms>: as flash, but always one orange: Disco's moves are all that change it)
            grey = device.rfind ("grey", 0) == 0;
            // flash:<ms> a camera `ms` late that stamps its frames right; lag:<ms> one that stamps them on arrival
            flash = true;
            stampedLate = device.rfind ("lag", 0) == 0;
            const auto colon = device.find (':');
            late = colon != std::string::npos ? std::atof (device.c_str() + colon + 1) / 1000.0 : 0.0;
            w = 320; h = 180;
        }
        else if (const auto x = device.find ('x'); x != std::string::npos)
        {
            w = std::max (16, std::atoi (device.substr (0, x).c_str()));
            h = std::max (16, std::atoi (device.substr (x + 1).c_str()));
        }
        start = std::chrono::steady_clock::now();
        NSDictionary* attrs = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                 (id) kCVPixelBufferWidthKey: @(w), (id) kCVPixelBufferHeightKey: @(h),
                                 (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };
        CVPixelBufferPoolCreate (nullptr, nullptr, (__bridge CFDictionaryRef) attrs, &pool);
    }
    ~Pattern() override { if (pool != nullptr) CVPixelBufferPoolRelease (pool); }

    Frame latest() override
    {
        CVPixelBufferRef pb = nullptr;
        if (pool == nullptr || CVPixelBufferPoolCreatePixelBuffer (nullptr, pool, &pb) != kCVReturnSuccess) return {};
        const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        const auto n = (std::uint32_t) (t * 30);
        CVPixelBufferLockBaseAddress (pb, 0);
        auto* base = (std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
        const size_t row = CVPixelBufferGetBytesPerRow (pb);
        if (! picture.empty())
        {
            for (int y = 0; y < h; ++y) std::memcpy (base + (size_t) y * row, picture.data() + (size_t) y * w * 4, (size_t) w * 4);
            CVPixelBufferUnlockBaseAddress (pb, 0);
            auto f = Frame::adopt (pb);
            f.time = hostNow();
            return f;
        }
        if (flash)
        {
            // what the "camera" saw `late` ago, stamped with that moment
            const double seen = hostNow() - late;
            // flash: on for 0.1 s at each whole second; lag: a clap (a bar stopping in the middle then)
            if (stampedLate) drawClap (base, row, w, h, seen);
            else
            {
                const std::uint8_t v = std::fmod (seen, 1.0) < 0.1 ? 255 : 30;
                for (int y = 0; y < h; ++y)
                    if (grey)   // (an orange: Disco's hue, saturation and brightness all show on it)
                        for (int x = 0; x < w; ++x) { auto* p = base + (size_t) y * row + (size_t) x * 4; p[0] = 60; p[1] = 120; p[2] = 200; p[3] = 255; }
                    else std::memset (base + (size_t) y * row, v, (size_t) w * 4);
            }
            CVPixelBufferUnlockBaseAddress (pb, 0);
            auto f = Frame::adopt (pb);
            f.time = stampedLate ? hostNow() : seen;
            return f;
        }
        static const std::uint8_t bars[7][3] = { { 192, 192, 192 }, { 0, 192, 192 }, { 192, 192, 0 }, { 0, 192, 0 },
                                                 { 192, 0, 192 }, { 0, 0, 192 }, { 192, 0, 0 } };   // B, G, R
        const int barX = (int) (std::fmod (t * 0.25, 1.0) * w);
        for (int y = 0; y < h; ++y)
        {
            auto* p = base + (size_t) y * row;
            const bool counter = y >= h - h / 12;
            for (int x = 0; x < w; ++x, p += 4)
            {
                std::uint8_t b, g, r;
                if (counter)
                {
                    const int bit = x * 16 / w;
                    const std::uint8_t v = ((n >> (15 - bit)) & 1) ? 235 : 16;
                    b = g = r = v;
                }
                else
                {
                    const auto& c = bars[std::min (6, x * 7 / w)];
                    b = c[0]; g = c[1]; r = c[2];
                }
                if (std::abs (x - barX) < std::max (2, w / 100)) b = g = r = 255;
                p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
            }
        }
        CVPixelBufferUnlockBaseAddress (pb, 0);
        auto f = Frame::adopt (pb);
        f.time = hostNow();
        return f;
    }
    std::string problem() const override { return {}; }

private:
    // Reads the file into `picture` (BGRA, premultiplied, opaque) at its own size, at most 3840 wide; none: the bars
    void loadPicture (const std::string& file)
    {
        @autoreleasepool
        {
            NSImage* image = [[NSImage alloc] initWithContentsOfFile: [NSString stringWithUTF8String: file.c_str()]];
            CGImageRef cg = image != nil ? [image CGImageForProposedRect: nullptr context: nil hints: nil] : nullptr;
            if (cg == nullptr) return;
            const double scale = std::min (1.0, 3840.0 / (double) CGImageGetWidth (cg));
            w = std::max (16, (int) std::lround (CGImageGetWidth (cg) * scale));
            h = std::max (16, (int) std::lround (CGImageGetHeight (cg) * scale));
            picture.assign ((size_t) w * h * 4, 0);
            CGColorSpaceRef space = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
            CGContextRef ctx = CGBitmapContextCreate (picture.data(), (size_t) w, (size_t) h, 8, (size_t) w * 4, space,
                                                      kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
            CGColorSpaceRelease (space);
            if (ctx == nullptr) { picture.clear(); return; }
            CGContextSetInterpolationQuality (ctx, kCGInterpolationHigh);
            CGContextDrawImage (ctx, CGRectMake (0, 0, w, h), cg);
            CGContextRelease (ctx);
        }
    }

    std::vector<std::uint8_t> picture;
    bool flash = false, stampedLate = false, grey = false;
    double late = 0;
    int w = 1280, h = 720;
    std::chrono::steady_clock::time_point start;
    CVPixelBufferPoolRef pool = nullptr;
};
} // namespace

// A camera as USB ones are (tests): its own thread, 30 frames a second arriving up to 12 ms late at random, stamped
// on arrival, each showing what happened `late` before (jitter:<ms>). In the picture: a clap at each whole second
// (drawClap: the bar reaches the centre then), and a frame counter (the top-left corner's grey) to tell repeated frames.
class JitterCamera : public VideoCapture
{
public:
    explicit JitterCamera (double lateSeconds) : late (lateSeconds)
    {
        NSDictionary* attrs = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                 (id) kCVPixelBufferWidthKey: @(w), (id) kCVPixelBufferHeightKey: @(h),
                                 (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };
        CVPixelBufferPoolCreate (nullptr, nullptr, (__bridge CFDictionaryRef) attrs, &pool);
        thread = std::thread ([this]
        {
            std::uint32_t n = 0;
            std::uint32_t seed = 12345;
            const double start = hostNow();
            while (running)
            {
                const double due = start + (n + 1) / 30.0;
                seed = seed * 1664525u + 1013904223u;
                const double arrive = due + (seed >> 8) / double (1u << 24) * 0.012;
                while (running && hostNow() < arrive) std::this_thread::sleep_for (std::chrono::microseconds (500));
                ++n;
                CVPixelBufferRef pb = nullptr;
                if (pool == nullptr || CVPixelBufferPoolCreatePixelBuffer (nullptr, pool, &pb) != kCVReturnSuccess) continue;
                const double now = hostNow(), seen = now - late;
                CVPixelBufferLockBaseAddress (pb, 0);
                auto* base = (std::uint8_t*) CVPixelBufferGetBaseAddress (pb);
                const size_t row = CVPixelBufferGetBytesPerRow (pb);
                // a clap, and the frame counter in the corner
                drawClap (base, row, w, h, seen);
                const std::uint8_t c = (std::uint8_t) (30 + (n * 37) % 200);
                for (int y = 0; y < 32; ++y)
                    for (int x = 0; x < 32; ++x)
                    {
                        auto* p = base + (size_t) y * row + (size_t) x * 4;
                        p[0] = p[1] = p[2] = c;
                    }
                CVPixelBufferUnlockBaseAddress (pb, 0);
                auto f = Frame::adopt (pb);
                f.time = now;   // (on arrival, as a USB camera does)
                slot.set (std::move (f));
            }
        });
    }
    ~JitterCamera() override
    {
        running = false;
        if (thread.joinable()) thread.join();
        if (pool != nullptr) CVPixelBufferPoolRelease (pool);
    }
    Frame latest() override { return slot.get(); }
    Frame at (double host) override { return slot.at (host); }
    bool keepsHistory() const override { return true; }
    std::string problem() const override { return {}; }
private:
    double late;
    int w = 320, h = 180;
    CVPixelBufferPoolRef pool = nullptr;
    FrameSlot slot { 4 };
    std::atomic<bool> running { true };
    std::thread thread;
};

std::unique_ptr<VideoCapture> makePattern (const std::string& device)
{
    if (device.rfind ("jitter:", 0) == 0) return std::make_unique<JitterCamera> (std::atof (device.c_str() + 7) / 1000.0);
    return std::make_unique<Pattern> (device);
}

struct Tone::Runner
{
    std::atomic<bool> running { true };
    std::thread thread;
    ~Runner()
    {
        running = false;
        if (thread.joinable()) thread.join();
    }
};

namespace
{
std::uint64_t mix (std::uint64_t x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
// Sample j of the shared noise bursts: 50 ms pieces, two in three sounding, at varied levels
float noiseAt (std::int64_t j, int rate)
{
    if (j < 0) return 0.0f;
    const auto piece = (std::uint64_t) (j / std::max (1, rate / 20));
    const auto h = mix (piece);
    if (h % 3 == 0) return 0.0f;
    const float level = 0.1f + 0.25f * (float) ((h >> 8) % 1000) / 1000.0f;
    return level * ((float) (mix ((std::uint64_t) j) % 20001) / 10000.0f - 1.0f);
}
} // namespace

Tone::Tone (const std::string& device, int sampleRate)
    : out (std::make_shared<AudioRing> (1, (double) sampleRate)), runner (std::make_unique<Runner>())
{
    out->setRunning (true);
    auto ring = out;
    auto* r = runner.get();
    // synth:<ms>: a microphone hearing a synth (a tone with notes coming and going) <ms> late: tonal, so its waves
    // repeat (the alignment must go by loudness)
    const bool synth = device.rfind ("synth", 0) == 0;
    const bool noise = device.rfind ("noise", 0) == 0 || synth;
    const bool click = device == "click" || device == "kick";
    const bool kick = device == "kick";   // (a kick drum at each whole second: Disco's timing test)
    const double frequency = noise || click ? 0.0 : (device.empty() ? 440.0 : std::max (20.0, std::atof (device.c_str())));
    // noise:<ms> a microphone hearing a shared noise <ms> late; noiseclick:<ms> one hearing quiet noise and the clicks
    // (claps), both <ms> late
    const bool claps = device.rfind ("noiseclick", 0) == 0;
    const auto colon = device.find (':');
    const auto delay = noise && colon != std::string::npos ? (std::int64_t) std::llround (std::atof (device.c_str() + colon + 1) * sampleRate / 1000.0) : 0;
    r->thread = std::thread ([ring, r, frequency, sampleRate, noise, delay, click, claps, synth, kick]
    {
        // (noise sources share one clock, so the "same sound" is the same in each, as two microphones hear it)
        static const auto epoch = std::chrono::steady_clock::now();
        const auto start = noise ? epoch : std::chrono::steady_clock::now();
        std::int64_t made = (std::int64_t) (std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() * sampleRate);
        // the host time of sample `made` (a generator "captures" in real time)
        const double hostAtMade = hostNow();
        const std::int64_t firstMade = made;
        double phase = 0.0;
        std::vector<float> block;
        const double amp = std::pow (10.0, -12.0 / 20.0);
        while (r->running)
        {
            const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
            const auto due = (std::int64_t) (t * sampleRate);
            if (due > made)
            {
                block.resize ((size_t) (due - made));
                const double blockTime = hostAtMade + (double) (made - firstMade) / sampleRate;
                for (size_t i = 0; i < block.size(); ++i)
                {
                    if (click)
                    {
                        const double at = blockTime + (double) i / sampleRate;
                        const double ph = std::fmod (at, 1.0);
                        if (kick) { block[i] = ph < 0.25 ? (float) (0.7 * std::exp (-ph / 0.06) * std::sin (2 * M_PI * 60 * ph)) : 0.0f; continue; }
                        block[i] = std::fmod (at, 1.0) < 0.1 ? noiseAt (made + (std::int64_t) i, sampleRate) * 2.0f + 0.3f * (float) std::sin (at * 6283.0) : 0.0f;
                        continue;
                    }
                    if (synth)
                    {
                        const double ts = (double) (made + (std::int64_t) i - delay) / sampleRate;   // (the shared clock)
                        const double ph = std::fmod (ts, 1.3);
                        const double env = ph < 0.55 ? std::exp (-ph / 0.3) : 0.01;
                        block[i] = (float) (0.4 * env * (std::sin (2 * M_PI * 220 * ts) + 0.5 * std::sin (2 * M_PI * 440 * ts)));
                        continue;
                    }
                    if (noise)
                    {
                        block[i] = noiseAt (made + (std::int64_t) i - delay, sampleRate);
                        if (claps)
                        {
                            const double at = blockTime + (double) ((std::int64_t) i - delay) / sampleRate;   // (signed: i is unsigned)
                            block[i] = block[i] * 0.01f + (std::fmod (at, 1.0) < 0.1 ? noiseAt (made + (std::int64_t) i - delay, sampleRate) * 2.0f
                                                                          + 0.8f * (float) std::exp (-std::fmod (at, 1.0) / 0.004) : 0.0f);   // (a sharp start, as a clap's)
                        }
                        continue;
                    }
                    block[i] = (float) (amp * std::sin (phase));
                    phase += 2.0 * M_PI * frequency / sampleRate;
                    if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
                }
                const float* p = block.data();
                ring->push (&p, 1, (int) block.size(), blockTime);
                made = due;
            }
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }
    });
}

Tone::~Tone() = default;
} // namespace wuvi::testsources
