// Golden renders (0.101.0 / 0.102.0): the bass and the drums before / after a change of how samples play. Category
// "Golden": they run only when $JUNG_BASS_GOLDEN / $JUNG_DRUM_GOLDEN name a folder (ported from the old test file, 1.1.0).
//
// With JUNG_BASS_GOLDEN_RECORD=1 / JUNG_DRUM_GOLDEN_RECORD=1 they write the renders into <folder>/before ("before");
// otherwise they compare with them and report, per case, identical or the size of the difference. The factory library is
// written once into <folder>/library (and the imported user sample into <folder>/user) when missing. A comparison writes
// nothing into the golden folder: its report (after.txt) and the pairs to listen to (listen/*.wav) go to the test
// output folder, golden/bass and golden/drums.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Content/OfflineDsp.h"
#include "../../Source/Presets.h"
#include "../../Source/Samples/Importer.h"
#include <SampleCore/Files.h>

#include <cstdio>
#include <cstring>

using namespace jungtest;

namespace
{
namespace fs = std::filesystem;

std::string dbText (double gain, double floorDb = -200.0)
{
    const double db = gain > 0.0 ? std::max (floorDb, 20.0 * std::log10 (gain)) : floorDb;
    return jung::text::fixed (db, 1);
}

bool readFloats (const fs::path& file, std::vector<float>& out, size_t count)
{
    std::vector<uint8_t> bytes;
    if (! jung::platform::readBytes (file, bytes) || bytes.size() != sizeof (float) * count)
        return false;
    out.resize (count);
    std::memcpy (out.data(), bytes.data(), bytes.size());
    return true;
}

void writeFloats (const fs::path& file, const std::vector<const float*>& channels, int frames)
{
    std::vector<uint8_t> bytes (sizeof (float) * channels.size() * (size_t) frames);
    for (size_t c = 0; c < channels.size(); ++c)
        std::memcpy (bytes.data() + c * sizeof (float) * (size_t) frames, channels[c], sizeof (float) * (size_t) frames);
    jung::platform::writeBytes (file, bytes.data(), bytes.size());
}

void writeListenWav (const fs::path& file, const float* left, const float* right, int frames)
{
    std::error_code ec;
    fs::create_directories (file.parent_path(), ec);
    fs::remove (file, ec);
    const samplecore::Channels ch { std::vector<float> (left, left + frames), std::vector<float> (right, right + frames) };
    std::string error;
    samplecore::writeWav (file, ch, sr, 24, false, error);
}

// The sample folders the engines read while a golden suite runs (put back afterwards).
struct LibraryFolders
{
    std::string previous, previousUser;
    LibraryFolders (const fs::path& lib, const fs::path& user)
        : previous (jung::platform::env ("JUNG_SAMPLE_DIR")), previousUser (jung::platform::env ("JUNG_USER_SAMPLE_DIR"))
    {
        setenv ("JUNG_SAMPLE_DIR", lib.c_str(), 1);
        setenv ("JUNG_USER_SAMPLE_DIR", user.c_str(), 1);
    }
    ~LibraryFolders()
    {
        setenv ("JUNG_SAMPLE_DIR", previous.c_str(), 1);
        setenv ("JUNG_USER_SAMPLE_DIR", previousUser.c_str(), 1);
    }
};

fs::path reportFolder (const char* name)
{
    const auto f = outputFolder().empty() ? tempFolder (std::string ("golden-") + name) : outputFolder() / "golden" / name;
    std::error_code ec;
    fs::create_directories (f, ec);
    return f;
}

// Renders as render() does, but a live case's random block sizes follow the sequence the golden renders were recorded
// with (the 48-bit LCG, seed 1234: 1 + its next 32 bits scaled to 0..1023). render()'s own random sizes (mt19937) differ,
// and one engine path is not block-size independent with the transport stopped (the Riddim bass's tempo-synced LFO into
// its cutoff): with other block sizes bass-riddim_kit_live and the drum cases riddim_kit_live / riddim_bare_live differ
// from 1.5 s on, about 36 dB under the bass. With the recorded sizes every case is bit-identical.
Audio renderAsRecorded (TestJung& p, const std::vector<Hit>& hits, double seconds, int blockSize)
{
    const int total = (int) (seconds * sr);
    p.prepare (sr, 1024);
    const int channels = 2 * jung::numOutputBuses;
    Audio out (channels, total), block;
    jung::offline::Lcg rng (1234);
    Midi midi;
    for (int pos = 0; pos < total;)
    {
        const int want = blockSize > 0 ? blockSize : 1 + (int) (((uint64_t) (uint32_t) rng.next() * 1024u) >> 32);
        const int n = std::min (total - pos, want);
        midi.clear();
        for (const auto& h : hits)
        {
            const int at = (int) std::lround (h.time * sr);
            if (at < pos || at >= pos + n)
                continue;
            const int note = jung::JungEngine::firstTestNote + h.voice;
            if (h.wheel >= 0) midi.pitchWheel (10, h.wheel, at - pos);
            else if (h.modWheel >= 0) midi.controller (10, 1, h.modWheel, at - pos);
            else if (h.pressure < 0) midi.noteOn (10, note, h.velocity, at - pos);
            else if (h.poly) midi.polyPressure (10, note, h.pressure, at - pos);
            else midi.channelPressure (10, h.pressure, at - pos);
        }
        block.resize (channels, n);
        p.process (block, midi);
        if (p.transport != nullptr && p.transport->playing)
            p.transport->sample += n;
        for (int c = 0; c < channels; ++c)
            std::copy (block.channel (c), block.channel (c) + n, out.channel (c) + pos);
        pos += n;
    }
    return out;
}

std::string joined (const std::vector<std::string>& lines)
{
    std::string t;
    for (const auto& l : lines)
        t += l + "\n";
    return t;
}

//==============================================================================
// 0.101.0 (SamplePlay): golden renders of the bass alone (Out 9).
struct BassGoldenSuite final : Suite
{
    BassGoldenSuite() : Suite ("Bass golden renders (before / after)", "Golden") {}

