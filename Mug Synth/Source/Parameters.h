// All plugin parameters in one place.
//
// The host sees these (automation, presets). Each has a stable string ID: never rename an ID
// once people have saved songs, or their settings stop loading.
//
// `Settings` is a plain snapshot of every value, read once per audio block. The voices use it
// so they never touch the host-facing parameter objects in the inner sample loop.

#pragma once

#include <functional>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Scales.h"

namespace mug
{
namespace id
{
    // Controllers / modulation
    inline constexpr const char* glide     = "glide";
    inline constexpr const char* lfoRate   = "lfoRate";
    inline constexpr const char* lfoShape  = "lfoShape";
    inline constexpr const char* lfoPitch  = "lfoPitch";
    inline constexpr const char* lfoFilter = "lfoFilter";
    inline constexpr const char* lfoAmp    = "lfoAmp";

    // Oscillator bank
    inline constexpr const char* osc1Range = "osc1Range";
    inline constexpr const char* osc2Range = "osc2Range";
    inline constexpr const char* osc3Range = "osc3Range";
    inline constexpr const char* osc1Wave  = "osc1Wave";
    inline constexpr const char* osc2Wave  = "osc2Wave";
    inline constexpr const char* osc3Wave  = "osc3Wave";
    inline constexpr const char* osc2Detune = "osc2Detune";
    inline constexpr const char* osc3Detune = "osc3Detune";

    // Mixer
    inline constexpr const char* mixOsc1  = "mixOsc1";
    inline constexpr const char* mixOsc2  = "mixOsc2";
    inline constexpr const char* mixOsc3  = "mixOsc3";
    inline constexpr const char* mixNoise = "mixNoise";
    inline constexpr const char* drive    = "drive";

    // Modifiers: filter + contours
    inline constexpr const char* cutoff   = "cutoff";
    inline constexpr const char* emphasis = "emphasis";
    inline constexpr const char* contour  = "contour";
    inline constexpr const char* keyTrack = "keyTrack";
    inline constexpr const char* fAttack  = "fAttack";
    inline constexpr const char* fDecay   = "fDecay";
    inline constexpr const char* fSustain = "fSustain";
    inline constexpr const char* fRelease = "fRelease";
    inline constexpr const char* aAttack  = "aAttack";
    inline constexpr const char* aDecay   = "aDecay";
    inline constexpr const char* aSustain = "aSustain";
    inline constexpr const char* aRelease = "aRelease";

    // Output
    inline constexpr const char* volume = "volume";

    // Stereo field
    inline constexpr const char* stLink      = "stLink";
    inline constexpr const char* stFreePhase = "stFreePhase";
    inline constexpr const char* stDetune    = "stDetune";
    inline constexpr const char* stFilter    = "stFilter";
    inline constexpr const char* stLfoPhase  = "stLfoPhase";
    inline constexpr const char* stEnv       = "stEnv";
    inline constexpr const char* stDrift     = "stDrift";
    inline constexpr const char* stPing      = "stPing";
    inline constexpr const char* stWidth     = "stWidth";
    inline constexpr const char* chorus      = "chorus";
    inline constexpr const char* dlyTime     = "dlyTime";
    inline constexpr const char* dlyFeedback = "dlyFeedback";
    inline constexpr const char* dlyMix      = "dlyMix";

    // Aftertouch (key pressure) amounts
    inline constexpr const char* atFilter  = "atFilter";
    inline constexpr const char* atVibrato = "atVibrato";
    inline constexpr const char* atAmp     = "atAmp";
    inline constexpr const char* atDrive   = "atDrive";
    inline constexpr const char* atSpread  = "atSpread";

    // Velocity (how hard a key is struck) amounts
    inline constexpr const char* velAmp       = "velAmp";
    inline constexpr const char* velFilterEnv = "velFilterEnv";
    inline constexpr const char* velAttack    = "velAttack";

    // Added in 0.5.0 for drums / percussion
    inline constexpr const char* pitchEnv = "pitchEnv";   // filter contour -> oscillator pitch
    inline constexpr const char* hpCutoff = "hpCutoff";   // post-ladder high-pass

