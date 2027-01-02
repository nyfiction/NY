// Jung's engine (1.0.2, the makeasound plan's step 2): everything the plug-in does, in plain C++. A plug-in shell
// (makeasound's Audio Unit, Source/MS/JungPlugin.h) owns the parameters (ParamPort), hands the engine each
// audio block with its MIDI and the host's transport, calls tick() 30 times a second on the message thread, and
// stores what saveState() gives.
//
//   process: read parameters -> split the block at each MIDI event -> trigger voices
//            -> each voice renders into its output bus -> master volume
//
// M1: 8-voice drum engine. M2: samples. M3: mod matrix. M4: sequencer clock. M5: Grooves.
// 0.29.0: the bass voice. MIDI (Logic's note names):
//   C0..G0  (24..31)  play drum voices 1..8 directly (decision 8; C1..G1 until 0.29.0)
//   C1..B2  (36..59)  bass keys: the root and scale of the bass line (Seq/BassKeys.h)
//   C3..B3  (60..71)  load presets, while SWITCHING is on (C2..B2 until 0.29.0)
//   C4 and up (72+)   launch the Groove's patterns by pitch class ("Pattern Keys From", C3 until 0.29.0)
// 1.11.0, NOTES mode (play_mode): no patterns; every key plays one drum by the General MIDI drum map with the keys Logic's kits
// add (NoteKeys.h), and the keys below the drums play the bass at their own pitch. No key loads a preset.
// 0.79.0: with KBD 2 on, a second keyboard (told apart by its MIDI channel, KeyboardRoles.h) loads presets (C3 = the
// first preset in the menu, each key up the next), and the main keyboard's C3..B3 do nothing.

#pragma once

#include "Engine/ParamPort.h"
#include "Engine/ParameterReader.h"
#include "Kits.h"
#include "Engine/BassVoice.h"
#include "Engine/DrumKit.h"
#include "Samples/SampleManager.h"
#include "Showoff.h"
#include "KeyboardRoles.h"
#include "Sounds.h"
#include "NoteKeys.h"
#include "Seq/BassKeys.h"
#include "Seq/Clock.h"
#include "Seq/GrooveHolder.h"
#include "Seq/GrooveModel.h"
#include "Seq/Density.h"
#include "Seq/Launcher.h"
#include "Seq/RetiringHolder.h"
#include "Seq/VariationState.h"
#include "StateXml.h"
#include <SampleCore/Json.h>
#include <HeardTime/HeardTime.h>
#include <PerKeyPressure.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>

namespace jung
{
class MidiInputWatcher;   // Platform/MidiInputs.h

// One MIDI message of up to three bytes (longer ones, e.g. system exclusive, are not Jung's business).
struct MidiMessage3
{
    uint8_t bytes[3] { 0, 0, 0 };

    int status() const { return bytes[0] & 0xf0; }
    int channel() const { return (bytes[0] & 0xf0) != 0xf0 ? (bytes[0] & 0x0f) + 1 : 0; }
    int note() const { return bytes[1]; }
    bool isNoteOn() const { return status() == 0x90 && bytes[2] != 0; }
    bool isNoteOff() const { return status() == 0x80 || (status() == 0x90 && bytes[2] == 0); }
    bool isKeyPressure() const { return status() == 0xa0; }   // poly aftertouch
    bool isChannelPressure() const { return status() == 0xd0; }
    bool isPitchWheel() const { return status() == 0xe0; }
    bool isController (int number) const { return status() == 0xb0 && bytes[1] == number; }
    int velocityByte() const { return (status() == 0x90 || status() == 0x80) ? bytes[2] : 0; }
    float velocity() const { return (float) velocityByte() * (1.0f / 127.0f); }
    int keyPressure() const { return bytes[2]; }
    int channelPressure() const { return bytes[1]; }
    int pitchWheel() const { return bytes[1] | (bytes[2] << 7); }
    int controllerValue() const { return bytes[2]; }

