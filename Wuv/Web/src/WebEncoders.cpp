// Wuv web: the MP3 encoder (LAME), as in Wuv/Source/Core/Encoders.cpp (writeMp3 is copied from it unchanged: keep
// the two in step). AAC is encoded by the browser (WebCodecs, in the page's JavaScript), so writeAac only says so.
#include "Encoders.h"
#include <lame.h>
#include <cstdio>
#include <cstring>

namespace wuv
{
std::string writeMp3 (const Buffer& audio, double sampleRate, const std::filesystem::path& dest, bool vbr, int bitrate, int vbrQuality)
{
    const Buffer stereoOrMono = audio.numChannels() > 2 ? conformChannels (audio, 2) : Buffer (audio);
    const int channels = stereoOrMono.numChannels();
    lame_global_flags* gf = lame_init();
    if (gf == nullptr)
        return "The MP3 encoder couldn't start.";
    struct Closer { lame_global_flags* g; ~Closer() { lame_close (g); } } closer { gf };
    lame_set_num_channels (gf, channels);
    lame_set_in_samplerate (gf, (int) std::lround (sampleRate));
    if (sampleRate > 48000.0)
        lame_set_out_samplerate (gf, std::lround (sampleRate) % 11025 == 0 ? 44100 : 48000);
    lame_set_mode (gf, channels == 1 ? MONO : JOINT_STEREO);
    lame_set_quality (gf, 2);   // the algorithm quality (2 = near best, still fast)
    if (vbr)
    {
        lame_set_VBR (gf, vbr_default);
        lame_set_VBR_quality (gf, (float) std::clamp (vbrQuality, 0, 9));
    }
    else
    {
        lame_set_VBR (gf, vbr_off);
        lame_set_brate (gf, std::clamp (bitrate, 32, 320));
    }
    lame_set_bWriteVbrTag (gf, 1);   // the LAME / Xing header: exact length and gapless playback
    if (lame_init_params (gf) < 0)
        return "The MP3 encoder doesn't accept these settings (" + std::to_string ((long long) std::lround (sampleRate)) + " Hz).";

    std::FILE* file = std::fopen (dest.c_str(), "wb");
    if (file == nullptr)
        return "Can't write to " + dest.parent_path().string();
    struct FileCloser { std::FILE* f; ~FileCloser() { if (f) std::fclose (f); } } fileCloser { file };
    const auto write = [file] (const unsigned char* d, size_t n) { return std::fwrite (d, 1, n, file) == n; };
    const int chunk = 8192;
    std::vector<unsigned char> mp3 ((size_t) (chunk * 5 / 4 + 7200));
    const float* left = stereoOrMono.readChannel (0);
    const float* right = stereoOrMono.readChannel (channels > 1 ? 1 : 0);
    for (int pos = 0; pos < stereoOrMono.numFrames(); pos += chunk)
    {
        const int n = std::min (chunk, stereoOrMono.numFrames() - pos);
        const int bytes = lame_encode_buffer_ieee_float (gf, left + pos, right + pos, n, mp3.data(), (int) mp3.size());
        if (bytes < 0)
            return "MP3 encoding failed (" + std::to_string (bytes) + ").";
        if (! write (mp3.data(), (size_t) bytes))
            return "Writing failed (is the disk full?)";
    }
    const int last = lame_encode_flush (gf, mp3.data(), (int) mp3.size());
    if (last > 0 && ! write (mp3.data(), (size_t) last))
        return "Writing failed (is the disk full?)";
    // the first frame was a placeholder for the LAME tag: write the real one there
    std::vector<unsigned char> tag (2880);
    const size_t tagSize = lame_get_lametag_frame (gf, tag.data(), tag.size());
    if (tagSize > 0 && tagSize <= tag.size())
    {
        if (std::fseek (file, 0, SEEK_SET) != 0 || ! write (tag.data(), tagSize))
            return "Writing failed (is the disk full?)";
    }
    fileCloser.f = nullptr;
    return std::fclose (file) == 0 ? std::string() : "Writing failed (is the disk full?)";
}

std::string writeAac (const Buffer&, double, const std::filesystem::path&, int)
{
    return "AAC is written by the browser";   // never reached: the web interface encodes AAC itself
}
} // namespace wuv
