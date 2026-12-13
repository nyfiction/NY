#include "Engine.h"
#include "../Detect/BestTakes.h"
#include <sstream>
#include "../Presets/ZoneDocument.h"
#include "../Text.h"
#include <SamplePlay/FromSampleCore.h>
#include <cmath>
#include <map>
#include <system_error>

#ifndef CHOP_VERSION
 #define CHOP_VERSION "?"
#endif

namespace sc
{
namespace
{
    // Tiny numbers flushed to zero while processing (the CPU's flush-to-zero mode), as plug-ins do
    struct FlushDenormals
    {
       #if defined (__aarch64__)
        uint64_t saved = 0;
        FlushDenormals()
        {
            asm volatile ("mrs %0, fpcr" : "=r" (saved));
            const uint64_t on = saved | (uint64_t (1) << 24);
            asm volatile ("msr fpcr, %0" :: "r" (on));
        }
        ~FlushDenormals() { asm volatile ("msr fpcr, %0" :: "r" (saved)); }
       #endif
    };

    double gainOf (double db, double silentAt) { return db > silentAt ? std::pow (10.0, db * 0.05) : 0.0; }

    // A raw MIDI message as SamplePlay's NoteEvent; false for one it doesn't play
    bool toNoteEvent (const Engine::Midi& m, sampleplay::NoteEvent& e)
    {
        if (m.size < 1)
            return false;
        const int status = m.bytes[0] & 0xF0, a = m.size > 1 ? m.bytes[1] & 0x7F : 0, b = m.size > 2 ? m.bytes[2] & 0x7F : 0;
        if (status == 0x90 && b > 0)
        {
            e.type = sampleplay::NoteEvent::on;
            e.key = a;
            e.velocity = (float) b * (1.0f / 127.0f);
        }
        else if (status == 0x80 || status == 0x90)
        {
            e.type = sampleplay::NoteEvent::off;
            e.key = a;
        }
        else if (status == 0xA0)   // a key's pressure (poly aftertouch)
        {
            e.type = sampleplay::NoteEvent::pressure;
            e.key = a;
            e.velocity = (float) b / 127.0f;
        }
        else if (status == 0xD0)   // every held key
        {
            e.type = sampleplay::NoteEvent::pressure;
            e.key = -1;
            e.velocity = (float) a / 127.0f;
        }
        else if (status == 0xE0)   // the wheel, -1..1 (8192 = centre)
        {
            e.type = sampleplay::NoteEvent::bend;
            const int w = (a | (b << 7)) - 8192;
            e.velocity = (float) w / (w < 0 ? 8192.0f : 8191.0f);
        }
        else if (status == 0xB0 && (a == 123 || a == 120))   // all notes off, all sound off
            e.type = sampleplay::NoteEvent::allOff;
        else
            return false;
        return true;
    }

    // Adds an instrument's `num` frames into out[c], the events applied at their offsets (256 at a time at most)
    template <typename Instrument>
    void renderInto (Instrument& instrument, float* const* out, int numOut, int num, const sampleplay::NoteEvent* given, int numGiven)
    {
        constexpr int maxEvents = 256;
        sampleplay::NoteEvent batch[maxEvents];
        int count = 0, done = 0;
        float* at[2];
        numOut = std::min (numOut, 2);
        auto flush = [&] (int upTo)
        {
            for (int c = 0; c < numOut; ++c)
                at[c] = out[c] + done;
            for (int e = 0; e < count; ++e)
                batch[e].offset -= done;
            instrument.render (at, numOut, upTo - done, batch, count);
            count = 0;
            done = upTo;
        };
        for (int i = 0; i < numGiven; ++i)
        {
            if (count == maxEvents)
                flush (std::max (done, given[i].offset));
            batch[count++] = given[i];
        }
        flush (num);
    }
}

Engine::Engine (Host& h) : host (h)
{
    for (int i = 0; i < (int) std::size (allKinds); ++i)
    {
        longKind = std::string (allKinds[i]) == "long" ? i : longKind;
        vibratoKind = std::string (allKinds[i]) == "vibrato" ? i : vibratoKind;
    }
    entries = presets::list();   // 0.35.0 / 0.36.0
    for (const auto& e : entries)
        presetNames.push_back (e.name);
    workerThread = std::thread ([this]
    {
        for (;;)
        {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> l (jobLock);
                jobWake.wait (l, [this] { return stopping || ! jobs.empty(); });
                if (jobs.empty())
                    return;   // stopping, every job done
                job = std::move (jobs.front());
                jobs.pop_front();
            }
            job();
        }
    });
}

Engine::~Engine()
{
    *alive = false;
    {
        std::lock_guard<std::mutex> l (jobLock);
        stopping = true;   // a load or build still queued or running finishes first (it uses this engine)
    }
    jobWake.notify_all();
    workerThread.join();
}

void Engine::addJob (std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> l (jobLock);
        jobs.push_back (std::move (job));
    }
    jobWake.notify_one();
}

