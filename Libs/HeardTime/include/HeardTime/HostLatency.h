// What the host says about when this plug-in's sound is heard (1.1.0, 2026-12-20): an Audio Unit's
// PresentationLatency, in seconds. Reaches the plug-in through cmake/HostLatency.cmake. Any thread but the audio one.
#pragma once

namespace ny
{
struct HostLatencyTarget
{
    virtual ~HostLatencyTarget() = default;
    virtual void hostLatency (double seconds) noexcept = 0;
};
} // namespace ny
