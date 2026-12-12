#include "PitchTime.h"
#include "Effects.h"

namespace wuv
{
double speedToSemitones (double factor) { return 12.0 * std::log2 (factor); }
double semitonesToSpeed (double semitones) { return std::pow (2.0, semitones / 12.0); }

Buffer changeSpeed (const Buffer& input, double rate, double factor)
{
    if (factor <= 0.0 || factor == 1.0) return input;
    // play it as if it were recorded at rate * factor, converted back to rate: factor times shorter, higher
    return resample (input, rate * factor, rate);
}
} // namespace wuv
