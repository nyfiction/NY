// Text elements (the owner, 2026-12-13: + Text): rich text drawn once into a transparent picture (premultiplied
// BGRA, as Core Image takes it), at the size the layer shows it, so it stays sharp at any size. Its natural size
// (shot pixels at the sizes the text was written in) is measured the same way.
#include "Capture.h"
#import <AppKit/AppKit.h>
#include <algorithm>
#include <cmath>

namespace wuvi::text
{
NSAttributedString* attributed (const std::string& rtf, const std::string& family)
{
    NSData* data = [NSData dataWithBytes: rtf.data() length: rtf.size()];
    NSMutableAttributedString* s = [[NSMutableAttributedString alloc] initWithRTF: data documentAttributes: nil];
    if (s == nil || s.length == 0)
        s = [[NSMutableAttributedString alloc] initWithString: @" " attributes: @{ NSFontAttributeName: [NSFont boldSystemFontOfSize: 120],
                                                                                   NSForegroundColorAttributeName: NSColor.whiteColor }];
    // one family for the whole element, each run keeping its own bold / italic and size
    if (! family.empty())
    {
        NSString* fam = [NSString stringWithUTF8String: family.c_str()];
        NSFontManager* fm = NSFontManager.sharedFontManager;
        [s beginEditing];
        [s enumerateAttribute: NSFontAttributeName inRange: NSMakeRange (0, s.length) options: 0
                   usingBlock: ^(id value, NSRange range, BOOL*) {
            NSFont* f = value ?: [NSFont systemFontOfSize: 120];
            NSFont* g = [fm convertFont: f toFamily: fam];
            [s addAttribute: NSFontAttributeName value: (g ?: f) range: range];
        }];
        [s endEditing];
    }
    return s;
}

namespace
{
// the biggest letters' size
double biggestOf (NSAttributedString* s)
{
    __block double biggest = 12;
    [s enumerateAttribute: NSFontAttributeName inRange: NSMakeRange (0, s.length) options: 0
               usingBlock: ^(id value, NSRange, BOOL*) { if (value != nil) biggest = std::max (biggest, (double) ((NSFont*) value).pointSize); }];
    return biggest;
}
// room around the letters (italics lean out; a background reads as a label): a quarter of the biggest letters at
// the sides, an eighth above and below
double padXOf (NSAttributedString* s) { return std::ceil (biggestOf (s) * 0.25); }
double padYOf (NSAttributedString* s) { return std::ceil (biggestOf (s) * 0.12); }

NSRect boundsOf (NSAttributedString* s)
{
    return [s boundingRectWithSize: NSMakeSize (1e6, 1e6) options: NSStringDrawingUsesLineFragmentOrigin];
}
} // namespace

namespace
{
bool blank (NSAttributedString* s)
{
    return [s.string stringByTrimmingCharactersInSet: NSCharacterSet.whitespaceAndNewlineCharacterSet].length == 0;
}
// an empty text keeps the size of its hint ("Insert text here", in its own font), so its box doesn't vanish
NSAttributedString* sizedAs (NSAttributedString* s)
{
    if (! blank (s)) return s;
    NSFont* f = s.length > 0 ? [s attribute: NSFontAttributeName atIndex: 0 effectiveRange: nullptr] : nil;
    return [[NSAttributedString alloc] initWithString: @"Insert text here"
                                           attributes: @{ NSFontAttributeName: f ?: [NSFont boldSystemFontOfSize: 120] }];
}
} // namespace

bool isEmpty (const std::string& rtf)
{
    @autoreleasepool { return blank (attributed (rtf, {})); }
}

std::pair<int, int> measure (const std::string& rtf, const std::string& family)
{
    @autoreleasepool
    {
        NSAttributedString* s = sizedAs (attributed (rtf, family));
        const NSRect r = boundsOf (s);
        return { std::max (8, (int) std::ceil (r.size.width + 2 * padXOf (s))), std::max (8, (int) std::ceil (r.size.height + 2 * padYOf (s))) };
    }
}

namespace
{
class TextPicture : public VideoCapture
{
public:
    TextPicture (const std::string& rtf, const std::string& family, const std::string& background, int w, int h)
    {
        @autoreleasepool
        {
            w = std::clamp (w, 2, 4096);
            h = std::clamp (h, 2, 4096);
            NSAttributedString* text = attributed (rtf, family);
            const bool empty = blank (text);
            NSAttributedString* s = sizedAs (text);   // (an empty text: the size of its hint; nothing is drawn)
            const NSRect r = boundsOf (s);
            const double padX = padXOf (s), padY = padYOf (s);
            const double natW = std::max (8.0, std::ceil (r.size.width + 2 * padX));
            CVPixelBufferRef pb = nullptr;
            NSDictionary* attrs = @{ (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };
            if (CVPixelBufferCreate (nullptr, (size_t) w, (size_t) h, kCVPixelFormatType_32BGRA,
                                     (__bridge CFDictionaryRef) attrs, &pb) != kCVReturnSuccess) return;
            CVPixelBufferLockBaseAddress (pb, 0);
            CGColorSpaceRef cs = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
            CGContextRef cg = CGBitmapContextCreate (CVPixelBufferGetBaseAddress (pb), (size_t) w, (size_t) h, 8,
                                                     CVPixelBufferGetBytesPerRow (pb), cs,
                                                     (CGBitmapInfo) kCGImageAlphaPremultipliedFirst | (CGBitmapInfo) kCGBitmapByteOrder32Little);
            CGColorSpaceRelease (cs);
            if (cg != nullptr)
            {
                CGContextClearRect (cg, CGRectMake (0, 0, w, h));
                // the background: the whole box, its corners rounded by a fifth of the biggest letters
                if (const auto bg = parseColour (background); bg && ! empty)
                {
                    const double radius = std::min ({ biggestOf (s) * 0.2 * (w / natW), w / 2.0, h / 2.0 });
                    CGContextSetRGBFillColor (cg, bg->r, bg->g, bg->b, bg->a);
                    CGPathRef path = CGPathCreateWithRoundedRect (CGRectMake (0, 0, w, h), radius, radius, nullptr);
                    CGContextAddPath (cg, path);
                    CGContextFillPath (cg);
                    CGPathRelease (path);
                }
                // top-left origin, at the layer's scale
                CGContextTranslateCTM (cg, 0, h);
                CGContextScaleCTM (cg, 1, -1);
                const double k = w / natW;
                CGContextScaleCTM (cg, k, k);
                NSGraphicsContext* ns = empty ? nil : [NSGraphicsContext graphicsContextWithCGContext: cg flipped: YES];
                if (ns != nil)
                {
                    [NSGraphicsContext saveGraphicsState];
                    NSGraphicsContext.currentContext = ns;
                    [s drawWithRect: NSMakeRect (padX - r.origin.x, padY, std::max (1.0, r.size.width), r.size.height)
                            options: NSStringDrawingUsesLineFragmentOrigin];
                    [NSGraphicsContext restoreGraphicsState];
                }
                CGContextRelease (cg);
            }
            CVPixelBufferUnlockBaseAddress (pb, 0);
            frame = Frame::adopt (pb);
            frame.time = 0;   // (no capture time: never a picture's clock)
        }
    }
    Frame latest() override { return frame; }
    std::string problem() const override { return {}; }
private:
    Frame frame;
};
} // namespace

std::unique_ptr<VideoCapture> make (const std::string& rtf, const std::string& family, const std::string& background, int w, int h)
{
    return std::make_unique<TextPicture> (rtf, family, background, w, h);
}
} // namespace wuvi::text
