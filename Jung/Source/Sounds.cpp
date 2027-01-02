#include "Sounds.h"
#include "SampleNames.h"
#include "State.h"
#include "Text.h"
#include <algorithm>
#include <cmath>

namespace jung
{
namespace json = samplecore::json;

int drums::ofKind (const std::string& kind)
{
    if (kind == "snare" || kind == "ghost" || kind == "sideStick" || kind == "rimshot" || kind == "roll") return snare;
    if (kind.rfind ("hat", 0) == 0) return hat;
    if (kind == "ride" || kind == "rideBell") return ride;
    return kind == "tomHigh" ? tomHigh : kind == "tomLow" ? tomLow : kind == "crash" ? crash : kind == "splash" ? splash : own;
}

SoundSet SoundSet::of (const std::vector<Sound>& list)
{
    SoundSet set;
    for (const auto& s : list)
    {
        if (set.count >= maxSounds)
            break;
        const auto* kind = findSoundKind (s.kind);
        set.items[(size_t) set.count++] = { s.voice, s.part, s.from, s.above, s.stops, s.kind == "kick",
                                            s.part >= 0 ? s.part : kind != nullptr ? kind->look : 7, s.written, s.settings,
                                            text::containsWord (soundNameOf (s.sample), "Break") ? (int) drums::own : drums::ofKind (s.kind), s.slice };   // a break's stem holds more than its drum
    }
    return set;
}

VoiceSettings settingsOf (const VoiceSettings& voice, const SoundSettings& sound)
{
    auto s = voice;
    s.mode = VoiceMode::sample;
    s.levelDb = voice.levelDb + sound.levelDb;
    s.pan = std::clamp (voice.pan + sound.pan, -1.0f, 1.0f);
    s.tuneSemis = voice.tuneSemis + sound.tuneSemis;
    s.samplePitchSemis = 0.0f;
    s.velSens = sound.velSens;
    s.sliceCount = -1;   // the recordings are the sample's zones
    s.slice = 0;
    s.sampleStart = 0.0f;
    s.sampleAttackMs = 0.0f;
    s.sampleHoldMs = sound.decayMs > 0.0f ? 1.0f : 10000.0f;
    s.sampleDecayMs = sound.decayMs > 0.0f ? sound.decayMs : 200.0f;
    s.sampleLpHz = sound.lowPassHz;
    s.sampleLpRes = sound.resonance;
    // The voice's MODULATION first; what the sound adds goes into the slots it leaves free
    std::array<ModSlot, numModSlots> mods {};
    size_t n = 0;
    auto add = [&] (const ModSlot& m) { if (m.source != ModSource::off && n < mods.size()) mods[n++] = m; };
    for (const auto& m : voice.mods)
        add (m);
    if (sound.humanCents > 0.0f) add ({ ModSource::random, ModDest::pitch, sound.humanCents / 2400.0f });
    if (sound.openWithStrength > 0.0f) add ({ ModSource::velocity, ModDest::cutoff, sound.openWithStrength });
    if (sound.ringWithStrength > 0.0f && sound.decayMs > 0.0f) add ({ ModSource::velocity, ModDest::decay, sound.ringWithStrength });
    s.mods = mods;
    return s;
}

//==============================================================================
const std::vector<SoundKind>& soundKinds()
{
    using S = SoundStops;
    static const std::vector<SoundKind> kinds {
        { "kick", "Kick", "B0, C1", 0, 0, S::itself },
        { "snare", "Snare", "D1, A#0, E1", 1, 1, S::drum },
        { "ghost", "Ghost notes", "", 4, 4, S::drum },
        { "sideStick", "Rimshot click / side stick", "C#1, D#4", -1, 1, S::drum },
        { "rimshot", "Rimshot, full", "E1, G#0", -1, 1, S::drum },
        { "roll", "Snare roll", "", -1, 1, S::drum },
        { "sweep", "Brush sweep", "", -1, 4, S::drum },
        { "clap", "Clap", "D#1", -1, 1, S::drum },
        { "hatClosed", "Hi-hat closed", "F#1", 2, 2, S::voice },
        { "hatHalf", "Hi-hat half open", "F#1 with the mod wheel", -1, 3, S::voice },
        { "hatOpen", "Hi-hat open", "A#1", 3, 3, S::voice },
        { "hatPedal", "Hi-hat by foot", "G#1, A0", -1, 2, S::voice },
        { "ride", "Ride", "D#2, B2, E2", 6, 6, S::drum },
        { "rideBell", "Ride bell", "F2", -1, 6, S::drum },
        { "crash", "Crash", "C#2, A2", -1, 6, S::drum },
        { "splash", "Splash", "G2", -1, 6, S::drum },
        { "tomHigh", "Tom", "A1, B1, C2, D2", 5, 5, S::drum },
        { "tomLow", "Floor tom", "F1, G1", 7, 7, S::drum },
        { "conga", "Conga", "D3, D#3, E3", -1, 7, S::drum },
        { "tambourine", "Tambourine", "F#2", -1, 7, S::drum },
        { "cowbell", "Cowbell", "G#2", -1, 7, S::drum },
        { "shaker", "Shaker", "A#3, A#4", -1, 7, S::drum } };
    return kinds;
}

const SoundKind* findSoundKind (const std::string& id)
{
    for (const auto& k : soundKinds())
        if (id == k.id)
            return &k;
    return nullptr;
}

std::string soundKindOf (const std::string& sampleId)
{
    const auto name = text::afterLast (sampleId, '/');
    auto has = [&name] (const char* w) { return text::containsWord (name, w); };
    if (has ("Break")) return {};
    if (has ("Kick") || has ("808")) return "kick";
    if (has ("Sweep") || has ("Sweeps")) return "sweep";
    if (has ("Ghost") || has ("Ghosts")) return "ghost";
    if (has ("Rimshot") || has ("Rimshots") || has ("Rim")) return "sideStick";
    if (has ("Roll") || has ("Rolls")) return "roll";
    if (has ("Clap")) return "clap";
    if (has ("Snare")) return "snare";
    if (has ("Hihat") || has ("Hat"))
        return has ("Half") ? "hatHalf" : has ("Open") ? "hatOpen" : has ("Pedal") || has ("Foot") ? "hatPedal" : "hatClosed";
    if (has ("Ride") && has ("Bell")) return "rideBell";
    if (has ("Ride") || has ("Cymbal")) return "ride";
    if (has ("Crash")) return "crash";
    if (has ("Splash")) return "splash";
    if (has ("Tom") || has ("Toms")) return has ("Floor") || has ("Low") ? "tomLow" : "tomHigh";
    if (has ("Conga")) return "conga";
    if (has ("Tambourine")) return "tambourine";
    if (has ("Cowbell")) return "cowbell";
    if (has ("Shaker")) return "shaker";
    return {};
}

std::string soundNameOf (const std::string& sampleId)
{
    auto name = text::afterLast (sampleId, '/');
    if (name == sampleId)
        name = text::afterLast (sampleId, ':');
    return name.rfind ("Drum ", 0) == 0 ? name.substr (5) : name;
}

std::string soundsNameOf (const std::vector<Sound>& list, int voice)
{
    std::vector<const Sound*> own;
    for (const auto& s : list)
        if (s.voice == voice)
            own.push_back (&s);
    if (own.empty())
        return {};
    if (own.size() == 1)
        return own.front()->name;
    auto all = [&own] (std::initializer_list<const char*> kinds)
    {
        return std::all_of (own.begin(), own.end(), [&] (const Sound* s) { return std::find (kinds.begin(), kinds.end(), s->kind) != kinds.end(); });
    };
    if (all ({ "kick" })) return "Kick";
    if (all ({ "snare", "ghost", "sideStick", "rimshot", "roll", "sweep", "clap" })) return "Snare";
    if (all ({ "hatClosed", "hatHalf", "hatOpen", "hatPedal" })) return "Hi-hat";
    if (all ({ "ride", "rideBell" })) return "Ride";
    if (all ({ "ride", "rideBell", "crash", "splash" })) return "Cymbals";
    if (all ({ "tomHigh", "tomLow" })) return "Toms";
    return own.front()->name + " ...";
}

Sound makeSound (const std::string& sampleId, int voice)
{
    Sound s;
    s.sample = sampleId;
    s.name = soundNameOf (sampleId);
    s.kind = soundKindOf (sampleId);
    s.voice = voice;
    s.settings.levelDb = -12.0f;
    if (const auto* k = findSoundKind (s.kind))
        s.stops = k->stops;
    return s;   // (no part: the patterns play what they played, until the player says otherwise)
}

Sound soundFromVoice (const std::string& sampleId, int voice, std::vector<std::pair<std::string, float>>& params)
{
    auto s = makeSound (sampleId, voice);
    s.part = voice;
    s.written = true;
    s.stops = SoundStops::itself;   // as a voice's hits always did
    auto take = [&params] (const char* key, float back)
    {
        for (auto& [k, v] : params)
            if (k == key)
                return std::exchange (v, back);
        return back;
    };
    auto& o = s.settings;
    o.levelDb = take ("level", 0.0f);
    o.pan = take ("pan", 0.0f);
    o.tuneSemis = take ("tune", 0.0f) + take ("sPitch", 0.0f);
    o.velSens = take ("velSens", 0.7f);
    const float hold = take ("sHold", 10000.0f), decay = take ("sDecay", 200.0f);
    o.decayMs = hold >= sampleHoldInfinite ? 0.0f : std::max (1.0f, hold <= 1.5f ? decay : decay + hold);
    o.lowPassHz = take ("sLpCut", 20000.0f);
    o.resonance = take ("sLpRes", 0.0f);
    for (int m = 1; m <= numModSlots; ++m)
    {
        const auto slot = "m" + std::to_string (m);
        auto value = [&] (const char* what) { for (const auto& [k, v] : params) if (k == slot + what) return v; return 0.0f; };
        const auto src = (ModSource) (int) std::lround (value ("Src"));
        const auto dst = (ModDest) (int) std::lround (value ("Dst"));
        const float amount = value ("Amt");
        if (amount <= 0.0f)
            continue;
        if (src == ModSource::random && dst == ModDest::pitch) o.humanCents = amount * 2400.0f;
        else if (src == ModSource::velocity && dst == ModDest::cutoff) o.openWithStrength = amount;
        else if (src == ModSource::velocity && dst == ModDest::decay && o.decayMs > 0.0f) o.ringWithStrength = amount;
        else continue;   // the player's own modulation stays the voice's
        take ((slot + "Src").c_str(), 0.0f);
        take ((slot + "Amt").c_str(), 0.0f);
    }
    return s;
}

//==============================================================================
namespace
{
std::string textOf (const json::Value& v, std::string_view key) { const auto& m = v.get (key); return m.isText() ? m.text() : std::string(); }
float numberOf (const json::Value& v, std::string_view key, float otherwise, float low, float high)
{
    const auto& m = v.get (key);
    const double x = m.isNumber() ? m.number() : (double) otherwise;
    return std::isfinite (x) ? std::clamp ((float) x, low, high) : otherwise;
}
} // namespace

json::Value soundToJson (const Sound& s)
{
    auto o = json::Value::object();
    o.set ("name", s.name);
    o.set ("sample", s.sample);
    o.set ("kind", s.kind);
    o.set ("part", s.part);
    o.set ("from", s.from);
    o.set ("above", (double) s.above);
    o.set ("stops", (int) s.stops);
    if (s.written)
        o.set ("written", 1);
    if (s.slice > 0)
        o.set ("slice", s.slice);
    const auto& p = s.settings;
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, float>> {
             { "level", p.levelDb }, { "pan", p.pan }, { "tune", p.tuneSemis }, { "decay", p.decayMs }, { "lowPass", p.lowPassHz },
             { "reso", p.resonance }, { "velSens", p.velSens }, { "human", p.humanCents }, { "open", p.openWithStrength }, { "ring", p.ringWithStrength } })
        o.set (key, (double) value);
    return o;
}

