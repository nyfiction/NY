#include "Arrange.h"
#include "JungEngine.h"
#include "Engine/Velocity.h"
#include "VoiceRoles.h"
#include "SampleNames.h"
#include "KitStore.h"
#include "BassKits.h"
#include "Bundle.h"
#include "State.h"
#include "Presets.h"
#include "Text.h"
#include "Platform/MidiInputs.h"
#include <cmath>

namespace jung
{
namespace
{
    // 1.7.2: the jungle Groove's names renamed (Amen -> Amino, the owner's decision). Only the factory names: a pattern
    // name the user typed stays as it is.
    std::string renamedJungleNames (std::string json)
    {
        static constexpr std::pair<const char*, const char*> names[] {
            { "\"Jungle (Amen-style)\"",       "\"Amino Jungle\"" },
            { "\"Verse 1 - Amen\"",            "\"Verse 1 - Amino\"" },
            { "\"Verse 2 - Amen + Break\"",    "\"Verse 2 - Amino + Break\"" },
            { "\"Verse 3 - Amen + Hats\"",     "\"Verse 3 - Amino + Hats\"" },
            { "\"Verse 4 - Stripped Amen\"",   "\"Verse 4 - Stripped Amino\"" },
            { "\"Chorus 1 - Busy Amen\"",      "\"Chorus 1 - Busy Amino\"" } };
        for (const auto& [before, now] : names)
            json = text::replaced (json, before, now);
        return json;
    }
}

namespace json = samplecore::json;

namespace
{
    // Floats too small to matter are flushed to zero while a block renders (decaying tails would otherwise slow
    // down), as every audio host expects of a plug-in.
    struct FlushDenormals
    {
#if defined (__aarch64__)
        uint64_t saved = 0;
        FlushDenormals()
        {
            saved = __builtin_arm_rsr64 ("fpcr");
            __builtin_arm_wsr64 ("fpcr", saved | (1ull << 24));
        }
        ~FlushDenormals() { __builtin_arm_wsr64 ("fpcr", saved); }
#endif
    };

    template <typename T>
    bool inRange (T v, T n) { return v >= T() && v < n; }

    int roundHalfEven (float x) { return (int) std::nearbyint ((double) x); }

    // Two floats count as the same when they differ by no more than rounding would make them.
    bool nearlyEqual (float a, float b)
    {
        if (! (std::isfinite (a) && std::isfinite (b)))
            return a == b;
        const float diff = std::abs (a - b);
        return diff <= std::numeric_limits<float>::min()
            || diff <= std::numeric_limits<float>::epsilon() * std::max (std::abs (a), std::abs (b));
    }

    // The settings an imported recording starts with: a plain sampled bass, everything open (its takes are already tuned
    // and levelled, -1 dBFS like the owner's fretless zone files).
    const std::vector<std::pair<const char*, float>> importBassSettings {
        { "bass_mode", 1.0f }, { "bass_level", -15.0f }, { "bass_attack", 1.0f }, { "bass_decay", 2500.0f },
        { "bass_sustain", 0.9f }, { "bass_release", 80.0f }, { "bass_glide", 50.0f }, { "bass_cutoff", 20000.0f },
        { "bass_vel", 0.4f }, { "bass_comp", -16.0f }, { "bass_duck", 0.2f } };

    // A JSON number as a float (any other value: not a number).
    double numberOrNan (const json::Value& v)
    {
        return v.isNumber() ? v.number() : std::nan ("");
    }
}

//==============================================================================
// The master volume's glide

void JungEngine::GainGlide::setTarget (float v)
{
    if (nearlyEqual (v, target))
        return;
    if (rampSamples <= 0)
    {
        setNow (v);
        return;
    }
    target = v;
    countdown = rampSamples;
    step = std::exp ((std::log (std::abs (target)) - std::log (std::abs (current))) / (float) countdown);
}

float JungEngine::GainGlide::skip (int n)
{
    if (n >= countdown)
    {
        setNow (target);
        return target;
    }
    current *= (float) std::pow (step, n);
    countdown -= n;
    return current;
}

//==============================================================================

JungEngine::JungEngine (ParamPort& params, bool onlyBass)
    : bassOnly (onlyBass), port (params)
{
    for (const auto& g : presetGroups())   // 0.79.0: the preset keyboard's order = the window's menu
        for (const auto* name : g.presets)
            if (const int i = presetIndex (name); i >= 0 && menuOrderCount < (int) menuOrder.size())
                menuOrder[(size_t) menuOrderCount++] = i;
    selectFactoryGroove (factoryGrooves().front().id);   // the first factory Groove
    variationStores.set (std::make_unique<VariationStore> (newInstanceSeed()));
    launcher.getPlayer().setVariations (&variations);

    // A new Jung is preset 0, "Flats Push" (0.109.0; "Fretless Push" 0.105.0-0.108.0, "Pushy" before). A song restore
    // replaces it with what the song saved.
    applyPreset (0, false);   // (a new store has nothing to clear)
    if (bassOnly)   // JungBass knows bass kits, not presets (the owner, 2026-12-30)
        applyBassKit (bassKitsByCategory().front()->id);
    resetPresetKeys();
    resetPresetKeys2();   // 0.79.1 (the menu order is built above)
    updateNoteMap();
}

JungEngine::~JungEngine()
{
    deviceListener.reset();   // stop listening before anything it reports into goes
}

bool JungEngine::selectFactoryGroove (const std::string& id)
{
    const auto* g = findFactoryGroove (id);
    std::string error;
    const bool ok = g != nullptr && grooves.setFromJson (g->json, error);
    if (ok)
        grooveEdited = false;
    return ok;
}

// Applies a factory preset (message thread / host): defaults first, then the preset's settings,
// kit and Groove. A voice whose sample isn't installed (e.g. only the plugin was copied) plays its
// synth sound instead, so a preset is never silent.
void JungEngine::applyPreset (int index, bool clearStoredVariations)
{
    const auto& list = factoryPresets();
    if (! inRange (index, (int) list.size()))
        return;
    const auto& preset = list[(size_t) index];

    const auto& table = params::table();
    for (int i = 0; i < (int) table.size(); ++i)
    {
        const auto& pid = table[(size_t) i].id;
        if (pid != id::outputMode      // OUTPUTS is the host setup, not the preset's
            && pid != id::presetKeys   // nor is SWITCHING
            && pid != id::endOnOne     // nor "1st" (0.61.0)
            && pid != id::masterPush && pid != id::masterPushBy   // nor MASTER VELOCITY (1.9.0)
            && pid != id::pressTriplets && pid != id::pressVelocity && pid != id::pressIntensity   // nor what aftertouch adds (1.10.0)
            && pid != id::varFills     // nor FILLS (1.10.0)
            && ! id::isNotesChoice (pid)   // nor GROOVE / NOTES and its keys (1.11.0)
            && ! id::jungbass::isOne (pid) // nor how JungBass is played
            && ! id::bass::isPlayingChoice (pid))  // nor the bass's Latch / Hold, pitch wheel
            port.setDefault (i);
    }
    for (const auto& [paramId, value] : preset.globals)
        port.setReal (paramId, value);

    // 0.112.0: the preset names its drum kit AND its bass kit (no longer the drum kit's default bass)
    if (const auto* presetKit = findFactoryKit (preset.kit))
        applyFactoryKit (*presetKit, preset.bassKit == nullptr);
    if (preset.bassKit != nullptr)
        applyBassKit (preset.bassKit);
    if (! preset.voiceSettings.empty())   // 1.8.0: the preset's own velocities, part of its kit as applied
    {
        for (const auto& [paramId, value] : preset.voiceSettings)
            port.setReal (paramId, value);
        setKitState (getKitId());
    }
    if (! preset.bassSettings.empty() || bassOnly)   // 0.98.0: the preset's own bass settings, part of its bass kit as applied
    {
        for (const auto& [paramId, value] : preset.bassSettings)
            port.setReal (paramId, value);
        foldMaster();
        setBassKitState (getBassKitId(), getKitBassKitId());
    }

    selectFactoryGroove (preset.groove);
    if (clearStoredVariations)
        clearAllVariations();   // they belong to the previous Groove
    currentPreset = index;
    ++presetSerial;
}

// JungBass has no MASTER: the preset's goes into the bass's LEVEL, so the bass is as loud as in Jung (1.11.0).
void JungEngine::foldMaster()
{
    if (! bassOnly)
        return;
    const int level = params::indexOf (id::bass::level), master = params::indexOf (id::masterVolume);
    port.setReal (level, port.real (level) + port.real (master));
    port.setReal (master, 0.0f);
}

int JungEngine::numPrograms() const
{
    return bassOnly ? (int) bassKitsByCategory().size() : (int) factoryPresets().size();
}

void JungEngine::selectProgram (int index)
{
    if (bassOnly)   // JungBass: the host's preset menu lists the bass kits
    {
        if (index == currentProgram() || ! inRange (index, numPrograms()))
            return;
        applyBassKit (bassKitsByCategory()[(size_t) index]->id);
        if (onPresetChanged)
            onPresetChanged();
        return;
    }
    if (index == currentPreset.load())
        return;   // hosts may re-select the current preset when restoring: never reset a song
    applyPreset (index);
    if (onPresetChanged)
        onPresetChanged();
}

std::string JungEngine::programName (int index) const
{
    if (bassOnly)
        return inRange (index, numPrograms()) ? std::string (bassKitsByCategory()[(size_t) index]->name) : std::string();
    const auto& list = factoryPresets();
    return inRange (index, (int) list.size()) ? std::string (list[(size_t) index].name) : std::string();
}

//==============================================================================
// Kits

namespace
{
    // Calls fn (suffix, index) for every parameter of voice v ("v3_level" -> "level").
    template <typename Fn>
    void forEachVoiceParam (int v, Fn&& fn)
    {
        const auto& table = params::table();
        std::string suffix;
        for (int i = 0; i < (int) table.size(); ++i)
            if (params::isVoiceParam (table[(size_t) i], v, &suffix))
                fn (suffix, i);
    }

    // Calls fn (suffix, index) for every bass parameter that is the sound (not a playing choice).
    template <typename Fn>
    void forEachBassSoundParam (Fn&& fn)
    {
        const auto& table = params::table();
        std::string suffix;
        for (int i = 0; i < (int) table.size(); ++i)
            if (params::isBassParam (table[(size_t) i], &suffix) && ! id::bass::isPlayingChoice (table[(size_t) i].id))
                fn (suffix, i);
    }
}

void JungEngine::applyFactoryKit (const Kit& factoryKit, bool withBass)
{
    if (! bassOnly)
        setSounds ({});   // 1.12.0: the last kit's, before its voices change
    for (int v = 0; v < (bassOnly ? 0 : numVoices); ++v)   // (JungBass loads no drums)
    {
        forEachVoiceParam (v, [this] (const std::string&, int i) { port.setDefault (i); });
        const auto& voice = factoryKit.voices[(size_t) v];
        for (const auto& [suffix, value] : voice.settings)
            port.setReal (voiceParamKey (v, suffix), value);
        // The kit's sample, else its fallback (e.g. when the kits made from imported samples
        // aren't installed), else the synth voice.
        std::string id;
        for (const char* candidate : { voice.sample, voice.fallback })
            if (id.empty() && candidate != nullptr && library.find (candidate).has_value())
                id = candidate;
        bool useSample = ! id.empty();
        samples.setSampleSync (v, id);
        if (samples.getStatus (v) != SampleManager::Status::ok)
            useSample = false;
        if (! factoryKit.sounds.empty() && voice.sample == nullptr)
            useSample = true;   // 1.12.0: a voice holding sounds, or a free one: no synth drum in its place
        port.setReal (voiceParamKey (v, id::mode), (float) (useSample ? VoiceMode::sample : VoiceMode::synth));
    }
    if (! bassOnly && ! factoryKit.sounds.empty())
        setSounds (factoryKit.sounds);
    else if (! bassOnly)   // 1.12.0: several sounds in a voice (Arrange.h)
    {
        std::array<std::string, numVoices> installed;
        for (int v = 0; v < numVoices; ++v)
            if (samples.getStatus (v) == SampleManager::Status::ok)
                installed[(size_t) v] = samples.getSampleId (v);
        if (auto arranged = arrange (factoryKit, installed, [this] (const std::string& id) { return library.find (id).has_value(); }))
        {
            for (int v = 0; v < numVoices; ++v)
                if (! arranged->own[(size_t) v])
                {
                    forEachVoiceParam (v, [this] (const std::string&, int i) { port.setDefault (i); });
                    for (const auto& [suffix, value] : { std::pair<const char*, float> { "level", 0.0f }, { "pan", 0.0f }, { "choke", 0.0f } })   // choke: 3 and 4 stop each other by default (two hi-hats)
                        port.setReal (voiceParamKey (v, suffix), value);
                    samples.setSampleSync (v, {});
                    port.setReal (voiceParamKey (v, id::mode), (float) VoiceMode::sample);
                }
            setSounds (std::move (arranged->sounds));
        }
    }
    if (withBass)
        applyBassPreset (factoryKitBass (factoryKit.id));
    applyAutoOutputs();
    setKitState (factoryKit.id);
    const std::string bassKit (factoryBassKitForKit (factoryKit.id));   // 0.93.0
    if (withBass)
        setBassKitState (bassKit, bassKit);
    else
        setKitBassPointer (bassKit);   // 0.112.0: the bass stays as it is; "Kit's own bass" now means this kit's
}

void JungEngine::setKitBassPointer (const std::string& kitPointer)
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    kitBassKitId = kitPointer;
}

// The kit's bass (0.29.0): every bass parameter (but Latch / Hold) to its default, then the kit's
// settings and sample. A sample bass whose sample isn't installed plays its synth settings.
void JungEngine::applyBassPreset (const VoicePreset& preset)
{
    forEachBassSoundParam ([this] (const std::string&, int i) { port.setDefault (i); });
    for (const auto& [pid, value] : preset.settings)
        port.setReal (pid, value);
    std::string id;
    for (const char* candidate : { preset.sample, preset.fallback })
        if (id.empty() && candidate != nullptr && library.find (candidate).has_value())
            id = candidate;
    samples.setSampleSync (SampleManager::bassSlot, id);
    if (id.empty() || samples.getStatus (SampleManager::bassSlot) != SampleManager::Status::ok)
        port.setReal (id::bass::mode, (float) VoiceMode::synth);
}

