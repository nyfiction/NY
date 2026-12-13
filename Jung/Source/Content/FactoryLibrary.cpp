#include <SampleCore/SampleCore.h>
#include "../Engine/PitchDetect.h"
#include "FactoryLibrary.h"
#include "../Engine/ZoneKinds.h"
#include <cstring>
#include <functional>
#include <tuple>
#include "../JungEngine.h"
#include "OfflineDsp.h"
#include "../Text.h"
#include <SampleCore/Files.h>
#include <filesystem>

namespace jung
{
namespace json = samplecore::json;

namespace
{
constexpr double sr = 44100.0;   // 44.1 kHz files: playback at 48 kHz exercises resampling

struct Hit { double time; int voice; float velocity; };

constexpr float twoPiF = (float) (2.0L * 3.141592653589793238L);
constexpr float piF = (float) 3.141592653589793238L;

// The log: text and numbers appended (a number as %g).
using Log = std::string;
Log& operator<< (Log& s, const std::string& t) { return s += t; }
Log& operator<< (Log& s, const char* t) { return s += t; }
Log& operator<< (Log& s, int v) { return s += std::to_string (v); }
Log& operator<< (Log& s, size_t v) { return s += std::to_string (v); }
Log& operator<< (Log& s, double v) { char b[64]; std::snprintf (b, sizeof (b), "%g", v); return s += b; }
std::string numberText (double v) { char b[64]; std::snprintf (b, sizeof (b), "%g", v); return b; }

std::filesystem::path childOf (const std::filesystem::path& dir, const std::string& name) { return dir / name; }

// The files in `dir` (not below) whose names match `pattern` ('*' and '?', case ignored), in the folder's own order.
std::vector<std::filesystem::path> filesMatching (const std::filesystem::path& dir, const std::string& pattern)
{
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it (dir, ec), end; ! ec && it != end; it.increment (ec))
        if (it->is_regular_file() && platform::matchesPattern (jung::platform::utf8 (it->path().filename()), pattern))
            out.push_back (it->path());
    return out;
}
constexpr double piD = 3.141592653589793238;
constexpr double twoPiD = 2.0 * 3.141592653589793238;

// A standalone Jung (plain engine, its own parameters) renders the library's sounds.
struct Renderer
{
    ParamStore params;
    JungEngine engine { params };
    Renderer() { engine.allowDeviceListening = false; }
};

// A host transport for rendering patterns at a given tempo.
struct RenderTransport
{
    int64_t sample = 0;
    double bpm = 170.0;
    HostInfo at() const
    {
        HostInfo h;
        h.playing = true;
        h.bpm = bpm;
        h.timeInSamples = sample;
        h.hasTimeInSamples = true;
        h.ppq = (double) sample * bpm / (60.0 * sr);
        h.hasPpq = true;
        h.numerator = 4;
        h.denominator = 4;
        h.barStartPpq = std::floor (h.ppq / 4.0) * 4.0;
        h.hasBarStart = true;
        return h;
    }
};

void setVoice (Renderer& r, int voice, const char* suffix, float value)
{
    r.params.setReal (voiceParamKey (voice, suffix), value);
}

void setGlobal (Renderer& r, const char* paramId, float value)
{
    r.params.setReal (paramId, value);
}

// Velocity as a MIDI byte (0..127, rounded to nearest).
int velocityByte (float v) { return std::clamp ((int) std::nearbyint ((double) (v * 127.0f)), 0, 127); }

// Plays `hits` (direct play notes) through `r`, stereo out (Main only), in 512-frame blocks.
offline::Sound render (Renderer& r, const std::vector<Hit>& hits, double seconds, RenderTransport* transport = nullptr)
{
    r.engine.prepare (sr, 512);
    const int total = (int) (seconds * sr);
    offline::Sound out (2, total), block (2, 512);
    float* channels[2] { block.write (0), block.write (1) };
    const OutputLayout layout;
    std::vector<MidiEvent> midi;
    for (int pos = 0; pos < total; pos += 512)
    {
        const int n = std::min (512, total - pos);
        midi.clear();
        for (const auto& h : hits)
            if (const int at = (int) std::lround (h.time * sr); at >= pos && at < pos + n)
                midi.push_back ({ at - pos, MidiMessage3::make (0x99, JungEngine::firstTestNote + h.voice, velocityByte (h.velocity)) });
        std::stable_sort (midi.begin(), midi.end(), [] (const MidiEvent& a, const MidiEvent& b) { return a.offset < b.offset; });
        r.engine.process (channels, 2, n, midi.data(), (int) midi.size(), transport != nullptr ? transport->at() : HostInfo(), layout);
        out.copy (0, pos, block, 0, 0, n);
        out.copy (1, pos, block, 1, 0, n);
        if (transport != nullptr)
            transport->sample += n;
    }
    return out;
}

struct Setting { const char* suffix; float value; };

// One hit of voice 1 of a fresh processor in synth mode with these settings (stereo buffer).
offline::Sound synthHit (const std::vector<Setting>& settings, double seconds = 3.0, float velocity = 1.0f)
{
    Renderer p;
    setVoice (p, 0, id::mode, 0.0f);
    setVoice (p, 0, id::level, 0.0f);
    setVoice (p, 0, id::velSens, 1.0f);
    for (const auto& s : settings)
        setVoice (p, 0, s.suffix, s.value);
    return render (p, { { 0.0, 0, velocity } }, seconds);
}

int lastAudible (const offline::Sound& b, float threshold = 1.0e-4f)
{
    int last = b.frames() - 1;
    while (last > 0 && std::abs (b.at (0, last)) < threshold && std::abs (b.at (1, last)) < threshold)
        --last;
    return last;
}

// Trims trailing near-silence (keeps a short tail) and fades the last 5 ms.
offline::Sound trim (offline::Sound b)
{
    b.resize (std::min (b.frames(), lastAudible (b) + (int) (0.01 * sr)));
    const int fade = std::min (b.frames(), (int) (0.005 * sr));
    for (int ch = 0; ch < 2; ++ch)
        b.fade (ch, b.frames() - fade, fade, 1.0f, 0.0f);
    return b;
}

void normalize (offline::Sound& b, float peakDb = -1.0f)
{
    const float pk = std::max (b.peak (0, 0, b.frames()), b.peak (1, 0, b.frames()));
    if (pk > 1.0e-6f)
        b.gain (offline::gainFromDb (peakDb) / pk);
}

bool writeWav (const offline::Sound& b, const std::filesystem::path& file, int channels)
{
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    std::filesystem::remove (file, ec);
    samplecore::Channels ch;
    for (int c = 0; c < channels; ++c)
        ch.push_back (b.data[(size_t) c]);
    std::string error;
    return samplecore::writeWav (file, ch, sr, 24, false, error);
}

//==============================================================================
// Offline "recording" processing for the Classic kit.

// Adds `src` x gain into `dst` starting at sample `at` (dst grows if needed).
void mixInto (offline::Sound& dst, const offline::Sound& src, float gain, int at = 0)
{
    const int needed = at + src.frames();
    if (needed > dst.frames())
        dst.resize (needed);
    for (int ch = 0; ch < 2; ++ch)
        dst.mix (ch, at, src, std::min (ch, src.channels() - 1), 0, src.frames(), gain);
}

// Tape/console colour: soft saturation, then a gentle high cut and a low cut (one-pole each).
void tape (offline::Sound& b, float drive, float lowPassHz, float highPassHz = 30.0f)
{
    const float g = 1.0f + drive * 4.0f;
    const float lpA = std::exp (-twoPiF * lowPassHz / (float) sr);
    const float hpA = std::exp (-twoPiF * highPassHz / (float) sr);
    for (int ch = 0; ch < 2; ++ch)
    {
        float lp = 0.0f, hpIn = 0.0f, hpOut = 0.0f;
        auto* x = b.write (ch);
        for (int n = 0; n < b.frames(); ++n)
        {
            const float s = std::tanh (g * x[n]) / std::tanh (g);
            lp = (1.0f - lpA) * s + lpA * lp;
            hpOut = hpA * (hpOut + lp - hpIn);
            hpIn = lp;
            x[n] = hpOut;
        }
    }
}

// Room ambience (a small room, a little wider than mono).
void room (offline::Sound& b, float size, float wet, double tailSeconds = 0.6)
{
    b.resize (b.frames() + (int) (tailSeconds * sr));
    offline::RoomReverb reverb ({ size, 0.55f, wet, 1.0f - wet * 0.5f, 0.7f }, sr);
    reverb.process (b.write (0), b.write (1), b.frames());
}

//==============================================================================
// The Classic kit: each sound is synthesized parts, layered, then "recorded".
using namespace jung::id;

offline::Sound classicKick (float softness = 0.0f)
{
    offline::Sound b (2, 1);
    b.silence();
    // round, woody body
    mixInto (b, synthHit ({ { model, 0 }, { freq, 60.0f - 6.0f * softness }, { pitchEnv, 16 }, { pitchDecay, 28 }, { decay, 240 },
                           { click, 0.2f }, { drive, 0.15f }, { cutoff, 5000 } }), 1.0f);
    // felt beater: a short band of noise
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 2500 }, { noiseDecay, 14 }, { click, 0.0f } }),
             0.28f * (1.0f - 0.5f * softness));
    tape (b, 0.35f, 9000.0f);
    room (b, 0.25f, 0.12f, 0.4);
    return b;
}

offline::Sound classicSnare (float velocity = 1.0f, float wires = 1.0f)
{
    offline::Sound b (2, 1);
    b.silence();
    // shell: two modes, a little pitch drop
    mixInto (b, synthHit ({ { model, 1 }, { freq, 185 }, { pitchEnv, 4 }, { pitchDecay, 15 }, { decay, 140 }, { noiseMix, 0.0f },
                           { filterType, 2 }, { cutoff, 90 } }, 2.0, velocity), 0.8f);
    // wires: bright noise, longer
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 4200 }, { noiseDecay, 260.0f * wires },
                           { filterType, 2 }, { cutoff, 400 } }, 2.0, velocity), 0.9f);
    // stick crack
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 2000 }, { noiseDecay, 8 }, { click, 0.8f } }, 1.0, velocity), 0.5f);
    tape (b, 0.5f, 10000.0f, 60.0f);
    room (b, 0.35f, 0.28f, 0.7);
    return b;
}

offline::Sound classicHat (float decayMs, float brightness = 1.0f)
{
    offline::Sound b (2, 1);
    b.silence();
    mixInto (b, synthHit ({ { model, 2 }, { freq, 420 }, { decay, decayMs }, { noiseMix, 0.5f }, { noiseDecay, decayMs * 0.9f },
                           { noiseTone, 8500.0f * brightness }, { filterType, 2 }, { cutoff, 6500 } }), 1.0f);
    tape (b, 0.3f, 12500.0f, 200.0f);
    room (b, 0.25f, 0.14f, 0.4);
    return b;
}

// 0.48.0: the hi-hat closed by the foot: a short, darker "chick" with a little low body.
offline::Sound classicPedalHat (float brightness = 1.0f)
{
    offline::Sound b (2, 1);
    b.silence();
    mixInto (b, synthHit ({ { model, 2 }, { freq, 380 }, { decay, 28 }, { noiseMix, 0.55f }, { noiseDecay, 22 },
                           { noiseTone, 5200.0f * brightness }, { filterType, 2 }, { cutoff, 3200 } }), 1.0f);
    tape (b, 0.3f, 11000.0f, 200.0f);
    room (b, 0.25f, 0.14f, 0.4);
    return b;
}

offline::Sound classicRide()
{
    offline::Sound b (2, 1);
    b.silence();
    // wash
    mixInto (b, synthHit ({ { model, 2 }, { freq, 520 }, { decay, 1400 }, { noiseMix, 0.25f }, { noiseDecay, 600 }, { noiseTone, 6500 },
                           { filterType, 2 }, { cutoff, 3500 } }), 1.0f);
    // bell
    mixInto (b, synthHit ({ { model, 2 }, { freq, 760 }, { decay, 300 }, { noiseMix, 0.0f }, { noiseTone, 3500 },
                           { filterType, 1 }, { cutoff, 3200 }, { resonance, 0.3f } }), 0.35f);
    tape (b, 0.25f, 11000.0f, 300.0f);
    room (b, 0.3f, 0.2f, 0.8);
    return b;
}

offline::Sound classicTom()
{
    offline::Sound b (2, 1);
    b.silence();
    mixInto (b, synthHit ({ { model, 0 }, { freq, 115 }, { pitchEnv, 8 }, { pitchDecay, 50 }, { decay, 320 }, { click, 0.1f },
                           { noiseMix, 0.06f }, { noiseDecay, 40 }, { noiseTone, 1800 } }), 1.0f);
    tape (b, 0.35f, 8000.0f, 50.0f);
    room (b, 0.35f, 0.25f, 0.6);
    return b;
}

//==============================================================================
// Classic breaks: original 2-bar patterns played with the Classic kit, swung and humanized.
struct BreakDef
{
    const char* name;
    double bpm;
    const char* kick;     // 2 bars of 16ths (32 steps in 4/4), X x o g .
    const char* snare;
    const char* ghost;    // quiet snare strokes
    const char* hats;
    const char* ride;
    float swing;          // 0.5 = straight, 0.56 = light swing on the off 16ths
    int beatsPerBar = 4;  // quarter notes per bar (3/4, 5/4 breaks)
};

