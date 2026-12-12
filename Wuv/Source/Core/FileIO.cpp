#include "FileIO.h"
#include "AudioFiles.h"
#include "Encoders.h"
#include "Process.h"
#include "EditOps.h"
#include "Text.h"
#include <random>
#include <system_error>

namespace wuv
{
namespace fs = std::filesystem;

namespace
{
std::string lowerExtension (const fs::path& f) { return text::lower (f.extension().string()); }

std::string formatNameFromExtension (const fs::path& f)
{
    const auto ext = lowerExtension (f);
    if (ext == ".wav" || ext == ".wave" || ext == ".bwf") return "WAV";
    if (ext == ".aif" || ext == ".aiff" || ext == ".aifc") return "AIFF";
    if (ext == ".flac") return "FLAC";
    if (ext == ".mp3") return "MP3";
    if (ext == ".m4a" || ext == ".aac" || ext == ".mp4") return "AAC";
    if (ext == ".caf") return "CAF";
    if (ext == ".ogg") return "Ogg";
    return {};
}

// A hidden file next to the target ("." + its name + a random tag), so the final rename stays on the same disk
fs::path temporaryNextTo (const fs::path& target)
{
    std::random_device seed;
    const auto tag = std::to_string (std::uniform_int_distribution<unsigned> (100000, 999999) (seed));
    return target.parent_path() / ("." + target.stem().string() + "-saving-" + tag + target.extension().string());
}
} // namespace

std::string readableWildcard()
{
    return "*.wav;*.wave;*.bwf;*.aif;*.aiff;*.aifc;*.flac;*.mp3;*.m4a;*.aac;*.mp4;*.caf;*.ogg";
}

bool isReadable (const fs::path& f)
{
    std::error_code ec;
    if (! fs::is_regular_file (f, ec)) return false;
    const auto ext = lowerExtension (f);
    return ! ext.empty() && text::contains (readableWildcard() + ";", "*" + ext + ";");
}

LoadedAudio loadAudioFile (const fs::path& file)
{
    LoadedAudio out;
    std::error_code ec;
    if (! fs::is_regular_file (file, ec))
    {
        out.error = "The file doesn't exist.";
        return out;
    }
    audiofile::Decoded d;
    std::string detected;
    switch (audiofile::sniff (file))
    {
        case audiofile::Container::wav:  d = audiofile::readWav (file);  detected = "WAV"; break;
        case audiofile::Container::aiff: d = audiofile::readAiff (file); detected = "AIFF"; break;
        case audiofile::Container::flac: d = audiofile::readFlac (file); detected = "FLAC"; break;
        case audiofile::Container::unknown: d = audiofile::readWithSystem (file); break;
    }
    if (! d.error.empty())
    {
        out.error = d.error;
        return out;
    }
    if (d.audio.numFrames() == 0 && d.audio.numChannels() == 0)
    {
        out.error = "Wuv can't read this kind of file.";
        return out;
    }
    const auto length = (std::int64_t) d.audio.numFrames();
    out.audio = std::move (d.audio);
    out.sampleRate = d.sampleRate;
    out.bitsPerSample = d.bitsPerSample;
    out.floatingPoint = d.floatingPoint;
    // the name the file goes by: its own container when Wuv read it, else its extension (CAF, MP3 ...)
    out.formatName = ! detected.empty() ? detected : formatNameFromExtension (file);
    if (out.formatName.empty()) out.formatName = "Audio";
    out.markers = std::move (d.markers);
    for (auto& m : out.markers)   // positions past the end (a damaged file): pulled in
    {
        m.position = std::clamp<std::int64_t> (m.position, 0, length);
        m.length = std::clamp<std::int64_t> (m.length, 0, length - m.position);
    }
    if (out.formatName == "MP3" || out.formatName == "AAC" || out.formatName == "Ogg")
    {
        out.bitsPerSample = 32;   // decoded lossy audio: float
        out.floatingPoint = true;
    }
    return out;
}

std::string extensionFor (FileKind k)
{
    switch (k)
    {
        case FileKind::wav:  return ".wav";
        case FileKind::aiff: return ".aif";
        case FileKind::flac: return ".flac";
        case FileKind::mp3:  return ".mp3";
        case FileKind::aac:  return ".m4a";
    }
    return ".wav";
}

std::string nameFor (FileKind k)
{
    switch (k)
    {
        case FileKind::wav:  return "WAV";
        case FileKind::aiff: return "AIFF";
        case FileKind::flac: return "FLAC";
        case FileKind::mp3:  return "MP3";
        case FileKind::aac:  return "AAC";
    }
    return "WAV";
}

FileKind kindForName (const std::string& n)
{
    if (n == "AIFF") return FileKind::aiff;
    if (n == "FLAC") return FileKind::flac;
    if (n == "MP3")  return FileKind::mp3;
    if (n == "AAC")  return FileKind::aac;
    return FileKind::wav;   // WAV, CAF, Ogg... are saved as WAV
}

std::vector<double> sampleRatesFor (FileKind k)
{
    if (k == FileKind::mp3 || k == FileKind::aac) return { 44100.0, 48000.0 };
    return { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
}

bool keepsMarkers (FileKind k) { return k == FileKind::wav || k == FileKind::aiff; }
bool keepsRegions (FileKind k) { return k == FileKind::wav; }

std::string saveAudioFile (const Buffer& audio, double sampleRate, const fs::path& target, const SaveOptions& o)
{
    if (audio.numChannels() == 0)
        return "Nothing to save.";
    std::error_code ec;
    if (! fs::is_directory (target.parent_path(), ec))
        return "The folder doesn't exist.";
    if (o.sampleRate > 0 && std::abs (o.sampleRate - sampleRate) >= 0.5)   // another rate: resample, markers follow
    {
        auto at = o;
        at.sampleRate = 0;
        at.markers = markersScaled (o.markers, o.sampleRate / sampleRate);
        return saveAudioFile (resample (audio, sampleRate, o.sampleRate), o.sampleRate, target, at);
    }
    const auto temp = temporaryNextTo (target);
    std::string error;

    if (o.kind == FileKind::mp3)
        error = writeMp3 (audio, sampleRate, temp, o.mp3Vbr, o.mp3Bitrate, o.mp3VbrQuality);
    else if (o.kind == FileKind::aac)
        error = writeAac (audio, sampleRate, temp, o.aacBitrate);
    else
    {
        const int bits = o.kind == FileKind::flac ? (o.bitsPerSample >= 24 ? 24 : 16)
                                                  : (o.bitsPerSample >= 32 ? 32 : o.bitsPerSample >= 24 ? 24 : 16);
        const bool asFloat = o.kind == FileKind::wav && bits == 32;
        // integer files: each chunk dithered (one random sequence through the file) or clamped to -1..1
        Random rng (12345);
        audiofile::ChunkPrep prep;
        if (! asFloat)
            prep = [&] (Buffer& chunk)
            {
                if (o.dither)
                    ditherInPlace (chunk, bits, rng);
                else
                    for (int c = 0; c < chunk.numChannels(); ++c)
                        for (float* p = chunk.writeChannel (c), *end = p + chunk.numFrames(); p != end; ++p) *p = std::clamp (*p, -1.0f, 1.0f);
            };
        Markers markers = keepsMarkers (o.kind) ? o.markers : Markers();
        if (o.kind == FileKind::wav)
            error = audiofile::writeWav (audio, sampleRate, temp, bits, asFloat, markers, prep);
        else if (o.kind == FileKind::aiff)
            error = audiofile::writeAiff (audio, sampleRate, temp, bits, markers, prep);
        else
            error = audiofile::writeFlac (audio, sampleRate, temp, bits, prep);
    }
    if (! error.empty())
    {
        fs::remove (temp, ec);
        return error;
    }
    fs::rename (temp, target, ec);   // replaces the target in one step
    if (ec)
    {
        fs::remove (temp, ec);
        return "Couldn't replace " + target.filename().string() + " (is it locked or read-only?)";
    }
    return {};
}

std::vector<fs::path> exportRegions (const Buffer& audio, double sampleRate, const Markers& markers, const fs::path& folder,
                                     const std::string& baseName, const SaveOptions& options, std::vector<std::string>& errors)
{
    std::vector<fs::path> written;
    std::error_code ec;
    if (! fs::is_directory (folder, ec) && ! fs::create_directories (folder, ec))
    {
        errors.push_back ("Can't create " + folder.string());
        return written;
    }
    int number = 0;
    auto sorted = markers;
    sortMarkers (sorted);
    for (const auto& r : sorted)
    {
        if (! r.isRegion()) continue;
        ++number;
        const std::int64_t start = std::clamp<std::int64_t> (r.position, 0, audio.numFrames());
        const std::int64_t len = std::clamp<std::int64_t> (r.length, 0, audio.numFrames() - start);
        if (len == 0) { errors.push_back (r.name + ": empty"); continue; }
        const auto name = text::legalFileName (baseName + " - " + text::padLeft (std::to_string (number), '0', 2) + " " + r.name);
        auto f = folder / (name + extensionFor (options.kind));
        for (int k = 2; fs::exists (f, ec); ++k) f = folder / (name + " (" + std::to_string (k) + ")" + extensionFor (options.kind));
        auto o = options;
        o.markers = markersAfterCrop (markers, start, len);
        for (auto it = o.markers.begin(); it != o.markers.end();)   // the region itself isn't needed in its own file
            it = (it->isRegion() && it->position == 0 && it->length == len && it->name == r.name) ? o.markers.erase (it) : it + 1;
        const auto err = saveAudioFile (copyRange (audio, start, len), sampleRate, f, o);
        if (! err.empty()) errors.push_back (r.name + ": " + err);
        else written.push_back (f);
    }
    return written;
}
} // namespace wuv