int JungEngine::bassNoteForPreview (const BassStep& step, const Pattern& pattern) const
{
    const int t = uiTonality.load();
    const int root = t >= 0 ? t / 16 : 0;
    const auto scale = t >= 0 && t % 16 != 15 ? (Scale) (t % 16) : pattern.bassScale;
    return bassNoteFor (step, root, scale, pattern.bassLow);
}

// 0.108.0: by the voice's role (VoiceRoles.h: 1 kicks, 2 snares, 3 hi-hats, 4 cymbals, 6 toms, else its own output),
// was voice n on output n. Main when the host can't play that output.
int JungEngine::autoOutputFor (int voice) const
{
    if (! isMultiOutput())
        return 0;
    const auto* mode = port.realValue (params::indexOf (voiceParamKey (voice, id::mode)));
    const bool sample = mode != nullptr && (int) std::lround (mode->load()) == (int) VoiceMode::sample;
    auto role = voiceRole (voice, sample ? samples.getSampleId (voice) : std::string());
    if (const auto own = soundsOfVoice (voice); sample && ! own.empty())
    {   // 1.12.0: by the first sound. Cymbals apart from the ride keep the voice's own output, where nothing else plays
        const auto list = getSounds();
        role = voiceRole (voice, list[(size_t) own.front()].sample);
        auto isRide = [] (const Sound& s) { return s.kind == "ride" || s.kind == "rideBell"; };
        if (role == VoiceRole::cymbal && std::none_of (own.begin(), own.end(), [&] (int k) { return isRide (list[(size_t) k]); })
            && std::any_of (list.begin(), list.end(), isRide))
            role = VoiceRole::other;
    }
    const int out = roleOutput (role, voice);
    if (out <= 0 || out >= numOutputBuses)
        return 0;
    return busUsable (out) ? out : 0;
}

// Stereo or multi-output: the OUTPUTS switch (0.23.0). Logic's Stereo and Multi-Output versions
// look the same from inside an AU (Logic sets the same formats on every bus and pulls all of them in both, measured
// in 0.22.0), so the user says which.
bool JungEngine::isMultiOutput() const
{
    return reader.multiOutput();
}

void JungEngine::applyAutoOutputs()
{
    for (int v = 0; v < numVoices; ++v)
    {
        autoOutputs[(size_t) v] = autoOutputFor (v);
        port.setReal (voiceParamKey (v, id::output), (float) autoOutputs[(size_t) v]);
    }
    outputsAuto = true;
}

// The 30 Hz work (message thread).
void JungEngine::tick()
{
    followOutputMode();
    if (! bassOnly)
        updateKeyboards();
    applyPendingPresetKey();
    updateNoteMap();
}

// The host changed the outputs, or (tick) the OUTPUTS switch moved.
// - A switch between Stereo and Multi re-routes every voice: all on Main, or each on its role's output.
// - Any other change (e.g. a host enabling buses after the constructor) follows only while the
//   outputs are still as Jung set them, not after they were set by hand or by a song.
void JungEngine::followOutputMode()
{
    if (const bool multi = isMultiOutput(); multi != wasMultiOutput)
    {
        wasMultiOutput = multi;
        applyAutoOutputs();
        return;
    }
    if (! outputsAuto)
        return;
    for (int v = 0; v < numVoices; ++v)
    {
        const int i = params::indexOf (voiceParamKey (v, id::output));
        if (i < 0 || roundHalfEven (port.real (i)) != autoOutputs[(size_t) v])
        {
            outputsAuto = false;   // someone chose an output: leave the routing alone
            return;
        }
    }
    applyAutoOutputs();
}

//==============================================================================
// Two keyboards (0.79.0)

double JungEngine::nowMs()
{
    return platform::millisecondsNow();
}

void JungEngine::testDeviceNote (const std::string& device, int note, int channel, double ms)
{
    const std::lock_guard<std::mutex> sl (deviceNoteLock);
    if (deviceNotes.size() < 512)
        deviceNotes.push_back ({ device, note, channel, ms });
}

int JungEngine::numPresetKeyboardKeys() const
{
    return std::min (maxPresetKeyboardKeys, (int) factoryPresets().size());
}

int JungEngine::presetForPresetKeyboardNote (int note) const
{
    return getPresetForKey2 (note - presetKeyboardLow);   // below C2 or past the list: nothing
}

int JungEngine::getPresetForKey2 (int key) const
{
    return inRange (key, numPresetKeyboardKeys()) ? presetKeyTable2[(size_t) key].load() : -1;
}

void JungEngine::setPresetForKey2 (int key, int preset)
{
    if (! inRange (key, numPresetKeyboardKeys()))
        return;
    if (! inRange (preset, (int) factoryPresets().size()))
        preset = -1;
    if (preset >= 0)
        for (int k = 0; k < numPresetKeyboardKeys(); ++k)
            if (k != key && presetKeyTable2[(size_t) k].load() == preset)
                presetKeyTable2[(size_t) k] = presetKeyTable2[(size_t) key].load();   // no preset on two keys: swap
    presetKeyTable2[(size_t) key] = preset;
}

void JungEngine::resetPresetKeys2()
{
    // 0.80.0: from C2 up, every preset in the preset menu's order (category by category); 0.79.1 put the main table on
    // C2..B2 first.
    const int n = numPresetKeyboardKeys();
    std::array<bool, 256> used {};
    int k = 0;
    for (int i = 0; i < menuOrderCount && k < n; ++i)
        if (const int p = menuOrder[(size_t) i]; ! used[(size_t) p])
        {
            used[(size_t) p] = true;
            presetKeyTable2[(size_t) k++] = p;
        }
    for (; k < maxPresetKeyboardKeys; ++k)
        presetKeyTable2[(size_t) k] = -1;
}

void JungEngine::setSecondKeyboard (bool on)
{
    secondKeyboardOn.store (on);
    updateKeyboards();
}

void JungEngine::swapKeyboards()
{
    keyboardCards.push_back (keyboardRoles.swap());
    updateKeyboards();
}

std::vector<KeyboardRoles::Card> JungEngine::takeKeyboardCards()
{
    auto out = std::move (keyboardCards);
    keyboardCards.clear();
    return out;
}

void JungEngine::updateKeyboards()
{
    const bool want = secondKeyboardOn.load() && keyboardRoles.needsListening();
    identifyingKeyboards.store (want);
    const double now = nowMs();
    if (want && allowDeviceListening)
    {
        // (re)open the inputs; every 2 s look for a keyboard plugged in meanwhile
        if (deviceListener == nullptr
            || (now - deviceListOpenedMs > 2000.0 && MidiInputWatcher::deviceCount() != deviceListener->count()))
        {
            deviceListener.reset();
            deviceListener = std::make_unique<MidiInputWatcher> ([this] (const std::string& device, int note, int channel, double ms)
                                                                 { testDeviceNote (device, note, channel, ms); });
            deviceListOpenedMs = now;
        }
    }
    else if (deviceListener != nullptr)
        deviceListener.reset();

    // Match the notes Logic handed over to the devices that sent them: the same note within a moment, the same channel
    // preferred (0.84.0: else any channel: Logic re-sends every key on one channel when the track's MIDI Out Channel is a
    // number, e.g. an MPE keyboard's). A note of Logic's waits up to 0.7 s for its device's copy (0.84.0: before, one
    // that came first was dropped); none by then = a keyboard Jung can't see (KeyboardRoles::unseen).
    std::vector<HostNote> hosts;
    hosts.swap (pendingHostNotes);
    {
        const uint32_t end = hostNoteWrite.load (std::memory_order_acquire);
        uint32_t at = hostNoteRead.load (std::memory_order_relaxed);
        for (; at != end; ++at)
            hosts.push_back (hostNotes[at % hostNotes.size()]);
        hostNoteRead.store (at, std::memory_order_release);
    }
    std::vector<DeviceNote> devices;
    {
        const std::lock_guard<std::mutex> sl (deviceNoteLock);
        devices.swap (deviceNotes);
    }
    const int firstPreset = getPresetForKey2 (0);
    const std::string first = firstPreset >= 0 ? std::string (factoryPresets()[(size_t) firstPreset].name) : std::string ("(none)");
    for (const auto& h : hosts)
    {
        int best = -1;
        double bestScore = 1.0e9;
        for (size_t i = 0; i < devices.size(); ++i)
        {
            const auto& d = devices[i];
            const double gap = h.ms - d.ms;   // Logic hands a live note over a little after the device sent it
            if (d.note == h.note && gap > -100.0 && gap < 600.0)
                if (const double score = std::abs (gap) + (d.channel == h.channel ? 0.0 : 10000.0); score < bestScore)
                {
                    best = (int) i;
                    bestScore = score;
                }
        }
        if (best < 0)
        {
            if (now - h.ms < 700.0 && h.ms <= now)
                pendingHostNotes.push_back (h);   // its device's copy may still come
            else if (want)
                keyboardRoles.unseen (h.channel);
            continue;
        }
        if (want)
            if (auto card = keyboardRoles.observe (devices[(size_t) best].device, h.channel, first))
                keyboardCards.push_back (*card);
        devices.erase (devices.begin() + best);
    }
    if (! want)
        pendingHostNotes.clear();
    {
        const std::lock_guard<std::mutex> sl (deviceNoteLock);   // device notes not matched yet wait up to 2 s for Logic's copy
        for (auto& d : devices)
            if (now - d.ms < 2000.0 || d.ms > now)
                deviceNotes.push_back (std::move (d));
    }
    if (keyboardCards.size() > 4)
        keyboardCards.erase (keyboardCards.begin(), keyboardCards.end() - 4);
    presetChannelMask.store (keyboardRoles.routingMask());
    identifyingKeyboards.store (secondKeyboardOn.load() && keyboardRoles.needsListening());
}

//==============================================================================
// Preset keys (0.27.0)

int JungEngine::getPresetForKey (int key) const
{
    return inRange (key, (int) numPresetKeys) ? presetKeyTable[(size_t) key].load() : -1;
}

void JungEngine::setPresetForKey (int key, int preset)
{
    if (! inRange (key, (int) numPresetKeys))
        return;
    if (! inRange (preset, (int) factoryPresets().size()))
        preset = -1;
    if (preset >= 0)
        for (int k = 0; k < numPresetKeys; ++k)
            if (k != key && presetKeyTable[(size_t) k].load() == preset)
                presetKeyTable[(size_t) k] = presetKeyTable[(size_t) key].load();   // no preset on two keys: swap
    presetKeyTable[(size_t) key] = preset;
}

void JungEngine::resetPresetKeys()
{
    // 1.1.4: the owner's order (was key k = preset k)
    for (int k = 0; k < numPresetKeys; ++k)
        presetKeyTable[(size_t) k] = defaultPresetKeyOrder()[(size_t) k];
}

void JungEngine::applyPendingPresetKey()
{
    // 0.79.0: a key on the preset keyboard: the preset itself
    if (const int preset = pendingPresetIndex.exchange (-1); preset >= 0 && preset != currentPreset.load())
    {
        applyPreset (preset);
        if (onPresetChanged)
            onPresetChanged();
    }
    const int key = pendingPresetKey.exchange (-1);
    if (key < 0)
        return;
    const int preset = getPresetForKey (key);
    if (preset < 0 || preset == currentPreset.load())
        return;   // an empty key, or the preset already loaded (pressing it again keeps your edits)
    applyPreset (preset);
    if (onPresetChanged)
        onPresetChanged();
}

//==============================================================================
// User kits

void JungEngine::applyKitVoices (const json::Value& voices, bool withBass)
{
    // 0.29.0: the bass is a 9th entry, its params by suffix ("level" = bass_level). A kit saved
    // before has none: the default bass. 0.112.0: only when the bass comes with it (a bundle), not from the KIT menu.
    const auto count = voices.isList() ? voices.size() : 0;
    if (withBass)
        applyBassEntry (count > (size_t) numVoices ? voices.at (numVoices) : json::Value());
    setSounds ({});   // 1.12.0
    for (int v = 0; v < numVoices; ++v)
    {
        const auto voice = (size_t) v < count ? voices.at ((size_t) v) : json::Value();
        const auto saved = voice.get ("params");
        forEachVoiceParam (v, [&] (const std::string& suffix, int i)
        {
            const double x = numberOrNan (saved.get (suffix));
            if (std::isfinite (x))
                port.setReal (i, (float) x);
            else
                port.setDefault (i);
        });
        const auto id = currentSampleId (voice.get ("sample").text());
        samples.setSampleSync (v, id.empty() || state::isValidSampleId (id) ? id : std::string());
    }
    if (auto own = soundsOfVoices (voices); ! own.empty())
        setSounds (std::move (own));
}

void JungEngine::applyBassEntry (const json::Value& b)
{
    const auto saved = b.get ("params");
    forEachBassSoundParam ([&] (const std::string& suffix, int i)
    {
        const double x = numberOrNan (saved.get (suffix));
        if (std::isfinite (x))
            port.setReal (i, (float) x);
        else
            port.setDefault (i);
    });
    const auto id = currentSampleId (b.get ("sample").text());   // user kits from before 0.47.0
    samples.setSampleSync (SampleManager::bassSlot, id.empty() || state::isValidSampleId (id) ? id : std::string());
}

bool JungEngine::applyKit (const std::string& id, bool withBass)
{
    if (const auto* factoryKit = findFactoryKit (id.c_str()))
    {
        applyFactoryKit (*factoryKit, withBass);
        return true;
    }
    for (const auto& k : listUserKits())
        if (k.id == id)
        {
            applyKitVoices (k.voices, withBass);
            applyAutoOutputs();   // the host's outputs, not the ones the kit was saved with
            setKitState (k.id);
            if (! withBass)   // 0.112.0: the bass stays as it is
            {
                setKitBassPointer (k.bassKit);
                return true;
            }
            setBassKitState ({}, k.bassKit);
            if (! k.bassKit.empty())   // 0.93.0: its bass kit (else its own saved bass, applied above)
                applyBassKit (k.bassKit);
            return true;
        }
    return false;
}