    // Added in 0.11.0 for CS-80-style sounds. Their defaults reproduce the earlier sound exactly.
    inline constexpr const char* fSlope    = "fSlope";    // 0 = 24 dB Ladder ladder, 1 = 12 dB bright, 2 = 24 dB Vintage ladder (0.34.0)
    inline constexpr const char* lfoPw     = "lfoPw";     // LFO -> pulse width (PWM)
    inline constexpr const char* atPitch   = "atPitch";   // key pressure -> pitch bend
    inline constexpr const char* bendRange = "bendRange"; // pitch wheel range, semitones

    // Added in 0.12.0: each oscillator is a stack ("cloud") of 1-4 mini-oscillators.
    // Defaults (1, 0, 0) are exactly the single oscillator of earlier versions.
    inline constexpr const char* osc1Stack  = "osc1Stack";   // 1..4 mini-oscillators
    inline constexpr const char* osc2Stack  = "osc2Stack";
    inline constexpr const char* osc3Stack  = "osc3Stack";
    inline constexpr const char* osc1Spread = "osc1Spread";  // detune spread across the stack, cents
    inline constexpr const char* osc2Spread = "osc2Spread";
    inline constexpr const char* osc3Spread = "osc3Spread";
    inline constexpr const char* osc1Phase  = "osc1Phase";   // start-phase spread across the stack
    inline constexpr const char* osc2Phase  = "osc2Phase";
    inline constexpr const char* osc3Phase  = "osc3Phase";
    // 0.37.0: stereo stacks: how far the stack's copies spread from left to right (0 = centred, as before)
    inline constexpr const char* osc1Stereo = "osc1Stereo";
    inline constexpr const char* osc2Stereo = "osc2Stereo";
    inline constexpr const char* osc3Stereo = "osc3Stereo";
    // 1.4.11: MORPH reshapes Triangle / Saw / Square toward the next wave (Pulse keeps PW instead); FAN spreads a
    // stack's copies across the morph (like SPREAD spreads their pitch).
    inline constexpr const char* osc1Morph  = "osc1Morph";
    inline constexpr const char* osc2Morph  = "osc2Morph";
    inline constexpr const char* osc3Morph  = "osc3Morph";
    inline constexpr const char* osc1Fan    = "osc1Fan";
    inline constexpr const char* osc2Fan    = "osc2Fan";
    inline constexpr const char* osc3Fan    = "osc3Fan";
    // 1.4.15: how the pitch wheel bends: Smooth (as before), Chromatic (whole semitones, like a slide over frets),
    // Scale (only the notes of the scale deduced from the last chord played; see Scales.h),
    // Arp (1.6.0: only the notes of that chord).
    inline constexpr const char* bendMode   = "bendMode";
    // Hall reverb (0.17.0), the last output effect
    inline constexpr const char* revTime    = "revTime";     // decay time (RT60), seconds
    inline constexpr const char* revMix     = "revMix";      // 0 = off (bypassed)
    inline constexpr const char* lfoSpread  = "lfoSpread";   // 0.21.0: the LFO breathes every stack's SPREAD
    inline constexpr const char* lfoDelay   = "lfoDelay";    // 0.21.0: LFO fade-in after each note starts, seconds
    inline constexpr const char* voiceMode  = "voiceMode";   // 0.21.0: Poly / Mono / Legato / Low Mono
    // 0.24.0: one Pulse wave with a width knob (it replaced Wide Pulse 30 % / Narrow Pulse 10 %),
    // and a stereo offset: the right side's pulse width departs from the left's.
    inline constexpr const char* osc1Pw     = "osc1Pw";      // Pulse width, 5..50 %
    inline constexpr const char* osc2Pw     = "osc2Pw";
    inline constexpr const char* osc3Pw     = "osc3Pw";
    inline constexpr const char* stPw       = "stPw";        // L/R pulse-width difference, % points
    // 0.25.0: two more pulse-width movers, like MOD PW (each up to +-40 % points, square and pulse)
    inline constexpr const char* envPw      = "envPw";       // filter contour -> pulse width
    inline constexpr const char* atPw       = "atPw";        // key pressure -> pulse width
    // 0.27.0: the modulation matrix. LFO 2 was the fixed 5.5 Hz sine behind pressure vibrato; now
    // it has a rate and a wave and is a source of its own. The mod wheel's built-in vibrato (up to
    // 1 st of LFO 1) became an amount (default 100 % = as before).
    inline constexpr const char* lfo2Rate   = "lfo2Rate";
    inline constexpr const char* lfo2Shape  = "lfo2Shape";
    inline constexpr const char* wheelVib   = "wheelVib";
    // 0.28.0: the right side's LFO 1 runs this much faster than the left's (0 = one shared clock),
    // so the two sides drift in and out of step instead of keeping a fixed LFO PHASE.
    inline constexpr const char* stLfoRate  = "stLfoRate";
} // namespace id

// The modulation matrix (0.27.0). Sources are rows, destinations columns; each cell is one route
// with its own amount. Cells that existed before as panel controls keep their parameter, range
// and maths ("legacy" cells: MOD PITCH = LFO 1 > Pitch, TOUCH FILT = Pressure > Cutoff, ...), so
// every older song and preset is unchanged. The other possible cells are new parameters
// "mod_<source>_<destination>" (-1..1, default 0), and each row has a depth (0..1, default 1)
// that scales every route of that source, legacy ones included.
namespace mod
{
    enum Src { lfo1, lfo2, wheel, press, vel, fenv, aenv, key,
               ribbon,      // 0.33.0: a ribbon / touch strip on CC 9 (Arturia PolyBrute), -1..1, centre 0
               numSrc };
    enum Dst { pitch, vib1, vib2, cutoff, emph, envAmt, drive, loud, attack, pw, spread, lr,
               lfo1Rate, lfo2Rate, lfo1Amt,
               oscMix,      // 0.31.0: crossfade osc 1 against osc 2 (+ toward 1, - toward 2)
               morph,       // 1.4.11: every oscillator's MORPH, +-100 %
               numDst };

