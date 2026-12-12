// The generated test recording shared by SampleCore's tests and its dependents' tests (Sample Cutter's): every case
// once (14 notes, ~19 s, 48 kHz stereo), with what the analysis must find; and a 24-bit WAV writer for it.

#pragma once

#include "ToneGen.h"
#include <SampleCore/Analyser.h>
#include <SampleCore/Files.h>
#include <filesystem>
#ifdef SAMPLECORE_WITH_JUCE
 #include <juce_audio_formats/juce_audio_formats.h>
#endif

namespace sctest
{
struct Expect
{
    int root;            // -1 = unclear
    samplecore::Label label;
    bool isLong;
    double cents = 0.0;  // checked when checkCents
    bool checkCents = false;
};

// The generated test recording: every case once, 0.6 s apart (14 notes, ~19 s, 48 kHz 24-bit stereo).
inline samplecore::Audio testRecording (std::vector<sctest::Tone>& tones, std::vector<Expect>& expects)
{
    using L = samplecore::Label;
    // The test recording: every case once, 0.6 s apart.
    double t = 0.5;
    auto add = [&] (Tone tone, Expect e, double gap = 0.6)
    {
        tone.start = t;
        tones.push_back (tone);
        expects.push_back (e);
        t += tone.dur + gap;
    };
    add ({ 0, 1.2, 28 }, { 28, L::plain, true, 0.0, true });                        // E1 long
    add ({ 0, 0.3, 33, 20 }, { 33, L::plain, false, 20.0, true });                  // A1 short, 20 c sharp
    add ({ 0, 0.3, 38, -15 }, { 38, L::plain, false, -15.0, true });                // D2 short, 15 c flat
    { Tone v { 0, 1.5, 43 }; v.vibratoCents = 40; v.vibratoHz = 5.5;                 // G2 long vibrato
      add (v, { 43, L::vibrato, true }); }
    { Tone f { 0, 0.32, 48 }; f.bendAt = 0.17; f.bendSemitones = -1;                 // C3 short, falls a semitone
      add (f, { 48, L::fall, false, 0.0, true }); }
    { Tone s { 0, 1.3, 40 }; s.bendAt = 0.45; s.bendSemitones = 1;                   // E2 long, slides to F2
      add (s, { 40, L::slide, true }); }
    { Tone c { 0, 1.0, 45 }; c.kind = Kind::inharmonic;                              // a clang: no pitch
      add (c, { -1, L::unclear, true }); }
    { Tone h { 0, 1.5, 67 }; h.kind = Kind::sine;                                    // G4 harmonic
      add (h, { 67, L::harmonic, true }); }
    add ({ 0, 0.2, 36 }, { 36, L::plain, false }, 0.02);   // C2, re-plucked 220 ms later (the string muted 20 ms)
    add ({ 0, 0.3, 36 }, { 36, L::plain, false });
    add ({ 0, 1.2, 28 }, { 28, L::plain, true, 0.0, true });                        // E1 long, then 3 E1s with a weak
    for (int k = 0; k < 3; ++k)                                                     // fundamental (read an octave up)
    { Tone w { 0, 0.3, 28 }; w.kind = Kind::weakFundamental; add (w, { 28, L::plain, false }); }

    auto audio = sctest::silence (t + 0.5);
    for (const auto& tone : tones)
        sctest::render (audio, tone);
    return audio;
}

// 24-bit WAV, plain C++ (2.0.1: for programs without JUCE; the same bytes as the JUCE one below)
inline bool writeTestWav (const samplecore::Audio& a, const std::filesystem::path& file)
{
    std::string error;
    return samplecore::writeWav (file, a.channels, a.rate, 24, false, error);
}

#ifdef SAMPLECORE_WITH_JUCE
inline void writeTestWav (const samplecore::Audio& a, const juce::File& file)
{
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
        return;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (a.rate)
                                                   .withNumChannels (a.numChannels()).withBitsPerSample (24));
    if (writer == nullptr)
        return;
    std::vector<const float*> ptrs;
    for (const auto& c : a.channels)
        ptrs.push_back (c.data());
    writer->writeFromFloatArrays (ptrs.data(), a.numChannels(), a.frames());
}
#endif

} // namespace sctest