json::Value JungEngine::captureKit (bool withOutputs) const
{
    auto voices = json::Value::list();
    const auto list = getSounds();
    for (int v = 0; v < numVoices; ++v)
    {
        auto values = json::Value::object();
        forEachVoiceParam (v, [&] (const std::string& suffix, int i)
        {
            if (withOutputs || suffix != id::output)
                values.set (suffix, (double) port.real (i));
        });
        auto voice = json::Value::object();
        voice.set ("sample", const_cast<JungEngine&> (*this).samples.getSampleId (v));
        voice.set ("params", values);
        if (const auto own = soundsJsonOf (list, v); own.size() > 0)   // 1.12.0
            voice.set ("sounds", own);
        voices.add (voice);
    }
    // 0.29.0: the bass (9th entry), its params by suffix; Latch / Hold is a playing choice, not the sound.
    auto values = json::Value::object();
    forEachBassSoundParam ([&] (const std::string& suffix, int i) { values.set (suffix, (double) port.real (i)); });
    auto bassEntry = json::Value::object();
    bassEntry.set ("sample", const_cast<JungEngine&> (*this).samples.getSampleId (SampleManager::bassSlot));
    bassEntry.set ("params", values);
    voices.add (bassEntry);
    return voices;
}

std::string JungEngine::drumsSnapshot() const
{
    const auto voices = captureKit (false);
    auto drums = json::Value::list();
    for (size_t v = 0; v < (size_t) numVoices && v < voices.size(); ++v)   // 0.93.0: the bass is its own kit's business
        drums.add (voices.at (v));
    return json::toText (drums, 15);
}

void JungEngine::setKitState (const std::string& id)
{
    const auto snapshot = drumsSnapshot();
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    kitId = id;
    kitSnapshot = snapshot;
}

std::string JungEngine::getKitId() const
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return kitId;
}

bool JungEngine::isKitEdited() const
{
    const auto now = drumsSnapshot();
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return ! kitId.empty() && now != kitSnapshot;
}

//==============================================================================
// 0.93.0: bass kits

json::Value JungEngine::captureBass() const
{
    const auto voices = captureKit (false);
    return voices.size() > (size_t) numVoices ? voices.at (numVoices) : json::Value();
}

void JungEngine::setBassKitState (const std::string& id, const std::string& kitPointer)
{
    const auto snapshot = json::toText (captureBass(), 15);
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    bassKitId = id;
    bassSnapshot = snapshot;
    kitBassKitId = kitPointer;
    const auto& list = bassKitsByCategory();
    for (size_t i = 0; i < list.size(); ++i)
        if (id == list[i]->id)
            bassKitProgram = (int) i;
}

std::string JungEngine::getBassKitId() const
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return bassKitId;
}

std::string JungEngine::getKitBassKitId() const
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return kitBassKitId;
}

bool JungEngine::isBassKitEdited() const
{
    const auto now = json::toText (captureBass(), 15);
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return now != bassSnapshot;
}

bool JungEngine::applyBassKit (const std::string& requested)
{
    const auto pointer = getKitBassKitId();
    auto id = requested;
    if (id.empty())   // the drum kit's own bass
    {
        if (! pointer.empty())
            id = pointer;
        else
        {
            for (const auto& k : listUserKits())
                if (k.id == getKitId())
                {
                    const auto& voices = k.voices;
                    applyBassEntry (voices.isList() && voices.size() > (size_t) numVoices ? voices.at (numVoices) : json::Value());
                    setBassKitState ({}, pointer);
                    return true;
                }
            return false;
        }
    }
    if (const auto* fb = findFactoryBassKit (id))
    {
        applyBassPreset (factoryBassKitPreset (*fb));
        if (bassOnly)   // JungBass: every kit about as loud (Jung's own levels stay)
        {
            const int level = params::indexOf (id::bass::level);
            port.setReal (level, port.real (level) + jungBassTrim (fb->id));
        }
        setBassKitState (id, pointer);
        return true;
    }
    for (const auto& b : listUserBassKits())
        if (b.id == id)
        {
            applyBassEntry (b.bass);
            setBassKitState (id, pointer);
            return true;
        }
    return false;
}

std::string JungEngine::saveBassKitAs (const std::string& name, std::string& error)
{
    const auto id = saveUserBassKit (name, captureBass(), error);
    if (! id.empty())
    {
        setBassKitState (id, getKitBassKitId());
        ++userBassKitRevision;
    }
    return id;
}

bool JungEngine::deleteBassKit (const std::string& id)
{
    if (! deleteUserBassKit (id))
        return false;
    if (getBassKitId() == id)
        setBassKitState ({}, getKitBassKitId());   // the bass stays as it is, no longer a kit's
    ++userBassKitRevision;
    return true;
}

std::string JungEngine::createBassKitFromSample (const std::string& sampleId, const std::string& name, std::string& error)
{
    applyBassPreset ({ sampleId.c_str(), importBassSettings, nullptr });
    if (samples.getSampleId (SampleManager::bassSlot) != sampleId
        || samples.getStatus (SampleManager::bassSlot) != SampleManager::Status::ok)
    {
        error = "the imported sample could not be loaded";
        return {};
    }
    return saveBassKitAs (name, error);
}

void JungEngine::beginImportPreview (std::unique_ptr<SampleData> zones)
{
    if (! importPreviewing)
    {
        importRestore = captureBass();
        importRestoreId = getBassKitId();
        importRestoreKitPointer = getKitBassKitId();
        importPreviewing = true;
    }
    forEachBassSoundParam ([this] (const std::string&, int i) { port.setDefault (i); });
    for (const auto& [pid, value] : importBassSettings)
        port.setReal (pid, value);
    samples.publishEdited (SampleManager::bassSlot, std::move (zones));
    auditionSlot.store (SampleManager::bassSlot);
}

void JungEngine::endImportPreview (bool keep)
{
    if (! importPreviewing)
        return;
    auditionSlot.store (-1);
    importPreviewing = false;
    if (! keep)
    {
        applyBassEntry (importRestore);   // reloads the bass's own sample
        setBassKitState (importRestoreId, importRestoreKitPointer);
    }
}

std::string JungEngine::saveKitAs (const std::string& name, std::string& error)
{
    // 0.93.0: the kit points to its bass kit unless the bass was changed since (then its own saved bass)
    const auto bassKit = isBassKitEdited() ? std::string() : getBassKitId();
    const auto id = saveUserKit (name, captureKit(), error, bassKit);
    if (! id.empty())
    {
        setKitState (id);
        setBassKitState (bassKit, bassKit);
        ++userKitRevision;
    }
    return id;
}

//==============================================================================
// Bundles (0.77.0)

bool JungEngine::exportBundle (const std::filesystem::path& dest, bool wholePreset, std::string& error)
{
    auto voices = captureKit (false);   // outputs belong to the host's setup
    if (bassOnly)   // 1.11.0: JungBass shares its bass
    {
        const auto bassEntry = captureBass();
        voices = json::Value::list();
        voices.add (bassEntry);
    }
    auto manifest = json::Value::object();
    manifest.set ("format", "jung-bundle");
    manifest.set ("version", 1);
    manifest.set ("kind", bassOnly ? "bass" : wholePreset ? "preset" : "kit");
    manifest.set ("name", jung::platform::utf8 (dest.stem()));
    manifest.set ("savedBy", JUNG_VERSION);
    manifest.set ("kit", voices);
    if (wholePreset && ! bassOnly)
        manifest.set ("state", xml::packedText (saveState()));
    std::vector<bundle::SampleToShip> ship;
    auto factory = json::Value::list();
    for (const auto& id : bundle::sampleIdsOf (voices))
    {
        if (id.rfind (SampleLibrary::userPrefix, 0) != 0)
        {
            factory.add (id);
            continue;
        }
        const auto info = library.find (id);
        if (! info)
        {
            error = "the user sample " + id.substr (id.find (':') + 1) + " is not on this Mac";
            return false;
        }
        auto entry = json::Value::object();
        auto ints = [] (const std::vector<int>& v) { auto a = json::Value::list(); for (int x : v) a.add (x); return a; };
        if (! info->markers.empty()) entry.set ("slices", ints (info->markers));
        if (! info->roots.empty()) entry.set ("roots", ints (info->roots));
        if (! info->articulations.empty()) entry.set ("articulations", ints (info->articulations));
        if (! info->strengths.empty())   // 1.8.0
        {
            auto list = json::Value::list();
            for (float x : info->strengths) list.add ((double) x);
            entry.set ("strengths", list);
        }
        if (info->articulationReach > 0.0f) entry.set ("articulationReach", info->articulationReach);
        writeZoneFields (entry, info->zoneScheme, info->kinds, info->chordNotes, info->heldChoice);   // 0.89.0
        if (info->bpm > 0.0) entry.set ("bpm", info->bpm);
        if (info->bars > 0) entry.set ("bars", info->bars);
        ship.push_back ({ id, info->file, entry });
    }
    manifest.set ("factorySamples", factory);
    return bundle::write (dest, manifest, ship, error);
}

static void reportBundled (const bundle::Contents& c, std::string& report)
{
    if (! c.installed.empty())
        report += " " + std::to_string (c.installed.size()) + (c.installed.size() == 1 ? " user sample" : " user samples") + " installed.";
    if (! c.reused.empty())
        report += " " + std::to_string (c.reused.size()) + " already here.";
    if (! c.remap.empty())
        report += " " + std::to_string (c.remap.size()) + " renamed (another sample had the name).";
    if (! c.missingFactory.empty())
        report += " Not on this Mac (update Jung): " + text::join (c.missingFactory, ", ") + ".";
}

bool JungEngine::importBundle (const std::filesystem::path& src, std::string& report, std::string& error)
{
    bundle::Contents c;
    if (! bundle::readAndInstall (src, library.getUserRoot(),
                                  [this] (const std::string& id) { return library.find (id).has_value(); }, c, error))
        return false;
    rescanUserSamples();
    const auto name = ! c.name.empty() ? c.name : jung::platform::utf8 (src.stem());
    const auto voices = bundle::remapVoices (c.manifest.get ("kit"), c.remap);
    std::string kitError;
    if (c.kind == "bass" || bassOnly)   // 1.11.0: a bass from JungBass; and JungBass takes only the bass of a kit or preset
    {
        const size_t at = c.kind == "bass" ? 0 : (size_t) numVoices;
        const auto id = voices.isList() && voices.size() > at ? saveUserBassKit (name, voices.at (at), kitError) : std::string();
        ++userBassKitRevision;
        if (id.empty() || ! applyBassKit (id))
        {
            error = "the bass could not be loaded" + (! kitError.empty() ? ": " + kitError : std::string());
            return false;
        }
        report = "Bass \"" + name + "\" loaded and saved as a user bass kit.";
        reportBundled (c, report);
        return true;
    }
    const auto kitIdSaved = saveUserKit (name, voices, kitError);
    ++userKitRevision;

    if (c.kind == "kit")
    {
        if (kitIdSaved.empty() || ! applyKit (kitIdSaved, true))   // an imported kit brings its bass
        {
            error = "the kit could not be loaded" + (! kitError.empty() ? ": " + kitError : std::string());
            return false;
        }
        report = "Kit \"" + name + "\" loaded and saved as a user kit.";
    }
    else
    {
        const auto state = xml::unpackedBytes (c.manifest.get ("state").text());
        if (! state || state->empty())
        {
            error = "the preset in this file is unreadable";
            return false;
        }
        auto tree = xml::fromBinary (state->data(), state->size());
        if (! tree)
        {
            error = "the preset in this file is unreadable";
            return false;
        }
        // The bundled samples' IDs on this Mac
        auto remapAttr = [&] (xml::Element* t)
        {
            if (t == nullptr)
                return;
            if (const auto it = c.remap.find (t->get (state::sampleAttr)); it != c.remap.end())
                t->set (state::sampleAttr, it->second);
        };
        if (auto* voicesNode = tree->child (state::voicesTag))
            for (auto& v : voicesNode->children)
                remapAttr (&v);
        remapAttr (tree->child (state::bassTag));
        if (auto* own = tree->child ("SOUNDS"))   // 1.12.0
        {
            auto list = soundsFromText (state::unpackText (own->get ("list")));
            for (auto& s : list)
                if (const auto it = c.remap.find (s.sample); it != c.remap.end())
                    s.sample = it->second;
            own->set ("list", state::packText (soundsToText (list)));
        }
        if (auto* kb = tree->child ("KEYBOARDS"))   // 0.79.0: the keyboards are this Mac's
            tree->children.erase (tree->children.begin() + (kb - tree->children.data()));
        std::array<int, maxPresetKeyboardKeys> keys2 {};                     // 0.79.1: and so is the preset keyboard's list
        for (int k = 0; k < maxPresetKeyboardKeys; ++k)
            keys2[(size_t) k] = presetKeyTable2[(size_t) k].load();
        const auto remapped = xml::toBinary (*tree);

        // This instance's own choices stay: OUTPUTS (the host's setup), preset switching and its key table.
        const float outMode = port.realValue (params::indexOf (id::outputMode))->load();
        const float presetKeysOn = port.realValue (params::indexOf (id::presetKeys))->load();
        const float masterPush = port.real (params::indexOf (id::masterPush)), masterPushBy = port.real (params::indexOf (id::masterPushBy));   // 1.9.0
        const char* const adds[] { id::pressTriplets, id::pressVelocity, id::pressIntensity, id::varFills };   // 1.10.0
        float addsOn[4];
        for (int i = 0; i < 4; ++i)
            addsOn[i] = port.real (params::indexOf (adds[i]));
        const char* const notes[] { id::playMode, id::noteHat, id::noteShank };   // 1.11.0
        float notesWere[3];
        for (int i = 0; i < 3; ++i)
            notesWere[i] = port.real (params::indexOf (notes[i]));
        const auto keysWere = noteOverrides;
        std::array<int, numPresetKeys> keys {};
        for (int k = 0; k < numPresetKeys; ++k)
            keys[(size_t) k] = getPresetForKey (k);
        loadState (remapped.data(), remapped.size());
        port.setReal (id::outputMode, outMode);
        port.setReal (id::masterPush, masterPush);
        port.setReal (id::masterPushBy, masterPushBy);
        for (int i = 0; i < 4; ++i)
            port.setReal (adds[i], addsOn[i]);
        for (int i = 0; i < 3; ++i)
            port.setReal (notes[i], notesWere[i]);
        noteOverrides = keysWere;
        mappedChoices = -1;   // (the kit may be the same)
        updateNoteMap();
        port.setReal (id::presetKeys, presetKeysOn);
        for (int k = 0; k < numPresetKeys; ++k)
            setPresetForKey (k, keys[(size_t) k]);
        for (int k = 0; k < maxPresetKeyboardKeys; ++k)
            presetKeyTable2[(size_t) k] = keys2[(size_t) k];

        report = "Preset \"" + name + "\" loaded; its kit is saved as a user kit";
        // An edited Groove (or one this Mac doesn't have) is kept as a user Groove too.
        const auto* groove = tree->child (state::grooveTag);
        const auto grooveId = groove != nullptr ? groove->get (state::idAttr) : std::string();
        bool known = false;
        for (const auto& g : listUserGrooves())
            known = known || g.id == grooveId;
        if (grooveEdited.load() || (grooveId.rfind ("user-", 0) == 0 && ! known))
        {
            auto grooveJson = groove != nullptr ? state::unpackText (groove->get (state::jsonGzAttr)) : std::string();
            if (grooveJson.empty() && groove != nullptr)
                grooveJson = groove->get (state::jsonAttr);
            std::string gError;
            if (auto model = GrooveModel::fromJson (grooveJson, gError))
            {
                model->name = name;
                if (! saveUserGroove (*model, gError).empty())
                {
                    ++userGrooveRevision;
                    report += ", its Groove as a user Groove";
                }
            }
        }
        report += ".";
    }
    reportBundled (c, report);
    return true;
}

