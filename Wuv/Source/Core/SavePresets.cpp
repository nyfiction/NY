#include "SavePresets.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace wuv
{
const std::vector<SavePreset>& savePresets()
{
    static const std::vector<SavePreset> list {
        { "WAV (Best)", FileKind::wav, 0, 0, 0, "WAV at the recording's own sample rate and bits: nothing lost" },
        { "MP3 (ACX)", FileKind::mp3, 44100, 0, 256, "MP3 for ACX / Audible: 44.1 kHz, constant 256 kbps (ACX asks for 192 or more)" },
        { "MP3 (Music)", FileKind::mp3, 44100, 0, 320, "MP3 for music: 44.1 kHz, 320 kbps (the most MP3 allows)" },
        { "MP3 (Podcast)", FileKind::mp3, 44100, 0, 192, "MP3 for podcast hosts: 44.1 kHz, 192 kbps" },
        { "FLAC (Archive)", FileKind::flac, 0, 24, 0, "FLAC: lossless and about half a WAV's size, at the recording's own sample rate, 24-bit" },
    };
    return list;
}

const SavePreset* savePresetNamed (const std::string& name)
{
    for (const auto& p : savePresets()) if (p.name == name) return &p;
    return nullptr;
}

namespace
{
bool lossy (FileKind k) { return k == FileKind::mp3 || k == FileKind::aac; }
double ownRateFor (FileKind k, double rate)
{
    if (! lossy (k)) return rate;
    const auto rates = sampleRatesFor (k);
    if (std::find (rates.begin(), rates.end(), rate) != rates.end()) return rate;
    return std::lround (rate) % 11025 == 0 ? 44100.0 : 48000.0;
}
int ownBitsFor (FileKind k, const AudioTraits& a)
{
    int bits = a.floating ? 32 : std::clamp (a.bits, 16, 32);
    if (a.bits <= 0) bits = 24;
    if (k == FileKind::flac) bits = std::min (24, bits);
    if (k == FileKind::aiff && a.floating) bits = 24;
    return bits;
}
} // namespace

void useOwnSettings (SaveOptions& o, FileKind k, const AudioTraits& a)
{
    o.kind = k;
    o.sampleRate = ownRateFor (k, a.sampleRate);
    o.bitsPerSample = lossy (k) ? 24 : ownBitsFor (k, a);
}

void applySavePreset (const SavePreset& p, SaveOptions& o, const AudioTraits& a)
{
    useOwnSettings (o, p.kind, a);
    if (p.sampleRate > 0) o.sampleRate = p.sampleRate;
    if (p.bits > 0) o.bitsPerSample = p.kind == FileKind::flac ? std::min (24, p.bits) : p.bits;
    if (p.kind == FileKind::mp3) { o.mp3Vbr = false; o.mp3Bitrate = p.kbps; }
    if (p.kind == FileKind::aac) o.aacBitrate = p.kbps;
}

std::string matchingSavePreset (const SaveOptions& o, const AudioTraits& a)
{
    for (const auto& p : savePresets())
    {
        SaveOptions want;
        applySavePreset (p, want, a);
        if (want.kind != o.kind || std::abs (want.sampleRate - o.sampleRate) > 0.5) continue;
        if (o.kind == FileKind::mp3 ? (o.mp3Vbr || o.mp3Bitrate != want.mp3Bitrate)
            : o.kind == FileKind::aac ? o.aacBitrate != want.aacBitrate
            : o.bitsPerSample != want.bitsPerSample) continue;
        return p.name;
    }
    return {};
}

std::string customSaveText (const SaveOptions& o, const AudioTraits& a)
{
    std::ostringstream s;
    const double own = ownRateFor (o.kind, a.sampleRate);
    s << extensionFor (o.kind).substr (1) << ' ' << (std::abs (o.sampleRate - own) < 0.5 ? 0L : std::lround (o.sampleRate)) << ' ';
    if (o.kind == FileKind::mp3) s << (o.mp3Vbr ? std::string ("vbr") : std::to_string (o.mp3Bitrate));
    else if (o.kind == FileKind::aac) s << o.aacBitrate;
    else s << o.bitsPerSample;
    return s.str();
}

bool applyCustomSaveText (const std::string& text, SaveOptions& o, const AudioTraits& a)
{
    std::istringstream s (text);
    std::string ext, detail;
    long rate = 0;
    if (! (s >> ext >> rate >> detail)) return false;
    FileKind kind;
    if (ext == "wav") kind = FileKind::wav;
    else if (ext == "aif" || ext == "aiff") kind = FileKind::aiff;
    else if (ext == "flac") kind = FileKind::flac;
    else if (ext == "mp3") kind = FileKind::mp3;
    else if (ext == "m4a" || ext == "aac") kind = FileKind::aac;
    else return false;
    useOwnSettings (o, kind, a);
    if (rate > 0)
    {
        const auto rates = sampleRatesFor (kind);
        if (std::find (rates.begin(), rates.end(), (double) rate) != rates.end()) o.sampleRate = (double) rate;
    }
    const int n = std::atoi (detail.c_str());
    if (kind == FileKind::mp3) { o.mp3Vbr = detail == "vbr"; if (n > 0) o.mp3Bitrate = n; }
    else if (kind == FileKind::aac) { if (n > 0) o.aacBitrate = n; }
    else if (n == 16 || n == 24 || n == 32) o.bitsPerSample = kind == FileKind::flac ? std::min (24, n) : n;
    return true;
}
} // namespace wuv