    struct Case { std::string name, preset, bassKit, variant, userSample; bool offline; };

    static void bare (TestJung& p, bool keepDynamics)
    {
        namespace b = jung::id::bass;
        p.set (b::drive, 0.0f);
        p.set (b::filterType, 0.0f);
        p.set (b::cutoff, 20000.0f);
        p.set (b::resonance, 0.0f);
        p.set (b::filterEnv, 0.0f);
        p.set (b::lfoCutoff, 0.0f);
        if (! keepDynamics)
        {
            p.set (b::lowGain, 0.0f);
            p.set (b::midGain, 0.0f);
            p.set (b::hiMidGain, 0.0f);   // 0.114.0
            p.set (b::compThreshold, 0.0f);
            p.set (b::duck, 0.0f);
        }
    }

    static Audio play (const Case& c)
    {
        Transport head;
        head.bpm = 170.0;
        head.playing = c.offline;
        TestJung p;
        p.transport = &head;
        p.setLayout (true);
        p.engine.selectProgram (jung::presetIndex (c.preset));
        if (! c.bassKit.empty())
            p.engine.applyBassKit (c.bassKit);
        if (! c.userSample.empty())
        {
            p.engine.rescanUserSamples();
            p.set (jung::id::bass::mode, 1.0f);
            p.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, c.userSample);
        }
        p.set (jung::id::varAmount, 0.0f);   // variations are random per instance (they move kicks, so the duck)
        if (c.variant == "bare")
            bare (p, false);
        else if (c.variant == "dyn")
            bare (p, true);
        auto v = [] (int n) { return n - jung::JungEngine::firstTestNote; };
        auto off = [&] (double t, int n) { return Hit { t, v (n), 0.0f }; };
        Hit pressE1 { 5.0, v (40), 1.0f, 110, true }, freeE1 { 7.0, v (40), 1.0f, 0, true };
        const std::vector<Hit> hits {
            { 0.0, v (40) }, { 0.0, v (43) }, { 0.0, v (72) },
            off (3.0, 72), { 3.0, v (73) },
            pressE1,
            off (6.0, 73), { 6.0, v (76) },
            freeE1,
            pitchWheelAt (7.5, 12000), pitchWheelAt (7.9, 3000), pitchWheelAt (8.4, 8192),
            modWheelAt (9.0, 127),
            { 10.0, v (45) },
            modWheelAt (11.0, 0),
            off (11.5, 76), { 11.5, v (80) },
            off (13.0, 80), off (13.0, 40), off (13.0, 43), off (13.0, 45),
        };
        const auto all = renderAsRecorded (p, hits, 16.0, c.offline ? 4096 : 0);
        return all.part (16, 2);
    }