//==============================================================================
// Grooves

bool JungEngine::selectUserGroove (const std::string& id)
{
    for (const auto& g : listUserGrooves())
        if (g.id == id)
        {
            std::string error;
            if (grooves.setFromJson (g.json, error))
            {
                grooveEdited = false;
                return true;
            }
        }
    return false;
}

bool JungEngine::applyGrooveEdit (const std::string& json, int changedPattern, std::string& error)
{
    if (! grooves.setFromJson (json, error))
        return false;
    grooveEdited = true;
    if (changedPattern == -1)
        clearAllVariations();
    else if (changedPattern >= 0)
        clearVariations (changedPattern);   // they were made from the old notes
    return true;
}

//==============================================================================
// Audio

void JungEngine::prepare (double sampleRate, int maxBlock)
{
    engineRate = sampleRate;
    internalSample = 0;
    blockStartSample = 0;
    keyDown.fill (false);
    numKeysDown = 0;
    liveTurn.fill (0);
    soundTurn.fill (0);
    soundSets.setAudioRunning (true);
    keyRouter.reset();
    keysQuietSince = std::numeric_limits<int64_t>::min() / 2;   // "long ago"
    clock.prepare (sampleRate);
    density.prepare (sampleRate);
    bassDensity.prepare (sampleRate);
    launcher.stopNow();
    grooves.setAudioRunning (true);
    variationStores.setAudioRunning (true);
    kit.prepare (sampleRate);
    bass.prepare ((float) sampleRate);
    bassKeys.reset();
    pitchWheel = 0.0f;                 // wheels start centred / untouched
    modWheel = 0;
    modWheelTouched = false;
    footPedal = -1;                    // 1.11.0
    hatWasOpen = false;
    heldBassCount = 0;
    for (auto& held : noteKeysHeld)
        held.store (0);
    notesNow = reader.notesMode();
    updateNoteMap();
    duckCurve.assign (bassOnly ? (size_t) std::max (1, maxBlock) : 0, 1.0f);   // JungBass
    sideLow.fill (0.0f);
    sideEnv = sidePull = 0.0f;
    keyPressureNow.fill (0.0f);
    sharedPressure = pressureSmooth = wheelSmooth = shapedBright = shapedLoud = 0.0f;
    reader.read (kitSettings);
    kit.setSettings (kitSettings);
    reader.read (bassSettings);
    bass.setSettings (bassSettings);
    masterGain.reset (sampleRate, 0.02);
    masterGain.setNow (std::max (1.0e-4f, dsp::dbToGain (reader.masterDb())));
    samples.setAudioRunning (true);
}

void JungEngine::release()
{
    samples.setAudioRunning (false);
    soundSets.setAudioRunning (false);
    grooves.setAudioRunning (false);
    variationStores.setAudioRunning (false);
}

// The mod wheel's groove intensity (0..1). Untouched (since the plugin started) = as written.
// 0.46.0: Up = busier is the only behaviour (the user's choice); the parameter is just on/off, and
// "Both ways" (index 2, from older songs) plays as Up. At or below 1 % of the wheel (values 0..1)
// nothing happens, so a keyboard whose wheel rests a value or two above 0 plays as written.
float JungEngine::modWheelIntensity() const
{
    if (reader.modWheelMode() == 0 || ! modWheelTouched)
        return 0.0f;
    const float w = (float) modWheel / 127.0f;
    return w <= 0.01f ? 0.0f : w;
}

// Aftertouch's part (1.10.0) follows the song position between the pressure's messages, so it is the same at any block size.
float JungEngine::masterVelocity (int offset) const
{
    const int64_t at = blockTimeline.sample + offset;
    const float pressure = ! reader.pressureVelocity() ? 0.0f
        : velocity::pressureAmount (std::max (density.smoothedAt (at), bassDensity.smoothedAt (at)), reader.pressureTriplets(), reader.patternPolyThreshold());
    return velocity::master (reader.masterPush(), reader.masterPushBy(), (float) modWheel / 127.0f, pitchWheel, pressure);
}

// How busy the groove is: the mod wheel, or with Intensity on the pressure where that is higher (1.10.0): a pattern key's
// for the drums, a bass key's for the bass line. At once, as the wheel; rolls / double-time wait for the beat (styleLevelFor).
bool JungEngine::updateIntensity()
{
    const float wheel = modWheelIntensity();
    auto with = [&] (const DensityControl& d)
    {
        return ! reader.pressureIntensity() ? wheel
            : std::max (wheel, velocity::pressureAmount (d.currentTarget(), reader.pressureTriplets(), reader.patternPolyThreshold()));
    };
    const float drums = with (density), line = with (bassDensity);
    auto& player = launcher.getPlayer();
    if (std::abs (drums - player.getIntensity()) < 1.0e-6f && std::abs (line - player.getBassIntensity()) < 1.0e-6f)
        return false;
    player.setIntensity (drums);
    player.setBassIntensity (line);
    return true;
}

float JungEngine::pushOf (int voice, int offset) const
{
    return velocity::together (kit.getSettings()[(size_t) (kit.voiceOf (voice) & 7)].velPush, masterVelocity (offset));
}

Timeline JungEngine::timelineAt (int offset) const
{
    auto t = blockTimeline;
    t.sample += offset;
    t.ppq += offset * t.bpm / (60.0 * t.sampleRate);
    return t;
}

JungEngine::Hit JungEngine::hitOf (int voice, float velocity, int slice, int turn, int offset) const
{
    const float v = velocity::pushed (velocity, pushOf (voice, offset));
    if (isSoundPlayer (voice))   // 1.12.0: the recording by the strength it is played at, the takes in turn (added recordings too)
    {
        const auto* own = samples.getForAudio (SampleManager::firstSoundSlot + voice - firstSound);
        return { v, own != nullptr && ! own->strengths.empty() ? kit.soundItem (voice - firstSound).written ? velocity::strokeFor (own->strengths, velocity, v, slice, turn)
                                                                     : velocity::strokeFor (own->strengths, v, v, -1, turn) : slice >= 0 ? slice : kit.soundItem (voice - firstSound).slice };
    }
    const auto& s = kit.getSettings()[(size_t) (voice & 7)];
    const auto* smp = s.mode == VoiceMode::sample && s.sliceCount < 0 ? samples.getForAudio (voice & 7) : nullptr;
    return { v, smp != nullptr ? velocity::strokeFor (smp->strengths, velocity, v, slice, turn) : slice };
}

void JungEngine::playDrum (int voice, float velocity, int slice, int turn, int offset, bool duck, float keyTune, float keyDecayMs, bool ring, bool even, int drum)
{
    const auto hit = hitOf (voice, velocity, slice, turn, offset);
    const auto when = timelineAt (offset);
    float gain = 1.0f;
    if (even)   // 1.12.0, NOTES: as loud as the key was hit, whichever recording plays
        if (const auto* smp = samples.getForAudio (isSoundPlayer (voice) ? SampleManager::firstSoundSlot + voice - firstSound : voice & 7); smp != nullptr)
            gain = velocity::evenGain (smp->strengths, smp->loudness, kit.settingsOfPlayer (voice).velSens, hit.velocity, hit.slice);
    kit.trigger (voice, hit.velocity, hit.slice, when, keyTune, keyDecayMs, ring, gain, drum);
    const bool isSound = isSoundPlayer (voice) && voice - firstSound < kit.soundCount();
    if (duck && (isSound ? kit.soundItem (voice - firstSound).kick : voice == 0))
        bass.kickAt (when.sample, hit.velocity);   // the bass's kick duck (0.34.0)
    const auto home = (size_t) (kit.voiceOf (voice) & 7), look = isSound ? (size_t) (kit.soundItem (voice - firstSound).look & 7) : home;
    voiceVelocity[home].store (hit.velocity, std::memory_order_relaxed);
    voiceTriggers[home].fetch_add (1, std::memory_order_relaxed);
    partVelocity[look].store (hit.velocity, std::memory_order_relaxed);
    partTriggers[look].fetch_add (1, std::memory_order_relaxed);
    if (isSound)
        soundTriggers[(size_t) (voice - firstSound)].fetch_add (1, std::memory_order_relaxed);
}

// 1.12.0. Of the sounds that take this part: the one whose slices begin nearest below the slice asked for; a hit that names
// none goes by its strength. A sound in a voice switched to SYNTH doesn't play; then the part is the voice's of its number.
JungEngine::Player JungEngine::playerOf (int part, int slice, float velocity) const
{
    int best = -1;
    for (int k = 0; k < kit.soundCount(); ++k)
    {
        const auto& item = kit.soundItem (k);
        if (item.part != part || kit.getSettings()[(size_t) item.voice].mode != VoiceMode::sample)
            continue;
        if (slice >= 0 ? item.from > slice : item.above > velocity)
            continue;
        if (best < 0 || (slice >= 0 ? item.from > kit.soundItem (best).from : item.above > kit.soundItem (best).above))
            best = k;
    }
    if (best < 0)
        return { part, slice };
    return { firstSound + best, slice < 0 ? -1 : slice - kit.soundItem (best).from };
}

// A hit of a part from a key or a click (the takes in turn)
void JungEngine::playPart (int part, float velocity, int slice, int turn, int offset, bool duck)
{
    const auto p = playerOf (part, slice, velocity);
    playDrum (p.index, velocity, p.slice, isSoundPlayer (p.index) ? soundTurn[(size_t) (p.index - firstSound)]++ : turn, offset, duck);
}

//==============================================================================
// Sounds (1.12.0), message thread

std::vector<Sound> JungEngine::getSounds() const
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    return sounds;
}

std::vector<int> JungEngine::soundsOfVoice (int voice) const
{
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    std::vector<int> out;
    for (size_t k = 0; k < sounds.size(); ++k)
        if (sounds[k].voice == voice)
            out.push_back ((int) k);
    return out;
}

void JungEngine::setSounds (std::vector<Sound> list)
{
    if (list.size() > (size_t) maxSounds)
        list.resize ((size_t) maxSounds);
    const auto before = getSounds();
    if (list == before)
        return;
    for (size_t k = 0; k < (size_t) maxSounds; ++k)
    {
        const auto id = k < list.size() ? list[k].sample : std::string();
        if (id != samples.getSampleId (slotOfSound ((int) k)))
            samples.setSampleSync (slotOfSound ((int) k), id);
    }
    soundSets.set (std::make_unique<SoundSet> (SoundSet::of (list)));
    {
        const std::lock_guard<std::recursive_mutex> sl (kitLock);
        sounds = std::move (list);
    }
    updateNoteMap();
}

bool JungEngine::giveVoiceSounds (int voice)
{
    const auto id = samples.getSampleId (voice);
    if (! inRange (voice, (int) numVoices) || voiceHasSounds (voice) || (int) getSounds().size() >= maxSounds)
        return false;
    auto list = getSounds();
    std::vector<std::pair<std::string, float>> params;
    forEachVoiceParam (voice, [&] (const std::string& suffix, int i) { params.push_back ({ suffix, port.real (i) }); });
    if (id.empty())
        return false;
    list.push_back (soundFromVoice (id, voice, params));
    port.setReal (voiceParamKey (voice, id::mode), (float) VoiceMode::sample);
    setSounds (std::move (list));
    for (const auto& [suffix, value] : params)
        if (suffix != id::mode && suffix != id::output)
            port.setReal (voiceParamKey (voice, suffix), value);
    samples.setSampleSync (voice, {});   // the sound has it now
    updateNoteMap();
    return true;
}

bool JungEngine::takeVoiceSounds (int voice)
{
    const auto own = soundsOfVoice (voice);
    if (own.size() != 1)
        return false;
    auto list = getSounds();
    const auto s = list[(size_t) own.front()];
    list.erase (list.begin() + own.front());
    samples.setSampleSync (voice, s.sample);
    auto set = [&] (const char* suffix, float value) { port.setReal (voiceParamKey (voice, suffix), value); };
    auto now = [&] (const char* suffix) { return port.real (params::indexOf (voiceParamKey (voice, suffix))); };
    const auto& p = s.settings;
    set (id::level, now (id::level) + p.levelDb);
    set (id::pan, now (id::pan) + p.pan);
    set (id::tune, now (id::tune) + p.tuneSemis);
    set (id::velSens, p.velSens);
    set (id::sampleHold, p.decayMs > 0.0f ? 1.0f : 10000.0f);
    if (p.decayMs > 0.0f)
        set (id::sampleDecay, p.decayMs);
    set (id::sampleLp, p.lowPassHz);
    set (id::sampleLpRes, p.resonance);
    set (id::slices, 6.0f);   // markers: the recordings by strength
    int slot = 0;
    auto mod = [&] (ModSource source, ModDest dest, float amount)
    {
        while (slot < numModSlots && port.real (params::indexOf (modParamKey (voice, slot, id::modSource))) > 0.5f)
            ++slot;
        if (amount <= 0.0f || slot >= numModSlots)
            return;
        port.setReal (modParamKey (voice, slot, id::modSource), (float) (int) source);
        port.setReal (modParamKey (voice, slot, id::modDest), (float) (int) dest);
        port.setReal (modParamKey (voice, slot, id::modAmount), amount);
    };
    mod (ModSource::random, ModDest::pitch, p.humanCents / 2400.0f);
    mod (ModSource::velocity, ModDest::cutoff, p.openWithStrength);
    mod (ModSource::velocity, ModDest::decay, p.decayMs > 0.0f ? p.ringWithStrength : 0.0f);
    setSounds (std::move (list));
    updateNoteMap();
    return true;
}