const std::vector<BreakDef>& classicBreaks()
{
    static const std::vector<BreakDef> list {
        { "Drum Break Two-Step 2", 168.0,   // two-step: kick on 1 and the "a" of 3, snare 2 and 4
          "X.........X.....X.........X..o..",
          "....X.......X.......X.......X...",
          ".......g.g....g....g...g.g......",
          "x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.",
          "................................", 0.55f },
        { "Drum Break Jungle 2", 165.0,   // the busy amen-style shape (original pattern)
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.......X...",
          ".......g.g.....g.g.....g.g....g.",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.54f },
        { "Drum Break Halftime 2", 170.0,   // halftime: kick 1, snare 3
          "X.....x...x.....X.....x.....x...",
          "........X...............X.......",
          "...g.......g..g....g.......g..g.",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.",
          "................................", 0.56f },
        // 0.81.0: the same shapes at their Grooves' tempo and straight. The Groove plays a break one slice per 8th: the
        // 16th inside each slice keeps the break's own swing, so a swung break under a straight Groove put its ghosts and
        // hats 9-11 ms off the kit's (flams), and Two-Step 2 at 168 ran 4 % slow under 174.
        { "Drum Break Two-Step 3", 174.0,
          "X.........X.....X.........X..o..",
          "....X.......X.......X.......X...",
          ".......g.g....g....g...g.g......",
          "x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.",
          "................................", 0.5f },
        { "Drum Break Halftime 3", 170.0,
          "X.....x...x.....X.....x.....x...",
          "........X...............X.......",
          "...g.......g..g....g.......g..g.",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.",
          "................................", 0.5f },
    };
    return list;
}

float velocityOf (char c) { return c == 'X' ? 1.0f : c == 'x' ? 0.8f : c == 'o' ? 0.6f : c == 'g' ? 0.35f : 0.0f; }

// laneMask picks the lanes heard: bit 0 kick, 1 snare, 2 ghost, 3 hats, 4 ride. A lane left out still
// draws its humanizing random numbers, so the lanes that play land exactly where the full break has them.
enum BreakLanes : unsigned { laneKick = 1, laneSnare = 2, laneGhost = 4, laneHats = 8, laneRide = 16, allLanes = 31 };

// onsets (0.82.0): if given, gets the start (seconds, at def.bpm) of every hit that sounds, for the slice markers.
offline::Sound renderClassicBreak (const BreakDef& def, const std::array<offline::Sound, 6>& kit,
                                             unsigned laneMask = allLanes, std::vector<double>* onsets = nullptr,
                                             std::vector<int>* onsetKinds = nullptr)
{
    // kit: 0 kick, 1 snare, 2 ghost snare, 3 closed hat, 4 ride
    const double sixteenth = 60.0 / def.bpm / 4.0;
    const int steps = 2 * 4 * def.beatsPerBar;   // 2 bars of 16ths
    for (const char* lane : { def.kick, def.snare, def.ghost, def.hats, def.ride })
    {
        (void) lane;
        (void) steps;   // every lane is 2 bars of 16ths
    }
    const double length = steps * sixteenth;
    offline::Sound bus (2, (int) std::ceil ((length + 2.0) * sr));
    bus.silence();
    offline::Lcg rng (offline::textHash (def.name));

    auto play = [&] (const char* lane, int sound, float gain, double humanMs, unsigned bit)
    {
        for (int i = 0; i < steps; ++i)
        {
            const float vel = velocityOf (lane[i]);
            if (vel <= 0.0f)
                continue;
            double t = i * sixteenth;
            if (i % 2 == 1)
                t += (def.swing - 0.5) * 2.0 * sixteenth;              // swing the off 16ths
            t += (rng.nextUnit() * 2.0 - 1.0) * humanMs * 0.001;     // a drummer, not a grid
            const float v = std::clamp (vel * (1.0f + 0.08f * (rng.nextUnitFloat() * 2.0f - 1.0f)), 0.05f, 1.0f);
            if ((laneMask & bit) != 0)
            {
                mixInto (bus, kit[(size_t) sound], gain * std::pow (v, 1.5f), std::max (0, (int) std::lround (t * sr)));
                if (onsets != nullptr)
                    onsets->push_back (std::max (0.0, t));
                if (onsetKinds != nullptr)   // 0.108.0: 0 kick, 1 snare / ghost, 2 hats / ride (splitBreakStems)
                    onsetKinds->push_back (bit == laneKick ? 0 : (bit == laneSnare || bit == laneGhost) ? 1 : 2);
            }
        }
    };
    play (def.kick, 0, 1.0f, 2.0, laneKick);
    play (def.snare, 1, 0.9f, 2.0, laneSnare);
    play (def.ghost, 2, 0.55f, 4.0, laneGhost);
    play (def.hats, 3, 0.45f, 3.0, laneHats);
    play (def.ride, 4, 0.4f, 3.0, laneRide);

    // The bus "recording": glue saturation, an older, darker top, a bigger room.
    tape (bus, 0.55f, 11000.0f, 40.0f);
    room (bus, 0.4f, 0.16f, 0.0);
    bus.resize ((int) std::lround (length * sr));   // clear any added frames (exactLength)
    const int fade = (int) (0.003 * sr);
    for (int ch = 0; ch < 2; ++ch)
        bus.fade (ch, bus.frames() - fade, fade, 1.0f, 0.0f);
    return bus;
}

//==============================================================================
// The Jungle '94 kit (the "Classic Jungle" preset): early ragga-jungle character. Original
// sounds and patterns in that style; no recording is used or copied.
//   - drums played at a slower "original" tempo, then the audio is sped up (pitch rises with
//     tempo), the way a funk break was pitched up on a sampler
//   - a 12-bit, 26 kHz sampler stage for the gritty top end
//   - a bright, ringing snare, a washy ride with a strong bell, a short thumpy kick

constexpr double jungleOriginalBpm = 138.0, jungleBpm = 166.0;

// Plays `b` faster by `ratio` (pitch rises with speed), 4-point Hermite interpolation.
// NOTE (0.15.1): every setSize() below that can LENGTHEN a buffer passes clearExtraSpace = true.
// JUCE leaves added frames uninitialized otherwise: speeding a break up made it a few frames short
// of 2 bars, and those frames held leftover memory (up to 0.89 in Jungle94_Main_166), so the last
// slice ended differently on every run.
offline::Sound speedUp (const offline::Sound& b, double ratio)
{
    const int n = (int) std::floor ((b.frames() - 3) / ratio);
    offline::Sound out (2, std::max (1, n));
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto* x = b.read (std::min (ch, b.channels() - 1));
        auto* y = out.write (ch);
        for (int i = 0; i < n; ++i)
        {
            const double pos = i * ratio;
            const int k = (int) pos;
            const float t = (float) (pos - k);
            const float xm1 = x[std::max (0, k - 1)], x0 = x[k], x1 = x[k + 1], x2 = x[k + 2];
            const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            y[i] = ((c3 * t + c2) * t + c1) * t + x0;
        }
    }
    return out;
}

// An early sampler: band-limited to ~12 kHz, held at 26 kHz (soft aliasing), 12-bit.
void sampler (offline::Sound& b, double rate = 26040.0, int bits = 12)
{
    const float lpA = std::exp (-twoPiF * 11500.0f / (float) sr);
    const float steps = (float) (1 << (bits - 1));
    const double hold = sr / rate;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* x = b.write (ch);
        float lp1 = 0.0f, lp2 = 0.0f, held = 0.0f;
        double phase = hold;
        for (int n = 0; n < b.frames(); ++n)
        {
            lp1 = (1.0f - lpA) * x[n] + lpA * lp1;
            lp2 = (1.0f - lpA) * lp1 + lpA * lp2;
            if ((phase += 1.0) >= hold)
            {
                phase -= hold;
                held = std::round (std::clamp (lp2, -1.0f, 1.0f) * steps) / steps;
            }
            x[n] = held;
        }
    }
}

offline::Sound jungleKick()
{
    offline::Sound b (2, 1);
    b.silence();
    mixInto (b, synthHit ({ { model, 0 }, { freq, 58 }, { pitchEnv, 16 }, { pitchDecay, 24 }, { decay, 200 },
                           { click, 0.3f }, { drive, 0.25f }, { cutoff, 6000 } }), 1.0f);
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 2200 }, { noiseDecay, 12 } }), 0.35f);
    tape (b, 0.45f, 9000.0f);
    room (b, 0.22f, 0.1f, 0.3);
    return b;
}

offline::Sound jungleSnare (float velocity = 1.0f)
{
    offline::Sound b (2, 1);
    b.silence();
    // bright, ringing shell (the "crack-and-ring" of a funk-break snare)
    mixInto (b, synthHit ({ { model, 1 }, { freq, 205 }, { pitchEnv, 3 }, { pitchDecay, 12 }, { decay, 200 }, { noiseMix, 0.0f },
                           { filterType, 2 }, { cutoff, 120 } }, 2.0, velocity), 0.75f);
    mixInto (b, synthHit ({ { model, 1 }, { freq, 290 }, { decay, 260 }, { noiseMix, 0.0f }, { filterType, 1 }, { cutoff, 600 },
                           { resonance, 0.35f } }, 2.0, velocity), 0.35f);
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 4500 }, { noiseDecay, 220 }, { filterType, 2 }, { cutoff, 500 } },
                         2.0, velocity), 0.85f);
    mixInto (b, synthHit ({ { model, 1 }, { noiseMix, 1.0f }, { noiseTone, 2400 }, { noiseDecay, 7 }, { click, 1.0f } }, 1.0, velocity), 0.6f);
    tape (b, 0.55f, 11000.0f, 80.0f);
    room (b, 0.35f, 0.25f, 0.6);
    return b;
}

offline::Sound jungleRide()
{
    offline::Sound b (2, 1);
    b.silence();
    mixInto (b, synthHit ({ { model, 2 }, { freq, 480 }, { decay, 1600 }, { noiseMix, 0.3f }, { noiseDecay, 700 }, { noiseTone, 6000 },
                           { filterType, 2 }, { cutoff, 3000 } }), 1.0f);
    mixInto (b, synthHit ({ { model, 2 }, { freq, 720 }, { decay, 380 }, { noiseMix, 0.0f }, { noiseTone, 3200 },
                           { filterType, 1 }, { cutoff, 3000 }, { resonance, 0.35f } }), 0.5f);
    tape (b, 0.3f, 11000.0f, 300.0f);
    room (b, 0.3f, 0.2f, 0.8);
    return b;
}

// The '94 treatment for a one-shot or a break.
offline::Sound era94 (const offline::Sound& b)
{
    auto out = speedUp (b, jungleBpm / jungleOriginalBpm);
    sampler (out);
    return out;
}

const std::vector<BreakDef>& jungleBreaks()
{
    static const std::vector<BreakDef> list {
        { "Drum Break Jungle 5", jungleOriginalBpm,   // the busy amen-style shape (original pattern)
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.........X.",
          ".......g.g.....g.g.....g.g......",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.52f },
        { "Drum Break Ride 1", jungleOriginalBpm,   // lighter, ride-driven, shuffling ghosts
          "X.........X.....X.....X...X.....",
          "....X.......X.......X.......X...",
          "..g....g.g....g...g....g.g..g..g",
          "................................",
          "xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo", 0.55f },
    };
    return list;
}

//==============================================================================
// Kits made from the user's own samples (Content/Imported, see SOURCES.md there). Optional:
// without that folder the library is written without them, and presets fall back to synth.

// Reads an imported file as stereo at the library rate, with leading silence removed.
offline::Sound loadImported (const std::filesystem::path& dir, const char* relativePath)
{
    samplecore::Audio file;
    std::string error;
    if (! samplecore::loadAudio (dir / relativePath, file, error) || file.frames() <= 0 || file.frames() > (int64_t) (file.rate * 30))
        return {};
    offline::Sound in (2, file.frames());
    for (int ch = 0; ch < 2; ++ch)   // a mono file fills both channels
        std::copy (file.channels[(size_t) std::min (ch, file.numChannels() - 1)].begin(), file.channels[(size_t) std::min (ch, file.numChannels() - 1)].end(), in.write (ch));
    struct { double sampleRate; } fileInfo { file.rate };
    const auto* r = &fileInfo;
    if (std::abs (r->sampleRate - sr) > 1.0)
        in = speedUp (in, r->sampleRate / sr);

    // Start 1 ms before the first sample above -50 dB of the peak.
    const float pk = std::max (in.peak (0, 0, in.frames()), in.peak (1, 0, in.frames()));
    int start = 0;
    while (start < in.frames() && std::abs (in.at (0, start)) < pk * 0.00316f
           && std::abs (in.at (1, start)) < pk * 0.00316f)
        ++start;
    start = std::max (0, start - (int) (0.001 * sr));
    offline::Sound out (2, in.frames() - start);
    for (int ch = 0; ch < 2; ++ch)
        out.copy (ch, 0, in, ch, start, out.frames());
    return out;
}

struct ImportedKit
{
    // kick, snare, ghost, closed hat, open hat, ride, then extras
    std::vector<offline::Sound> parts;
    bool ok = false;
};

ImportedKit loadKit (const std::filesystem::path& dir, std::initializer_list<const char*> files)
{
    ImportedKit kit;
    kit.ok = true;
    for (const char* f : files)
    {
        kit.parts.push_back (loadImported (dir, f));
        kit.ok = kit.ok && kit.parts.back().frames() > 0;
    }
    return kit;
}