// --------------------------------------------------------------------------------------------------- the audio thread
void Engine::prepare (double sampleRate, int maxBlock)
{
    general.prepare (sampleRate);
    bass.prepare (sampleRate);
    drums.prepare (sampleRate);
    chords.prepare (sampleRate);
    preview.prepare (sampleRate);
    originalPreview.prepare (sampleRate);
    limiter.prepare (sampleRate);
    limiting = false;
    userLimiter.prepare (sampleRate);
    userLimiter.setCeilingDb (0.0f);   // 2.9.0: before the Volume
    userLimiting = false;
    volumeCoeff = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
    volumeGain = gainOf ((double) param (params::volume), -60.0);
    router.reset();
    routed.reserve (4096);
    events.reserve (4096);
    chordEvents.reserve (4096);
    windowMidi.reserve (windowKeys.size());
    effects.prepare (sampleRate, std::max (maxBlock, 4096));   // 0.48.0
}

void Engine::process (float* const* out, int numOut, int numFrames, const Midi* midi, int numMidi)
{
    FlushDenormals noDenormals;
    numOut = std::clamp (numOut, 1, 2);
    for (int c = 0; c < numOut; ++c)
        std::fill_n (out[c], numFrames, 0.0f);
    // pressure: whose is it (PerKeyPressure, as Mug Synth): MPE channel pressure with one key on its channel becomes
    // that key's (poly aftertouch); several keys on a channel share it (channel pressure = every held key)
    routed.clear();
    // 2.14.0: the window's own keys (the mini keyboard clicked, the computer's keys) first, at the block's start
    windowMidi.clear();
    for (unsigned r = windowRead.load (std::memory_order_relaxed), w = windowWrite.load (std::memory_order_acquire); r != w; ++r)
    {
        const auto& k = windowKeys[r % windowKeys.size()];
        Midi m;
        m.bytes[0] = k[0]; m.bytes[1] = k[1]; m.bytes[2] = k[2]; m.size = 3;
        if (windowMidi.size() < windowMidi.capacity())
            windowMidi.push_back (m);
        windowRead.store (r + 1, std::memory_order_release);
    }
    const int numWindow = (int) windowMidi.size();
    for (int i = 0; i < numWindow + numMidi; ++i)
    {
        auto m = i < numWindow ? windowMidi[(size_t) i] : midi[i - numWindow];
        const int status = m.bytes[0] & 0xF0, ch = (m.bytes[0] & 0x0F) + 1;
        const int a = m.size > 1 ? m.bytes[1] & 0x7F : 0, b = m.size > 2 ? m.bytes[2] & 0x7F : 0;
        if (status == 0x90 && b > 0)
        {
            router.noteOn (ch, a);
            keysDown[(size_t) a].store (true, std::memory_order_relaxed);
            lastKeyOn.store (a, std::memory_order_relaxed);
        }
        else if (status == 0x80 || status == 0x90)
        {
            router.noteOff (ch, a);
            keysDown[(size_t) a].store (false, std::memory_order_relaxed);
        }
        const bool allSoundOff = status == 0xB0 && a == 120, allNotesOff = status == 0xB0 && a == 123;
        if (allSoundOff)
            effectsReset = true;   // 0.48.0: "all sound off" (a panic) silences the tails too
        if (allNotesOff || allSoundOff)
            for (int n = 0; n < 128; ++n)
            {
                router.noteOff (ch, n);
                keysDown[(size_t) n].store (false, std::memory_order_relaxed);
            }
        if (status == 0xD0)
        {
            const auto e = router.channelPressure (ch, a);
            if (e.kind == perkey::KeyRouter::Event::Kind::keyPressure)
            {
                m.bytes[0] = (unsigned char) (0xA0 | (ch - 1));
                m.bytes[1] = (unsigned char) e.note;
                m.bytes[2] = (unsigned char) e.value;
                m.size = 3;
            }
        }
        if (routed.size() < routed.capacity())
            routed.push_back (m);
    }
    events.clear();
    chordEvents.clear();
    auto add = [] (std::vector<sampleplay::NoteEvent>& to, const sampleplay::NoteEvent& e)
    {
        if (to.size() < to.capacity())
            to.push_back (e);
    };
    for (const auto& m : routed)
    {
        const int offset = std::clamp (m.offset, 0, numFrames);
        if ((m.bytes[0] & 0xF0) == 0xB0 && m.size > 2 && (m.bytes[1] & 0x7F) == 64)   // 2.19.0: the sustain pedal
        {
            const bool down = (m.bytes[2] & 0x7F) >= 64;
            if (down == pedalDown)
                continue;
            pedalDown = down;
            add (chordEvents, { offset, sampleplay::NoteEvent::off, down ? ChordKeyboard::pedalDownKey : ChordKeyboard::pedalUpKey, 0.0f });
            if (! down)
                for (int k = 0; k < 128; ++k)
                    if (sustainedKeys[(size_t) k])
                    {
                        sustainedKeys[(size_t) k] = false;
                        add (events, { offset, sampleplay::NoteEvent::off, k, 0.0f });
                    }
            continue;
        }
        sampleplay::NoteEvent e;
        if (! toNoteEvent (m, e))
            continue;
        e.offset = offset;
        add (chordEvents, e);
        const bool key = e.key >= 0 && e.key < 128;
        if (e.type == sampleplay::NoteEvent::on && key && sustainedKeys[(size_t) e.key])
        {   // struck again while it still sounds from the pedal: the old note let go, the new one starts
            sustainedKeys[(size_t) e.key] = false;
            add (events, { offset, sampleplay::NoteEvent::off, e.key, 0.0f });
        }
        else if (e.type == sampleplay::NoteEvent::off && key && pedalDown)
        {
            sustainedKeys[(size_t) e.key] = true;
            continue;
        }
        else if (e.type == sampleplay::NoteEvent::allOff)
            sustainedKeys.fill (false);
        add (events, e);
    }
    // the settings, from the parameters (the window and the host's automation set those)
    const int k = index (params::kind), octave = on (params::octaveUp) ? -12 : 0;
    const auto choice = instrumentChoice();
    const bool poly = choice == generalInstrument && index (params::poly) == 1;
    general.kind = k == dynamicPlay ? sampleplay::GeneralInstrument::dynamicKind : k;
    general.dynamicLong = longKind;
    general.dynamicVibrato = vibratoKind;
    general.octave = octave;
    general.pitchMode = index (params::pitch);
    general.loop = on (params::loop);
    general.voices = poly ? polyphonicVoices : 1;
    general.vibratoReach = poly ? 2 : -1;   // 0.27.0 (the owner): polyphonic, a vibrato take only within 2 semitones
    general.pressureVibrato = true;   // 0.51.1 (the owner): aftertouch plays the vibrato in every Takes choice
    general.envelope = on (params::envOn);   // (the instrument uses it with Loop only)
    general.envAttack = param (params::envAttack);
    general.envDecay = param (params::envDecay);
    general.envSustain = param (params::envSustain);
    general.envRelease = param (params::envRelease);
    bass.kind = k == dynamicPlay ? 0 : k;   // Bass: Dynamic plays as long (held takes)
    bass.octave = octave;
    bass.loop = on (params::loop);   // 0.32.0: Single / Loop in Bass too
    {   // 0.37.0: Chords plays its takes as General does (one at a time): Pitch, Loop, the Envelope
        auto& c = chords.instrument();
        c.pitchMode = sampleplay::GeneralInstrument::speed;   // 0.45.0: chords always at Speed (see ChordKeyboard.h)
        c.loop = on (params::loop);
        c.envelope = on (params::envOn);
        c.envAttack = param (params::envAttack);
        c.envDecay = param (params::envDecay);
        c.envSustain = param (params::envSustain);
        c.envRelease = param (params::envRelease);
        chords.octave = octave;
    }
    // the chosen instrument gets the MIDI; the others still render, so a note they were playing finishes
    const auto* ev = events.data();
    const int nev = (int) events.size();
    renderInto (general, out, numOut, numFrames, ev, choice == generalInstrument ? nev : 0);
    if (poly)   // polyphonic: 6 dB of headroom for the keys together
        for (int c = 0; c < numOut; ++c)
            for (int i = 0; i < numFrames; ++i)
                out[c][i] *= 0.5f;
    renderInto (bass, out, numOut, numFrames, ev, choice == bassInstrument ? nev : 0);
    renderInto (drums, out, numOut, numFrames, ev, choice == drumInstrument ? nev : 0);
    renderInto (chords, out, numOut, numFrames, chordEvents.data(), choice == chordInstrument ? (int) chordEvents.size() : 0);
    // 0.48.0: the effects on the instruments (the note preview below stays dry); all at 0 = untouched
    if (effectsReset.exchange (false))
        effects.reset();
    for (int e = 0; e < Effects::count; ++e)
        effects.setAmount (e, param (params::effect (e)));
    effects.setTone (param (params::fxTone));
    effects.process (out, numOut, numFrames);
    float* both[2] { out[0], numOut > 1 ? out[1] : nullptr };
    preview.render (both, numOut, numFrames);
    originalPreview.render (both, numOut, numFrames);
    // and the limiter on the output while polyphonic (monophonic, Bass and Drums play untouched, with no delay)
    if (poly != limiting)
    {
        limiting = poly;
        limiter.reset();
    }
    if (poly)
        limiter.process (out, numOut, numFrames);
    // 0.34.0: the user's Limiter and the Volume (smoothed; at 0 dB nothing is touched): the output never goes above the
    // slider's level (e.g. -2 dB: 2 dB quieter, and limited at -2 dB). 2.9.0: Brickwall's ceiling stops at -12 dBTP, so
    // it limits at 0 dBTP first and the Volume scales the result (the same thing: a limiter's work scales with its input)
    const float volume = param (params::volume);
    const bool userLimit = on (params::limiter);
    if (userLimit != userLimiting)
    {
        userLimiting = userLimit;
        userLimiter.reset();
    }
    if (userLimit)
    {
        userLimiter.process (out, numOut, numFrames);
        const float g = userLimiter.takeLowestGain();
        if (g < limiterReduction.load())
            limiterReduction = g;
    }
    const double wanted = volume <= -60.0f ? 0.0 : gainOf ((double) volume, -100.0);
    if (volumeGain != 1.0 || wanted != 1.0)
        for (int i = 0; i < numFrames; ++i)
        {
            volumeGain += (wanted - volumeGain) * volumeCoeff;
            if (std::abs (volumeGain - wanted) < 1.0e-6)
                volumeGain = wanted;
            for (int c = 0; c < numOut; ++c)
                out[c][i] *= (float) volumeGain;
        }
}

