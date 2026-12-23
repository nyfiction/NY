// Offline test harness: runs Mug Synth without a host (1.4.0: the makeasound build, no JUCE).
//
//   MugSynthTool [outputDir] [--wavs]
//     - checks parameters, presets, the engine's features, MIDI handling, the panel, User presets, songs saved by the
//       JUCE builds (Tools/fixtures/juce-songs), and every factory preset
//     - writes screenshots (and with --wavs the renders) to <outputDir>, default <build>/test-output
//   MugSynthTool --phrase "<preset>" <notes.txt> <out.wav> <seconds> [paramId=value ...]
//   MugSynthTool --pressure-shot "<preset>" <out.png> [pressure 0..127]
// Exit code 0 = all checks passed.

#include "../Source/MS/MugSynthMS.h"
#include "../Source/MS/MugEditorMS.h"
#include "../Source/MS/UserPresetsMS.h"
#include "../Source/Presets.h"

#include <eacp/Graphics/View/View.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace
{
namespace MS = MakeASound;
namespace fs = std::filesystem;
using mug::ms::MugSynthMS;
using mug::ms::MugEditorMS;
using mug::ms::UserPresetFiles;
constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------------------------------------------ audio
// A stereo render, frame by frame.
struct Audio
{
    std::vector<float> ch[2];
    int frames() const { return (int) ch[0].size(); }
    float at (int c, int n) const { return ch[c][(size_t) n]; }
    void set (int c, int n, float v) { ch[c][(size_t) n] = v; }
    void resize (int n) { ch[0].resize ((size_t) n, 0.0f); ch[1].resize ((size_t) n, 0.0f); }
};

struct Stats { float peak = 0, rmsL = 0, rmsR = 0, correlation = 0; bool finite = true; };

Stats statsOf (const Audio& a)
{
    Stats s;
    double lr = 0, ll = 0, rr = 0;
    for (int n = 0; n < a.frames(); ++n)
    {
        const float l = a.at (0, n), r = a.at (1, n);
        if (! std::isfinite (l) || ! std::isfinite (r)) s.finite = false;
        s.peak = std::max ({ s.peak, std::abs (l), std::abs (r) });
        lr += l * r; ll += l * l; rr += r * r;
    }
    const double n = std::max (1, a.frames());
    s.rmsL = (float) std::sqrt (ll / n);
    s.rmsR = (float) std::sqrt (rr / n);
    s.correlation = (float) (lr / std::sqrt (ll * rr + 1e-20));
    return s;
}

// 24-bit stereo WAV.
bool writeWav (const fs::path& path, const Audio& a, int rate = 48000)
{
    std::ofstream f (path, std::ios::binary | std::ios::trunc);
    if (! f) return false;
    auto u32 = [&f] (uint32_t v) { for (int i = 0; i < 4; ++i) f.put ((char) ((v >> (8 * i)) & 0xff)); };
    auto u16 = [&f] (uint16_t v) { f.put ((char) (v & 0xff)); f.put ((char) (v >> 8)); };
    const uint32_t data = (uint32_t) a.frames() * 2u * 3u;
    f.write ("RIFF", 4); u32 (36 + data); f.write ("WAVEfmt ", 8); u32 (16); u16 (1); u16 (2); u32 ((uint32_t) rate);
    u32 ((uint32_t) rate * 6u); u16 (6); u16 (24); f.write ("data", 4); u32 (data);
    for (int n = 0; n < a.frames(); ++n)
        for (int c = 0; c < 2; ++c)
        {
            const int v = (int) std::lround (std::clamp (a.at (c, n), -1.0f, 1.0f) * 8388607.0f);
            f.put ((char) (v & 0xff)); f.put ((char) ((v >> 8) & 0xff)); f.put ((char) ((v >> 16) & 0xff));
        }
    return (bool) f;
}

bool writeBytes (const fs::path& path, const std::vector<unsigned char>& bytes)
{
    std::ofstream f (path, std::ios::binary | std::ios::trunc);
    f.write ((const char*) bytes.data(), (std::streamsize) bytes.size());
    return (bool) f && ! bytes.empty();
}

std::string readFile (const fs::path& path)
{
    std::ifstream f (path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

// ------------------------------------------------------------------------------------------------ the synth
// Since 0.8.0 a new instance starts on "Pad: Twin Horizons". The checks were written against the parameter
// defaults, so they use this one, which starts on preset 0 ("Lead: Basic Saws" = every parameter at its default).
struct Synth : MugSynthMS
{
    Synth() { setCurrentProgram (0); }
};

void setParam (MugSynthMS& p, const char* pid, float value) { p.params.find (pid)->setValue (value); }
float value (MugSynthMS& p, const char* pid) { return p.params.find (pid)->getValue(); }

// A timed MIDI event: note on/off, or (pressure >= 0) aftertouch - poly (per note) or channel.
struct NoteEvent { double time; int note; bool on; int pressure = -1; bool poly = false; int velocity = 100; int cc = -1; int bend = -1; };   // cc >= 0: controller cc, value = velocity; bend >= 0: pitch wheel 0..16383

std::vector<NoteEvent> withVelocity (std::vector<NoteEvent> e, int velocity)
{
    for (auto& ev : e) ev.velocity = velocity;
    return e;
}

// Repeated hits on one key: `count` hits, one every `step` seconds, each held `hold` seconds.
std::vector<NoteEvent> hits (int note, int count, double step, double hold)
{
    std::vector<NoteEvent> e;
    for (int i = 0; i < count; ++i) { e.push_back ({ i * step, note, true }); e.push_back ({ i * step + hold, note, false }); }
    return e;
}

// Zero crossings per second of the left channel between two times: a rough pitch estimate.
double crossingRate (const Audio& b, double fromSec, double toSec, double sr = 48000)
{
    int crossings = 0;
    const int a = (int) (fromSec * sr), z = std::min (b.frames(), (int) (toSec * sr));
    for (int n = a + 1; n < z; ++n)
        if ((b.at (0, n - 1) < 0) != (b.at (0, n) < 0)) ++crossings;
    return crossings / (toSec - fromSec);
}

// Signal energy (both channels) between two times in seconds.
double energy (const Audio& b, double fromSec, double toSec, double sr = 48000)
{
    double sum = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int n = (int) (fromSec * sr); n < std::min (b.frames(), (int) (toSec * sr)); ++n)
            sum += (double) b.at (ch, n) * b.at (ch, n);
    return sum;
}

// Pressure ramp 0 -> 127 between `from` and `to` seconds, then held. note < 0 = channel pressure.
void addPressureRamp (std::vector<NoteEvent>& e, double from, double to, int note = -1)
{
    for (int step = 0; step <= 50; ++step)
        e.push_back ({ from + (to - from) * step / 50.0, std::max (0, note), false, (int) std::lround (127.0 * step / 50.0), note >= 0 });
}

std::vector<NoteEvent> chord (const std::vector<int>& notes, double holdSeconds)
{
    std::vector<NoteEvent> e;
    for (int n : notes) { e.push_back ({ 0.0, n, true }); e.push_back ({ holdSeconds, n, false }); }
    return e;
}

// Notes one after another, each held for `step` seconds (overlap > 0 makes it legato, for glide).
std::vector<NoteEvent> sequence (std::initializer_list<int> notes, double step, double overlap = 0.0)
{
    std::vector<NoteEvent> e;
    double t = 0;
    for (int n : notes) { e.push_back ({ t, n, true }); e.push_back ({ t + step + overlap, n, false }); t += step; }
    return e;
}

// ------------------------------------------------------------------------------------------------ MIDI
// One short MIDI message (status byte channel 1..16).
struct Msg
{
    uint8_t b[3] {};
    int size = 3;
    static Msg make (int status, int ch, int d1, int d2, int size = 3)
    {
        Msg m;
        m.b[0] = (uint8_t) (status | ((ch - 1) & 0x0f)); m.b[1] = (uint8_t) d1; m.b[2] = (uint8_t) d2; m.size = size;
        return m;
    }
    static Msg on (int ch, int note, int vel) { return make (0x90, ch, note, vel); }
    static Msg off (int ch, int note) { return make (0x80, ch, note, 0); }
    static Msg cc (int ch, int n, int v) { return make (0xB0, ch, n, v); }
    static Msg pressure (int ch, int v) { return make (0xD0, ch, v, 0, 2); }
    static Msg keyPressure (int ch, int note, int v) { return make (0xA0, ch, note, v); }
    static Msg bend (int ch, int value14) { return make (0xE0, ch, value14 & 0x7f, (value14 >> 7) & 0x7f); }
};

Msg toMsg (const NoteEvent& e)
{
    return e.bend >= 0 ? Msg::bend (1, e.bend)
         : e.cc >= 0 ? Msg::cc (1, e.cc, e.velocity)
         : e.pressure >= 0 ? (e.poly ? Msg::keyPressure (1, e.note, e.pressure) : Msg::pressure (1, e.pressure))
         : e.on ? Msg::on (1, e.note, e.velocity) : Msg::off (1, e.note);
}

// Plays timed messages through a plug-in in blocks (512, or as nextBlock says), keeping everything it rendered.
struct Player
{
    static constexpr double sr = 48000;
    static constexpr int maxBlock = 512;
    Synth proc;
    std::vector<std::pair<int, Msg>> pending;   // (sample, message), in the order added
    int pos = 0;
    Audio out;
    std::function<int()> nextBlock = [] { return 512; };
    MS::ProcessContext context;
    std::vector<float> left = std::vector<float> (maxBlock), right = std::vector<float> (maxBlock);

    explicit Player (bool prepared = true) { if (prepared) prepare(); }
    void prepare()
    {
        MS::ProcessSpec spec;
        spec.sampleRate = sr;
        spec.maxBlockSize = maxBlock;
        spec.layout = MS::BusLayout::instrument();
        proc.prepare (spec);
        context.prepare (spec.layout);
    }
    void at (double t, const Msg& m) { pending.push_back ({ (int) (t * sr), m }); }
    void runUntil (double t)
    {
        const int end = (int) (t * sr);
        while (pos < end)
        {
            const int n = std::min ({ nextBlock(), end - pos, maxBlock });
            context.clearMidi();
            std::vector<std::pair<int, Msg>> now;
            for (const auto& [s, m] : pending)
                if (s >= pos && s < pos + n) now.push_back ({ s, m });
            std::stable_sort (now.begin(), now.end(), [] (auto& a, auto& b) { return a.first < b.first; });
            for (const auto& [s, m] : now)
                if (const auto e = MS::MIDI::convertMidi (m.b, m.size, s - pos))
                    context.mainMidiIn().add (*e);
            float* channels[2] { left.data(), right.data() };
            context.outputs[0] = MS::Buffer (channels, 2, n);
            proc.process (context);
            out.resize (pos + n);
            for (int i = 0; i < n; ++i) { out.set (0, pos + i, left[(size_t) i]); out.set (1, pos + i, right[(size_t) i]); }
            pos += n;
        }
    }
    float pressure (int note) { return proc.getEngine().pressureForNote (note); }
};

// Renders `events` (a fresh preparation of `proc`) for `seconds`; optional WAV.
Stats render (MugSynthMS& proc, const fs::path& wavFile, std::vector<NoteEvent> events, int seconds, Audio* keep = nullptr)
{
    constexpr double sr = 48000;
    constexpr int block = 512;
    MS::ProcessSpec spec;
    spec.sampleRate = sr;
    spec.maxBlockSize = block;
    spec.layout = MS::BusLayout::instrument();
    proc.prepare (spec);
    MS::ProcessContext context;
    context.prepare (spec.layout);
    std::stable_sort (events.begin(), events.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.time < b.time; });

    Audio all;
    all.resize ((int) sr * seconds);
    std::vector<float> left (block), right (block);
    float* channels[2] { left.data(), right.data() };
    for (int pos = 0; pos + block <= all.frames(); pos += block)
    {
        context.clearMidi();
        for (const auto& e : events)
        {
            const int at = (int) (e.time * sr);
            if (at >= pos && at < pos + block)
            {
                const Msg m = toMsg (e);
                if (const auto ev = MS::MIDI::convertMidi (m.b, m.size, at - pos))
                    context.mainMidiIn().add (*ev);
            }
        }
        context.outputs[0] = MS::Buffer (channels, 2, block);
        proc.process (context);
        for (int i = 0; i < block; ++i) { all.set (0, pos + i, left[(size_t) i]); all.set (1, pos + i, right[(size_t) i]); }
    }
    if (keep != nullptr) *keep = all;
    if (! wavFile.empty()) writeWav (wavFile, all);
    return statsOf (all);
}
Stats render (MugSynthMS& proc, const fs::path& wavFile) { return render (proc, wavFile, chord ({ 48, 55, 60, 64 }, 2.5), 4); }

// How much two renders differ, relative to the first: 0 = identical.
float relativeDifference (const Audio& a, const Audio& b)
{
    double diff = 0, base = 1e-20;
    for (int ch = 0; ch < 2; ++ch)
        for (int n = 0; n < a.frames(); ++n)
        {
            const double d = b.at (ch, n) - a.at (ch, n);
            diff += d * d;
            base += (double) a.at (ch, n) * a.at (ch, n);
        }
    return (float) std::sqrt (diff / base);
}

double secondsSince (std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
}

bool near (float v, float expected) { return std::abs (v - expected) < 0.01f; }

// ---- Sustain pedal (CC 64; one pedal for every channel since 1.4.6) ------------------------------------------------
// Basic Saws (release 0.3 s): a key let go at 0.5 s is silent by ~0.9 s unless a pedal holds it.
float rmsOf (const Audio& a, double from, double to)
{
    double sum = 0;
    int count = 0;
    for (int n = (int) (from * Player::sr); n < std::min (a.frames(), (int) (to * Player::sr)); ++n, ++count)
        sum += (double) a.at (0, n) * a.at (0, n) + (double) a.at (1, n) * a.at (1, n);
    return count > 0 ? (float) std::sqrt (sum / (2.0 * count)) : 0.0f;
}

// 1.4.15: the pitch wheel's modes. SMOOTH glides (the old wheel), CHROMATIC steps by semitones, SCALE steps through
// the scale of the last chord played (3+ notes held at once; C Ionian before any).
bool runWheelModeTests()
{
    bool ok = true;
    auto check = [&ok] (const std::string& what, bool good, double a, double b)
    {
        std::printf ("  %-66s %s  (%.4f / %.4f)\n", what.c_str(), good ? "ok" : "<-- FAIL", a, b);
        ok &= good;
    };
    std::printf ("pitch wheel modes:\n");
    using namespace mug::scales;
    auto mask = [] (std::initializer_list<int> notes) { uint16_t m = 0; for (int n : notes) m = (uint16_t) (m | (1u << (n % 12))); return m; };
    struct Case { std::initializer_list<int> notes; const char* expect; };
    for (const auto& c : { Case { { 60, 64, 67 }, "C Ionian" }, Case { { 57, 60, 64 }, "A Aeolian" },
                           Case { { 55, 59, 62, 65 }, "G Mixolydian" }, Case { { 52, 55, 60 }, "C Ionian" },
                           Case { { 59, 62, 65, 69 }, "B Locrian" }, Case { { 60, 64, 66, 67, 71 }, "C Lydian" },
                           Case { { 62, 65, 69, 72 }, "D Aeolian" }, Case { { 50, 53, 57, 59 }, "D Dorian" },
                           Case { { 57, 60, 64, 67 }, "A Aeolian" }, Case { { 48, 52, 55, 57 }, "C Ionian" } })
    {
        const auto got = detect (mask (c.notes), *c.notes.begin() % 12).name();
        std::string notes;
        for (int n : c.notes) notes += std::string (notes.empty() ? "" : " ") + noteName[n % 12];
        check ("chord " + notes + " -> " + c.expect + " (got " + got + ")", got == c.expect, 0, 0);
    }

    // Through the engine: a triangle (zero crossings = pitch), range 12, the wheel at +1.4 semitones.
    auto play = [] (int mode, std::vector<std::vector<int>> chords, int note, double wheelSemis, int* scaleShown = nullptr, int range = 12)
    {
        Player g;
        setParam (g.proc, mug::id::stFreePhase, 0);
        setParam (g.proc, mug::id::osc1Wave, 0);
        setParam (g.proc, mug::id::mixOsc2, 0); setParam (g.proc, mug::id::mixOsc3, 0); setParam (g.proc, mug::id::cutoff, 8000);
        setParam (g.proc, mug::id::bendRange, (float) range);
        setParam (g.proc, mug::id::bendMode, (float) mode);
        double t = 0.0;
        for (auto& ch : chords)
        {
            for (int n : ch) g.at (t, Msg::on (1, n, 100));
            for (int n : ch) g.at (t + 0.2, Msg::off (1, n));
            t += 0.3;
        }
        g.at (t + 2.0, Msg::on (1, note, 100));
        if (wheelSemis != 0.0)
            g.at (t + 2.1, Msg::bend (1, std::min (16383, 8192 + (int) std::lround (wheelSemis / range * 8192.0))));
        g.runUntil (t + 3.5);
        if (scaleShown != nullptr) *scaleShown = g.proc.getEngine().scaleDisplay.load();
        Audio a;
        const int from = (int) ((t + 2.5) * 48000), to = (int) ((t + 3.4) * 48000);
        for (int c = 0; c < 2; ++c)
            a.ch[c].assign (g.out.ch[c].begin() + from, g.out.ch[c].begin() + to);
        return a;
    };
    const auto plainC = play (0, {}, 60, 0.0);
    auto ratio = [&] (const Audio& a) { return crossingRate (a, 0.0, 0.85) / crossingRate (plainC, 0.0, 0.85); };
    const double smooth = ratio (play (0, {}, 60, 1.4)), chromatic = ratio (play (1, {}, 60, 1.4));
    check ("SMOOTH: +1.4 st bends x2^(1.4/12) = 1.0842", std::abs (smooth - 1.0842) < 0.006, smooth, 1.0842);
    check ("CHROMATIC: +1.4 st plays the next semitone, x1.0595", std::abs (chromatic - 1.0595) < 0.006, chromatic, 1.0595);
    int shown = -1;
    const double scaleNoChord = ratio (play (2, {}, 60, 1.4, &shown));   // C Ionian: C -> D
    check ("SCALE, no chord yet (C Ionian): C +1.4 st plays D, x1.1225", std::abs (scaleNoChord - 1.1225) < 0.006 && shown == 0, scaleNoChord, shown);
    const double scaleE = ratio (play (2, { { 60, 64, 67 } }, 64, 1.4)) * std::exp2 (-4.0 / 12.0);   // E -> F in C major
    check ("SCALE after C E G: E +1.4 st plays F (1 st), x1.0595", std::abs (scaleE - 1.0595) < 0.006, scaleE, 1.0595);
    const double scaleLyd = ratio (play (2, { { 60, 64, 67 }, { 62, 66, 69 } }, 64, 1.4, &shown)) * std::exp2 (-4.0 / 12.0);
    check ("SCALE after C E G, then D F# A (D Ionian): E +1.4 st plays F# (2 st)", std::abs (scaleLyd - 1.1225) < 0.006 && shown == 2 * 8, scaleLyd, shown);
    // ARP (1.6.0): the chord's own notes only, as far as RANGE goes
    auto arp = [&] (std::vector<std::vector<int>> chords, int note, double wheel, int range, double semis, const char* what)
    {
        const double got = ratio (play (3, chords, note, wheel, nullptr, range)) * std::exp2 ((60.0 - note) / 12.0), want = std::exp2 (semis / 12.0);
        check (what, std::abs (got / want - 1.0) < 0.006, got, want);
    };
    const std::vector<std::vector<int>> ceg { { 60, 64, 67 } };
    arp (ceg, 60, 3.0, 12, 4, "ARP after C E G: C +3 st plays E (4 st)");
    arp (ceg, 60, 7.0, 12, 7, "ARP after C E G: C +7 st plays G");
    arp (ceg, 60, 12.0, 12, 12, "ARP after C E G: C, wheel fully up, range 12: the C above");
    arp (ceg, 60, -12.0, 12, -12, "ARP after C E G: C, wheel fully down, range 12: the C below");
    arp (ceg, 60, 24.0, 24, 24, "ARP after C E G: C, wheel fully up, range 24: two octaves up");
    arp (ceg, 60, 6.0, 6, 4, "ARP after C E G: C, wheel fully up, range 6: stops at E");
    arp (ceg, 64, 12.0, 11, 8, "ARP after C E G: E, wheel fully up, range 11: the C above (8 st)");
    arp ({ { 60, 64, 67 }, { 57, 60, 64 } }, 60, 9.0, 12, 9, "ARP after C E G, then A C E: C +9 st plays A");
    arp ({}, 60, 11.0, 12, 11, "ARP, no chord yet (C E G B): C +11 st plays B");
    check ("the chord's notes by name: A C E G from G C E A over A", chordNotes (mask ({ 67, 60, 64, 57 }), 9) == "A C E G", 0, 0);
    // An out-of-scale note at rest stays put, and bends from itself
    const double restCs = crossingRate (play (2, {}, 61, 0.0), 0.0, 0.85) / crossingRate (play (0, {}, 61, 0.0), 0.0, 0.85);
    check ("SCALE: C# (not in C major) with the wheel at rest is unchanged", std::abs (restCs - 1.0) < 0.002, restCs, 1.0);
    const auto smoothRest = play (0, { { 60, 64, 67 } }, 60, 0.0), chromRest = play (1, { { 60, 64, 67 } }, 60, 0.0);
    const float restDiff = relativeDifference (smoothRest, chromRest);
    check ("wheel at rest: CHROMATIC renders exactly as SMOOTH", restDiff == 0.0f, restDiff, 0);
    return ok;
}

bool runPedalTests()
{
    bool ok = true;
    auto check = [&ok] (const char* what, bool good, float a, float b)
    {
        std::printf ("  %-62s %s  (%.4f / %.5f)\n", what, good ? "ok" : "<-- FAIL", a, b);
        ok &= good;
    };
    std::printf ("sustain pedal:\n");
    // Note on, pedal down at 0.2 s, key up at 0.5, pedal up at 2.0 (unless pedalUp < 0); RMS of 1.2..1.8 and 2.6..3.0 s.
    auto run = [] (int noteCh, int pedalCh, std::vector<std::pair<double, Msg>> extra = {}) -> std::pair<float, float>
    {
        Player p;
        p.at (0.0, Msg::on (noteCh, 48, 100));
        if (pedalCh > 0) p.at (0.2, Msg::cc (pedalCh, 64, 127));
        p.at (0.5, Msg::off (noteCh, 48));
        if (pedalCh > 0) p.at (2.0, Msg::cc (pedalCh, 64, 0));
        for (auto& [t, m] : extra) p.at (t, m);
        p.runUntil (3.6);
        return { rmsOf (p.out, 1.2, 1.8), rmsOf (p.out, 3.0, 3.6) };   // the second: >= 0.8 s after the last release
    };
    const auto none = run (1, 0);
    check ("no pedal: the note ends after its release", none.first < 1e-4f && none.second < 1e-4f, none.first, none.second);
    for (auto [noteCh, pedalCh, what] : { std::tuple { 1, 1, "pedal ch 1, note ch 1: holds, lets go at pedal up" },
                                          std::tuple { 2, 1, "pedal ch 1, note ch 2 (MPE / all channels): holds" },
                                          std::tuple { 1, 5, "pedal ch 5, note ch 1: holds (one pedal for all)" },
                                          std::tuple { 7, 7, "pedal ch 7, note ch 7: holds" } })
    {
        const auto r = run (noteCh, pedalCh);
        check (what, r.first > 0.01f && r.second < 1e-4f, r.first, r.second);
    }
    {   // two channels' pedals down: the notes wait for the last one to go up
        const auto r = run (2, 1, { { 0.3, Msg::cc (3, 64, 127) }, { 2.2, Msg::cc (3, 64, 0) } });
        const auto r2 = run (2, 1, { { 0.3, Msg::cc (3, 64, 127) } });   // ch 3's pedal never lifts
        check ("two pedals down: held until the last goes up", r.first > 0.01f && r.second < 1e-4f && r2.second > 0.01f, r.first, r2.second);
    }
    {   // a key pressed again while the pedal holds it: one voice, not two (the old one released first)
        Player p;
        p.at (0.0, Msg::cc (1, 64, 127));
        p.at (0.0, Msg::on (1, 48, 100));
        p.at (0.3, Msg::off (1, 48));
        p.at (0.6, Msg::on (1, 48, 100));
        p.at (0.9, Msg::off (1, 48));
        p.at (1.5, Msg::cc (1, 64, 0));
        p.runUntil (2.5);
        const float held = rmsOf (p.out, 1.1, 1.4), after = rmsOf (p.out, 2.2, 2.5);
        check ("re-pressed key under the pedal: rings, ends at pedal up", held > 0.01f && after < 1e-4f, held, after);
    }
    {   // all notes off (CC 123) on the pedal's channel lets everything go
        const auto r = run (2, 1, { { 0.55, Msg::cc (1, 123, 0) } });
        check ("all notes off on the pedal's channel: notes let go", r.first < 1e-4f, r.first, r.second);
    }
    return ok;
}

// ---- PerKeyPressure routing tests (the library README's "Verifying" list) -------------------------------------
bool runPerKeyTests()
{
    bool ok = true;
    auto check = [&ok] (const char* what, bool good)
    {
        std::printf ("  %-62s %s\n", what, good ? "ok" : "<-- FAIL");
        ok &= good;
    };
    std::printf ("per-key pressure (PerKeyPressure %s):\n", perkey::version);

    {   // 1. MPE: each key on its own channel, pressure as channel pressure.
        Player p;
        p.at (0.0, Msg::on (2, 60, 100));
        p.at (0.0, Msg::on (3, 64, 100));
        p.at (0.1, Msg::pressure (3, 100));
        p.runUntil (0.3);
        check ("MPE: pressure on ch 3 moves only the key on ch 3", near (p.pressure (64), 100 / 127.0f) && near (p.pressure (60), 0));
        p.at (0.3, Msg::pressure (2, 50));
        p.runUntil (0.5);
        check ("MPE: pressure on ch 2 moves only the key on ch 2", near (p.pressure (60), 50 / 127.0f) && near (p.pressure (64), 100 / 127.0f));
        p.at (0.5, Msg::on (4, 67, 100));
        p.runUntil (0.55);
        check ("MPE: a new key on ch 4 does not inherit ch 2/3 pressure", near (p.pressure (67), 0));
    }
    {   // 2. One channel, two keys: shared; after a release, the key still held.
        Player p;
        p.at (0.0, Msg::on (1, 60, 100));
        p.at (0.0, Msg::on (1, 64, 100));
        p.at (0.1, Msg::pressure (1, 100));
        p.runUntil (0.3);
        check ("one channel, two keys: channel pressure is shared", near (p.pressure (60), 100 / 127.0f) && near (p.pressure (64), 100 / 127.0f));
        p.at (0.3, Msg::off (1, 64));
        p.at (0.31, Msg::pressure (1, 30));
        p.runUntil (0.5);
        check ("release one: pressure goes to the key still held (and can fall)", near (p.pressure (60), 30 / 127.0f) && p.pressure (64) < 0);
        p.at (0.5, Msg::on (1, 64, 100));
        p.at (0.5, Msg::off (1, 60));
        p.at (0.51, Msg::pressure (1, 80));
        p.runUntil (0.7);
        check ("release the other: pressure follows to the remaining key", near (p.pressure (64), 80 / 127.0f) && p.pressure (60) < 0);
    }
    {   // 3. Poly aftertouch on one channel: each key its own.
        Player p;
        p.at (0.0, Msg::on (1, 60, 100));
        p.at (0.0, Msg::on (1, 64, 100));
        p.at (0.1, Msg::keyPressure (1, 60, 100));
        p.at (0.1, Msg::keyPressure (1, 64, 30));
        p.runUntil (0.3);
        check ("poly aftertouch: each key keeps its own pressure", near (p.pressure (60), 100 / 127.0f) && near (p.pressure (64), 30 / 127.0f));
    }
    {   // 4. Block-size independence: one performance (MPE + poly + ramps + releases) at three block patterns.
        auto perform = [] (std::function<int()> blocks)
        {
            Player p;
            p.nextBlock = std::move (blocks);
            p.at (0.00, Msg::on (2, 60, 90));
            p.at (0.02, Msg::on (3, 67, 110));
            p.at (0.05, Msg::on (1, 48, 70));
            for (int i = 0; i <= 40; ++i)
            {
                p.at (0.1 + i * 0.01, Msg::pressure (2, i * 3));
                p.at (0.1 + i * 0.013, Msg::pressure (3, 127 - i * 3));
                p.at (0.1 + i * 0.007, Msg::keyPressure (1, 48, i * 2));
            }
            p.at (0.45, Msg::off (3, 67));
            p.at (0.60, Msg::off (2, 60));
            p.at (0.70, Msg::off (1, 48));
            p.runUntil (1.2);
            return p.out;
        };
        std::mt19937 rng (1234);
        const auto big = perform ([] { return 512; });
        const auto one = perform ([] { return 1; });
        const auto rnd = perform ([&rng] { return 1 + (int) (rng() % 512); });
        const float d1 = relativeDifference (big, one), d2 = relativeDifference (big, rnd);
        std::printf ("  block sizes 512 vs 1: difference %.2e, 512 vs random: %.2e\n", d1, d2);
        check ("about the same result at block sizes 512, 1 and random", d1 < 1e-5f && d2 < 1e-5f);
    }
    return ok;
}

bool report (const char* name, const Stats& s)
{
    std::printf ("%-8s peak %.3f  rms L %.4f R %.4f  L/R correlation %+.3f  %s\n", name, s.peak, s.rmsL, s.rmsR,
                 s.correlation, s.finite ? "finite" : "NaN/INF!");
    return s.finite && s.peak > 0.01f && s.peak < 1.5f;
}

// The folder of songs saved by the JUCE builds (in the project, next to this file).
fs::path juceSongsFolder (const char* argv0)
{
    const fs::path here = fs::path (__FILE__).parent_path() / "fixtures" / "juce-songs";
    (void) argv0;
    return here;
}

// ------------------------------------------------------------------------------------------------ PART 2 below
bool runChecks (const fs::path& outDir, bool writeWavs, const fs::path& songs);
} // namespace