bool soundFromJson (const json::Value& v, int voice, Sound& s)
{
    if (! v.isObject() || voice < 0 || voice >= numVoices)
        return false;
    s = {};
    s.sample = currentSampleId (textOf (v, "sample"));
    if (! state::isValidSampleId (s.sample))
        return false;
    s.name = textOf (v, "name").substr (0, 200);
    if (s.name.empty())
        s.name = soundNameOf (s.sample);
    s.kind = textOf (v, "kind");
    if (findSoundKind (s.kind) == nullptr)
        s.kind.clear();
    s.voice = voice;
    s.part = (int) numberOf (v, "part", -1.0f, -1.0f, 7.0f);
    s.from = (int) numberOf (v, "from", 0.0f, 0.0f, 63.0f);
    s.above = numberOf (v, "above", 0.0f, 0.0f, 2.0f);
    s.stops = (SoundStops) (int) numberOf (v, "stops", 0.0f, 0.0f, 2.0f);
    s.slice = (int) numberOf (v, "slice", 0.0f, 0.0f, 63.0f);
    s.written = numberOf (v, "written", 0.0f, 0.0f, 1.0f) > 0.5f;
    auto& p = s.settings;
    p.levelDb = numberOf (v, "level", 0.0f, -60.0f, 12.0f);
    p.pan = numberOf (v, "pan", 0.0f, -1.0f, 1.0f);
    p.tuneSemis = numberOf (v, "tune", 0.0f, -48.0f, 48.0f);
    p.decayMs = numberOf (v, "decay", 0.0f, 0.0f, 10000.0f);
    p.lowPassHz = numberOf (v, "lowPass", 20000.0f, 20.0f, 20000.0f);
    p.resonance = numberOf (v, "reso", 0.0f, 0.0f, 1.0f);
    p.velSens = numberOf (v, "velSens", 0.7f, 0.0f, 1.0f);
    p.humanCents = numberOf (v, "human", 0.0f, 0.0f, 100.0f);
    p.openWithStrength = numberOf (v, "open", 0.0f, 0.0f, 1.0f);
    p.ringWithStrength = numberOf (v, "ring", 0.0f, 0.0f, 1.0f);
    return true;
}