// ------------------------------------------------------------------------------------------------- the message thread
void Engine::applyEnvelopeKit (int k)
{
    if (k < 0 || k >= envelopeKitCount)
    {
        set (params::envKit, (float) envelopeKitCount);   // Custom
        return;
    }
    const auto& kit = envelopeKits[k];
    set (params::envAttack, kit.attack);
    set (params::envDecay, kit.decay);
    set (params::envSustain, kit.sustain);
    set (params::envRelease, kit.release);
    set (params::envKit, (float) k);
}

void Engine::envelopeEdited()
{
    const int k = index (params::envKit);
    if (k >= envelopeKitCount)
        return;
    const auto& kit = envelopeKits[k];
    auto near = [] (float a, float b) { return std::abs (a - b) <= 0.005f * std::max (1.0f, std::abs (b)); };
    if (! (near (param (params::envAttack), kit.attack) && near (param (params::envDecay), kit.decay)
           && near (param (params::envSustain), kit.sustain) && near (param (params::envRelease), kit.release)))
        set (params::envKit, (float) envelopeKitCount);
}

void Engine::followInstrument()
{
    const auto c = instrumentChoice();
    if ((int) c == reverbInstrument)
    {
        reverbFor[(size_t) c] = param (params::fxReverb);   // the knob moved: this instrument's amount
        return;
    }
    if (reverbInstrument >= 0)
        reverbFor[(size_t) reverbInstrument] = param (params::fxReverb);
    set (params::fxReverb, reverbFor[(size_t) c]);
    reverbInstrument = (int) c;
}

