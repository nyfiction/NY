#include "Compositor.h"
#include "Core/Geometry.h"
#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>
#include <cmath>
#include <map>

namespace wuvi
{
struct Compositor::Impl
{
    CIContext* context = nil;
    CGColorSpaceRef colourSpace = nullptr;

    Impl()
    {
        colourSpace = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        NSDictionary* options = @{ kCIContextWorkingColorSpace: (__bridge id) colourSpace,
                                   kCIContextOutputColorSpace: (__bridge id) colourSpace,
                                   kCIContextCacheIntermediates: @NO };
        context = device != nil ? [CIContext contextWithMTLDevice: device options: options]
                                : [CIContext contextWithOptions: options];
    }
    ~Impl() { CGColorSpaceRelease (colourSpace); }

    // A camera's colour table (32 x 32 x 32): its fix (Match), the shared one (Look's light correction), then the
    // preset; remade only when one of them changes
    struct Table { look::ColourFix fix, common; std::string preset; look::Adjust adjust; NSData* data = nil; };
    std::map<std::string, Table> tables;   // by video source id
    NSData* table (const std::string& sourceId, const look::ColourFix& fix, const look::ColourFix& common, const std::string& preset,
                   const look::Adjust& adjust)
    {
        auto& t = tables[sourceId];
        if (t.data != nil && t.preset == preset && t.adjust == adjust && t.fix.same (fix, 0.004) && t.common.same (common, 0.004)) return t.data;
        const int n = 32;
        NSMutableData* d = [NSMutableData dataWithLength: (NSUInteger) n * n * n * 4 * sizeof (float)];
        auto* p = (float*) d.mutableBytes;
        for (int b = 0; b < n; ++b)
            for (int g = 0; g < n; ++g)
                for (int r = 0; r < n; ++r)
                {
                    const auto c = look::adjust (adjust, look::applyLook (preset, common.apply (fix.apply (look::Rgb { r / (n - 1.0), g / (n - 1.0), b / (n - 1.0) }))));
                    *p++ = (float) c[0]; *p++ = (float) c[1]; *p++ = (float) c[2]; *p++ = 1.f;
                }
        t = { fix, common, preset, adjust, d };
        return d;
    }
    CIImage* colour (CIImage* img, const std::string& sourceId, const look::ColourFix& fix, const look::ColourFix& common,
                     const std::string& preset, const look::Adjust& adjust)
    {
        CIFilter* c = [CIFilter filterWithName: @"CIColorCubeWithColorSpace"];
        [c setValue: img forKey: kCIInputImageKey];
        [c setValue: @32 forKey: @"inputCubeDimension"];
        [c setValue: table (sourceId, fix, common, preset, adjust) forKey: @"inputCubeData"];
        [c setValue: (__bridge id) colourSpace forKey: @"inputColorSpace"];
        return c.outputImage;
    }

    // Disco / Jazz's moves: Core Image's own filters (cheap every frame; the colour table would be remade each time),
    // the same order and the same curves as look::adjust (brightness at its own, first range) - brightness bends the middle (a power), contrast the soft S
    // (a tone curve through look::adjust's points: black and white stay), then hue, then saturation
    CIImage* beatFilters (CIImage* img, const look::Adjust& a)
    {
        if (a.brightness != 0)
        {
            CIFilter* f = [CIFilter filterWithName: @"CIGammaAdjust"];
            [f setValue: img forKey: kCIInputImageKey];
            [f setValue: @(std::pow (2.0, -0.8 * a.brightness)) forKey: @"inputPower"];
            img = f.outputImage;
        }
        if (a.contrast != 0)
        {
            CIFilter* f = [CIFilter filterWithName: @"CIToneCurve"];
            [f setValue: img forKey: kCIInputImageKey];
            NSString* keys[5] = { @"inputPoint0", @"inputPoint1", @"inputPoint2", @"inputPoint3", @"inputPoint4" };
            for (int i = 0; i < 5; ++i)
            {
                const double x = i / 4.0, y = look::adjust ({ 0, a.contrast, 0, 0 }, { x, x, x })[0];
                [f setValue: [CIVector vectorWithX: x Y: y] forKey: keys[i]];
            }
            img = f.outputImage;
        }
        if (a.hue != 0)
        {
            CIFilter* f = [CIFilter filterWithName: @"CIHueAdjust"];
            [f setValue: img forKey: kCIInputImageKey];
            [f setValue: @(a.hue * M_PI) forKey: @"inputAngle"];
            img = f.outputImage;
        }
        if (a.saturation != 0)
        {
            CIFilter* f = [CIFilter filterWithName: @"CIColorControls"];
            [f setValue: img forKey: kCIInputImageKey];
            [f setValue: @(1 + a.saturation) forKey: @"inputSaturation"];
            [f setValue: @0 forKey: @"inputBrightness"];
            [f setValue: @1 forKey: @"inputContrast"];
            img = f.outputImage;
        }
        return img;
    }

