// FLAC reading and writing through libFLAC (DEV/Libs/flac, Xiph's BSD licence; 0.42.0): see AudioFiles.h
#include "AudioFiles.h"
#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace wuv::audiofile
{
bool forEachChunkForFlac (const Buffer&, const ChunkPrep&, const std::function<bool (const Buffer&, int)>&);   // AudioFiles.cpp

namespace
{
struct Reading
{
    Decoded* out = nullptr;
    std::int64_t written = 0, capacity = 0;
    std::string problem;
};

FLAC__StreamDecoderWriteStatus onFrame (const FLAC__StreamDecoder*, const FLAC__Frame* frame, const FLAC__int32* const samples[], void* user)
{
    auto& r = *static_cast<Reading*> (user);
    auto& audio = r.out->audio;
    const int n = (int) frame->header.blocksize;
    const int channels = std::min ((int) frame->header.channels, audio.numChannels());
    if (r.written + n > std::numeric_limits<int>::max())
    {
        r.problem = "The file is too long (over " + std::to_string (std::numeric_limits<int>::max()) + " samples).";
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }
    if (r.written + n > r.capacity)   // the length wasn't known, or was wrong: grow (doubling) and trim at the end
    {
        r.capacity = std::min<std::int64_t> (std::max<std::int64_t> (r.capacity * 2, r.written + n), std::numeric_limits<int>::max());
        audio.resize (audio.numChannels(), (int) r.capacity, true);
    }
    const double scale = std::ldexp (1.0, 1 - (int) frame->header.bits_per_sample);
    for (int c = 0; c < channels; ++c)
    {
        float* to = audio.writeChannel (c) + r.written;
        for (int i = 0; i < n; ++i) to[i] = (float) ((double) samples[c][i] * scale);
    }
    r.written += n;
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

void onMetadata (const FLAC__StreamDecoder*, const FLAC__StreamMetadata* m, void* user)
{
    if (m->type != FLAC__METADATA_TYPE_STREAMINFO) return;
    auto& r = *static_cast<Reading*> (user);
    const auto& info = m->data.stream_info;
    r.out->sampleRate = info.sample_rate;
    r.out->bitsPerSample = (int) info.bits_per_sample;
    const auto total = (std::int64_t) info.total_samples;   // 0 = not known
    r.capacity = std::clamp<std::int64_t> (total > 0 ? total : 1 << 20, 1, std::numeric_limits<int>::max());
    r.out->audio.resize ((int) info.channels, (int) r.capacity);
}

void onError (const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus status, void* user)
{
    auto& r = *static_cast<Reading*> (user);
    if (r.problem.empty()) r.problem = std::string ("The FLAC data is damaged (") + FLAC__StreamDecoderErrorStatusString[status] + ").";
}
} // namespace

Decoded readFlac (const fs::path& path)
{
    Decoded out;
    Reading r;
    r.out = &out;
    auto* decoder = FLAC__stream_decoder_new();
    if (decoder == nullptr) { out.error = "Out of memory."; return out; }
    if (FLAC__stream_decoder_init_file (decoder, path.string().c_str(),   // (UTF-8: libFLAC widens it on Windows)
        onFrame, onMetadata, onError, &r) != FLAC__STREAM_DECODER_INIT_STATUS_OK)
        out.error = "Can't open the file.";
    else if (! FLAC__stream_decoder_process_until_end_of_stream (decoder) || r.written == 0)
        out.error = ! r.problem.empty() ? r.problem : "Reading the FLAC audio failed.";
    FLAC__stream_decoder_delete (decoder);   // (also closes the file)
    if (! out.error.empty()) return out;
    out.audio.resize (out.audio.numChannels(), (int) r.written, true);
    if (out.audio.numChannels() < 1 || out.audio.numChannels() > 32 || out.sampleRate < 1000)
        out.error = "This FLAC file's format isn't supported.";
    return out;
}

std::string writeFlac (const Buffer& audio, double sampleRate, const fs::path& path, int bits, const ChunkPrep& prep)
{
    const int channels = audio.numChannels();
    const auto rate = (unsigned) std::llround (sampleRate);
    if ((bits != 16 && bits != 24) || channels < 1 || channels > 8 || ! FLAC__format_sample_rate_is_valid (rate))
        return "FLAC can't store this audio (" + std::to_string (channels) + " channels, " + std::to_string (rate) + " Hz, "
               + std::to_string (bits) + " bits).";
    auto* encoder = FLAC__stream_encoder_new();
    if (encoder == nullptr) return "Out of memory.";
    FLAC__stream_encoder_set_channels (encoder, (unsigned) channels);
    FLAC__stream_encoder_set_bits_per_sample (encoder, (unsigned) bits);
    FLAC__stream_encoder_set_sample_rate (encoder, rate);
    FLAC__stream_encoder_set_compression_level (encoder, 5);
    FLAC__stream_encoder_set_total_samples_estimate (encoder, (FLAC__uint64) audio.numFrames());
    std::string error;
    if (FLAC__stream_encoder_init_file (encoder, path.string().c_str(), nullptr, nullptr) != FLAC__STREAM_ENCODER_INIT_STATUS_OK)
        error = "Can't write to " + path.parent_path().string();
    else
    {
        std::vector<std::vector<FLAC__int32>> ints ((std::size_t) channels, std::vector<FLAC__int32> ((std::size_t) chunkFrames));
        std::vector<const FLAC__int32*> rows;
        for (auto& v : ints) rows.push_back (v.data());
        const bool ok = forEachChunkForFlac (audio, prep, [&] (const Buffer& chunk, int n)
        {
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i) ints[(std::size_t) c][(std::size_t) i] = toFixed (chunk.sampleAt (c, i), bits);
            return FLAC__stream_encoder_process (encoder, rows.data(), (unsigned) n) != 0;
        });
        const bool finished = FLAC__stream_encoder_finish (encoder) != 0;   // writes the final header (length, checksum)
        if (! ok || ! finished) error = "Writing failed (is the disk full?)";
    }
    FLAC__stream_encoder_delete (encoder);
    return error;
}
} // namespace wuv::audiofile