int JungEngine::auditionZoneOf (int slot, int note, bool held) const
{
    if (slot == SampleManager::bassSlot)
    {
        const auto* smp = samples.getForAudio (slot);
        if (smp == nullptr || smp->markers.empty() || smp->roots.size() != smp->markers.size())
            return 0;
        return BassVoice::pickZone (*smp, (float) note, held, 0);
    }
    const int count = slot >= SampleManager::firstSoundSlot ? -1 : kit.getSettings()[(size_t) slot].sliceCount;
    const auto* smp = samples.getForAudio (slot);
    const int n = count < 0 ? (smp != nullptr ? std::max (1, (int) smp->markers.size()) : 1) : std::max (1, count);
    return (((note - 36) % n) + n) % n;
}

bool JungEngine::handleMidi (const MidiMessage3& msg, int offset)
{
    // 0.76.0: the sample editor's audition (see auditionSlot): before anything else, so these keys launch nothing.
    if (msg.isNoteOn() || msg.isNoteOff() || msg.isKeyPressure())
    {
        const int note = msg.note();
        const int slot = auditionSlot.load (std::memory_order_relaxed);
        if (msg.isNoteOn() && slot >= 0)
        {
            if (! auditionNote[(size_t) note])
                ++auditionNotesHeld;
            auditionNote[(size_t) note] = true;
            const float vel = msg.velocity();
            const bool held = auditionHeldTakes.load (std::memory_order_relaxed);
            // 0.78.1: the bass an octave below the key (the user's request), so Logic's key names match the editor's:
            // Logic's C1 (MIDI 36) plays C1 (MIDI 24, 33 Hz), its E1 the bass's low E (41 Hz).
            const bool isBass = slot == SampleManager::bassSlot;
            const int pitch = ! isBass ? note : bassOnly ? reader.bassPitch (note) : std::max (0, note - 12);   // (JungBass: as it plays)
            const int zone = auditionZoneOf (slot, pitch, held);
            if (isBass)
            {
                bass.noteOn ((float) pitch, vel, (int) (30.0 * engineRate), false, timelineAt (offset), held);
                bassTriggers.fetch_add (1, std::memory_order_relaxed);
                auditionWasBass = true;
            }
            else
            {
                const int player = playerOfSlot (slot);
                kit.trigger (player, velocity::pushed (vel, pushOf (player, offset)), player >= firstSound || kit.getSettings()[(size_t) slot].sliceCount != 0 ? zone : -1, timelineAt (offset));
                voiceTriggers[(size_t) (kit.voiceOf (player) & 7)].fetch_add (1, std::memory_order_relaxed);
            if (isSoundPlayer (player))
                soundTriggers[(size_t) (player - firstSound)].fetch_add (1, std::memory_order_relaxed);
                auditionWasBass = false;
            }
            auditionZone.store (zone, std::memory_order_relaxed);
            auditionCount.fetch_add (1, std::memory_order_relaxed);
            return false;
        }
        if (auditionNote[(size_t) note])
        {
            if (msg.isNoteOff())
            {
                auditionNote[(size_t) note] = false;
                if (--auditionNotesHeld <= 0)
                {
                    auditionNotesHeld = 0;
                    if (auditionWasBass)
                        bass.release();
                }
            }
            return false;   // its release and pressure stay with the audition
        }
    }

    // Per-key pressure (0.36.0; since 0.38.0 the shared PerKeyPressure library's KeyRouter): an MPE
    // keyboard plays every key on its own MIDI channel and sends that
    // key's pressure as CHANNEL pressure there. The router gives channel pressure on a channel with
    // exactly one key held to the key still held; Jung then handles it exactly like poly aftertouch
    // (re-sent as one): on a pattern key the drums' polyrhythm, on a bass key the bass variations, on a
    // drum key (C0..G0) that voice's mod matrix, elsewhere nothing. Shared pressure (several keys on one
    // channel) goes on below as channel pressure, as before.
    {
        const int ch = msg.channel();
        if (msg.isNoteOn())
            keyRouter.noteOn (ch, msg.note());
        else if (msg.isNoteOff())
            keyRouter.noteOff (ch, msg.note());
        else if (msg.isChannelPressure())
            if (const auto e = keyRouter.channelPressure (ch, msg.channelPressure());
                e.kind == perkey::KeyRouter::Event::Kind::keyPressure)
                return handleMidi (MidiMessage3::keyPressureOf (ch, e.note, e.value), offset);
    }

    // 0.79.0: two keyboards. While a role is unknown, every note Logic hands over is reported for matching to its device
    // (updateKeyboards). With KBD 2 on, the preset keyboard's channel loads presets, and the main keyboard's preset keys
    // (C3..B3) do nothing. Neither counts as "a key down" (the 0.19.0 fresh start).
    if (msg.isNoteOn() && ! notesNow && ! bassOnly && identifyingKeyboards.load (std::memory_order_relaxed))
    {
        const uint32_t w = hostNoteWrite.load (std::memory_order_relaxed);
        if (w - hostNoteRead.load (std::memory_order_acquire) < hostNotes.size())
        {
            hostNotes[w % hostNotes.size()] = { msg.note(), msg.channel(), nowMs() };
            hostNoteWrite.store (w + 1, std::memory_order_release);
        }
    }
    // 0.79.1: a key's release (and pressure) goes where its press went. Before, a key pressed before its keyboard was
    // recognised (or before KBD 2 went on) started a pattern, and its release, now on the preset keyboard's channel, was
    // swallowed: the pattern never saw the key go up and never stopped (the user's "the drums just don't stop").
    if (msg.isNoteOn() || msg.isNoteOff() || msg.isKeyPressure())
    {
        const int note = msg.note();
        const auto b = KeyboardRoles::bit (msg.channel());
        if (msg.isNoteOn())
        {
            kbdSwallowed[(size_t) note] &= (uint16_t) ~b;
            if (secondKeyboardOn.load (std::memory_order_relaxed) && ! notesNow && ! bassOnly)   // (NOTES: no key loads a preset)
            {
                if ((presetChannelMask.load (std::memory_order_relaxed) & b) != 0)
                {
                    kbdSwallowed[(size_t) note] |= b;
                    if (const int preset = presetForPresetKeyboardNote (note); preset >= 0)
                        pendingPresetIndex.store (preset);
                    return false;
                }
                if (inRange (note - presetKeyLow, (int) numPresetKeys))
                {
                    kbdSwallowed[(size_t) note] |= b;
                    return false;   // the main keyboard's preset keys: no function while a second keyboard loads presets
                }
            }
        }
        else if ((kbdSwallowed[(size_t) note] & b) != 0)
        {
            if (msg.isNoteOff())
                kbdSwallowed[(size_t) note] &= (uint16_t) ~b;
            return false;
        }
    }

    // Keys held (any note) and when the keyboard last went quiet (0.19.0): with the host stopped,
    // a pattern key after more than 600 ms of no key down starts the internal clock again, so a
    // new start is always bar 1, beat 1.
    // 0.62.0: a preset key (SWITCHING on) is not "a key down": it plays nothing, and counting it made a pattern
    // key pressed soon after a preset key join the old clock mid-bar instead of starting on bar 1, beat 1.
    bool restartClock = false;
    const bool isPresetKeyNote = inRange (msg.note() - presetKeyLow, (int) numPresetKeys) && reader.presetKeysOn();
    if ((msg.isNoteOn() && ! isPresetKeyNote) || msg.isNoteOff())
    {
        const int note = msg.note();
        const int64_t now = blockStartSample + offset;   // our own running count, host playing or not
        if (msg.isNoteOn())
        {
            restartClock = numKeysDown == 0 && now - keysQuietSince > (int64_t) (0.6 * blockTimeline.sampleRate);
            if (! keyDown[(size_t) note])
                ++numKeysDown;
            keyDown[(size_t) note] = true;
        }
        else if (keyDown[(size_t) note])
        {
            keyDown[(size_t) note] = false;
            if (--numKeysDown == 0)
                keysQuietSince = now;
        }
    }

    if (bassOnly)
    {
        handleBassMidi (msg, offset);
        return false;
    }
    if (notesNow)
    {
        handleNotesMidi (msg, offset);
        return false;
    }

    // Preset keys (0.27.0): with SWITCHING on, C3..B3 load a preset (tick applies it, on the message thread: loading
    // samples is no work for the audio thread). They win over pattern keys if FROM KEY is set that low; note-offs and
    // pressure on them do nothing.
    if (const int key = msg.note() - presetKeyLow;
        inRange (key, (int) numPresetKeys) && reader.presetKeysOn()
        && (msg.isNoteOn() || msg.isNoteOff() || msg.isKeyPressure()))
    {
        if (msg.isNoteOn())
            pendingPresetKey.store (key);
        return false;
    }

    // A pattern key or (0.30.0) a bass key going down starts Jung's own clock if nothing runs.
    // 0.62.0: also after a preset change while nothing played: a new preset starts a new bar 1, beat 1, however
    // quickly the key follows.
    auto startClock = [&]
    {
        const uint32_t serial = presetSerial.load (std::memory_order_relaxed);
        if (serial != presetSerialAtKey && ! launcher.getPlayer().isPlaying())
            restartClock = true;
        presetSerialAtKey = serial;
        if (launcher.getPlayer().isPlaying())
            restartClock = false;   // 0.74.0: a pattern still plays (a stop or a 1st ending waits): the key joins it in time
        if (restartClock && blockTime.running && ! blockTime.fromHost)
        {
            launcher.stopNow();   // the old run ends here; the new one starts on this sample
            clock.stopInternal();
            blockTime.running = false;
        }
        if (! blockTime.running)
        {
            blockTime = clock.startInternal (offset);   // host stopped: this sample is bar 1, beat 1
            blockTimeline.ppq = blockTime.ppqStart;
            // 0.74.0: a new start a moment after a bass note was plucked (a 1st ending's root on the downbeat): the new
            // line's first note takes that note over instead of plucking a second one a few ms later.
            const int64_t now = timelineAt (offset).sample;
            if (bass.isActive() && now - lastBassStart < (int64_t) (0.08 * engineRate))
                bassLateUntil = now;
        }
    };

    if (launcher.isPatternKey (msg.note()) && (msg.isNoteOn() || msg.isNoteOff()))
    {
        if (msg.isNoteOn())
        {
            startClock();
            return launcher.noteOn (msg.note(), blockTime.ppqAt (offset), blockTime);
        }
        density.keyReleased (msg.note(), timelineAt (offset).sample);
        const bool calmer = updateIntensity();
        return launcher.noteOff (msg.note(), blockTime.ppqAt (offset), blockTime) || calmer;
    }

    // Bass keys (0.29.0): the root and scale of the bass line, from the next beat (BassKeys.h).
    // Since 0.30.0 they also play: held without a pattern key, the last pattern's bass line plays
    // alone (Launcher.h), on the same clock as the drums.
    if (BassKeys::isBassKey (msg.note()) && (msg.isNoteOn() || msg.isNoteOff() || msg.isKeyPressure()))
    {
        if (msg.isKeyPressure())
        {
            // 0.35.0: poly pressure on a bass key -> the bass line's variations (on the next beat).
            bassDensity.keyPressure (msg.note(), (float) msg.keyPressure() / 127.0f, timelineAt (offset).sample);
            return updateIntensity();
        }
        bool caught = false;
        if (msg.isNoteOff())
        {
            bassDensity.keyReleased (msg.note(), timelineAt (offset).sample);
            caught = updateIntensity();
        }
        if (msg.isNoteOn())
        {
            startClock();
            bassKeyPresses.fetch_add (1, std::memory_order_relaxed);
            const bool wasSilent = ! bassKeys.current().active;
            const double ppq = blockTime.ppqAt (offset);
            bassKeys.noteOn (msg.note(), ppq, blockTime, launcher.patternKeysHeld() > 0);
            // 0.73.0: the bass was silent, a pattern plays, and this key came just after a downbeat (within the late window,
            // as a pattern key's 0.44.0 catch): its key applies at once and the bass line's note since the downbeat plays
            // now, instead of the bass missing beat 1 (the user pressed a pattern key and a bass key "together").
            auto& player = launcher.getPlayer();
            if (wasSilent && player.isPlaying())   // playing, or starting in this very block (both keys in one block)
                if (const double downbeat = Launcher::lateDownbeatOf (blockTime, ppq); downbeat >= 0.0)
                    if (bassKeys.applyPendingNow (ppq) && bassKeys.current().active)
                    {
                        player.catchBass (downbeat, ppq);
                        caught = true;
                    }
        }
        else
            bassKeys.noteOff (msg.note(), blockTime.ppqAt (offset), blockTime);
        if (! bassKeys.current().active)
            bass.release();   // Hold mode with no clock: silent at once
        const bool relaunch = launcher.setBassKeysHeld (bassKeys.heldCount(), blockTime.ppqAt (offset), blockTime);
        return relaunch || caught;   // caught: collect the rest of the block again (the bass note now)
    }

    // The wheels (0.7.0): pitch bends every drum live; the mod wheel sets the groove's intensity
    // from this sample on (the rest of the block is collected again).
    if (msg.isPitchWheel())
    {
        const int v = msg.pitchWheel();
        pitchWheel = (float) (v - 8192) / (v >= 8192 ? 8191.0f : 8192.0f);
        kit.setPitchBend (pitchWheel * reader.pitchBendSemitones());
        bass.setPitchBend (reader.bassPitchWheel() ? pitchWheel * reader.pitchBendSemitones() : 0.0f);
        bass.setMasterPush (masterVelocity (offset));
        return false;
    }
    if (msg.isController (1))
    {
        modWheel = msg.controllerValue();
        modWheelTouched = true;
        bass.setMasterPush (masterVelocity (offset));
        return updateIntensity();
    }

    // Pressure on a pattern key drives the pattern density (M7); it reaches no voice.
    if (msg.isKeyPressure() && launcher.isPatternKey (msg.note()))
    {
        density.keyPressure (msg.note(), (float) msg.keyPressure() / 127.0f, timelineAt (offset).sample);
        return updateIntensity();
    }

    if (msg.isNoteOn())
    {
        const int voice = msg.note() - firstTestNote;
        if (inRange (voice, (int) numVoices))
        {
            kit.setPolyPressure (playerOf (voice, -1, msg.velocity()).index, 0.0f);   // poly pressure starts at 0 for every new note
            playPart (voice, msg.velocity(), -1, liveTurn[(size_t) voice]++, offset);   // direct play ducks too
        }
    }
    else if (msg.isChannelPressure())
    {
        const float pressure = (float) msg.channelPressure() / 127.0f;
        kit.setChannelPressure (pressure);                             // voices (mod matrix, M3)
        density.sharedPressure (pressure, timelineAt (offset).sample); // pattern density (M7)
        return updateIntensity();
    }
    else if (msg.isKeyPressure())
    {
        const int voice = msg.note() - firstTestNote;
        if (inRange (voice, (int) numVoices))
        {
            const float pressed = (float) msg.keyPressure() / 127.0f;
            kit.setPolyPressure (voice, pressed);
            for (int k = 0; k < kit.soundCount(); ++k)
                if (kit.soundItem (k).part == voice)
                    kit.setPolyPressure (firstSound + k, pressed);
        }
    }
    return false;
}

