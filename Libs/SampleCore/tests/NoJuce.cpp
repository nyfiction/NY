// SampleCore::Core builds and runs with no JUCE anywhere: the generated notes analysed, a zone file written and read.
#include <SampleCore/SampleCore.h>
#include <cmath>
#include <cstdio>
#include <filesystem>

int main (int argc, char** argv)
{
    namespace sc = samplecore;
    sc::Audio a;
    a.rate = 48000.0;
    a.channels.assign (1, std::vector<float> (96000, 0.0f));
    for (int i = 0; i < 72000; ++i)
        a.channels[0][(size_t) i + 4800] = (float) (0.5 * std::exp (-i / 30000.0) * std::sin (2 * 3.14159265358979 * 82.41 * i / 48000.0));
    const auto analysis = sc::analyse (a);
    const auto dir = std::filesystem::path (argc > 1 ? argv[1] : ".") / "nojuce";
    std::filesystem::create_directories (dir);
    std::string error;
    const auto zones = sc::renderZones (a, analysis, sc::HeldChoice::vibratoElseLongPlain);
    sc::ZoneFile back;
    const bool ok = ! analysis.notes.empty() && sc::writeZoneFile (zones, dir / "E1 Multi.wav", sc::HeldChoice::vibratoElseLongPlain, 24, false, error)
                    && sc::readZoneFile (dir / "E1 Multi.json", back, error) && back.zones.zones() == zones.zones();
    std::printf ("%s: %zu notes, %d zones%s%s\n", ok ? "NO-JUCE OK" : "NO-JUCE FAILED", analysis.notes.size(), back.zones.zones(),
                 error.empty() ? "" : ", ", error.c_str());
    return ok ? 0 : 1;
}
