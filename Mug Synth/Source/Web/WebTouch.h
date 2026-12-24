// What the phone and iPad page (Web/page/touch.js) asks Mug for. That page draws its own controls in HTML, so it needs the
// parameters, their texts, the presets and the live readings; the sound, the MIDI and the kept session are WebMain.cpp's.
// Included by WebMain.cpp only (it uses its plugin()). Everything here runs on the page's thread.

#pragma once

#include "MS/UserPresetsMS.h"
#include "MovedControls.h"
#include "Scales.h"

namespace touch
{
inline std::string quoted (const std::string& s)   // a JSON string
{
    std::string out = "\"";
    for (char c : s)
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((unsigned char) c < 32) out += ' ';
        else out += c;
    return out + "\"";
}

template <typename List, typename Text>
std::string array (const List& list, Text&& text)
{
    std::string out = "[";
    for (const auto& item : list)
        out += (out.size() > 1 ? "," : "") + text (item);
    return out + "]";
}

inline const std::vector<mug::ParamSpec>& specs() { return mug::parameterSpecs(); }
inline MS::Parameter& param (size_t i) { return *plugin().params.all()[i]; }   // made in the order of the specs

inline int indexOf (std::string_view pid)
{
    static const auto index = []
    {
        std::map<std::string, int, std::less<>> m;
        for (size_t i = 0; i < specs().size(); ++i) m[specs()[i].id] = (int) i;
        return m;
    }();
    const auto it = index.find (pid);
    return it != index.end() ? it->second : -1;
}

inline float valueOf (const char* pid) { return plugin().params.find (pid)->getValue(); }
inline bool valid (int i) { return i >= 0 && i < (int) specs().size(); }

// mugTouchLive's numbers, in this order (touch.js: LIVE)
enum Live
{
    stage = 0,          // 2: the newest note's filter / loudness contour: -1 none, 0 A, 1 D, 2 S, 3 R
    level = 2,          // 2: where each contour is, 0..1
    progress = 4,       // 2: how far through its stage
    meters = 6,         // 6: OSC 1, 2, 3, NOISE, output L, R (peaks)
    pressure = 12, wheel, bend,
    sounding,           // voices sounding
    cutoffNow,          // Hz: the newest note's filter, the contour and every route included (left and right averaged); 0 = silent
    lfo1Now, lfo2Now,   // -1..1
    perParam            // then for each parameter: where the mod wheel, and the strongest pressure, move it (0..1; -1 = not)
};

inline void marks (float* to, int source, float amount)
{
    std::fill_n (to, specs().size(), -1.0f);
    if (amount < 0.001f)
        return;
    mug::eachMovedControl (source, &valueOf, [&] (const char* pid, float route, const mug::Moved& moved)
    {
        auto& p = *plugin().params.find (pid);
        to[indexOf (pid)] = p.toNormalized ((float) std::clamp (moved (p.getValue(), amount * route), (double) p.minValue(), (double) p.maxValue()));
    });
}

// Voice.h's sum of octaves, from the newest note's own source values
inline float filterNow (const mug::Engine& e)
{
    using namespace mug;
    auto source = [&e] (int s) { return e.modSourceDisplay[s].load (std::memory_order_relaxed); };
    float octaves = 0.0f, contourScale = 1.0f;
    for (int s = 0; s < mod::numSrc; ++s)
    {
        const float depth = valueOf (mod::depthId (s));
        if (const char* cell = mod::cellId (s, mod::envAmt); cell != nullptr && s != mod::vel)
            contourScale += valueOf (cell) * depth * source (s);
        if (s == mod::fenv)
            continue;   // below, with its scale
        if (const char* cell = mod::cellId (s, mod::cutoff))
            octaves += valueOf (cell) * depth * source (s) * (s == mod::key ? 4.0f : 3.0f);   // key: 48 keys = 4 octaves
    }
    const float soft = valueOf (id::velFilterEnv) * valueOf (mod::depthId (mod::vel)) * (1.0f - source (mod::vel));
    octaves += valueOf (id::contour) * valueOf (mod::depthId (mod::fenv)) * 6.0f * source (mod::fenv) * (1.0f - soft) * std::max (0.0f, contourScale);
    return std::clamp (valueOf (id::cutoff) * std::exp2 (octaves), 10.0f, 22000.0f);
}
} // namespace touch