    static MidiMessage3 make (int b0, int b1, int b2) { return { { (uint8_t) b0, (uint8_t) b1, (uint8_t) b2 } }; }
    static MidiMessage3 keyPressureOf (int channel, int note, int value)
    {
        return make (0xa0 | ((channel - 1) & 15), note & 127, value & 127);
    }
};

struct MidiEvent
{
    int offset = 0;   // sample in the block
    MidiMessage3 message;
};

// Where each output bus is in a block's channels: its left channel's index, or -1 when the bus can't be used (not
// there, disabled, not stereo).
struct OutputLayout
{
    std::array<int, numOutputBuses> busLeftChannel {};
    OutputLayout() { busLeftChannel.fill (-1); busLeftChannel[0] = 0; }
};

class JungEngine
{
public:
    static constexpr int firstTestNote = 24;   // direct drum play: C0..G0 (0.29.0; was 36 = C1)

    // bassOnly (1.11.0): JungBass. The same presets, bass kits, samples and bass voice, but only the bass sounds, played note by
    // note at each key's own pitch: no patterns, no drums, no key that loads a preset. DUCK listens to the side chain.
    explicit JungEngine (ParamPort& params, bool bassOnly = false);
    const bool bassOnly;
    virtual ~JungEngine();

    // The shell's side ---------------------------------------------------------------------------------------------
    void prepare (double sampleRate, int maxBlock);
    void release();
    // Renders one block into `channels` (numChannels of them, all cleared first) with its MIDI (in time order).
    void process (float* const* channels, int numChannels, int numSamples, const MidiEvent* midi, int numMidi,
                  const HostInfo& host, const OutputLayout& layout);
    // JungBass: this block's side chain (1 or 2 channels; none = nullptr), set before process, forgotten after it.
    void setSideChain (const float* left, const float* right) { sideLeft = left; sideRight = right; }
    std::atomic<float> sideChainLevel { 0.0f };   // for the window's light: how far DUCK is pulling now, 0..1
    std::atomic<float> bassExpression { 0.0f };    // JungBass: the aftertouch as the bass follows it, 0..1
    // Whether the host can play an output bus right now (message thread; choosing a preset routes by it, 0.17.0).
    // A shell whose buses the host may switch off sets this; by default every bus plays.
    std::function<bool (int bus)> busUsable = [] (int) { return true; };
    void outputsChanged() { followOutputMode(); }
    // The 30 Hz work on the message thread: follows the OUTPUTS switch, identifies keyboards, applies preset keys.
    void tick();
    // Called (message thread) whenever the engine changed the preset by itself (preset keys): hosts show it.
    std::function<void()> onPresetChanged;

    std::vector<uint8_t> saveState();
    void loadState (const void* data, size_t size);

    // Factory presets (Presets.h) are the plug-in's programs: Logic lists them in its preset menu. JungBass's are the bass kits.
    int numPrograms() const;
    int currentProgram() const { return bassOnly ? bassKitProgram.load() : std::max (0, currentPreset.load()); }
    void selectProgram (int index);   // a host's choice (the same preset again is ignored: never reset a song)
    std::string programName (int index) const;

    void applyPreset (int index, bool clearStoredVariations = true);   // message thread / host
    std::atomic<int> currentPreset { 0 };
    std::atomic<int> bassKitProgram { 0 };      // the last factory bass kit applied (JungBass's program)
    std::atomic<uint32_t> presetSerial { 0 };   // 0.58.0: counts every preset applied (Showoff)
    uint32_t presetSerialAtKey = 0;   // 0.62.0 (audio thread): the preset serial at the last pattern / bass key

    // Preset keys (0.27.0): with SWITCHING on, MIDI notes C3..B3 (60..71, Logic's naming; C2..B2 until 0.29.0) load
    // a preset. The table says which preset each key loads (-1 = none); no preset is on two keys.
    // It is saved with the song; a new Jung has the presets in menu order.
    // The audio thread only notes the key; the message thread (tick) applies the preset.
    static constexpr int presetKeyLow = 60, numPresetKeys = 12;
    int getPresetForKey (int key) const;
    // Puts `preset` (-1 = none) on `key`; a key that had that preset gets this key's old one (swap).
    void setPresetForKey (int key, int preset);
    void resetPresetKeys();                      // the default: defaultPresetKeyOrder() (1.1.4)
    bool presetKeysOn() const { return reader.presetKeysOn(); }
    void applyPendingPresetKey();                // message thread (tick; tests call it)

