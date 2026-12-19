#pragma once
// Draws a shot's picture on the GPU (Core Image on Metal): black, then each visible video source's latest frame,
// cropped, turned in quarter turns, scaled into its layer's box, bottom to top. Into a pixel buffer at the shot's
// size (for the file), or a smaller straight-RGBA image (the window's preview).
#include "Capture.h"
#include "Core/Look.h"
#include <optional>
#include <eacp/Graphics/Image/Image.h>

namespace wuvi
{
// A shot's camera colour (Core/Look), for the compositor: each layer's fix (none: left as it is) and the preset
struct ShotLook
{
    bool on = false;
    bool colour = true;   // false: Disco / Jazz alone (Look and Match off): no colour table, only the moves
    std::string preset = "natural";
    std::vector<std::optional<look::ColourFix>> fixes;   // per video source (cameras only): Match's
    look::ColourFix common;                               // then the same for every camera (Look's light correction)
    look::Adjust adjust;                                  // after the preset (the Look panel's knobs)
    look::Adjust beat;                                    // then Disco / Jazz's moves (GPU filters: they change often)
};

class Compositor
{
public:
    Compositor();
    ~Compositor();
    // frames[i] is shot.video[i]'s latest frame (may be empty: that layer is left out)
    void render (const Shot&, const std::vector<Frame>& frames, CVPixelBufferRef destination, const ShotLook* = nullptr);
    // The picture scaled so its longest side is `longestSide` pixels
    void renderPreview (const Shot&, const std::vector<Frame>& frames, int longestSide, eacp::Graphics::Image& out,
                        const ShotLook* = nullptr);
    // The picture at the shot's own size, written as a PNG file (false and `error` if it couldn't be)
    bool writePng (const Shot&, const std::vector<Frame>& frames, const std::string& file, std::string& error,
                   const ShotLook* = nullptr);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace wuvi
