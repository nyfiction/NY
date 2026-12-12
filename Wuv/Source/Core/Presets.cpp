#include "Presets.h"
#include "Xml.h"
#include <fstream>
#include <iterator>
#include "Text.h"

namespace wuv
{
namespace
{
using V = std::vector<std::pair<std::string, float>>;

// The factory presets. Voice = spoken word (podcasts, audiobooks, voice-over); Vocals = singing in songs; Mastering =
// a finished song or album. Starting points, not answers: every voice and room is different.
const std::map<std::string, std::vector<Preset>>& table()
{
    static const std::map<std::string, std::vector<Preset>> t {
        { "Compressor", {
            // 1.0.16 (the owner: every chain with zero clipping and zero distortion): the chains' compressors attack in 35-40 ms
            // and release in 300 ms - faster ones reshape the waveform itself (24-36 dB under the voice before; now >= 40)
            { "Podcast: even and present", "Voice", V { { "Threshold", -24 }, { "Ratio", 3 }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 6 } } },
            { "Audiobook narration: gentle", "Voice", V { { "Threshold", -20 }, { "Ratio", 2 }, { "Attack", 10 }, { "Release", 150 }, { "Makeup", 3 } } },
            { "Voice-over: punchy, broadcast", "Voice", V { { "Threshold", -26 }, { "Ratio", 4 }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 8 } } },
            // (1.0.15, the owner's "Max" chain: a newscaster / commercial voice-over) two stages, as a radio station's
            // processing: levelling (its threshold set from the voice by Room Tone Analysis), then density. 1.0.16 (the
            // owner: "a lot of clipping" on a deep voice): no sample clipped - the density stage (6:1, 1 ms, -24 dB on a
            // level whose peaks reach -1) squeezed 11-19 dB within single cycles of the voice: distortion 24 dB under it
            // (WuvLab stages). Slow attacks, a gentle ratio: every stage now 39-46 dB under (scratch / WuvLab measures)
            { "Max: levelling (3:1)", "Voice", V { { "Threshold", -24 }, { "Ratio", 3 }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 4 } } },
            { "Max: broadcast density (2.5:1)", "Voice", V { { "Threshold", -14 }, { "Ratio", 2.5f }, { "Attack", 45 }, { "Release", 350 }, { "Makeup", 0 } } },
            // (1.0.26, the owner's "MiniMax": Max at about two thirds - ratios 1 + 2/3 of Max's extra, makeup 2/3)
            { "MiniMax: levelling (2.3:1)", "Voice", V { { "Threshold", -24 }, { "Ratio", 2.3f }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 2.7f } } },
            { "MiniMax: density (2:1)", "Voice", V { { "Threshold", -14 }, { "Ratio", 2 }, { "Attack", 45 }, { "Release", 350 }, { "Makeup", 0 } } },
            { "Vocal: firm (pop, rock)", "Vocals", V { { "Threshold", -22 }, { "Ratio", 4 }, { "Attack", 35 }, { "Release", 300 }, { "Makeup", 6 } } },
            { "Vocal: gentle levelling (ballads, jazz)", "Vocals", V { { "Threshold", -18 }, { "Ratio", 2 }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 2 } } },
            { "Mastering: glue (2:1, slow)", "Mastering", V { { "Threshold", -14 }, { "Ratio", 2 }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 1 } } },
            { "Mastering: barely there (1.5:1)", "Mastering", V { { "Threshold", -12 }, { "Ratio", 1.5f }, { "Attack", 40 }, { "Release", 300 }, { "Makeup", 1 } } } } },
        { "Limiter", {
            { "Podcast: peaks under -1.5 dB", "Voice", V { { "Input gain", 0 }, { "Ceiling", -1.5f }, { "Release", 100 } } },
            { "Audiobook ACX: peaks under -3 dB", "Voice", V { { "Input gain", 0 }, { "Ceiling", -3.5f }, { "Release", 80 } } },
            { "Mastering: streaming (-1 dB ceiling)", "Mastering", V { { "Input gain", 0 }, { "Ceiling", -1 }, { "Release", 80 } } },
            { "Mastering: louder (+3 dB in)", "Mastering", V { { "Input gain", 3 }, { "Ceiling", -1 }, { "Release", 60 } } },
            { "Mastering: CD (-0.3 dB ceiling)", "Mastering", V { { "Input gain", 0 }, { "Ceiling", -0.3f }, { "Release", 80 } } } } },
        { "Noise Gate", {
            { "Voice: soften the pauses (gentle)", "Voice", V { { "Threshold", -55 }, { "Ratio", 3 }, { "Attack", 2 }, { "Release", 150 } } },
            { "Podcast: clean pauses (firm)", "Voice", V { { "Threshold", -50 }, { "Ratio", 10 }, { "Attack", 1 }, { "Release", 120 } } },
            { "Audiobook: keep the room tone natural", "Voice", V { { "Threshold", -60 }, { "Ratio", 2 }, { "Attack", 5 }, { "Release", 250 } } },
            { "Vocal: between phrases", "Vocals", V { { "Threshold", -45 }, { "Ratio", 4 }, { "Attack", 2 }, { "Release", 200 } } } } },
        { "De-esser", {
            { "Voice: gentle", "Voice", V { { "Frequency", 6500 }, { "Threshold", -30 }, { "Max reduction", 6 } } },
            { "Voice: strong (sharp S sounds)", "Voice", V { { "Frequency", 6000 }, { "Threshold", -38 }, { "Max reduction", 10 } } },
            { "Vocal: higher voice", "Vocals", V { { "Frequency", 7500 }, { "Threshold", -30 }, { "Max reduction", 8 } } },
            { "Vocal: lower voice", "Vocals", V { { "Frequency", 5000 }, { "Threshold", -30 }, { "Max reduction", 8 } } },
            { "Mastering: smooth the sibilance", "Mastering", V { { "Frequency", 7000 }, { "Threshold", -24 }, { "Max reduction", 3 } } } } },
        { "Look-ahead Limiter", {   // (1.0.15) sees each peak coming: loud with no clipping; -1.5 keeps true peaks <= -1 dBTP
            { "Max: loud voice (-1.5 dB ceiling)", "Voice", V { { "Ceiling", -1.5f }, { "Release", 60 } } } } },
        // (1.0.16, the owner: a brickwall limiter that never distorts, in EffectsCore) every chain's limiter now
        { "Brickwall", {
            { "Voice: peaks under -3 dB (ACX, podcasts)", "Voice", V { { "Ceiling", -3.5f } } },
            { "Max: loud voice (-1 dBTP)", "Voice", V { { "Ceiling", -1.0f }, { "Style", 1 } } },
            { "MiniMax: loud voice (-1 dBTP)", "Voice", V { { "Ceiling", -1.0f }, { "Style", 0 } } },
            { "Mastering: streaming (-1 dBTP)", "Mastering", V { { "Ceiling", -1.0f } } },
            { "Mastering: louder (+3 dB, -1 dBTP)", "Mastering", V { { "Gain", 3 }, { "Ceiling", -1.0f }, { "Style", 1 } } },
            { "Mastering: CD (-0.3 dBTP)", "Mastering", V { { "Ceiling", -0.3f } } } } },
        { "Parametric EQ", {
            { "Max: broadcast presence", "Voice", V { { "Low shelf", 110 }, { "Low gain", 2 }, { "Mid 1", 350 }, { "Mid 1 gain", -3 }, { "Mid 1 Q", 1.0f },
                                                      { "Mid 2", 3200 }, { "Mid 2 gain", 3 }, { "Mid 2 Q", 0.9f }, { "High shelf", 9000 }, { "High gain", 2.5f } } },
            { "Voice: clarity (podcast)", "Voice", V { { "Low shelf", 120 }, { "Low gain", -3 }, { "Mid 1", 300 }, { "Mid 1 gain", -2.5f }, { "Mid 1 Q", 1.2f },
                                                      { "Mid 2", 3500 }, { "Mid 2 gain", 2.5f }, { "Mid 2 Q", 1.0f }, { "High shelf", 10000 }, { "High gain", 2 } } },
            { "Voice: warm and smooth (audiobook)", "Voice", V { { "Low shelf", 100 }, { "Low gain", -2 }, { "Mid 1", 250 }, { "Mid 1 gain", -1.5f }, { "Mid 1 Q", 1.0f },
                                                                 { "Mid 2", 5000 }, { "Mid 2 gain", -1.5f }, { "Mid 2 Q", 1.5f }, { "High shelf", 12000 }, { "High gain", 1 } } },
            { "Voice: less boxy", "Voice", V { { "Mid 1", 450 }, { "Mid 1 gain", -4 }, { "Mid 1 Q", 2.0f } } },
            { "Voice: less nasal", "Voice", V { { "Mid 1", 1000 }, { "Mid 1 gain", -3 }, { "Mid 1 Q", 2.5f } } },
            { "Vocal: air and presence", "Vocals", V { { "Mid 1", 300 }, { "Mid 1 gain", -1.5f }, { "Mid 1 Q", 1.0f }, { "Mid 2", 3000 }, { "Mid 2 gain", 2 },
                                                      { "Mid 2 Q", 0.8f }, { "High shelf", 12000 }, { "High gain", 3 } } },
            { "Mastering: gentle smile", "Mastering", V { { "Low shelf", 80 }, { "Low gain", 1.5f }, { "Mid 1", 400 }, { "Mid 1 gain", -1 }, { "Mid 1 Q", 0.7f },
                                                          { "High shelf", 12000 }, { "High gain", 1.5f }, { "Output", -1 } } },
            { "Mastering: tame harshness", "Mastering", V { { "Mid 2", 3200 }, { "Mid 2 gain", -2 }, { "Mid 2 Q", 1.5f } } },
            { "Mastering: tighter low end", "Mastering", V { { "Low shelf", 50 }, { "Low gain", -1.5f }, { "Mid 1", 250 }, { "Mid 1 gain", -1.5f }, { "Mid 1 Q", 1.0f } } } } },
        { "High-pass", {
            { "Voice: remove rumble (80 Hz)", "Voice", V { { "Frequency", 80 }, { "Slope", 1 } } },
            { "Voice: deep voice (65 Hz)", "Voice", V { { "Frequency", 65 }, { "Slope", 1 } } },
            { "Voice: higher voice (100 Hz)", "Voice", V { { "Frequency", 100 }, { "Slope", 1 } } },
            { "Vocal: in a mix (120 Hz)", "Vocals", V { { "Frequency", 120 }, { "Slope", 1 } } },
            { "Mastering: sub clean-up (30 Hz)", "Mastering", V { { "Frequency", 30 }, { "Slope", 2 } } } } },
        { "Low-pass", {
            { "Voice: soften hiss (above 12 kHz)", "Voice", V { { "Frequency", 12000 }, { "Slope", 1 } } },
            { "Mastering: top clean-up (19 kHz)", "Mastering", V { { "Frequency", 19000 }, { "Slope", 2 } } } } },
        { "Notch / Hum Remover", {
            { "Mains hum 50 Hz (Europe, Israel, Asia)", "Restoration", V { { "Mains hum", 0 }, { "Harmonics", 4 }, { "Q (narrowness)", 30 } } },
            { "Mains hum 60 Hz (Americas)", "Restoration", V { { "Mains hum", 1 }, { "Harmonics", 4 }, { "Q (narrowness)", 30 } } } } },
        { "Noise Reduction", {
            { "Voice: light, natural", "Voice", V { { "Reduction", 10 }, { "Above noise", 6 }, { "Smoothing", 150 }, { "Release", 120 } } },
            { "Voice: podcast (medium)", "Voice", V { { "Reduction", 15 }, { "Above noise", 6 }, { "Smoothing", 150 }, { "Release", 100 } } },
            { "Voice: noisy room (strong)", "Voice", V { { "Reduction", 24 }, { "Above noise", 4 }, { "Smoothing", 250 }, { "Release", 80 } } },
            { "Music: tape hiss (gentle)", "Restoration", V { { "Reduction", 9 }, { "Above noise", 8 }, { "Smoothing", 100 }, { "Release", 200 } } } } },
        { "Click Removal", {
            { "Voice: digital ticks", "Voice", V { { "Sensitivity", 40 }, { "Longest click", 1.0f } } },
            // 0.19.0 (the owner): also tongue / lip clicks in pauses (tuned on "Speech with Click Sample.wav")
            { "Voice: ticks and mouth clicks", "Voice", V { { "Sensitivity", 50 }, { "Longest click", 1.0f }, { "Mouth clicks", 1 } } },
            { "Vinyl: crackle", "Restoration", V { { "Sensitivity", 70 }, { "Longest click", 2.5f } } },
            { "Vinyl: heavy clicks and scratches", "Restoration", V { { "Sensitivity", 85 }, { "Longest click", 5 } } } } },
        { "Reverb", {
            { "Audiobook: subtle room", "Voice", V { { "Room size", 20 }, { "Damping", 70 }, { "Width", 60 }, { "Wet", 8 }, { "Dry", 100 } } },
            { "Vocal: small room", "Vocals", V { { "Room size", 30 }, { "Damping", 60 }, { "Width", 80 }, { "Wet", 15 }, { "Dry", 90 } } },
            { "Vocal: hall", "Vocals", V { { "Room size", 75 }, { "Damping", 35 }, { "Width", 100 }, { "Wet", 22 }, { "Dry", 85 } } } } },
        { "Delay / Echo", {
            { "Vocal: slapback (110 ms)", "Vocals", V { { "Time", 110 }, { "Feedback", 10 }, { "Mix", 18 } } },
            { "Vocal: throw (1/4 note at 120 BPM)", "Vocals", V { { "Time", 500 }, { "Feedback", 30 }, { "Mix", 20 } } } } },
        { "Saturation", {
            { "Vocal: warmth", "Vocals", V { { "Drive", 6 }, { "Mix", 40 }, { "Output", -2 } } },   // (1.0.16: see the chain)
            { "Mastering: tape-style glue", "Mastering", V { { "Drive", 4 }, { "Mix", 30 }, { "Output", -1 } } } } },
        { "Pitch Shift", {
            { "Voice: a little deeper (-1 st)", "Voice", V { { "Semitones", -1 }, { "Formants", 1 } } },
            { "Voice: a little higher (+1 st)", "Voice", V { { "Semitones", 1 }, { "Formants", 1 } } },
            { "Tune: 440 to 432 Hz", "Vocals", V { { "Fine tune", -32 } } },
            { "Octave up", "Vocals", V { { "Semitones", 12 } } },
            { "Octave down", "Vocals", V { { "Semitones", -12 } } } } } };
    return t;
}
} // namespace

