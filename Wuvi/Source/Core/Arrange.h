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
// (a sample picture standing in for a camera counts as one: the guide's demo)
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
// ---- the Layout section (the owner, 2026-12-29) ----
// Every layout a shot can have now, by an id that says what it does whatever the shot holds: "screenBig", "cameraBig",
// "side" (two pictures) or "grid" and "column" (three or more), "stack" (vertical), "screenOnly", "cameraOnly",
// "full" (one picture). The Only ones mute the rest (Layer::mutedByLayout), and any other layout shows them again.
struct Option { std::string id, name; };
std::vector<Option> options (const Shot&);
// Lays the shot out so (nothing happens if it isn't one of its options now)
void use (Shot&, const std::string& id);
// The layout the shot is in now, seen from where its pictures are (moved by hand, or none: empty). Texts don't count.
std::string currentOption (const Shot&);
// The same layout again after a picture's real size arrived (or changed): texts and swaps as they are
void refit (Shot&, const std::string& id);
// Fit (screens whole, black where nothing is) or Fill (Shot::fill: pictures cropped, the whole shot covered, small ones
// all one size). The layout the shot is in is made again so, nothing swapped; moved by hand: the pictures stay, and the
// next layout chosen follows it.
void setFill (Shot&, bool fill);
// What another click on that layout swaps: the shot has two or more cameras, or screens, for it
enum class Swap { none, cameras, screens };
Swap nextSwap (const Shot&, const std::string& id);
// Swaps them: each camera takes the next one's place (then, at the next swap, the screens if there are several too);
// texts stay where they are. Says which.
Swap swap (Shot&, const std::string& id);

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
