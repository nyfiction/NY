// Jung under test without a host (1.1.0): the engine with a plain parameter store, as a plug-in shell holds it.
//
//   Audio       a block of float channels (the 9 stereo buses = 18 channels)
//   Midi        a block's MIDI messages at sample offsets
//   Transport   a playing (or stopped) host transport: ppq, bpm, meter, an optional meter change
//   TestJung    ParamStore + JungEngine: set / get parameters by ID in real units, process blocks, save / load state,
//               the buses the host plays (Main only, or all 9), the 30 Hz tick
//   render()    plays `hits` (direct drum notes, pressure, wheels) through it for `seconds`, any block size
//   helpers     peak, energy, crossingRate, allFinite, writeWav (into the test output folder)

#pragma once

#include "../../Source/JungEngine.h"
#include "../../Source/Engine/ParamIds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

namespace jungtest
{
inline constexpr double sr = 48000.0;

// Where the tests write their pictures and sounds (set by the runner; empty = nothing is written)
std::filesystem::path& outputFolder();
// The root of every temporary file the tests write: $JUNG_TEST_TEMP, else the system's temp folder. Two test runs at
// once need different roots (they use fixed names under it).
std::filesystem::path tempRoot();
// A fresh temporary folder for one test ("JungTestsPlain/<name>" under tempRoot(), emptied first)
std::filesystem::path tempFolder (const std::string& name);

class Audio
{
public:
    Audio() = default;
    Audio (int channels, int frames) { resize (channels, frames); }
    void resize (int channels, int frames);
    int channels() const { return (int) data.size(); }
    int frames() const { return numFrames; }
    float at (int ch, int n) const { return data[(size_t) ch][(size_t) n]; }
    float& at (int ch, int n) { return data[(size_t) ch][(size_t) n]; }
    float* channel (int ch) { return data[(size_t) ch].data(); }
    const float* channel (int ch) const { return data[(size_t) ch].data(); }
    void clear();
    float peak (int ch, int start, int count) const;        // the largest |sample|
    double rms (int ch, int start, int count) const;
    // The samples of channels [first, first + count) from [start, start + frames), as a new Audio
    Audio part (int firstChannel, int count, int start = 0, int frames = -1) const;
    std::vector<float*> pointers();

private:
    std::vector<std::vector<float>> data;
    int numFrames = 0;
};

class Midi
{
public:
    void noteOn (int channel, int note, float velocity, int offset);        // channel 1..16, velocity 0..1
    void noteOn7 (int channel, int note, int velocity, int offset);         // velocity 0..127
    void noteOff (int channel, int note, int offset);
    void controller (int channel, int number, int value, int offset);
    void pitchWheel (int channel, int value14, int offset);                 // 0..16383, 8192 = centre
    void polyPressure (int channel, int note, int value, int offset);
    void channelPressure (int channel, int value, int offset);
    void raw (std::uint8_t a, std::uint8_t b, std::uint8_t c, int bytes, int offset);
    void clear() { events.clear(); }
    bool empty() const { return events.empty(); }
    std::vector<jung::MidiEvent> events;   // in the order added; the host sorts them by offset
};

struct Transport
{
    std::int64_t sample = 0;
    double bpm = 174.0;
    int numerator = 4;
    int denominator = 4;    // (after a meter change: quarter notes)
    bool playing = true;
    double changeAt = -1.0; // a meter change (0.25.0): from ppq changeAt (a bar line) the meter is numeratorAfter/4
    int numeratorAfter = 4;
    jung::HostInfo info() const;
};

class TestJung
{
public:
    explicit TestJung (bool bassOnly = false);   // true = JungBass (1.11.0)
    ~TestJung();

    jung::ParamStore params;
    jung::JungEngine engine;

    // parameters by ID, real units
    void set (std::string_view id, float value);
    float get (std::string_view id) const;
    void setVoice (int voice, const char* suffix, float value) { set (jung::voiceParamKey (voice, suffix), value); }
    float getVoice (int voice, const char* suffix) const { return get (jung::voiceParamKey (voice, suffix)); }
    void setNormalised (std::string_view id, float n);
    float normalised (std::string_view id) const;

    // The host's buses: Main only (Logic's Stereo version) or all 9 (Multi-Output), and the OUTPUTS switch with them
    void setLayout (bool multiOutput);
    bool busEnabled (int bus) const { return enabled[(size_t) bus]; }

    void prepare (double sampleRate = sr, int maxBlock = 1024);
    // One block: `audio` has 18 channels (or 2 with only Main); MIDI events at their offsets
    void process (Audio& audio, const Midi& midi);
    Transport* transport = nullptr;   // null = no host transport (a host that reports nothing)

    std::vector<std::uint8_t> saveState() { return engine.saveState(); }
    void loadState (const std::vector<std::uint8_t>& bytes) { engine.loadState (bytes.data(), bytes.size()); }
    void tick() { engine.tick(); }   // the 30 Hz work

    int outputChannels() const { return 2 * jung::numOutputBuses; }

private:
    std::array<bool, jung::numOutputBuses> enabled {};
    std::vector<jung::MidiEvent> sorted;
};

// A note-on for a voice (its direct-play note), or (pressure >= 0) channel / poly pressure, or a wheel.
struct Hit { double time; int voice; float velocity = 1.0f; int pressure = -1; bool poly = false; int wheel = -1, modWheel = -1; };
inline Hit pitchWheelAt (double time, int value) { Hit h { time, 0 }; h.wheel = value; return h; }
inline Hit modWheelAt (double time, int value) { Hit h { time, 0 }; h.modWheel = value; return h; }

// Renders `seconds`, playing `hits` (on MIDI channel 10). blockSize <= 0 = random block sizes 1..1024 (fixed seed).
// prepare = false continues where the last render stopped. A playing transport moves with the blocks.
Audio render (TestJung&, const std::vector<Hit>& hits, double seconds, int blockSize = 512, bool prepare = true);

float peak (const Audio&, int firstCh, int numCh, double from = 0, double to = 1.0e6);
double energy (const Audio&, int ch, double from, double to);
double crossingRate (const Audio&, double from, double to);
bool allFinite (const Audio&);
void writeWav (const Audio&, const std::string& relativePath, int firstChannel = 0);   // a stereo 24-bit WAV
// dB of a gain (floor -100 dB) and back (-100 dB and below = silence)
inline float decibels (float gain) { return gain > 0.0f ? std::max (-100.0f, 20.0f * std::log10 (gain)) : -100.0f; }
inline float gainFromDecibels (float db) { return db > -100.0f ? std::pow (10.0f, db * 0.05f) : 0.0f; }
} // namespace jungtest
