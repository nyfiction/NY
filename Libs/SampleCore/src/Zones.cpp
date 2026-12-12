#include <SampleCore/Zones.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <fstream>
#include <iterator>
#include <tuple>

namespace samplecore
{
namespace
{
    constexpr double zonePreRoll = 0.002, zoneFadeIn = 0.001, zoneFadeOut = 0.005, fallFade = 0.012;
    constexpr double zoneHighPassHz = 20.0, loudnessSeconds = 0.3, zoneRmsTarget = 0.1;
    constexpr float peakTarget = 0.891251f;   // -1 dBFS

    json::Value ints (const std::vector<int>& v)
    {
        auto a = json::Value::list();
        for (int x : v)
            a.add (x);
        return a;
    }

    std::vector<int> intsOf (const json::Value& v)
    {
        std::vector<int> out;
        for (const auto& x : v.items())
            out.push_back (x.asInt());
        return out;
    }

    std::string withExtension (std::filesystem::path p, const char* ext) { return p.replace_extension (ext).string(); }

    // The takes `order` (note index, tag), each tuned, trimmed, high-passed and levelled, the whole at -1 dBFS.
    ZoneSet renderList (const Audio& src, const Analysis& a, const std::vector<std::pair<size_t, int>>& order)
    {
        ZoneSet zs;
        zs.rate = src.rate;
        zs.channels.assign (src.channels.size(), {});
        const double rate = src.rate;
        for (const auto& [i, tag] : order)
        {
            const auto& n = a.notes[i];
            const int from = std::max (0, n.attack - (int) std::lround (zonePreRoll * rate));
            if (n.processed)   // 1.7.0: already a finished take (from a zone file): as it is
            {
                const int end = std::min (src.frames(), n.end);
                if (end - from < 2)
                    continue;
                zs.slices.push_back (zs.frames());
                zs.roots.push_back (n.root);
                zs.tags.push_back (tag);
                zs.noteIndex.push_back ((int) i);
                zs.kinds.push_back (kindIndex (n));
                zs.chordNotes.push_back (n.chordNotes);
                zs.chordInfo.push_back (n.chord);
                zs.generated.push_back (n.generatedShift);
                for (size_t c = 0; c < src.channels.size(); ++c)
                    zs.channels[c].insert (zs.channels[c].end(), src.channels[c].begin() + from, src.channels[c].begin() + end);
                continue;
            }
            int to = std::min (src.frames(), n.endClick > from ? std::min (n.end, n.endClick) : n.end);
            const bool trimmed = n.departure >= 0.0 && ! keptWhole (n);
            if (trimmed)
                to = std::min (to, n.onset + (int) std::lround (n.departure * rate));
            if (to - from < (int) (0.02 * rate))
                continue;
            const double ratio = std::exp2 ((n.root - n.tunedNote) / 12.0);   // read faster to raise a flat take
            Channels ch;
            for (const auto& c : src.channels)
            {
                std::vector<float> part (c.begin() + from, c.begin() + to);
                if (std::abs (ratio - 1.0) > 1.0e-6)
                    part = dsp::resample (part, ratio);
                dsp::highPass (part, rate, zoneHighPassHz);
                ch.push_back (std::move (part));
            }
            dsp::fade (ch, (int) std::lround (zoneFadeIn * rate), (int) std::lround ((trimmed ? fallFade : zoneFadeOut) * rate));
            double ss = 0.0;
            const int m = std::min ((int) ch[0].size(), (int) (loudnessSeconds * rate));
            for (const auto& c : ch)
                for (int k = 0; k < m; ++k)
                    ss += (double) c[(size_t) k] * c[(size_t) k];
            const double rms = std::sqrt (ss / std::max (1, m * (int) ch.size()));
            const float gain = rms > 1.0e-7 ? (float) (zoneRmsTarget / rms) : 1.0f;
            zs.slices.push_back (zs.frames());
            zs.roots.push_back (n.root);
            zs.tags.push_back (tag);
            zs.noteIndex.push_back ((int) i);
            zs.kinds.push_back (kindIndex (n));
            zs.chordNotes.push_back (n.chordNotes);
            zs.chordInfo.push_back (n.chord);
            zs.generated.push_back (n.generatedShift);
            for (size_t c = 0; c < ch.size(); ++c)
                for (float v : ch[c])
                    zs.channels[c].push_back (v * gain);
        }
        float peak = 0.0f;
        for (const auto& c : zs.channels)
            for (float v : c)
                peak = std::max (peak, std::abs (v));
        if (peak > 1.0e-9f)
            for (auto& c : zs.channels)
                for (auto& v : c)
                    v *= peakTarget / peak;
        return zs;
    }
}

namespace dsp
{
    void highPass (std::vector<float>& x, double rate, double hz)
    {
        // RBJ cookbook high-pass, Q = 1/sqrt 2 (Butterworth), direct form I.
        const double w0 = 2.0 * M_PI * hz / rate, cosw = std::cos (w0), alpha = std::sin (w0) / (2.0 * M_SQRT1_2);
        const double a0 = 1.0 + alpha;
        const double b0 = (1.0 + cosw) / 2.0 / a0, b1 = -(1.0 + cosw) / a0, b2 = b0;
        const double a1 = -2.0 * cosw / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        for (auto& v : x)
        {
            const double in = v, out = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = in; y2 = y1; y1 = out;
            v = (float) out;
        }
    }