// 0.86.0: Cool Cat: the one-shots from the owner's libraries nearest the record's kick, snare and hat (spectrum in each
// one's own band, and decay: 56 / 105 / 110 ms against the record's 55 / 108 / 110), see SOURCES.md.
ImportedKit coolCatKit (const std::filesystem::path& dir)
{
    return loadKit (dir, { "Drum Kick Cool (source).wav", "Drum Snare Cool (source).wav", "Drum Snare Ghost Cool (source).wav",
                           "Drum Hihat Closed Cool (source).wav", "Drum Ride Cool (source).wav" });   // 0.87.0: + the ride
}

ImportedKit acousticKit (const std::filesystem::path& dir)
{
    // Late-70s funk-break character: a punchy funk kick, a bright ringing Ludwig snare (and a
    // soft stroke for ghosts), an old 14" hat, a washy old 18" Zildjian ride.
    return loadKit (dir, { "Drum Kick Acoustic (source).wav",
                           "Drum Snare Acoustic (source).wav",
                           "Drum Snare Ghost Acoustic (source).wav",
                           "Drum Hihat Closed Acoustic (source).wav",
                           "Drum Hihat Open Acoustic (source).wav",
                           "Drum Ride Acoustic (source).wav",
                           "Drum Tom Acoustic (source).wav",
                           "Drum Rimshot Acoustic (source).wav" });
}

ImportedKit pushyKit (const std::filesystem::path& dir)
{
    // A tight, dry funk kit (hard and soft layers of the same snare), a hat and a snare
    // sampled from a break, a short dry ride.
    return loadKit (dir, { "Drum Kick Funky (source).wav",
                           "Drum Snare Funky (source).wav",
                           "Drum Snare Ghost Funky (source).wav",
                           "Drum Hihat Closed Funky (source).wav",
                           "Drum Hihat Open Funky (source).wav",
                           "Drum Ride Funky (source).wav",
                           "Drum Snare Roll Funky (source).wav" });
}

ImportedKit produceKit (const std::filesystem::path& dir)
{
    // 0.53.0, late-70s British jazz-rock (the "Produce" kit): a natural, medium-tuned studio kit (Session
    // Drummer's Groovy Kit): 18" kick, 13" snare (a firm and a soft layer of the same drum), 13" hats with
    // their foot "chink", a 20" flat ride, a 10" tom and a 14" floor tom.
    return loadKit (dir, { "Drum Kick Fusion (source).wav",
                           "Drum Snare Fusion (source).wav",
                           "Drum Snare Ghost Fusion (source).wav",
                           "Drum Hihat Closed Fusion (source).wav",
                           "Drum Hihat Open Fusion (source).wav",
                           "Drum Ride Fusion (source).wav",
                           "Drum Tom Fusion (source).wav",
                           "Drum Tom Floor Fusion (source).wav",
                           "Drum Hihat Pedal Fusion (source).wav" });
}

// The late-70s studio: a little tape saturation, a softer top, and a small dry room.
offline::Sound produceTreat (const offline::Sound& b)
{
    auto out = b;
    tape (out, 0.22f, 13000.0f, 35.0f);
    room (out, 0.28f, 0.07f, 0.35);
    return out;
}

// 0.55.0, the two funk kits, from CC0 libraries (Content/Imported/SOURCES.md): each drum's close and overhead
// microphones were mixed into one stereo file. Big Apple: Karoryfer Big Rusty Drums (an oversized 1980s kit);
// Tower of Shower: Versilian / Karoryfer Virtuosity Drums (a club "house kit", mostly close mics).
ImportedKit funkKit (const std::filesystem::path& dir, const char* character)
{
    const char* types[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Hihat Open", "Ride", "Tom", "Tom Floor", "Hihat Pedal" };
    ImportedKit kit;
    kit.ok = true;
    for (const char* t : types)
    {
        const auto file = std::string ("Drum ") + t + " " + character + " (source).wav";
        kit.parts.push_back (loadImported (dir, file.c_str()));
        kit.ok = kit.ok && kit.parts.back().frames() > 0;
    }
    return kit;
}

// Big Apple: bold - tape pushed a little harder, a medium room. Tower of Shower: tight and dry - a touch of tape,
// a small room barely there.
offline::Sound bigAppleTreat (const offline::Sound& b)
{
    auto out = b;
    tape (out, 0.3f, 15000.0f, 30.0f);
    room (out, 0.42f, 0.1f, 0.5);
    return out;
}

offline::Sound towerTreat (const offline::Sound& b)
{
    auto out = b;
    tape (out, 0.15f, 16000.0f, 30.0f);
    room (out, 0.18f, 0.03f, 0.25);
    return out;
}

// 0.66.0: Brand New Bag (James Brown's drums, late 60s): a dry kit through a hot tape machine with the top rolled off
// (9 kHz) and the deep lows thinned (60 Hz), a small tight room. Meter Maid (The Meters, New Orleans, early 70s): warm
// tape (11 kHz), a medium live room, a touch more ring.
offline::Sound sixtiesTreat (const offline::Sound& b)
{
    auto out = b;
    tape (out, 0.38f, 9000.0f, 60.0f);
    room (out, 0.2f, 0.05f, 0.3);
    return out;
}

offline::Sound strutTreat (const offline::Sound& b)
{
    auto out = b;
    tape (out, 0.25f, 11000.0f, 40.0f);
    room (out, 0.48f, 0.12f, 0.6);
    return out;
}

// A one-pass EQ (high-pass, two peaks, a high shelf) for the bass zones; gains in dB, 0 = that band off.
struct BassEq { float highPassHz = 0.0f, lowHz = 0.0f, lowDb = 0.0f, midHz = 0.0f, midDb = 0.0f, shelfHz = 0.0f, shelfDb = 0.0f; };

void applyBassEq (offline::Sound& b, const BassEq& eq)
{
    std::vector<offline::BiquadShape> stages;
    if (eq.highPassHz > 0.0f) stages.push_back (offline::BiquadShape::highPass (sr, eq.highPassHz, 0.707));
    if (eq.lowDb != 0.0f)     stages.push_back (offline::BiquadShape::peak (sr, eq.lowHz, 1.0, offline::gainFromDb (eq.lowDb)));
    if (eq.midDb != 0.0f)     stages.push_back (offline::BiquadShape::peak (sr, eq.midHz, 0.9, offline::gainFromDb (eq.midDb)));
    if (eq.shelfDb != 0.0f)   stages.push_back (offline::BiquadShape::highShelf (sr, eq.shelfHz, 0.707, offline::gainFromDb (eq.shelfDb)));
    for (int ch = 0; ch < b.channels(); ++ch)
        for (const auto& c : stages)
        {
            offline::Biquad f (c);
            f.process (b.write (ch), b.frames());
        }
}

// 0.55.0: a multi-zone bass from Content/Imported notes "<prefix> <Note><octave> <take> (source).wav": every note's
// takes become zones with that note as root (equal roots take turns, BassVoice), each starting 2 ms before its
// attack (-30 dB), measured (YIN) and retuned to the exact note, then EQ'd. Returns the number of zones.
struct ZoneSource { std::string file; int midi; int articulation = -1; };   // 0.63.0: -1 = untagged, 0 plain, 1 vibrato

int writeBassZonesFrom (const std::filesystem::path& importDir, const std::vector<ZoneSource>& sources,
                        const BassEq& eq, const std::string& file, json::Value& entries,
                        const std::function<bool (const offline::Sound&, const std::string&, bool, int)>& save,
                        Log& log)
{
    std::vector<offline::Sound> zones;
    auto roots = json::Value::list(), articulations = json::Value::list();
    bool tagged = false;
    for (const auto& src : sources)
        {
            const int midi = src.midi;
            const auto& f = src.file;
            auto a = loadImported (importDir, f.c_str());
            if (a.frames() < (int) (0.12 * sr))   // 0.67.0: 0.12 s (was 0.3): the owner's short takes are ~0.27 s
            {
                log << "(" << f << " missing) ";
                continue;
            }
            const float pk = a.peak (0, 0, a.frames());
            int attack = 0;
            while (attack < a.frames() && std::abs (a.at (0, attack)) < pk * 0.0316f)
                ++attack;
            const int start = std::max (0, attack - (int) (0.002 * sr));
            offline::Sound cut (2, a.frames() - start);
            for (int ch = 0; ch < 2; ++ch)
            {
                cut.copy (ch, 0, a, ch, start, cut.frames());
                cut.fade (ch, 0, std::min (cut.frames(), (int) (0.001 * sr)), 0.0f, 1.0f);
            }
            // 0.83.0: tuned by the first 0.6 s (was 1.5 s: a fretless pluck starts sharp and settles flat, so the
            // tail pulled the long takes 15-30 cents off where they are heard), and read like a short take if needed
            const double note = pitch::noteNear (cut.read (0), 0, std::min (cut.frames(), (int) (0.6 * sr)), sr, midi, 25.0, 400.0);
            // the owner (2026-11-29): a take whose pitch can't be read (harmonics too strong) is not used
            if (note <= 0.0)
            {
                log << "(" << f << ": pitch unclear, left out) ";
                continue;
            }
            const double shift = midi - note;
            auto tuned = trim (std::abs (shift) > 0.001 ? speedUp (cut, std::exp2 (shift / 12.0)) : cut);
            applyBassEq (tuned, eq);
            zones.push_back (std::move (tuned));
            roots.add (midi);
            articulations.add (std::max (0, src.articulation));
            tagged = tagged || src.articulation >= 0;
        }
    if (zones.empty())
        return 0;
    // Equal loudness across the zones (RMS of the first 300 ms), so no note jumps out.
    for (auto& z : zones)
    {
        const int n = std::min (z.frames(), (int) (0.3 * sr));
        const float rms = z.rms (0, 0, n);
        if (rms > 1.0e-5f)
            z.gain (0.1f / rms);
    }
    int total = 0;
    for (const auto& z : zones)
        total += z.frames();
    offline::Sound all (2, total);
    auto starts = json::Value::list();
    int at = 0;
    for (const auto& z : zones)
    {
        starts.add (at);
        for (int ch = 0; ch < 2; ++ch)
            all.copy (ch, at, z, ch, 0, z.frames());
        at += z.frames();
    }
    if (! save (all, file, false, 1))
        return -1;
    auto entry = json::Value::object();
    entry.set ("file", file + ".wav");
    entry.set ("slices", starts);
    entry.set ("roots", roots);
    if (tagged)
        entry.set ("articulations", articulations);
    entries.add (entry);
    return (int) zones.size();
}

int writeBassZones (const std::filesystem::path& importDir, const char* prefix, std::initializer_list<int> notes, int takes,
                    const BassEq& eq, const std::string& file, json::Value& entries,
                    const std::function<bool (const offline::Sound&, const std::string&, bool, int)>& save,
                    Log& log)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    std::vector<ZoneSource> sources;
    for (int midi : notes)
        for (int t = 1; t <= takes; ++t)
            sources.push_back ({ std::string (prefix) + " " + names[midi % 12] + std::to_string (midi / 12 - 1) + " " + std::to_string (t) + " (source).wav", midi });
    return writeBassZonesFrom (importDir, sources, eq, file, entries, save, log);
}

// Pushy: drums played at 150 and sped up to 180, a lighter sampler stage than the '94 kit.
constexpr double pushyOriginalBpm = 150.0, pushyBpm = 180.0;
constexpr double pushy2Bpm = 167.0;   // 0.100.0: Pushy II

offline::Sound pushyTreat (const offline::Sound& b)
{
    auto out = speedUp (b, pushyBpm / pushyOriginalBpm);
    sampler (out, 32000.0, 12);
    return out;
}

// Breaks for the imported kits. Original patterns.
const std::vector<BreakDef>& acousticBreaks()
{
    static const std::vector<BreakDef> list {
        { "Drum Break Jungle 4", jungleOriginalBpm,   // as Drum Break Jungle 5, real drums
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.........X.",
          ".......g.g.....g.g.....g.g......",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.52f },
        { "Drum Break Ride 2", jungleOriginalBpm,
          "X.........X.....X.....X...X.....",
          "....X.......X.......X.......X...",
          "..g....g.g....g...g....g.g..g..g",
          "................................",
          "xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo", 0.55f },
        { "Drum Break Jungle 3", 165.0,     // the busy amen-style shape, unprocessed drums
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.......X...",
          ".......g.g.....g.g.....g.g....g.",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.54f },

        // 0.81.0: breaks that swing with their preset (see the classic breaks): Amen Jungle (Acoustic Kit) straight; Jazzstep
        // a two-step shape (its Rollers Groove's backbone: Jungle 3's amen kicks ran against it) at 174 and the preset's 62 %;
        // Shuffle Jungle as Jungle 4 at the preset's 57 %.
        { "Drum Break Jungle 6", 165.0,
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.......X...",
          ".......g.g.....g.g.....g.g....g.",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.5f },
        { "Drum Break Jazzstep", 174.0,
          "X.........X.....X.........X..o..",
          "....X.......X.......X.......X...",
          ".......g.g....g....g...g.g......",
          "................................",
          "x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.", 0.62f },
        { "Drum Break Jungle 7", jungleOriginalBpm,
          "X.X.......XX....X.X.......X.....",
          "....X.......X.......X.........X.",
          ".......g.g.....g.g.....g.g......",
          "................................",
          "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.", 0.57f },
    };
    return list;
}

