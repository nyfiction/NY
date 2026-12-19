#pragma once
// The live stream's encoders (2026-12-18): H.264 through VideoToolbox (the Mac's hardware encoder; real time, no
// reordered frames, a key frame every 2 s, the platform's bitrate) and AAC-LC through AudioToolbox (48 kHz stereo).
// Each hands out FLV tag bodies, ready for RtmpClient: first its configuration (the AVC decoder record, the AAC
// AudioSpecificConfig), then its frames, each with its time in ms from the stream's start.
#include <CoreVideo/CoreVideo.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wuvi
{
using FlvBody = std::vector<std::uint8_t>;

class StreamVideoEncoder
{
public:
    // `out` is called on VideoToolbox's thread: (time ms, body, is configuration)
    StreamVideoEncoder (int width, int height, int fps, int kbps, std::function<void (std::uint32_t, FlvBody, bool)> out);
    ~StreamVideoEncoder();
    bool ok() const { return session != nullptr; }
    // A frame at `seconds` from the stream's start (any size: VideoToolbox scales it to the stream's)
    void encode (CVPixelBufferRef, double seconds, bool forceKey = false);
    void flush();
    struct Session;   // (VideoToolbox's callback reaches it)
private:
    Session* session = nullptr;
};

class StreamAudioEncoder
{
public:
    StreamAudioEncoder (int sampleRate, int kbps, std::function<void (std::uint32_t, FlvBody, bool)> out);
    ~StreamAudioEncoder();
    bool ok() const { return converter != nullptr; }
    // Stereo samples, in order from the stream's start (their time is their count)
    void push (const float* left, const float* right, int n);
private:
    void* converter = nullptr;   // (an AudioConverterRef)
    int rate;
    std::function<void (std::uint32_t, FlvBody, bool)> out;
    std::vector<float> pending;   // interleaved, waiting for 1024 frames
    std::vector<float> feeding;
    std::int64_t packets = 0;
    bool configSent = false;
public:
    // (the converter's input callback)
    bool give (void* list, unsigned& frames);
};
} // namespace wuvi
