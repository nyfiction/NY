// Windows (1.0.28): what macOS's AudioToolbox does for Wuv elsewhere - decoding MP3 / AAC / M4A / WMA and other
// compressed files (AudioFiles.h readWithSystem) and writing AAC in an .m4a (Encoders.h writeAac) - through Windows'
// own Media Foundation. Not compiled on macOS (SystemDecode.cpp / Encoders.cpp have the AudioToolbox versions).
#if defined (_WIN32)
#include "AudioFiles.h"
#include "Encoders.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace wuv
{
namespace
{
// COM and Media Foundation for the length of one call (a thread that already set COM up keeps its own mode)
struct MediaSession
{
    HRESULT com = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    bool started = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE));
    ~MediaSession()
    {
        if (started) MFShutdown();
        if (SUCCEEDED (com)) CoUninitialize();
    }
};

ComPtr<IMFMediaType> audioType (const GUID& subtype, UINT32 channels, UINT32 rate, UINT32 bits)
{
    ComPtr<IMFMediaType> t;
    if (FAILED (MFCreateMediaType (&t))) return nullptr;
    t->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID (MF_MT_SUBTYPE, subtype);
    t->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, channels);
    t->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    t->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, bits);
    if (subtype != MFAudioFormat_AAC)
    {
        t->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * bits / 8);
        t->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * channels * bits / 8);
        t->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    }
    return t;
}
} // namespace

namespace audiofile
{
bool systemDecoderAvailable() { return true; }

Decoded readWithSystem (const fs::path& path)
{
    Decoded out;
    MediaSession session;
    if (! session.started) { out.error = "Windows' media decoders aren't available."; return out; }
    ComPtr<IMFSourceReader> reader;
    if (FAILED (MFCreateSourceReaderFromURL (path.wstring().c_str(), nullptr, &reader)))
    {
        out.error = "Wuv can't read this kind of file.";
        return out;
    }
    const DWORD audio = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader->SetStreamSelection (audio, TRUE);
    ComPtr<IMFMediaType> native;
    if (FAILED (reader->GetNativeMediaType (audio, 0, &native))) { out.error = "This file holds no audio Wuv can read."; return out; }
    UINT32 channels = 0, rate = 0;
    native->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels);
    native->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    if (channels < 1 || channels > 32 || rate == 0) { out.error = "Unsupported audio format."; return out; }
    GUID subtype {};
    native->GetGUID (MF_MT_SUBTYPE, &subtype);
    UINT32 nativeBits = 0;
    native->GetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, &nativeBits);

    // what we ask for: 32-bit float at the file's own rate and channel count
    auto want = audioType (MFAudioFormat_Float, channels, rate, 32);
    if (want == nullptr || FAILED (reader->SetCurrentMediaType (audio, nullptr, want.Get())))
    {
        out.error = "Windows can't decode this file.";
        return out;
    }
    std::vector<float> interleaved;
    for (;;)
    {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED (reader->ReadSample (audio, 0, nullptr, &flags, nullptr, &sample))) { out.error = "Decoding the audio failed."; return out; }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) break;
        if (sample == nullptr) continue;
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED (sample->ConvertToContiguousBuffer (&buffer))) continue;
        BYTE* data = nullptr;
        DWORD bytes = 0;
        if (SUCCEEDED (buffer->Lock (&data, nullptr, &bytes)))
        {
            const auto n = bytes / sizeof (float);
            const auto at = interleaved.size();
            interleaved.resize (at + n);
            std::memcpy (interleaved.data() + at, data, n * sizeof (float));
            buffer->Unlock();
        }
        if (interleaved.size() / channels > (size_t) std::numeric_limits<int>::max()) { out.error = "The file is too long."; return out; }
    }
    const int frames = (int) (interleaved.size() / channels);
    out.audio.resize ((int) channels, frames);
    for (int c = 0; c < (int) channels; ++c)
    {
        float* dst = out.audio.writeChannel (c);
        for (int i = 0; i < frames; ++i) dst[i] = interleaved[(size_t) i * channels + (size_t) c];
    }
    out.sampleRate = rate;
    const bool pcm = subtype == MFAudioFormat_PCM || subtype == MFAudioFormat_Float;
    out.bitsPerSample = pcm && nativeBits > 0 ? (int) nativeBits : 32;
    out.floatingPoint = ! pcm || subtype == MFAudioFormat_Float;
    return out;
}
} // namespace audiofile

