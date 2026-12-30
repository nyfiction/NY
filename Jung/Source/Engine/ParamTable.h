// Jung's parameters as a plain table (1.0.2, the makeasound plan's step 2): every parameter in the order hosts see
// them, with its ID, name, unit, range, default, choices and group, and the arithmetic between a host's 0..1 value
// and the real value Jung uses. Both plug-in shells are built from it; the engine reads and writes parameters only
// through it (ParamPort.h).
//
// The arithmetic has to give exactly the numbers the songs and automation already hold, so each kind of parameter
// follows the rules hosts have always seen from Jung (tests compare every parameter, value by value):
//   real     a continuous range, optionally skewed (a centre value at the middle of the knob) or stepped
//   choice   an index 0..n-1 spread evenly over 0..1
//   integer  whole numbers start..end spread evenly over 0..1
//   toggle   off / on (0 / 1)

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace jung::params
{
enum class Kind { real, choice, integer, toggle };

// How a value is shown as text (hosts' automation lanes, the generic editor).
enum class TextStyle
{
    number,          // the value with as many decimals as the step allows (7 for a continuous range)
    choice,          // the choice's name
    integer,         // the whole number
    onOff,           // "On" / "Off"
    noteName,        // "C4 (72)"
    swing,           // "straight" / "58 %"
    compressor,      // "off" / "-16.0 dB"
    percentOff,      // "off" / "25 %"
    centsOff,        // "off" / "25 c"
    gainOff,         // "off" / "+3.0 dB"
    hzOrKhz,         // "800 Hz" / "1.50 kHz"
    hz,              // "120 Hz"
    push             // "0" / "+20" / "-35"
};

struct Range
{
    float start = 0.0f, end = 1.0f;
    float interval = 0.0f;   // 0 = continuous
    float skew = 1.0f;       // 1 = linear

    // The skew that puts `centre` in the middle of the range.
    static float skewFor (float start, float end, float centre);
};

struct Info
{
    std::string id, name, unit;
    Kind kind = Kind::real;
    Range range;
    float defaultValue = 0.0f;           // real units (a choice's index, a toggle's 0 / 1)
    std::vector<std::string> choices;    // choice only
    std::string groupId, groupName;      // "" = top level
    TextStyle text = TextStyle::number;
    int versionHint = 1;

    float toNormalised (float real) const;      // real -> 0..1 (snapped to a legal value first)
    float fromNormalised (float n) const;       // 0..1 -> real (snapped)
    float snap (float real) const;              // the nearest legal value
    float defaultNormalised() const { return toNormalised (defaultValue); }
    int numSteps() const;                       // 0 = continuous
    std::string textFor (float real) const;     // as hosts show it
};

// Every parameter, in the hosts' order (and Jung's saved order).
const std::vector<Info>& table();

// The index of an ID, -1 if there is none. Fast (a sorted index built once).
int indexOf (std::string_view id);

// The default nudged so its 0..1 form survives a host's set / get round trip bit for bit (auval checks that).
float stableDefault (const Info& info, float wanted);

// "v3_decay" -> the index of every parameter of voice v (0-based), and the bass's.
bool isVoiceParam (const Info& info, int voice, std::string* suffix = nullptr);
bool isBassParam (const Info& info, std::string* suffix = nullptr);
// 1.11.0: the table serves both plug-ins; what each one's host sees. JungBass: the bass's sound and how it is played.
bool isForHost (const Info& info, bool jungBass);
} // namespace jung::params