    void run() override
    {
        section ("Golden bass renders");
        const auto dirName = jung::platform::env ("JUNG_BASS_GOLDEN");
        if (dirName.empty())
        {
            note ("  (skipped: JUNG_BASS_GOLDEN not set)");
            return;
        }
        const bool record = jung::platform::env ("JUNG_BASS_GOLDEN_RECORD") == "1";
        const fs::path dir (dirName);
        const auto lib = dir / "library", user = dir / "user";
        if (! fs::exists (lib / "library.json"))
        {
            std::string log;
            jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR));
        }
        LibraryFolders folders (lib, user);

        // An imported Sample Cutter zone file (the owner's Boutique neck recording, as Sample Cutter wrote it).
        std::string importedId = "user:Bass/Bass Fretless Fodera Multi (source)";
        if (! fs::exists (user / "Bass/Bass Fretless Fodera Multi (source).wav"))
        {
            std::string error;
            std::vector<std::string> report;
            check (jung::importer::importZonePair (fs::path (JUNG_IMPORTED_DIR) / "Bass Fretless Fodera Multi (source).json",
                                                   user, importedId, report, error), error);
        }

        std::vector<Case> cases;
        for (const auto& b : jung::factoryBassKits())
        {
            std::string preset = "Fretless Fusion";
            for (const auto& pr : jung::factoryPresets())
                if (std::string (jung::factoryBassKitForKit (pr.kit)) == b.id) { preset = pr.name; break; }
            for (const char* variant : { "kit", "dyn", "bare" })
                for (bool offline : { false, true })
                    cases.push_back ({ std::string (b.id) + "_" + variant + (offline ? "_offline" : "_live"), preset, b.id, variant, {}, offline });
        }
        for (const char* variant : { "kit", "bare" })
            for (bool offline : { false, true })
            {
                const std::string tail = std::string ("_") + variant + (offline ? "_offline" : "_live");
                cases.push_back ({ "coolcat-groove_fretless-extra" + tail, "Cool Cat", "bass-fretless-flats-extra", variant, {}, offline });
                cases.push_back ({ "halftime-groove_fodera-bridge" + tail, "Halftime (Classic Kit)", "bass-fretless-fodera-bridge", variant, {}, offline });
                cases.push_back ({ "imported-zonefile_produce" + tail, "Fretless Fusion", {}, variant, importedId, offline });
            }

        const auto reports = record ? dir : reportFolder ("bass");
        int identical = 0, differ = 0;
        std::vector<std::string> table;
        for (const auto& c : cases)
        {
            const auto out = play (c);
            const int frames = out.frames();
            const auto file = dir / "before" / (c.name + ".f32");
            if (record)
            {
                std::error_code ec;
                fs::create_directories (file.parent_path(), ec);
                writeFloats (file, { out.channel (0), out.channel (1) }, frames);
                double sum = 0;
                for (int i = 0; i < frames; ++i)
                    sum += (double) out.at (0, i) * out.at (0, i);
                table.push_back (c.name + "  rms " + dbText (std::sqrt (sum / frames), -100.0) + " dB");
                continue;
            }
            std::vector<float> before;
            if (! readFloats (file, before, 2 * (size_t) frames))
            {
                check (false, "no golden render for " + c.name);
                continue;
            }
            double pk = 0, diffSum = 0, sigSum = 0;
            bool same = true;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < frames; ++i)
                {
                    const float a = before[(size_t) ch * (size_t) frames + (size_t) i], b = out.at (ch, i);
                    same = same && std::memcmp (&a, &b, sizeof (float)) == 0;
                    const double d = (double) b - a;
                    pk = std::max (pk, std::abs (d));
                    diffSum += d * d;
                    sigSum += (double) a * a;
                }
            const double n = 2.0 * frames;
            if (same)
            {
                ++identical;
                table.push_back (c.name + "  identical");
            }
            else
            {
                ++differ;
                table.push_back (c.name + "  differs: peak " + dbText (pk) + " dBFS, rms of the difference " + dbText (std::sqrt (diffSum / n))
                                 + " dB = " + dbText (std::sqrt (diffSum / std::max (sigSum, 1.0e-30))) + " dB under the bass");
                writeListenWav (reports / "listen" / (c.name + " before.wav"), before.data(), before.data() + frames, frames);
                writeListenWav (reports / "listen" / (c.name + " after.wav"), out.channel (0), out.channel (1), frames);
            }
        }
        for (const auto& line : table)
            note ("  " + line);
        if (! record)
        {
            note ("  " + std::to_string (identical) + " identical, " + std::to_string (differ) + " differ");
            same (differ, 0, "every bass render identical to the golden one");
        }
        jung::platform::writeText (reports / (record ? "before.txt" : "after.txt"), joined (table));
    }
};