    inline const char* const srcName[numSrc] { "LFO 1", "LFO 2", "Mod wheel", "Pressure", "Velocity",
                                               "Filter contour", "Loudness contour", "Key position", "Ribbon" };
    inline const char* const srcKey[numSrc]  { "lfo1", "lfo2", "wheel", "press", "vel", "fenv", "aenv", "key", "ribbon" };
    inline const char* const dstName[numDst] { "Pitch", "Vib 1", "Vib 2", "Cutoff", "Emphasis", "Env amt", "Drive",
                                               "Loudness", "Attack", "PW", "Spread", "L/R", "LFO 1 rate",
                                               "LFO 2 rate", "LFO 1 amt", "Osc 1/2", "Morph" };
    inline const char* const dstKey[numDst]  { "pitch", "vib1", "vib2", "cutoff", "emph", "envamt", "drive", "loud",
                                               "attack", "pw", "spread", "lr", "lfo1rate", "lfo2rate", "lfo1amt",
                                               "osc12", "morph" };

    // The parameter that already existed for this route (kept as it was), or nullptr.
    inline const char* legacyId (int s, int d)
    {
        switch (s)
        {
            case lfo1:  return d == pitch ? id::lfoPitch : d == cutoff ? id::lfoFilter : d == loud ? id::lfoAmp
                             : d == pw ? id::lfoPw : d == spread ? id::lfoSpread : nullptr;
            case wheel: return d == vib1 ? id::wheelVib : nullptr;
            case press: return d == cutoff ? id::atFilter : d == vib2 ? id::atVibrato : d == pitch ? id::atPitch
                             : d == loud ? id::atAmp : d == drive ? id::atDrive : d == lr ? id::atSpread
                             : d == pw ? id::atPw : nullptr;
            case vel:   return d == loud ? id::velAmp : d == envAmt ? id::velFilterEnv : d == attack ? id::velAttack : nullptr;
            case fenv:  return d == cutoff ? id::contour : d == pitch ? id::pitchEnv : d == pw ? id::envPw : nullptr;
            case key:   return d == cutoff ? id::keyTrack : nullptr;
            default:    return nullptr;
        }
    }

    // Routes that make no sense: an LFO modulating its own vibrato / rate / amount, a contour
    // scaling itself, and attack time from sources that only exist after the note has started.
    inline bool possible (int s, int d)
    {
        if (s == lfo1 && (d == vib1 || d == lfo1Rate || d == lfo1Amt)) return false;
        if (s == lfo2 && (d == vib2 || d == lfo2Rate)) return false;
        if (s == fenv && d == envAmt) return false;
        if (s == aenv && d == loud) return false;
        if (d == attack && (s == lfo1 || s == lfo2 || s == fenv || s == aenv)) return false;
        return true;
    }