int main (int argc, char** argv)
{
    // 0.20.0: never touch the real User presets. Until the User-preset test sets its own folder, the tool sees an
    // empty one.
    const fs::path emptyUserFolder = fs::temp_directory_path() / "MugSynthTool-no-user-presets";
    std::error_code ec;
    fs::remove_all (emptyUserFolder, ec);
    UserPresetFiles::folderOverride() = emptyUserFolder;

    // Sound-design helper (0.17.0): play a phrase through a preset and write a WAV.
    //   MugSynthTool --phrase "<preset name>" <notes.txt> <out.wav> <seconds> [paramId=value ...]
    // notes.txt: "start end midiNote [velocity]" (seconds), "at time value" (channel aftertouch 0..127), or
    // "cc time number value", or "pb time value" (1.6.8: the pitch wheel, -8192..8191). The overrides are applied on top of the preset, in real units (cutoff=700 revMix=0.3).
    if (argc >= 6 && std::string (argv[1]) == "--phrase")
    {
        MugSynthMS proc;
        proc.setCurrentProgram (mug::presetIndex (argv[2]));
        for (int i = 6; i < argc; ++i)
        {
            const std::string a (argv[i]);
            const auto eq = a.find ('=');
            auto* p = eq == std::string::npos ? nullptr : proc.params.find (a.substr (0, eq));
            if (p == nullptr) { std::printf ("unknown parameter in %s\n", argv[i]); return 1; }
            p->setValue (std::stof (a.substr (eq + 1)));
        }
        std::vector<NoteEvent> events;
        std::ifstream in (argv[3]);
        std::string line;
        while (std::getline (in, line))
        {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ss (line);
            std::vector<std::string> t;
            for (std::string w; ss >> w;) t.push_back (w);
            if (t.size() == 4 && t[0] == "cc")
            {
                NoteEvent e { std::stod (t[1]), 0, false };
                e.cc = std::stoi (t[2]); e.velocity = std::clamp (std::stoi (t[3]), 0, 127);
                events.push_back (e);
                continue;
            }
            if (t.size() == 3 && t[0] == "pb")
            {
                NoteEvent e { std::stod (t[1]), 0, false };
                e.bend = std::clamp (8192 + std::stoi (t[2]), 0, 16383);
                events.push_back (e);
                continue;
            }
            if (t.size() == 3 && t[0] == "at")
            {
                events.push_back ({ std::stod (t[1]), 0, false, std::clamp (std::stoi (t[2]), 0, 127), false });
                continue;
            }
            if (t.size() < 3) continue;
            const int vel = t.size() > 3 ? std::stoi (t[3]) : 100;
            events.push_back ({ std::stod (t[0]), std::stoi (t[2]), true, -1, false, vel });
            events.push_back ({ std::stod (t[1]), std::stoi (t[2]), false, -1, false, vel });
        }
        const auto s = render (proc, argv[4], events, std::stoi (argv[5]));
        std::printf ("%s: peak %.3f rms %.4f corr %+.2f%s\n", argv[2], s.peak, 0.5f * (s.rmsL + s.rmsR),
                     s.correlation, s.finite ? "" : " NOT FINITE");
        return 0;
    }

    // Look at the pressure indicators of any preset (0.20.1):
    //   MugSynthTool --pressure-shot "<preset name>" out.png [pressure 0..127]
    if (argc >= 4 && std::string (argv[1]) == "--pressure-shot")
    {
        Player g;
        g.proc.setCurrentProgram (mug::presetIndex (argv[2]));
        for (int n : { 67, 60, 55, 48 }) g.at (0.0, Msg::on (1, n, 100));
        g.at (0.6, Msg::pressure (1, argc >= 5 ? std::stoi (argv[4]) : 127));
        g.runUntil (1.2);
        MugEditorMS editor (g.proc);
        editor.tick();
        const bool good = writeBytes (argv[3], editor.snapshotPNG (2.0f));
        std::printf ("%s with pressure -> %s\n", argv[2], argv[3]);
        return good ? 0 : 1;
    }

    // Usage: MugSynthTool [outputDir] [--wavs]
    std::string outArg;
    bool writeWavs = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a (argv[i]);
        if (a == "--wavs") writeWavs = true;
        else if (outArg.empty()) outArg = a;
    }
    // Output folder: the one given, else <build>/test-output (the tool sits in <build>/MugSynthTool_artefacts/Release).
    // Test output is never written into a synced cloud folder (it would upload on every run).
    const fs::path exe = fs::absolute (fs::path (argv[0]));
    const fs::path buildDir = exe.parent_path().parent_path().parent_path();
    const fs::path outDir = outArg.empty() ? buildDir / "test-output" : fs::absolute (outArg);
    const std::string outText = outDir.string();
    if (outText.find ("/Library/CloudStorage/") != std::string::npos || outText.find ("/Google Drive/") != std::string::npos)
    {
        std::printf ("error: refusing to write test output into a synced cloud folder (%s); give a folder outside it\n", outText.c_str());
        return 1;
    }
    fs::create_directories (outDir, ec);
    const bool ok = runChecks (outDir, writeWavs, juceSongsFolder (argv[0]));
    std::printf (ok ? "ALL CHECKS PASSED\n" : "CHECKS FAILED\n");
    return ok ? 0 : 1;
}

#include "MugSynthToolChecks.inc"
