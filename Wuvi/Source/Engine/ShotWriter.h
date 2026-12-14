#pragma once
// One shot's file (AVAssetWriter): its picture (H.264, HEVC or ProRes 422) and one audio track per audio source
// (PCM 24-bit in a MOV, else AAC), all on one timeline starting at 0 when recording starts.
#include "Core/Model.h"
#include <CoreVideo/CoreVideo.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wuvi
{
struct TrackSpec
{
    int channels = 1;
    double sampleRate = 48000;
    std::string name;
};

class ShotWriter
{
public:
    ShotWriter();
    ~ShotWriter();
    bool open (const std::filesystem::path&, int width, int height, int fps, const GeneralSettings&,
               const std::vector<TrackSpec>& tracks, std::string& error);
    // A buffer to draw the next picture into (from the writer's pool); null if it has none
    CVPixelBufferRef newBuffer();
    // false if the encoder was busy and the frame was dropped
    bool appendVideo (CVPixelBufferRef, double seconds);
    // Planar float samples for one track; `firstSample` is the position on the track's timeline (its sample rate)
    void appendAudio (int track, const float* const* channels, int numChannels, int numFrames, std::int64_t firstSample);
    // Closes the file; `done` (any thread) gets an error message or ""
    void finish (double endSeconds, std::function<void (std::string)> done);
    int droppedFrames() const;
    std::string error() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace wuvi