    std::vector<float> resample (const std::vector<float>& x, double ratio)
    {
        if (x.size() < 4 || ratio <= 0.0)
            return x;
        const int n = (int) std::floor ((double) (x.size() - 3) / ratio);
        std::vector<float> y ((size_t) std::max (1, n));
        for (int i = 0; i < n; ++i)
        {
            const double pos = i * ratio;
            const int k = (int) pos;
            const float t = (float) (pos - k);
            const float xm1 = x[(size_t) std::max (0, k - 1)], x0 = x[(size_t) k], x1 = x[(size_t) k + 1], x2 = x[(size_t) k + 2];
            const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            y[(size_t) i] = ((c3 * t + c2) * t + c1) * t + x0;
        }
        return y;
    }

    void fade (Channels& ch, int fadeInSamples, int fadeOutSamples)
    {
        for (auto& c : ch)
        {
            const int n = (int) c.size();
            const int fi = std::min (fadeInSamples, n), fo = std::min (fadeOutSamples, n);
            for (int i = 0; i < fi; ++i)
                c[(size_t) i] *= (float) i / (float) fi;
            for (int i = 0; i < fo; ++i)
                c[(size_t) (n - 1 - i)] *= (float) i / (float) fo;
        }
    }
}

const char* heldChoiceName (HeldChoice h) { return h == HeldChoice::vibratoElseLongPlain ? "vibrato" : "plain"; }

// 1.0.0 slides, 1.1.0 rises and falls too (the owner); a long plain / vibrato note leaving its pitch as it is
// released is still trimmed there
bool keptWhole (const Note& n) { return n.label == Label::slide || n.label == Label::rise || n.label == Label::fall; }

std::vector<int> zoneTags (const Analysis& a, HeldChoice held)
{
    std::vector<int> tags (a.notes.size(), -1);
    auto usable = [] (const Note& n) { return ! n.excluded && n.root >= 0; };
    auto isVib = [] (const Note& n) { return n.label == Label::vibrato; };
    // held candidates: long plain / vibrato takes; a long fall, slide or harmonic plays as a short-note take
    auto heldKind = [] (const Note& n) { return n.isLong && (n.label == Label::plain || n.label == Label::vibrato); };
    std::map<int, std::pair<bool, bool>> longKinds;   // root -> (has long vibrato, has long other)
    for (const auto& n : a.notes)
        if (usable (n) && heldKind (n))
            (isVib (n) ? longKinds[n.root].first : longKinds[n.root].second) = true;
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        const auto& n = a.notes[i];
        if (! usable (n))
            continue;
        if (! heldKind (n))
        {
            tags[i] = 0;
            continue;
        }
        const auto [hasVib, hasPlain] = longKinds[n.root];
        // the long takes the held choice passes over stay in the zone file as 0 (Jung picks by "kinds")
        if (held == HeldChoice::vibratoElseLongPlain)
            tags[i] = isVib (n) || ! hasVib ? 1 : 0;
        else
            tags[i] = ! isVib (n) || ! hasPlain ? 1 : 0;
    }
    return tags;
}

