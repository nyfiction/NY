#include "ZoneEdit.h"
#include "SampleLibrary.h"
#include "../Engine/ZoneKinds.h"
#include "../Engine/PitchDetect.h"
#include "../Text.h"
#include <SampleCore/Files.h>
#include <optional>
#include <cmath>

namespace jung
{
namespace json = samplecore::json;

EditState editStateFrom (const SampleData& d, bool pitched, int sliceCount)
{
    EditState s;
    s.pitched = pitched;
    if (pitched)
    {
        s.reach = d.articulationReach;
        s.heldChoice = d.heldChoice;   // 0.89.0
        s.zoneScheme = d.zoneScheme;
        const bool zoned = ! d.markers.empty() && d.roots.size() == d.markers.size();
        const bool tagged = zoned && d.articulations.size() >= d.markers.size();
        if (! zoned)
        {
            s.zones.push_back ({ 0, d.numFrames, d.roots.empty() ? 36 : d.roots.front(), 0.0f, 0.0f, -1 });
            return s;
        }
        for (size_t z = 0; z < d.markers.size(); ++z)
        {
            EditZone e;
            d.region (-1, (int) z, e.start, e.end);
            e.root = d.roots[z];
            e.tag = tagged ? d.articulations[z] : -1;
            if (d.hasKinds())   // 0.89.0
            {
                e.kind = d.kinds[z];
                if (z < d.chordNotes.size())
                    e.chord = d.chordNotes[z];
            }
            s.zones.push_back (e);
        }
        return s;
    }
    const int count = sliceCount < 0 ? std::max (1, (int) d.markers.size()) : std::max (1, sliceCount);
    for (int z = 0; z < count; ++z)
    {
        EditZone e;
        d.region (sliceCount, z, e.start, e.end);
        if (sliceCount < 0 && (size_t) z < d.strengths.size())
            e.strength = d.strengths[(size_t) z];
        s.zones.push_back (e);
    }
    return s;
}

std::unique_ptr<SampleData> renderEdit (const SampleData& src, const EditState& st, const std::string& id)
{
    auto out = std::make_unique<SampleData>();
    out->id = id;
    out->numChannels = src.numChannels;
    out->sampleRate = src.sampleRate;
    out->articulationReach = st.pitched ? st.reach : 0.0f;
    const bool anyTag = st.pitched && std::any_of (st.zones.begin(), st.zones.end(), [] (const EditZone& z) { return z.tag >= 0; });
    // 0.89.0: zone scheme 2: kinds (and chord notes) kept; the held tags follow the kinds and the held choice
    const bool kinded = st.pitched && std::any_of (st.zones.begin(), st.zones.end(), [] (const EditZone& z) { return z.kind != zonekind::none; });
    if (kinded)
    {
        out->zoneScheme = std::max (2, st.zoneScheme);
        out->heldChoice = st.heldChoice >= 0 ? st.heldChoice : zonekind::heldVibrato;
    }
    const int fadeIn = std::max (1, (int) (0.0005 * src.sampleRate)), fadeOut = std::max (1, (int) (0.003 * src.sampleRate));

    for (size_t zi = 0; zi < st.zones.size(); ++zi)
    {
        const auto& z = st.zones[zi];
        const int a = std::clamp (z.start, 0, src.numFrames), b = std::clamp (z.end, a, src.numFrames);
        if (b - a < 2)
            continue;
        const double step = std::pow (2.0, (double) z.cents / 1200.0);   // reading faster raises the pitch
        const int n = z.cents == 0.0f ? b - a : std::max (1, (int) std::floor ((b - a - 1) / step));
        const float gain = std::pow (10.0f, z.gainDb / 20.0f);
        // A fade only where the zone's edge was cut: not where it joins the neighbour it joined in the source.
        const bool cutIn = zi == 0 ? a != 0 : st.zones[zi - 1].end != a;
        const bool cutOut = zi + 1 == st.zones.size() ? b != src.numFrames : st.zones[zi + 1].start != b;
        const int at = out->numFrames;
        out->markers.push_back (at);
        if (! st.pitched && z.strength >= 0.0f)
            out->strengths.push_back (z.strength);
        if (st.pitched)
        {
            out->roots.push_back (std::clamp (z.root, 0, 127));
            if (anyTag && ! kinded)
                out->articulations.push_back (z.tag >= 0 ? z.tag : 0);
            if (kinded)
            {
                out->kinds.push_back (z.kind);
                out->chordNotes.push_back (z.kind == zonekind::chord ? z.chord : std::array<int, 2> { -1, -1 });
            }
        }
        for (int c = 0; c < src.numChannels; ++c)
        {
            const auto& in = src.channels[c];
            auto& o = out->channels[c];
            o.resize ((size_t) (at + n));
            for (int i = 0; i < n; ++i)
            {
                float v;
                if (z.cents == 0.0f)
                    v = in[(size_t) (a + i)];
                else
                {
                    // 4-point Hermite, as the engine plays samples
                    const double pos = a + i * step;
                    const int k = (int) pos;
                    const float f = (float) (pos - k);
                    auto at4 = [&] (int j) { return in[(size_t) std::clamp (j, a, b - 1)]; };
                    const float y0 = at4 (k - 1), y1 = at4 (k), y2 = at4 (k + 1), y3 = at4 (k + 2);
                    const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                    v = ((c3 * f + c2) * f + c1) * f + y1;
                }
                float g = gain;
                if (cutIn && i < fadeIn)
                    g *= (float) i / (float) fadeIn;
                if (cutOut && n - 1 - i < fadeOut)
                    g *= (float) (n - 1 - i) / (float) fadeOut;
                o[(size_t) (at + i)] = v * g;
            }
        }
        out->numFrames = at + n;
    }
    // One whole-sample drum zone keeps no markers (as a one-shot); a bass sample always has its roots per zone.
    if (! st.pitched && out->markers.size() <= 1)
        out->markers.clear();
    if (out->strengths.size() != out->markers.size())
        out->strengths.clear();
    if (kinded)
        out->articulations = zonekind::heldTags (out->roots, out->kinds, out->heldChoice);
    return out;
}

bool detectRoot (const SampleData& d, int start, int end, int& root, float& correctionCents)
{
    start = std::clamp (start, 0, d.numFrames);
    end = std::clamp (end, start, d.numFrames);
    std::vector<float> mono ((size_t) (end - start));
    for (int i = start; i < end; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < d.numChannels; ++c)
            v += d.channels[c][(size_t) i];
        mono[(size_t) (i - start)] = v / (float) std::max (1, d.numChannels);
    }
    // Skip the attack (40 ms), look at up to 300 ms; a bass needs a long window (25 Hz = 40 ms a period).
    const int skip = std::min ((int) (0.04 * d.sampleRate), (int) mono.size() / 4);
    const int len = std::min ((int) mono.size() - skip, (int) (0.3 * d.sampleRate));
    const auto e = pitch::yin (mono.data(), skip, len, d.sampleRate, 25.0, 1000.0);
    if (e.hz <= 0.0 || e.clarity < 0.5)
        return false;
    const double midi = 69.0 + 12.0 * std::log2 (e.hz / 440.0);
    root = (int) std::lround (midi);
    correctionCents = (float) std::round ((root - midi) * 100.0);
    return root >= 0 && root <= 127;
}

