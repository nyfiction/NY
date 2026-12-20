// What the host says about when this plug-in's sound is heard. Reaches the plug-in through cmake/HostLatency.cmake.
// Any thread but the audio one.
//  - Audio Units (1.1.0): PresentationLatency, in seconds -> hostLatency.
//  - VST3 (1.2.0): IAudioPresentationLatency, in samples, for the main output -> hostLatencySamples. Optional for a
//    host; Steinberg's note: 0 means none or unknown. A host that never calls it changes nothing.
#pragma once

namespace ny
{
struct HostLatencyTarget
{
    virtual ~HostLatencyTarget() = default;
    virtual void hostLatency (double seconds) noexcept = 0;
    virtual void hostLatencySamples (double samples) noexcept { (void) samples; }
};
} // namespace ny
