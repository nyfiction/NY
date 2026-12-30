#include "TestHost.h"
#include "../../Source/BuildPaths.h"
#include <SampleCore/Files.h>
#include <algorithm>
#include <cmath>
#include <random>
#include <cstdlib>

namespace jungtest
{
std::filesystem::path& outputFolder()
{
    static std::filesystem::path folder;
    return folder;
}

std::filesystem::path tempRoot()
{
    const char* v = std::getenv ("JUNG_TEST_TEMP");
    return v != nullptr && *v != 0 ? std::filesystem::path (v) : std::filesystem::temp_directory_path();
}

std::filesystem::path tempFolder (const std::string& name)
{
    const auto f = tempRoot() / "JungTestsPlain" / name;
    std::error_code ec;
    std::filesystem::remove_all (f, ec);
    std::filesystem::create_directories (f, ec);
    return f;
}

//==============================================================================
// Audio

void Audio::resize (int ch, int frames)
{
    data.assign ((size_t) std::max (0, ch), std::vector<float> ((size_t) std::max (0, frames), 0.0f));
    numFrames = std::max (0, frames);
}

void Audio::clear()
{
    for (auto& c : data)
        std::fill (c.begin(), c.end(), 0.0f);
}

float Audio::peak (int ch, int start, int count) const
{
    float m = 0.0f;
    for (int n = std::max (0, start); n < std::min (numFrames, start + count); ++n)
        m = std::max (m, std::abs (at (ch, n)));
    return m;
}

double Audio::rms (int ch, int start, int count) const
{
    double sum = 0.0;
    int k = 0;
    for (int n = std::max (0, start); n < std::min (numFrames, start + count); ++n, ++k)
        sum += (double) at (ch, n) * at (ch, n);
    return k > 0 ? std::sqrt (sum / k) : 0.0;
}

Audio Audio::part (int firstChannel, int count, int start, int frames) const
{
    if (frames < 0)
        frames = numFrames - start;
    Audio out (count, frames);
    for (int c = 0; c < count; ++c)
        for (int n = 0; n < frames; ++n)
            out.at (c, n) = at (firstChannel + c, start + n);
    return out;
}

std::vector<float*> Audio::pointers()
{
    std::vector<float*> p;
    for (auto& c : data)
        p.push_back (c.data());
    return p;
}

//==============================================================================
// Midi

namespace
{
    std::uint8_t byte7 (int v) { return (std::uint8_t) std::clamp (v, 0, 127); }
    std::uint8_t status (int kind, int channel) { return (std::uint8_t) (kind | (std::clamp (channel, 1, 16) - 1)); }
}

void Midi::raw (std::uint8_t a, std::uint8_t b, std::uint8_t c, int bytes, int offset)
{
    jung::MidiEvent e;
    e.offset = offset;
    e.message.bytes[0] = a;
    if (bytes > 1) e.message.bytes[1] = b;
    if (bytes > 2) e.message.bytes[2] = c;
    events.push_back (e);
}

void Midi::noteOn (int channel, int note, float velocity, int offset)
{
    noteOn7 (channel, note, (int) std::lround (std::clamp (velocity, 0.0f, 1.0f) * 127.0f), offset);
}
void Midi::noteOn7 (int channel, int note, int velocity, int offset) { raw (status (0x90, channel), byte7 (note), byte7 (velocity), 3, offset); }
void Midi::noteOff (int channel, int note, int offset) { raw (status (0x80, channel), byte7 (note), 0, 3, offset); }
void Midi::controller (int channel, int number, int value, int offset) { raw (status (0xb0, channel), byte7 (number), byte7 (value), 3, offset); }
void Midi::pitchWheel (int channel, int v, int offset)
{
    v = std::clamp (v, 0, 16383);
    raw (status (0xe0, channel), (std::uint8_t) (v & 127), (std::uint8_t) (v >> 7), 3, offset);
}
void Midi::polyPressure (int channel, int note, int value, int offset) { raw (status (0xa0, channel), byte7 (note), byte7 (value), 3, offset); }
void Midi::channelPressure (int channel, int value, int offset) { raw (status (0xd0, channel), byte7 (value), 0, 2, offset); }

//==============================================================================
// Transport

jung::HostInfo Transport::info() const
{
    jung::HostInfo h;
    h.playing = playing;
    h.bpm = bpm;
    h.timeInSamples = sample;
    h.hasTimeInSamples = true;
    const double ppq = (double) sample * bpm / (60.0 * sr);
    h.ppq = ppq;
    h.hasPpq = true;
    const bool after = changeAt >= 0.0 && ppq >= changeAt;
    const int num = after ? numeratorAfter : numerator;
    h.numerator = num;
    h.denominator = after ? 4 : denominator;
    const double bar = num * 4.0 / h.denominator;
    h.barStartPpq = after ? changeAt + std::floor ((ppq - changeAt) / num) * num : std::floor (ppq / bar) * bar;
    h.hasBarStart = true;
    return h;
}

//==============================================================================
// TestJung

TestJung::TestJung (bool bassOnly) : engine (params, bassOnly)
{
    enabled.fill (false);
    enabled[0] = true;
    engine.busUsable = [this] (int bus) { return bus <= 0 || (bus < jung::numOutputBuses && enabled[(size_t) bus]); };
    set (jung::id::varFills, 0.0f);   // 1.10.0: no fills unless a test asks (a new Jung: 50 %; presets leave it)
}

TestJung::~TestJung() = default;

void TestJung::set (std::string_view id, float value)
{
    const int i = jung::params::indexOf (id);
    if (i >= 0)
        params.setReal (i, value);
}

float TestJung::get (std::string_view id) const
{
    const int i = jung::params::indexOf (id);
    return i >= 0 ? params.real (i) : 0.0f;
}

void TestJung::setNormalised (std::string_view id, float n)
{
    if (const int i = jung::params::indexOf (id); i >= 0)
        params.setNormalised (i, n);
}

float TestJung::normalised (std::string_view id) const
{
    const int i = jung::params::indexOf (id);
    return i >= 0 ? params.normalised (i) : 0.0f;
}

void TestJung::setLayout (bool multiOutput)
{
    for (int b = 1; b < jung::numOutputBuses; ++b)
        enabled[(size_t) b] = multiOutput;
    set (jung::id::outputMode, multiOutput ? 1.0f : 0.0f);   // in use = the buses AND the OUTPUTS switch (0.23.0)
    engine.outputsChanged();                                   // stands in for the shell's layout notice
}

void TestJung::prepare (double sampleRate, int maxBlock)
{
    engine.prepare (sampleRate, maxBlock);
}

void TestJung::process (Audio& audio, const Midi& midi)
{
    jung::OutputLayout layout;
    int ch = 2;
    for (int bus = 1; bus < jung::numOutputBuses; ++bus)
        if (enabled[(size_t) bus])
        {
            layout.busLeftChannel[(size_t) bus] = ch;
            ch += 2;
        }
    sorted = midi.events;
    std::stable_sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.offset < b.offset; });
    const auto host = transport != nullptr ? transport->info() : jung::HostInfo {};
    auto ptrs = audio.pointers();
    engine.process (ptrs.data(), audio.channels(), audio.frames(), sorted.data(), (int) sorted.size(), host, layout);
}