//==============================================================================
// 0.102.0 (SamplePlay's drum instrument): golden renders of the drums, every bus (Multi-Output: voice n on Out n, the
// bass on Out 9, so the kick's duck is in). Per case it stores a hash of every bus (bit identity) and the drum buses'
// stereo sum plus the bass bus (to measure a difference and to listen).
struct DrumGoldenSuite final : Suite
{
    DrumGoldenSuite() : Suite ("Drum golden renders (before / after)", "Golden") {}

    struct Case { std::string name, preset, kit, variant, userSample; bool offline; };

    static void bareVoice (TestJung& p, int v)
    {
        p.setVoice (v, jung::id::drive, 0.0f);
        p.setVoice (v, jung::id::filterType, 0.0f);
        p.setVoice (v, jung::id::cutoff, 20000.0f);
        p.setVoice (v, jung::id::sampleLp, 20000.0f);
        p.setVoice (v, jung::id::sampleLpRes, 0.0f);
        for (int m = 0; m < jung::numModSlots; ++m)   // a cutoff modulation would close the filter
            if ((int) std::lround (p.get (jung::modParamKey (v, m, jung::id::modDest))) == (int) jung::ModDest::cutoff)
                p.set (jung::modParamKey (v, m, jung::id::modAmount), 0.0f);
    }

    static void mods (TestJung& p, int v, bool second)
    {
        auto slot = [&] (int m, jung::ModSource src, jung::ModDest dst, float amount)
        {
            p.set (jung::modParamKey (v, m, jung::id::modSource), (float) (int) src);
            p.set (jung::modParamKey (v, m, jung::id::modDest), (float) (int) dst);
            p.set (jung::modParamKey (v, m, jung::id::modAmount), amount);
        };
        if (! second)
        {
            p.setVoice (v, jung::id::lfoRate, 3.0f + (float) v);
            slot (0, jung::ModSource::lfo, jung::ModDest::pitch, 0.04f);
            slot (1, jung::ModSource::aftertouch, jung::ModDest::level, 0.6f);
            slot (2, jung::ModSource::velocity, jung::ModDest::level, -0.3f);
            slot (3, jung::ModSource::random, jung::ModDest::pan, 0.5f);
        }
        else
        {
            p.setVoice (v, jung::id::lfoRetrig, 1.0f);
            p.setVoice (v, jung::id::lfoRate, 7.0f);
            slot (0, jung::ModSource::envelope, jung::ModDest::decay, 0.3f);
            slot (1, jung::ModSource::random, jung::ModDest::start, 0.08f);
            slot (2, jung::ModSource::lfo, jung::ModDest::level, 0.4f);
            slot (3, jung::ModSource::aftertouch, jung::ModDest::pan, -0.6f);
        }
    }

