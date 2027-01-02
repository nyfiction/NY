// The 8 voices plus choke groups. The processor (and later the sequencer) calls trigger();
// the kit knows nothing about MIDI, buses or files.

#pragma once

#include "DrumVoice.h"
#include "../Sounds.h"

#include <memory>

namespace jung
{
class DrumKit
{
public:
    void prepare (double sampleRate)
    {
        for (int v = 0; v < numVoices; ++v)
            voices[(size_t) v].prepare ((float) sampleRate, 0x9E3779B9u * (uint32_t) (v + 1), v);
        for (int v = 0; v < numVoices; ++v)
            for (int k = 0; k < extraRings; ++k)
                extra (v, k).prepare ((float) sampleRate, 0x9E3779B9u * (uint32_t) (v + 1), v);   // (the same noise: every hit of a synth drum sounds alike)
        for (int i = 0; i < maxSounds * soundRings; ++i)
            (*soundVoices)[(size_t) i].prepare ((float) sampleRate, 0x85EBCA6Bu * (uint32_t) (i / soundRings + 1), numVoices + i / soundRings);
        nextSoundRing.fill (0);
        numSounds = 0;
        channelPressure = 0.0f;
        nextRing.fill (0);
        settings = {};
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setSettings (settings[(size_t) v]); });
    }

    // Copies this block's settings (the voices keep pointers into our copy).
    void setSettings (const KitSettings& s)
    {
        settings = s;
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setSettings (settings[(size_t) v]); });
    }

    const KitSettings& getSettings() const { return settings; }

    // The sample a voice plays in SAMPLE mode (nullptr = none). Call once per block.
    void setSample (int voice, const SampleData* sample) { forEach (voice, [&] (DrumVoice& d) { d.setSample (sample); }); }

    // 1.12.0, Sounds.h: the sounds living in the voices (none in most kits: nothing below is touched then). Once per block,
    // after setSettings, before setSoundSample.
    void setSounds (const SoundSet& set)
    {
        const int before = numSounds;
        numSounds = std::clamp (set.count, 0, maxSounds);
        for (int k = numSounds; k < before; ++k)   // a sound taken away: what still rings fades out and ends with the change
            for (int r = 0; r < soundRings; ++r)
            {
                soundVoice (k, r).choke();
                soundVoice (k, r).setSample (nullptr);
            }
        for (int k = 0; k < numSounds; ++k)
        {
            soundItems[(size_t) k] = set.items[(size_t) k];
            soundSettings[(size_t) k] = settingsOf (settings[(size_t) set.items[(size_t) k].voice], set.items[(size_t) k].settings);
            forSound (k, [&] (DrumVoice& d) { d.setSettings (soundSettings[(size_t) k]); d.setChannelPressure (channelPressure); d.setPitchBend (bend); });
        }
    }
    void setSoundSample (int sound, const SampleData* sample) { forSound (sound, [&] (DrumVoice& d) { d.setSample (sample); }); }
    int soundCount() const { return numSounds; }
    const SoundSet::Item& soundItem (int k) const { return soundItems[(size_t) k]; }
    // The voice a player (a voice, or a sound: firstSound + k) belongs to
    int voiceOf (int player) const { return isSoundPlayer (player) ? soundItems[(size_t) (player - firstSound)].voice : player; }

    // Starts a hit. Every other voice in the same choke group is cut (e.g. closed hat
    // silences the open hat). sliceOverride >= 0 picks the slice for this hit only. `when` is
    // the song position of the hit (random-per-hit and envelopes are derived from it).
    // ring (1.11.0, NOTES mode): the hit before it isn't cut but fades away under it, as on a real cymbal, tom or snare; a groove's
    // hit replaces the one before it at once. Since 1.12.0 (the owner, 2027-01-01) a drum never has two sounds at a time: `drum` says
    // which drum a voice is (Sounds.h, drums::), takeOver what that means.
    void trigger (int voice, float velocity, int sliceOverride, const Timeline& when, float keyTune = 0.0f, float keyDecayMs = 0.0f, bool ring = false, float gain = 1.0f, int drum = 0)
    {
        if (isSoundPlayer (voice))
        {
            triggerSound (voice - firstSound, velocity, sliceOverride, when, keyTune, keyDecayMs, ring, gain, drum);
            return;
        }
        if (voice < 0 || voice >= numVoices)
            return;
        if (const int group = settings[(size_t) voice].chokeGroup; group > 0)
            for (int o = 0; o < numVoices; ++o)
                if (o != voice && settings[(size_t) o].chokeGroup == group)
                    choke (o);
        const int id = drum > 0 ? drum : drums::ownOf (voice);
        if (ring && ! takeOver (id, velocity, when, false))
            return;
        auto& next = nextRing[(size_t) voice];
        next = ring ? (next + 1) % (extraRings + 1) : 0;   // the oldest one gives way
        auto& d = next == 0 ? voices[(size_t) voice] : extra (voice, next - 1);
        d.setKey (keyTune, keyDecayMs, gain);   // 1.11.0: a NOTES key's own tuning and length
        d.trigger (velocity, sliceOverride, when);
        started (d, id, velocity, when);
    }

    // What a hit of this player plays with
    const VoiceSettings& settingsOfPlayer (int player) const
    {
        return isSoundPlayer (player) ? soundSettings[(size_t) (player - firstSound)] : settings[(size_t) (player & 7)];
    }

    void choke (int voice)   // 1.11.0: a crash stopped by hand, the hi-hat closed by the foot
    {
        if (isSoundPlayer (voice))
        {
            if (voice - firstSound < numSounds)
                forSound (voice - firstSound, [] (DrumVoice& d) { d.choke(); });
            return;
        }
        if (voice < 0 || voice >= numVoices)
            return;
        forEach (voice, [] (DrumVoice& d) { d.choke(); });
        for (int k = 0; k < numSounds; ++k)
            if (soundItems[(size_t) k].voice == voice)
                forSound (k, [] (DrumVoice& d) { d.choke(); });
    }

    // `tl` = song position of left[0].
    void renderVoice (int voice, float* left, float* right, int numSamples, const Timeline& tl)
    {
        forEach (voice, [&] (DrumVoice& d) { d.render (left, right, numSamples, tl); });
        for (int k = 0; k < numSounds; ++k)
            if (soundItems[(size_t) k].voice == voice)
                forSound (k, [&] (DrumVoice& d) { d.render (left, right, numSamples, tl); });
    }

    // Aftertouch, 0..1: channel pressure reaches every voice, poly pressure one voice.
    void setPitchBend (float semitones)
    {
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setPitchBend (semitones); });
        bend = semitones;
        for (int k = 0; k < numSounds; ++k)
            forSound (k, [&] (DrumVoice& d) { d.setPitchBend (semitones); });
    }

    void setChannelPressure (float p)
    {
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setChannelPressure (p); });
        channelPressure = p;
        for (int k = 0; k < numSounds; ++k)
            forSound (k, [&] (DrumVoice& d) { d.setChannelPressure (p); });
    }
    void setPolyPressure (int voice, float p)
    {
        if (isSoundPlayer (voice))
            forSound (voice - firstSound, [&] (DrumVoice& d) { d.setPolyPressure (p); });
        else
            forEach (voice, [&] (DrumVoice& d) { d.setPolyPressure (p); });
    }

    bool isVoiceActive (int voice) const
    {
        if (voices[(size_t) voice].isActive())
            return true;
        for (int k = 0; k < extraRings; ++k)
            if ((*rings)[(size_t) (voice * extraRings + k)].isActive())
                return true;
        for (int k = 0; k < numSounds; ++k)
            if (soundItems[(size_t) k].voice == voice)
                for (int r = 0; r < soundRings; ++r)
                    if ((*soundVoices)[(size_t) (k * soundRings + r)].isActive())
                        return true;
        return false;
    }

