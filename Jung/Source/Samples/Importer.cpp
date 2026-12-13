#include "Importer.h"
#include "../Bundle.h"
#include "../Engine/ZoneKinds.h"
#include <map>
#include "SampleManager.h"
#include "../Text.h"
#include <SampleCore/Files.h>
#include <cmath>

namespace jung::importer
{
namespace json = samplecore::json;

namespace
{
    std::vector<float> monoOf (const SampleData& d)
    {
        std::vector<float> m ((size_t) d.numFrames, 0.0f);
        for (int c = 0; c < d.numChannels; ++c)
            for (int i = 0; i < d.numFrames; ++i)
                m[(size_t) i] += d.channels[c][(size_t) i] / (float) d.numChannels;
        return m;
    }

    std::string noteName (int n) { return text::noteName (n, 4); }   // as the sample editor (28 = E1)
    std::string num (int n) { return std::to_string (n); }
    // a number as a stream prints it by default (6 significant digits, no trailing zeros)
    std::string numberText (double v) { char b[64]; std::snprintf (b, sizeof (b), "%g", v); return b; }
    // with `places` decimals
    std::string fixedText (double v, int places) { return text::fixed (v, places); }

    std::vector<Note> find (const SampleData& d, double minGapSeconds, float endFraction)
    {
        std::vector<Note> notes;
        const auto x = monoOf (d);
        const int fr = std::max (1, (int) (0.005 * d.sampleRate));
        const int frames = d.numFrames / fr;
        if (frames < 8)
            return notes;
        std::vector<float> env ((size_t) frames);
        float pk = 0.0f;
        for (int f = 0; f < frames; ++f)
        {
            double s = 0.0;
            for (int i = f * fr; i < (f + 1) * fr; ++i)
                s += (double) x[(size_t) i] * x[(size_t) i];
            env[(size_t) f] = (float) std::sqrt (s / fr);
            pk = std::max (pk, env[(size_t) f]);
        }
        if (pk <= 1.0e-6f)
            return notes;
        const int minGap = std::max (2, (int) (minGapSeconds / 0.005));
        std::vector<int> onsets;
        for (int i = 5; i < frames; ++i)
        {
            const float before = std::max ({ env[(size_t) i - 5], env[(size_t) i - 4], env[(size_t) i - 3] }) + 1.0e-9f;
            if (env[(size_t) i] > pk * 0.016f && env[(size_t) i] / before >= 2.0f && (onsets.empty() || i - onsets.back() >= minGap))
            {
                int j = i;   // back to the start of the rise
                while (j > 0 && env[(size_t) j - 1] < env[(size_t) j] && env[(size_t) j - 1] > env[(size_t) i] * 0.15f)
                    --j;
                onsets.push_back (j);
            }
        }
        // the very first sound, if the file starts with it already loud (no rise to see)
        if ((onsets.empty() || onsets.front() > 4) && env[0] > pk * 0.1f)
            onsets.insert (onsets.begin(), 0);

        for (size_t k = 0; k < onsets.size(); ++k)
        {
            const int s = onsets[k], next = k + 1 < onsets.size() ? onsets[k + 1] : frames;
            float envPeak = 0.0f;
            for (int f = s; f < std::min (next, s + 20); ++f)
                envPeak = std::max (envPeak, env[(size_t) f]);
            int e = s;
            while (e < next && (env[(size_t) e] > envPeak * endFraction || e < s + 4))
                ++e;
            Note n;
            const int from = std::max (0, (s - 4) * fr), to = std::min (d.numFrames, std::min (next, s + 20) * fr);
            for (int i = from; i < to; ++i)
                n.peak = std::max (n.peak, std::abs (x[(size_t) i]));
            n.attack = from;
            for (int i = from; i < to; ++i)
                if (std::abs (x[(size_t) i]) >= n.peak * 0.0316f)   // -30 dB of its own peak
                {
                    n.attack = i;
                    break;
                }
            n.start = std::max (notes.empty() ? 0 : notes.back().end, n.attack - (int) (0.002 * d.sampleRate));
            n.end = std::min (d.numFrames, std::max (n.attack + fr, e * fr));
            if (k + 1 < onsets.size())
                n.end = std::min (n.end, onsets[k + 1] * fr);
            if (n.end - n.start > fr)
                notes.push_back (n);
        }
        return notes;
    }

