#include "ParamTable.h"
#include "ParamIds.h"
#include "BassVoice.h"
#include "../Text.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace jung::params
{
namespace
{
    float clamp01 (float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

    // Rounds to the nearest whole number, halves to even (the rounding hosts have always seen from Jung).
    int roundHalfEven (float x) { return (int) std::nearbyint ((double) x); }

    // The continuous / skewed / stepped range of a real parameter.
    float realTo01 (const Range& r, float v)
    {
        const float p = clamp01 ((v - r.start) / (r.end - r.start));
        if (r.skew == 1.0f)
            return p;
        return std::pow (p, r.skew);
    }
    float realFrom01 (const Range& r, float p)
    {
        p = clamp01 (p);
        if (r.skew != 1.0f && p > 0.0f)
            p = std::exp (std::log (p) / r.skew);
        return r.start + (r.end - r.start) * p;
    }
    float realSnap (const Range& r, float v)
    {
        if (r.interval > 0.0f)
            v = r.start + r.interval * std::floor ((v - r.start) / r.interval + 0.5f);
        if (v <= r.start || r.end <= r.start)
            return r.start;
        return v >= r.end ? r.end : v;
    }

    // As many decimals as a stepped range's step needs (7 for a continuous one, 0 for whole steps).
    int decimalsFor (const Range& r)
    {
        if (std::abs (r.interval) <= 0.0f)
            return 7;
        if (std::abs (r.interval - std::floor (r.interval)) <= 0.0f)
            return 0;
        int places = 7;
        int v = std::abs ((int) std::nearbyint ((double) r.interval * std::pow (10.0, places)));
        while (v % 10 == 0 && places > 0)
        {
            --places;
            v /= 10;
        }
        return places;
    }

    std::string withDecimals (float v, int places)
    {
        if (places > 0)
            return text::fixed ((double) v, places);
        char b[64];
        std::snprintf (b, sizeof (b), "%g", (double) v);
        return b;
    }

    struct Builder
    {
        std::vector<Info> list;
        std::string group, groupName;

        Info& add (std::string id, std::string name, Kind kind)
        {
            Info i;
            i.id = std::move (id);
            i.name = std::move (name);
            i.kind = kind;
            i.groupId = group;
            i.groupName = groupName;
            list.push_back (std::move (i));
            return list.back();
        }
        Info& real (std::string id, std::string name, Range r, float def, std::string unit = {}, TextStyle t = TextStyle::number)
        {
            auto& i = add (std::move (id), std::move (name), Kind::real);
            i.range = r;
            i.unit = std::move (unit);
            i.text = t;
            i.defaultValue = stableDefault (i, def);
            return i;
        }
        Info& choice (std::string id, std::string name, std::vector<std::string> items, int def)
        {
            auto& i = add (std::move (id), std::move (name), Kind::choice);
            i.range = { 0.0f, (float) items.size() - 1.0f, 1.0f, 1.0f };
            i.choices = std::move (items);
            i.defaultValue = (float) def;
            i.text = TextStyle::choice;
            return i;
        }
        Info& integer (std::string id, std::string name, int lo, int hi, int def, TextStyle t = TextStyle::integer)
        {
            auto& i = add (std::move (id), std::move (name), Kind::integer);
            i.range = { (float) lo, (float) hi, 1.0f, 1.0f };
            i.defaultValue = (float) def;
            i.text = t;
            return i;
        }
        Info& toggle (std::string id, std::string name, bool def)
        {
            auto& i = add (std::move (id), std::move (name), Kind::toggle);
            i.range = { 0.0f, 1.0f, 1.0f, 1.0f };
            i.defaultValue = def ? 1.0f : 0.0f;
            i.text = TextStyle::onOff;
            return i;
        }
    };

    Range lin (float lo, float hi) { return { lo, hi, 0.0f, 1.0f }; }
    Range skewed (float lo, float hi, float centre) { return { lo, hi, 0.0f, Range::skewFor (lo, hi, centre) }; }

    std::vector<Info> build()
    {
        Builder b;
        b.real (id::masterVolume, "Master Volume", { -60.0f, 6.0f, 0.1f, 1.0f }, 0.0f, "dB");
        b.choice (id::keyMode, "Pattern Keys (unused)", { "Latch", "Gate" }, 1);
        b.integer (id::patternKeyLow, "Pattern Keys From", 0, 127, 72, TextStyle::noteName);
        b.real (id::varAmount, "Variation Amount", lin (0.0f, 1.0f), 0.3f);
        b.choice (id::varMode, "Variation Keyed By", { "Pattern + Bar", "Pattern Only" }, 0);
        b.choice (id::varCycle, "Variation Cycle", { "4 bars", "8 bars", "16 bars" }, 1);
        b.choice (id::patPressure, "Pattern Pressure", { "Off", "Channel", "Poly", "Channel + Poly" }, 3);
        b.real (id::patThreshold, "Pattern Pressure Polyrhythm Threshold", lin (0.1f, 0.9f), 0.40f);
        b.real (id::patPolyThreshold, "Pattern Pressure Extra Polyrhythm Threshold", lin (0.15f, 0.98f), 0.80f);
        b.choice (id::pitchBendRange, "Pitch Wheel Range", pitchBendRangeNames(), 6);
        b.choice (id::modWheelMode, "Mod Wheel", { "Off", "On", "On (was Both ways)" }, 1);
        b.real (id::swing, "Swing", lin (0.5f, 0.75f), 0.5f, {}, TextStyle::swing);
        b.choice (id::outputMode, "Outputs", { "Stereo", "Multi" }, 0);
        b.toggle (id::presetKeys, "Preset Switching", true);
        b.toggle (id::endOnOne, "Stop on 1st Beat", true);
        b.real (id::masterPush, "Master Velocity", { -100.0f, 100.0f, 1.0f, 1.0f }, 0.0f, {}, TextStyle::push);   // 1.9.0
        b.choice (id::masterPushBy, "Master Velocity Moved By", { "None", "Mod Wheel", "Pitch Wheel" }, 0);
        b.toggle (id::pressTriplets, "Pressure Adds Triplets", true);   // 1.10.0
        b.toggle (id::pressVelocity, "Pressure Adds Velocity", false);
        b.toggle (id::pressIntensity, "Pressure Adds Intensity", true);
        b.real (id::varFills, "Variation Fills", lin (0.0f, 1.0f), 0.5f);
        b.choice (id::playMode, "Play Mode", { "Groove", "Notes" }, 0);   // 1.11.0
        b.choice (id::noteHat, "Notes: Hi-hat Opened By", { "Nothing", "Mod Wheel", "Foot Pedal" }, 1);
        b.choice (id::noteShank, "Notes: Key G#1", { "Pedal", "Shank" }, 0);

        for (int v = 0; v < numVoices; ++v)
        {
            const auto d = defaultVoice (v);
            const std::string prefix = "V" + std::to_string (v + 1) + " ";
            b.group = "voice" + std::to_string (v + 1);
            b.groupName = "Voice " + std::to_string (v + 1);
            auto real = [&] (const char* suffix, const char* name, Range r, float def, const char* unit)
            { b.real (voiceParamKey (v, suffix), prefix + name, r, def, unit); };
            auto choice = [&] (const char* suffix, const char* name, std::vector<std::string> items, int def)
            { b.choice (voiceParamKey (v, suffix), prefix + name, std::move (items), def); };

            std::vector<std::string> outputs { "Main" };
            for (int o = 2; o <= numVoiceOutputs; ++o)
                outputs.push_back ("Out " + std::to_string (o));

            choice (id::mode,       "Mode",        { "Synth", "Sample" }, (int) d.mode);
            choice (id::output,     "Output",      outputs, d.outputBus);
            real   (id::level,      "Level",       lin (-60.0f, 6.0f), d.levelDb, "dB");
            real   (id::pan,        "Pan",         lin (-1.0f, 1.0f), d.pan, "");
            real   (id::tune,       "Tune",        lin (-24.0f, 24.0f), d.tuneSemis, "st");
            real   (id::decay,      "Decay",       skewed (5.0f, 4000.0f, 300.0f), d.decayMs, "ms");
            real   (id::velSens,    "Velocity Range", lin (0.0f, 1.0f), d.velSens, "");
            b.real (voiceParamKey (v, id::velPush), prefix + "Velocity", { -100.0f, 100.0f, 1.0f, 1.0f }, 0.0f, {}, TextStyle::push);   // 1.8.0
            choice (id::choke,      "Choke Group", { "Off", "A", "B", "C", "D" }, d.chokeGroup);
            choice (id::filterType, "Filter Type", { "Low-pass", "Band-pass", "High-pass" }, (int) d.filterType);
            real   (id::cutoff,     "Cutoff",      skewed (20.0f, 20000.0f, 1000.0f), d.cutoffHz, "Hz");
            real   (id::resonance,  "Resonance",   lin (0.0f, 1.0f), d.resonance, "");
            real   (id::drive,      "Drive",       lin (0.0f, 1.0f), d.drive, "");
            choice (id::model,      "Synth Model", { "Kick", "Snare", "Hat" }, (int) d.model);
            real   (id::freq,       "Synth Freq",  skewed (20.0f, 2000.0f, 200.0f), d.freqHz, "Hz");
            real   (id::pitchEnv,   "Pitch Env",   lin (0.0f, 48.0f), d.pitchEnvSemis, "st");
            real   (id::pitchDecay, "Pitch Decay", skewed (1.0f, 500.0f, 50.0f), d.pitchDecayMs, "ms");
            real   (id::noiseMix,   "Noise Mix",   lin (0.0f, 1.0f), d.noiseMix, "");
            real   (id::noiseDecay, "Noise Decay", skewed (5.0f, 2000.0f, 200.0f), d.noiseDecayMs, "ms");
            real   (id::noiseTone,  "Noise Tone",  skewed (200.0f, 16000.0f, 3000.0f), d.noiseToneHz, "Hz");
            real   (id::click,      "Click",       lin (0.0f, 1.0f), d.click, "");
            real   (id::sampleStart,  "Sample Start", lin (0.0f, 1.0f), d.sampleStart, "");
            real   (id::sampleAttack, "Sample Attack", skewed (0.0f, 500.0f, 20.0f), d.sampleAttackMs, "ms");
            real   (id::sampleHold,   "Sample Hold",  skewed (1.0f, 10000.0f, 500.0f), d.sampleHoldMs, "ms");
            real   (id::sampleDecay,  "Sample Decay", skewed (5.0f, 4000.0f, 300.0f), d.sampleDecayMs, "ms");
            choice (id::slices,       "Slices",       sliceNames(), sliceChoiceIndex (d.sliceCount));
            b.integer (voiceParamKey (v, id::slice), prefix + "Slice", 1, 32, d.slice + 1);
            real   (id::samplePitch,  "Sample Pitch", lin (-24.0f, 24.0f), d.samplePitchSemis, "st");
            real   (id::sampleLp,     "Sample Low-pass", skewed (20.0f, 20000.0f, 1000.0f), d.sampleLpHz, "Hz");
            real   (id::sampleLpRes,  "Sample Low-pass Reso", lin (0.0f, 1.0f), d.sampleLpRes, "");

            real   (id::lfoRate,      "LFO Rate",     skewed (0.05f, 30.0f, 2.0f), d.lfoRateHz, "Hz");
            choice (id::lfoShape,     "LFO Shape",    lfoShapeNames(), (int) d.lfoShape);
            choice (id::lfoSync,      "LFO Sync",     lfoSyncNames(), 0);
            choice (id::lfoRetrig,    "LFO Retrigger", { "Free", "Per Hit" }, d.lfoRetrigger ? 1 : 0);
            real   (id::modEnvAttack, "Mod Env Attack", skewed (0.0f, 2000.0f, 50.0f), d.modEnvAttackMs, "ms");
            real   (id::modEnvDecay,  "Mod Env Decay",  skewed (5.0f, 5000.0f, 300.0f), d.modEnvDecayMs, "ms");
            for (int m = 0; m < numModSlots; ++m)
            {
                const std::string slot = "Mod " + std::to_string (m + 1) + " ";
                b.choice (modParamKey (v, m, id::modSource), prefix + slot + "Source", modSourceNames(), (int) d.mods[(size_t) m].source);
                b.choice (modParamKey (v, m, id::modDest), prefix + slot + "Dest", modDestNames(), (int) d.mods[(size_t) m].dest);
                b.real (modParamKey (v, m, id::modAmount), prefix + slot + "Amount", lin (-1.0f, 1.0f), d.mods[(size_t) m].amount);
            }
        }

        {
            const BassSettings d;
            b.group = "bass";
            b.groupName = "Bass";
            auto real = [&] (const char* pid, const char* name, Range r, float def, const char* unit)
            { b.real (pid, std::string ("Bass ") + name, r, def, unit); };
            auto choice = [&] (const char* pid, const char* name, std::vector<std::string> items, int def)
            { b.choice (pid, std::string ("Bass ") + name, std::move (items), def); };
            choice (id::bass::mode,     "Mode",        { "Synth", "Sample" }, 0);
            choice (id::bass::keys,     "Keys",        { "Latch", "Hold" }, 0);
            real   (id::bass::level,    "Level",       lin (-60.0f, 6.0f), d.levelDb, "dB");
            real   (id::bass::pan,      "Pan",         lin (-1.0f, 1.0f), d.pan, "");
            real   (id::bass::tune,     "Tune",        lin (-24.0f, 24.0f), d.tuneSemis, "st");
            real   (id::bass::glide,    "Glide",       skewed (0.0f, 1000.0f, 100.0f), d.glideMs, "ms");
            real   (id::bass::velSens,  "Velocity Range", lin (0.0f, 1.0f), d.velSens, "");
            b.real (id::bass::velPush, "Bass Velocity", { -100.0f, 100.0f, 1.0f, 1.0f }, 0.0f, {}, TextStyle::push);   // 1.8.0
            choice (id::bass::wave,     "Wave",        { "Sine", "Triangle", "Saw", "Square" }, (int) d.wave);
            real   (id::bass::detune,   "Detune",      lin (0.0f, 50.0f), d.detuneCents, "ct");
            real   (id::bass::sub,      "Sub",         lin (0.0f, 1.0f), d.subLevel, "");
            real   (id::bass::drive,    "Drive",       lin (0.0f, 1.0f), d.drive, "");
            choice (id::bass::filterType, "Filter Type", { "Low-pass", "Band-pass", "High-pass" }, (int) d.filterType);
            real   (id::bass::cutoff,   "Cutoff",      skewed (20.0f, 20000.0f, 1000.0f), d.cutoffHz, "Hz");
            real   (id::bass::resonance, "Resonance",  lin (0.0f, 1.0f), d.resonance, "");
            real   (id::bass::filterEnv, "Filter Env", lin (0.0f, 8.0f), d.filterEnvOct, "oct");
            real   (id::bass::filterDecay, "Filter Decay", skewed (5.0f, 4000.0f, 300.0f), d.filterDecayMs, "ms");
            real   (id::bass::attack,   "Attack",      skewed (0.0f, 1000.0f, 50.0f), d.attackMs, "ms");
            real   (id::bass::decay,    "Decay",       skewed (5.0f, 5000.0f, 400.0f), d.decayMs, "ms");
            real   (id::bass::sustain,  "Sustain",     lin (0.0f, 1.0f), d.sustain, "");
            real   (id::bass::release,  "Release",     skewed (5.0f, 3000.0f, 200.0f), d.releaseMs, "ms");
            choice (id::bass::lfoShape, "LFO Shape",   lfoShapeNames(), (int) d.lfoShape);
            real   (id::bass::lfoRate,  "LFO Rate",    skewed (0.05f, 30.0f, 2.0f), d.lfoRateHz, "Hz");
            choice (id::bass::lfoSync,  "LFO Sync",    lfoSyncNames(), 0);
            real   (id::bass::lfoCutoff, "LFO to Cutoff", lin (-4.0f, 4.0f), d.lfoToCutoff, "oct");
            real   (id::bass::lfoPitch, "LFO to Pitch", lin (0.0f, 2.0f), d.lfoToPitch, "st");
            b.real (id::bass::compThreshold, "Bass Compressor", lin (-40.0f, 0.0f), 0.0f, "dB", TextStyle::compressor);
            b.real (id::bass::duck, "Bass Duck", lin (0.0f, 1.0f), 0.0f, {}, TextStyle::percentOff);
            b.real (id::bass::vibrato, "Bass Vibrato", lin (0.0f, 50.0f), 0.0f, "c", TextStyle::centsOff);
            b.real (id::bass::midGain, "Bass Low Mid", lin (-12.0f, 12.0f), 0.0f, "dB", TextStyle::gainOff);
            b.real (id::bass::midFreq, "Bass Low Mid Frequency", skewed (150.0f, 3000.0f, 670.0f), 800.0f, "Hz", TextStyle::hzOrKhz);
            b.real (id::bass::hiMidGain, "Bass High Mid", lin (-12.0f, 12.0f), 0.0f, "dB", TextStyle::gainOff);
            b.real (id::bass::hiMidFreq, "Bass High Mid Frequency", skewed (150.0f, 3000.0f, 670.0f), 1500.0f, "Hz", TextStyle::hzOrKhz);
            b.real (id::bass::lowGain, "Bass Low", lin (-12.0f, 12.0f), 0.0f, "dB", TextStyle::gainOff);
            b.real (id::bass::lowFreq, "Bass Low Frequency", skewed (40.0f, 500.0f, 140.0f), 120.0f, "Hz", TextStyle::hz);
            b.choice (id::bass::lowShape, "Bass Low Shape", { "Shelf", "Bell" }, 0);
            b.toggle (id::bass::pitchWheel, "Bass Pitch Wheel", true);
        }
        b.group = {};
        // JungBass (1.11.0): only its host sees them
        b.choice (id::jungbass::overlap, "Overlapping Keys", { "Slide", "New Note" }, 0);
        b.integer (id::jungbass::octave, "Octave", -3, 3, 0);
        b.choice (id::jungbass::takes, "Notes Play", { "Held Takes", "Short Takes" }, 0);
        b.toggle (id::jungbass::pressVib, "Pressure: Vibrato", true);
        b.toggle (id::jungbass::pressBright, "Pressure: Brightness", false);
        b.toggle (id::jungbass::pressLoud, "Pressure: Loudness", false);
        b.choice (id::jungbass::wheel, "Mod Wheel", { "Nothing", "Vibrato", "Brightness", "Loudness" }, 1);
        b.choice (id::jungbass::bend, "Pitch Wheel", pitchBendRangeNames(), 2);
        b.choice (id::jungbass::duckKey, "Duck Listens To", { "Kick", "All" }, 0);
        return std::move (b.list);
    }
} // namespace

float Range::skewFor (float start, float end, float centre)
{
    return std::log (0.5f) / std::log ((centre - start) / (end - start));
}

float Info::snap (float v) const
{
    switch (kind)
    {
        case Kind::choice:
        case Kind::integer:
            return (float) roundHalfEven (std::clamp (v, range.start, range.end));
        case Kind::real:
        case Kind::toggle:
            return realSnap (range, v);
    }
    return v;
}

float Info::toNormalised (float real) const
{
    const float v = snap (real);
    switch (kind)
    {
        case Kind::choice:  return clamp01 (clamp01 (v / range.end));
        case Kind::integer: return clamp01 (clamp01 ((v - range.start) / (range.end - range.start)));
        case Kind::real:
        case Kind::toggle:  return realTo01 (range, v);
    }
    return 0.0f;
}

float Info::fromNormalised (float n) const
{
    const float p = clamp01 (n);
    switch (kind)
    {
        case Kind::choice:  return snap (std::clamp (p * range.end, 0.0f, range.end));
        case Kind::integer: return snap (std::clamp (p * (range.end - range.start) + range.start, range.start, range.end));
        case Kind::real:
        case Kind::toggle:  return snap (realFrom01 (range, p));
    }
    return 0.0f;
}

int Info::numSteps() const
{
    switch (kind)
    {
        case Kind::choice:  return (int) choices.size();
        case Kind::integer: return (int) (range.end - range.start) + 1;
        case Kind::toggle:  return 2;
        case Kind::real:    break;
    }
    return 0;
}

std::string Info::textFor (float v) const
{
    auto rounded = [] (float x) { return std::to_string (roundHalfEven (x)); };
    switch (text)
    {
        case TextStyle::number:     return withDecimals (v, decimalsFor (range));
        case TextStyle::choice:
        {
            const int i = (int) v;
            return i >= 0 && i < (int) choices.size() ? choices[(size_t) i] : std::string();
        }
        case TextStyle::integer:    return std::to_string ((int) v);
        case TextStyle::onOff:      return v >= 0.5f ? "On" : "Off";
        case TextStyle::noteName:   return text::noteName ((int) v, 3) + " (" + std::to_string ((int) v) + ")";
        case TextStyle::swing:      return v < 0.5005f ? std::string ("straight") : rounded (v * 100.0f) + " %";
        case TextStyle::compressor: return v > -0.1f ? std::string ("off") : text::fixed ((double) v, 1) + " dB";
        case TextStyle::percentOff: return v < 0.005f ? std::string ("off") : rounded (v * 100.0f) + " %";
        case TextStyle::centsOff:   return v < 0.5f ? std::string ("off") : rounded (v) + " c";
        case TextStyle::gainOff:    return std::abs (v) < 0.05f ? std::string ("off") : (v > 0.0f ? "+" : "") + text::fixed ((double) v, 1) + " dB";
        case TextStyle::hzOrKhz:    return v >= 1000.0f ? text::fixed ((double) (v / 1000.0f), 2) + " kHz" : rounded (v) + " Hz";
        case TextStyle::hz:         return rounded (v) + " Hz";
        case TextStyle::push:       return (roundHalfEven (v) > 0 ? "+" : "") + rounded (v);
    }
    return {};
}

float stableDefault (const Info& info, float wanted)
{
    auto stable = [&] (float x)
    {
        const float n = info.toNormalised (x);
        return info.toNormalised (info.fromNormalised (n)) == n;
    };
    if (stable (wanted))
        return wanted;
    for (int k = 1; k <= 1000; ++k)
        for (const float sign : { 1.0f, -1.0f })
        {
            const float x = wanted * (1.0f + sign * (float) k * 1.0e-6f) + sign * (float) k * 1.0e-7f;
            if (x >= info.range.start && x <= info.range.end && stable (x))
                return x;
        }
    return wanted;
}

const std::vector<Info>& table()
{
    static const std::vector<Info> list = build();
    return list;
}

int indexOf (std::string_view id)
{
    static const std::map<std::string, int, std::less<>> index = []
    {
        std::map<std::string, int, std::less<>> m;
        const auto& t = table();
        for (size_t i = 0; i < t.size(); ++i)
            m.emplace (t[i].id, (int) i);
        return m;
    }();
    const auto it = index.find (id);
    return it != index.end() ? it->second : -1;
}

bool isVoiceParam (const Info& info, int voice, std::string* suffix)
{
    const std::string prefix = "v" + std::to_string (voice + 1) + "_";
    if (info.id.rfind (prefix, 0) != 0)
        return false;
    if (suffix != nullptr)
        *suffix = info.id.substr (prefix.size());
    return true;
}

bool isForHost (const Info& info, bool jungBass)
{
    if (! jungBass)
        return ! id::jungbass::isOne (info.id);
    return id::jungbass::isOne (info.id) || (isBassParam (info) && ! id::bass::isPlayingChoice (info.id));
}

bool isBassParam (const Info& info, std::string* suffix)
{
    if (info.id.rfind ("bass_", 0) != 0)
        return false;
    if (suffix != nullptr)
        *suffix = info.id.substr (5);
    return true;
}
} // namespace jung::params
