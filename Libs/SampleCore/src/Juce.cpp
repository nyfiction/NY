#include <SampleCore/Juce.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace samplecore
{
namespace
{
    std::filesystem::path pathOf (const juce::File& f) { return std::filesystem::path (f.getFullPathName().toStdString()); }
}

bool loadAudio (const juce::File& file, Audio& out, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "can't read " + file.getFileName() + " (not a WAV, AIFF or FLAC file?)";
        return false;
    }
    const auto length = reader->lengthInSamples;
    if (length <= 0 || length > (juce::int64) std::numeric_limits<int>::max() || reader->numChannels == 0)
    {
        error = file.getFileName() + " is empty or too long";
        return false;
    }
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) length);
    if (! reader->read (&buffer, 0, (int) length, 0, true, true))
    {
        error = "error reading " + file.getFileName();
        return false;
    }
    out.rate = reader->sampleRate;
    out.bits = (int) reader->bitsPerSample;
    out.isFloat = reader->usesFloatingPointData;
    out.channels.assign ((size_t) buffer.getNumChannels(), {});
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        out.channels[(size_t) c].assign (buffer.getReadPointer (c), buffer.getReadPointer (c) + buffer.getNumSamples());
    return true;
}

bool writeWav (const juce::File& file, const Channels& ch, double rate, int bits, bool isFloat, juce::String& error)
{
    const auto temp = file.getParentDirectory().getChildFile ("." + file.getFileNameWithoutExtension() + ".tmp.wav");
    temp.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream (temp.createOutputStream());
        if (stream == nullptr)
        {
            error = "can't write " + file.getFullPathName();
            return false;
        }
        using SF = juce::AudioFormatWriterOptions::SampleFormat;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (rate)
                                                       .withNumChannels ((int) ch.size())
                                                       .withBitsPerSample (isFloat ? 32 : bits)
                                                       .withSampleFormat (isFloat ? SF::floatingPoint : SF::integral));
        if (writer == nullptr)
        {
            error = "can't make a " + juce::String (bits) + "-bit WAV writer for " + file.getFileName();
            return false;
        }
        std::vector<const float*> ptrs;
        for (const auto& c : ch)
            ptrs.push_back (c.data());
        if (! writer->writeFromFloatArrays (ptrs.data(), (int) ch.size(), ch.empty() ? 0 : (int) ch[0].size()))
        {
            error = "error writing " + file.getFileName();
            temp.deleteFile();
            return false;
        }
    }
    if (! temp.moveFileTo (file))
    {
        error = "can't replace " + file.getFullPathName();
        temp.deleteFile();
        return false;
    }
    return true;
}

bool writeText (const juce::File& file, const juce::String& text, juce::String& error)
{
    const auto temp = file.getParentDirectory().getChildFile ("." + file.getFileName() + ".tmp");
    if (! temp.replaceWithText (text) || ! temp.moveFileTo (file))
    {
        temp.deleteFile();
        error = "can't write " + file.getFullPathName();
        return false;
    }
    return true;
}

juce::String toJson (const juce::var& v)
{
    return juce::JSON::toString (v, juce::JSON::FormatOptions{}.withMaxDecimalPlaces (4));
}

bool writeZoneFile (const ZoneSet& zs, const juce::File& wav, HeldChoice held, int sourceBits, bool isFloat, juce::String& error)
{
    std::string e;
    const bool ok = writeZoneFile (zs, pathOf (wav), held, sourceBits, isFloat, e);
    if (! ok)
        error = juce::String::fromUTF8 (e.c_str());
    return ok;
}

bool readZoneFile (const juce::File& json, ZoneFile& out, juce::String& error)
{
    std::string e;
    const bool ok = readZoneFile (pathOf (json), out, e);
    if (! ok)
        error = juce::String::fromUTF8 (e.c_str());
    return ok;
}
} // namespace samplecore