private:
    static constexpr int soundRings = 8;   // hits of one sound ringing at once

    DrumVoice& soundVoice (int k, int r) { return (*soundVoices)[(size_t) (k * soundRings + r)]; }
    template <typename F> void forSound (int k, F&& f)
    {
        for (int r = 0; r < soundRings; ++r)
            f (soundVoice (k, r));
    }
    // One drum, one sound: a snare (its ghosts, rimshots and rolls too), a ride (its bell too), each tom, a crash, a splash. What it
    // was playing fades away under the new hit, as long as such a drum needs for it not to jump (a ride's wash is carried on by the
    // next stroke). Two strokes at one moment are a mistake of a pattern or an extra of the mod wheel: nobody plays them, so only the
    // harder one sounds. False = this hit is the weaker one.
    // linger: in patterns a loud cymbal's wash stays longer under softer strokes (drums::fadeMs); in NOTES it goes at once (the owner's rule).
    bool takeOver (int drum, float velocity, const Timeline& when, bool linger)
    {
        const auto together = (int64_t) (0.005 * when.sampleRate);
        bool plays = true;
        auto each = [&] (DrumVoice& d)
        {
            if (d.drum != drum || ! d.isActive() || (d.isReleasing() && ! (linger && drums::hasWash (drum) && velocity >= d.startedWith)))
                return;   // (going already; a wash that lingers under soft strokes goes with the first one as hard)
            if (std::abs (when.sample - d.startedAt) > together)
                d.release (linger ? drums::fadeMs (drum, d.startedWith, velocity) : drums::fadeMs (drum));
            else if (velocity > d.startedWith)
                d.release (5.0f);
            else
                plays = false;
        };
        for (auto& d : voices) each (d);
        for (auto& d : *rings) each (d);
        for (int i = 0; i < numSounds * soundRings; ++i) each ((*soundVoices)[(size_t) i]);
        return plays;
    }
    static void started (DrumVoice& d, int drum, float velocity, const Timeline& when)
    {
        d.drum = drum;
        d.startedAt = when.sample;
        d.startedWith = velocity;
    }

    void triggerSound (int k, float velocity, int zone, const Timeline& when, float keyTune, float keyDecayMs, bool ring, float gain, int drum)
    {
        if (k < 0 || k >= numSounds)
            return;
        const auto& item = soundItems[(size_t) k];
        if (const int group = settings[(size_t) item.voice].chokeGroup; group > 0)
            for (int o = 0; o < numVoices; ++o)
                if (o != item.voice && settings[(size_t) o].chokeGroup == group)
                    choke (o);
        if (item.stops == SoundStops::voice)
            for (int o = 0; o < numSounds; ++o)
                if (o != k && soundItems[(size_t) o].voice == item.voice)
                    forSound (o, [] (DrumVoice& d) { d.choke(); });
        const int id = ring && drum > 0 ? drum : item.drum > 0 ? item.drum : drums::ownOf (firstSound + k);   // (NOTES: a key knows its drum)
        if ((item.stops == SoundStops::drum || ring) && ! takeOver (id, velocity, when, ! ring))
            return;
        auto& next = nextSoundRing[(size_t) k];
        if (item.stops == SoundStops::drum || ring)   // (ring: NOTES, as a voice without sounds)
            next = (next + 1) % soundRings;   // the one before it fades away in its own place
        auto& d = soundVoice (k, next);
        d.setKey (keyTune, keyDecayMs, gain);
        d.trigger (velocity, zone, when);
        started (d, id, velocity, when);
    }

    static constexpr int extraRings = 7;   // so 8 hits of one drum at once: 8ths at 130 bpm for almost two seconds

    DrumVoice& extra (int voice, int k) { return (*rings)[(size_t) (voice * extraRings + k)]; }
    template <typename F> void forEach (int voice, F&& f)
    {
        f (voices[(size_t) voice]);
        for (int k = 0; k < extraRings; ++k)
            f (extra (voice, k));
    }

    std::array<DrumVoice, numVoices> voices;
    std::unique_ptr<std::array<DrumVoice, (size_t) (numVoices * extraRings)>> rings = std::make_unique<std::array<DrumVoice, (size_t) (numVoices * extraRings)>>();
    std::array<int, numVoices> nextRing {};
    KitSettings settings {};
    std::unique_ptr<std::array<DrumVoice, (size_t) (maxSounds * soundRings)>> soundVoices = std::make_unique<std::array<DrumVoice, (size_t) (maxSounds * soundRings)>>();
    std::array<SoundSet::Item, maxSounds> soundItems {};
    std::array<VoiceSettings, maxSounds> soundSettings {};
    std::array<int, maxSounds> nextSoundRing {};
    int numSounds = 0;
    float channelPressure = 0.0f, bend = 0.0f;
};
} // namespace jung