const std::vector<Preset>& factoryPresets (const std::string& effectName)
{
    static const std::vector<Preset> none;
    const auto it = table().find (effectName);
    return it != table().end() ? it->second : none;
}

std::vector<std::string> effectsWithFactoryPresets()
{
    std::vector<std::string> names;
    for (const auto& kv : table()) names.push_back (kv.first);
    return names;
}

std::vector<std::string> applyPreset (Effect& fx, const Preset& p)
{
    std::vector<std::string> unknown;
    fx.resetParams();
    if (! p.state.empty()) fx.setState (p.state);
    for (const auto& [name, value] : p.values)
    {
        bool found = false;
        for (size_t i = 0; i < fx.params().size(); ++i)
            if (fx.params()[i].name == name) { fx.set ((int) i, value); found = true; break; }
        if (! found) unknown.push_back (name);
    }
    return unknown;
}

Preset presetFromEffect (const Effect& fx, const std::string& name)
{
    Preset p { name, "Yours", {}, fx.getState() };
    for (size_t i = 0; i < fx.params().size(); ++i) p.values.emplace_back (fx.params()[i].name, fx.get ((int) i));
    return p;
}

// ------------------------------------------------------------------------------------------------ user presets
UserPresets::UserPresets (std::filesystem::path f) : location (std::move (f))
{
    std::ifstream in (location, std::ios::binary);
    if (! in) return;
    const std::string textOfFile ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
    const auto root = xml::parse (textOfFile);
    if (! root) return;   // (a damaged file: no presets; the next save writes a good one)
    for (const auto* e : root->all ("Effect"))
    {
        auto& list = presets[e->get ("name")];
        for (const auto* pe : e->all ("Preset"))
        {
            Preset p { pe->get ("name"), "Yours", {}, pe->get ("state") };
            for (const auto* v : pe->all ("Value"))
                p.values.emplace_back (v->get ("param"), (float) v->getNumber ("value"));
            list.push_back (std::move (p));
        }
    }
    for (const auto* ce : root->all ("Chain"))
    {
        ChainPreset c { ce->get ("name"), "Yours", {} };
        for (const auto* se : ce->all ("Step"))
        {
            ChainStepSpec st { se->get ("effect"), se->get ("preset"), {}, se->getFlag ("on", true), se->get ("state") };
            for (const auto* v : se->all ("Value"))
                st.values.emplace_back (v->get ("param"), (float) v->getNumber ("value"));
            c.steps.push_back (std::move (st));
        }
        chainList.push_back (std::move (c));
    }
}

