#include <SampleCore/NoteName.h>
#include <cctype>

namespace samplecore
{
namespace
{
    const char* const sharpNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    constexpr int letterSemitone[7] { 9, 11, 0, 2, 4, 5, 7 };   // A B C D E F G
}

NoteName noteName (int midi)
{
    // Floor division, so negative notes (below C-1) still name correctly.
    const int pc = ((midi % 12) + 12) % 12;
    const int octave = (midi - pc) / 12 - 1;
    return { sharpNames[pc], octave };
}

int midiOf (const std::string& name)
{
    size_t i = 0;
    if (name.empty())
        return -1;
    const char letter = (char) std::toupper ((unsigned char) name[i++]);
    if (letter < 'A' || letter > 'G')
        return -1;
    int semitone = letterSemitone[letter - 'A'];
    if (i < name.size() && name[i] == '#')
        ++semitone, ++i;
    else if (i < name.size() && name[i] == 'b')
        --semitone, ++i;
    bool negative = false;
    if (i < name.size() && name[i] == '-')
        negative = true, ++i;
    if (i >= name.size())
        return -1;
    int octave = 0;
    for (; i < name.size(); ++i)
    {
        if (! std::isdigit ((unsigned char) name[i]))
            return -1;
        octave = octave * 10 + (name[i] - '0');
    }
    if (negative)
        octave = -octave;
    const int midi = (octave + 1) * 12 + semitone;
    return midi >= 0 && midi <= 127 ? midi : -1;
}
} // namespace samplecore
