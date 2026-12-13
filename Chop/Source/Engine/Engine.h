// Chop's engine (1.3.0): everything the plug-in does, with no plug-in framework in it - the instruments (SamplePlay's
// General, Bass, Drums, Chords) playing the takes, the note preview, the effects, the output limiters and the Volume,
// whose aftertouch it is (PerKeyPressure), the document (the recording, its analysis, the owner's review) and building
// the takes on a worker thread, the presets, and the state a song saves. The plug-in shell (Source/Shell, makeasound)
// and the window (Source/Gui) are around it.
//
// The shell gives it a Host: the parameters' values (each shell keeps its own host parameters, built from
// Parameters.h), the message thread (post: run a job there; the engine never blocks it), and when the preset list or
// the current preset changed. The shell calls prepare / process from the audio thread, idle() twice a second from the
// message thread, and everything else from the message thread.
//
// MIDI comes as raw messages (1-3 bytes and a frame offset); they become SamplePlay's NoteEvents as every Chop has
// played them (velocity = byte x (1 / 127), pressure = byte / 127, the wheel = (raw - 8192) / 8192 below the centre,
// / 8191 above).

#pragma once

#include "Parameters.h"
#include "Timeline.h"
#include "../Generate/Generate.h"
#include "../Core.h"
#include "../Review/Review.h"
#include "../Play/BassKeyboard.h"
#include "../Play/DrumKeyboard.h"
#include "../Play/ChordKeyboard.h"
#include "../Play/Limiter.h"
#include "../Play/Effects.h"
#include "../Presets/Presets.h"
#include "../Export/Writer.h"
#include "PerKeyPressure.h"
#include <SamplePlay/SamplePlay.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace sc
{
class Engine
{
public:
    struct Host
    {
        virtual ~Host() = default;
        virtual float param (params::Id) const = 0;                 // plain value (any thread)
        virtual void setParam (params::Id, float plain) = 0;        // message thread: tells the host (automation)
        virtual void post (std::function<void()>) = 0;              // run on the message thread, later
        virtual bool onMessageThread() const = 0;
        virtual void presetsChanged() {}                            // the list or the current one
        virtual bool editorOpen() const { return false; }           // a window does the relabelling itself
    };

    explicit Engine (Host&);
    ~Engine();

    // --- the audio thread ---
    struct Midi
    {
        int offset = 0;            // frames into the block
        unsigned char bytes[3] {};
        int size = 0;
    };
    void prepare (double sampleRate, int maxBlock);
    // Fills out[0 .. numOut) (1 or 2 channels; cleared first) for numFrames, the MIDI sorted by offset
    void process (float* const* out, int numOut, int numFrames, const Midi* midi, int numMidi);
    double tailSeconds() const { return Effects::tailSeconds; }

    // --- the message thread ---
    void idle();   // twice a second: frees retired zone sets, relabels for an instrument changed with no window, rescans presets
    // 2.6.0 (the owner: the reverb's defaults - "mild reverb for general, none for bass, mild for chords, very light for
    // drums"): each instrument keeps its own Reverb amount; switching instrument puts that one's on the knob (the
    // knob's own default the first time). Clear and a preset that names no reverb use the defaults. Called by idle()
    // and the window's timer; the song saves the four amounts ("reverbByInstrument").
    void followInstrument();
    static float defaultReverb (int c) { return c == generalInstrument ? 0.08f : c == chordInstrument ? 0.15f : c == drumInstrument ? 0.10f : 0.0f; }

    // the document: the recording, its analysis (as analysed)
    struct Document
    {
        std::filesystem::path file;
        std::shared_ptr<const Audio> audio;
        std::shared_ptr<const Analysis> original;
    };
    Document document() const { return doc; }
    void setDocument (const std::filesystem::path&, std::shared_ptr<const Audio>, std::shared_ptr<const Analysis>);
    void clearDocument();   // 0.42.0 (the owner's Clear): no recording, no preset, nothing to play (the settings stay)
    std::function<void()> onDocumentLoaded;   // a song's recording / a preset finished loading
    void rebuild (std::shared_ptr<const Audio>, const Analysis& shown, HeldChoice);   // the takes, on the worker
    bool takesReady() const { return readyGeneration.load() == generation.load(); }
    float takesProgress() const { return prepareProgress.load(); }
    void setReview (const Review& r) { review = r; }
    // 2.2.0 (the owner: "the sample display on the main panel to reflect only the processed samples"; "Chop never to
    // play an unprocessed sample"): the takes as the keys play them, laid out on the recording's timeline (Timeline.h);
    // the window draws it, the note preview plays it. Null until the first are made; the version counts each new one.
    std::shared_ptr<const TakeTimeline> shownTakes() const { std::lock_guard<std::mutex> l (shownLock); return shownSet; }
    int shownTakesVersion() const { return shownVersion.load(); }

    // presets (0.35.0)
    std::string currentPresetName() const { return currentPreset; }
    std::vector<std::string> presetList() const { std::lock_guard<std::mutex> l (presetLock); return presetNames; }
    std::vector<presets::Entry> presetEntries() const { std::lock_guard<std::mutex> l (presetLock); return entries; }
    void refreshPresets();
    bool savePreset (const std::string& name, const WriteResult&, std::string& error);
    bool loadPreset (const std::string& name);
    int presetsVersion() const { return presetChanges.load(); }
    // the host's programs: the presets ("Category: Name"), at least one
    int numPrograms() const;
    int currentProgram() const;
    std::string programName (int) const;
    void setCurrentProgram (int);   // any thread (moved to the message thread)

    // the state a song saves: the parameters (plain values by id) + "document", "preset", "version"
    std::map<std::string, std::string> state() const;
    void restore (const std::map<std::string, std::string>&);   // message thread

    // playing (the window's Play buttons, the keyboard's views); 2.2.0: the preview plays a note's processed take
    // (shownTakes' frames); 2.3.0 (the owner): a left-out note (no take) its original, from 4 ms before its onset to its
    // end (or end click). False if there's nothing to play (the takes not made yet, a note with no audio).
    bool playNote (const Note&);
    void stop() { preview.stop(); originalPreview.stop(); }
    // 2.14.0: a note from the window itself (the mini keyboard clicked, the computer's keys), as MIDI channel 1 on the
    // chosen instrument; velocity 0 = its release. One thread sends (the window's)
    void playKey (int key, int velocity);
    // 2.16.0: the document with its generated samples, as the rebuild made them (for Write; Drums: none)
    generate::Result withGenerated (std::shared_ptr<const Audio>, const Analysis& shown);
    bool playPlace (int from, int end);   // the preview: a stretch of the takes' timeline (a generated take)
    bool isPlaying() const { return preview.isPlaying() || originalPreview.isPlaying(); }
    int position() const { return preview.isPlaying() ? preview.position() : originalPreview.position(); }
    sampleplay::GeneralInstrument& keys() { return general; }
    BassKeyboard& bassKeys() { return bass; }
    DrumKeyboard& drumKeys() { return drums; }
    ChordKeyboard& chordKeys() { return chords; }
    enum Choice { generalInstrument = 0, bassInstrument = 1, drumInstrument = 2, chordInstrument = 3 };
    Choice instrumentChoice() const { return (Choice) std::clamp ((int) std::lround (host.param (params::instrument)), 0, 3); }
    int keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const;
    int playingNote() const;
    bool hasZones() const;
    int envelopeStage() const { return instrumentChoice() == chordInstrument ? chords.instrument().envelopeStage() : general.envelopeStage(); }
    float envelopeLevel() const { return instrumentChoice() == chordInstrument ? chords.instrument().envelopeLevel() : general.envelopeLevel(); }
    float pressureNow() const;
    int lastKey() const { return lastKeyOn.load (std::memory_order_relaxed); }
    bool keyDown (int key) const { return key >= 0 && key < 128 && keysDown[(size_t) key].load (std::memory_order_relaxed); }
    float takeLimiterReduction() { return limiterReduction.exchange (1.0f); }   // 1 = none
    void applyEnvelopeKit (int k);    // sets A D S R to the kit's
    void envelopeEdited();            // after a slider: "Custom" unless it still matches the kit

    // the labels by instrument (see the comments in Engine.cpp)
    static constexpr double generalMinVibratoCents = 55.0;   // 2.12.0 (the owner: "raise the threshold"; 40 c from 0.24.0)
    static constexpr double drumMinSeconds = 0.05;
    static constexpr int dynamicPlay = params::dynamicPlay;
    static constexpr int polyphonicVoices = 10;
    static LabelOptions labelOptionsFor (Choice);
    static Analysis labelledFor (Choice, const Audio&, const Analysis& original, std::vector<Note>* leftOut = nullptr);
    static Analysis labelledWithUnusable (Choice, const Audio&, const Analysis& original);
    static int labelClass (Choice c) { return c == generalInstrument ? 0 : c == chordInstrument ? 2 : c == drumInstrument ? 3 : 1; }

private:
    Host& host;
    float param (params::Id p) const { return host.param (p); }
    int index (params::Id p) const { return (int) std::lround (host.param (p)); }
    bool on (params::Id p) const { return host.param (p) >= 0.5f; }
    void set (params::Id p, float plain) { host.setParam (p, plain); }
    void loadInBackground (const std::filesystem::path&);
    void presetChanged();

    // the worker: one job at a time, in order; waited for on deletion
    void addJob (std::function<void()>);
    std::thread workerThread;
    std::mutex jobLock;
    std::condition_variable jobWake;
    std::deque<std::function<void()>> jobs;
    bool stopping = false;

    Limiter userLimiter;
    bool userLimiting = false;
    double volumeGain = 1.0, volumeCoeff = 0.001;
    std::atomic<float> limiterReduction { 1.0f };
    Effects effects;
    std::atomic<bool> effectsReset { false };
    sampleplay::GeneralInstrument general;
    BassKeyboard bass;
    DrumKeyboard drums;
    ChordKeyboard chords;
    sampleplay::RegionPlayer preview;           // the processed takes (TakeTimeline)
    sampleplay::RegionPlayer originalPreview;   // 2.3.0: the recording, for left-out notes only
    Limiter limiter;
    bool limiting = false;
    int longKind = 0, vibratoKind = 2;
    perkey::KeyRouter router;
    std::array<std::atomic<bool>, 128> keysDown {};
    std::atomic<int> lastKeyOn { -1 };
    std::vector<Midi> routed;   // (reserved in prepare: no allocation while playing)
    std::array<std::array<unsigned char, 3>, 256> windowKeys {};   // 2.14.0: playKey's, read by the audio thread
    std::atomic<unsigned> windowWrite { 0 }, windowRead { 0 };
    std::vector<Midi> windowMidi;
    generate::Cache generatedCache;   // 2.16.0: the shifted audio, kept between rebuilds
    std::vector<sampleplay::NoteEvent> events;
    // 2.19.0: the sustain pedal (CC 64, 64+ = down, any channel). General / Bass / Drums: a key let go while it is down
    // keeps sounding (its key-up held back) until the pedal lifts; a held-over key struck again starts afresh. Chords
    // gets the key-ups as they come and the pedal as two marker events (ChordKeyboard::pedalDownKey / pedalUpKey).
    std::array<bool, 128> sustainedKeys {};
    bool pedalDown = false;
    std::vector<sampleplay::NoteEvent> chordEvents;
    Document doc;
    std::atomic<int> generation { 0 }, readyGeneration { -1 };
    std::atomic<float> prepareProgress { 1.0f };
    std::string pendingDocument;
    std::string currentPreset;
    // 2.20.0: a program a host picked off the message thread, until its posted load runs (-1: none). The host reads
    // it back and saves it at once (VST3 hosts do: its program parameter); a state restored meanwhile cancels it.
    std::atomic<int> programAsked { -1 };
    int presetScan = 0;
    std::vector<std::string> presetNames;
    std::vector<presets::Entry> entries;
    mutable std::mutex presetLock;
    std::atomic<int> presetChanges { 0 };
    Review review;
    std::atomic<int> builtFor { -1 };
    mutable std::mutex shownLock;
    std::shared_ptr<const TakeTimeline> shownSet;
    std::atomic<int> shownVersion { 0 };
    void setShown (std::shared_ptr<const TakeTimeline>);   // the worker: the preview gets it on the message thread
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::array<float, 4> reverbFor { defaultReverb (generalInstrument), defaultReverb (bassInstrument), defaultReverb (drumInstrument),
                                     defaultReverb (chordInstrument) };   // by Choice
    int reverbInstrument = -1;   // whose amount the knob shows now (-1: none yet: the first follow sets the default)
    void reverbBelongsTo (Choice c) { reverbInstrument = (int) c; reverbFor[(size_t) c] = param (params::fxReverb); }
};
} // namespace sc