    static Audio play (const Case& c)
    {
        Transport head;
        head.bpm = 170.0;
        head.playing = c.offline;
        TestJung p;
        p.transport = &head;
        p.setLayout (true);
        p.engine.selectProgram (jung::presetIndex (c.preset));
        p.engine.applyKit (c.kit, true);
        p.set (jung::id::varAmount, 0.0f);   // variations are random per instance
        if (! c.userSample.empty())
        {
            p.engine.rescanUserSamples();
            p.setVoice (7, jung::id::mode, 1.0f);
            p.engine.getSamples().setSampleSync (7, c.userSample);
            p.setVoice (7, jung::id::slices, 6.0f);   // Markers
        }
        for (int v = 0; v < jung::numVoices; ++v)
        {
            if (c.variant != "kit")
                bareVoice (p, v);
            if (c.variant == "modsA" || c.variant == "modsB")
                mods (p, v, c.variant == "modsB");
            const bool proc = c.variant == "proc" || c.variant == "pdrive" || c.variant == "pfilt";
            if (proc && (int) std::lround (p.getVoice (v, jung::id::mode)) == 1)
            {   // processing on every sample voice: what option B changes (drive, the sample's low-pass, the filter, a cutoff LFO)
                if (c.variant != "pfilt")
                    p.setVoice (v, jung::id::drive, 0.3f);
            }
            if (proc && c.variant != "pdrive" && (int) std::lround (p.getVoice (v, jung::id::mode)) == 1)
            {
                p.setVoice (v, jung::id::sampleLp, 4000.0f);
                p.setVoice (v, jung::id::sampleLpRes, 0.3f);
                p.setVoice (v, jung::id::filterType, 2.0f);
                p.setVoice (v, jung::id::cutoff, 80.0f);
                p.setVoice (v, jung::id::resonance, 0.15f);
                p.setVoice (v, jung::id::lfoRate, 1.5f);
                p.set (jung::modParamKey (v, 1, jung::id::modSource), (float) (int) jung::ModSource::lfo);
                p.set (jung::modParamKey (v, 1, jung::id::modDest), (float) (int) jung::ModDest::cutoff);
                p.set (jung::modParamKey (v, 1, jung::id::modAmount), -0.25f);
            }
        }
        auto key = [] (int n) { return n - jung::JungEngine::firstTestNote; };
        auto off = [&] (double t, int n) { return Hit { t, key (n), 0.0f }; };
        std::vector<Hit> hits {
            { 0.0, key (72) }, { 0.0, key (40) },
            off (2.0, 72), { 2.0, key (78) },
            { 3.0, 0, 1.0f, 100 },                       // channel pressure: polyrhythm, and every voice's aftertouch
            pitchWheelAt (4.0, 12000), pitchWheelAt (4.6, 8192),
            { 4.5, 0, 1.0f, 0 },
            modWheelAt (5.0, 127),
            off (5.5, 78), { 5.5, key (81) },
            modWheelAt (6.5, 0),
            off (7.0, 81), off (7.0, 40),
        };
        for (int v = 0; v < jung::numVoices; ++v)   // direct play over the pattern, with poly pressure
        {
            hits.push_back ({ 2.5 + 0.11 * v, v, 0.3f + 0.09f * (float) v });
            hits.push_back ({ 2.55 + 0.11 * v, v, 1.0f, 40 + 10 * v, true });
            hits.push_back ({ 6.0 + 0.07 * v, v, 1.0f });
        }
        std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.time < b.time; });
        return renderAsRecorded (p, hits, 9.0, c.offline ? 4096 : 0);
    }

    // FNV-1a over a channel's float bytes, written as lower-case hex without leading zeros (as the recorded files have it)
    static std::string hashOf (const float* x, int n)
    {
        uint64_t h = 1469598103934665603ull;
        const auto* b = reinterpret_cast<const unsigned char*> (x);
        for (size_t i = 0; i < sizeof (float) * (size_t) n; ++i)
            h = (h ^ b[i]) * 1099511628211ull;
        char text[24];
        std::snprintf (text, sizeof (text), "%llx", (unsigned long long) h);
        return text;
    }

    void run() override
    {
        section ("Golden drum renders");
        const auto dirName = jung::platform::env ("JUNG_DRUM_GOLDEN");
        if (dirName.empty())
        {
            note ("  (skipped: JUNG_DRUM_GOLDEN not set)");
            return;
        }
        const bool record = jung::platform::env ("JUNG_DRUM_GOLDEN_RECORD") == "1";
        const fs::path dir (dirName);
        const auto lib = dir / "library", user = dir / "user";
        if (! fs::exists (lib / "library.json"))
        {
            std::string log;
            jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR));
        }
        LibraryFolders folders (lib, user);

        // An imported recording: a factory break as a user would import a loop (found hits -> slices).
        std::string importedId = "user:Breaks/Drum Break Jungle 3";
        if (! fs::exists (user / "Breaks/Drum Break Jungle 3.wav"))
        {
            std::string error;
            std::vector<std::string> report;
            check (jung::importer::importFile (lib / "Breaks/Drum Break Jungle 3.wav", false, user, importedId, report, error), error);
        }

        std::vector<Case> cases;
        for (const auto& k : jung::factoryKits())
        {
            std::string preset = "Flats Push";
            for (const auto& pr : jung::factoryPresets())
                if (std::string_view (pr.kit) == k.id) { preset = pr.name; break; }
            for (const char* variant : { "kit", "bare" })
                for (bool offline : { false, true })
                    cases.push_back ({ std::string (k.id) + "_" + variant + (offline ? "_offline" : "_live"), preset, k.id, variant, {}, offline });
        }
        for (const char* kit : { "pushy", "classic", "acoustic" })
            for (const char* variant : { "modsA", "modsB" })
                for (bool offline : { false, true })
                    cases.push_back ({ std::string (kit) + "_" + variant + (offline ? "_offline" : "_live"), "Flats Push", kit, variant, {}, offline });
        for (const char* kit : { "pushy", "acoustic", "classic", "jungle94-acoustic", "produce", "bigapple" })
            for (bool offline : { false, true })
                cases.push_back ({ std::string (kit) + "_proc" + (offline ? "_offline" : "_live"), "Flats Push", kit, "proc", {}, offline });
        for (const char* kit : { "pushy", "acoustic", "classic" })
            for (const char* variant : { "pdrive", "pfilt" })
                cases.push_back ({ std::string (kit) + "_" + variant + "_live", "Flats Push", kit, variant, {}, false });
        for (const char* variant : { "kit", "bare", "proc" })
            for (bool offline : { false, true })
                cases.push_back ({ std::string ("imported-break_jungle94_") + variant + (offline ? "_offline" : "_live"), "Classic Jungle",
                                   "jungle94-acoustic", variant, importedId, offline });

        const auto reports = record ? dir : reportFolder ("drums");
        int identical = 0, differ = 0;
        std::vector<std::string> table;
        for (const auto& c : cases)
        {
            const auto all = play (c);
            const int n = all.frames();
            Audio mix (4, n);   // drums L R (every drum bus), bass L R
            for (int ch = 0; ch < 16; ++ch)
                for (int i = 0; i < n; ++i)
                    mix.at (ch % 2, i) += all.at (ch, i);
            for (int i = 0; i < n; ++i)
            {
                mix.at (2, i) = all.at (16, i);
                mix.at (3, i) = all.at (17, i);
            }
            std::vector<std::string> hashes;
            for (int ch = 0; ch < all.channels(); ++ch)
                hashes.push_back (hashOf (all.channel (ch), n));
            const auto hashLine = jung::text::join (hashes, " ");
            const auto file = dir / "before" / (c.name + ".f32");
            auto hashFile = file;
            hashFile.replace_extension (".hash");
            if (record)
            {
                std::error_code ec;
                fs::create_directories (file.parent_path(), ec);
                writeFloats (file, { mix.channel (0), mix.channel (1), mix.channel (2), mix.channel (3) }, n);
                jung::platform::writeText (hashFile, hashLine);
                table.push_back (c.name + "  drums rms " + dbText (mix.rms (0, 0, n), -100.0) + " dB");
                continue;
            }
            std::vector<float> before;
            if (! readFloats (file, before, 4 * (size_t) n))
            {
                check (false, "no golden render for " + c.name);
                continue;
            }
            std::string beforeHashLine;
            jung::platform::readText (hashFile, beforeHashLine);
            if (beforeHashLine == hashLine)
            {
                ++identical;
                table.push_back (c.name + "  identical");
                continue;
            }
            ++differ;
            std::string line = c.name + "  differs:";
            auto b = [&] (int ch, int i) { return before[(size_t) ch * (size_t) n + (size_t) i]; };
            for (int part = 0; part < 2; ++part)
            {
                double pk = 0, diffSum = 0, sigSum = 0;
                for (int ch = part * 2; ch < part * 2 + 2; ++ch)
                    for (int i = 0; i < n; ++i)
                    {
                        const double d = (double) mix.at (ch, i) - b (ch, i);
                        pk = std::max (pk, std::abs (d));
                        diffSum += d * d;
                        sigSum += (double) b (ch, i) * b (ch, i);
                    }
                line += (part == 0 ? " drums" : "; bass");
                line += pk == 0 ? std::string (" identical")
                                : " peak " + dbText (pk) + " dBFS, rms " + dbText (std::sqrt (diffSum / (2.0 * n))) + " dB = "
                                      + dbText (std::sqrt (diffSum / std::max (sigSum, 1.0e-30))) + " dB under the signal";
            }
            const auto beforeHashes = jung::text::split (beforeHashLine, ' ');
            std::vector<std::string> buses;
            for (size_t bus = 0; bus < 9; ++bus)
            {
                auto at = [] (const std::vector<std::string>& v, size_t i) { return i < v.size() ? v[i] : std::string(); };
                if (at (beforeHashes, bus * 2) != at (hashes, bus * 2) || at (beforeHashes, bus * 2 + 1) != at (hashes, bus * 2 + 1))
                    buses.push_back (bus == 0 ? "Main" : "Out " + std::to_string (bus + 1));
            }
            line += " (buses " + jung::text::join (buses, ", ") + ")";
            table.push_back (line);
            writeListenWav (reports / "listen" / (c.name + " before.wav"), before.data(), before.data() + n, n);
            writeListenWav (reports / "listen" / (c.name + " after.wav"), mix.channel (0), mix.channel (1), n);
        }
        for (const auto& line : table)
            note ("  " + line);
        if (! record)
        {
            note ("  " + std::to_string (identical) + " identical, " + std::to_string (differ) + " differ");
            same (differ, 0, "every drum render identical to the golden one");
        }
        jung::platform::writeText (reports / (record ? "before.txt" : "after.txt"), joined (table));
    }
};

BassGoldenSuite bassGoldenSuite;
DrumGoldenSuite drumGoldenSuite;
} // namespace