    // Kits (Kits.h, KitStore.h; message thread): the 8 voice setups, independent of the Groove.
    // applyKit takes a factory kit id ("classic") or a user kit id ("user-kit-..."); it changes
    // only the voice parameters and samples. Returns false for an unknown id.
    // 0.112.0: the bass stays as it is (the user: choosing a drum kit never changes the bass kit); withBass also applies
    // the kit's own bass kit (an imported kit bundle). "Kit's own bass" in the BASS KIT menu means the chosen kit's.
    bool applyKit (const std::string& kitId, bool withBass = false);
    std::string getKitId() const;            // the last kit applied ("" = unknown)
    bool isKitEdited() const;                // the voices differ from that kit as applied
    // The current voices: 8 x { sample, params }, then the bass. withOutputs false leaves out each voice's
    // OUTPUT: it belongs to the host's setup (multi-output or not), not to the kit's sound.
    samplecore::json::Value captureKit (bool withOutputs = true) const;

    // Output routing (0.17.0; 0.108.0 by role). Choosing a preset or kit sends each voice to its role's output
    // in Multi, else to Main. If the host enables its outputs later (a new instance), the routing follows, as long
    // as the outputs are still as Jung set them and no song was restored.
    int autoOutputFor (int voice) const;
    // The OUTPUTS switch (0.23.0): in Stereo every voice plays on Main whatever its OUTPUT says, and the window
    // shows no OUTPUT menus (0.20.0).
    bool isMultiOutput() const;
    bool areOutputsAuto() const { return outputsAuto.load(); }
    std::string saveKitAs (const std::string& name, std::string& error);   // -> the new id
    // Bundles (0.77.0, Bundle.h): the current kit, or the whole preset (Groove, kit, bass, settings), as one .jung file
    // with the audio of its user samples; import installs those samples into the user folder and loads it.
    bool exportBundle (const std::filesystem::path& dest, bool wholePreset, std::string& error);
    bool importBundle (const std::filesystem::path& src, std::string& report, std::string& error);
    std::atomic<int> userKitRevision { 0 };   // bumped when user kit files change

    // Bass kits (0.93.0, BassKits.h; message thread): the bass voice's setup as a kit of its own. Every drum kit points to
    // a bass kit, applied with it; applyBassKit changes only the bass. id: a factory "bass-..." or user "user-bass-...";
    // "" = the drum kit's own bass (its bass kit, or a user kit's saved bass). False for an unknown id.
    bool applyBassKit (const std::string& id);
    std::string getBassKitId() const;        // the bass kit applied ("" = the kit's own saved bass, or unknown)
    std::string getKitBassKitId() const;     // the bass kit the current drum kit points to ("" = its own saved bass)
    bool isBassKitEdited() const;            // the bass differs from that bass kit as applied
    samplecore::json::Value captureBass() const;   // { sample, params } (params without "bass_", no playing choices)
    std::string saveBassKitAs (const std::string& name, std::string& error);   // -> the new id, applied
    bool deleteBassKit (const std::string& id);
    std::atomic<int> userBassKitRevision { 0 };
    // An imported recording (0.93.0): its user sample as a new user bass kit (the import settings), applied.
    std::string createBassKitFromSample (const std::string& sampleId, const std::string& name, std::string& error);
    // The import panel's audition: the analysed zones play on the bass (sample mode, the import settings) and every key
    // auditions them, before anything is written. end (false) puts the bass back as it was.
    void beginImportPreview (std::unique_ptr<SampleData> zones);
    void endImportPreview (bool keep);
    bool isImportPreviewing() const { return importPreviewing; }

    // The parameters (the shell's) and the sample library (UI: message thread only).
    ParamPort& getParams() { return port; }
    const SampleLibrary& getLibrary() const { return library; }
    // 0.76.0: reads the user sample folder again (after the sample editor saved one); the sample menus follow.
    int rescanUserSamples() { return library.rescanUser(); }
    SampleManager& getSamples() { return samples; }

    // Sounds (1.12.0, Sounds.h; message thread): several kinds of sample in one voice. Part of the drum kit.
    std::vector<Sound> getSounds() const;
    void setSounds (std::vector<Sound> list);                // loads the samples that changed; the patterns and NOTES follow
    std::vector<int> soundsOfVoice (int voice) const;        // their places in the list
    bool voiceHasSounds (int voice) const { return ! soundsOfVoice (voice).empty(); }
    static int slotOfSound (int k) { return SampleManager::firstSoundSlot + k; }
    // The voice's own sample becomes its first sound, playing as before (nothing if it has sounds already, or no sample).
    bool giveVoiceSounds (int voice);
    // The other way, for a voice with one sound: its sample and settings are the voice's own again.
    bool takeVoiceSounds (int voice);

