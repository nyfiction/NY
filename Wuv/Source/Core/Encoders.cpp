#include "Encoders.h"
#include "Platform.h"
#include <lame.h>
#if defined (__APPLE__)
 #include <AudioToolbox/AudioToolbox.h>
#endif
#include <algorithm>
#include <cmath>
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

    std::FILE* file = platform::openFile (dest, "wb");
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

std::string writeAac (const Buffer& audioIn, double sampleRate, const std::filesystem::path& dest, int bitrateKbps)
{
    Buffer audio = audioIn.numChannels() > 2 ? conformChannels (audioIn, 2) : Buffer (audioIn);
    double rate = sampleRate;
    if (rate > 48000.0)
    {
        const double to = std::lround (rate) % 11025 == 0 ? 44100.0 : 48000.0;
        audio = resample (audio, rate, to);
        rate = to;
    }
#if ! defined (__APPLE__)
    return writeAacWithSystem (audio, rate, dest, bitrateKbps);   // (Windows: MediaFoundation.cpp)
#else
    const int channels = audio.numChannels();

    AudioStreamBasicDescription aac {};
    aac.mFormatID = kAudioFormatMPEG4AAC;
    aac.mSampleRate = rate;
    aac.mChannelsPerFrame = (UInt32) channels;
    aac.mFramesPerPacket = 1024;

    AudioStreamBasicDescription pcm {};
    pcm.mFormatID = kAudioFormatLinearPCM;
    pcm.mSampleRate = rate;
    pcm.mChannelsPerFrame = (UInt32) channels;
    pcm.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    pcm.mBitsPerChannel = 32;
    pcm.mBytesPerFrame = 4;
    pcm.mBytesPerPacket = 4;
    pcm.mFramesPerPacket = 1;

    const auto& path = dest.native();
    CFURLRef url = CFURLCreateFromFileSystemRepresentation (nullptr, (const UInt8*) path.c_str(), (CFIndex) path.size(), false);
    ExtAudioFileRef file = nullptr;
    OSStatus err = ExtAudioFileCreateWithURL (url, kAudioFileM4AType, &aac, nullptr, kAudioFileFlags_EraseFile, &file);
    CFRelease (url);
    if (err != noErr || file == nullptr)
        return "The AAC encoder couldn't create the file (error " + std::to_string ((int) err) + ").";
    struct Closer { ExtAudioFileRef f; ~Closer() { if (f) ExtAudioFileDispose (f); } } closer { file };

    err = ExtAudioFileSetProperty (file, kExtAudioFileProperty_ClientDataFormat, sizeof (pcm), &pcm);
    if (err != noErr)
        return "The AAC encoder doesn't accept this audio (error " + std::to_string ((int) err) + ").";
    AudioConverterRef converter = nullptr;
    UInt32 size = sizeof (converter);
    if (ExtAudioFileGetProperty (file, kExtAudioFileProperty_AudioConverter, &size, &converter) == noErr && converter)
    {
        // constant bitrate (the default lets the encoder spend fewer bits on simple material than asked)
        UInt32 mode = kAudioCodecBitRateControlMode_Constant;
        AudioConverterSetProperty (converter, kAudioCodecPropertyBitRateControlMode, sizeof (mode), &mode);
        UInt32 bitrate = (UInt32) std::clamp (bitrateKbps, 32, 320) * 1000;
        // the encoder only offers some bitrates for each rate / channel count: take the nearest it allows
        UInt32 propSize = 0;
        if (AudioConverterGetPropertyInfo (converter, kAudioConverterApplicableEncodeBitRates, &propSize, nullptr) == noErr && propSize > 0)
        {
            std::vector<AudioValueRange> ranges (propSize / sizeof (AudioValueRange));
            if (AudioConverterGetProperty (converter, kAudioConverterApplicableEncodeBitRates, &propSize, ranges.data()) == noErr)
            {
                double best = 0, bestDist = 1e12;
                for (const auto& r : ranges)
                    for (double v : { r.mMinimum, r.mMaximum })
                        if (std::abs (v - bitrate) < bestDist) { bestDist = std::abs (v - bitrate); best = v; }
                if (best > 0) bitrate = (UInt32) best;
            }
        }
        AudioConverterSetProperty (converter, kAudioConverterEncodeBitRate, sizeof (bitrate), &bitrate);
        CFArrayRef config = nullptr;
        ExtAudioFileSetProperty (file, kExtAudioFileProperty_ConverterConfig, sizeof (config), &config);
    }

    const int chunk = 4096;
    for (int pos = 0; pos < audio.numFrames(); pos += chunk)
    {
        const int n = std::min (chunk, audio.numFrames() - pos);
        std::vector<char> storage (offsetof (AudioBufferList, mBuffers) + sizeof (::AudioBuffer) * (size_t) channels);
        auto* list = reinterpret_cast<AudioBufferList*> (storage.data());
        list->mNumberBuffers = (UInt32) channels;
        for (int c = 0; c < channels; ++c)
        {
            list->mBuffers[c].mNumberChannels = 1;
            list->mBuffers[c].mDataByteSize = (UInt32) n * 4;
            list->mBuffers[c].mData = const_cast<float*> (audio.readChannel (c, pos));
        }
        err = ExtAudioFileWrite (file, (UInt32) n, list);
        if (err != noErr)
            return "AAC encoding failed (error " + std::to_string ((int) err) + ").";
    }
    err = ExtAudioFileDispose (file);
    closer.f = nullptr;
    return err == noErr ? std::string() : "Finishing the AAC file failed (error " + std::to_string ((int) err) + ").";
#endif
}
} // namespace wuv