ZoneSet renderZones (const Audio& src, const Analysis& a, HeldChoice held)
{
    const auto tags = zoneTags (a, held);
    std::vector<size_t> idx;
    for (size_t i = 0; i < a.notes.size(); ++i)
        if (tags[i] >= 0)
            idx.push_back (i);
    // by root, then kind (long, short, vibrato, fall, rise, slide, harmonic, chord), then time
    std::stable_sort (idx.begin(), idx.end(), [&] (size_t x, size_t y)
                      { return std::make_tuple (a.notes[x].root, kindIndex (a.notes[x]), a.notes[x].onset)
                             < std::make_tuple (a.notes[y].root, kindIndex (a.notes[y]), a.notes[y].onset); });
    std::vector<std::pair<size_t, int>> order;
    for (size_t i : idx)
        order.push_back ({ i, tags[i] });
    auto zs = renderList (src, a, order);
    const bool anyShort = std::count (zs.tags.begin(), zs.tags.end(), 0) > 0, anyHeld = std::count (zs.tags.begin(), zs.tags.end(), 1) > 0;
    zs.tagged = anyShort && anyHeld;
    return zs;
}

ZoneSet renderTakes (const Audio& src, const Analysis& a)
{
    std::vector<size_t> idx;
    for (size_t i = 0; i < a.notes.size(); ++i)
        if (! a.notes[i].excluded && a.notes[i].root >= 0 && kindIndex (a.notes[i]) >= 0)
            idx.push_back (i);
    std::stable_sort (idx.begin(), idx.end(), [&] (size_t x, size_t y)
                      { return std::make_tuple (kindIndex (a.notes[x]), a.notes[x].root, a.notes[x].onset)
                             < std::make_tuple (kindIndex (a.notes[y]), a.notes[y].root, a.notes[y].onset); });
    std::vector<std::pair<size_t, int>> order;
    for (size_t i : idx)
        order.push_back ({ i, kindIndex (a.notes[i]) });
    return renderList (src, a, order);
}

bool writeZoneFile (const ZoneSet& zs, const std::filesystem::path& wav, HeldChoice held, int sourceBits, bool isFloat,
                    std::string& error)
{
    if (! writeWav (wav, zs.channels, zs.rate, std::max (24, sourceBits), isFloat, error))
        return false;
    // Jung's library.json entry (file, slices, roots, articulations) + zone scheme 2 (kinds, chordNotes, heldChoice)
    auto entry = json::Value::object();
    entry.set ("file", wav.filename().string());
    entry.set ("slices", ints (zs.slices));
    entry.set ("roots", ints (zs.roots));
    if (zs.tagged)   // tags only if the file has both (as Jung's importer)
        entry.set ("articulations", ints (zs.tags));
    entry.set ("zoneScheme", 2);
    auto kinds = json::Value::list(), chords = json::Value::list();
    for (size_t z = 0; z < zs.kinds.size(); ++z)
    {
        kinds.add (zs.kinds[z] >= 0 ? allKinds[zs.kinds[z]] : "unclear");
        chords.add (ints (zs.chordNotes[z]));
    }
    entry.set ("kinds", kinds);
    entry.set ("chordNotes", chords);
    entry.set ("heldChoice", heldChoiceName (held));
    // 2.5.0: generated zones (made by shifting a recorded one; only when there are any, so other zone files are written
    // exactly as before): per zone the shift in semitones, 0 = recorded
    if (std::any_of (zs.generated.begin(), zs.generated.end(), [] (int g) { return g != 0; }))
        entry.set ("generated", ints (zs.generated));
    // 1.8.0: chord takes (only when there are any, so other zone files are written exactly as before)
    if (std::any_of (zs.chordInfo.begin(), zs.chordInfo.end(), [] (const ChordInfo& c) { return c.valid(); }))
    {
        auto list = json::Value::list();
        for (int z = 0; z < zs.zones(); ++z)
        {
            auto o = json::Value::object();
            if ((size_t) z < zs.chordInfo.size() && zs.chordInfo[(size_t) z].valid())
            {
                const auto& c = zs.chordInfo[(size_t) z];
                o.set ("name", chordName (c));
                o.set ("root", pitchClassName (c.root));
                o.set ("quality", c.qualityName());
                o.set ("rootNote", c.rootNote);
                o.set ("bass", c.bass);
                o.set ("top", c.top);
                o.set ("position", std::round (c.position * 100.0) / 100.0);
                o.set ("inversion", c.inversion);
                o.set ("notes", ints (c.notes));
                o.set ("cents", std::round (c.cents * 10.0) / 10.0);
                o.set ("confidence", std::round (c.confidence * 1000.0) / 1000.0);
            }
            list.add (o);
        }
        entry.set ("chords", list);
    }
    return writeText (withExtension (wav, ".json"), toJson (entry), error);
}

