// The panel's background: Worn Enamel (the owner's choice for the Deep family, 2026-12-19), one picture of the whole window at 2
// pixels a point: the frame with its screws, the plates and their title strips. Resources/deepfuzz-background.jpg, built into
// the plug-in (CMakeLists.txt writes Background.cpp from it). It is made from Resources/deepfuzz.json by the WornMetal tool; the
// wear keeps clear of every knob and letter, so a control that moves needs a new picture.
#pragma once

#include <cstdint>

namespace fuz
{
extern const std::uint8_t backgroundPicture[];
extern const int backgroundPictureSize;
}