    // The shot's picture (Core Image's bottom-left origin, 0..width x 0..height)
    CIImage* compose (const Shot& shot, const std::vector<Frame>& frames, const ShotLook* look = nullptr)
    {
        const CGRect canvas = CGRectMake (0, 0, shot.width, shot.height);
        CIImage* out = [[CIImage imageWithColor: [CIColor colorWithRed: 0 green: 0 blue: 0]] imageByCroppingToRect: canvas];
        for (size_t i = 0; i < shot.video.size() && i < frames.size(); ++i)
        {
            const auto& src = shot.video[i];
            const auto& frame = frames[i];
            if (! src.layer.visible || ! frame || src.layer.w < 1 || src.layer.h < 1) continue;
            CIImage* img = [CIImage imageWithCVPixelBuffer: frame.get() options: @{ kCIImageColorSpace: (__bridge id) colourSpace }];
            // a camera's colour (the shot's look: cameras only)
            if (look != nullptr && look->on && takesLook (src) && i < look->fixes.size() && look->fixes[i])
            {
                if (look->colour) img = colour (img, src.id, *look->fixes[i], look->common, look->preset, look->adjust);
                if (! look->beat.none()) img = beatFilters (img, look->beat);
            }
            const int fw = frame.width(), fh = frame.height();
            // the crop (top-left frame pixels -> Core Image's bottom-left)
            const auto c = geometry::cropInFrame (src, fw, fh);
            const CGRect cropRect = CGRectMake (c.x, fh - c.y - c.h, c.w, c.h);
            img = [img imageByCroppingToRect: cropRect];
            img = [img imageByApplyingTransform: CGAffineTransformMakeTranslation (-cropRect.origin.x, -cropRect.origin.y)];
            // a clockwise quarter turn is a negative angle in Core Image's y-up space
            if (src.layer.rotation != 0)
            {
                img = [img imageByApplyingTransform: CGAffineTransformMakeRotation (-src.layer.rotation * M_PI / 180.0)];
                const CGRect e = img.extent;
                img = [img imageByApplyingTransform: CGAffineTransformMakeTranslation (-e.origin.x, -e.origin.y)];
            }
            const CGRect e = img.extent;
            if (e.size.width < 1 || e.size.height < 1) continue;
            const double sx = src.layer.w / e.size.width, sy = src.layer.h / e.size.height;
            CGAffineTransform t = CGAffineTransformMakeScale (sx, sy);
            t = CGAffineTransformConcat (t, CGAffineTransformMakeTranslation (src.layer.x, shot.height - src.layer.y - src.layer.h));
            img = [img imageByApplyingTransform: t highQualityDownsample: YES];
            // made smaller: a little sharpening back (the owner, 2026-12-17), an unsharp mask on the shot's pixels -
            // fine for screens (letters, one-pixel lines), wider and gentler for cameras (their detail is softer, and
            // their noise shouldn't grow); kept inside the layer's box
            if (const double k = sharpenStrength (src, std::min (sx, sy)); k > 0.001)
            {
                const bool screen = src.kind == VideoKind::display || src.kind == VideoKind::app || src.kind == VideoKind::window;
                CIFilter* f = [CIFilter filterWithName: @"CIUnsharpMask"];
                [f setValue: [img imageByClampingToExtent] forKey: kCIInputImageKey];
                [f setValue: @(screen ? 0.8 : 1.4) forKey: kCIInputRadiusKey];
                [f setValue: @(k * (screen ? 1.6 : 1.4)) forKey: kCIInputIntensityKey];
                if (CIImage* sharp = f.outputImage) img = [sharp imageByCroppingToRect: img.extent];
            }
            out = [img imageByCompositingOverImage: out];
        }
        return [out imageByCroppingToRect: canvas];
    }
};

Compositor::Compositor() : impl (std::make_unique<Impl>()) {}
Compositor::~Compositor() = default;

void Compositor::render (const Shot& shot, const std::vector<Frame>& frames, CVPixelBufferRef destination, const ShotLook* look)
{
    @autoreleasepool
    {
        CIImage* img = impl->compose (shot, frames, look);
        [impl->context render: img toCVPixelBuffer: destination bounds: CGRectMake (0, 0, shot.width, shot.height)
                   colorSpace: impl->colourSpace];
    }
}

void Compositor::renderPreview (const Shot& shot, const std::vector<Frame>& frames, int longestSide, eacp::Graphics::Image& out,
                                const ShotLook* look)
{
    @autoreleasepool
    {
        const double k = std::min (1.0, (double) longestSide / std::max (shot.width, shot.height));
        const int w = std::max (2, (int) std::lround (shot.width * k)), h = std::max (2, (int) std::lround (shot.height * k));
        CIImage* img = [impl->compose (shot, frames, look) imageByApplyingTransform: CGAffineTransformMakeScale ((double) w / shot.width, (double) h / shot.height)
                                                       highQualityDownsample: YES];
        auto* pixels = out.prepareForOverwrite (w, h);
        if (pixels == nullptr) return;
        // (render:toBitmap: writes top row first: the image's top-left origin, as eacp's Image wants)
        [impl->context render: img toBitmap: pixels rowBytes: (ptrdiff_t) w * 4 bounds: CGRectMake (0, 0, w, h)
                       format: kCIFormatRGBA8 colorSpace: impl->colourSpace];
    }
}

bool Compositor::writePng (const Shot& shot, const std::vector<Frame>& frames, const std::string& file, std::string& error,
                           const ShotLook* look)
{
    @autoreleasepool
    {
        CIImage* img = [impl->compose (shot, frames, look) imageByCroppingToRect: CGRectMake (0, 0, shot.width, shot.height)];
        NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: file.c_str()]];
        NSError* e = nil;
        if ([impl->context writePNGRepresentationOfImage: img toURL: url format: kCIFormatRGBA8 colorSpace: impl->colourSpace
                                                 options: @{} error: &e])
            return true;
        error = e != nil ? std::string (e.localizedDescription.UTF8String) : "the picture couldn't be written";
        return false;
    }
}
} // namespace wuvi