    // The Groove (message thread). Selecting one keeps the playing pattern number.
    GrooveHolder& getGrooves() { return grooves; }
    bool selectFactoryGroove (const std::string& id);

    // Groove editing and user Grooves (M9b, message thread).
    // applyGrooveEdit: plays the edited Groove from the next block (the song keeps it); the
    // stored variations of `changedPattern` are cleared (-1 = all, -2 = none, e.g. a rename).
    bool applyGrooveEdit (const std::string& json, int changedPattern, std::string& error);
    bool selectUserGroove (const std::string& id);
    std::atomic<bool> grooveEdited { false };        // the playing Groove differs from its file
    std::atomic<int> userGrooveRevision { 0 };       // bumped when user Groove files change

    // 0.76.0, the sample editor: while auditionSlot >= 0 (a drum voice, or SampleManager::bassSlot) every MIDI key
    // plays that sample instead of patterns, bass keys or presets (bass: an octave below the key's pitch, 0.78.1, through
    // the engine's zone choice; a drum voice: C1 (MIDI 36) slice 1, C#1 slice 2, ...), and the patterns don't play that
    // voice. A key pressed before it opened still ends as it began (its release goes to the patterns).
    std::atomic<int> auditionSlot { -1 };
    std::atomic<bool> auditionHeldTakes { false };   // bass: play the takes for held notes (else for short notes)
    std::atomic<int> auditionZone { -1 };            // the zone the last audition played (the editor highlights it)
    std::atomic<int> auditionCount { 0 };            // bumped by every audition note (tests, the editor)
    void previewZone (int slot, int zone) { zonePreviewRequest.store (slot * 4096 + std::clamp (zone, 0, 4095)); }
    // 0.79.0: two keyboards (KeyboardRoles.h). Message thread unless noted.
    void setSecondKeyboard (bool on);
    bool isSecondKeyboardOn() const { return secondKeyboardOn.load(); }
    void swapKeyboards();                                   // a long press on KBD 2
    const KeyboardRoles& getKeyboardRoles() const { return keyboardRoles; }
    void updateKeyboards();                                 // tick: listen while a role is unknown, match, route
    std::vector<KeyboardRoles::Card> takeKeyboardCards();
    bool allowDeviceListening = true;                       // tests: false (they inject device notes)
    void testDeviceNote (const std::string& device, int note, int channel, double ms);
    static double nowMs();                                  // the clock device notes are timed by
    int presetForPresetKeyboardNote (int note) const;       // any thread: the preset keyboard's list (-1 = nothing)
    // 0.79.1: the preset keyboard's own list, one key per preset from C2 (MIDI 48); keys below C2 do nothing. Default =
    // the preset menu's order. Saved with the song (PRESETKEYS2).
    static constexpr int presetKeyboardLow = 48;
    static constexpr int maxPresetKeyboardKeys = 64;
    int numPresetKeyboardKeys() const;
    int getPresetForKey2 (int key) const;
    void setPresetForKey2 (int key, int preset);   // a preset on one key only (swaps)
    void resetPresetKeys2();                       // the default
    // Plays one hit at the next block (the editor previews a placed step). Lock-free.
    void previewHit (int voice, float velocity) { previewRequest.store ((voice & 7) * 128 + std::clamp ((int) (velocity * 127.0f), 1, 127)); }
    // Where the playing pattern is: its index (-1 = none) and the position in quarter notes from the pattern's start.
    std::atomic<int> playheadPattern { -1 };
    std::atomic<float> playheadPosition { 0.0f };
    // 0.25.0: the host's meter as last reported (Logic reports it while it runs Jung: always while
    // playing, and while stopped only when Jung's track is selected), and the meter of the
    // pattern set in use (numerator * 100 + denominator).
    std::atomic<int> hostMeter { 404 };
    std::atomic<int> playingMeter { 404 };