void Engine::idle()
{
    followInstrument();
    // the instrument changed with no window open (automation, a song): relabel and rebuild here (the window does it
    // itself when open)
    const int now = labelClass (instrumentChoice());
    if (builtFor >= 0 && now != builtFor && ! host.editorOpen() && doc.audio != nullptr && doc.original != nullptr)
        rebuild (doc.audio, review.apply (labelledFor (instrumentChoice(), *doc.audio, *doc.original)), review.held);
    if (++presetScan >= 4)   // every 2 s: presets another Chop wrote
    {
        presetScan = 0;
        refreshPresets();
    }
    general.releaseRetired();
    bass.releaseRetired();
    drums.releaseRetired();
    chords.releaseRetired();
    preview.releaseRetired();
    originalPreview.releaseRetired();
}

int Engine::keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const
{
    const auto c = instrumentChoice();
    return c == bassInstrument ? bass.keyViews (out, max) : c == generalInstrument ? general.keyViews (out, max)
         : c == chordInstrument ? chords.keyViews (out, max) : 0;   // 0.44.0: Chords' too
}

int Engine::playingNote() const
{
    const auto c = instrumentChoice();
    return c == bassInstrument ? bass.playingNote() : c == drumInstrument ? drums.playingNote()
         : c == chordInstrument ? chords.playingNote() : general.playingNote();
}

bool Engine::hasZones() const
{
    const auto c = instrumentChoice();
    return c == bassInstrument ? bass.hasZones() : c == drumInstrument ? drums.hasZones()
         : c == chordInstrument ? chords.hasZones() : general.hasZones();
}

float Engine::pressureNow() const
{
    const auto c = instrumentChoice();
    return c == bassInstrument ? bass.pressureNow() : c == chordInstrument ? chords.pressureNow() : general.pressureNow();
}

void Engine::setDocument (const std::filesystem::path& file, std::shared_ptr<const Audio> audio, std::shared_ptr<const Analysis> original)
{
    // 0.35.0: a preset's own recording = that preset; another recording = no preset (until it is written)
    const auto inPreset = presets::nameOf (file);
    if (! inPreset.empty() || file != doc.file)
        if (std::exchange (currentPreset, inPreset) != inPreset)
            presetChanged();
    doc = { file, audio, std::move (original) };
    pendingDocument = {};
    originalPreview.setRecording (sampleplay::recordingOf (audio));   // 2.3.0: left-out notes only
    // 2.2.0: the preview plays the processed takes only (setShown); this recording's, once they are made
    const auto t = shownTakes();
    if (t == nullptr || audio == nullptr || t->audio->frames() != audio->frames())
        setShown (nullptr);
}