    // Stable C strings (the ParameterReader caches parameters by the address of their id).
    struct Ids
    {
        std::string cell[numSrc][numDst], depth[numSrc];
        Ids()
        {
            for (int s = 0; s < numSrc; ++s)
            {
                depth[s] = std::string ("mod_depth_") + srcKey[s];
                for (int d = 0; d < numDst; ++d)
                    cell[s][d] = std::string ("mod_") + srcKey[s] + "_" + dstKey[d];
            }
        }
    };
    inline const Ids& ids() { static const Ids i; return i; }

    // The parameter behind a cell: the legacy one, a new "mod_..." one, or nullptr if impossible.
    inline const char* cellId (int s, int d)
    {
        if (! possible (s, d)) return nullptr;
        if (auto* l = legacyId (s, d)) return l;
        return ids().cell[s][d].c_str();
    }
    inline const char* depthId (int s) { return ids().depth[s].c_str(); }
} // namespace mod

// 0.24.0: Pulse (index 3) has its own width; old songs' Narrow Pulse (index 4) is migrated to
// Pulse at 10 % when they load (migrateState below).
enum class Wave { triangle, saw, square, pulse };
enum class LfoShape { triangle, sine, square, saw, sampleHold };

// Snapshot of all parameter values for one audio block.
// A contour's times (seconds) and sustain level (0..1), as the panel sets them.
struct ContourTimes
{
    float attack = 0.005f, decay = 0.5f, sustain = 0.35f, release = 0.3f;
};

struct Settings
{
    float glide = 0;
    LfoShape lfoShape = LfoShape::triangle;
    float lfoRate = 5, lfoPitch = 0, lfoFilter = 0, lfoAmp = 0;

    int octave[3] {};           // -2..+2 (32'..2')
    Wave wave[3] {};
    float pw[3] { 0.3f, 0.3f, 0.3f };   // Pulse width 0.05..0.5 (0.24.0)
    float stPw = 0;                     // L/R pulse-width difference, 0..0.3 (0.24.0)
    float envPw = 0, atPw = 0;          // -1..1 -> up to +-40 points of width (0.25.0)
    // Modulation matrix (0.27.0). Legacy routes stay in their own fields above (already scaled by
    // their row's depth); route[][] holds only the new routes (amount x depth), 0 elsewhere.
    float lfo2Rate = 5.5f;              // Hz (the pressure vibrato's old fixed rate)
    int lfo2Shape = 0;                  // 0 sine, 1 triangle, 2 square, 3 saw
    float wheelVib = 1.0f;              // mod wheel -> up to 1 st of LFO 1 vibrato (0.15.0 behaviour at 1)
    float route[mod::numSrc][mod::numDst] {};
    bool dstOn[mod::numDst] {};         // any new route into this destination
    bool anyRoute = false;
    float detune[3] {};         // semitones, osc 1 always 0
    float mix[3] {}, noise = 0, drive = 0;

    float cutoff = 1000, emphasis = 0, contour = 0, keyTrack = 0;
    ContourTimes filterEnv, ampEnv;

    float volumeGain = 1;

    bool link = false, freePhase = true;
    float stDetuneCents = 0, stFilterSemis = 0, stLfoPhase = 0, stEnv = 0, stDrift = 0, stPing = 0;
    float stLfoRate = 0;                // -0.5..0.5 (0.28.1): > 0 R's LFO 1 runs x (1 + this), < 0 L's runs x (1 - this)
    float width = 1;
    int chorus = 0;
    float dlyTimeMs = 350, dlyFeedback = 0.35f, dlyMix = 0;

    // Aftertouch: how much key pressure (0..1) moves each destination.
    float atFilter = 0;    // -1..1 -> +-3 octaves of cutoff
    float atVibrato = 0;   // 0..1 -> up to 1 semitone of 5.5 Hz vibrato
    float atAmp = 0;       // 0..1 -> up to +6 dB
    float atDrive = 0;     // 0..1 -> added mixer drive
    float atSpread = 0;    // 0..1 -> up to 30 cents detune + 12 st filter offset between L / R

    // Velocity: how much key velocity (0..1) shapes each note. At full velocity nothing changes.
    float velAmp = 0.55f;      // 0..1 -> loudness range: gain = 1 - velAmp * (1 - velocity)
    float velFilterEnv = 0.3f; // 0..1 -> filter contour depth scaled by 1 - velFilterEnv * (1 - velocity)
    float velAttack = 0;       // 0..1 -> attack times shortened by up to 90% at full velocity