    // NOTES mode (1.11.0, NoteKeys.h). The map follows the kit and the two key choices; the player's own choices are saved with
    // the song (NOTEKEYS). Message thread, but for noteKey (any thread).
    bool isNotesMode() const { return reader.notesMode(); }
    notekeys::Key noteKey (int note) const { return noteMap[(size_t) (note & 127)].load (std::memory_order_relaxed); }
    notekeys::Override getNoteOverride (int note) const { return noteOverrides[(size_t) (note & 127)]; }
    void setNoteOverride (int note, const notekeys::Override&);
    bool hasNoteOverrides() const;
    void clearNoteOverrides();                               // "Standard keys"
    void updateNoteMap();                                    // tick; after anything that changes it
    std::array<notekeys::Source, numVoices> noteSources() const;
    notekeys::Key standardNoteKey (int note) const;          // before any choice of the player's (message thread)
    int homeOf (int player) const;                           // 1.12.0: the voice a key's number belongs to (message thread)
    void playNoteKey (int note) { noteKeyRequest.store (note & 127); }   // the window: a key clicked. Lock-free.
    std::atomic<int> lastNoteKey { -1 };                     // for the UI: the last key played, a count, and the keys held
    std::atomic<uint32_t> noteKeyCount { 0 };
    std::array<std::atomic<uint64_t>, 2> noteKeysHeld {};

    // What the last song load reported (missing samples, an unreadable part, a newer version).
    // Empty = everything loaded. Message thread.
    std::string getLoadReport() const;

    // Stored variations (M6, message thread). Clearing takes effect at the next audio block;
    // new variations are then generated with a new seed.
    void clearVariations (int pattern) { variationStores.get()->requestClear (pattern); }
    void clearAllVariations() { variationStores.get()->requestClearAll(); }
    std::array<int, numPatterns> variationCounts() const { return variationStores.get()->counts(); }

    // 1.5.1: how long after a block is processed it is heard; the window's moving displays wait as long (Window/Live.h)
    ny::HeardClock heardClock;
    double getSampleRate() const { return engineRate; }

    // For the UI: playing and pending pattern (0-based, -1 = none), stop pending.
    std::atomic<int> playingPattern { -1 }, pendingPattern { -1 };
    std::atomic<bool> drumsPlaying { false };   // false while only the bass line plays (0.30.0)
    std::atomic<bool> stopPending { false };
    std::atomic<float> patternPressure { 0.0f };   // smoothed pattern aftertouch (M7)
    std::atomic<float> bassPressure { 0.0f };      // smoothed pressure on the bass keys (0.36.0: its own meter)
    std::atomic<int> densityLevel { 0 };           // the pressure level: 0, 1 = polyrhythm, 2 = extra (0.9.0)
    std::atomic<float> grooveIntensity { 0.0f };   // the mod wheel's groove intensity, -1..1 (0.7.0)
    std::atomic<float> modWheelPosition { 0.0f };  // the wheel itself, 0..1 (0.35.0: the footer meter)
    std::atomic<int> bassPressureLevel { 0 };      // 0, 1 = human, 2 = rolling (0.35.0)
    std::atomic<float> pitchWheelPosition { 0.0f }; // -1..1
    std::atomic<int> polyKind { 0 };               // the playing pattern's tuplet (0 triplets, 1 quintuplets)
    std::atomic<int> styleLevel { 0 };             // the mod wheel's style level, 0..2 (0.9.1)
    std::atomic<int> pressureStyle { 0 };          // the playing pattern's style (0 busy, 1 rolls, 2 double)
    std::array<std::atomic<uint32_t>, numVoices> voiceTriggers {};   // hit counters for the UI's lights
    std::array<std::atomic<float>, numVoices> voiceVelocity {};    // 0.65.2: the last hit's velocity (Showoff 2)
    std::array<std::atomic<uint32_t>, numVoices> partTriggers {};    // 1.12.0: the same by what was hit (a voice may hold several drums)
    std::array<std::atomic<float>, numVoices> partVelocity {};
    std::array<std::atomic<uint32_t>, maxSounds> soundTriggers {};   // ... and by sound (the SOUNDS panel's lights)
    // The bass (0.29.0), for the UI: notes played, the last note (MIDI, -1 = none), and the keys'
    // tonality: -1 = silent (no key), -2 = turned off in Latch (0.31.0), else root * 16 + scale
    // (15 = the pattern's own scale).
    std::atomic<uint32_t> bassTriggers { 0 };
    std::atomic<uint32_t> bassKeyPresses { 0 };   // 0.58.0: every bass key pressed (Showoff)
    // Showoff (0.58.0, Showoff.h): the window's SHOWOFF button (not saved: off in every new session) and what it has
    // already announced since it was switched on (message thread only). 0.65.0: three states, 0 off, 1 the cards,
    // 2 the stage with the players (UI/ShowoffStage).
    std::atomic<int> showoffMode { 0 };
    showoff::Detector showoffDetector;
    std::atomic<int> bassNoteNow { -1 };
    int64_t lastBassStart = std::numeric_limits<int64_t>::min() / 2;   // 0.73.0: the sample the last bass note was plucked (audio thread)
    int64_t bassLateUntil = std::numeric_limits<int64_t>::min();   // 0.74.0: a new start right after a pluck
    std::atomic<int> bassTonality { -1 };
    // Plays one bass note at the next block (the editor previews a placed note). Lock-free.
    // 1.7.6: a voice's name clicked in the window: one hit of a drum voice (0..7), a short note of the bass (8 =
    // SampleManager::bassSlot): the bass keys' root, E without keys, in the lines' usual register.
    void previewVoice (int slot);
    void previewBass (int midiNote) { previewBassRequest.store (std::clamp (midiNote, 0, 127)); }
    // The note a bass step would play now: the keys' root and scale, or C and the pattern's scale
    // while the keys are silent (the editor's preview and labels).
    int bassNoteForPreview (const BassStep& step, const Pattern& pattern) const;
    std::atomic<int> selectedVoice { 0 };   // the voice the window edits (kept while it is closed)