//==============================================================================

Audio render (TestJung& p, const std::vector<Hit>& hits, double seconds, int blockSize, bool prepare)
{
    const int total = (int) (seconds * sr);
    int channels = 2;
    for (int b = 1; b < jung::numOutputBuses; ++b)
        if (p.busEnabled (b))
            channels += 2;
    if (prepare)
        p.prepare (sr, 1024);

    Audio out (channels, total);
    Audio block;
    std::mt19937 rng (1234);
    Midi midi;
    for (int pos = 0; pos < total;)
    {
        const int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 1024u));
        midi.clear();
        for (const auto& h : hits)
        {
            const int at = (int) std::lround (h.time * sr);
            if (at < pos || at >= pos + n)
                continue;
            const int note = jung::JungEngine::firstTestNote + h.voice;
            if (h.wheel >= 0) midi.pitchWheel (10, h.wheel, at - pos);
            else if (h.modWheel >= 0) midi.controller (10, 1, h.modWheel, at - pos);
            else if (h.pressure < 0) midi.noteOn (10, note, h.velocity, at - pos);
            else if (h.poly) midi.polyPressure (10, note, h.pressure, at - pos);
            else midi.channelPressure (10, h.pressure, at - pos);
        }
        block.resize (channels, n);
        p.process (block, midi);
        if (p.transport != nullptr && p.transport->playing)
            p.transport->sample += n;   // a stopped transport does not move
        for (int c = 0; c < channels; ++c)
            std::copy (block.channel (c), block.channel (c) + n, out.channel (c) + pos);
        pos += n;
    }
    return out;
}

float peak (const Audio& b, int firstCh, int numCh, double from, double to)
{
    const int a = (int) (from * sr), z = (int) std::min ((double) b.frames(), to * sr);
    float m = 0.0f;
    for (int ch = firstCh; ch < firstCh + numCh; ++ch)
        if (z > a) m = std::max (m, b.peak (ch, a, z - a));
    return m;
}

double energy (const Audio& b, int ch, double from, double to)
{
    double sum = 0;
    for (int n = (int) (from * sr); n < std::min (b.frames(), (int) (to * sr)); ++n)
        sum += (double) b.at (ch, n) * b.at (ch, n);
    return sum;
}

double crossingRate (const Audio& b, double from, double to)
{
    int crossings = 0;
    const int a = (int) (from * sr), z = std::min (b.frames(), (int) (to * sr));
    for (int n = a + 1; n < z; ++n)
        if ((b.at (0, n - 1) < 0) != (b.at (0, n) < 0)) ++crossings;
    return crossings / (to - from);
}

bool allFinite (const Audio& b)
{
    for (int ch = 0; ch < b.channels(); ++ch)
        for (int n = 0; n < b.frames(); ++n)
            if (! std::isfinite (b.at (ch, n))) return false;
    return true;
}

void writeWav (const Audio& b, const std::string& relativePath, int firstChannel)
{
    if (outputFolder().empty())
        return;
    const auto file = outputFolder() / relativePath;
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    const samplecore::Channels ch { std::vector<float> (b.channel (firstChannel), b.channel (firstChannel) + b.frames()),
                                    std::vector<float> (b.channel (firstChannel + 1), b.channel (firstChannel + 1) + b.frames()) };
    std::string error;
    samplecore::writeWav (file, ch, sr, 24, false, error);
}
} // namespace jungtest