    double rmsOf (const SampleData& d, int start, int end)
    {
        const auto len = std::max (1, end - start);
        double s = 0.0;
        for (int c = 0; c < d.numChannels; ++c)
            for (int i = start; i < end; ++i)
                s += (double) d.channels[c][(size_t) i] * d.channels[c][(size_t) i];
        return std::sqrt (s / (len * d.numChannels));
    }
}

std::vector<Note> findNotes (const SampleData& d, double minGapSeconds) { return find (d, minGapSeconds, 0.01f); }

Result analyseDrums (const SampleData& d)
{
    Result r;
    r.state.pitched = false;
    const auto notes = find (d, 0.05, 0.001f);   // a drum's tail rings to -60 dB
    if (notes.size() <= 1)
    {
        r.category = "Drums";
        EditZone z;
        z.start = notes.empty() ? 0 : notes[0].start;
        z.end = notes.empty() ? d.numFrames : notes[0].end;
        r.state.zones.push_back (z);
        r.report.push_back ("One hit, " + numberText ((z.end - z.start) / d.sampleRate * 1000.0) + " ms");
        return r;
    }
    r.category = "Breaks";
    for (size_t k = 0; k < notes.size(); ++k)
    {
        EditZone z;
        z.start = notes[k].start;
        z.end = k + 1 < notes.size() ? notes[k + 1].start : notes[k].end;   // contiguous: the loop still plays through
        r.state.zones.push_back (z);
    }
    r.report.push_back ("A loop: " + num ((int) notes.size()) + " hits, a slice at each");
    return r;
}

bool importFile (const std::filesystem::path& file, bool bass, const std::filesystem::path& userRoot, std::string& id,
                 std::vector<std::string>& report, std::string& error)
{
    if (bass)   // 0.93.0: through SampleCore, as the owner's Sample Cutter does
    {
        BassRecording rec;
        if (! analyseBassRecording (file, rec, error))
            return false;
        report = rec.summary;
        report.insert (report.end(), rec.leftOut.begin(), rec.leftOut.end());
        report.insert (report.end(), rec.warnings.begin(), rec.warnings.end());
        return writeBassRecording (rec, jung::platform::utf8 (file.stem()), userRoot, id, error);
    }
    SampleInfo info;
    info.file = file;
    info.id = "import";
    auto source = SampleManager::load (info, error);
    if (source == nullptr)
        return false;
    auto result = analyseDrums (*source);
    report = result.report;
    if (result.state.zones.empty())
    {
        error = "nothing was found in " + jung::platform::utf8 (file.filename());
        return false;
    }
    auto data = renderEdit (*source, result.state, {});
    float peak = 0.0f;
    for (int c = 0; c < data->numChannels; ++c)
        for (float v : data->channels[c])
            peak = std::max (peak, std::abs (v));
    if (peak > 1.0e-6f)
    {
        const float gain = 0.8913f / peak;   // -1 dBFS
        for (int c = 0; c < data->numChannels; ++c)
            for (auto& v : data->channels[c])
                v *= gain;
    }
    const auto name = uniqueUserSampleName (userRoot, result.category, jung::platform::utf8 (file.stem()));
    return writeUserSample (*data, userRoot, result.category, name, 0.0, id, error);
}
//==============================================================================
// 0.89.0: Sample Cutter zone files

bool isZonePair (const std::filesystem::path& file, std::filesystem::path& jsonFile, std::filesystem::path& wav)
{
    const auto ext = text::lower (jung::platform::utf8 (file.extension()));
    const bool audioFile = ext == ".wav" || ext == ".aif" || ext == ".aiff";
    if (ext == ".json")
        jsonFile = file;
    else if (audioFile)
        jsonFile = std::filesystem::path (file).replace_extension (".json");
    else
        return false;
    std::error_code ec;
    if (! std::filesystem::is_regular_file (jsonFile) || std::filesystem::file_size (jsonFile, ec) > 4 * 1024 * 1024)
        return false;
    std::string body;
    platform::readText (jsonFile, body);
    const auto v = json::parse (body);
    if (! v || ! v->isObject() || ! v->get ("slices").isList() || ! v->get ("roots").isList())
        return false;
    // the WAV it names, in the same folder (its name only: a zone file never points elsewhere)
    wav = jsonFile.parent_path() / jung::platform::u8path (text::afterLast (v->get ("file").text(), '/')).filename();
    if (audioFile && wav != file)
        return false;
    return std::filesystem::is_regular_file (wav);
}

bool importZonePair (const std::filesystem::path& file, const std::filesystem::path& userRoot, std::string& id,
                     std::vector<std::string>& report, std::string& error)
{
    std::filesystem::path jsonFile, wav;
    if (! isZonePair (file, jsonFile, wav))
        return false;
    std::string body;
    platform::readText (jsonFile, body);
    const auto v = json::parse (body).value_or (json::Value());
    const auto jsonName = jung::platform::utf8 (jsonFile.filename()), wavName = jung::platform::utf8 (wav.filename());
    samplecore::Audio audio;
    std::string readError;
    if (! samplecore::loadAudio (wav, audio, readError) || audio.frames() <= 0 || audio.frames() > (int64_t) (audio.rate * 600))
    {
        error = wavName + " can't be read (or is longer than 10 minutes)";
        return false;
    }
    const auto& slices = v.get ("slices").items();
    const auto& roots = v.get ("roots").items();
    const int n = (int) slices.size();
    if (n == 0 || (int) roots.size() != n)
    {
        error = jsonName + ": \"slices\" and \"roots\" must have one entry per zone";
        return false;
    }
    int last = -1;
    for (const auto& m : slices)
    {
        if (m.asInt() <= last || (int64_t) m.asInt() >= audio.frames())
        {
            error = jsonName + ": the zone starts must rise and lie inside " + wavName;
            return false;
        }
        last = m.asInt();
    }
    for (const auto* key : { "articulations", "kinds", "chordNotes" })
        if (const auto& a = v.get (key); a.isList() && (int) a.size() != n)
        {
            error = jsonName + ": \"" + key + "\" must have one entry per zone";
            return false;
        }
    // copy the WAV unchanged, named as the file is (made unique), then its entry with every field
    const auto name = uniqueUserSampleName (userRoot, "Bass", jung::platform::utf8 (wav.stem()));
    const auto folder = userRoot / "Bass";
    const auto target = folder / jung::platform::u8path (name + jung::platform::utf8 (wav.extension()));
    std::error_code ec;
    std::filesystem::create_directories (folder, ec);
    std::vector<std::uint8_t> bytes;
    if (! platform::readBytes (wav, bytes) || ! platform::writeBytes (target, bytes.data(), bytes.size()))
    {
        error = "can't write " + jung::platform::utf8 (target);
        return false;
    }
    if (! bundle::setLibraryEntry (userRoot, "Bass/" + jung::platform::utf8 (target.filename()), v, error))
        return false;
    id = std::string ("user:Bass/") + name;
    // the report: zones by kind, the range, the held choice
    std::map<std::string, int> counts;
    for (const auto& k : v.get ("kinds").items())
        ++counts[k.text()];
    std::vector<std::string> byKind;
    for (const auto& [k, c] : counts)
        byKind.push_back (num (c) + " " + k);
    int lo = 127, hi = 0;
    for (const auto& r : roots)
    {
        lo = std::min (lo, r.asInt());
        hi = std::max (hi, r.asInt());
    }
    report.push_back (num (n) + " zones" + (byKind.empty() ? std::string() : " (" + text::join (byKind, ", ") + ")")
                      + ", roots " + noteName (lo) + ".." + noteName (hi));
    if (v.has ("heldChoice"))
        report.push_back ("Held notes play the " + v.get ("heldChoice").text() + " takes (\"heldChoice\")");
    report.push_back ("Imported as it is (no analysis): " + wavName + " copied as user sample \"" + name + "\"");
    return true;
}

//==============================================================================
// 0.93.0: a bass recording through SampleCore

namespace
{
std::string midiName (int midi) { return samplecore::noteName (midi).text(); }
}

bool analyseBassRecording (const std::filesystem::path& file, BassRecording& rec, std::string& error, const std::function<bool (float)>& progress)
{
    rec = {};
    if (! samplecore::loadAudio (file, rec.audio, error))
        return false;
    const auto fileName = jung::platform::utf8 (file.filename());
    if (rec.audio.frames() > (int) (rec.audio.rate * 600.0))
    {
        error = fileName + " is longer than 10 minutes";
        return false;
    }
    rec.analysis = samplecore::analyse (rec.audio, progress);
    if (rec.analysis.cancelled)
    {
        error = "cancelled";
        return false;
    }
    rec.zones = samplecore::renderZones (rec.audio, rec.analysis, samplecore::HeldChoice::vibratoElseLongPlain);
    if (rec.zones.zones() == 0)
    {
        error = "no note with a clear pitch was found in " + fileName;
        return false;
    }
    std::map<int, int> byKind;
    int lo = 127, hi = 0;
    for (int z = 0; z < rec.zones.zones(); ++z)
    {
        ++byKind[rec.zones.kinds[(size_t) z]];
        lo = std::min (lo, rec.zones.roots[(size_t) z]);
        hi = std::max (hi, rec.zones.roots[(size_t) z]);
    }
    int left = 0;
    for (const auto& n : rec.analysis.notes)
        if (n.excluded || n.root < 0)
        {
            ++left;
            rec.leftOut.push_back ("Left out: " + fixedText (n.onset / rec.analysis.rate, 1) + " s, "
                                   + std::string (samplecore::noteText (n)) + " " + std::string (samplecore::typeOf (n))
                                   + (n.reason.empty() ? std::string() : ": " + std::string (n.reason)));
        }
    std::vector<std::string> kinds;
    for (const auto& [k, c] : byKind)
        kinds.push_back (num (c) + " " + (k >= 0 && k < (int) std::size (samplecore::allKinds) ? std::string (samplecore::allKinds[k]) : std::string ("?")));
    rec.summary.push_back (num ((int) rec.analysis.notes.size()) + " notes found: " + num (rec.zones.zones()) + " takes used, "
                           + num (left) + " left out");
    rec.summary.push_back ("Takes: " + text::join (kinds, ", "));
    rec.summary.push_back ("Range: " + midiName (lo) + " to " + midiName (hi));
    for (const auto& w : samplecore::warnings (rec.analysis))
        rec.warnings.push_back (std::string (w));
    return true;
}

std::unique_ptr<SampleData> sampleDataOf (const BassRecording& rec, const std::string& id)
{
    const auto& zs = rec.zones;
    auto d = std::make_unique<SampleData>();
    d->id = id;
    d->numChannels = std::min (2, (int) zs.channels.size());
    for (int c = 0; c < d->numChannels; ++c)
        d->channels[c] = zs.channels[(size_t) c];
    d->numFrames = zs.frames();
    d->sampleRate = zs.rate;
    d->markers = zs.slices;
    d->roots = zs.roots;
    d->zoneScheme = 2;
    d->kinds = zs.kinds;
    for (const auto& cn : zs.chordNotes)
        d->chordNotes.push_back (cn.size() == 2 ? std::array<int, 2> { cn[0], cn[1] } : std::array<int, 2> { 0, 0 });
    d->heldChoice = zonekind::heldVibrato;
    d->articulations = zonekind::heldTags (d->roots, d->kinds, d->heldChoice);
    return d;
}

bool writeBassRecording (const BassRecording& rec, const std::string& name, const std::filesystem::path& userRoot, std::string& id,
                         std::string& error)
{
    // the zone file into a temporary folder, then into User Samples/Bass as a Sample Cutter pair (0.89.0's import)
    const auto temp = userRoot / jung::platform::u8path (".import-" + text::hex64 (platform::randomBits()));
    const auto clean = text::legalFileName (! text::trim (name).empty() ? text::trim (name) : std::string ("Imported Bass"));
    const auto wav = temp / jung::platform::u8path (uniqueUserSampleName (userRoot, "Bass", clean) + ".wav");
    std::vector<std::string> ignored;
    std::error_code ec;
    const bool ok = std::filesystem::create_directories (temp, ec)
                    && samplecore::writeZoneFile (rec.zones, wav, samplecore::HeldChoice::vibratoElseLongPlain, rec.audio.bits,
                                                  rec.audio.isFloat, error)
                    && importZonePair (std::filesystem::path (wav).replace_extension (".json"), userRoot, id, ignored, error);
    std::filesystem::remove_all (temp, ec);
    if (! ok && error.empty())
        error = "can't write the imported bass";
    return ok;
}
} // namespace jung::importer