    float pitchEnv = 0;        // semitones the filter contour adds to oscillator pitch (0..48)
    float hpCutoff = 20;       // Hz; 20 = off (bypassed)

    bool slope12 = false;      // filter: false = 24 dB ladder (Ladder), true = 12 dB (Bright)
    bool vintage = false;      // 0.34.0: the 24 dB Vintage ladder (every stage saturating, 2x oversampled)
    float lfoPw = 0;           // 0..1 -> the LFO moves pulse widths by up to +-40 points
    float atPitch = 0;         // -1..1 -> key pressure bends pitch by up to +-2 semitones
    float bendRange = 2;       // pitch wheel range in semitones (1..24)

    // Oscillator stacks (0.12.0): how many mini-oscillators each oscillator plays (1..4), how far
    // apart they are detuned (total spread in cents) and how far apart their phases sit (0..1).
    int stack[3] { 1, 1, 1 };
    float spreadCents[3] {}, phaseSpread[3] {};
    float stackStereo[3] {};   // 0.37.0: 0..1, the stack's copies panned from left (lowest) to right (highest)
    float morph[3] {}, morphFan[3] {};   // 1.4.11: 0..1

    // Hall reverb (0.17.0): decay time (seconds to fall 60 dB) and how much is added. 0 = off.
    float revTime = 2.5f, revMix = 0;

    // LFO > Spread (0.21.0): each oscillator's stack spread x (1 + lfoSpread * LFO), 0..2x. 0 = off.
    float lfoSpread = 0;
    // LFO DELAY (0.21.0): every LFO destination fades in over this many seconds after a note
    // starts (not the mod wheel, which the player moves by hand). 0 = off.
    float lfoDelay = 0;
    // VOICE MODE (0.21.0): 0 Poly, 1 Mono (one voice, envelopes retrigger), 2 Legato (one voice,
    // overlapping notes only slide the pitch), 3 Low Mono (poly, but the 32' / 16' oscillators
    // play only the newest note: a clean bass note under polyphonic upper oscillators).
    int voiceMode = 0;
    int bendMode = 0;          // 1.4.15: 0 Smooth, 1 Chromatic, 2 Scale, 3 Arp (1.6.0)
};

// Things voices share that are not parameters (set from incoming MIDI).
struct Globals
{
    float modWheel = 0;        // 0..1, CC 1
    // 0.33.0: a ribbon / touch strip, CC 9 (what the Arturia PolyBrute's ribbon sends), mapped -1..1 with the
    // centre (64, where the strip rests) exactly 0, so ribbon routes change nothing until it is touched.
    float ribbon = 0;          // what the voices hear (after the touch glide, 0.33.1)
    // 0.33.1: a touch glide. A jump of more than 20 % of the strip in one message (a finger landing, or the
    // strip springing back to the centre) is not taken at once: `ribbon` slides to the target in 150 ms,
    // like portamento. Moves while the finger slides follow directly.
    float ribbonTarget = 0, ribbonLastRaw = 0, ribbonRate = 0;   // rate: strip units per second, 0 = following
    // 0.33.2: the ribbon counts as moving while it glides or for 80 ms after any new value (the PolyBrute sends a
    // step every ~20-50 ms while the finger slides, nothing when it rests); voices hold their pitch vibrato then.
    bool ribbonMoving = false;
    double ribbonQuietSeconds = 1.0;
    // Pitch wheel (0.15.0), -1..1 per MIDI channel 1..16. Channel 1 is the MPE "master" channel:
    // its bend moves every note. Any other channel's bend moves only the notes on that channel
    // (MPE per-note bend). A plain keyboard sends everything on channel 1. Set by MugSynthesiser.
    std::array<float, 17> bend {};
    float lastBend = 0;        // the most recent bend from any channel (for the panel)
    // 1.4.15: the scale for the wheel's SCALE mode, from the last chord played (C Ionian before any).
    scales::Scale scale {};
    uint16_t scaleMask = scales::Scale {}.mask();
    uint16_t chordMask = scales::defaultChord;   // 1.6.0: the last chord's notes (pitch classes), for ARP
    // Last shared (channel) pressure per MIDI channel 1..16, 0..1: notes started while the hand
    // is already pressing begin with it. Set by MugSynthesiser (PerKeyPressure routing).
    std::array<float, 17> sharedPressure {};
    double lastNote = -1;      // for glide
    uint32_t noteCounter = 0;  // for note ping-pong
};

// The parameters themselves are described in ParamSpecs.h (1.2.0); the JUCE build makes them in JuceLayout.h.

// Reads every parameter into a Settings struct. Holds direct pointers to the parameters'
// atomic values (looked up once), so reading them on the audio thread is cheap and safe.
class ParameterReader
{
public:
    // Calling read() once here fills the cache on the message thread, so the audio thread
    // only ever looks up existing entries (no memory allocation there).
    // How a parameter's current value is read (1.2.0): `find` is asked once per id, on the message thread, for a
    // function that returns the value (the plain value: a choice's index, a toggle's 0 / 1); the audio thread only
    // calls the functions it got. So the reader works with any plug-in framework's parameters.
    using Getter = std::function<float()>;
    using Finder = std::function<Getter (const char* id)>;
    explicit ParameterReader (Finder finder) : find (std::move (finder)) { read(); }