namespace
{
    // A name or folder as Jung saves it: a legal file name without ':', '/', '\' or '~'
    std::string cleanName (const std::string& s) { return text::trim (text::without (text::legalFileName (text::trim (s)), ":/\\~")); }
}

std::string uniqueUserSampleName (const std::filesystem::path& userRoot, const std::string& category, const std::string& wanted)
{
    auto base = cleanName (wanted);
    if (base.empty())
        base = "My Sample";
    const auto dir = userRoot / jung::platform::u8path (category);
    auto name = base;
    for (int k = 2; std::filesystem::exists (dir / (name + ".wav")); ++k)
        name = base + " " + std::to_string (k);
    return name;
}

bool writeUserSample (const SampleData& d, const std::filesystem::path& userRoot, const std::string& category, const std::string& name,
                      double bpm, std::string& id, std::string& error)
{
    const auto legal = cleanName (name);
    const auto cat = cleanName (category);
    if (legal.empty() || cat.empty() || d.numFrames <= 0)
    {
        error = "nothing to save, or no name";
        return false;
    }
    const auto dir = userRoot / jung::platform::u8path (cat);
    std::error_code ec;
    std::filesystem::create_directories (dir, ec);
    if (! std::filesystem::is_directory (dir))
    {
        error = "can't create " + jung::platform::utf8 (dir);
        return false;
    }
    const auto file = dir / jung::platform::u8path (legal + ".wav");
    samplecore::Channels channels;
    for (int c = 0; c < d.numChannels; ++c)
        channels.push_back (d.channels[c]);
    std::string writeError;
    if (! samplecore::writeWav (file, channels, d.sampleRate, 24, false, writeError))   // (through a temporary file)
    {
        error = "can't write " + jung::platform::utf8 (file);
        return false;
    }

    // library.json: this file's entry replaced
    auto entry = json::Value::object();
    const auto rel = cat + "/" + legal + ".wav";
    entry.set ("file", rel);
    if (bpm > 0.0)
        entry.set ("bpm", bpm);
    auto ints = [] (const std::vector<int>& v) { auto a = json::Value::list(); for (int x : v) a.add (x); return a; };
    if (! d.markers.empty())
        entry.set ("slices", ints (d.markers));
    if (! d.roots.empty())
        entry.set ("roots", ints (d.roots));
    if (! d.articulations.empty())
        entry.set ("articulations", ints (d.articulations));
    if (! d.strengths.empty())
    {
        auto list = json::Value::list();
        for (float x : d.strengths)
            list.add ((double) x);
        entry.set ("strengths", list);
    }
    if (d.articulationReach > 0.0f)
        entry.set ("articulationReach", d.articulationReach);
    writeZoneFields (entry, d.zoneScheme, d.kinds, d.chordNotes, d.heldChoice);   // 0.89.0
    if (! setLibraryEntry (userRoot, entry, error))
        return false;
    id = std::string ("user:") + cat + "/" + legal;
    return true;
}

bool setLibraryEntry (const std::filesystem::path& root, const json::Value& entry, std::string& error)
{
    const auto indexFile = root / "library.json";
    std::string body;
    std::optional<json::Value> old;
    if (platform::readText (indexFile, body))
        old = json::parse (body);
    auto list = json::Value::list();
    const auto rel = entry.get ("file").text();
    if (old)
        for (const auto& item : old->get ("samples").items())
            if (item.get ("file").text() != rel)
                list.add (item);
    list.add (entry);
    auto index = json::Value::object();
    index.set ("version", 1);
    index.set ("samples", list);
    std::string writeError;
    if (! samplecore::writeText (indexFile, json::toText (index, 15), writeError))
    {
        error = "can't write " + jung::platform::utf8 (indexFile);
        return false;
    }
    return true;
}
} // namespace jung