extern "C"
{
    // Once, at the start: every parameter (its place in the list is its number), the matrix, the factory presets in menu order.
    EMSCRIPTEN_KEEPALIVE const char* mugTouchInfo()
    {
        using namespace touch;
        static std::string json;
        json = "{\"params\":[";
        for (size_t i = 0; i < specs().size(); ++i)
        {
            const auto& s = specs()[i];
            const auto& p = param (i);
            json += std::string (i > 0 ? "," : "") + "{\"id\":" + quoted (s.id) + ",\"name\":" + quoted (s.name)
                    + ",\"def\":" + std::to_string (p.toNormalized (s.def))
                    + ",\"zero\":" + std::to_string (s.min < 0.0f ? p.toNormalized (0.0f) : 0.0f)
                    + ",\"both\":" + (s.min < 0.0f && s.id != std::string_view (mug::id::volume) ? "true" : "false")
                    + ",\"choices\":" + (s.kind == mug::ParamSpec::Kind::toggle ? std::string ("[\"Off\",\"On\"]")
                                                                                : array (s.choices, [] (const auto& c) { return quoted (c); })) + "}";
        }
        json += "],\"sources\":" + array (mug::mod::srcName, [] (const char* n) { return quoted (n); })
                + ",\"destinations\":" + array (mug::mod::dstName, [] (const char* n) { return quoted (n); }) + ",\"cells\":[";
        for (int s = 0; s < mug::mod::numSrc; ++s)
        {
            json += s > 0 ? ",[" : "[";
            for (int d = 0; d < mug::mod::numDst; ++d)
            {
                const char* cell = mug::mod::cellId (s, d);
                json += (d > 0 ? "," : "") + std::to_string (cell != nullptr ? indexOf (cell) : -1);
            }
            json += "]";
        }
        json += "],\"depths\":[";
        for (int s = 0; s < mug::mod::numSrc; ++s)
            json += (s > 0 ? "," : "") + std::to_string (indexOf (mug::mod::depthId (s)));
        json += "],\"presets\":" + array (mug::presetCategories(), [] (const std::string& category)
        {
            return "{\"category\":" + quoted (category) + ",\"items\":" + array (mug::presetMenuOrder (category), [] (int i)
            {
                return "[" + std::to_string (i) + "," + quoted (mug::factoryPresets()[(size_t) i].name) + "]";
            }) + "}";
        }) + "}";
        return json.c_str();
    }

    // Every parameter's value now: all as 0..1, then all as plain values (Hz, seconds, ...).
    EMSCRIPTEN_KEEPALIVE float* mugTouchValues()
    {
        static std::vector<float> v (touch::specs().size() * 2);
        const size_t n = touch::specs().size();
        for (size_t i = 0; i < n; ++i)
        {
            v[i] = touch::param (i).getNormalized();
            v[n + i] = touch::param (i).getValue();
        }
        return v.data();
    }

    EMSCRIPTEN_KEEPALIVE const char* mugParamText (int i)
    {
        static std::string text;
        text = touch::valid (i) ? touch::param ((size_t) i).valueToText (touch::param ((size_t) i).getValue()) : std::string();
        return text.c_str();
    }

    EMSCRIPTEN_KEEPALIVE void mugSetParam (int i, float normalized)
    {
        if (touch::valid (i))
            touch::param ((size_t) i).setNormalized (std::clamp (normalized, 0.0f, 1.0f));
    }

    // What the page's moving pictures show (touch::Live).
    EMSCRIPTEN_KEEPALIVE float* mugTouchLive()
    {
        using namespace touch;
        static std::vector<float> v ((size_t) perParam + specs().size() * 2);
        constexpr auto relaxed = std::memory_order_relaxed;
        const auto& e = plugin().getEngine();
        for (int k = 0; k < 2; ++k)
        {
            v[(size_t) (stage + k)] = (float) e.envelopeDisplay.stage[k].load (relaxed);
            v[(size_t) (level + k)] = e.envelopeDisplay.level[k].load (relaxed);
            v[(size_t) (progress + k)] = e.envelopeDisplay.progress[k].load (relaxed);
        }
        for (int m = 0; m < mug::Engine::numMeters; ++m)
            v[(size_t) (meters + m)] = e.mixerDisplay[m].load (relaxed);
        v[wheel] = e.modWheelDisplay.load (relaxed);
        v[bend] = e.bendDisplay.load (relaxed);
        float strongest = 0.0f;   // of the keys held down, as the panel's marks
        int voices = 0;
        for (int i = 0; i < mug::Engine::numVoices; ++i)
        {
            const int s = e.voiceMonitor.state[i].load (relaxed);
            if (s != 0) ++voices;
            if (s == 1) strongest = std::max (strongest, e.voiceMonitor.pressure[i].load (relaxed));
        }
        v[pressure] = strongest;
        v[sounding] = (float) voices;
        v[cutoffNow] = voices > 0 ? touch::filterNow (e) : 0.0f;
        v[lfo1Now] = e.modSourceDisplay[mug::mod::lfo1].load (relaxed);
        v[lfo2Now] = e.modSourceDisplay[mug::mod::lfo2].load (relaxed);
        marks (v.data() + perParam, mug::mod::wheel, v[wheel]);
        marks (v.data() + perParam + specs().size(), mug::mod::press, strongest);
        return v.data();
    }

    // The notes the pitch wheel plays in SCALE ("C Ionian") and ARP ("C E G B") mode.
    EMSCRIPTEN_KEEPALIVE const char* mugWheelNotes()
    {
        static std::string text;
        const auto& e = plugin().getEngine();
        const int chord = e.chordDisplay.load(), scale = e.scaleDisplay.load();
        text = touch::valueOf (mug::id::bendMode) > 2.5f
                   ? mug::scales::chordNotes ((uint16_t) (chord & 0x0FFF), std::clamp (chord / 4096, 0, 11))
                   : mug::scales::Scale { std::clamp (scale / 8, 0, 11), std::clamp (scale % 8, 0, mug::scales::numModes - 1) }.name();
        return text.c_str();
    }

    // Presets. A User preset is a file in the page's home folder, as on the Mac.
    EMSCRIPTEN_KEEPALIVE void mugChooseProgram (int index) { plugin().setCurrentProgram (index); }
    EMSCRIPTEN_KEEPALIVE const char* mugUserPresets()
    {
        static std::string json;
        json = touch::array (mug::ms::UserPresetFiles::names(), [] (const std::string& n) { return touch::quoted (n); });
        return json.c_str();
    }
    EMSCRIPTEN_KEEPALIVE int mugLoadUser (const char* name) { return plugin().loadUserPreset (name) ? 1 : 0; }
    EMSCRIPTEN_KEEPALIVE int mugSaveUser (const char* name) { return plugin().saveUserPreset (name) ? 1 : 0; }
    EMSCRIPTEN_KEEPALIVE int mugDeleteUser (const char* name)
    {
        if (! mug::ms::UserPresetFiles::remove (name))
            return 0;
        plugin().forgetUserPreset (name);
        return 1;
    }
}