//==============================================================================
// NOTES mode (1.11.0, NoteKeys.h)

std::array<notekeys::Source, numVoices> JungEngine::noteSources() const
{
    std::array<notekeys::Source, numVoices> out;
    for (int v = 0; v < numVoices; ++v)
    {
        auto& s = out[(size_t) v];
        if (port.real (params::indexOf (voiceParamKey (v, id::mode))) > 0.5f)
        {
            s.sample = samples.getSampleId (v);
            s.none = s.sample.empty() && ! getSounds().empty();   // 1.12.0: its sounds play the keys, or it is free
        }
        s.synthModel = roundHalfEven (port.real (params::indexOf (voiceParamKey (v, id::model))));
    }
    return out;
}

void JungEngine::updateNoteMap()
{
    const auto sources = noteSources();
    const int choices = reader.shankKey() ? 1 : 0;
    auto list = getSounds();
    if (sources == mappedSources && choices == mappedChoices && list == mappedSounds)
        return;
    mappedSources = sources;
    mappedChoices = choices;
    auto drums = notekeys::drumsOf (sources);
    for (size_t k = 0; k < list.size(); ++k)   // 1.12.0
        if (port.real (params::indexOf (voiceParamKey (list[k].voice, id::mode))) > 0.5f)
            notekeys::addSound (drums, list[k].kind, firstSound + (int) k);
    halfHat.store (drums.hatHalf, std::memory_order_relaxed);
    mappedSounds = std::move (list);
    mappedDrums = drums;
    for (int n = 0; n < 128; ++n)
    {
        auto k = notekeys::withOverride (notekeys::standardKey (n, drums, reader.shankKey()), noteOverrides[(size_t) n]);
        if (notekeys::ringsOn (k.voice, drums))
            k.flags |= notekeys::Key::rings;
        k.drum = (uint8_t) notekeys::drumOf (k.voice, drums);
        noteMap[(size_t) n].store (k, std::memory_order_relaxed);
    }
}

notekeys::Key JungEngine::standardNoteKey (int note) const { return notekeys::standardKey (note, mappedDrums, reader.shankKey()); }

int JungEngine::homeOf (int player) const
{
    if (! isSoundPlayer (player))
        return player;
    const std::lock_guard<std::recursive_mutex> sl (kitLock);
    const auto k = (size_t) (player - firstSound);
    return k < sounds.size() ? sounds[k].voice : 0;
}

void JungEngine::setNoteOverride (int note, const notekeys::Override& o)
{
    if (! inRange (note, 128))
        return;
    noteOverrides[(size_t) note] = o;
    mappedChoices = -1;
    updateNoteMap();
}

bool JungEngine::hasNoteOverrides() const
{
    return std::any_of (noteOverrides.begin(), noteOverrides.end(), [] (const auto& o) { return o.isSet(); });
}

void JungEngine::clearNoteOverrides()
{
    noteOverrides.fill ({});
    mappedChoices = -1;
    updateNoteMap();
}

// GROOVE / NOTES moved: whatever the other mode was playing or waiting for ends here; ringing drums ring out.
void JungEngine::followPlayMode()
{
    if (const bool notes = reader.notesMode(); notes != notesNow)
    {
        notesNow = notes;
        launcher.stopNow();
        clock.stopInternal();
        if (! blockTime.fromHost)
            blockTime.running = false;
        bass.release();
        bassKeys.reset();
        density.reset();
        bassDensity.reset();
        auto& player = launcher.getPlayer();
        player.setPolyLevel (0);
        player.setStyleLevel (0);
        player.setBassLevel (0);
        heldBassCount = 0;
        hatWasOpen = false;
        for (auto& held : noteKeysHeld)
            held.store (0, std::memory_order_relaxed);
    }
}

float JungEngine::hatOpening() const
{
    const int by = reader.hatOpenedBy();
    const float open = by == 1 ? (modWheelTouched ? (float) modWheel / 127.0f : 0.0f)
                     : by == 2 ? (footPedal >= 0 ? 1.0f - (float) footPedal / 127.0f : 0.0f) : 0.0f;   // a pedal down = closed
    return open <= 0.02f ? 0.0f : open;
}

// The hi-hat pushed closed while it rings: silent, as on a real one.
void JungEngine::hatMoved()
{
    const bool open = hatOpening() > 0.0f;
    if (hatWasOpen && ! open)
        kit.choke (noteKey (46).voice);
    hatWasOpen = open;
}

void JungEngine::playKey (int note, float velocity, int offset)
{
    auto k = noteKey (note);
    if (const int slot = auditionSlot.load (std::memory_order_relaxed); ! isPlayer (k.voice) || (slot >= 0 && k.voice == playerOfSlot (slot)))
        return;
    if (k.has (notekeys::Key::stopsVoice))
    {
        kit.choke (k.voice);
        return;
    }
    if (k.has (notekeys::Key::closedHat))
        if (const float open = hatOpening(); open > 0.0f)
            if (const auto o = noteKey (46); isPlayer (o.voice))
            {   // more and more open: the open hat, let ring longer and longer
                const int tune = k.tune, half = halfHat.load (std::memory_order_relaxed);
                k = o;
                k.tune = (int8_t) tune;
                if (half >= 0 && open < 0.75f)   // 1.12.0: recorded half open: that, whole from a third on
                {
                    k.voice = (int8_t) half;
                    k.decayMs = open >= 0.33f ? (uint16_t) 0 : (uint16_t) std::lround (90.0f * std::pow (1000.0f, open));
                }
                else
                    k.decayMs = open >= (half >= 0 ? 0.75f : 0.95f) ? (uint16_t) 0 : (uint16_t) std::lround (90.0f * std::pow (30.0f, open));
            }
    if (isSoundPlayer (k.voice))
    {
        kit.setPolyPressure (k.voice, 0.0f);
        playDrum (k.voice, velocity * (float) k.level * 0.01f, k.slice, soundTurn[(size_t) (k.voice - firstSound)]++, offset, true, (float) k.tune, (float) k.decayMs, k.has (notekeys::Key::rings), k.slice < 0, k.drum);
        return;
    }
    const bool anyTake = k.slice < 0;
    if (k.has (notekeys::Key::rimTakes))   // two medium strokes on the rim, then two hard ones: the takes in turn
        k.slice = (int8_t) (k.slice + (velocity > 0.9f ? 2 : 0) + (liveTurn[(size_t) k.voice] & 1));
    kit.setPolyPressure (k.voice, 0.0f);
    playDrum (k.voice, velocity * (float) k.level * 0.01f, k.slice, liveTurn[(size_t) k.voice]++, offset, true, (float) k.tune, (float) k.decayMs, k.has (notekeys::Key::rings), anyTake, k.drum);
}

void JungEngine::handleNotesMidi (const MidiMessage3& msg, int offset)
{
    const int note = msg.note();
    if (msg.isNoteOn() || msg.isNoteOff())
    {
        auto& held = noteKeysHeld[(size_t) (note >> 6)];
        const uint64_t bit = uint64_t { 1 } << (note & 63);
        if (msg.isNoteOn())
        {
            held.fetch_or (bit, std::memory_order_relaxed);
            lastNoteKey.store (note, std::memory_order_relaxed);
            noteKeyCount.fetch_add (1, std::memory_order_relaxed);
        }
        else
            held.fetch_and (~bit, std::memory_order_relaxed);
    }
    if (msg.isNoteOn())
    {
        playKey (note, msg.velocity(), offset);
        return;
    }
    if (msg.isKeyPressure())
    {
        if (const auto k = noteKey (note); isPlayer (k.voice))
            kit.setPolyPressure (k.voice, (float) msg.keyPressure() / 127.0f);   // that voice's MODULATION
        return;
    }
    if (msg.isChannelPressure())
        kit.setChannelPressure ((float) msg.channelPressure() / 127.0f);
    else if (msg.isPitchWheel())
    {
        const int v = msg.pitchWheel();
        pitchWheel = (float) (v - 8192) / (v >= 8192 ? 8191.0f : 8192.0f);
        kit.setPitchBend (pitchWheel * reader.pitchBendSemitones());
    }
    else if (msg.isController (1))
    {
        modWheel = msg.controllerValue();
        modWheelTouched = true;
        hatMoved();
    }
    else if (msg.isController (4))
    {
        footPedal = msg.controllerValue();
        hatMoved();
    }
}

void JungEngine::renderVoices (int start, int numSamples)
{
    if (numSamples <= 0)
        return;
    for (int v = 0; v < numVoices; ++v)
    {
        const int ch = voiceChannel[(size_t) v];
        kit.renderVoice (v, outChannels[ch] + start, outChannels[ch + 1] + start, numSamples, timelineAt (start));
    }
    bass.render (outChannels[bassChannel] + start, outChannels[bassChannel + 1] + start, numSamples, timelineAt (start));
}