// 0.85.0 / 0.86.0: Cool Cat (in the style of Coldcut's "Rubaiyat", measured from the owner's excerpt): kick on 1 with a
// pushed kick, snares on 2 and the off-beats of 3 and 4, off-beat hats; 153 bpm, straight. 0.86.0: played from the
// one-shots nearest the record's drums (see coolCatKit), not the Acoustic kit.
const std::vector<BreakDef>& coolCatBreaks()
{
    static const std::vector<BreakDef> list {
        { "Drum Break Cool Cat", 153.0,
          "X.........x.....X.....x...x.....",
          "....X.....x...x.....X.....x.....",
          ".......g.g........g....g......g.",
          "..x...x...x...x...x...x...x...x.",
          "................................", 0.5f },
    };
    return list;
}

const std::vector<BreakDef>& pushyBreaks()
{
    static const std::vector<BreakDef> list {
        { "Drum Break Funky 1", pushyOriginalBpm,   // syncopated funk: busy ghosts, 16th hats
          "X......X..X.....X.X.....X..X....",
          "....X.......X..o....X.......X...",
          "..g..g.g.g..g.gg..g..g.g.g.g..gg",
          "x.x.xxx.x.x.xxx.x.x.xxx.x.x.x.xx",
          "................................", 0.53f },
        { "Drum Break Ride 3", pushyOriginalBpm,   // ride-led fusion feel
          "X.......X.X.....X......X..X.....",
          "....X.......X.o.....X.......X...",
          "g.g..g.gg.g..g..g.g..g.gg.g..g.g",
          "................................",
          "x.xox.xox.xox.xox.xox.xox.xox.xo", 0.54f },
        { "Drum Break Funky 2", pushyOriginalBpm,  // 3/4: snare on 2, kick pushes
          "X......X....X..X.....X..",
          "....X.....o.....X......x",
          "..g..g...g...g....gg..g.",
          "x.xxx.x.x.xxx.xxx.x.x.xx",
          "........................", 0.53f, 3 },
        { "Drum Break Funky 3", pushyOriginalBpm,  // 5/4 as 3+2: snares on 2 and 4
          "X.........X.....X...X......X..X......X..",
          "....X.......X...........X.......X.....o.",
          "..g..g.g.g....g..g.g.g...g.g.g....gg.g..",
          "x.x.xxx.x.x.xxx.x.x.x.x.xxx.x.x.xxx.x.x.",
          "........................................", 0.53f, 5 },
    };
    return list;
}

//==============================================================================
// M10's synth-designed one-shots and pattern breaks (kept: songs may use them).
struct OneShot { const char* file; std::vector<Setting> settings; };

const std::vector<OneShot>& synthOneShots()
{
    static const std::vector<OneShot> list {
        { "Kicks/Drum Kick Deep",        { { model, 0 }, { freq, 48 }, { pitchEnv, 28 }, { pitchDecay, 40 }, { decay, 450 }, { click, 0.3f }, { drive, 0.2f }, { cutoff, 9000 } } },
        { "Kicks/Drum Kick Punchy",       { { model, 0 }, { freq, 58 }, { pitchEnv, 34 }, { pitchDecay, 25 }, { decay, 260 }, { click, 0.6f }, { drive, 0.4f }, { cutoff, 12000 } } },
        { "Kicks/Drum Kick Boomy",        { { model, 0 }, { freq, 42 }, { pitchEnv, 12 }, { pitchDecay, 90 }, { decay, 1200 }, { click, 0.0f }, { drive, 0.3f }, { cutoff, 5000 } } },
        { "Kicks/Drum Kick Tight",       { { model, 0 }, { freq, 65 }, { pitchEnv, 30 }, { pitchDecay, 15 }, { decay, 160 }, { click, 0.7f }, { drive, 0.5f }, { cutoff, 14000 } } },
        { "Kicks/Drum Kick Dusty",       { { model, 0 }, { freq, 52 }, { pitchEnv, 24 }, { pitchDecay, 35 }, { decay, 300 }, { click, 0.4f }, { drive, 0.8f }, { cutoff, 3000 } } },
        { "Kicks/Drum Kick Thudding",        { { model, 0 }, { freq, 55 }, { pitchEnv, 20 }, { pitchDecay, 50 }, { decay, 380 }, { noiseMix, 0.1f }, { noiseDecay, 30 }, { drive, 0.6f }, { cutoff, 5000 } } },
        { "Snares/Drum Snare Cracking",     { { model, 1 }, { freq, 190 }, { pitchEnv, 7 }, { pitchDecay, 20 }, { decay, 160 }, { noiseMix, 0.62f }, { noiseDecay, 210 }, { noiseTone, 3600 }, { click, 0.2f }, { drive, 0.3f }, { filterType, 2 }, { cutoff, 140 } } },
        { "Snares/Drum Snare Fat",       { { model, 1 }, { freq, 160 }, { pitchEnv, 9 }, { pitchDecay, 30 }, { decay, 220 }, { noiseMix, 0.5f }, { noiseDecay, 300 }, { noiseTone, 2800 }, { drive, 0.5f }, { filterType, 2 }, { cutoff, 100 } } },
        { "Snares/Drum Snare Tight",     { { model, 1 }, { freq, 230 }, { pitchEnv, 5 }, { pitchDecay, 12 }, { decay, 110 }, { noiseMix, 0.7f }, { noiseDecay, 120 }, { noiseTone, 5000 }, { click, 0.3f }, { filterType, 2 }, { cutoff, 300 } } },
        { "Snares/Drum Snare Dusty",     { { model, 1 }, { freq, 200 }, { pitchEnv, 6 }, { pitchDecay, 20 }, { decay, 170 }, { noiseMix, 0.6f }, { noiseDecay, 230 }, { noiseTone, 3000 }, { drive, 0.7f }, { filterType, 0 }, { cutoff, 6000 } } },
        { "Snares/Drum Rimshot Synth",             { { model, 1 }, { freq, 330 }, { pitchEnv, 5 }, { pitchDecay, 10 }, { decay, 50 }, { noiseMix, 0.3f }, { noiseDecay, 40 }, { noiseTone, 5000 }, { filterType, 2 }, { cutoff, 250 } } },
        { "Snares/Drum Clap Synth",            { { model, 1 }, { noiseMix, 1.0f }, { noiseDecay, 180 }, { noiseTone, 1500 }, { click, 0.5f }, { filterType, 1 }, { cutoff, 1300 }, { resonance, 0.3f } } },
        { "Hats/Drum Hihat Closed Synth",        { { model, 2 }, { freq, 410 }, { decay, 45 }, { noiseMix, 0.45f }, { noiseDecay, 40 }, { noiseTone, 9000 }, { filterType, 2 }, { cutoff, 6500 } } },
        { "Hats/Drum Hihat Closed Bright", { { model, 2 }, { freq, 470 }, { decay, 35 }, { noiseMix, 0.55f }, { noiseDecay, 30 }, { noiseTone, 11000 }, { filterType, 2 }, { cutoff, 8000 } } },
        { "Hats/Drum Hihat Pedal Synth",         { { model, 2 }, { freq, 380 }, { decay, 70 }, { noiseMix, 0.35f }, { noiseDecay, 60 }, { noiseTone, 7000 }, { filterType, 2 }, { cutoff, 5000 } } },
        { "Hats/Drum Hihat Open Synth",          { { model, 2 }, { freq, 410 }, { decay, 420 }, { noiseMix, 0.45f }, { noiseDecay, 380 }, { noiseTone, 8500 }, { filterType, 2 }, { cutoff, 5500 } } },
        { "Hats/Drum Hihat Open Long",     { { model, 2 }, { freq, 430 }, { decay, 900 }, { noiseMix, 0.5f }, { noiseDecay, 800 }, { noiseTone, 8000 }, { filterType, 2 }, { cutoff, 5000 } } },
        { "Hats/Drum Ride Synth",              { { model, 2 }, { freq, 530 }, { decay, 650 }, { noiseMix, 0.3f }, { noiseDecay, 300 }, { noiseTone, 7000 }, { filterType, 2 }, { cutoff, 4000 } } },
        { "Hats/Drum Shaker Synth",            { { model, 2 }, { decay, 60 }, { noiseMix, 1.0f }, { noiseDecay, 70 }, { noiseTone, 7000 }, { filterType, 2 }, { cutoff, 3500 } } },
        { "Percussion/Drum Tom Low",     { { model, 0 }, { freq, 90 }, { pitchEnv, 12 }, { pitchDecay, 70 }, { decay, 320 }, { click, 0.15f }, { noiseMix, 0.08f }, { noiseDecay, 30 }, { noiseTone, 2000 } } },
        { "Percussion/Drum Tom Mid",     { { model, 0 }, { freq, 130 }, { pitchEnv, 12 }, { pitchDecay, 60 }, { decay, 260 }, { click, 0.15f }, { noiseMix, 0.08f }, { noiseDecay, 30 }, { noiseTone, 2000 } } },
        { "Percussion/Drum Tom High",    { { model, 0 }, { freq, 180 }, { pitchEnv, 10 }, { pitchDecay, 50 }, { decay, 220 }, { click, 0.15f }, { noiseMix, 0.08f }, { noiseDecay, 30 }, { noiseTone, 2500 } } },
        { "Percussion/Drum Conga Synth",       { { model, 0 }, { freq, 220 }, { pitchEnv, 5 }, { pitchDecay, 20 }, { decay, 160 }, { click, 0.25f } } },
        { "Percussion/Drum Block Synth",       { { model, 1 }, { freq, 820 }, { pitchEnv, 3 }, { pitchDecay, 5 }, { decay, 45 }, { noiseMix, 0.05f }, { filterType, 1 }, { cutoff, 1700 }, { resonance, 0.4f } } },
        { "Percussion/Drum Kick 808 Sub",     { { model, 0 }, { freq, 45 }, { pitchEnv, 12 }, { pitchDecay, 80 }, { decay, 1500 }, { drive, 0.4f }, { cutoff, 4000 } } },
    };
    return list;
}

struct PatternBreak { const char* file; const char* groove; int pattern; double bpm; };

const std::vector<PatternBreak>& patternBreaks()
{
    static const std::vector<PatternBreak> list {
        { "Breaks/Drum Break Jungle 1", "jungle", 0, 165.0 },   { "Breaks/Drum Break Chopped", "jungle", 6, 165.0 },
        { "Breaks/Drum Break Funk", "jungle", 7, 160.0 },    { "Breaks/Drum Break Two-Step 1", "twostep", 2, 174.0 },
        { "Breaks/Drum Break Halftime 1", "halftime", 2, 170.0 }, { "Breaks/Drum Break Roller", "rollers", 2, 174.0 },
    };
    return list;
}

// Slice markers on every 8th note. 0.82.0: onsets = the hits' starts in the file (seconds); a hit the drummer played
// up to 6 ms EARLY (humanized) starts just before its 8th, so the marker moves to 0.5 ms before that hit. Before, the
// slice ending there played the first 1-4 ms of the next hit's attack: a click at the end of the slice.
json::Value breakEntry (const std::string& file, double bpm, int bars, int beatsPerBar = 4,
                      const std::vector<double>& onsets = {})
{
    auto markers = json::Value::list();
    const double eighth = 60.0 / bpm / 2.0;
    for (int i = 0; i < bars * beatsPerBar * 2; ++i)
    {
        double at = i * eighth;
        if (i > 0)
            for (const double o : onsets)
                if (o < i * eighth && o >= i * eighth - 0.006)
                    at = std::min (at, o - 0.0005);
        markers.add ((int) std::lround (at * sr));
    }
    auto entry = json::Value::object();
    entry.set ("file", file);
    entry.set ("bpm", bpm);
    entry.set ("bars", bars);
    entry.set ("slices", markers);
    return entry;
}

// A break rendered at def.bpm and sped up to finalBpm (era94, pushyTreat): its onsets in the file's time.
std::vector<double> onsetsAt (std::vector<double> onsets, double renderBpm, double finalBpm)
{
    for (auto& o : onsets)
        o *= renderBpm / finalBpm;
    return onsets;
}
} // namespace

