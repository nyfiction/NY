// Everything else macOS can decode - MP3, AAC / M4A / MP4, CAF, Ogg (Vorbis, Opus) and others - through AudioToolbox's
// ExtAudioFile, as 32-bit float at the file's own rate (0.42.0). ExtAudioFile also takes away the encoder's start-up
// delay and padding where the file records them, so MP3 / AAC files come back at their real length.
// The web version has none of this: the browser decodes those files there.
#include "AudioFiles.h"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

#if defined (__APPLE__)
 #include <AudioToolbox/AudioToolbox.h>
#endif

namespace wuv::audiofile
{
#if defined (__APPLE__)
bool systemDecoderAvailable() { return true; }

Decoded readWithSystem (const fs::path& path)
{
    Decoded out;
    const auto& name = path.native();
    CFURLRef url = CFURLCreateFromFileSystemRepresentation (nullptr, (const UInt8*) name.c_str(), (CFIndex) name.size(), false);
    ExtAudioFileRef file = nullptr;
    const OSStatus opened = url != nullptr ? ExtAudioFileOpenURL (url, &file) : -1;
    if (url != nullptr) CFRelease (url);
    if (opened != noErr || file == nullptr) { out.error = "Wuv can't read this kind of file."; return out; }

    AudioStreamBasicDescription source {};
    UInt32 size = sizeof (source);
    SInt64 declared = 0;
    UInt32 lengthSize = sizeof (declared);
    if (ExtAudioFileGetProperty (file, kExtAudioFileProperty_FileDataFormat, &size, &source) != noErr
        || ExtAudioFileGetProperty (file, kExtAudioFileProperty_FileLengthFrames, &lengthSize, &declared) != noErr)
    {
        ExtAudioFileDispose (file);
        out.error = "Wuv can't read this kind of file.";
        return out;
    }
    const int channels = (int) source.mChannelsPerFrame;
    if (channels < 1 || channels > 32)
    {
        ExtAudioFileDispose (file);
        out.error = "Unsupported number of channels: " + std::to_string (channels);
        return out;
    }
    AudioStreamBasicDescription client {};   // what we ask for: 32-bit float, one buffer per channel, the file's rate
    client.mSampleRate = source.mSampleRate;
    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    client.mBytesPerPacket = client.mBytesPerFrame = 4;
    client.mFramesPerPacket = 1;
    client.mChannelsPerFrame = (UInt32) channels;
    client.mBitsPerChannel = 32;
    if (ExtAudioFileSetProperty (file, kExtAudioFileProperty_ClientDataFormat, sizeof (client), &client) != noErr)
    {
        ExtAudioFileDispose (file);
        out.error = "macOS can't decode this file.";
        return out;
    }

    constexpr std::int64_t limit = std::numeric_limits<int>::max();
    std::int64_t capacity = std::clamp<std::int64_t> (declared > 0 ? declared : 1 << 20, 1, limit), written = 0;
    out.audio.resize (channels, (int) capacity);
    std::vector<std::uint8_t> listBytes (offsetof (AudioBufferList, mBuffers) + sizeof (::AudioBuffer) * (std::size_t) channels);
    auto* list = reinterpret_cast<AudioBufferList*> (listBytes.data());
    const int block = 32768;
    for (;;)
    {
        if (written + block > capacity)
        {
            if (capacity == limit) { out.error = "The file is too long (over " + std::to_string (limit) + " samples)."; break; }
            capacity = std::min (std::max (capacity * 2, written + block), limit);
            out.audio.resize (channels, (int) capacity, true);
        }
        UInt32 frames = (UInt32) std::min<std::int64_t> (block, capacity - written);
        list->mNumberBuffers = (UInt32) channels;
        for (int c = 0; c < channels; ++c)
            list->mBuffers[c] = { 1, frames * 4, out.audio.writeChannel (c) + written };
        if (ExtAudioFileRead (file, &frames, list) != noErr) { out.error = "Decoding the audio failed."; break; }
        if (frames == 0) break;
        written += frames;
    }
    ExtAudioFileDispose (file);
    if (! out.error.empty()) return out;
    out.audio.resize (channels, (int) written, true);
    out.sampleRate = source.mSampleRate;
    if (source.mFormatID == kAudioFormatLinearPCM)   // e.g. a CAF holding plain samples
    {
        out.bitsPerSample = (int) source.mBitsPerChannel;
        out.floatingPoint = (source.mFormatFlags & kAudioFormatFlagIsFloat) != 0;
    }
    else   // decoded lossy audio
    {
        out.bitsPerSample = 32;
        out.floatingPoint = true;
    }
    return out;
}
#elif ! defined (_WIN32)   // (Windows: MediaFoundation.cpp)
bool systemDecoderAvailable() { return false; }

Decoded readWithSystem (const fs::path&)
{
    Decoded out;
    out.error = "Wuv can't read this kind of file.";
    return out;
}
#endif
} // namespace wuv::audiofile
