#pragma once
// Auto Arrange (the layer dialog) and shot presets (the New shot dialog).
//
// Auto Arrange lays out a shot's shown video sources in one of a few layouts; each click takes the next one. A muted
// (hidden) one takes no part and stays muted; a turned one stays turned (the owner, 2026-12-26). Screens
// (displays, apps, windows, test patterns) are never cropped when they're the main picture (text must stay whole);
// cameras are cropped to fill their space (a face survives a crop). The layouts:
//   landscape shot: the first screen full with the others small in the corners; the first camera full (filled) with
//                   the others in the corners; then two side by side (the screen larger) or, with three or more, a grid.
//   vertical shot:  stacked (screens on top, cropped to at most square, cameras filling the rest); the camera full with
//                   the screens as wide cards at the top; the screen across the middle with the cameras in the corners.
// A shot with two screens or two cameras takes its first and second source as the "main" choices instead.
//
// Presets: Desktop, Desktop and Cam, Vertical Desktop, Vertical Desktop and Cam: the main display (+ the first
// camera), the default audio input and the Mac's sound, arranged in the first layout.
#include "Model.h"
#include <string>
#include <vector>

namespace wuvi::arrange
{
bool isCamera (const VideoSource&);

// The layouts this shot has (0 with no shown picture; 1 with one)
int count (const Shot&);
// What layout k does ("Camera 1 full, the rest in the corners")
std::string name (const Shot&, int k);
// Lays the shot out as layout k (sets the shot's `arrangement`); it may reorder the video sources (the main one goes
// to the bottom)
void apply (Shot&, int k);
// The next layout after the last applied one
int next (const Shot&);
// The space Auto Arrange keeps between small pictures and the shot's edges (and between them)
double margin (const Shot&);
// A new picture's first place (the owner, 2026-12-15): the first picture fills the shot (Fit); a later one is small
// (Auto Arrange's size for it) in a corner, lined up with a small picture already there: in its row (the same top and
// bottom: the other side, else next to it towards the middle), else in its column (the same left and right: the
// other end, else next to it). No small picture yet: the bottom right corner. `v` is not in the shot yet.
void placeNew (VideoSource& v, const Shot&);
// An existing small picture whose source changed (the owner, 2026-12-15): resized and moved to the lined-up place
// (as above) nearest to where it was, at its new shape. A big picture (half the shot or more), a text, a hidden one,
// or no small picture to line up with: left as it is (false).
bool lineUp (VideoSource& v, const Shot&);

enum class Preset { empty, desktop, desktopCam, verticalDesktop, verticalDesktopCam };
struct PresetInfo { Preset preset; const char* name; bool vertical; bool camera; };
const std::vector<PresetInfo>& presets();
const PresetInfo& info (Preset);

// What the preset's sources capture (from the engine's lists); an empty id: none found (yet)
struct PresetDevices
{
    std::string displayId, displayName;
    int displayW = 1920, displayH = 1080;
    std::string cameraId, cameraName;
    int cameraW = 1920, cameraH = 1080;
    std::string micDevice;              // the default audio input (empty: no mic)
};
// Adds the preset's sources to a shot (already at the preset's size) and arranges them
void applyPreset (Project&, Shot&, Preset, const PresetDevices&);
} // namespace wuvi::arrange