void Engine::clearDocument()
{
    ++generation;   // a build still running is dropped
    pendingDocument = {};
    doc = {};
    review = {};
    builtFor = -1;
    if (! std::exchange (currentPreset, std::string()).empty())
        presetChanged();
    preview.stop();
    originalPreview.stop();
    originalPreview.setRecording (sampleplay::recordingOf (nullptr));
    general.allNotesOff();
    general.setZones (sampleplay::prepareZones (std::make_shared<const ZoneSet>()));   // no takes (nullptr is "no change")
    bass.setSample (nullptr);
    drums.setSample (nullptr);
    chords.setChords (nullptr);
    setShown (nullptr);
    effectsReset = true;   // 0.48.0: the tails too
    // 0.48.1 (the owner): "When the user presses Clear, all effects are set to zero" (and Tone back to its middle)
    for (int e = 0; e < Effects::count; ++e)
        set (params::effect (e), 0.0f);
    set (params::fxTone, 0.5f);
    // 2.6.0: the reverb back to each instrument's default (the owner's), this one's on the knob
    for (int c = 0; c < 4; ++c)
        reverbFor[(size_t) c] = defaultReverb (c);
    set (params::fxReverb, defaultReverb (instrumentChoice()));
    reverbBelongsTo (instrumentChoice());
}

void Engine::rebuild (std::shared_ptr<const Audio> audio, const Analysis& shown, HeldChoice held)
{
    if (audio == nullptr)
        return;
    const int gen = ++generation;
    builtFor = labelClass (instrumentChoice());
    prepareProgress = 0.0f;
    auto edited = std::make_shared<Analysis> (shown);
    const auto first = instrumentChoice();
    addJob ([this, recorded = audio, recordedAnalysis = edited, held, gen, first]
    {
        // 0.47.0 (the owner: the keys took a while to answer after the progress bar): the instrument in use first, each
        // handed over as soon as it is ready; the loop search on every core (SamplePlay 1.17.0); Bass reuses General's
        // loops (the same takes, another order); the progress reported for the window's bar
        auto stale = [this, gen] { return gen != generation.load(); };
        auto ready = [this, gen] (Choice c, Choice which) { if (c == which) { prepareProgress = 1.0f; readyGeneration = gen; } };
        auto report = [this, gen] (float from, float span) { return [this, gen, from, span] (float f) { if (gen == generation.load()) prepareProgress = from + span * f; }; };
        // 2.16.0 (the owner): the generated samples first (General, Chords, Bass: none for Drums); from here on they are
        // notes like the recorded ones - in the takes, the zones, the timeline the window draws
        auto audio = recorded;
        auto edited = recordedAnalysis;
        int recordedFrames = recorded->frames();
        if (first != drumInstrument)
        {
            auto g = generate::extend (recorded, *recordedAnalysis, generatedCache, stale, first != bassInstrument);   // (2.16.1: Bass without formants)
            if (stale())
                return;
            audio = g.audio;
            edited = std::make_shared<Analysis> (std::move (g.analysis));
            recordedFrames = g.recordedFrames;
        }
        const bool chordsFirst = first == chordInstrument && edited->chordMode;
        // 2.2.0: the takes first (well under a second): the window draws them
        auto takes = std::make_shared<const ZoneSet> (renderTakes (*audio, *edited));
        if (stale())
            return;
        setShown (layOutTakes (*takes, *edited, *audio, recordedFrames, (int) recordedAnalysis->notes.size()));   // 2.2.0: the window draws these, the preview plays them
        if (chordsFirst)
        {
            auto preparedChords = chordSampleOf (*audio, *edited, report (0.0f, 1.0f));
            if (stale())
                return;
            chords.setChords (preparedChords);
            ready (first, chordInstrument);
        }
        drums.setSample (drumSampleOf (*takes));   // the same takes, in recording order, one drum voice
        ready (first, drumInstrument);
        // General plays every take by kind (with loop points)
        auto preparedGeneral = sampleplay::prepareZones (takes, {}, chordsFirst || first == drumInstrument ? std::function<void (float)> {}
                                                                                                             : report (0.1f, 0.85f));
        if (stale())
            return;
        general.setZones (preparedGeneral);
        ready (first, generalInstrument);
        // Bass: the zone file as Jung loads it; its loops are General's for the same takes (matched by their note)
        auto zones = std::make_shared<const ZoneSet> (renderZones (*audio, *edited, held));
        std::vector<sampleplay::LoopPoints> loops;
        {
            std::map<int, size_t> byNote;
            for (size_t z = 0; z < takes->noteIndex.size(); ++z)
                byNote[takes->noteIndex[z]] = z;
            for (int n : zones->noteIndex)
                if (const auto it = byNote.find (n); it != byNote.end())
                    loops.push_back (preparedGeneral->loops[it->second]);
        }
        auto preparedBass = sampleplay::bassSampleOf (zones, held, true, (int) loops.size() == zones->zones() ? &loops : nullptr);
        if (stale())
            return;
        bass.setSample (preparedBass);
        ready (first, bassInstrument);
        if (! chordsFirst)   // 0.37.0: the chord takes (an analysis read as chords: the Chords instrument)
        {
            auto preparedChords = edited->chordMode ? chordSampleOf (*audio, *edited) : nullptr;
            if (stale())
                return;
            chords.setChords (preparedChords);
            ready (first, chordInstrument);
        }
    });
}

