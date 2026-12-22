#include "GrooveModel.h"
#include "../Engine/ZoneKinds.h"
#include "GrooveParser.h"
#include "../Text.h"
#include <SampleCore/Files.h>
#include <SampleCore/Json.h>
#include <cstdio>

namespace jung
{
namespace json = samplecore::json;

namespace
{
    std::string rests (int n) { return std::string ((size_t) std::max (0, n), '.'); }
    std::string repeated (const char* s, int n) { std::string r; for (int i = 0; i < n; ++i) r += s; return r; }

    std::string cleaned (const std::string& s) { return text::without (s, " |\t\n\r"); }

    // "x...x...|x...x..." : bars separated by '|'
    std::string withBars (const std::string& s, int resolution)
    {
        std::vector<std::string> bars;
        for (size_t i = 0; i < s.size(); i += (size_t) resolution)
            bars.push_back (s.substr (i, (size_t) resolution));
        return text::join (bars, "|");
    }

    bool hasAny (const std::string& s, const char* chars) { return s.find_first_of (chars) != std::string::npos; }
    bool hasHits (const std::string& s) { return hasAny (s, "Xxog"); }

    std::string jsonText (const std::string& s) { return json::toText (json::Value (s)); }

    int indexIn (const std::vector<std::string>& names, const std::string& name)
    {
        const auto at = std::find (names.begin(), names.end(), name);
        return at == names.end() ? -1 : (int) (at - names.begin());
    }

    // as GrooveParser reads members (text, or a number's digits; the fallback when missing)
    std::string textOf (const json::Value& obj, std::string_view key, const std::string& fallback = {})
    {
        if (! obj.has (key))
            return fallback;
        const auto& v = obj.get (key);
        if (v.isText()) return v.text();
        if (v.isWhole()) return std::to_string (v.whole());
        if (v.isReal()) return text::trim (json::toText (v, 15));
        return {};
    }
    int intOf (const json::Value& v) { return v.isText() ? text::toInt (v.text()) : (int) v.whole(); }
    int intOf (const json::Value& obj, std::string_view key, int fallback) { return obj.has (key) ? intOf (obj.get (key)) : fallback; }
    std::string str (const std::string& s, int from, int to) { return from >= (int) s.size() ? std::string() : s.substr ((size_t) from, (size_t) std::max (0, to - from)); }
} // namespace

namespace
{
    void readGrids (const json::Value& patternList, int resolution, std::array<PatternGrid, numPatterns>& out)
    {
        for (int p = 0; p < numPatterns; ++p)
        {
            auto& grid = out[(size_t) p];
            const auto& pv = patternList.at ((size_t) p);
            grid.name = pv.isObject() ? textOf (pv, "name", "Pattern " + std::to_string (p + 1)) : "(empty)";
            grid.bars = pv.isObject() ? intOf (pv, "bars", 1) : 1;
            grid.pressure = std::max (0, indexIn (GrooveModel::pressureNames(), textOf (pv, "pressure", "busy")));
            grid.poly = std::max (0, indexIn (GrooveModel::polyNames(), textOf (pv, "poly", "triplets")));
            grid.rollVoices.clear();
            for (const auto& v : pv.get ("rollVoices").items())
                grid.rollVoices.push_back (intOf (v));
            const int n = grid.bars * resolution;
            for (auto& layer : grid.lanes)
                for (auto& lane : layer)
                    lane = rests (n);
            for (auto& s : grid.slices)
                s = {};
            for (auto& b : grid.bass)
                b = rests (n);
            grid.bassDegrees = grid.bassOctaves = grid.bassAccidentals = grid.bassKinds = {};
            grid.bassScale = std::max (0, indexIn (GrooveModel::scaleNames(), textOf (pv, "bassScale", "minor")));
            grid.bassLow = pv.isObject() ? intOf (pv, "bassLow", 28) : 28;
            if (const auto& lanes = pv.get ("lanes"); lanes.isObject())
                for (const auto& lane : lanes.members())
                {
                    const auto& key = lane.first;
                    if (text::startsWith (key, "B"))
                    {
                        const auto value = cleaned (textOf (lanes, key));
                        if (key == "B") grid.bass[0] = value;
                        else if (key == "B+") grid.bass[1] = value;
                        else if (key == "B++") grid.bass[2] = value;
                        else if (key == "Bn") grid.bassDegrees = value;
                        else if (key == "Bo") grid.bassOctaves = value;
                        else if (key == "Ba") grid.bassAccidentals = value;
                        else if (key == "Bk") grid.bassKinds = value;   // 0.89.0
                        continue;
                    }
                    const int voice = text::toInt (text::keepOnly (key, "0123456789")) - 1;
                    if (voice < 0 || voice > 7)
                        continue;
                    if (text::endsWith (key, "s"))
                        grid.slices[(size_t) voice] = cleaned (textOf (lanes, key));
                    else
                    {
                        size_t bare = key.size();
                        while (bare > 0 && key[bare - 1] == '+') --bare;
                        const int layer = (int) (key.size() - bare);
                        if (layer < PatternGrid::numLayers)
                            grid.lanes[(size_t) layer][(size_t) voice] = cleaned (textOf (lanes, key));
                    }
                }
        }
    }