bool readZoneFile (const std::filesystem::path& jsonFile, ZoneFile& out, std::string& error)
{
    out = {};
    const auto name = jsonFile.filename().string();
    std::string text;
    {
        std::ifstream in (jsonFile, std::ios::binary);
        text.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
    }
    const auto parsed = json::parse (text);
    if (! parsed || ! parsed->isObject())
    {
        error = name + " isn't a zone file (no JSON object)";
        return false;
    }
    const auto& v = *parsed;
    out.wav = jsonFile.parent_path() / v.get ("file").text();
    Audio audio;
    if (v.get ("file").text().empty() || ! loadAudio (out.wav, audio, error))
    {
        if (error.empty())
            error = name + " names no WAV";
        return false;
    }
    auto& zs = out.zones;
    zs.rate = audio.rate;
    zs.channels = std::move (audio.channels);
    out.bits = audio.bits;
    out.isFloat = audio.isFloat;
    zs.slices = intsOf (v.get ("slices"));
    zs.roots = intsOf (v.get ("roots"));
    const int n = zs.zones();
    if (n == 0 || (int) zs.roots.size() != n)
    {
        error = name + ": slices and roots don't match";
        return false;
    }
    for (int z = 0; z < n; ++z)
        if (zs.slices[(size_t) z] < 0 || zs.slices[(size_t) z] > zs.frames() || (z > 0 && zs.slices[(size_t) z] < zs.slices[(size_t) z - 1]))
        {
            error = name + ": slice " + std::to_string (z) + " is out of order or past the end";
            return false;
        }
    zs.tags = intsOf (v.get ("articulations"));
    zs.tagged = (int) zs.tags.size() == n;
    if (! zs.tagged)
        zs.tags.assign ((size_t) n, 0);
    zs.noteIndex.assign ((size_t) n, -1);
    out.scheme = v.has ("zoneScheme") ? v.get ("zoneScheme").asInt() : 1;
    out.held = v.get ("heldChoice").text() == "plain" ? HeldChoice::longPlainOnly : HeldChoice::vibratoElseLongPlain;
    zs.kinds.assign ((size_t) n, -1);
    zs.chordNotes.assign ((size_t) n, {});
    if (const auto& kinds = v.get ("kinds"); kinds.isList() && (int) kinds.size() == n)
        for (int z = 0; z < n; ++z)
            for (int k = 0; k < (int) std::size (allKinds); ++k)
                if (kinds.at ((size_t) z).text() == allKinds[k])
                    zs.kinds[(size_t) z] = k;
    if (const auto& chords = v.get ("chordNotes"); chords.isList() && (int) chords.size() == n)
        for (int z = 0; z < n; ++z)
            zs.chordNotes[(size_t) z] = intsOf (chords.at ((size_t) z));
    zs.generated = intsOf (v.get ("generated"));   // 2.5.0
    if ((int) zs.generated.size() != n)
        zs.generated.assign ((size_t) n, 0);
    zs.chordInfo.assign ((size_t) n, {});
    if (const auto& chords = v.get ("chords"); chords.isList() && (int) chords.size() == n)
        for (int z = 0; z < n; ++z)
        {
            const auto& o = chords.at ((size_t) z);
            ChordInfo c;
            for (int pc = 0; pc < 12; ++pc)
                if (o.get ("root").text() == pitchClassName (pc))
                    c.root = pc;
            c.quality = chordQualityIndex (o.get ("quality").text());
            if (! c.valid())
                continue;
            c.rootNote = o.get ("rootNote").asInt();
            c.bass = o.get ("bass").asInt();
            c.top = o.get ("top").asInt();
            c.position = o.get ("position").number();
            c.inversion = o.get ("inversion").asInt();
            c.notes = intsOf (o.get ("notes"));
            c.cents = (float) o.get ("cents").number();
            c.confidence = (float) o.get ("confidence").number();
            zs.chordInfo[(size_t) z] = c;
        }
    return true;
}
} // namespace samplecore