    // Tests only: when set, every pattern step triggered is appended here (allocates; never set in the plug-in).
    struct TriggerRecord { int64_t sample; int voice; float velocity; int note = -1; int slice = -1; };   // voice 8 = bass (note)
    std::vector<TriggerRecord>* testTriggerLog = nullptr;
    std::vector<int64_t>* testBassReleaseLog = nullptr;   // tests: the samples where the bass note was released (0.45.0)

private:
    void setLoadReport (const std::string&);
    bool handleMidi (const MidiMessage3&, int offset);   // true = the pattern schedule changed
    // 1.8.0: a hit as VELOCITY makes it: its strength, and the recording that fits it
    struct Hit { float velocity; int slice; };
    // 1.12.0: who plays a hit of a Groove part: a sound that takes it (and the slice as the sound counts it), else the voice
    struct Player { int index; int slice; };
    Player playerOf (int part, int slice, float velocity) const;
    int playerOfSlot (int slot) const { return slot >= SampleManager::firstSoundSlot ? firstSound + slot - SampleManager::firstSoundSlot : slot; }
    void playPart (int part, float velocity, int slice, int turn, int offset, bool duck = true);
    std::array<int, maxSounds> soundTurn {};                 // keys and clicks (audio thread)
    std::vector<Sound> sounds;                               // message thread, under kitLock (saving may come from another)
    RetiringHolder<SoundSet> soundSets;
    std::atomic<int> halfHat { -1 };                         // the player of a half-open hi-hat (NOTES, the wheel half way)
    Hit hitOf (int voice, float velocity, int slice, int turn, int offset) const;
    void playDrum (int voice, float velocity, int slice, int turn, int offset, bool duck, float keyTune = 0.0f, float keyDecayMs = 0.0f, bool ring = false, bool even = false, int drum = 0);
    // NOTES mode, audio thread
    void handleNotesMidi (const MidiMessage3&, int offset);
    void followPlayMode();
    void playKey (int note, float velocity, int offset);
    // JungBass, audio thread
    void processBass (float* const* channels, int numSamples, const MidiEvent* midi, int numMidi, const HostInfo& host);
    void handleBassMidi (const MidiMessage3&, int offset);
    void playBassKey (int note, float velocity, int offset, bool slide);
    void renderBass (int start, int numSamples);
    void updateExpression (const Timeline&);                 // every mod::controlInterval samples of song position
    void followSideChain (int numSamples);
    const float* sideLeft = nullptr;
    const float* sideRight = nullptr;
    std::vector<float> duckCurve;                            // this block's gains, sample by sample
    bool duckCurveOn = false;
    std::array<float, 3> sideLow {};
    float sideEnv = 0.0f, sidePull = 0.0f;
    std::array<float, 128> keyPressureNow {};
    float sharedPressure = 0.0f, pressureSmooth = 0.0f, wheelSmooth = 0.0f;
    void shapeBass();
    float shapedBright = 0.0f, shapedLoud = 0.0f;
    BassSettings bassShaped {};                              // bassSettings with brightness and loudness on top
    float hatOpening() const;                                // 0 = closed .. 1 = open
    void hatMoved();
    std::array<std::atomic<notekeys::Key>, 128> noteMap {};
    std::array<notekeys::Override, 128> noteOverrides {};    // message thread
    std::array<notekeys::Source, numVoices> mappedSources {};
    std::vector<Sound> mappedSounds;
    notekeys::Drums mappedDrums;
    int mappedChoices = -1;
    std::atomic<int> noteKeyRequest { -1 };
    bool notesNow = false, hatWasOpen = false;
    int footPedal = -1;                                      // CC 4, -1 = never moved
    struct HeldBass { int note = 0; float velocity = 0.0f; };
    std::array<HeldBass, 16> heldBass {};                    // the bass keys held, the last one plays
    int heldBassCount = 0;
    std::array<int, 8> liveTurn {};   // keys and clicks take turns through the takes of one strength
    void collectSequencerEvents (int from, bool beatsAfterFrom);
    void renderUntil (int& pos, int to);
    void updateTimeline (const HostInfo& host, int numSamples);
    Timeline timelineAt (int offset) const;   // song position at a sample of this block
    void renderVoices (int start, int numSamples);