    void readMeter (const json::Value& meter, int& num, int& den)
    {
        if (meter.isList() && meter.size() == 2)
        {
            num = intOf (meter.at (0));
            den = intOf (meter.at (1));
        }
    }

    std::string patternsJson (const std::array<PatternGrid, numPatterns>& patterns, int resolution, const std::string& indent)
    {
        std::string out;
        for (int p = 0; p < numPatterns; ++p)
        {
            const auto& grid = patterns[(size_t) p];
            std::vector<std::string> lanes;
            for (int layer = 0; layer < PatternGrid::numLayers; ++layer)
                for (int v = 0; v < 8; ++v)
                {
                    const auto& s = grid.lanes[(size_t) layer][(size_t) v];
                    if (! hasHits (s))
                        continue;
                    const auto key = std::to_string (v + 1) + repeated ("+", layer);
                    lanes.push_back (indent + "    " + jsonText (key) + ": " + jsonText (withBars (s, resolution)));
                    if (layer == 0 && hasAny (grid.slices[(size_t) v], "0123456789abcdefghijklmnopqrstuv"))
                        lanes.push_back (indent + "    " + jsonText (key + "s") + ": " + jsonText (withBars (grid.slices[(size_t) v], resolution)));
                }
            // The bass (0.29.0): its lanes after the drums', and the note strings when it has notes.
            bool hasBass = false;
            for (int layer = 0; layer < PatternGrid::numLayers; ++layer)
                if (hasAny (grid.bass[(size_t) layer], "XxogSs"))
                {
                    hasBass = true;
                    lanes.push_back (indent + "    " + jsonText ("B" + repeated ("+", layer)) + ": "
                                     + jsonText (withBars (grid.bass[(size_t) layer], resolution)));
                }
            if (hasBass)
                for (const auto& [key, s] : { std::pair<const char*, const std::string*> { "Bn", &grid.bassDegrees },
                                              { "Bo", &grid.bassOctaves }, { "Ba", &grid.bassAccidentals },
                                              { "Bk", &grid.bassKinds } })
                    if ((int) s->size() == grid.bars * resolution && hasAny (*s, "1234567_-+^b#frlhcmM45"))
                        lanes.push_back (indent + "    " + jsonText (key) + ": " + jsonText (withBars (*s, resolution)));
            std::string extras;
            if (grid.bassScale != 0)
                extras += ", \"bassScale\": " + jsonText (GrooveModel::scaleNames()[(size_t) grid.bassScale]);
            if (grid.bassLow != 28)
                extras += ", \"bassLow\": " + std::to_string (grid.bassLow);
            if (grid.pressure != 0)
                extras += ", \"pressure\": " + jsonText (GrooveModel::pressureNames()[(size_t) grid.pressure]);
            if (grid.poly != 0)
                extras += ", \"poly\": " + jsonText (GrooveModel::polyNames()[(size_t) grid.poly]);
            if (! grid.rollVoices.empty())
            {
                std::vector<std::string> v;
                for (int r : grid.rollVoices)
                    v.push_back (std::to_string (r));
                extras += ", \"rollVoices\": [" + text::join (v, ", ") + "]";
            }
            out += indent + "{ \"name\": " + jsonText (grid.name) + ", \"bars\": " + std::to_string (grid.bars) + extras + ", \"lanes\": {"
                 + (lanes.empty() ? std::string() : "\n" + text::join (lanes, ",\n") + " ")
                 + "} }" + (p + 1 < numPatterns ? "," : "") + "\n";
        }
        return out;
    }
} // namespace

std::optional<GrooveModel> GrooveModel::fromJson (const std::string& source, std::string& error)
{
    if (parseGroove (source, error) == nullptr)   // the parser validates everything
        return std::nullopt;

    const auto root = json::parse (source).value_or (json::Value());
    GrooveModel m;
    m.id = textOf (root, "id");
    m.name = textOf (root, "name");
    m.bpm = root.has ("bpm") ? (root.get ("bpm").isText() ? text::toDouble (root.get ("bpm").text()) : root.get ("bpm").number()) : 174.0;
    m.meterSets.clear();
    MeterGrids main;
    readMeter (root.get ("meter"), main.numerator, main.denominator);
    main.resolution = intOf (root, "resolution", 16);
    readGrids (root.get ("patterns"), main.resolution, main.patterns);
    m.meterSets.push_back (main);
    for (const auto& mv : root.get ("meters").items())
    {
        MeterGrids set;
        readMeter (mv.get ("meter"), set.numerator, set.denominator);
        set.resolution = intOf (mv, "resolution", 16);
        readGrids (mv.get ("patterns"), set.resolution, set.patterns);
        m.meterSets.push_back (set);
    }
    m.activeSet = 0;
    m.numerator = main.numerator;
    m.denominator = main.denominator;
    m.resolution = main.resolution;
    m.patterns = main.patterns;
    return m;
}

MeterGrids GrooveModel::snapshot (int set) const
{
    if (set == activeSet)
        return { numerator, denominator, resolution, patterns };
    return meterSets[(size_t) std::clamp (set, 0, numMeterSets() - 1)];
}

int GrooveModel::findMeter (int num, int den) const
{
    for (int i = 0; i < numMeterSets(); ++i)
    {
        const auto& m = i == activeSet ? MeterGrids { numerator, denominator, resolution, {} } : meterSets[(size_t) i];
        if (m.numerator == num && m.denominator == den)
            return i;
    }
    return -1;
}

void GrooveModel::selectMeter (int set)
{
    set = std::clamp (set, 0, numMeterSets() - 1);
    if (set == activeSet)
        return;
    meterSets[(size_t) activeSet] = snapshot (activeSet);
    activeSet = set;
    const auto& m = meterSets[(size_t) set];
    numerator = m.numerator;
    denominator = m.denominator;
    resolution = m.resolution;
    patterns = m.patterns;
}

int GrooveModel::addMeter (int num, int den)
{
    if (const int existing = findMeter (num, den); existing >= 0)
        return existing;
    const auto main = snapshot (0);
    const int perBeat = std::max (1, main.resolution / std::max (1, main.numerator));
    MeterGrids set;
    set.numerator = num;
    set.denominator = den;
    set.resolution = perBeat * num;
    // 1.5.0: an x/8 meter shorter than an x/4 main set (7/8, 5/8): time comes out of the middle of the bar, so its start
    // and its whole last beat (fills, pickups) stay, as in the factory Grooves: beats up to the last, half of the one
    // before it, the last. 7/8 from 4/4 = 2 + 3 + 2 eighths (snares on 3 and 6), 5/8 = 3 + 2 (the snare on 4).
    const int eighth = perBeat / 2;
    const bool fromMiddle = den == 8 && main.denominator == 4 && perBeat % 2 == 0 && num >= 3 && num < 2 * main.numerator;
    if (fromMiddle)
        set.resolution = eighth * num;
    auto fit = [&] (const std::string& s, int bars)
    {
        if (s.empty())
            return s;
        std::string r;
        if (fromMiddle)
        {
            for (int bar = 0; bar < bars; ++bar)
            {
                const int at = bar * main.resolution, end = at + main.resolution;
                const int lead = (num - 2 - num % 2) * eighth;                    // whole beats before
                r += str (s, at, at + lead);
                if (num % 2 == 1)
                    r += str (s, end - 2 * perBeat, end - 2 * perBeat + eighth);   // half of the last but one
                r += str (s, end - perBeat, end);
            }
            return r;
        }
        for (int bar = 0; bar < bars; ++bar)
            for (int beat = 0; beat < num; ++beat)
            {
                const int src = std::min (beat, main.numerator - 1);
                r += str (s, bar * main.resolution + src * perBeat, bar * main.resolution + (src + 1) * perBeat);
            }
        return r;
    };
    for (int p = 0; p < numPatterns; ++p)
    {
        const auto& from = main.patterns[(size_t) p];
        auto& to = set.patterns[(size_t) p];
        to = from;
        for (int l = 0; l < PatternGrid::numLayers; ++l)
            for (int v = 0; v < 8; ++v)
                to.lanes[(size_t) l][(size_t) v] = fit (from.lanes[(size_t) l][(size_t) v], from.bars);
        for (int v = 0; v < 8; ++v)
            to.slices[(size_t) v] = fit (from.slices[(size_t) v], from.bars);
        for (int l = 0; l < PatternGrid::numLayers; ++l)
            to.bass[(size_t) l] = fit (from.bass[(size_t) l], from.bars);
        to.bassDegrees = fit (from.bassDegrees, from.bars);
        to.bassOctaves = fit (from.bassOctaves, from.bars);
        to.bassAccidentals = fit (from.bassAccidentals, from.bars);
        to.bassKinds = fit (from.bassKinds, from.bars);
    }
    meterSets.push_back (set);
    return numMeterSets() - 1;
}

std::string GrooveModel::toJson() const
{
    const auto main = snapshot (0);
    char bpmText[64];
    std::snprintf (bpmText, sizeof (bpmText), "%g", bpm);   // up to 6 significant digits, no trailing zeros
    auto n = [] (int v) { return std::to_string (v); };
    std::string out;
    out += "{\n  \"id\": " + jsonText (id) + ",\n  \"name\": " + jsonText (name) + ",\n"
         + "  \"bpm\": " + bpmText + ",\n"
         + "  \"meter\": [" + n (main.numerator) + ", " + n (main.denominator) + "],\n"
         + "  \"resolution\": " + n (main.resolution) + ",\n"
         + "  \"voices\": \"1 kick, 2 snare, 3 closed hat, 4 open hat, 5 ghost snare, 6 tom, 7 ride, 8 break\",\n"
         + "  \"patterns\": [\n" + patternsJson (main.patterns, main.resolution, "    ") + "  ]";
    if (numMeterSets() > 1)
    {
        out += ",\n  \"meters\": [\n";
        for (int i = 1; i < numMeterSets(); ++i)
        {
            const auto m = snapshot (i);
            out += "    { \"meter\": [" + n (m.numerator) + ", " + n (m.denominator) + "], \"resolution\": " + n (m.resolution)
                 + ", \"patterns\": [\n" + patternsJson (m.patterns, m.resolution, "      ") + "    ] }"
                 + (i + 1 < numMeterSets() ? "," : "") + "\n";
        }
        out += "  ]";
    }
    out += "\n}\n";
    return out;
}

char GrooveModel::cell (int pattern, int layer, int voice, int step) const
{
    const auto& s = patterns[(size_t) pattern].lanes[(size_t) layer][(size_t) voice];
    return step >= 0 && step < (int) s.size() ? s[(size_t) step] : '.';
}

void GrooveModel::setCell (int pattern, int layer, int voice, int step, char c)
{
    auto& s = patterns[(size_t) pattern].lanes[(size_t) layer][(size_t) voice];
    if (step < 0 || step >= (int) s.size())
        return;
    s[(size_t) step] = c;
    if (c == '.' && layer == 0)
        setSlice (pattern, voice, step, -1);
}

char GrooveModel::slice (int pattern, int voice, int step) const
{
    const auto& s = patterns[(size_t) pattern].slices[(size_t) voice];
    return step >= 0 && step < (int) s.size() ? s[(size_t) step] : '.';
}

void GrooveModel::setSlice (int pattern, int voice, int step, int sliceIndex)
{
    auto& s = patterns[(size_t) pattern].slices[(size_t) voice];
    const int n = steps (pattern);
    if (step < 0 || step >= n)
        return;
    if ((int) s.size() != n)
        s = rests (n);
    const char c = sliceIndex < 0 ? '.' : sliceIndex < 10 ? (char) ('0' + sliceIndex) : (char) ('a' + std::min (21, sliceIndex - 10));
    s[(size_t) step] = c;
    if (! hasAny (s, "0123456789abcdefghijklmnopqrstuv"))
        s = {};
}

void GrooveModel::setBars (int pattern, int bars)
{
    auto& grid = patterns[(size_t) pattern];
    bars = std::clamp (bars, 1, 16);
    if (bars == grid.bars)
        return;
    const int oldN = grid.bars * resolution, newN = bars * resolution;
    auto resize = [&] (std::string& s)
    {
        if (s.empty())
            return;
        const auto one = str (s, 0, oldN);
        if (one.empty())
            return;
        std::string r;
        while ((int) r.size() < newN)
            r += one;
        s = r.substr (0, (size_t) newN);
    };
    for (auto& layer : grid.lanes)
        for (auto& lane : layer)
            resize (lane);
    for (auto& s : grid.slices)
        resize (s);
    for (auto& b : grid.bass)
        resize (b);
    resize (grid.bassDegrees);
    resize (grid.bassOctaves);
    resize (grid.bassAccidentals);
    resize (grid.bassKinds);
    grid.bars = bars;
}

void GrooveModel::clearPattern (int pattern)
{
    auto& grid = patterns[(size_t) pattern];
    for (auto& layer : grid.lanes)
        for (auto& lane : layer)
            lane = rests (steps (pattern));
    for (auto& s : grid.slices)
        s = {};
    for (auto& b : grid.bass)
        b = rests (steps (pattern));
    grid.bassDegrees = grid.bassOctaves = grid.bassAccidentals = grid.bassKinds = {};
}

GrooveModel::BassNote GrooveModel::bassNoteAt (int pattern, int layer, int step) const
{
    BassNote n;
    const auto& grid = patterns[(size_t) pattern];
    const auto& s = grid.bass[(size_t) std::clamp (layer, 0, 2)];
    if (step < 0 || step >= (int) s.size())
        return n;
    int start = step;
    while (start > 0 && s[(size_t) start] == '-')
        --start;
    if (s[(size_t) start] == '.' || s[(size_t) start] == '-')
        return n;
    n.start = start;
    n.length = 1;
    while (start + n.length < (int) s.size() && s[(size_t) (start + n.length)] == '-')
        ++n.length;
    if (start + n.length <= step)
        return {};   // `step` is a rest after the note
    const auto c = s[(size_t) start];
    n.slide = c == 'S' || c == 's';
    n.velocity = c == 'S' ? 'x' : c == 's' ? 'o' : c;
    auto at = [start] (const std::string& t) { return start < (int) t.size() ? t[(size_t) start] : '.'; };
    const auto d = at (grid.bassDegrees);
    n.degree = d >= '1' && d <= '7' ? (int) (d - '1') : 0;
    const auto o = at (grid.bassOctaves);
    n.octave = o == '_' ? -2 : o == '-' ? -1 : o == '+' ? 1 : o == '^' ? 2 : 0;
    const auto a = at (grid.bassAccidentals);
    n.accidental = a == 'b' ? -1 : a == '#' ? 1 : 0;
    n.kind = zonekind::fromLaneChar (at (grid.bassKinds));   // 0.89.0
    n.chordInterval = zonekind::chordIntervalOf (at (grid.bassKinds));   // 0.91.0
    return n;
}

void GrooveModel::setBassNote (int pattern, int layer, const BassNote& note)
{
    auto& grid = patterns[(size_t) pattern];
    const int n = steps (pattern);
    auto& s = grid.bass[(size_t) std::clamp (layer, 0, 2)];
    if ((int) s.size() != n)
        s = rests (n);
    if (note.start < 0 || note.start >= n)
        return;
    const int length = std::clamp (note.length, 1, n - note.start);
    // A note this one starts inside is cut short; notes it covers are removed.
    if (const auto before = bassNoteAt (pattern, layer, note.start); before.start >= 0 && before.start < note.start)
        for (int i = note.start; i < before.start + before.length; ++i)
            s[(size_t) i] = '.';
    for (int i = note.start; i < note.start + length; ++i)
        if (i > note.start && i < n && s[(size_t) i] != '.' && s[(size_t) i] != '-')
            removeBassNote (pattern, layer, i);
    s[(size_t) note.start] = note.slide ? (note.velocity == 'o' || note.velocity == 'g' ? 's' : 'S') : note.velocity;
    for (int i = note.start + 1; i < note.start + length; ++i)
        s[(size_t) i] = '-';
    // What follows the note's end and was a hold of an older note becomes a rest.
    for (int i = note.start + length; i < n && s[(size_t) i] == '-'; ++i)
        s[(size_t) i] = '.';
    auto put = [&] (std::string& t, char c)
    {
        if ((int) t.size() != n)
            t = rests (n);
        t[(size_t) note.start] = c;
    };
    put (grid.bassDegrees, (char) ('1' + std::clamp (note.degree, 0, 6)));
    put (grid.bassOctaves, note.octave <= -2 ? '_' : note.octave == -1 ? '-' : note.octave == 1 ? '+' : note.octave >= 2 ? '^' : '.');
    put (grid.bassAccidentals, note.accidental < 0 ? 'b' : note.accidental > 0 ? '#' : '.');
    if (note.kind >= 0 || ! grid.bassKinds.empty())   // 0.89.0: the lane only when a note uses it
        put (grid.bassKinds, zonekind::laneCharOf (note.kind, note.chordInterval));
}

void GrooveModel::removeBassNote (int pattern, int layer, int step)
{
    const auto note = bassNoteAt (pattern, layer, step);
    if (note.start < 0)
        return;
    auto& s = patterns[(size_t) pattern].bass[(size_t) std::clamp (layer, 0, 2)];
    for (int i = note.start; i < note.start + note.length && i < (int) s.size(); ++i)
        s[(size_t) i] = '.';
}

//==============================================================================
std::filesystem::path userGrooveFolder()
{
    return platform::folderFromEnv ("JUNG_USER_GROOVE_DIR", platform::userDataFolder() / "User Grooves");
}

std::vector<UserGroove> listUserGrooves()
{
    std::vector<UserGroove> out;
    for (const auto& file : platform::filesIn (userGrooveFolder(), { "*.json" }))
    {
        std::string body, error;
        if (! platform::readText (file, body) || parseGroove (body, error) == nullptr)
            continue;   // not a valid Groove: not listed
        const auto root = json::parse (body).value_or (json::Value());
        out.push_back ({ textOf (root, "id"), textOf (root, "name"), body, file });
    }
    std::sort (out.begin(), out.end(), [] (const UserGroove& a, const UserGroove& b) { return text::naturalLess (a.name, b.name); });
    return out;
}

std::filesystem::path saveUserGroove (GrooveModel& model, std::string& error)
{
    const auto folder = userGrooveFolder();
    std::error_code ec;
    std::filesystem::create_directories (folder, ec);
    if (! std::filesystem::is_directory (folder))
    {
        error = "can't create " + jung::platform::utf8 (folder);
        return {};
    }
    auto base = text::trim (text::keepOnly (text::lower (model.name), "abcdefghijklmnopqrstuvwxyz0123456789 -"));
    std::replace (base.begin(), base.end(), ' ', '-');
    if (base.empty())
        base = "groove";
    std::string id = "user-" + base;
    for (int n = 2; std::filesystem::exists (folder / jung::platform::u8path (id + ".json")) || findFactoryGroove (id) != nullptr; ++n)
        id = "user-" + base + "-" + std::to_string (n);

    const auto previous = model.id;
    model.id = id;
    const auto file = folder / jung::platform::u8path (id + ".json");
    std::string writeError;
    if (! samplecore::writeText (file, model.toJson(), writeError))
    {
        model.id = previous;
        error = "can't write " + jung::platform::utf8 (file);
        return {};
    }
    return file;
}

bool deleteUserGroove (const std::string& id)
{
    if (! text::startsWith (id, "user-"))
        return false;   // factory Grooves can't be deleted
    for (const auto& g : listUserGrooves())
        if (g.id == id)
        {
            std::error_code ec;
            return ! platform::env ("JUNG_USER_GROOVE_DIR").empty() ? std::filesystem::remove (g.file, ec)   // tests: don't fill the user's Trash
                                                                    : platform::moveToTrash (g.file);         // recoverable
        }
    return false;
}
} // namespace jung
