#include "ToneCore/Targets.h"
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace tonecore
{
namespace
{
    // Electric (ToneCore 1.0.0): the four basses the owner approved by ear, measured as Jung 0.116.0 plays them (JungTool tone:
    // verse 1 + chorus 1 of the preset, the bass on E, Out 9 alone; 2026-12-06), each region's level relative to the whole:
    //
    //   region          Meter Maid   Specta Funk   Tower of Shower   Brand New Bag
    //   sub (<45 Hz)       -20.5        -12.1           -12.0            -12.3
    //   bass (45-140)       -0.9         -1.7            -1.4             -1.3
    //   mud (140-450)       -7.7         -5.9            -7.0             -7.0
    //   low mid (450-700)  -24.4        -29.4           -23.7            -25.4
    //   presence (0.7-1.4k)-28.9        -34.7           -29.7            -33.8
    //   twang (1.4-3.6k)   -35.5        -47.4           -48.9            -51.5
    //   top (>3.6k)        -74.8        -73.6           -80.1            -85.8
    //
    // (Meter Maid: the Jazzbang through an amp simulator after its mud fix, 0.111.0; Specta Funk: the owner's Specta
    // after its EQ, 0.109.0; Tower of Shower: the owner's P-Bass with fingers, EQ'd in 0.113.0; Brand New Bag: the same
    // P-Bass, darker.) Each range = their span, 1.5 dB wider either side; the shape = their bands' mean.
    std::vector<Region> regionsOf (std::array<double, 14> r)   // min, max per region (sub, bass, mud, low mid, presence, twang, top)
    {
        return {
            { RegionId::sub,      "sub (under 45 Hz)",           17.0,    45.0, r[0],  r[1] },
            { RegionId::bass,     "bass (45-140 Hz)",            45.0,   140.0, r[2],  r[3] },
            { RegionId::mud,      "mud (low mids, 140-450 Hz)", 140.0,   450.0, r[4],  r[5] },
            { RegionId::lowMid,   "low mid (450-700 Hz)",       450.0,   700.0, r[6],  r[7] },
            { RegionId::presence, "presence (700 Hz-1.4 kHz)",  700.0,  1400.0, r[8],  r[9] },
            { RegionId::twang,    "twang (1.4-3.6 kHz)",       1400.0,  3600.0, r[10], r[11] },
            { RegionId::top,      "top (above 3.6 kHz)",       3600.0, 20000.0, r[12], r[13] },
        };
    }

    TargetSet makeElectric()
    {
        TargetSet t;
        t.regions = regionsOf ({ -22.0, -10.5, -3.2, 0.0, -9.2, -4.4, -30.9, -22.2, -36.2, -27.4, -53.0, -34.0, -87.3, -72.1 });
        t.shape = { -32.7, -29.5, -26.2, -14.5, -11.8, -10.6, -5.5, -8.9, -7.4, -8.5, -14.0, -18.2, -21.2, -23.4,
                    -27.2, -30.7, -33.1, -38.4, -43.8, -47.6, -50.9, -58.6, -68.8, -79.5, -87.0, -93.3, -98.1, -103.2 };
        return t;
    }

    // Fretless: the presets Flats Push (the owner's flatwound fretless, Extra), Pushy, Produce and Fretless Fusion (the
    // owner's Boutique, bridge) and Jazzstep (the flatwound fretless, steady takes), measured the same way:
    //   sub -12.9 -15.3 -12.5 -17.9 -12.3; bass -1.6 -1.8 -1.7 -1.9 -2.0; mud -6.0 -5.2 -5.7 -4.7 -5.2;
    //   low mid -25.1 -24.7 -27.0 -21.9 -24.4; presence -33.7 -32.4 -35.4 -30.3 -34.9; twang -47.8 -38.8 -45.6 -42.1 -44.1;
    //   top -63.9 -60.2 -64.7 -63.2 -67.2 (more top than a flatwound electric: the fretless "mwah" and the fingers).
    TargetSet makeFretless()
    {
        TargetSet t;
        t.regions = regionsOf ({ -19.4, -10.8, -3.5, 0.0, -7.5, -3.2, -28.5, -20.4, -36.9, -28.8, -49.3, -37.3, -68.7, -58.7 });
        t.shape = { -33.0, -28.5, -24.4, -14.6, -13.8, -10.7, -5.6, -11.1, -7.6, -7.7, -12.1, -13.9, -16.8, -20.2,
                    -26.1, -29.0, -34.1, -40.6, -46.8, -46.3, -49.0, -52.9, -58.8, -64.9, -72.1, -76.5, -82.3, -87.0 };
        return t;
    }

    // Upright: Big Apple (a jazz upright played pizzicato, EQ'd for twang at the owner's request; a private preset plays the
    // same bass), the only one so far: its levels +-2.5 dB. sub -23.9, bass -0.5, mud -10.5, low mid -20.0,
    // presence -21.1, twang -28.3, top -31.9 (the string's attack and the fingers carry far up).
    TargetSet makeUpright()
    {
        TargetSet t;
        t.regions = regionsOf ({ -26.4, -21.4, -3.0, 0.0, -13.0, -8.0, -22.5, -17.5, -23.6, -18.6, -30.8, -25.8, -34.4, -29.4 });
        t.shape = { -38.3, -37.7, -36.3, -24.5, -12.6, -6.4, -5.1, -7.0, -10.4, -13.8, -18.2, -20.9, -18.3, -20.1,
                    -21.8, -24.7, -25.4, -25.4, -27.1, -30.7, -34.6, -38.4, -39.0, -38.8, -40.9, -38.5, -37.5, -39.4 };
        return t;
    }
}

const Region& TargetSet::region (RegionId id) const
{
    for (const auto& r : regions)
        if (r.id == id)
            return r;
    throw std::logic_error ("tonecore: no such region");
}

const TargetSet& targets (Instrument i)
{
    static const TargetSet electric = makeElectric(), fretless = makeFretless(), upright = makeUpright();
    switch (i)
    {
        case Instrument::fretlessBass: return fretless;
        case Instrument::uprightBass: return upright;
        case Instrument::electricBass: break;
    }
    return electric;
}

const char* instrumentName (Instrument i)
{
    switch (i)
    {
        case Instrument::fretlessBass: return "Fretless bass";
        case Instrument::uprightBass: return "Upright bass";
        case Instrument::electricBass: break;
    }
    return "Electric bass";
}

Instrument guessInstrument (const std::string& name)
{
    std::string n;
    for (char c : name)
        n += (char) std::tolower ((unsigned char) c);
    if (n.find ("fretless") != std::string::npos)
        return Instrument::fretlessBass;
    for (const char* w : { "upright", "double bass", "contrabass", "contrebasse", "acoustic bass", "pizz" })
        if (n.find (w) != std::string::npos)
            return Instrument::uprightBass;
    return Instrument::electricBass;
}

const Region& region (Instrument i, RegionId id) { return targets (i).region (id); }

TargetSet targetsAround (const Profile& ref, Instrument i, double half)
{
    auto t = targets (i);
    for (auto& r : t.regions)
    {
        const double v = ref.regionDb (r.lowHz, r.highHz);
        r.minDb = v - half;
        r.maxDb = v + half;
    }
    t.shape = ref.bandDb;
    return t;
}

double clarityMinDb (Instrument) { return -6.0; }   // PROVISIONAL

std::vector<RegionCheck> check (const Profile& p, Instrument i) { return check (p, targets (i)); }

std::vector<RegionCheck> check (const Profile& p, const TargetSet& t)
{
    std::vector<RegionCheck> out;
    for (const auto& r : t.regions)
    {
        RegionCheck c { r.id, r.name, p.regionDb (r.lowHz, r.highHz), r.minDb, r.maxDb };
        if (c.db > r.maxDb) { c.status = Status::high; c.offBy = c.db - r.maxDb; }
        else if (c.db < r.minDb) { c.status = Status::low; c.offBy = c.db - r.minDb; }
        out.push_back (c);
    }
    return out;
}
} // namespace tonecore