    ParamPort& port;
    ParameterReader reader { port };
    SampleLibrary library;
    SampleManager samples { library };   // declared before `kit`: the kit (and the hits
                                         // playing samples) must be destroyed first
    KitSettings kitSettings {};
    DrumKit kit;
    BassSettings bassSettings {};
    BassVoice bass;
    BassKeys bassKeys;
    std::atomic<int> previewBassRequest { -1 };
    std::atomic<int> uiTonality { -1 };

    // The master volume's 20 ms glide: multiplicative steps per sample, so a change in dB glides evenly.
    struct GainGlide
    {
        float current = 1.0f, target = 1.0f, step = 1.0f;
        int countdown = 0, rampSamples = 0;
        void reset (double rate, double seconds) { rampSamples = (int) std::floor (seconds * rate); current = target; countdown = 0; }
        void setNow (float v) { current = target = v; countdown = 0; }
        void setTarget (float v);
        bool gliding() const { return countdown > 0; }
        float skip (int n);
    } masterGain;
    double engineRate = 0.0;   // 0 until prepare()

    // This block's output: the shell's channels, and where each voice and the bass write.
    float* const* outChannels = nullptr;
    int outChannelCount = 0;
    std::array<int, numVoices> voiceChannel {};
    int bassChannel = 0;

    // Sequencer: clock (M4), Groove and pattern launcher (M5), and this block's steps.
    Clock clock;
    BlockTime blockTime;
    GrooveHolder grooves;   // declared before `launcher`, which points into its Groove
    RetiringHolder<VariationStore> variationStores;   // also before `launcher`
    Variations variations;
    Launcher launcher;
    std::array<SeqEvent, PatternPlayer::maxEventsPerBlock> seqEvents {};
    int seqCount = 0, seqNext = 0;
    std::array<int, 64> beatOffsets {};   // beat boundaries in this block (density switches)
    int beatCount = 0, beatNext = 0, blockSamples = 0;
    DensityControl density;
    DensityControl bassDensity;   // 0.35.0: poly pressure on the bass keys -> bass variations
    std::atomic<int> previewRequest { -1 };
    std::atomic<int> zonePreviewRequest { -1 };   // 0.76.0
    // 0.79.0: two keyboards
    std::atomic<bool> secondKeyboardOn { false };
    KeyboardRoles keyboardRoles;                           // message thread
    std::atomic<uint16_t> presetChannelMask { 0 };         // the preset keyboard's channels (0 = not ready)
    std::atomic<bool> identifyingKeyboards { false };      // the audio thread reports notes for matching
    std::atomic<int> pendingPresetIndex { -1 };            // a preset keyboard key (audio thread -> tick)
    std::array<std::atomic<int>, 64> presetKeyTable2 {};   // 0.79.1
    std::array<uint16_t, 128> kbdSwallowed {};              // 0.79.1 (audio thread): per note, the channels whose press KBD 2 took
    std::array<int, 64> menuOrder {};                      // preset indices in the window's menu order
    int menuOrderCount = 0;
    struct HostNote { int note = 0, channel = 1; double ms = 0.0; };
    // Logic's notes for matching: one writer (the audio thread), one reader (tick).
    std::array<HostNote, 256> hostNotes;
    std::atomic<uint32_t> hostNoteWrite { 0 }, hostNoteRead { 0 };
    struct DeviceNote { std::string device; int note = 0, channel = 1; double ms = 0.0; };
    std::mutex deviceNoteLock;
    std::vector<DeviceNote> deviceNotes;                   // from the MIDI thread
    std::vector<HostNote> pendingHostNotes;                // 0.84.0: Logic's notes waiting (up to 0.7 s) for their device's
    std::unique_ptr<MidiInputWatcher> deviceListener;
    double deviceListOpenedMs = 0.0;
    std::vector<KeyboardRoles::Card> keyboardCards;
    std::array<bool, 128> auditionNote {};         // keys pressed while auditioning (audio thread)
    int auditionNotesHeld = 0;
    bool auditionWasBass = false;
    int auditionZoneOf (int slot, int note, bool held) const;   // the zone a key plays (audio thread)

