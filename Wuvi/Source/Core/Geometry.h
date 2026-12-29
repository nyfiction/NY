#pragma once
// A video source's layer in its shot: the picture's size after cropping and rotating, and the operations the window
// offers (move, resize from a corner, fit, fill, centre, rotate, crop). The aspect ratio is ALWAYS the cropped,
// rotated picture's (the owner, 2026-12-13): every operation here keeps it.
//
// Shot pixels, top-left origin. Before a source's own size is known (nativeW / nativeH = 0) the layer's current box
// stands in for it.
#include "Model.h"

namespace wuvi::geometry
{
struct Size { double w = 0, h = 0; };
struct Point { double x = 0, y = 0; };
struct Rect
{
    double x = 0, y = 0, w = 0, h = 0;
    bool contains (Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    Point centre() const { return { x + w / 2, y + h / 2 }; }
};

enum class Corner { none, topLeft, topRight, bottomLeft, bottomRight };

// The source's own picture (nativeW x nativeH, or the layer's box turned back if not known)
Size nativeSize (const VideoSource&);
// After the crop (never below 2 x 2)
Size croppedSize (const VideoSource&);
// After the crop and the rotation: the shape the layer shows
Size shownSize (const VideoSource&);
double aspect (const VideoSource&);          // shown width / height
double scaleOf (const VideoSource&);         // layer width / shown width
Rect boxOf (const Layer&);

// The layer at its picture's aspect, keeping its centre and its width (or height, whichever is closer)
void conformAspect (VideoSource&);
// Fits inside the shot / covers it / at the same size in its middle / back to fitting, no rotation or crop
void fit (VideoSource&, int shotW, int shotH);
void fill (VideoSource&, int shotW, int shotH);
void centre (VideoSource&, int shotW, int shotH);
void reset (VideoSource&, int shotW, int shotH);
// A new source's first place: full shot (fit) for the first, else a quarter of the shot's width, bottom right
void place (VideoSource&, const Shot&, bool first);

void moveTo (VideoSource&, double x, double y);
void setWidth (VideoSource&, double w);      // the height follows (aspect); keeps the top-left
void setHeight (VideoSource&, double h);
// Dragging a corner to `to`: the opposite corner stays, the size follows the drag at the picture's aspect
void dragCorner (VideoSource&, Corner, Point to, double minSize = 16);
// A quarter turn (or any multiple of 90): about the layer's centre, same scale
void setRotation (VideoSource&, int degrees);
// A new crop (clamped so at least 2 x 2 pixels stay): same scale, same centre
void setCrop (VideoSource&, Crop);
// When the source's real size becomes known (or changes): same box width / centre, the new aspect
void setNativeSize (VideoSource&, int w, int h);

// The topmost visible layer under a point (shot pixels), or -1
int layerAt (const Shot&, Point);
// Which corner handle of `box` is within `tolerance` of the point
Corner cornerAt (const Rect& box, Point, double tolerance);

// For drawing: where the source frame's pixels land. Gives the crop in the frame's own pixels (a frame may arrive at
// another size than nativeW x nativeH: the crop is scaled to it).
struct FrameCrop { double x = 0, y = 0, w = 0, h = 0; };   // top-left origin, frame pixels
FrameCrop cropInFrame (const VideoSource&, int frameW, int frameH);
// The part of the source's whole picture, turned as the layer is, that its box shows (crop and zoom), 0..1 each way
Rect shownPart (const VideoSource&);
} // namespace wuvi::geometry