void JungEngine::process (float* const* channels, int numChannels, int numSamples, const MidiEvent* midi, int numMidi,
                          const HostInfo& host, const OutputLayout& layout)
{
    FlushDenormals noDenormals;   // avoid slow "denormal" floats in decaying tails
    heardClock.rendered (numSamples);

    for (int ch = 0; ch < numChannels; ++ch)
        std::fill (channels[ch], channels[ch] + numSamples, 0.0f);
    if (numChannels < 2)
        return;
    outChannels = channels;
    outChannelCount = numChannels;

    if (bassOnly)   // 1.11.0: JungBass
    {
        processBass (channels, numSamples, midi, numMidi, host);
        return;
    }
    updateTimeline (host, numSamples);
    followPlayMode();   // 1.11.0
    launcher.setGroove (grooves.getForAudio());   // lock-free; see GrooveHolder
    if (const double by = launcher.getPlayer().jumpedBack (blockTime); by > 0.0)
        bassKeys.moveBack (by);
    launcher.followBars (blockTime);
    launcher.setMeter (blockTime.numerator, blockTime.denominator);   // the set written for the host's meter
    launcher.setLowestKey (reader.lowestPatternKey());
    launcher.setEndOnOne (reader.endOnOne());   // 0.61.0
    density.setSource ((DensityControl::Source) reader.patternPressureSource(), blockTimeline.sample);
    density.setThreshold (reader.patternPressureThreshold());
    density.setThreshold2 (reader.patternPolyThreshold());
    // Bass pressure (0.35.0): poly pressure only (channel pressure can't tell the hands apart and stays
    // the drums'); off when the pressure SOURCE is Off; the same LEVEL 1 / LEVEL 2 thresholds.
    bassDensity.setSource (reader.patternPressureSource() == 0 ? DensityControl::Source::off
                                                               : DensityControl::Source::poly, blockTimeline.sample);
    bassDensity.setThreshold (reader.patternPressureThreshold());
    bassDensity.setThreshold2 (reader.patternPolyThreshold());
    kit.setPitchBend (pitchWheel * reader.pitchBendSemitones());          // the range may have changed
    bass.setPitchBend (reader.bassPitchWheel() ? pitchWheel * reader.pitchBendSemitones() : 0.0f);   // or the switch
    bass.setMasterPush (masterVelocity (0));                               // 1.9.0
    updateIntensity();                                                    // so may the mod wheel mode
    swingTarget = reader.swing();
    if (! launcher.getPlayer().isPlaying())
        launcher.getPlayer().setSwing (swingTarget);   // while a pattern plays, only on beats

    auto* store = variationStores.getForAudio();   // lock-free; see RetiringHolder
    store->applyClearRequests();
    variations.setStore (store);
    variations.setGroove (grooves.getForAudio());
    variations.setAmount (reader.variationAmount());
    variations.setFills (reader.variationFills());
    variations.setMode (reader.variationPatternOnly() ? Variations::Mode::patternOnly
                                                     : Variations::Mode::patternAndBar);
    variations.setCycle (reader.variationCycleBars());

    reader.read (kitSettings);
    kit.setSettings (kitSettings);
    for (int v = 0; v < numVoices; ++v)
        kit.setSample (v, samples.getForAudio (v));   // lock-free; see SampleManager
    if (const auto* set = soundSets.getForAudio(); set != nullptr && (set->count > 0 || kit.soundCount() > 0))   // 1.12.0
    {
        kit.setSounds (*set);
        for (int k = 0; k < set->count; ++k)
            kit.setSoundSample (k, samples.getForAudio (SampleManager::firstSoundSlot + k));
    }
    reader.read (bassSettings);
    bass.setSettings (bassSettings);
    bass.setSample (samples.getForAudio (SampleManager::bassSlot));
    bassKeys.setHoldMode (reader.bassHoldMode());

    // Route each voice to its bus. OUTPUTS = Stereo puts every voice on Main whatever its OUTPUT
    // says (Logic's Stereo version only plays Main); a bus the host can't play also falls back to Main.
    auto channelOf = [&] (int bus)
    {
        const int idx = bus > 0 && bus < numOutputBuses ? layout.busLeftChannel[(size_t) bus] : -1;
        return idx > 0 && idx + 1 < numChannels ? idx : 0;
    };
    const bool multi = reader.multiOutput();
    for (int v = 0; v < numVoices; ++v)
        voiceChannel[(size_t) v] = multi ? channelOf (kitSettings[(size_t) v].outputBus) : 0;
    // The bass has its own output, Out 9 (0.29.0), in Multi; Main in Stereo.
    bassChannel = multi ? channelOf (bassBus) : 0;

    // 0.76.0: a zone clicked in the sample editor
    if (const int request = zonePreviewRequest.exchange (-1); request >= 0)
    {
        const int slot = request / 4096, zone = request % 4096;
        if (slot == SampleManager::bassSlot)
        {
            const auto* smp = samples.getForAudio (slot);
            if (smp != nullptr && (size_t) zone < smp->roots.size())
            {
                int a = 0, b = 0;
                smp->region (-1, zone, a, b);
                const int length = (int) ((b - a) * engineRate / smp->sampleRate);
                bass.noteOn ((float) smp->roots[(size_t) zone], 0.85f, std::max (1, length), false, timelineAt (0), false, zone);
                bassTriggers.fetch_add (1, std::memory_order_relaxed);
            }
        }
        else if (slot >= SampleManager::firstSoundSlot && slot - SampleManager::firstSoundSlot < kit.soundCount())
        {   // 1.12.0: a recording of a sound, as loud as its strength plays
            const int player = playerOfSlot (slot);
            const auto* smp = samples.getForAudio (slot);
            const float v = smp != nullptr && (size_t) zone < smp->strengths.size() ? smp->strengths[(size_t) zone] : 0.85f;
            kit.trigger (player, velocity::pushed (v, pushOf (player, 0)), zone, timelineAt (0));
            voiceTriggers[(size_t) (kit.voiceOf (player) & 7)].fetch_add (1, std::memory_order_relaxed);
            if (isSoundPlayer (player))
                soundTriggers[(size_t) (player - firstSound)].fetch_add (1, std::memory_order_relaxed);
        }
        else if (slot >= 0 && slot < numVoices)
        {
            kit.trigger (slot, velocity::pushed (0.85f, pushOf (slot, 0)), kit.getSettings()[(size_t) slot].sliceCount != 0 ? zone : -1, timelineAt (0));
            voiceTriggers[(size_t) slot].fetch_add (1, std::memory_order_relaxed);
        }
        auditionZone.store (zone, std::memory_order_relaxed);
    }
    if (const int note = previewBassRequest.exchange (-1); note >= 0)
    {
        bass.noteOn ((float) note, 0.8f, (int) (0.4 * engineRate), false, timelineAt (0));
        bassTriggers.fetch_add (1, std::memory_order_relaxed);
    }
    // A preview hit from the step editor (at the start of the block).
    if (const int request = previewRequest.exchange (-1); request >= 0)
    {
        const int voice = (request / 128) & 7;
        playPart (voice, (float) (request % 128) / 127.0f, -1, liveTurn[(size_t) voice]++, 0, false);
    }

    if (const int note = noteKeyRequest.exchange (-1); note >= 0 && notesNow)   // 1.11.0: a key clicked in the window
    {
        playKey (note, 0.8f, 0);
        lastNoteKey.store (note, std::memory_order_relaxed);
        noteKeyCount.fetch_add (1, std::memory_order_relaxed);
    }

    // Sample-accurate: pattern steps and MIDI events are applied in time order. A step and a
    // MIDI event on the same sample: steps before it are played first, then the MIDI event.
    blockSamples = numSamples;
    collectSequencerEvents (0, false);
    int pos = 0;
    for (int m = 0; m < numMidi; ++m)
    {
        const int at = std::clamp (midi[m].offset, 0, numSamples);
        renderUntil (pos, at);
        if (handleMidi (midi[m].message, at))
            collectSequencerEvents (at, false);   // a pattern was launched
    }
    renderUntil (pos, numSamples);

    masterGain.setTarget (std::max (1.0e-4f, dsp::dbToGain (reader.masterDb())));
    if (masterGain.gliding())
    {
        const float startGain = masterGain.current;
        const float endGain = masterGain.skip (numSamples);
        const float increment = (endGain - startGain) / (float) numSamples;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float g = startGain;
            for (int i = 0; i < numSamples; ++i)
            {
                channels[ch][i] *= g;
                g += increment;
            }
        }
    }
    else if (masterGain.current != 1.0f)
    {
        const float g = masterGain.current;
        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < numSamples; ++i)
                channels[ch][i] *= g;
    }

    playingPattern.store (launcher.currentPattern(), std::memory_order_relaxed);
    drumsPlaying.store (launcher.drumsPlaying(), std::memory_order_relaxed);
    hostMeter.store (blockTime.numerator * 100 + blockTime.denominator, std::memory_order_relaxed);
    playingMeter.store (launcher.playingNumerator() * 100 + launcher.playingDenominator(), std::memory_order_relaxed);
    pendingPattern.store (launcher.pendingPattern(), std::memory_order_relaxed);
    stopPending.store (launcher.isStopPending(), std::memory_order_relaxed);
    if (const auto* playingNow = launcher.getPlayer().getCurrent(); playingNow != nullptr && blockTime.running)
    {
        const int64_t bars = std::max (1, playingNow->bars);
        const int64_t barCount = PatternPlayer::countFrom (launcher.getPlayer().getOrigin(), blockTime.barStartPpq, blockTime.barLengthPpq);
        const double inPattern = (double) (((barCount % bars) + bars) % bars) * playingNow->barLength()
                               + std::max (0.0, blockTime.ppqStart - blockTime.barStartPpq);
        playheadPosition.store ((float) inPattern, std::memory_order_relaxed);
        playheadPattern.store (launcher.currentPattern(), std::memory_order_relaxed);
    }
    else
        playheadPattern.store (-1, std::memory_order_relaxed);
    patternPressure.store (density.smoothedAt (blockTimeline.sample + numSamples), std::memory_order_relaxed);
    bassPressure.store (bassDensity.smoothedAt (blockTimeline.sample + numSamples), std::memory_order_relaxed);
    densityLevel.store (launcher.getPlayer().getPolyLevel(), std::memory_order_relaxed);
    styleLevel.store (launcher.getPlayer().getStyleLevel(), std::memory_order_relaxed);
    grooveIntensity.store (launcher.getPlayer().getIntensity(), std::memory_order_relaxed);
    modWheelPosition.store ((float) modWheel / 127.0f, std::memory_order_relaxed);
    bassPressureLevel.store (launcher.getPlayer().getBassLevel(), std::memory_order_relaxed);
    pitchWheelPosition.store (pitchWheel, std::memory_order_relaxed);
    {
        const auto& tone = bassKeys.current();
        const int code = tone.active ? tone.root * 16 + (tone.usePatternScale ? 15 : (int) tone.scale)
                                     : (bassKeys.isSilenced() ? -2 : -1);
        bassTonality.store (code, std::memory_order_relaxed);
        uiTonality.store (code, std::memory_order_relaxed);
    }
    if (const auto* current = launcher.getPlayer().getCurrent())
    {
        pressureStyle.store ((int) current->pressure, std::memory_order_relaxed);
        polyKind.store ((int) current->poly, std::memory_order_relaxed);
    }
    samples.audioBlockDone();
    soundSets.audioBlockDone();
    grooves.audioBlockDone();
    variationStores.audioBlockDone();
    outChannels = nullptr;
}

// Reads the host's transport, advances the sequencer clock, and sets the song position the
// voices use for modulation (see ModMatrix.h):
//   - sample: the host's timeInSamples while it plays, otherwise our own running counter
//   - ppq:    the clock's position while it runs (host or internal), otherwise the counter's
void JungEngine::updateTimeline (const HostInfo& host, int numSamples)
{
    blockTime = clock.advance (host, numSamples);
    if (clock.didTransportStop())
    {
        bass.stopNow();
        heldBassCount = 0;
        bassKeys.reset();     // Hold: nothing held any more; Latch keeps its keys
        launcher.stopNow();   // silence now (releasing the keys stops on the next beat)
        density.reset();
        bassDensity.reset();
        launcher.getPlayer().setPolyLevel (0);
        launcher.getPlayer().setStyleLevel (0);
        launcher.getPlayer().setBassLevel (0);
    }

    const double sr = engineRate > 0.0 ? engineRate : 48000.0;
    blockTimeline.bpm = host.bpm;
    blockTimeline.sampleRate = sr;
    blockTimeline.sample = host.playing && host.hasTimeInSamples ? host.timeInSamples : internalSample;
    blockTimeline.ppq = blockTime.running ? blockTime.ppqStart
                                          : (double) internalSample * host.bpm / (60.0 * sr);
    blockStartSample = internalSample;
    internalSample += numSamples;
}

// The pattern steps in this block, from sample `from` on (re-run after a launch mid-block).
void JungEngine::collectSequencerEvents (int from, bool beatsAfterFrom)
{
    seqCount = launcher.getPlayer().process (blockTime, blockSamples, seqEvents.data(), (int) seqEvents.size());
    seqNext = 0;
    while (seqNext < seqCount && seqEvents[(size_t) seqNext].offset < from)
        ++seqNext;

    // Beat boundaries in this block (density changes only happen there).
    beatCount = beatNext = 0;
    if (blockTime.running && blockTime.ppqPerSample > 0.0)
    {
        const double p0 = blockTime.ppqStart, beat = blockTime.beatLengthPpq;
        // Like steps, a beat belongs to the block holding its sample (the first sample at or after
        // it), so start one beat early: a beat a fraction of a sample before p0 is this block's.
        for (double b = blockTime.barStartPpq + (std::floor ((p0 - blockTime.barStartPpq) / beat) - 1.0) * beat;
             beatCount < (int) beatOffsets.size(); b += beat)
        {
            const int offset = (int) std::ceil ((b - p0) / blockTime.ppqPerSample - 1.0e-6);
            if (offset >= blockSamples)
                break;
            if (offset < 0)
                continue;
            if (offset > from || (offset == from && ! beatsAfterFrom))
                beatOffsets[(size_t) beatCount++] = std::max (0, offset);
        }
    }
}

// Renders up to sample `to`, triggering every pattern step before it at its exact sample.
void JungEngine::renderUntil (int& pos, int to)
{
    for (;;)
    {
        const int nextStep = seqNext < seqCount ? seqEvents[(size_t) seqNext].offset : std::numeric_limits<int>::max();
        const int nextBeat = beatNext < beatCount ? beatOffsets[(size_t) beatNext] : std::numeric_limits<int>::max();
        const int next = std::min (nextStep, nextBeat);
        if (next >= to)
            break;
        renderVoices (pos, next - pos);
        pos = next;

        if (nextBeat <= nextStep)
        {
            // A beat boundary (before any step on the same sample): the polyrhythm level (aftertouch)
            // and the style level (the top of the mod wheel: rolls, double-time) may change.
            ++beatNext;
            if (bassKeys.update (blockTime.ppqAt (next)))
                bass.release();   // Hold: the last bass key was released
            auto& player = launcher.getPlayer();
            const bool triplets = reader.pressureTriplets(), others = reader.pressureVelocity() || reader.pressureIntensity();   // 1.10.0
            const int level = velocity::tripletLevel (density.evaluate (timelineAt (next).sample), triplets, others);
            const int style = PatternPlayer::styleLevelFor (player.getIntensity());
            const int bassLevel = velocity::tripletLevel (bassDensity.evaluate (timelineAt (next).sample), triplets, others);
            const bool swingChanged = swingTarget != player.getSwing();
            if (level != player.getPolyLevel() || style != player.getStyleLevel() || bassLevel != player.getBassLevel()
                || swingChanged)
            {
                player.setPolyLevel (level);
                player.setStyleLevel (style);
                player.setBassLevel (bassLevel);
                if (swingChanged)
                {
                    // The new swing may move a hit of the beat that just ended a little later:
                    // it has played already, so it must not play again.
                    player.setSwing (swingTarget);
                    player.markPlayed (blockTime.ppqAt (next) - blockTime.ppqPerSample);
                }
                collectSequencerEvents (next, true);   // the rest of the block at the new levels
            }
            continue;
        }

        const auto e = seqEvents[(size_t) seqNext++];
        if (e.kind == SeqEvent::bassRelease)
        {
            if (testBassReleaseLog != nullptr)
                testBassReleaseLog->push_back (timelineAt (e.offset).sample);
            bass.release();   // a pattern switch or stop (not marked played: a note may share its ppq)
            continue;
        }
        if (e.kind == SeqEvent::bassNote && auditionSlot.load (std::memory_order_relaxed) == SampleManager::bassSlot)
        {
            launcher.getPlayer().markPlayed (e.ppq);
            continue;   // 0.76.0: the sample editor is open on the bass: the line rests, the keys audition the takes
        }
        if (e.kind == SeqEvent::bassNote)
        {
            const auto& tone = bassKeys.current();
            if (! tone.active || e.bass == nullptr || e.pattern == nullptr)
            {
                launcher.getPlayer().markPlayed (e.ppq);   // 0.73.0: emitted, but no bass note SOUNDED (for the late catches)
                continue;   // no bass key yet (Latch) or none held (Hold): silent
            }
            launcher.getPlayer().markPlayed (e.ppq, 8);
            const auto scale = tone.usePatternScale ? e.pattern->bassScale : tone.scale;
            const int note = bassNoteFor (*e.bass, tone.root, scale, e.pattern->bassLow);
            const int length = std::max (1, (int) std::lround (e.bass->length / blockTime.ppqPerSample));
            const bool sustained = e.bass->length >= (blockTime.denominator >= 8 ? 1.0 : blockTime.beatLengthPpq) * 0.99;   // 0.63.0: a beat or more: vibrato (x/8: a quarter)
            // 0.73.0: a late-caught note while a note started a moment ago still rings: never a second pluck. The same pitch
            // keeps ringing; another pitch takes the ringing note over (no new attack).
            const int64_t at = timelineAt (e.offset).sample;
            bass.setMasterPush (masterVelocity (e.offset));   // 1.10.0: aftertouch moves between messages
            if ((e.late || at <= bassLateUntil) && bass.isActive() && at - lastBassStart < (int64_t) (0.1 * engineRate))
            {
                const bool same = note == bassNoteNow.load (std::memory_order_relaxed);
                if (same || bass.takeOver ((float) note, e.velocity, length))
                {
                    bassNoteNow.store (note, std::memory_order_relaxed);
                    if (testTriggerLog != nullptr)
                        testTriggerLog->push_back ({ at, 8, e.velocity, note, same ? 2 : 1 });   // slice 2 = kept, 1 = taken over
                    continue;
                }
            }
            lastBassStart = at;
            bass.noteOn ((float) note, e.velocity, length, e.bass->glide, timelineAt (e.offset), sustained, -1,
                         e.bass->kind, e.bass->chordInterval);   // 0.89.0 / 0.91.0: a zone kind (and chord interval) the Groove asks for
            bassTriggers.fetch_add (1, std::memory_order_relaxed);
            bassNoteNow.store (note, std::memory_order_relaxed);
            if (testTriggerLog != nullptr)
                testTriggerLog->push_back ({ timelineAt (e.offset).sample, 8, e.velocity, note });
            continue;
        }
        const auto player = playerOf (e.voice, e.slice, e.velocity);   // 1.12.0
        if (const int slot = auditionSlot.load (std::memory_order_relaxed); slot >= 0 && player.index == playerOfSlot (slot))
        {
            launcher.getPlayer().markPlayed (e.ppq, e.voice);
            continue;   // 0.76.0: the sample editor is open on this voice
        }
        // The turn comes from the song position, so a bounce plays the same takes: 16ths go 0 1 1 0, 8ths 0 1 0 1
        const int sixteenth = (int) std::floor (e.ppq * 4.0 + 0.5), turn = (sixteenth ^ (sixteenth >> 1)) & 1;
        if (isSoundPlayer (player.index))
        {
            const auto* smp = samples.getForAudio (SampleManager::firstSoundSlot + player.index - firstSound);
            playDrum (player.index, e.velocity, player.slice, kit.soundItem (player.index - firstSound).written ? turn : velocity::takeTurn (smp != nullptr ? &smp->strengths : nullptr, e.velocity, sixteenth), e.offset, true);
        }
        else
            playDrum (e.voice, e.velocity, e.slice, turn, e.offset, true);
        launcher.getPlayer().markPlayed (e.ppq, e.voice);
        if (testTriggerLog != nullptr)
            {
            const auto hit = hitOf (e.voice, e.velocity, e.slice, turn, e.offset);
            testTriggerLog->push_back ({ timelineAt (e.offset).sample, e.voice, hit.velocity, -1, hit.slice });
        }
    }
    renderVoices (pos, to - pos);
    pos = to;
}

