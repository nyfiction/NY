// Command-line helper. Not shipped.
//
// Output folders (2026-12-07): an absolute path as given, a relative one inside <build>/tool-output (never the current
// folder); any output inside Google Drive is refused (Source/BuildPaths.h). Inputs are read where they are.
//
//   JungTool factory-library <folder> [<imported samples folder>]
//   JungTool legacy-sample-files   (0.47.0: the factory files' names before the rename)
//   JungTool referenced-samples    (1.7.0: every factory sample this build's kits and bass kits name)
//   JungTool samples-not-allowed <library folder>   (1.7.0: samples this build may not ship; nothing = clean)
//       Writes Jung's factory sample library (what the installer ships; see
//       Source/Content/FactoryLibrary.h). It replaces only the folders and file it writes.
//
//   JungTool analyze <folder>
//       Prints one tab-separated line per audio file under <folder> (read only): length, level,
//       band energies, decay and a tempo estimate for loops. Used to pick samples for presets.
//
//   JungTool pitch <folder>
//       Prints each audio file's pitch (YIN, Source/Engine/PitchDetect.h): the median note of the
//       whole file, then the note of every clear 100 ms window. Used to check that bass samples are
//       in tune (read only).
//
//   JungTool import-bass <recording.wav> <out folder> <name>
//       0.105.0: what IMPORT SAMPLES does with a bass recording (importer::analyseBassRecording: SampleCore finds the
//       notes, measures, labels, tunes and levels the takes), written as the zone pair "<name>.wav" / "<name>.json"
//       (samplecore::writeZoneFile, as the import panel writes before copying it into User Samples). Prints the
//       panel's summary, warnings and the notes left out. Used to make a factory bass from the owner's recordings.
//
//   JungTool tone <preset name> [--bass-kit <id>] [--sample <sample id>] [--out <folder>] [--targets]
//       0.116.0: the bass tone check (Source/ToneCheck.h, ToneCore): plays the preset's verse 1 and chorus 1 with the bass
//       on E, prints the bass's loudness against the drums, each region against its target, the suggestion and the bass
//       sample's own issues; then applies the suggestion, plays again and prints what it measures. --bass-kit / --sample
//       try another bass on the preset. --out writes "<preset> before|after bass.wav" and "... mix.wav". --targets prints
//       each region's level and the band shape (for setting ToneCore's targets from approved basses).

#include "../Source/Content/FactoryLibrary.h"
#include "../Source/SampleNames.h"
#include "SampleAnalysis.h"
#include "../Source/Engine/PitchDetect.h"
#include "../Source/Samples/Importer.h"
#include "../Source/ToneCheck.h"
#include "../Source/Presets.h"
#include "../Source/BassKits.h"
#include <set>
#include "../Source/BuildPaths.h"
#include "../Source/Text.h"
#include <SampleCore/Audio.h>
#include <SampleCore/Files.h>

namespace
{
std::string fixed1 (double v) { char b[64]; std::snprintf (b, sizeof (b), "%.1f", v); return b; }
std::string padRight (std::string s, size_t n) { if (s.size() < n) s.append (n - s.size(), ' '); return s; }
std::string padLeft (std::string s, size_t n) { if (s.size() < n) s.insert (0, n - s.size(), ' '); return s; }
}