std::vector<Sound> soundsOfVoices (const json::Value& voices)
{
    std::vector<Sound> out;
    if (! voices.isList())
        return out;
    for (size_t v = 0; v < (size_t) numVoices && v < voices.size(); ++v)
        for (const auto& item : voices.at (v).get ("sounds").items())
            if (Sound s; out.size() < (size_t) maxSounds && soundFromJson (item, (int) v, s))
                out.push_back (std::move (s));
    return out;
}

json::Value soundsJsonOf (const std::vector<Sound>& list, int voice)
{
    auto out = json::Value::list();
    for (const auto& s : list)
        if (s.voice == voice)
            out.add (soundToJson (s));
    return out;
}

std::string soundsToText (const std::vector<Sound>& list)
{
    auto out = json::Value::list();
    for (const auto& s : list)
    {
        auto o = soundToJson (s);
        o.set ("voice", s.voice);
        out.add (o);
    }
    return json::toText (out, 15);
}

std::vector<Sound> soundsFromText (const std::string& body)
{
    std::vector<Sound> out;
    if (body.empty())
        return out;
    if (const auto list = json::parse (body); list && list->isList())
        for (const auto& item : list->items())
            if (Sound s; out.size() < (size_t) maxSounds && soundFromJson (item, (int) numberOf (item, "voice", -1.0f, -1.0f, 8.0f), s))
                out.push_back (std::move (s));
    return out;
}
} // namespace jung