void Engine::setShown (std::shared_ptr<const TakeTimeline> t)
{
    {
        std::lock_guard<std::mutex> l (shownLock);
        shownSet = t;
    }
    ++shownVersion;
    if (host.onMessageThread())
        preview.setRecording (sampleplay::recordingOf (t != nullptr ? t->audio : nullptr));
    else
        host.post ([this, token = alive]
        {
            if (*token)   // the newest one (a later set may have come meanwhile)
                preview.setRecording (sampleplay::recordingOf (shownTakes() != nullptr ? shownTakes()->audio : nullptr));
        });
}

void Engine::playKey (int key, int velocity)
{
    if (key < 0 || key > 127)
        return;
    const unsigned w = windowWrite.load (std::memory_order_relaxed);
    if (w - windowRead.load (std::memory_order_acquire) >= windowKeys.size())
        return;   // (full: the audio thread isn't running)
    windowKeys[w % windowKeys.size()] = { (unsigned char) (velocity > 0 ? 0x90 : 0x80), (unsigned char) key,
                                          (unsigned char) std::clamp (velocity, 0, 127) };
    windowWrite.store (w + 1, std::memory_order_release);
}

generate::Result Engine::withGenerated (std::shared_ptr<const Audio> audio, const Analysis& shown)
{
    if (instrumentChoice() == drumInstrument || audio == nullptr)
    {
        generate::Result r;
        r.audio = audio;
        r.analysis = shown;
        r.recordedFrames = audio != nullptr ? audio->frames() : 0;
        return r;
    }
    return generate::extend (audio, shown, generatedCache, {}, instrumentChoice() != bassInstrument);   // (the rebuild's pieces, from the cache)
}

bool Engine::playPlace (int from, int end)
{
    stop();
    if (shownTakes() == nullptr || end <= from)
        return false;
    preview.play (from, end);
    return true;
}

bool Engine::playNote (const Note& n)
{
    stop();
    if (n.excluded)   // 2.3.0: a left-out note has no take: its original (the window's play buttons only)
    {
        if (doc.audio == nullptr)
            return false;
        const int from = std::max (0, n.onset - (int) (0.004 * doc.audio->rate));
        const int to = n.endClick > from ? std::min (n.end, n.endClick) : n.end;
        if (to <= from)
            return false;
        originalPreview.play (from, to);
        return true;
    }
    const auto t = shownTakes();
    const auto* p = t != nullptr ? t->of (n) : nullptr;
    if (p == nullptr)
        return false;
    preview.play (p->from, p->end());
    return true;
}

void Engine::loadInBackground (const std::filesystem::path& file)
{
    pendingDocument = file.string();
    addJob ([this, file, token = alive]
    {
        auto audio = std::make_shared<Audio>();
        std::string error;
        Analysis analysed;
        if (isZoneFile (file))   // 0.36.0: a preset's zone file: its zones are the notes (no analysis)
        {
            if (! loadZoneDocument (file, *audio, analysed, error))
                return;
        }
        else
        {
            if (! loadAudio (file, *audio, error))
                return;
            analysed = analyse (*audio);
        }
        auto original = std::make_shared<const Analysis> (std::move (analysed));
        Review edits;
        edits.load (file, audio->frames(), audio->rate);   // the owner's edits (the sidecar next to the recording)
        const auto shown = edits.apply (labelledFor (instrumentChoice(), *audio, *original));
        std::shared_ptr<const Audio> shared = audio;
        rebuild (shared, shown, edits.held);
        host.post ([this, file, shared, original, token, edits]
        {
            if (! *token || pendingDocument != file.string())
                return;   // something else was opened meanwhile
            review = edits;
            setDocument (file, shared, original);
            if (onDocumentLoaded != nullptr)
                onDocumentLoaded();
        });
    });
}

// --------------------------------------------------------------------------------------------------------- the state
std::map<std::string, std::string> Engine::state() const
{
    std::map<std::string, std::string> s;
    s["version"] = CHOP_VERSION;
    s["document"] = ! doc.file.empty() ? doc.file.string() : pendingDocument;
    s["preset"] = currentPreset;   // 0.35.0: the song reopens with this preset
    if (const int asked = programAsked.load(); asked >= 0)   // 2.20.0: one a host picked, still loading
        if (const auto list = presetList(); asked < (int) list.size() && ! list[(size_t) asked].empty())
            s["preset"] = list[(size_t) asked];
    {   // 2.6.0: each instrument's Reverb amount (the current one's is fxReverb's)
        auto r = reverbFor;
        r[(size_t) instrumentChoice()] = param (params::fxReverb);
        s["reverbByInstrument"] = text::fixed (r[0], 4) + "," + text::fixed (r[1], 4) + "," + text::fixed (r[2], 4) + "," + text::fixed (r[3], 4);
    }
    for (int p = 0; p < params::count; ++p)
        s[params::info ((params::Id) p).id] = text::fixed ((double) param ((params::Id) p), 9);
    return s;
}