void UserPresets::saveChain (const ChainPreset& c)
{
    removeChainNoWrite (c.name);
    chainList.push_back (c);
    chainList.back().group = "Yours";
    std::sort (chainList.begin(), chainList.end(), [] (const ChainPreset& a, const ChainPreset& b) { return text::compareNatural (a.name, b.name) < 0; });
    write();
}

void UserPresets::removeChain (const std::string& name)
{
    removeChainNoWrite (name);
    write();
}

void UserPresets::removeChainNoWrite (const std::string& name)
{
    chainList.erase (std::remove_if (chainList.begin(), chainList.end(), [&] (const ChainPreset& q) { return q.name == name; }), chainList.end());
}

std::vector<Preset> UserPresets::forEffect (const std::string& effectName) const
{
    const auto it = presets.find (effectName);
    return it != presets.end() ? it->second : std::vector<Preset> {};
}

void UserPresets::save (const std::string& effectName, const Preset& p)
{
    auto& list = presets[effectName];
    list.erase (std::remove_if (list.begin(), list.end(), [&] (const Preset& q) { return q.name == p.name; }), list.end());
    list.push_back (p);
    list.back().group = "Yours";
    std::sort (list.begin(), list.end(), [] (const Preset& a, const Preset& b) { return text::compareNatural (a.name, b.name) < 0; });
    write();
}