void JungEngine::previewVoice (int slot)
{
    if (slot != SampleManager::bassSlot)
    {
        previewHit (slot, 0.8f);   // a Groove's normal hit ('x')
        return;
    }
    const int code = bassTonality.load (std::memory_order_relaxed);   // root x 16 + scale, below 0: no key
    const int root = code >= 0 ? code / 16 : 4;
    previewBass (28 + (root + 12 - 4) % 12);                          // E1..D#2
}

//==============================================================================
// The song

std::vector<uint8_t> JungEngine::saveState()
{
    state::Content content;
    for (int v = 0; v < numVoices; ++v)
        content.samples[(size_t) v] = samples.getSampleId (v);
    content.grooveId = grooves.getId();
    content.grooveJson = grooves.getJson();
    content.preset = currentPreset.load();
    if (inRange (content.preset, (int) factoryPresets().size()))
        content.presetName = factoryPresets()[(size_t) content.preset].name;
    content.kit = getKitId();
    content.bassKit = getBassKitId();          // 0.93.0
    content.kitBassKit = getKitBassKitId();
    content.bassSample = samples.getSampleId (SampleManager::bassSlot);
    content.variations = variationsToElement (*variationStores.get());
    for (int k = 0; k < numPresetKeys; ++k)
        if (const int preset = getPresetForKey (k); preset >= 0)
            content.presetKeys[(size_t) k] = factoryPresets()[(size_t) preset].name;
    auto tree = state::build (port, content);
    xml::Element kb ("KEYBOARDS");   // 0.79.0
    kb.set ("second", secondKeyboardOn.load());
    kb.set ("main", keyboardRoles.mainDevice);
    kb.set ("preset", keyboardRoles.presetDevice);
    kb.set ("mainChannels", (int) keyboardRoles.mainChannels);
    kb.set ("presetChannels", (int) keyboardRoles.presetChannels);
    tree.add (std::move (kb));
    xml::Element keys2 ("PRESETKEYS2");   // 0.79.1: the preset keyboard's list, by preset name
    for (int k = 0; k < numPresetKeyboardKeys(); ++k)
        if (const int preset = getPresetForKey2 (k); preset >= 0)
        {
            xml::Element key ("KEY");
            key.set ("index", k);
            key.set ("preset", std::string (factoryPresets()[(size_t) preset].name));
            keys2.add (std::move (key));
        }
    tree.add (std::move (keys2));
    if (const auto own = getSounds(); ! own.empty())   // 1.12.0
    {
        xml::Element e ("SOUNDS");
        e.set ("list", state::packText (soundsToText (own)));
        tree.add (std::move (e));
    }
    if (hasNoteOverrides())   // 1.11.0: the player's own NOTES keys
    {
        xml::Element own ("NOTEKEYS");
        for (int n = 0; n < 128; ++n)
            if (const auto& o = noteOverrides[(size_t) n]; o.isSet())
            {
                xml::Element key ("KEY");
                key.set ("note", n);
                key.set ("voice", o.voice);
                key.set ("slice", o.slice);
                key.set ("tune", o.tune);
                own.add (std::move (key));
            }
        tree.add (std::move (own));
    }
    return xml::toBinary (tree);
}

void JungEngine::loadState (const void* data, size_t size)
{
    // Samples load right here (hosts call this off the audio thread), so a song is complete
    // before it plays or bounces. A missing sample keeps its ID and the voice stays silent.
    state::Content content;
    const auto saved = xml::fromBinary (data, size);
    if (const auto* kb = saved ? saved->child ("KEYBOARDS") : nullptr)   // 0.79.0 (a song without it: off, roles unknown)
    {
        auto first200 = [] (const std::string& s)
        {
            size_t chars = 0, i = 0;
            for (; i < s.size(); ++i)
                if (((unsigned char) s[i] & 0xc0) != 0x80 && chars++ == 200)
                    break;
            return s.substr (0, i);
        };
        secondKeyboardOn.store (kb->getBool ("second", false));
        keyboardRoles.mainDevice = first200 (kb->get ("main"));
        keyboardRoles.presetDevice = first200 (kb->get ("preset"));
        keyboardRoles.mainChannels = (uint16_t) std::clamp (kb->getInt ("mainChannels", 0), 0, 0xffff);
        keyboardRoles.presetChannels = (uint16_t) std::clamp (kb->getInt ("presetChannels", 0), 0, 0xffff);
        presetChannelMask.store (keyboardRoles.routingMask());
        identifyingKeyboards.store (secondKeyboardOn.load() && keyboardRoles.needsListening());
    }
    if (! saved || ! state::restore (*saved, port, content))
    {
        if (size > 0)
            setLoadReport ("The saved state was not readable as a Jung song; nothing was changed.");
        return;
    }
    auto warnings = content.warnings;
    outputsAuto = false;   // the song's own outputs win, whatever the host enables later
    // The preset it started from, for the menu: by name when the song has it (since 0.15.0 the
    // list can grow in the middle), else by number. Display only: the song's own settings win.
    currentPreset = ! content.presetName.empty() ? presetIndexSavedBy (content.presetName, content.savedBy)
                                                 : content.preset;   // 0.105.0: old names translated

    for (int v = 0; v < (bassOnly ? 0 : numVoices); ++v)
    {
        if (content.samples[(size_t) v] != samples.getSampleId (v) || samples.getStatus (v) != SampleManager::Status::ok)
            samples.setSampleSync (v, content.samples[(size_t) v]);
        const auto status = samples.getStatus (v);
        if (status == SampleManager::Status::missing || status == SampleManager::Status::error)
            warnings.push_back ("Voice " + std::to_string (v + 1) + ": " + samples.getError (v));
    }

    if (! bassOnly)   // 1.12.0: the sounds in the voices (a song without them: none)
    {
        const auto* own = saved->child ("SOUNDS");
        setSounds (own != nullptr ? soundsFromText (state::unpackText (own->get ("list"))) : std::vector<Sound>());
        const auto list = getSounds();
        for (size_t k = 0; k < list.size(); ++k)
            if (samples.getStatus (slotOfSound ((int) k)) != SampleManager::Status::ok)
                warnings.push_back ("Voice " + std::to_string (list[k].voice + 1) + ", " + list[k].name + ": " + samples.getError (slotOfSound ((int) k)));
    }

    // The bass sample (0.29.0; a song from before has none: the synth bass).
    {
        constexpr int b = SampleManager::bassSlot;
        if (content.bassSample != samples.getSampleId (b) || samples.getStatus (b) != SampleManager::Status::ok)
            samples.setSampleSync (b, content.bassSample);
        const auto status = samples.getStatus (b);
        if (status == SampleManager::Status::missing || status == SampleManager::Status::error)
            warnings.push_back ("Bass: " + samples.getError (b));
    }

    // Stored variations (a song without any gets an empty store with a new seed).
    std::string variationError;
    variationStores.set (variationsFromElement (content.variations ? &*content.variations : nullptr, variationError));
    if (! variationError.empty())
        warnings.push_back ("The stored variations could not be read (" + variationError + "); new ones will be generated.");

    // The Groove: the saved copy first (the song sounds as saved), then the factory Groove with
    // that ID, else the default.
    std::string grooveError;
    const auto& savedGrooveId = content.grooveId;
    // 1.5.4: one factory Groove's pattern was renamed with its preset: a song's copy shows the new name too
    // Renamed factory Grooves (1.5.4, 1.7.2): a song saved earlier holds the old names; this is the same Groove.
    const auto savedGroove = savedGrooveId == "spector"
                                 ? text::replaced (text::replaced (content.grooveJson, "Spector Funk", "Specta Funk"), "Spector Pocket", "Specta Pocket")
                           : savedGrooveId == "jungle" ? renamedJungleNames (content.grooveJson)
                                 : content.grooveJson;
    if (! savedGroove.empty() && grooves.setFromJson (savedGroove, grooveError))
    {
        // "Edited" = the song's copy differs from the factory or user Groove file it came from.
        std::string source;
        if (const auto* f = findFactoryGroove (savedGrooveId))
            source = f->json;
        for (const auto& u : listUserGrooves())
            if (u.id == savedGrooveId)
                source = u.json;
        grooveEdited = source != savedGroove;
        // 0.106.0: a copy that differs only in the Groove's name was saved before a factory rename (0.106.0 renamed
        // Pushy, Pushy II, Produce, Produce II): take the factory file, so the menu shows the new name, not "(edited)".
        if (grooveEdited && ! source.empty() && sameGrooveButName (source, savedGroove))
        {
            std::string ignored;
            grooves.setFromJson (source, ignored);
            grooveEdited = false;
        }
    }
    else
    {
        if (! grooveError.empty())
            warnings.push_back ("The saved Groove could not be read (" + grooveError + ").");
        if (! selectFactoryGroove (content.grooveId))
        {
            selectFactoryGroove (factoryGrooves().front().id);
            if (! content.grooveId.empty())
                warnings.push_back ("Groove \"" + content.grooveId + "\" is not available; using \"" + grooves.getName() + "\".");
        }
    }

    // A song from before 0.23.0 has no OUTPUTS: Multi if it was saved by a multi-output instance
    // (0.21.0's "outputs" attribute) or routes any voice to Out 2..8, else Stereo. Its own outputs
    // are kept either way.
    if (! content.hadOutputMode)
    {
        bool multi = content.outputMode == 1;
        if (content.outputMode < 0)
            for (int v = 0; v < numVoices; ++v)
                if (const int i = params::indexOf (voiceParamKey (v, id::output)); i >= 0)
                    multi = multi || roundHalfEven (port.real (i)) > 0;
        port.setNormalised (params::indexOf (id::outputMode), multi ? 1.0f : 0.0f);
    }
    wasMultiOutput = isMultiOutput();

    // "1st" (0.61.0): a song saved before it ends as it always did (off); a new Jung has it on.
    if (! content.hadEndOnOne)
        port.setNormalised (params::indexOf (id::endOnOne), 0.0f);

    // Preset keys (0.27.0): by name; an unknown name (a removed preset) or a preset already on an
    // earlier key leaves the key empty. A song from before 0.27.0 gets the default table.
    if (content.hadPresetKeys)
    {
        std::array<bool, 256> used {};
        for (int k = 0; k < numPresetKeys; ++k)
        {
            const auto& name = content.presetKeys[(size_t) k];
            int preset = name.empty() ? -1 : presetIndexSavedBy (name, content.savedBy);
            if (inRange (preset, (int) used.size()) && ! used[(size_t) preset])
                used[(size_t) preset] = true;
            else
                preset = -1;
            presetKeyTable[(size_t) k] = preset;
        }
    }
    else
        resetPresetKeys();

    // 0.79.1: the preset keyboard's list, by name (unknown names and a preset already on an earlier key: empty); a song
    // without it: the default
    if (const auto* keys2 = saved->child ("PRESETKEYS2"))
    {
        for (auto& slot : presetKeyTable2)
            slot = -1;
        std::array<bool, 256> used {};
        for (const auto& key : keys2->children)
        {
            const int k = key.getInt ("index", -1);
            int preset = presetIndexSavedBy (key.get ("preset"), content.savedBy);
            if (! inRange (k, numPresetKeyboardKeys()) || ! inRange (preset, (int) used.size()) || used[(size_t) preset])
                continue;
            used[(size_t) preset] = true;
            presetKeyTable2[(size_t) k] = preset;
        }
    }
    else
        resetPresetKeys2();

    noteOverrides.fill ({});   // 1.11.0: the player's own NOTES keys (a song without them: the standard ones)
    if (const auto* own = saved->child ("NOTEKEYS"))
        for (const auto& key : own->children)
            if (const int n = key.getInt ("note", -1); inRange (n, 128))
            {
                auto& o = noteOverrides[(size_t) n];
                o.voice = key.getInt ("voice", notekeys::standardVoice);
                if (o.voice != notekeys::silent && ! isPlayer (o.voice))
                    o.voice = notekeys::standardVoice;
                o.slice = std::clamp (key.getInt ("slice", -1), -1, 63);
                o.tune = std::clamp (key.getInt ("tune", 0), -24, 24);
            }
    mappedChoices = -1;   // the song's own keys, also where its kit is the one loaded already
    updateNoteMap();

    setKitState (content.kit);   // the song's voices are "as applied" for that kit
    {   // 0.93.0: a song from before has no bass kit: a factory kit's own, as it was applied with it
        auto pointer = currentBassKitId (content.kitBassKit);   // 1.2.0: removed bass kits mapped
        if (! content.hasBassKit)
            pointer = factoryBassKitForKit (content.kit);
        setBassKitState (content.hasBassKit ? currentBassKitId (content.bassKit) : pointer, pointer);
    }
    setLoadReport (text::join (warnings, "\n"));
}

void JungEngine::setLoadReport (const std::string& report)
{
    const std::lock_guard<std::recursive_mutex> sl (reportLock);
    loadReport = report;
}

std::string JungEngine::getLoadReport() const
{
    const std::lock_guard<std::recursive_mutex> sl (reportLock);
    return loadReport;
}
} // namespace jung
