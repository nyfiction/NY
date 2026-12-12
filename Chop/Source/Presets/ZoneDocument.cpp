#include "ZoneDocument.h"
#include <cmath>
#include <fstream>
#include <iterator>

namespace sc
{
bool isZoneFile (const std::filesystem::path& wav)
{
    const auto json = std::filesystem::path (wav).replace_extension (".json");
    std::error_code ec;
    if (! std::filesystem::is_regular_file (wav, ec) || ! std::filesystem::is_regular_file (json, ec))
        return false;
    std::ifstream in (json, std::ios::binary);
    const auto v = json::parse (std::string (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>()));
    return v && v->get ("file").text() == wav.filename().string() && v->get ("slices").isList();
}

bool loadZoneDocument (const std::filesystem::path& wav, Audio& audio, Analysis& analysis, std::string& error)
{
    ZoneFile zf;
    if (! readZoneFile (std::filesystem::path (wav).replace_extension (".json"), zf, error))
        return false;
    const auto& zs = zf.zones;
    if (zs.zones() == 0 || zs.frames() == 0)
    {
        error = "the zone file has no zones";
        return false;
    }
    audio = {};
    audio.rate = zs.rate;
    audio.bits = zf.bits;
    audio.isFloat = zf.isFloat;
    audio.channels.assign (zs.channels.begin(), zs.channels.end());

    analysis = {};
    analysis.rate = zs.rate;
    analysis.channels = audio.numChannels();
    analysis.bits = audio.bits;
    analysis.frames = audio.frames();
    const int preRoll = (int) std::lround (0.002 * zs.rate);
    const auto mono = audio.mono();
    for (int z = 0; z < zs.zones(); ++z)
    {
        Note n;
        n.onset = zs.slices[(size_t) z];
        n.end = zs.zoneEnd (z);
        n.attack = std::min (n.end - 1, n.onset + preRoll);
        n.seconds = (n.end - n.onset) / zs.rate;
        n.root = zs.roots[(size_t) z];
        n.tunedNote = n.trackNote = (double) n.root;   // retuned already: played as it is
        n.cents = 0.0f;
        n.processed = true;   // SampleCore 1.7.0: cut again as it is (no second high-pass, fades or levelling)
        if ((size_t) z < zs.generated.size())
            n.generatedShift = zs.generated[(size_t) z];   // 2.16.0: made, not recorded (so none are made again)
        const int kind = (size_t) z < zs.kinds.size() ? zs.kinds[(size_t) z] : -1;
        const std::string k = kind >= 0 && kind < (int) std::size (allKinds) ? allKinds[kind] : "";
        n.isLong = k == "long" || (k != "short" && (n.seconds >= 0.6 || ((size_t) z < zs.tags.size() && zs.tags[(size_t) z] == 1)));
        n.label = Label::plain;
        if (k == "vibrato")
        {
            n.label = Label::vibrato;
            n.vibratoSwings = 8;          // what applyLabels needs to keep it a vibrato (any instrument's depth rule)
            n.vibratoDepth = 100.0;
        }
        else if (k == "slide")
        {
            n.label = Label::slide;
            n.slideTo = n.root;           // (its target isn't in the zone file)
            n.departure = 0.5 * n.seconds;
        }
        else if (k == "rise" || k == "fall")
        {
            n.label = k == "rise" ? Label::rise : Label::fall;
            n.departure = 0.5 * n.seconds;   // kept whole (rises and falls are)
            n.departureCents = k == "rise" ? 100.0 : -100.0;
        }
        else if (k == "harmonic")
        {
            n.label = Label::harmonic;
            n.attackLowDb = -40.0;        // a natural harmonic's thin attack (the Bass's rule)
        }
        else if (k == "chord")
        {
            n.label = Label::chord;
            if ((size_t) z < zs.chordNotes.size())
                n.chordNotes = zs.chordNotes[(size_t) z];
            n.chordCents.assign (n.chordNotes.size(), 0.0f);
            if ((size_t) z < zs.chordInfo.size() && zs.chordInfo[(size_t) z].valid())   // 0.37.0: a chord take's chord
            {
                n.chord = zs.chordInfo[(size_t) z];
                n.chordCents.clear();
            }
        }
        // level, for the list and the log
        float peak = 0.0f;
        double ss = 0.0;
        const int m = std::min (n.end, n.attack + (int) (0.3 * zs.rate));
        for (int i = n.onset; i < n.end; ++i)
            peak = std::max (peak, std::abs (mono[(size_t) i]));
        for (int i = n.attack; i < m; ++i)
            ss += (double) mono[(size_t) i] * mono[(size_t) i];
        auto dB = [] (double g) { return g > 1.0e-6 ? (float) (20.0 * std::log10 (g)) : -120.0f; };
        n.peakDb = dB (peak);
        n.levelDb = dB (std::sqrt (ss / std::max (1, m - n.attack)));
        analysis.notes.push_back (std::move (n));
    }
    return true;
}
} // namespace sc