    Timeline blockTimeline;   // song position at the start of this block
    int64_t internalSample = 0;     // our own running position, used while the host is stopped

    float modWheelIntensity() const;   // audio thread
    float masterVelocity (int offset) const;   // 1.9.0: MASTER VELOCITY with its wheel and aftertouch at this sample, -100..+100 (audio thread)
    bool updateIntensity();            // 1.10.0: the mod wheel or aftertouch, the higher; true = it changed
    float pushOf (int voice, int offset) const;    // a drum voice's own VELOCITY and the master's together
    float pitchWheel = 0.0f;           // -1..1 (audio thread)
    float swingTarget = 0.5f;          // the Swing parameter this block (applied on beats)
    int modWheel = 0;
    std::array<bool, 128> keyDown {};     // notes held now (any channel)
    // The keys held per MIDI channel, so MPE channel pressure (one channel per key) counts
    // per key (0.36.0; the PerKeyPressure library since 0.38.0, see DEV/Libs/PerKeyPressure/README.md).
    perkey::KeyRouter keyRouter;
    int numKeysDown = 0;
    int64_t keysQuietSince = std::numeric_limits<int64_t>::min() / 2;   // when the last key was released
    int64_t blockStartSample = 0;         // internalSample at the start of this block
    bool modWheelTouched = false;
    mutable std::recursive_mutex reportLock;
    std::string loadReport;
    void applyFactoryKit (const Kit& kit, bool withBass);
    void foldMaster();                           // JungBass
    void setKitBassPointer (const std::string& kitPointer);   // the drum kit's own bass kit, the bass left as it is
    void applyBassPreset (const VoicePreset& preset);
    void applyKitVoices (const samplecore::json::Value& voices, bool withBass);
    void setKitState (const std::string& id);   // remembers the kit and its as-applied voices
    void applyBassEntry (const samplecore::json::Value& bass);  // a user kit's 9th entry / a user bass kit's "bass"
    void setBassKitState (const std::string& id, const std::string& kitPointer);
    std::string drumsSnapshot() const;           // the 8 voices without OUTPUT (the kit's "edited")
    std::string bassKitId, bassSnapshot, kitBassKitId;   // under kitLock
    samplecore::json::Value importRestore;        // the bass before the import preview
    std::string importRestoreId, importRestoreKitPointer;
    bool importPreviewing = false;
    void applyAutoOutputs();
    std::array<int, numVoices> autoOutputs {};   // what applyAutoOutputs set last
    std::atomic<bool> outputsAuto { false };
    std::atomic<bool> wasMultiOutput { false };   // the mode the outputs were last routed for
    void followOutputMode();
    std::array<std::atomic<int>, numPresetKeys> presetKeyTable;
    std::atomic<int> pendingPresetKey { -1 };   // set by the audio thread, applied by tick
    mutable std::recursive_mutex kitLock;
    std::string kitId, kitSnapshot;

    JungEngine (const JungEngine&) = delete;
    JungEngine& operator= (const JungEngine&) = delete;
};
} // namespace jung