int main (int argc, char* argv[])
{
    if (argc >= 3 && std::string (argv[1]) == "tone")
    {
        const std::string presetName (argv[2]);
        std::string bassKit, sample, outDir;
        bool targets = false;
        for (int i = 3; i < argc; ++i)
        {
            const std::string a (argv[i]);
            if (a == "--bass-kit" && i + 1 < argc) bassKit = argv[++i];
            else if (a == "--sample" && i + 1 < argc) sample = argv[++i];
            else if (a == "--out" && i + 1 < argc) outDir = argv[++i];
            else if (a == "--targets") targets = true;
            else { std::cerr << "unknown option " << a << std::endl; return 1; }
        }
        const int index = jung::presetIndex (presetName);
        if (index < 0) { std::cerr << "no preset named " << presetName << std::endl; return 1; }
        jung::tone::Listener listener;   // a standalone Jung (plain, no host)
        auto& p = listener.engine;
        p.allowDeviceListening = false;
        p.selectProgram (index);
        if (! bassKit.empty() && ! p.applyBassKit (bassKit)) { std::cerr << "no bass kit " << bassKit << std::endl; return 1; }
        if (! sample.empty())
        {
            p.getParams().setReal (jung::id::bass::mode, (float) jung::VoiceMode::sample);
            p.getSamples().setSampleSync (jung::SampleManager::bassSlot, sample);
        }
        const auto bassId = p.getSamples().getSampleId (jung::SampleManager::bassSlot);
        std::cout << "== " << presetName << " (bass " << (bassId.empty() ? std::string ("synth") : bassId) << ")\n";
        auto writeWav = [&] (const std::string& name, const std::vector<std::vector<float>>& ch)
        {
            if (outDir.empty()) return;
            const auto dir = jung::buildpaths::outputPath (outDir, "the tone WAVs");
            std::error_code ec;
            std::filesystem::create_directories (dir, ec);
            std::string error;
            samplecore::writeWav (dir / (presetName + " " + name + ".wav"), { ch[0], ch[1] }, 48000.0, 24, false, error);
        };
        auto mix = [] (const jung::tone::Render& r) { auto m = r.drums; for (int c = 0; c < 2; ++c) for (size_t i = 0; i < m[(size_t) c].size(); ++i) m[(size_t) c][i] += r.bass[(size_t) c][i]; return m; };
        const auto rep = jung::tone::check (p);
        for (const auto& line : jung::tone::describe (rep)) std::cout << line << "\n";
        if (targets)
        {
            std::string b;
            for (int k = 0; k < tonecore::numBands; ++k) b += fixed1 (rep.profile.bandDb[(size_t) k]) + (k + 1 < tonecore::numBands ? ", " : "");
            std::cout << "bands: " << b << "\n";
        }
        if (! outDir.empty()) { const auto r = jung::tone::render (p); writeWav ("before bass", r.bass); writeWav ("before mix", mix (r)); }
        if (rep.suggestion.changed)
        {
            jung::tone::applySettings (p, rep.suggestion.after);
            const auto r = jung::tone::render (p);
            const auto after = tonecore::measure (r.bass, r.rate);
            std::cout << "after (measured, the suggestion applied): " << fixed1 (tonecore::loudness (r.bass, r.rate) - tonecore::loudness (r.drums, r.rate)) << " LU\n";
            for (const auto& c : tonecore::check (after, rep.instrument))
                std::cout << "  " << padRight (c.name, 28) << padLeft (fixed1 (c.db), 6) << " dB "
                          << (c.status == tonecore::Status::ok ? std::string ("ok") : (c.status == tonecore::Status::high ? "HIGH " : "LOW ") + fixed1 (c.offBy)) << "\n";
            writeWav ("after bass", r.bass);
            writeWav ("after mix", mix (r));
        }
        return 0;
    }
    if ((argc == 3 || argc == 4) && std::string (argv[1]) == "factory-library")
    {
        const auto root = jung::buildpaths::outputPath (argv[2], "the factory library");
        std::string log;
        const auto imports = argc == 4 ? std::filesystem::absolute (argv[3]) : std::filesystem::path();
        if (jung::writeFactoryLibrary (root, log, imports) < 0)
        {
            std::cerr << "error writing the factory library to " << jung::platform::utf8 (root) << std::endl;
            return 1;
        }
        std::cout << "Factory library: " << log << " -> " << jung::platform::utf8 (root) << std::endl;
        return 0;
    }
    // 0.47.0: the factory files' names before the rename, one relative path per line (".wav"),
    // so the installer can delete them from a library an earlier version installed.
    if (argc == 4 && std::string (argv[1]) == "jungle-og-pack")
    {
        // 0.107.0: a private add-on pack: <source folder> -> <library root>
        std::string log;
        const int n = jung::writeJungleOGPack (std::filesystem::absolute (argv[2]),
                                               jung::buildpaths::outputPath (argv[3], "the Jungle OG pack"), log);
        std::cout << log << std::endl;
        if (n < 0)
        {
            std::cerr << "jungle-og-pack failed" << std::endl;
            return 1;
        }
        std::cout << "wrote " << n << " files into " << argv[3] << std::endl;
        return 0;
    }
    if (argc == 4 && std::string (argv[1]) == "private-packs")
    {
        // the owner's private add-on packs: <Content/Private> -> <library root> (the owner's own builds only)
        std::string log;
        const int n = jung::writePrivatePacks (std::filesystem::absolute (argv[2]),
                                               jung::buildpaths::outputPath (argv[3], "the private packs"), log);
        std::cout << log << std::endl;
        if (n < 0)
        {
            std::cerr << "private-packs failed" << std::endl;
            return 1;
        }
        std::cout << "wrote " << n << " files into " << argv[3] << std::endl;
        return 0;
    }
    // 1.7.0: every factory sample this build's kits and bass kits name (sample and fallback; "factory:" left out), for the
    // installer's check that each is in the package (the source also names kits only the owner's builds have).
    if (argc == 2 && std::string (argv[1]) == "referenced-samples")
    {
        std::set<std::string> ids;
        auto add = [&ids] (const char* id) { if (id != nullptr && std::string_view (id).substr (0, 8) == "factory:") ids.insert (id + 8); };
        for (const auto& k : jung::factoryKits())
        {
            for (const auto& v : k.voices)
            {
                add (v.sample);
                add (v.fallback);
                for (const char* id : { v.sample, v.fallback })   // 1.12.0: the open hat and the pedal alone (Arrange.h)
                    if (id != nullptr)
                        for (const auto& one : jung::openAndFoot (id)) add (one.c_str());
            }
            const auto b = jung::factoryKitBass (k.id);
            add (b.sample);
            add (b.fallback);
        }
        for (const auto& bk : jung::factoryBassKits())
        {
            const auto b = jung::factoryBassKitPreset (bk);
            add (b.sample);
            add (b.fallback);
        }
        for (const auto& id : ids)
            std::cout << id << std::endl;
        return 0;
    }
    // 1.7.0: the samples under a library folder that this build may not ship (Content/FactoryLibrary.h, libraryAllows);
    // prints nothing when the folder is clean.
    if (argc == 3 && std::string (argv[1]) == "samples-not-allowed")
    {
        for (const auto& rel : jung::samplesNotAllowed (std::filesystem::absolute (argv[2])))
            std::cout << rel << std::endl;
        return 0;
    }
    if (argc == 2 && std::string (argv[1]) == "legacy-sample-files")
    {
        int n = 0;
        const auto* table = jung::legacySampleNames (n);
        for (int i = 0; i < n; ++i)
            std::cout << table[i].first << ".wav" << std::endl;
        return 0;
    }
    if (argc == 5 && std::string (argv[1]) == "import-bass")
    {
        const auto in = std::filesystem::absolute (argv[2]);
        const auto out = jung::buildpaths::outputPath (argv[3], "the imported bass");
        jung::importer::BassRecording rec;
        std::string error;
        if (! jung::importer::analyseBassRecording (in, rec, error))
        {
            std::cerr << error << std::endl;
            return 1;
        }
        for (const auto& line : rec.summary) std::cout << line << "\n";
        for (const auto& line : rec.warnings) std::cout << "Warning: " << line << "\n";
        for (const auto& line : rec.leftOut) std::cout << line << "\n";
        for (int z = 0; z < rec.zones.zones(); ++z)
            std::cout << "zone " << z << " root " << rec.zones.roots[(size_t) z] << " kind " << rec.zones.kinds[(size_t) z]
                      << " frames " << ((z + 1 < rec.zones.zones() ? rec.zones.slices[(size_t) z + 1] : rec.zones.frames()) - rec.zones.slices[(size_t) z]) << "\n";
        std::error_code ec;
        std::filesystem::create_directories (out, ec);
        const auto wav = out / (std::string (argv[4]) + ".wav");
        if (! samplecore::writeZoneFile (rec.zones, wav, samplecore::HeldChoice::vibratoElseLongPlain, rec.audio.bits, rec.audio.isFloat, error))
        {
            std::cerr << error << std::endl;
            return 1;
        }
        std::cout << "Wrote " << jung::platform::utf8 (wav) << " and its .json" << std::endl;
        return 0;
    }
    // (1.0.1: the audio files under a folder, in name order, read by SampleCore; the paths relative to the folder)
    auto audioFilesUnder = [] (const std::filesystem::path& root)
    {
        return jung::platform::filesIn (root, { "*.wav", "*.aif", "*.aiff" }, true);
    };
    if (argc == 3 && std::string (argv[1]) == "analyze")
    {
        const auto root = std::filesystem::absolute (argv[2]);
        std::cout << "path\trate\tch\tsec\tpeak\trms\tsub\tlow\tmid\thigh\tattackMs\tdecayMs\ttailDb\tonsets\tbpm\n";
        for (const auto& file : audioFilesUnder (root))
        {
            samplecore::Audio audio;
            std::string error;
            if (! samplecore::loadAudio (file, audio, error) || audio.frames() <= 0 || audio.frames() > (int64_t) (audio.rate * 60))
                continue;
            const auto f = jung::analysis::analyse (audio.channels, audio.rate);
            std::cout << jung::platform::utf8 (file.lexically_relative (root)) << "\t" << f.rate << "\t" << f.channels << "\t" << f.seconds
                      << "\t" << f.peakDb << "\t" << f.rmsDb << "\t" << f.sub << "\t" << f.low << "\t" << f.mid << "\t" << f.high
                      << "\t" << f.attackMs << "\t" << f.decayMs << "\t" << f.tailDb << "\t" << f.onsets << "\t" << f.bpm << "\n";
        }
        return 0;
    }
    if (argc == 3 && std::string (argv[1]) == "pitch")
    {
        const auto root = std::filesystem::absolute (argv[2]);
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        auto noteName = [] (double note)
        {
            const int n = (int) std::lround (note);
            const int cents = (int) std::lround ((note - n) * 100.0);
            // Scientific pitch (C4 = MIDI 60); Logic calls it C3.
            return std::string (names[((n % 12) + 12) % 12]) + std::to_string (n / 12 - 1) + (cents >= 0 ? "+" : "") + std::to_string (cents);
        };
        for (const auto& file : audioFilesUnder (root))
        {
            samplecore::Audio audio;
            std::string error;
            if (! samplecore::loadAudio (file, audio, error) || audio.frames() <= 0)
                continue;
            const int n = audio.frames();
            const auto* x = audio.channels[0].data();
            const double rate = audio.rate;
            float peak = 0.0f;
            for (const auto& c : audio.channels)
                for (float v : c)
                    peak = std::max (peak, std::abs (v));
            const double median = jung::pitch::medianNote (x, 0, n, rate);
            std::cout << jung::platform::utf8 (file.lexically_relative (root)) << "  " << jung::text::fixed (n / rate, 2) << " s  peak "
                      << jung::text::fixed (jung::analysis::decibels (peak), 1) << " dB  median "
                      << (median > 0 ? noteName (median) + " (" + jung::text::fixed (jung::pitch::midiToHz (median), 2) + " Hz)" : std::string ("-"))
                      << "\n   ";
            const int win = (int) (0.1 * rate);
            int printed = 0;
            for (int s = 0; s + win <= n && printed < 400; s += win, ++printed)
            {
                const auto e = jung::pitch::yin (x, s, win, rate);
                std::cout << " " << jung::text::fixed (s / rate, 1) << ":"
                          << (e.hz > 0 && e.clarity > 0.85 ? noteName (jung::pitch::hzToMidi (e.hz)) : std::string ("."));
            }
            std::cout << "\n";
        }
        return 0;
    }
    std::cerr << "usage: JungTool factory-library <folder> [<imports>] | legacy-sample-files | jungle-og-pack <originals> <folder> | private-packs <private folder> <folder> | analyze <folder> | pitch <folder>" << std::endl;
    return 2;
}