void Engine::restore (const std::map<std::string, std::string>& s)
{
    programAsked = -1;   // 2.20.0: the song's preset, not one a host asked for before it
    for (int p = 0; p < params::count; ++p)
        if (const auto it = s.find (params::info ((params::Id) p).id); it != s.end())
            set ((params::Id) p, (float) std::atof (it->second.c_str()));
    // 2.6.0: the song's reverb is its own (a song from before the Reverb knob had none: 0); the other instruments'
    // amounts as it saved them, else the defaults
    if (s.count ("fxReverb") == 0)
        set (params::fxReverb, 0.0f);
    for (int c = 0; c < 4; ++c)
        reverbFor[(size_t) c] = defaultReverb (c);
    if (const auto it = s.find ("reverbByInstrument"); it != s.end())
    {
        std::stringstream in (it->second);
        std::string item;
        for (int c = 0; c < 4 && std::getline (in, item, ','); ++c)
            reverbFor[(size_t) c] = std::clamp ((float) std::atof (item.c_str()), 0.0f, 1.0f);
    }
    reverbBelongsTo (instrumentChoice());
    // 0.35.0: the song's preset (0.36.0: its zone file, even if the Write's folder and the recording are gone);
    // a song without one: its recording, as before. Played even with the window closed.
    const auto preset = s.count ("preset") != 0 ? s.at ("preset") : std::string();
    if (const auto p = presets::load (preset); ! preset.empty() && p.ok)
    {
        if (std::exchange (currentPreset, p.name) != p.name)   // at once: the host asks for the current preset now
            presetChanged();
        if (p.zoneWav != doc.file)
            loadInBackground (p.zoneWav);
        return;
    }
    const std::filesystem::path file = s.count ("document") != 0 ? s.at ("document") : std::string();
    std::error_code ec;
    if (! file.empty() && std::filesystem::is_regular_file (file, ec) && file != doc.file)
        loadInBackground (file);
}

// ------------------------------------------------------------------------------------------------- presets (0.35.0)
void Engine::presetChanged()
{
    ++presetChanges;
    host.presetsChanged();
}

void Engine::refreshPresets()
{
    auto now = presets::list();
    auto key = [] (const presets::Entry& e) { return e.name + "\n" + e.category + (e.factory ? "\nf" : ""); };
    {
        std::lock_guard<std::mutex> l (presetLock);
        bool same = now.size() == entries.size();
        for (size_t i = 0; same && i < now.size(); ++i)
            same = key (now[i]) == key (entries[i]);
        if (same)
            return;
        entries = std::move (now);
        presetNames.clear();
        for (const auto& e : entries)
            presetNames.push_back (e.name);
    }
    presetChanged();
}

int Engine::numPrograms() const
{
    std::lock_guard<std::mutex> l (presetLock);
    return std::max (1, (int) presetNames.size());   // (a host wants at least one)
}

int Engine::currentProgram() const
{
    if (const int asked = programAsked.load(); asked >= 0)
        return asked;
    std::lock_guard<std::mutex> l (presetLock);
    const auto it = std::find (presetNames.begin(), presetNames.end(), currentPreset);
    return it == presetNames.end() ? 0 : (int) (it - presetNames.begin());
}

std::string Engine::programName (int i) const
{
    std::lock_guard<std::mutex> l (presetLock);
    if (entries.empty())
        return "No presets yet (Write makes one)";
    return i >= 0 && i < (int) entries.size() ? entries[(size_t) i].category + ": " + entries[(size_t) i].name : std::string();
}

void Engine::setCurrentProgram (int i)
{
    const auto list = presetList();
    if (i < 0 || i >= (int) list.size() || list[(size_t) i].empty())
        return;
    const auto name = list[(size_t) i];
    if (host.onMessageThread())
    {
        programAsked = -1;
        loadPreset (name);
        return;
    }
    programAsked = i;
    host.post ([this, i, name, token = alive]
    {
        int expected = i;
        if (*token && programAsked.compare_exchange_strong (expected, -1))   // (not if a song's state came since)
            loadPreset (name);
    });
}

bool Engine::savePreset (const std::string& name, const WriteResult& written, std::string& error)
{
    presets::Contents c;
    c.name = name;
    c.zoneWav = written.zoneWav;
    c.zoneJson = written.zoneJson;
    c.writtenTo = written.folder;
    c.version = CHOP_VERSION;
    c.category = presets::categoryFor ((int) instrumentChoice());   // 0.36.0: the instrument it was written for
    for (int p = 0; p < params::count; ++p)
        c.parameters[params::info ((params::Id) p).id] = param ((params::Id) p);
    if (! presets::save (c, error))
        return false;
    currentPreset = presets::folderFor (name).filename().string();
    refreshPresets();
    presetChanged();
    return true;
}

