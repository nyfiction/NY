#include "GrooveParser.h"
#include "../Engine/ZoneKinds.h"
#include "../Text.h"
#include <SampleCore/Json.h>
#include "../AddOns.h"
#include "../Presets.h"
#include <algorithm>
#include "GrooveFiles.h"   // generated at build time from Grooves/*.json (CMake: jung_embed_files)

namespace jung
{
namespace json = samplecore::json;

namespace
{
    float velocityFor (char c)
    {
        switch (c)
        {
            case 'X': return 1.0f;
            case 'x': return 0.8f;
            case 'o': return 0.6f;
            case 'g': return 0.35f;
            default:  return -1.0f;
        }
    }

    std::string cleaned (const std::string& s) { return text::without (s, " |\t\n\r"); }

    int sliceFor (char c)
    {
        if (c >= '0' && c <= '9') return (int) (c - '0');
        if (c >= 'a' && c <= 'v') return 10 + (int) (c - 'a');
        return -1;
    }

    // A member as text ("" for none or null; a number as its digits), or `fallback` when the object has no such member
    std::string textOf (const json::Value& obj, std::string_view key, const std::string& fallback = {})
    {
        if (! obj.has (key))
            return fallback;
        const auto& v = obj.get (key);
        if (v.isText()) return v.text();
        if (v.isWhole()) return std::to_string (v.whole());
        if (v.isFlag()) return v.flag() ? "true" : "false";
        if (v.isReal()) return text::trim (json::toText (v, 15));
        return {};
    }
    // A member as a number, or `fallback` when the object has no such member (text is read as a number)
    double numberOf (const json::Value& obj, std::string_view key, double fallback)
    {
        if (! obj.has (key))
            return fallback;
        const auto& v = obj.get (key);
        return v.isText() ? text::toDouble (v.text()) : v.number();
    }
    int intOf (const json::Value& v) { return v.isText() ? text::toInt (v.text()) : (int) v.whole(); }
    int intOf (const json::Value& obj, std::string_view key, int fallback) { return obj.has (key) ? intOf (obj.get (key)) : fallback; }
    std::string num (int n) { return std::to_string (n); }

// The bass line (0.29.0). Lanes, one character per step like the drum lanes:
//   "B" (and "B+", "B++": notes the mod wheel brings in)
//        X x o g  a note starts (velocity as for drums)     S s  a note that SLIDES from the previous
//        -        the note goes on (holds)                   .    rest
//   "Bn" the note's scale degree, 1..7 (where a note starts; default 1)
//   "Bo" its octave: _ two down, - one down, . (or 0) the register's, + one up, ^ two up
//   "Ba" an accidental: b flat, # sharp (chromatic passing notes)
//   "Bk" (0.89.0) a zone kind the note asks for, where the bass's sample has it (zone scheme 2, else an ordinary
//        note): f fall, r rise, l slide, h harmonic, c chord (a double stop: the chord zone nearest the note);
//        0.91.0: a chord of one interval: m minor 3rd, M major 3rd, 4 fourth, 5 fifth (any chord if the sample has none)
// Pattern fields: "bassScale" (minor, major, dorian, phrygian, mixolydian, lydian, harmonic,
// locrian; default minor) and "bassLow" (the register: the lowest root, a MIDI note, default 28).
bool parseBass (const json::Value& pv, const json::Value& lanes, Pattern& p, int length, double stepLength,
                const std::string& where, std::string& error)
{
    const auto scale = textOf (pv, "bassScale", "minor");
    bool known = false;
    for (int s = 0; s < 8; ++s)
        if (scale == scaleName ((Scale) s))
        {
            p.bassScale = (Scale) s;
            known = true;
        }
    if (! known)
    {
        error = where + "unknown \"bassScale\" " + scale;
        return false;
    }
    p.bassLow = intOf (pv, "bassLow", 28);
    if (p.bassLow < 12 || p.bassLow > 72)
    {
        error = where + "\"bassLow\" must be 12..72";
        return false;
    }

    auto lane = [&] (const char* key, std::string& out) -> bool
    {
        if (! lanes.has (key))
            return true;
        out = cleaned (textOf (lanes, key));
        if ((int) out.size() != length)
        {
            error = where + "lane \"" + key + "\" has " + num ((int) out.size()) + " steps, expected " + num (length);
            return false;
        }
        return true;
    };
    std::string degrees, octaves, accidentals, kinds;
    if (! lane ("Bn", degrees) || ! lane ("Bo", octaves) || ! lane ("Ba", accidentals) || ! lane ("Bk", kinds))
        return false;

    for (const auto& prop : lanes.members())
    {
        const auto& key = prop.first;
        if (text::startsWith (key, "B") && key != "B" && key != "B+" && key != "B++" && key != "Bn" && key != "Bo" && key != "Ba" && key != "Bk")
        {
            error = where + "bad lane \"" + key + "\" (bass lanes: B, B+, B++, Bn, Bo, Ba, Bk)";
            return false;
        }
    }

    for (int layer = 0; layer <= 2; ++layer)
    {
        const char* key = layer == 0 ? "B" : layer == 1 ? "B+" : "B++";
        std::string hits;
        if (! lane (key, hits))
            return false;
        for (int i = 0; i < (int) hits.size(); ++i)
        {
            const auto c = hits[i];
            if (c == '.' || c == '-')
                continue;   // a hold with no note before it is a rest
            const bool slide = c == 'S' || c == 's';
            const float vel = slide ? (c == 'S' ? 0.8f : 0.6f) : velocityFor (c);
            if (vel < 0.0f)
            {
                error = where + "lane \"" + key + "\": unknown character '" + std::string (1, c) + "'";
                return false;
            }
            BassStep b;
            b.pos = i * stepLength;
            b.velocity = vel;
            b.layer = layer;
            b.glide = slide;
            int steps = 1;
            while (i + steps < (int) hits.size() && hits[(size_t) (i + steps)] == '-')
                ++steps;
            b.length = steps * stepLength;
            if (! degrees.empty() && degrees[i] != '.')
            {
                if (degrees[i] < '1' || degrees[i] > '7')
                {
                    error = where + "lane \"Bn\": degrees are 1..7";
                    return false;
                }
                b.degree = (int) (degrees[i] - '1');
            }
            if (! octaves.empty())
            {
                switch (octaves[i])
                {
                    case '_': b.octave = -2; break;
                    case '-': b.octave = -1; break;
                    case '.': case '0': b.octave = 0; break;
                    case '+': b.octave = 1; break;
                    case '^': b.octave = 2; break;
                    default:
                        error = where + "lane \"Bo\": octaves are _ - . + ^";
                        return false;
                }
            }
            if (! kinds.empty() && kinds[i] != '.')   // 0.89.0
            {
                b.kind = zonekind::fromLaneChar ((char) kinds[i]);
                b.chordInterval = zonekind::chordIntervalOf ((char) kinds[i]);
                if (b.kind == zonekind::none)
                {
                    error = where + "lane \"Bk\": kinds are f r l h c, or a chord's interval m M 4 5";
                    return false;
                }
            }
            if (! accidentals.empty())
                b.accidental = accidentals[i] == 'b' ? -1 : accidentals[i] == '#' ? 1 : 0;
            // Written on the same step as a kick or snare: it moves with that hit under polyrhythm.
            if (layer == 0)
                for (const auto& s : p.steps)
                    if (s.layer == 0 && (s.voice == 0 || s.voice == 1) && std::abs (s.pos - b.pos) < 1.0e-6
                        && (b.lockVoice < 0 || s.voice == 0))
                    {
                        b.lockVoice = s.voice;
                        b.lockVelocity = s.velocity;
                    }
            p.bass.push_back (b);
        }
    }
    std::stable_sort (p.bass.begin(), p.bass.end(), [] (const BassStep& a, const BassStep& b) { return a.pos < b.pos; });
    return true;
}

// Reads one meter's 12 patterns ("patterns" array) into `out`.
bool parsePatterns (const json::Value& list, int numerator, int denominator, int resolution,
                    std::array<Pattern, numPatterns>& out, const std::string& prefix, std::string& error)
{
    const auto* patterns = list.isList() ? &list.items() : nullptr;
    if (patterns == nullptr || patterns->empty() || patterns->size() > (size_t) numPatterns)
    {
        error = prefix + "\"patterns\" must hold 1 to 12 patterns";
        return false;
    }

    for (int pi = 0; pi < (int) patterns->size(); ++pi)
    {
        const auto& pv = (*patterns)[(size_t) pi];
        auto& p = out[(size_t) pi];
        const std::string where = prefix + "pattern " + num (pi + 1) + ": ";
        p.name = textOf (pv, "name", "Pattern " + num (pi + 1));
        p.numerator = numerator;
        p.denominator = denominator;
        p.role = roleOf (pi);
        p.bars = intOf (pv, "bars", 1);
        if (p.bars < 1 || p.bars > 16)
        {
            error = where + "bars must be 1..16";
            return false;
        }
        const auto style = textOf (pv, "pressure", "busy");
        if (style == "rolls") p.pressure = PressureStyle::rolls;
        else if (style == "double") p.pressure = PressureStyle::doubleTime;
        else if (style != "busy")
        {
            error = where + "\"pressure\" must be busy, rolls or double";
            return false;
        }
        const auto poly = textOf (pv, "poly", "triplets");
        if (poly == "quintuplets") p.poly = PolyKind::quintuplets;
        else if (poly != "triplets")
        {
            error = where + "\"poly\" must be triplets or quintuplets";
            return false;
        }
        if (const auto& voices = pv.get ("rollVoices"); voices.isList())
        {
            p.rollVoices = 0;
            for (const auto& v : voices.items())
                if (const int voice = intOf (v); voice >= 1 && voice <= 8)
                    p.rollVoices = (uint8_t) (p.rollVoices | (1u << (voice - 1)));
        }
        const int length = p.bars * resolution;
        const double stepLength = p.barLength() / resolution;

        const auto* lanes = pv.get ("lanes").isObject() ? &pv.get ("lanes") : nullptr;
        if (lanes == nullptr)
        {
            error = where + "missing \"lanes\"";
            return false;
        }

        for (const auto& lane : lanes->members())
        {
            const auto& key = lane.first;
            if (text::endsWith (key, "s") || text::startsWith (key, "B"))
                continue;   // slice strings are read with their hit lane; bass lanes below
            const int voice = text::toInt (text::keepOnly (key, "0123456789"));
            auto bare = key;
            while (! bare.empty() && bare.back() == '+') bare.pop_back();
            const int layer = (int) (key.size() - bare.size());
            if (voice < 1 || voice > 8 || layer > 2 || bare != num (voice))
            {
                error = where + "bad lane \"" + key + "\" (use 1..8, optionally followed by + or ++)";
                return false;
            }
            const auto hits = cleaned (textOf (*lanes, key));
            if ((int) hits.size() != length)
            {
                error = where + "lane \"" + key + "\" has " + num ((int) hits.size()) + " steps, expected "
                        + num (length);
                return false;
            }
            std::string slices;
            if (lanes->has (key + "s"))
            {
                slices = cleaned (textOf (*lanes, key + "s"));
                if ((int) slices.size() != length)
                {
                    error = where + "slice lane \"" + key + "s\" has the wrong length";
                    return false;
                }
            }

            for (int i = 0; i < length; ++i)
            {
                const auto c = hits[i];
                if (c == '.')
                    continue;
                const float vel = velocityFor (c);
                if (vel < 0.0f)
                {
                    error = where + "lane \"" + key + "\": unknown character '" + std::string (1, c) + "'";
                    return false;
                }
                Step s;
                s.pos = i * stepLength;
                s.voice = voice - 1;
                s.velocity = vel;
                s.layer = layer;
                s.accent = c == 'X';
                s.slice = slices.empty() ? -1 : sliceFor (slices[(size_t) i]);
                p.steps.push_back (s);
            }
        }
        // Time order; hits on the same step in voice order, then layer, whatever the lane order in
        // the file (it matters for choke groups: a closed and an open hat on one step = open rings).
        std::stable_sort (p.steps.begin(), p.steps.end(), [] (const Step& a, const Step& b)
        {
            if (std::abs (a.pos - b.pos) > 1.0e-9) return a.pos < b.pos;
            if (a.voice != b.voice) return a.voice < b.voice;
            return a.layer < b.layer;
        });

        if (! parseBass (pv, *lanes, p, length, stepLength, where, error))
            return false;
    }

    // Patterns not given stay silent, but keep the meter.
    for (int pi = (int) patterns->size(); pi < numPatterns; ++pi)
    {
        out[(size_t) pi].name = "(empty)";
        out[(size_t) pi].numerator = numerator;
        out[(size_t) pi].denominator = denominator;
    }
    return true;
}

bool parseMeter (const json::Value& meter, int& numerator, int& denominator, std::string& error)
{
    if (meter.isList() && meter.size() == 2)
    {
        numerator = intOf (meter.at (0));
        denominator = intOf (meter.at (1));
    }
    if (numerator < 1 || numerator > 32 || (denominator != 1 && denominator != 2 && denominator != 4
                                            && denominator != 8 && denominator != 16))
    {
        error = "bad meter " + num (numerator) + "/" + num (denominator);
        return false;
    }
    return true;
}

bool parseResolution (const json::Value& obj, int& resolution, std::string& error)
{
    resolution = intOf (obj, "resolution", 16);
    if (resolution < 1 || resolution > 96)
    {
        error = "bad resolution " + num (resolution);
        return false;
    }
    return true;
}
} // namespace


std::unique_ptr<Groove> parseGroove (const std::string& text, std::string& error)
{
    std::string problem;
    const auto parsed = json::parse (text, &problem);
    if (! parsed || ! parsed->isObject())
    {
        error = "not valid JSON: " + (parsed ? std::string ("not an object") : problem);
        return nullptr;
    }
    const auto& root = *parsed;

    auto g = std::make_unique<Groove>();
    g->id = textOf (root, "id");
    g->name = textOf (root, "name");
    g->bpm = numberOf (root, "bpm", 174.0);
    g->json = text;
    if (g->id.empty() || g->name.empty())
    {
        error = "a Groove needs an \"id\" and a \"name\"";
        return nullptr;
    }

    int numerator = 4, denominator = 4, resolution = 16;
    if (! parseMeter (root.get ("meter"), numerator, denominator, error) || ! parseResolution (root, resolution, error))
        return nullptr;

    if (! parsePatterns (root.get ("patterns"), numerator, denominator, resolution, g->patterns, {}, error))
        return nullptr;

    // 0.25.0: the same patterns for other meters.
    //   "meters": [ { "meter": [3, 4], "resolution": 12, "patterns": [ ...12 patterns... ] }, ... ]
    for (const auto& mv : root.get ("meters").items())
    {
        MeterSet set;
        int res = 16;
        if (! mv.isObject() || ! mv.has ("meter"))
        {
            error = "every entry of \"meters\" needs a \"meter\"";
            return nullptr;
        }
        if (! parseMeter (mv.get ("meter"), set.numerator, set.denominator, error) || ! parseResolution (mv, res, error))
            return nullptr;
        const std::string prefix = "meter " + num (set.numerator) + "/" + num (set.denominator) + ", ";
        if (g->meterSetFor (set.numerator, set.denominator) >= 0
            || (set.numerator == numerator && set.denominator == denominator))
        {
            error = prefix + "given twice";
            return nullptr;
        }
        if (! parsePatterns (mv.get ("patterns"), set.numerator, set.denominator, res, set.patterns, prefix, error))
            return nullptr;
        g->otherMeters.push_back (std::move (set));
    }
    return g;
}

const std::vector<FactoryGroove>& factoryGrooves()
{
    static const std::vector<FactoryGroove> list = []
    {
        std::vector<std::pair<std::string, FactoryGroove>> found;
        for (const auto& f : groovefiles::all())
        {
            std::string body (f.data, f.size);
            const auto root = json::parse (body);
            found.push_back ({ f.name, { root ? textOf (*root, "id") : std::string(), root ? textOf (*root, "name") : std::string(), body } });
        }
        std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<FactoryGroove> out;
        for (auto& f : found)
            if (! catalog::publicOnly() || std::any_of (factoryPresets().begin(), factoryPresets().end(),
                                                        [&f] (const Preset& p) { return f.second.id == p.groove; }))
                out.push_back (f.second);   // 1.7.0: the downloads: only their presets' Grooves
        for (const auto& pack : addons::installed())   // 1.7.1: the Grooves of the add-on packs installed
            for (const auto& g : pack.grooves)
                out.push_back ({ g.id, g.name, g.json });
        return out;
    }();
    return list;
}

const FactoryGroove* findFactoryGroove (const std::string& id)
{
    for (const auto& g : factoryGrooves())
        if (g.id == id)
            return &g;
    return nullptr;
}

bool sameGrooveButName (const std::string& a, const std::string& b)
{
    auto va = json::parse (a), vb = json::parse (b);
    if (! va || ! vb || ! va->isObject() || ! vb->isObject())
        return false;
    va->set ("name", vb->get ("name"));
    return json::toText (*va, 15) == json::toText (*vb, 15);
}
} // namespace jung