int writeFactoryLibrary (const std::filesystem::path& root, Log& log, const std::filesystem::path& importDir)
{
    // Replace only what this writes (never anything else in the folder).
    for (const char* sub : { "Classic", "Jungle94", "Jungle94_Acoustic", "Acoustic", "Pushy", "Produce", "BigApple", "Tower", "Bass", "Kicks", "Snares", "Hats", "Percussion", "Breaks", "OneShots" })
    {
        std::error_code ec;
        std::filesystem::remove_all (root / sub, ec);
    }
    {
        std::error_code ec;
        std::filesystem::remove (root / "library.json", ec);
        std::filesystem::create_directories (root, ec);
        if (! std::filesystem::is_directory (root))
            return -1;
    }

    int files = 0;
    auto entries = json::Value::list();
    // gain > 0: apply that gain instead of normalizing (a part of a break, at the break's own gain).
    auto save = [&] (offline::Sound audio, const std::string& path, bool trimTail, int channels, float gain = 0.0f)
    {
        if (trimTail)
            audio = trim (std::move (audio));
        if (gain > 0.0f)
            audio.gain (gain);
        else
            normalize (audio);
        if (! writeWav (audio, childOf (root, path + ".wav"), channels))
            return false;
        ++files;
        return true;
    };

    // 0.48.0: the open hat and the pedal "chink" as two zones of one file (voice 4 plays it at
    // its markers; a Groove step picks the zone with its "4s" slice lane: 0 = open, 1 = pedal).
    // Zone 1 is exactly the kit's open-hat file (trimmed and normalized the same way), so an open
    // hat sounds as before; the pedal sits 6 dB below it. The open-hat files stay too (songs).
    auto savePair = [&] (offline::Sound open, offline::Sound pedal, const std::string& path)
    {
        open = trim (std::move (open));
        normalize (open);
        pedal = trim (std::move (pedal));
        normalize (pedal, -7.0f);
        offline::Sound both (2, open.frames() + pedal.frames());
        for (int ch = 0; ch < 2; ++ch)
        {
            both.copy (ch, 0, open, ch, 0, open.frames());
            both.copy (ch, open.frames(), pedal, ch, 0, pedal.frames());
        }
        if (! writeWav (both, childOf (root, path + ".wav"), 2))
            return false;
        ++files;
        auto zones = json::Value::list();
        zones.add (0);
        zones.add (open.frames());
        auto entry = json::Value::object();
        entry.set ("file", path + ".wav");
        entry.set ("slices", zones);
        entries.add (entry);
        return true;
    };

    // Classic kit
    const auto kick = classicKick(), snare = classicSnare(), ghost = classicSnare (0.55f, 0.6f);
    const auto hatClosed = classicHat (45.0f), hatOpen = classicHat (380.0f), ride = classicRide(), tom = classicTom();
    bool ok = save (kick, "Classic/Drum Kick Classic", true, 2) && save (classicKick (1.0f), "Classic/Drum Kick Soft", true, 2)
              && save (snare, "Classic/Drum Snare Classic", true, 2) && save (ghost, "Classic/Drum Snare Ghost Classic", true, 2)
              && save (hatClosed, "Classic/Drum Hihat Closed Classic", true, 2) && save (hatOpen, "Classic/Drum Hihat Open Classic", true, 2)
              && save (ride, "Classic/Drum Ride Classic", true, 2) && save (tom, "Classic/Drum Tom Classic", true, 2)
              && savePair (hatOpen, classicPedalHat(), "Classic/Drum Hihat Open Pedal Classic");

    // Classic breaks (from the kit, before normalizing its parts)
    std::array<offline::Sound, 6> kit { trim (kick), trim (snare), trim (ghost), trim (hatClosed), trim (ride), trim (tom) };
    for (auto& k : kit)
        normalize (k, -6.0f);
    for (const auto& def : classicBreaks())
    {
        const std::string file = "Breaks/" + std::string (def.name);
        std::vector<double> onsets;
        ok = ok && save (renderClassicBreak (def, kit, allLanes, &onsets), file, false, 2);
        entries.add (breakEntry (file + ".wav", def.bpm, 2, 4, onsets));
    }

    // Jungle '94 kit and breaks (the Classic Jungle preset)
    {
        const auto jKick = jungleKick(), jSnare = jungleSnare(), jGhost = jungleSnare (0.5f);
        const auto jHat = classicHat (40.0f, 1.1f), jOpen = classicHat (300.0f, 1.1f), jRide = jungleRide();
        ok = ok && save (era94 (jKick), "Jungle94/Drum Kick Lo-Fi", true, 2) && save (era94 (jSnare), "Jungle94/Drum Snare Lo-Fi", true, 2)
             && save (era94 (jGhost), "Jungle94/Drum Snare Ghost Lo-Fi", true, 2) && save (era94 (jHat), "Jungle94/Drum Hihat Closed Lo-Fi", true, 2)
             && save (era94 (jOpen), "Jungle94/Drum Hihat Open Lo-Fi", true, 2) && save (era94 (jRide), "Jungle94/Drum Ride Lo-Fi", true, 2)
             && savePair (era94 (jOpen), era94 (classicPedalHat (1.1f)), "Jungle94/Drum Hihat Open Pedal Lo-Fi");

        std::array<offline::Sound, 6> jkit { trim (jKick), trim (jSnare), trim (jGhost), trim (jHat), trim (jRide), trim (jOpen) };
        for (auto& k : jkit)
            normalize (k, -6.0f);
        for (const auto& def : jungleBreaks())
        {
            const std::string file = "Breaks/" + std::string (def.name);
            std::vector<double> onsets;
            auto audio = era94 (renderClassicBreak (def, jkit, allLanes, &onsets));
            audio.resize ((int) std::lround (2 * 4 * 60.0 / jungleBpm * sr));   // exactly 2 bars at 166
            ok = ok && save (audio, file, false, 2);
            entries.add (breakEntry (file + ".wav", jungleBpm, 2, 4, onsetsAt (onsets, def.bpm, jungleBpm)));
        }
    }

    // Kits from the user's own samples (optional)
    int imported = 0;
    if (std::filesystem::is_directory (importDir))
    {
        const auto ac = acousticKit (importDir);
        const auto pu = pushyKit (importDir);
        if (! ac.ok || ! pu.ok)
            log << "(some imported samples are missing: " << jung::platform::utf8 (importDir) << ") ";
        if (ac.ok)
        {
            const char* types[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Hihat Open", "Ride", "Tom", "Rimshot" };
            for (size_t i = 0; i < ac.parts.size(); ++i)
            {
                ok = ok && save (ac.parts[i], std::string ("Acoustic/Drum ") + types[i] + " Acoustic", true, 2);
                if (i < 6)
                    ok = ok && save (era94 (ac.parts[i]), std::string ("Jungle94_Acoustic/Drum ") + types[i] + " Jungle", true, 2);
            }
            const auto pedal = loadImported (importDir, "Drum Hihat Pedal Acoustic (source).wav");
            if (pedal.frames() > 0)
            {
                ok = ok && savePair (ac.parts[4], pedal, "Acoustic/Drum Hihat Open Pedal Acoustic")
                        && savePair (era94 (ac.parts[4]), era94 (pedal), "Jungle94_Acoustic/Drum Hihat Open Pedal Jungle");
                imported += 2;
            }
            else
                log << "(the acoustic pedal hat is missing) ";
            imported += 14;
            std::array<offline::Sound, 6> k { trim (ac.parts[0]), trim (ac.parts[1]), trim (ac.parts[2]),
                                                        trim (ac.parts[3]), trim (ac.parts[5]), trim (ac.parts[4]) };
            for (auto& part : k)
                normalize (part, -6.0f);
            if (const auto cc = coolCatKit (importDir); cc.ok)   // 0.86.0
            {
                const char* names[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Ride" };
                for (size_t i = 0; i < cc.parts.size(); ++i)
                    ok = ok && save (cc.parts[i], std::string ("CoolCat/Drum ") + names[i] + " Cool", true, 2);
                imported += 5;
                std::array<offline::Sound, 6> ck { trim (cc.parts[0]), trim (cc.parts[1]), trim (cc.parts[2]),
                                                             trim (cc.parts[3]), trim (cc.parts[4]), trim (ac.parts[4]) };
                for (auto& part : ck)
                    normalize (part, -6.0f);
                for (const auto& def : coolCatBreaks())
                {
                    const std::string file = "Breaks/" + std::string (def.name);
                    std::vector<double> onsets;
                    auto audio = renderClassicBreak (def, ck, allLanes, &onsets);
                    ok = ok && save (audio, file, false, 2);
                    entries.add (breakEntry (file + ".wav", def.bpm, 2, 4, onsets));
                    ++imported;
                }
            }
            else
                log << "(the Cool Cat one-shots are missing) ";
            for (const auto& def : acousticBreaks())
            {
                const std::string file = "Breaks/" + std::string (def.name);
                std::vector<double> onsets;
                std::vector<int> kinds;
                auto audio = renderClassicBreak (def, k, allLanes, &onsets, &kinds);
                double bpm = def.bpm;
                if (def.bpm == jungleOriginalBpm)   // the '94 breaks (made at 138, sped up to 166)
                {
                    audio = era94 (audio);
                    bpm = jungleBpm;
                    audio.resize ((int) std::lround (2 * 4 * 60.0 / jungleBpm * sr));
                }
                if (std::string (def.name) == "Drum Break Jungle 6")
                {
                    // 0.108.0: its kick / snare / cymbal stems (the Jungle OG kits' fallback without the pack), cut at
                    // its own hits, at the full break's gain so they add up to it
                    std::vector<BreakHit> hits;
                    for (size_t i = 0; i < onsets.size(); ++i)
                        hits.push_back ({ (int) std::lround (onsets[i] * sr), kinds[i] });
                    std::vector<int> markerFrames;
                    const auto entry = breakEntry (file + ".wav", bpm, 2, 4, onsetsAt (onsets, def.bpm, bpm));
                    for (const auto& m : entry.get ("slices").items())
                        markerFrames.push_back (m.asInt());
                    const auto stems = splitBreakStems (audio, sr, hits, markerFrames);
                    const float pk = std::max (audio.peak (0, 0, audio.frames()), audio.peak (1, 0, audio.frames()));
                    const float gain = offline::gainFromDb (-1.0f) / std::max (1.0e-6f, pk);
                    const char* names[] { " Kick", " Snare", " Hats" };
                    for (int st = 0; st < 3; ++st)
                    {
                        ok = ok && save (stems[(size_t) st], file + names[st], false, 2, gain);
                        entries.add (breakEntry (file + names[st] + ".wav", bpm, 2, 4, onsetsAt (onsets, def.bpm, bpm)));
                        ++imported;
                    }
                }
                ok = ok && save (audio, file, false, 2);
                entries.add (breakEntry (file + ".wav", bpm, 2, 4, onsetsAt (onsets, def.bpm, bpm)));
                ++imported;
            }
        }
        if (pu.ok)
        {
            const char* types[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Hihat Open", "Ride", "Snare Roll" };
            for (size_t i = 0; i < pu.parts.size(); ++i)
                ok = ok && save (pushyTreat (pu.parts[i]), std::string ("Pushy/Drum ") + types[i] + " Funky", true, 2);
            imported += (int) pu.parts.size();
            const auto pedal = loadImported (importDir, "Drum Hihat Pedal Funky (source).wav");
            if (pedal.frames() > 0)
            {
                ok = ok && savePair (pushyTreat (pu.parts[4]), pushyTreat (pedal), "Pushy/Drum Hihat Open Pedal Funky");
                ++imported;
            }
            else
                log << "(the Pushy pedal hat is missing) ";
            std::array<offline::Sound, 6> k { trim (pu.parts[0]), trim (pu.parts[1]), trim (pu.parts[2]),
                                                        trim (pu.parts[3]), trim (pu.parts[5]), trim (pu.parts[4]) };
            for (auto& part : k)
                normalize (part, -6.0f);
            for (const auto& def : pushyBreaks())
            {
                const std::string file = "Breaks/" + std::string (def.name);
                const int length = (int) std::lround (2 * def.beatsPerBar * 60.0 / pushyBpm * sr);   // exactly 2 bars at 180
                std::vector<double> onsets;
                auto audio = pushyTreat (renderClassicBreak (def, k, allLanes, &onsets));
                audio.resize (length);
                ok = ok && save (audio, file, false, 2);
                entries.add (breakEntry (file + ".wav", pushyBpm, 2, def.beatsPerBar, onsetsAt (onsets, def.bpm, pushyBpm)));
                ++imported;

                // 0.16.0: the Pushy kit's break without its kick, snares and ghost notes (hats only).
                // The Pushy Grooves play those hits on the kit's own voices (1 kick, 2 snare, 5 ghost),
                // so each drum reaches its own output. Same gain as the full break, so the hats keep
                // their level.
                if (std::string (def.name) == "Drum Break Funky 1")
                {
                    const float pk = std::max (audio.peak (0, 0, length), audio.peak (1, 0, length));
                    const float gain = pk > 1.0e-6f ? offline::gainFromDb (-1.0f) / pk : 1.0f;
                    std::vector<double> hatOnsets;
                    auto hats = pushyTreat (renderClassicBreak (def, k, laneHats | laneRide, &hatOnsets));
                    hats.resize (length);
                    const std::string hatsFile = "Breaks/Drum Break Hihat Funky";
                    ok = ok && save (hats, hatsFile, false, 2, gain);
                    entries.add (breakEntry (hatsFile + ".wav", pushyBpm, 2, def.beatsPerBar, onsetsAt (hatOnsets, def.bpm, pushyBpm)));
                    ++imported;

                    // 0.81.0: the same, straight (the Pushy Groove is straight; the kit's ghosts and hats sat on the grid,
                    // 5-7 ms off the break's swung 16ths). Its own straight full break sets the gain.
                    auto straight = def;
                    straight.name = "Drum Break Funky 1 Straight";
                    straight.swing = 0.5f;
                    auto full = pushyTreat (renderClassicBreak (straight, k));
                    full.resize (length);
                    const float pk2 = std::max (full.peak (0, 0, length), full.peak (1, 0, length));
                    const float gain2 = pk2 > 1.0e-6f ? offline::gainFromDb (-1.0f) / pk2 : 1.0f;
                    std::vector<double> hatOnsets2;
                    auto hats2 = pushyTreat (renderClassicBreak (straight, k, laneHats | laneRide, &hatOnsets2));
                    hats2.resize (length);
                    const std::string hatsFile2 = "Breaks/Drum Break Hihat Funky 2";
                    ok = ok && save (hats2, hatsFile2, false, 2, gain2);
                    entries.add (breakEntry (hatsFile2 + ".wav", pushyBpm, 2, def.beatsPerBar, onsetsAt (hatOnsets2, def.bpm, pushyBpm)));
                    ++imported;

                    // 0.100.0: the same straight hats at Pushy II's 167 bpm (its Groove, from the owner's MIDI). Played slower
                    // before the same 150 -> 180 speed-up, so every hit keeps the Pushy kit's pitch and sound.
                    auto slow = straight;
                    slow.name = "Drum Break Funky 1 Straight 167";
                    slow.bpm = pushyOriginalBpm * pushy2Bpm / pushyBpm;
                    const int length3 = (int) std::lround (2 * def.beatsPerBar * 60.0 / pushy2Bpm * sr);
                    auto full3 = pushyTreat (renderClassicBreak (slow, k));
                    full3.resize (length3);
                    const float pk3 = std::max (full3.peak (0, 0, length3), full3.peak (1, 0, length3));
                    const float gain3 = pk3 > 1.0e-6f ? offline::gainFromDb (-1.0f) / pk3 : 1.0f;
                    std::vector<double> hatOnsets3;
                    auto hats3 = pushyTreat (renderClassicBreak (slow, k, laneHats | laneRide, &hatOnsets3));
                    hats3.resize (length3);
                    const std::string hatsFile3 = "Breaks/Drum Break Hihat Funky 3";
                    ok = ok && save (hats3, hatsFile3, false, 2, gain3);
                    entries.add (breakEntry (hatsFile3 + ".wav", pushy2Bpm, 2, def.beatsPerBar, onsetsAt (hatOnsets3, slow.bpm, pushy2Bpm)));
                    ++imported;
                }
            }
        }
    }

    // The Produce kit (0.53.0, Content/Imported "... Fusion (source)"): late-70s studio treatment.
    if (std::filesystem::is_directory (importDir))
    {
        const auto pr = produceKit (importDir);
        if (! pr.ok)
            log << "(some Produce samples are missing) ";
        else
        {
            const char* types[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Hihat Open", "Ride", "Tom", "Tom Floor" };
            for (size_t i = 0; i < 8; ++i)
                ok = ok && save (produceTreat (pr.parts[i]), std::string ("Produce/Drum ") + types[i] + " Fusion", true, 2);
            ok = ok && savePair (produceTreat (pr.parts[4]), produceTreat (pr.parts[8]), "Produce/Drum Hihat Open Pedal Fusion");
            imported += 9;
        }
    }

    // 1.2.0 (the owner: a smaller installer): no longer built, no preset played them: "Bass Fretless Flats C" (0.29.0, the
    // owner's two steady C notes) and "Bass Fretless Fusion" (0.53.0, the Freesound 5-string's open strings). Their sources
    // stay in Content/Imported; songs naming them load a replacement (SampleNames.h).

    // 0.55.0: the two funk kits (Big Apple, Tower of Shower) and their basses, from CC0 libraries (SOURCES.md).
    if (std::filesystem::is_directory (importDir))
    {
        struct Funk { const char* character; const char* folder; offline::Sound (*treat) (const offline::Sound&); };
        for (const Funk& fk : { Funk { "Bold", "BigApple", bigAppleTreat }, Funk { "Tight", "Tower", towerTreat },
                                Funk { "Sixties", "BrandNewBag", sixtiesTreat }, Funk { "Strut", "MeterMaid", strutTreat } })
        {
            const auto kit = funkKit (importDir, fk.character);
            if (! kit.ok)
            {
                log << "(some " << fk.folder << " samples are missing) ";
                continue;
            }
            const char* types[] { "Kick", "Snare", "Snare Ghost", "Hihat Closed", "Hihat Open", "Ride", "Tom", "Tom Floor" };
            for (size_t i = 0; i < 8; ++i)
                ok = ok && save (fk.treat (kit.parts[i]), std::string (fk.folder) + "/Drum " + types[i] + " " + fk.character, true, 2);
            ok = ok && savePair (fk.treat (kit.parts[4]), fk.treat (kit.parts[8]), std::string (fk.folder) + "/Drum Hihat Open Pedal " + fk.character);
            imported += 9;
            // 0.110.0 / 0.110.1: more kicks, "Drum Kick <character> 2", " 3"... (the Virtuosity kick rings at ~86 Hz like a
            // floor tom): Tower of Shower and Spector Funk play " 3" (Budz Funk Kick); " 2" (0.110.0, too tight) stays for songs.
            for (int kn = 2; kn <= 9; ++kn)
            {
                const auto src = std::string ("Drum Kick ") + fk.character + " " + std::to_string (kn) + " (source).wav";
                if (std::filesystem::is_regular_file (importDir / src))
                {
                    ok = ok && save (fk.treat (loadImported (importDir, src.c_str())),
                                     std::string (fk.folder) + "/Drum Kick " + fk.character + " " + std::to_string (kn), true, 2);
                    ++imported;
                }
            }
            // 0.66.0: the percussion on voice 8 (a tambourine on the backbeat, a second-line cowbell).
            for (const char* perc : { "Tambourine", "Cowbell" })
            {
                const auto src = std::string ("Drum ") + perc + " " + fk.character + " (source).wav";
                if (std::filesystem::is_regular_file (importDir / src))
                {
                    ok = ok && save (fk.treat (loadImported (importDir, src.c_str())),
                                     std::string (fk.folder) + "/Drum " + perc + " " + fk.character, true, 2);
                    ++imported;
                }
            }
        }
        auto saveFn = [&] (const offline::Sound& a, const std::string& path, bool trimTail, int channels)
            { return save (a, path, trimTail, channels); };
        // Big Apple: a 1958 Otto Rubner double bass with Spirocore strings, pizzicato (Karoryfer Meatbass), notes a minor
        // third apart, two takes each. Its low notes are dark (most energy under 200 Hz), so the EQ takes out the boom and
        // the mud and lifts the finger "twang" and the string's bite.
        const int upright = writeBassZones (importDir, "Bass Upright Jazz", { 27, 30, 33, 36, 39, 42, 45, 48, 51, 54 }, 2,
                                            BassEq { 38.0f, 230.0f, -4.5f, 1300.0f, 6.0f, 3500.0f, 3.0f }, "Bass/Bass Upright Jazz", entries, saveFn, log);
        // Tower of Shower (0.56.0, the user's pick after a comparison; 0.55.0 had a brighter Squier Jazz Bass): an Ibanez
        // BTB with old, dead d'Addario Chrome flatwounds, neck pickup, fingered (Karoryfer Swagbass, "f"): round and thumpy.
        // 1.2.0: no longer built (no preset played it since Tower of Shower moved to the P-Bass, 0.113.0); its source stays.
        // 0.67.0: the owner's own electric basses (recorded 2026-11-27, cut note by note into "BASS FENDER SAMPLES/Cut Notes", see
        // SOURCES.md): "<prefix> <note> <Short|Long> <take> (source).wav". Every take is a zone with its note as root, tagged
        // short (0) or long (1): a pattern note of a beat or more plays a long take, a shorter one a short take, which
        // keeps the player's own muted ending (the same mechanism as the fretless's plain / vibrato takes, 0.63.0).
        auto ownerBass = [&] (const char* prefix, const std::string& file)
        {
            static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            auto midiOf = [] (const std::string& n)
            {
                for (int pc = 11; pc >= 0; --pc)
                {
                    const std::string name (names[pc]);
                    if (n.rfind (name, 0) == 0 && n.size() > name.size()
                        && n.find_first_not_of ("0123456789", name.size()) == std::string::npos)
                        return 12 * (std::atoi (n.c_str() + name.size()) + 1) + pc;
                }
                return -1;
            };
            const int prefixWords = (int) text::split (prefix, ' ').size();
            std::vector<ZoneSource> takes;
            for (const auto& f : filesMatching (importDir, std::string (prefix) + " *(source).wav"))
            {
                const auto words = text::split (jung::platform::utf8 (f.stem()), ' ');
                if ((int) words.size() != prefixWords + 4 || midiOf (words[(size_t) prefixWords]) < 0)
                    continue;
                takes.push_back ({ jung::platform::utf8 (f.filename()), midiOf (words[(size_t) prefixWords]), words[(size_t) prefixWords + 1] == "Long" ? 1 : 0 });
            }
            std::sort (takes.begin(), takes.end(), [] (const ZoneSource& x, const ZoneSource& y)
                       { return std::tie (x.midi, x.articulation, x.file) < std::tie (y.midi, y.articulation, y.file); });
            const int zones = takes.empty() ? 0 : writeBassZonesFrom (importDir, takes, BassEq { 30.0f }, file, entries, saveFn, log);
            log << "(" << file << " " << zones << " zones) ";
            ok = ok && zones >= 0;
            imported += zones > 0;
        };
        ownerBass ("Bass Precision Fingers", "Bass/Bass Precision Fingers");   // Brand New Bag: a Precision, fingers (Jamerson)
        // 1.2.0: no longer built (in no kit): "Bass Jazz Fingers" (direct), "Bass Precision Thumb", "Bass Jazz AmpSim A String"
        // and "E String" (0.68.0, C only); their sources stay.
        // 0.69.0: the full range through the amp simulator (Meter Maid): the owner's multi-note recording (E1, G1, A#1, C2, D#2,
        // F#2, A2, B2) plus the A-string C2 takes and the C3; "Bass Jazz Fingers" (direct) got the same range from its own file.
        // (The A / E String files above have more words, so this prefix doesn't pick them up.)
        ownerBass ("Bass Jazz AmpSim", "Bass/Bass Jazz AmpSim");
        // 0.63.0: the owner's fretless as a multi-sample (Pushy, Acoustic). 0.83.0: from the owner's 2026-11-29 recording
        // (a 5-string fretless, fingers, E1..C4 in thirds, each note played short, long and with vibrato; cut into
        // "BASS FENDER SAMPLES/Cut Notes", see SOURCES.md): "Bass Fretless Flats Multi <note> <Short|Long|Vibrato> <take>".
        // One zone per take, its root the note, tagged 0 (short notes) or 1 (notes of a beat or more): Pushy's sample
        // holds with the vibrato takes (a note without one: its long plain takes), the Acoustic kit's "Steady" sample
        // with the long plain takes (a note without one: its vibrato take). Retuned to the exact note (YIN median).
        struct FretlessTake { std::string file; int midi; int kind; };   // 0 short, 1 long, 2 vibrato
        std::vector<FretlessTake> fretlessTakes;
        {
            static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            auto midiOf = [] (const std::string& n)
            {
                for (int pc = 11; pc >= 0; --pc)   // "C#2" before "C2"
                {
                    const std::string name (names[pc]);
                    if (n.rfind (name, 0) == 0 && n.size() > name.size()
                        && n.find_first_not_of ("0123456789", name.size()) == std::string::npos)
                        return 12 * (std::atoi (n.c_str() + name.size()) + 1) + pc;
                }
                return -1;
            };
            for (const auto& f : filesMatching (importDir, "Bass Fretless Flats Multi *(source).wav"))
            {
                const auto words = text::split (jung::platform::utf8 (f.stem()), ' ');
                // Bass Fretless Flats Multi <note> <Short|Long|Vibrato> <take> (source)   (0.91.0: "Flats")
                if (words.size() != 8 || midiOf (words[4]) < 0)
                    continue;
                const int kind = words[5] == "Vibrato" ? 2 : words[5] == "Long" ? 1 : 0;
                fretlessTakes.push_back ({ jung::platform::utf8 (f.filename()), midiOf (words[4]), kind });
            }
        }
        // the takes of one sample: short = 0, `heldKind` = 1, the other long kind = 1 only for a note without `heldKind`
        auto fretlessZones = [&] (int heldKind)
        {
            std::vector<ZoneSource> out;
            for (const auto& t : fretlessTakes)
            {
                if (t.kind != 0 && t.kind != heldKind
                    && std::any_of (fretlessTakes.begin(), fretlessTakes.end(),
                                    [&] (const FretlessTake& o) { return o.midi == t.midi && o.kind == heldKind; }))
                    continue;
                out.push_back ({ t.file, t.midi, t.kind == 0 ? 0 : 1 });
            }
            std::sort (out.begin(), out.end(), [] (const ZoneSource& x, const ZoneSource& y)
                       { return std::tie (x.midi, x.articulation, x.file) < std::tie (y.midi, y.articulation, y.file); });
            return out;
        };
        // 1.2.0: "Bass Fretless Flats Multi" (the vibrato-held version, fretlessZones (2)) is no longer built: no kit played it.
        const auto fretless = fretlessZones (1);
        // 0.72.0: the Acoustic kit (Amen Jungle (Acoustic Kit), Jazzstep) holds with steady takes (the user: the Amen
        // Groove's held subs with a wide vibrato sounded like two notes).
        if (! fretless.empty())
        {
            const int steady = writeBassZonesFrom (importDir, fretless, BassEq { 30.0f }, "Bass/Bass Fretless Flats Multi Steady", entries, saveFn, log);
            log << "(fretless multi steady " << steady << " zones) ";
            ok = ok && steady >= 0;
        }
        // 0.90.0: Pushy's fretless from the owner's "Fretless 5 Flats Extra"; 0.92.0: Produce's Fodera. 0.93.0: each is the
        // zone file the owner's Sample Cutter writes through SampleCore ("<prefix> Multi (source).wav / .json", zone scheme 2;
        // slides, rises and falls already whole, every take tuned and levelled), read with samplecore::readZoneFile,
        // resampled to the library's rate, and written with its kinds, chord notes and held tags.
        // 1.2.0 (the owner: a smaller installer): takes no factory Groove can reach are left out (`leave`: their kind, root,
        // whether their note has a vibrato take, a chord's interval). The kept takes are copied sample for sample from the
        // resampled file and saved at the whole file's normalisation gain, so every kept take plays exactly as before.
        struct Leave { bool longBesideVibrato = false; bool chordsButFifths = false; std::vector<int> kinds; };
        const auto zonePair = [&] (const std::string& prefix, const std::string& outName, const Leave& leave = {}) -> int
        {
            samplecore::ZoneFile zf;
            std::string err;
            if (! samplecore::readZoneFile (childOf (importDir, prefix + " Multi (source).json"), zf, err)
                || zf.zones.zones() == 0 || zf.zones.channels.empty())
            {
                log << "(" << prefix << ": " << err << ") ";
                return 0;
            }
            const auto& zs = zf.zones;
            offline::Sound src (2, zs.frames());
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto& from = zs.channels[(size_t) std::min (ch, (int) zs.channels.size() - 1)];
                std::copy (from.begin(), from.begin() + zs.frames(), src.write (ch));
            }
            const double ratio = zs.rate / sr;
            const bool resample = std::abs (zs.rate - sr) > 1.0;
            auto all = resample ? speedUp (src, ratio) : src;
            std::vector<int> at ((size_t) zs.zones() + 1, all.frames());   // each take's frames in `all`
            for (int z = 0; z < zs.zones(); ++z)
                at[(size_t) z] = resample ? (int) std::lround (zs.slices[(size_t) z] / ratio) : zs.slices[(size_t) z];
            auto leaves = [&] (int z)
            {
                const int k = zs.kinds[(size_t) z], root = zs.roots[(size_t) z];
                if (std::find (leave.kinds.begin(), leave.kinds.end(), k) != leave.kinds.end())
                    return true;
                if (leave.chordsButFifths && k == zonekind::chord)
                {
                    const auto& cn = zs.chordNotes[(size_t) z];
                    return ! (cn.size() == 2 && cn[1] - cn[0] == 7);
                }
                if (leave.longBesideVibrato && k == zonekind::longNote)
                    for (int o = 0; o < zs.zones(); ++o)
                        if (zs.kinds[(size_t) o] == zonekind::vibrato && zs.roots[(size_t) o] == root)
                            return true;
                return false;
            };
            std::vector<int> kept;
            for (int z = 0; z < zs.zones(); ++z)
                if (! leaves (z))
                    kept.push_back (z);
            float gain = 0.0f;   // 0 = normalise as before
            if ((int) kept.size() < zs.zones())
            {
                const float pk = std::max (all.peak (0, 0, all.frames()), all.peak (1, 0, all.frames()));
                gain = offline::gainFromDb (-1.0f) / pk;
                int total = 0;
                for (int z : kept)
                    total += at[(size_t) z + 1] - at[(size_t) z];
                offline::Sound part (2, total);
                int to = 0;
                for (int z : kept)
                {
                    const int n = at[(size_t) z + 1] - at[(size_t) z];
                    for (int ch = 0; ch < 2; ++ch)
                        part.copy (ch, to, all, ch, at[(size_t) z], n);
                    to += n;
                }
                log << "(" << outName << ": " << zs.zones() - (int) kept.size() << " takes no Groove reaches left out) ";
                all = std::move (part);
            }
            auto starts = json::Value::list(), rootList = json::Value::list(), kindList = json::Value::list(), chordList = json::Value::list(), tags = json::Value::list();
            std::vector<int> rootInts, kindInts;
            int to = 0;
            for (int z : kept)
            {
                starts.add (to);
                to += at[(size_t) z + 1] - at[(size_t) z];
                const int k = zs.kinds[(size_t) z];
                rootList.add (zs.roots[(size_t) z]);
                kindList.add (std::string (zonekind::nameOf (k)));
                auto cn = json::Value::list();
                for (int n : zs.chordNotes[(size_t) z])
                    cn.add (n);
                chordList.add (cn);
                rootInts.push_back (zs.roots[(size_t) z]);
                kindInts.push_back (k);
            }
            const int held = zf.held == samplecore::HeldChoice::longPlainOnly ? zonekind::heldPlain : zonekind::heldVibrato;
            for (int t : zonekind::heldTags (rootInts, kindInts, held))
                tags.add (t);
            if (! save (all, "Bass/" + outName, false, 1, gain))
            {
                ok = false;
                return 0;
            }
            auto entry = json::Value::object();
            entry.set ("file", "Bass/" + outName + ".wav");
            entry.set ("slices", starts);
            entry.set ("roots", rootList);
            entry.set ("articulations", tags);
            entry.set ("zoneScheme", 2);
            entry.set ("kinds", kindList);
            entry.set ("chordNotes", chordList);
            entry.set ("heldChoice", held == zonekind::heldPlain ? "plain" : "vibrato");
            entries.add (entry);
            ++imported;
            return (int) kept.size();
        };
        // 1.2.0: the takes no factory Groove reaches (measured over every pattern, meter, layer, key and pressure): plain long
        // takes of a note that has a vibrato take (held notes play the vibrato take, short ones a short take), double stops
        // other than fifths (every Groove's `5`), and kinds no Groove asks for (Flats Push's harmonics stay: its Groove plays them).
        const int extra = zonePair ("Bass Fretless Flats Extra", "Bass Fretless Flats Extra", { true, true, { zonekind::rise } });
        log << "(fretless extra " << extra << " zones) ";
        // 1.2.0: the Fodera's neck recording ("Bass Fretless Fodera", 0.92.0) is no longer built: no preset played it.
        const int bridge = zonePair ("Bass Fretless Fodera Bridge", "Bass Fretless Fodera Bridge",
                                    { true, true, { zonekind::harmonic, zonekind::rise, zonekind::fall } });   // 0.95.0: Produce's
        log << "(fretless fodera bridge " << bridge << " zones) ";
        const int spector = zonePair ("Bass Spector", "Bass Spector", { false, false, { zonekind::harmonic } });   // 1.2.0: its harmonic (short notes play its long takes: no short ones)   // 0.105.0: the owner's Spector (Jung's import)
        log << "(spector " << spector << " zones) ";
        ok = ok && upright >= 0;
        log << "(upright " << upright << " zones) ";
        imported += upright > 0;
    }

    // M10 synth one-shots
    for (const auto& shot : synthOneShots())
    {
        auto audio = synthHit (shot.settings);
        ok = ok && save (audio, shot.file, true, 1);
    }

    // M10 pattern breaks (synth kit)
    for (const auto& b : patternBreaks())
    {
        RenderTransport head;
        head.bpm = b.bpm;
        Renderer p;
        setGlobal (p, id::varAmount, 0.0f);
        for (int v = 0; v < numVoices; ++v)
            setVoice (p, v, id::mode, 0.0f);   // the synth kit, as in 0.1.0
        if (! p.engine.selectFactoryGroove (b.groove))
            return -1;
        const double barSeconds = 4.0 * 60.0 / b.bpm, length = 2 * barSeconds;
        auto audio = render (p, { { 0.0, 72 + b.pattern - JungEngine::firstTestNote, 1.0f } }, length + barSeconds, &head);   // C4 = pattern 1 (0.29.0)
        audio.resize ((int) std::lround (length * sr));
        const int fade = (int) (0.003 * sr);
        for (int ch = 0; ch < 2; ++ch)
            audio.fade (ch, audio.frames() - fade, fade, 1.0f, 0.0f);
        ok = ok && save (audio, b.file, false, 2);
        entries.add (breakEntry (std::string (b.file) + ".wav", b.bpm, 2));
    }
    if (! ok)
        return -1;

    auto doc = json::Value::object();
    doc.set ("version", 1);
    doc.set ("note", "Jung factory library " JUNG_VERSION ". Generated with Jung's own engine; Acoustic, Jungle94_Acoustic, Pushy, their breaks and the Bass folder's fretless, Precision, Jazz, Fodera and Spector basses are made from the owner's own samples, cleared for distribution; BigApple, Tower and Bass/Bass Upright Jazz from CC0 libraries by Karoryfer Samples and Versilian Studios.");
    doc.set ("samples", entries);
    {
        std::string error;
        if (! samplecore::writeText (root / "library.json", json::toText (doc, 15), error))
            return -1;
    }
    log << files << " samples (8 Classic, 6 Jungle94, " << (int) jungleBreaks().size() << " jungle breaks, " << (int) classicBreaks().size() << " classic breaks, "
        << (int) synthOneShots().size() << " synth one-shots, " << (int) patternBreaks().size() << " pattern breaks, "
        << imported << " from the imported samples)";
    return files;
}

float factoryBreakSwing (const std::string& nameOrId)
{
    const auto slash = nameOrId.rfind ('/');
    const auto name = slash == std::string::npos ? nameOrId : nameOrId.substr (slash + 1);
    if (name == "Drum Break Hihat Funky")
        return 0.53f;   // made from Drum Break Funky 1
    if (name == "Drum Break Hihat Funky 2" || name == "Drum Break Hihat Funky 3")   // 0.100.0: 3 = at 167 bpm
        return 0.5f;
    for (const auto* list : { &classicBreaks(), &jungleBreaks(), &acousticBreaks(), &pushyBreaks(), &coolCatBreaks() })
        for (const auto& def : *list)
            if (name == def.name)
                return def.swing;
    return -1.0f;
}
// 0.107.0: the Jungle OG pack (see FactoryLibrary.h). Measured from the downloads (onset grid fits): Amen 137.92 bpm (4
// bars from 0.880 s: 0.108.0 found the file's first half bar is the band, 0.107.0 had cut from 0), Think 112.0 (the first of
// the file's five one-bar takes), Apache 114.77 (4 bars after 70 ms of silence), Hot Pants 113.55 (2 bars), Sesame Street
// 121.51 (1 bar, from 9 ms in); Apache, Hot Pants and Sesame corrected by their hits' drift against the 8ths after a first
// cut. Each is pitched up to its Groove's tempo (+3.1 to +6.2 semitones, the classic sped-up break). Funky Mule (0.107.0)
// is gone: a loose intro (straight 16ths at 134.7 bpm fit within 13 ms, a shuffle no better) with no findable bars.
std::array<offline::Sound, 3> splitBreakStems (const offline::Sound& loop, double sampleRate,
                                                         std::vector<BreakHit> hits, const std::vector<int>& markers)
{
    const int n = loop.frames(), chans = loop.channels();
    std::array<offline::Sound, 3> stems;
    for (auto& s : stems)
    {
        s.reset (chans, n);
    }
    if (n == 0)
        return stems;
    std::sort (hits.begin(), hits.end(), [] (const BreakHit& a, const BreakHit& b) { return a.frame < b.frame; });
    // zero-phase filtering (two biquads forwards, then backwards)
    const int pad = std::min (n, (int) (0.5 * sampleRate));
    auto zeroPhase = [&] (const float* x, const offline::BiquadShape& c)
    {
        std::vector<float> ext ((size_t) (n + 2 * pad));
        // padded with silence (the files fade in and out): a wrapped loop let the next downbeat's low end leak into
        // every stem's last frames (they cancelled in the sum, but each stem should end in silence)
        std::copy (x, x + n, ext.begin() + pad);
        for (int pass = 0; pass < 2; ++pass)
        {
            offline::Biquad a (c), b (c);
            a.process (ext.data(), (int) ext.size());
            b.process (ext.data(), (int) ext.size());
            std::reverse (ext.begin(), ext.end());
        }
        return std::vector<float> (ext.begin() + pad, ext.begin() + pad + n);
    };
    // per frame: the stem the mid band and the high band go to (crossfaded), from the hits
    std::vector<float> midTo[3], hiTo[3];
    for (int s = 0; s < 3; ++s)
    {
        midTo[s].assign ((size_t) n, 0.0f);
        hiTo[s].assign ((size_t) n, 0.0f);
    }
    if (hits.empty())
        hits.push_back ({ 0, 2 });
    // the class of each stretch; a cymbal-only hit keeps the mid band of the drum before it (wrapping around the loop)
    std::vector<int> midKind (hits.size()), hiKind (hits.size());
    int lastDrum = 0;
    for (const auto& h : hits)
        if (h.kind < 2)
            lastDrum = h.kind;
    for (size_t i = 0; i < hits.size(); ++i)
    {
        if (hits[i].kind < 2)
            lastDrum = hits[i].kind;
        midKind[i] = lastDrum;
        hiKind[i] = hits[i].kind == 1 ? 1 : 2;
    }
    const int fade = std::max (1, (int) (0.0015 * sampleRate)), early = (int) (0.001 * sampleRate);
    // each seam: a fade of 1.5 ms ending 1 ms before its hit (the attack is wholly in the new stretch); for a hit just after
    // a slice marker the seam starts at the marker and ends by the hit (0.25-1.5 ms), so a slice ends with its own sound
    std::vector<int> seamAt (hits.size()), seamLen (hits.size());
    for (size_t i = 0; i < hits.size(); ++i)
    {
        seamAt[i] = hits[i].frame - early - fade;
        seamLen[i] = fade;
        for (const int m : markers)
            if (m > 0 && m <= hits[i].frame + (int) (0.0002 * sampleRate) && m >= hits[i].frame - (int) (0.008 * sampleRate))
            {
                seamAt[i] = m;
                seamLen[i] = std::clamp (hits[i].frame - m, (int) (0.00025 * sampleRate), fade);
            }
    }
    auto seamStart = [&] (size_t i) { return seamAt[i]; };
    for (int f = 0; f < n; ++f)
    {
        int cur = -1;   // the last hit whose seam has started; before the first, the loop's last stretch goes on
        for (size_t i = 0; i < hits.size(); ++i)
            if (f >= seamStart (i))
                cur = (int) i;
        const int last = (int) hits.size() - 1;
        int a = cur < 0 ? last : cur, b = a;
        float wa = 1.0f;
        if (cur >= 0 && f < seamStart ((size_t) cur) + seamLen[(size_t) cur])
        {
            b = (cur + last) % (int) hits.size();
            wa = 0.5f - 0.5f * std::cos (piF * (float) (f - seamStart ((size_t) cur)) / (float) seamLen[(size_t) cur]);
        }
        const float wb = 1.0f - wa;
        midTo[midKind[(size_t) a]][(size_t) f] += wa;
        midTo[midKind[(size_t) b]][(size_t) f] += wb;
        hiTo[hiKind[(size_t) a]][(size_t) f] += wa;
        hiTo[hiKind[(size_t) b]][(size_t) f] += wb;
    }
    const auto lowC = offline::BiquadShape::lowPass (sampleRate, 100.0);
    const auto highC = offline::BiquadShape::highPass (sampleRate, 5000.0);
    for (int ch = 0; ch < chans; ++ch)
    {
        const float* x = loop.read (ch);
        const auto low = zeroPhase (x, lowC);
        std::vector<float> rest ((size_t) n);
        for (int i = 0; i < n; ++i)
            rest[(size_t) i] = x[i] - low[(size_t) i];
        const auto high = zeroPhase (rest.data(), highC);
        for (int i = 0; i < n; ++i)
        {
            const float mid = rest[(size_t) i] - high[(size_t) i];
            for (int s = 0; s < 3; ++s)
                stems[(size_t) s].set (ch, i, (s == 0 ? low[(size_t) i] : 0.0f) + mid * midTo[s][(size_t) i] + high[(size_t) i] * hiTo[s][(size_t) i]);
        }
    }
    return stems;
}

// The hits of each pack break (0.108.0), measured on the pack's own audio (onsets, clustered by spectrum, checked by eye
// on a spectrogram): "<K|S|C><16ths from the downbeat>".
#include "JungleOGHits.inc"

const std::vector<JungleOGBreak>& jungleOGBreaks()
{
    static const std::vector<JungleOGBreak> list {
        // 0.108.0: the Amen's first half bar is the band (the drums start at 0.880 s, 137.92 bpm fitted over the drums,
        // its first kick 20 ms early: 25 ms kept before). Funky Mule removed (a loose intro whose bars can't be found).
        { "amen_brother.wav",      "Drum Break Amen OG",          0.880,  137.92, 4, 165.0, 0.025, "Ride", AMEN_HITS },
        { "think--all5.wav",       "Drum Break Think OG",         0.0,    112.0,  1, 160.0, 0.0,   "Hats", THINK_HITS },
        { "apache.wav",            "Drum Break Apache OG",        0.0702, 114.77, 4, 155.0, 0.0,   "Hats", APACHE_HITS },
        { "hot_pants.wav",         "Drum Break Hot Pants OG",     0.0,    113.55, 2, 156.0, 0.0,   "Hats", HOTPANTS_HITS },
        { "sesame_street.wav",     "Drum Break Sesame Street OG", 0.009,  121.51, 1, 160.0, 0.0,   "Hats", SESAME_HITS },
    };
    return list;
}

int writeJungleOGPack (const std::filesystem::path& originals, const std::filesystem::path& outRoot, Log& log)
{
    const auto dir = outRoot / "JungleOG";
    std::error_code ec;
    std::filesystem::remove_all (dir, ec);
    if (! std::filesystem::create_directories (dir, ec) && ! std::filesystem::is_directory (dir))
        return -1;
    std::vector<json::Value> entries;
    int written = 0;
    for (const auto& br : jungleOGBreaks())
    {
        samplecore::Audio file;
        std::string readError;
        if (! samplecore::loadAudio (originals / br.file, file, readError))
        {
            log << "(" << br.file << " missing) ";
            return -1;
        }
        offline::Sound in (file.numChannels(), file.frames());
        for (int ch = 0; ch < file.numChannels(); ++ch)
            std::copy (file.channels[(size_t) ch].begin(), file.channels[(size_t) ch].end(), in.write (ch));
        const double fileRate = file.rate;
        // mono, the loop only (start .. start + bars), at the file's rate
        const int first = (int) std::lround ((br.start - br.lead) * fileRate);
        const double loopSeconds = br.bars * 240.0 / br.originalBpm + br.lead;
        const int loopFrames = (int) std::lround (loopSeconds * fileRate);
        offline::Sound mono (1, loopFrames + 4);
        mono.silence();
        for (int i = 0; i < loopFrames + 4; ++i)
        {
            float v = 0.0f;
            const int k = first + i;
            if (k < in.frames())
                for (int ch = 0; ch < in.channels(); ++ch)
                    v += in.at (ch, k) / (float) in.channels();
            mono.set (0, i, v);
        }
        // pitched up to the target tempo at the library's rate: the speed ratio, plus the rate change
        const double ratio = (br.bpm / br.originalBpm) * (fileRate / sr);
        {   // anti-aliasing: what lands above the new Nyquist is filtered out first (4th order, at 0.45 of the new rate)
            const auto c = offline::BiquadShape::lowPass (fileRate, std::min (0.45 * fileRate, 0.45 * sr / (br.bpm / br.originalBpm)));
            offline::Biquad a (c), b (c);
            a.process (mono.write (0), mono.frames());
            b.process (mono.write (0), mono.frames());
        }
        auto fast = speedUp (mono, ratio);
        const double speed = br.bpm / br.originalBpm;
        const int leadFrames = (int) std::lround (br.lead / speed * sr);
        const int outFrames = leadFrames + (int) std::lround (br.bars * 240.0 / br.bpm * sr);
        offline::Sound out (1, outFrames);
        out.silence();
        out.copy (0, 0, fast, 0, 0, std::min (outFrames, fast.frames()));
        // a 2 ms fade at the loop's end (it may cut a ringing hit), then -1 dBFS
        const int fade = (int) (0.002 * sr);
        for (int i = 0; i < fade; ++i)
            out.set (0, outFrames - 1 - i, out.at (0, outFrames - 1 - i) * (float) i / (float) fade);
        const float peak = out.peak (0, 0, outFrames);
        if (peak > 0.0f)
            out.gain (offline::gainFromDb (-1.0f) / peak);
        // 8th-note markers, each moved to 0.5 ms before a hit that starts up to 8 ms before it (a human drummer's early
        // hit would otherwise open the previous slice's end: a click, 0.82.0)
        const double eighth = 30.0 / br.bpm * sr;
        const int frame = (int) (0.001 * sr);
        auto energy = [&] (int at) { double e = 0; for (int i = std::max (0, at); i < std::min (outFrames, at + frame); ++i) e += out.at (0, i) * out.at (0, i); return e / frame; };
        // 0.108.0: the measured hits (for the stems), parsed first: a marker also moves to 0.5 ms before a hit up to 8 ms
        // before it (or 2 ms after), so no slice of a stem ends with the start of an attack
        const double sixteenth = 15.0 / br.bpm * sr;
        std::vector<BreakHit> hits;
        for (const auto& token : text::split (br.hits, ' '))
        {
            if (token.size() < 2)
                continue;
            const int kind = token[0] == 'K' ? 0 : token[0] == 'S' ? 1 : 2;
            hits.push_back ({ leadFrames + (int) std::lround (std::strtod (token.c_str() + 1, nullptr) * sixteenth), kind });
        }
        std::vector<int> slices;
        std::vector<int> markerFrames;
        int previous = -1;
        for (int k = 0; k < br.bars * 8; ++k)
        {
            int m = leadFrames + (int) std::lround (k * eighth);
            const int grid = m;
            int onset = -1;
            double bestJump = 3.0;
            for (int at = m - 8 * frame; at <= m + frame; at += frame / 2)
            {
                if (at <= previous + 4 * frame || at < frame)
                    continue;
                const double before = energy (at - 2 * frame) + 1.0e-9, after = energy (at);
                if (after / before > bestJump && after > 1.0e-4)
                {
                    bestJump = after / before;
                    onset = at;
                }
            }
            if (onset >= 0 && onset < m)
                m = std::max (previous + 1, onset - frame / 2);
            for (const auto& h : hits)
                if (h.frame >= grid - 8 * frame && h.frame <= grid + 2 * frame)
                    m = std::max (previous + 1, std::min (m, h.frame - frame / 2));
            {   // then the quietest moment (0.5 ms windows) in the 4 ms before: a slice ends before whatever comes next
                const int w = frame / 2;
                double best = 1.0e30;
                int at = m;
                for (int c = m; c >= std::max (previous + 2 * frame, m - 4 * frame); c -= frame / 8)
                {
                    double e = 0;
                    for (int i = std::max (0, c - w / 2); i < std::min (outFrames, c + w / 2); ++i)
                        e += out.at (0, i) * out.at (0, i);
                    if (e < best * 0.999)
                    {
                        best = e;
                        at = c;
                    }
                }
                m = at;
            }
            if (k == 0)
                m = 0;
            slices.push_back (m);
            markerFrames.push_back (m);
            previous = m;
        }
        auto writeOne = [&] (const offline::Sound& audio, const std::string& name)
        {
            const auto file = dir / (name + ".wav");
            std::error_code removeError;
            std::filesystem::remove (file, removeError);
            std::string writeError;
            if (! samplecore::writeWav (file, { std::vector<float> (audio.read (0), audio.read (0) + outFrames) }, sr, 24, false, writeError))
                return false;
            auto entry = json::Value::object();
            entry.set ("file", "JungleOG/" + name + ".wav");
            entry.set ("bpm", br.bpm);
            entry.set ("bars", br.bars);
            auto list = json::Value::list();
            for (const int m : slices)
                list.add (m);
            entry.set ("slices", list);
            entries.push_back (entry);
            return true;
        };
        if (! writeOne (out, br.name))
            return -1;
        // 0.108.0: the kick / snare / cymbal stems (Multi-Output), cut at the measured hits; they add up to the break
        if (! hits.empty())
        {
            auto stems = splitBreakStems (out, sr, hits, markerFrames);
            {   // each marker again, at the quietest moment in the 4 ms before it across the three stems (each against its
                // own level: a cymbal attack hidden under a kick's tail in the mix stands out in the cymbal stem), then the
                // stems cut again at the final markers
                double mean[3] {};
                for (int st = 0; st < 3; ++st)
                {
                    for (int i = 0; i < outFrames; ++i)
                        mean[st] += (double) stems[(size_t) st].at (0, i) * stems[(size_t) st].at (0, i);
                    mean[st] = mean[st] / outFrames + 1.0e-12;
                }
                const int w = frame / 2;
                for (size_t k = 1; k < markerFrames.size(); ++k)
                {
                    const int m = markerFrames[k], lowest = std::max (markerFrames[k - 1] + 2 * frame, m - 4 * frame);
                    double best = 1.0e30;
                    int at = m;
                    for (int c = m; c >= lowest; c -= frame / 8)
                    {
                        double score = 0;
                        for (int st = 0; st < 3; ++st)
                        {
                            double e = 0;
                            for (int i = std::max (0, c - w / 2); i < std::min (outFrames, c + w / 2); ++i)
                                e += (double) stems[(size_t) st].at (0, i) * stems[(size_t) st].at (0, i);
                            score += e / w / mean[st];
                        }
                        if (score < best * 0.999)
                        {
                            best = score;
                            at = c;
                        }
                    }
                    markerFrames[k] = at;
                    slices[k] = at;
                }
                // the full break was written with the first markers: write it again with the final ones
                entries.pop_back();
                if (! writeOne (out, br.name))
                    return -1;
                stems = splitBreakStems (out, sr, hits, markerFrames);
            }
            const char* suffix[] { " Kick", " Snare", nullptr };
            for (int s = 0; s < 3; ++s)
                if (! writeOne (stems[(size_t) s], std::string (br.name) + (s < 2 ? std::string (suffix[s]) : " " + std::string (br.cymbal))))
                    return -1;
            written += 3;
        }
        log << "(" << br.name << ": " << text::fixed (br.originalBpm, 2) << " -> " << numberText (br.bpm) << " bpm, "
            << text::fixed (12.0 * std::log2 (br.bpm / br.originalBpm), 1) << " st) ";
        ++written;
    }
    auto root = json::Value::object();
    root.set ("note", "Jung Jungle OG pack: classic breaks from junglebreaks.co.uk (commercial recordings), "
                      "pitched up to jungle tempo, 8th-note markers. Not part of Jung's factory library.");
    auto list = json::Value::list();
    for (auto& e : entries)
        list.add (e);
    root.set ("samples", list);
    std::string writeError;
    if (! samplecore::writeText (outRoot / "library-jungle-og.json", json::toText (root, 15), writeError))
        return -1;
    return written + 1;
}
} // namespace jung