bool Engine::loadPreset (const std::string& name)
{
    const auto p = presets::load (name);
    if (! p.ok)
        return false;
    // 0.36.0: every parameter to its default, then the preset's (a factory preset names only what it sets)
    for (int i = 0; i < params::count; ++i)
    {
        const auto& in = params::info ((params::Id) i);
        const auto it = p.parameters.find (in.id);
        set ((params::Id) i, it != p.parameters.end() ? it->second : in.def);
    }
    // 2.6.0: a preset that names no reverb (the factory ones) gets its instrument's default
    if (p.parameters.count ("fxReverb") == 0)
        set (params::fxReverb, defaultReverb (instrumentChoice()));
    reverbBelongsTo (instrumentChoice());
    currentPreset = p.name;
    presetChanged();
    loadInBackground (p.zoneWav);   // its zone file (the window adopts it when it's ready: onDocumentLoaded)
    return true;
}

// ---------------------------------------------------------------------------------------------- labels by instrument
LabelOptions Engine::labelOptionsFor (Choice c)
{
    // General (0.21.0 / 0.24.0, the owner): no "harmonic" from a thump-less attack, and a vibrato under 40 c is a long
    // note (a singer's straight note wobbles 15-30 c); Bass / Drums: SampleCore's defaults (the bass's rules)
    LabelOptions o;
    o.harmonicsByAttack = c != generalInstrument;
    if (c == generalInstrument)
    {
        o.minVibratoCents = generalMinVibratoCents;
        o.tuneVibratoByCentre = true;   // 0.27.0: a vibrato's pitch = the centre of what it holds (a scoop doesn't count)
        o.departByCentre = true;        // 2.5.0: a scoop or a slow wobble is no slide / fall (SampleCore 2.1.0)
    }
    return o;
}

// 0.37.0: what the window shows for an instrument: the Chords instrument reads the recording as chord takes (SampleCore
// chordAnalysis), the others relabel it (labelOptionsFor). 0.49.0 (the owner: "no greyed-out samples"): the notes the
// analysis left out (too quiet, pitch can't be read, a fragment...) are removed here, for the window, the takes and the
// files alike; `leftOut` gets them (the log names them). Your own exclusions (X) come later, from the review.
Analysis Engine::labelledFor (Choice c, const Audio& audio, const Analysis& original, std::vector<Note>* leftOut)
{
    Analysis a = labelledWithUnusable (c, audio, original);
    std::vector<Note> kept;
    kept.reserve (a.notes.size());
    for (auto& n : a.notes)
        if (n.excluded || n.root < 0)
        {
            if (leftOut != nullptr)
                leftOut->push_back (n);
        }
        else
            kept.push_back (std::move (n));
    a.notes = std::move (kept);
    // 2.17.0 (the owner): of repeated long takes of one kind at one pitch, the best (else the later) is used; the others
    // are left out but listed (LEFT OUT), so one can be taken back. Not in Drums (BestTakes.h).
    if (c != drumInstrument)
        leaveOutRepeats (a);
    return a;
}

Analysis Engine::labelledWithUnusable (Choice c, const Audio& audio, const Analysis& original)
{
    // 0.52.0 (the owner: "assume at least 150 milliseconds of (relative) silence before deciding it's not the same
    // sample"): SampleCore joinPhrases (20 dB under, 150 ms) in General and Chords (before reading the takes as chords).
    // Not Bass (a bass's quick short plucks would become one long take) nor Drums: every pluck and hit stays a note.
    // 0.54.0: the recording's background noise as a safety net in General, Chords and Bass (SampleCore
    // cleanAgainstNoise; only when there is noise over -75 dBFS). Drums has its own (drumAnalysis, 0.53.0).
    const auto noise = c == drumInstrument ? NoiseFloor {} : measureNoise (audio);
    if (c == chordInstrument)
    {
        JoinOptions o;
        o.keepChordsApart = false;
        o.noiseCeilingDb = steadyNoiseCeilingDb (noise);
        return cleanAgainstNoise (audio, chordAnalysis (audio, joinPhrases (audio, original, o)), noise);
    }
    Analysis a;
    if (c == generalInstrument)
    {
        JoinOptions o;
        o.noiseCeilingDb = steadyNoiseCeilingDb (noise);
        a = cleanAgainstNoise (audio, joinPhrases (audio, original, o), noise);
    }
    else
        a = c == drumInstrument ? drumAnalysis (audio, original) : cleanAgainstNoise (audio, original, noise);
    applyLabels (a, labelOptionsFor (c));
    if (c == drumInstrument)   // 0.38.0: a hit needs no pitch: kept, untuned (fragments under 50 ms aside)
        for (auto& n : a.notes)
            if (n.excluded && n.root < 0 && n.reason.rfind ("pitch can't be read", 0) == 0 && n.seconds >= drumMinSeconds)
            {
                n.excluded = false;
                n.reason.clear();
                n.root = n.guessRoot >= 0 ? n.guessRoot : 60;
                n.tunedNote = n.root;   // played as recorded
                n.cents = 0.0f;
                n.label = Label::plain;
            }
    return a;
}
} // namespace sc