    Settings read()
    {
        Settings s;
        s.glide     = get (id::glide);
        s.lfoRate   = get (id::lfoRate);
        s.lfoShape  = (LfoShape) (int) get (id::lfoShape);
        s.lfoPitch  = get (id::lfoPitch);
        s.lfoFilter = get (id::lfoFilter);
        s.lfoAmp    = get (id::lfoAmp);

        const char* ranges[] { id::osc1Range, id::osc2Range, id::osc3Range };
        const char* waves[]  { id::osc1Wave, id::osc2Wave, id::osc3Wave };
        const char* mixes[]  { id::mixOsc1, id::mixOsc2, id::mixOsc3 };
        for (int i = 0; i < 3; ++i)
        {
            s.octave[i] = (int) get (ranges[i]) - 2;
            s.wave[i]   = (Wave) (int) get (waves[i]);
            s.mix[i]    = get (mixes[i]);
        }
        s.detune[0] = 0;
        s.detune[1] = get (id::osc2Detune);
        s.detune[2] = get (id::osc3Detune);
        s.noise = get (id::mixNoise);
        s.drive = get (id::drive);

        s.cutoff   = get (id::cutoff);
        s.emphasis = get (id::emphasis);
        s.contour  = get (id::contour);
        s.keyTrack = get (id::keyTrack);
        s.filterEnv = { get (id::fAttack), get (id::fDecay), get (id::fSustain), get (id::fRelease) };
        s.ampEnv    = { get (id::aAttack), get (id::aDecay), get (id::aSustain), get (id::aRelease) };

        s.volumeGain = std::pow (10.0f, get (id::volume) * 0.05f);   // dB -> gain

        s.link          = get (id::stLink) > 0.5f;
        s.freePhase     = get (id::stFreePhase) > 0.5f;
        s.stDetuneCents = get (id::stDetune);
        s.stFilterSemis = get (id::stFilter);
        s.stLfoPhase    = get (id::stLfoPhase) / 360.0f;   // as a fraction of a cycle
        s.stLfoRate     = get (id::stLfoRate);
        s.stEnv         = get (id::stEnv);
        s.stDrift       = get (id::stDrift);
        s.stPing        = get (id::stPing);
        s.width         = get (id::stWidth);
        s.chorus        = (int) get (id::chorus);
        s.dlyTimeMs     = get (id::dlyTime);
        s.dlyFeedback   = get (id::dlyFeedback);
        s.dlyMix        = get (id::dlyMix);

        s.atFilter  = get (id::atFilter);
        s.atVibrato = get (id::atVibrato);
        s.atAmp     = get (id::atAmp);
        s.atDrive   = get (id::atDrive);
        s.atSpread  = get (id::atSpread);

        s.velAmp       = get (id::velAmp);
        s.velFilterEnv = get (id::velFilterEnv);
        s.velAttack    = get (id::velAttack);

        s.pitchEnv = get (id::pitchEnv);
        s.hpCutoff = get (id::hpCutoff);

        const int slope = (int) std::lround (get (id::fSlope));
        s.slope12   = slope == 1;
        s.vintage   = slope == 2;
        s.lfoPw     = get (id::lfoPw);
        s.atPitch   = get (id::atPitch);
        s.bendRange = get (id::bendRange);

        const char* stackIds[]  { id::osc1Stack, id::osc2Stack, id::osc3Stack };
        const char* spreadIds[] { id::osc1Spread, id::osc2Spread, id::osc3Spread };
        const char* phaseIds[]  { id::osc1Phase, id::osc2Phase, id::osc3Phase };
        for (int i = 0; i < 3; ++i)
        {
            s.stack[i]       = 1 + std::clamp ((int) get (stackIds[i]), 0, 3);
            s.spreadCents[i] = get (spreadIds[i]);
            s.phaseSpread[i] = get (phaseIds[i]);
        }
        const char* stereoIds[] { id::osc1Stereo, id::osc2Stereo, id::osc3Stereo };
        for (int i = 0; i < 3; ++i)
            s.stackStereo[i] = get (stereoIds[i]);
        const char* morphIds[] { id::osc1Morph, id::osc2Morph, id::osc3Morph };
        const char* fanIds[]   { id::osc1Fan, id::osc2Fan, id::osc3Fan };
        for (int i = 0; i < 3; ++i)
        {
            s.morph[i]    = get (morphIds[i]);
            s.morphFan[i] = get (fanIds[i]);
        }
        s.revTime = get (id::revTime);
        s.revMix  = get (id::revMix);
        s.lfoSpread = get (id::lfoSpread);
        s.lfoDelay  = get (id::lfoDelay);
        s.voiceMode = std::clamp ((int) get (id::voiceMode), 0, 3);
        s.bendMode  = std::clamp ((int) get (id::bendMode), 0, 3);
        const char* pwIds[] { id::osc1Pw, id::osc2Pw, id::osc3Pw };
        for (int i = 0; i < 3; ++i)
            s.pw[i] = get (pwIds[i]) / 100.0f;   // a division (not * 0.01f): 30 -> exactly 0.3f, 10 -> 0.1f
        s.stPw = get (id::stPw) / 100.0f;
        s.envPw = get (id::envPw);
        s.atPw  = get (id::atPw);

        // Modulation matrix (0.27.0). LFO 2's rate is rounded to 0.001 Hz so its default is exactly
        // the old 5.5f (bit-identical vibrato). Row depths scale every route; x 1.0f is exact.
        s.lfo2Rate  = std::round (get (id::lfo2Rate) * 1000.0f) / 1000.0f;
        s.lfo2Shape = std::clamp ((int) get (id::lfo2Shape), 0, 3);
        s.wheelVib  = get (id::wheelVib);
        float depth[mod::numSrc];
        for (int r = 0; r < mod::numSrc; ++r)
            depth[r] = get (mod::depthId (r));
        if (depth[mod::lfo1] != 1.0f)
            for (float* f : { &s.lfoPitch, &s.lfoFilter, &s.lfoAmp, &s.lfoPw, &s.lfoSpread }) *f *= depth[mod::lfo1];
        s.wheelVib *= depth[mod::wheel];
        if (depth[mod::press] != 1.0f)
            for (float* f : { &s.atFilter, &s.atVibrato, &s.atPitch, &s.atAmp, &s.atDrive, &s.atSpread, &s.atPw })
                *f *= depth[mod::press];
        if (depth[mod::vel] != 1.0f)
            for (float* f : { &s.velAmp, &s.velFilterEnv, &s.velAttack }) *f *= depth[mod::vel];
        if (depth[mod::fenv] != 1.0f)
            for (float* f : { &s.contour, &s.pitchEnv, &s.envPw }) *f *= depth[mod::fenv];
        s.keyTrack *= depth[mod::key];
        s.anyRoute = false;
        for (int r = 0; r < mod::numSrc; ++r)
            for (int d = 0; d < mod::numDst; ++d)
            {
                float a = 0.0f;
                if (mod::possible (r, d) && mod::legacyId (r, d) == nullptr)
                    a = get (mod::cellId (r, d)) * depth[r];
                s.route[r][d] = a;
                if (r == 0) s.dstOn[d] = false;
                if (a != 0.0f) { s.dstOn[d] = true; s.anyRoute = true; }
            }
        return s;
    }

private:
    float get (const char* pid)
    {
        auto& getter = cache[pid];
        if (! getter)
            getter = find (pid);
        return getter();
    }

    Finder find;
    // Keyed by the address of the id:: constant (they are unique), not by string contents.
    std::map<const char*, Getter> cache;
};

// migrateState (old songs / User presets) lives with the JUCE shell (JuceLayout.h) since 1.2.0.

} // namespace mug