// AAC in an .m4a. Windows' AAC encoder takes 16-bit PCM at 44.1 or 48 kHz, 1 or 2 channels, and offers 96, 128, 160
// and 192 kbps: the nearest of those is used.
std::string writeAacWithSystem (const Buffer& audioIn, double sampleRate, const std::filesystem::path& dest, int bitrateKbps)
{
    Buffer audio (audioIn);
    double rate = sampleRate;
    if (std::lround (rate) != 44100 && std::lround (rate) != 48000)
    {
        const double to = std::lround (rate) % 11025 == 0 ? 44100.0 : 48000.0;
        audio = resample (audio, rate, to);
        rate = to;
    }
    const UINT32 channels = (UINT32) audio.numChannels(), hz = (UINT32) std::lround (rate);
    MediaSession session;
    if (! session.started) return "Windows' AAC encoder isn't available.";

    ComPtr<IMFAttributes> attributes;
    MFCreateAttributes (&attributes, 1);
    attributes->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    std::error_code ec;
    std::filesystem::remove (dest, ec);
    ComPtr<IMFSinkWriter> writer;
    if (FAILED (MFCreateSinkWriterFromURL (dest.wstring().c_str(), nullptr, attributes.Get(), &writer)))
        return "The AAC encoder couldn't create the file.";

    const UINT32 offered[] = { 12000, 16000, 20000, 24000 };   // bytes per second = 96 / 128 / 160 / 192 kbps
    const UINT32 wanted = (UINT32) std::clamp (bitrateKbps, 32, 320) * 1000 / 8;
    UINT32 bytesPerSecond = offered[0];
    for (UINT32 o : offered)
        if (std::abs ((long) o - (long) wanted) < std::abs ((long) bytesPerSecond - (long) wanted)) bytesPerSecond = o;
    auto outType = audioType (MFAudioFormat_AAC, channels, hz, 16);
    outType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
    DWORD stream = 0;
    if (FAILED (writer->AddStream (outType.Get(), &stream))) return "Windows' AAC encoder doesn't offer this format.";
    auto inType = audioType (MFAudioFormat_PCM, channels, hz, 16);
    if (FAILED (writer->SetInputMediaType (stream, inType.Get(), nullptr))) return "The AAC encoder doesn't accept this audio.";
    if (FAILED (writer->BeginWriting())) return "The AAC encoder couldn't start.";

    const int total = audio.numFrames(), block = 4096;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        ComPtr<IMFMediaBuffer> buffer;
        const DWORD bytes = (DWORD) n * channels * 2;
        if (FAILED (MFCreateMemoryBuffer (bytes, &buffer))) return "Out of memory while encoding.";
        BYTE* data = nullptr;
        buffer->Lock (&data, nullptr, nullptr);
        auto* s = reinterpret_cast<int16_t*> (data);
        for (int i = 0; i < n; ++i)
            for (UINT32 c = 0; c < channels; ++c)
            {
                const float v = std::clamp (audio.readChannel ((int) c)[pos + i], -1.0f, 1.0f);
                *s++ = (int16_t) std::lround (v * 32767.0f);
            }
        buffer->Unlock();
        buffer->SetCurrentLength (bytes);
        ComPtr<IMFSample> sample;
        MFCreateSample (&sample);
        sample->AddBuffer (buffer.Get());
        sample->SetSampleTime ((LONGLONG) std::llround ((double) pos * 1.0e7 / hz));
        sample->SetSampleDuration ((LONGLONG) std::llround ((double) n * 1.0e7 / hz));
        if (FAILED (writer->WriteSample (stream, sample.Get()))) return "AAC encoding failed.";
    }
    if (FAILED (writer->Finalize())) return "Finishing the AAC file failed.";
    return {};
}
} // namespace wuv
#endif