void UserPresets::remove (const std::string& effectName, const std::string& presetName)
{
    auto& list = presets[effectName];
    list.erase (std::remove_if (list.begin(), list.end(), [&] (const Preset& q) { return q.name == presetName; }), list.end());
    write();
}

void UserPresets::write() const
{
    xml::Element root;
    root.tag = "WuvPresets";
    root.set ("version", "1");
    for (const auto& [effectName, list] : presets)
    {
        if (list.empty()) continue;
        auto& e = root.add ("Effect");
        e.set ("name", effectName);
        for (const auto& p : list)
        {
            auto& pe = e.add ("Preset");
            pe.set ("name", p.name);
            if (! p.state.empty()) pe.set ("state", p.state);
            for (const auto& [param, value] : p.values)
            {
                auto& v = pe.add ("Value");
                v.set ("param", param);
                v.setFloat ("value", value);
            }
        }
    }
    for (const auto& c : chainList)
    {
        auto& ce = root.add ("Chain");
        ce.set ("name", c.name);
        for (const auto& st : c.steps)
        {
            auto& se = ce.add ("Step");
            se.set ("effect", st.effect);
            if (! st.preset.empty()) se.set ("preset", st.preset);
            se.setFlag ("on", st.on);
            if (! st.state.empty()) se.set ("state", st.state);
            for (const auto& [param, value] : st.values)
            {
                auto& v = se.add ("Value");
                v.set ("param", param);
                v.setFloat ("value", value);
            }
        }
    }
    // a temporary file next to it, then renamed over it: a failed write never leaves a half file
    std::error_code ec;
    std::filesystem::create_directories (location.parent_path(), ec);
    auto temp = location;
    temp += ".saving";
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        out << xml::write (root);
        if (! out) { std::filesystem::remove (temp, ec); return; }
    }
    std::filesystem::rename (temp, location, ec);
    if (ec) std::filesystem::remove (temp, ec);
}
// 0.24.0 (the owner): "Podcast voice" became "Podcast", and RMS left the chain names. Old names -> today's.
std::string currentPresetName (const std::string& name)
{
    static const std::pair<const char*, const char*> renamed[] = {
        { "Podcast voice: even and present", "Podcast: even and present" },
        { "Podcast voice, room-matched (RMS -20, peaks -3)", "Podcast (peaks -3)" },
        { "Podcast voice (RMS -20, peaks -3)", "Podcast (peaks -3)" },
        { "Podcast voice (-16 LUFS)", "Podcast (peaks -3)" },   // (renamed in 0.15.0 already)
        // 0.32.0 (the owner): one podcast chain, room-matched, under the plain name; the mono one is gone
        { "Podcast, room-matched (peaks -3)", "Podcast (peaks -3)" },
        { "Podcast voice, mono (-19 LUFS)", "Podcast (peaks -3)" },
        { "Podcast, mono (-19 LUFS)", "Podcast (peaks -3)" },
        { "Max: broadcast density (6:1, fast)", "Max: broadcast density (2.5:1)" } };   // (1.0.16: gentler, slower)
    for (auto [from, to] : renamed) if (name == from) return to;
    return name;
}
} // namespace wuv
