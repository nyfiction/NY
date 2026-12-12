// SampleCore::Flac: FLAC files for the plain loadAudio, decoded by miniaudio (public domain), the app's own copy
// (makeasound builds one). Registered when the program starts.
//
// The decoder is asked for 32-bit whole numbers at the file's own channels and rate: FLAC decodes to exactly that
// (each sample left-justified in 32 bits), so nothing is converted on the way; the bit depth comes from the file's
// STREAMINFO block.
#include <SampleCore/Audio.h>
#include <miniaudio.h>
#include <cstdint>
#include <fstream>
#include <limits>

namespace samplecore
{
namespace
{
    // STREAMINFO (the first metadata block, after "fLaC"): bits per sample - 1 in 5 bits at bytes 12-13 of its body
    int flacBits (const std::filesystem::path& file)
    {
        std::ifstream in (file, std::ios::binary);
        unsigned char h[4 + 4 + 34] {};
        if (! in.read ((char*) h, sizeof (h)) || h[0] != 'f' || h[1] != 'L' || h[2] != 'a' || h[3] != 'C' || (h[4] & 0x7F) != 0)
            return 0;
        const unsigned char* body = h + 8;
        return (((body[12] & 0x01) << 4) | (body[13] >> 4)) + 1;
    }

    bool readFlac (const std::filesystem::path& file, Audio& out, std::string& error)
    {
        const auto name = file.filename().string();
        const int bits = flacBits (file);
        ma_decoder decoder;
        auto config = ma_decoder_config_init (ma_format_s32, 0, 0);   // its own channels and rate
        config.encodingFormat = ma_encoding_format_flac;
        if (bits == 0 || ma_decoder_init_file (file.string().c_str(), &config, &decoder) != MA_SUCCESS)
        {
            error = "can't read " + name + " (not a WAV, AIFF or FLAC file?)";
            return false;
        }
        ma_uint64 frames = 0;
        ma_decoder_get_length_in_pcm_frames (&decoder, &frames);
        const int channels = (int) decoder.outputChannels;
        if (frames == 0 || frames > (ma_uint64) std::numeric_limits<int>::max() || channels == 0)
        {
            ma_decoder_uninit (&decoder);
            error = name + " is empty or too long";
            return false;
        }
        out.channels.assign ((size_t) channels, std::vector<float> ((size_t) frames));
        std::vector<std::int32_t> block ((size_t) channels * 4096);
        ma_uint64 done = 0;
        while (done < frames)
        {
            ma_uint64 got = 0;
            ma_decoder_read_pcm_frames (&decoder, block.data(), 4096, &got);
            if (got == 0)
                break;
            for (ma_uint64 f = 0; f < got && done + f < frames; ++f)
                for (int c = 0; c < channels; ++c)
                    out.channels[(size_t) c][(size_t) (done + f)] = sampleFromWhole (block[(size_t) (f * (ma_uint64) channels + (ma_uint64) c)]);
            done += got;
        }
        out.rate = (double) decoder.outputSampleRate;
        out.bits = bits;
        out.isFloat = false;
        ma_decoder_uninit (&decoder);
        if (done < frames)
        {
            error = "error reading " + name;
            return false;
        }
        return true;
    }

    const bool registered = [] { setFlacReader (&readFlac); return true; }();
}
} // namespace samplecore
