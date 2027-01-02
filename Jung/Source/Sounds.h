// Sounds (1.12.0, the owner): a drum voice can hold several kinds of sample - the snare's hits, ghosts, rimshots and rolls, a
// hi-hat closed / half open / open / by foot, all the toms - so the voices serve as output channels. Only where a kit asks for
// it: a voice without sounds plays its one sample exactly as before, and a kit without sounds never comes near this code.
//
// A SOUND is one sample (its recordings by strength, in turn) with settings of its own, living in a voice:
//   the voice's LEVEL, PAN, TUNE, CHOKE, FILTER, DRIVE, MODULATION, VELOCITY and OUTPUT act on all its sounds;
//   the sound's own level, pan and tune are added to them, and its decay, low-pass, velocity range and humanizing are its own.
// A Groove still has 8 parts (the lanes: 1 kick, 2 snare, 3 closed hi-hat, 4 open hi-hat, 5 soft snare, 6 tom, 7 ride, 8 more).
//   A sound says which part plays it, and from which slice of that part's lane on (an open hi-hat's lane asks for the pedal with
//   slice 1; the soft snare's for the rimshots with slice 2), so every Groove works with every kit. A part no sound takes is
//   played by the voice of its number, as always.
// In NOTES mode its `kind` says which keys play it (NoteKeys.h).
//
// Saved in the kit: the entry of its home voice has "sounds": [ ... ] (user kits, bundles, packs), a song has <SOUNDS>.
// Plain data, no threads: JungEngine keeps the list and hands a SoundSet to the audio thread.
#pragma once

#include <algorithm>
#include "Engine/VoiceSettings.h"
#include <SampleCore/Json.h>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace jung
{
inline constexpr int maxSounds = 16;
// Where a "voice" number may also mean a sound (NoteKeys' keys, DrumKit::trigger): sound k = firstSound + k
inline constexpr int firstSound = 16;
inline bool isSoundPlayer (int player) { return player >= firstSound && player < firstSound + maxSounds; }
inline bool isPlayer (int player) { return (player >= 0 && player < numVoices) || isSoundPlayer (player); }

// What a new hit of it ends: the sound of its drum, which fades away under it (drums::); only its own last hit, at once (the kick; a voice's own sample as ever); every
// sound of its voice at once (a hi-hat)
enum class SoundStops { drum = 0, itself, voice };

// A kit's drums (the owner, 2027-01-01): one drum has one sound at a time, whichever of its recordings plays. 0 = a drum of its own.
namespace drums
{
enum : int { own = 0, snare, hat, ride, tomHigh, tomLow, crash, splash };
inline int ownOf (int player) { return 64 + player; }
int ofKind (const std::string& kind);   // soundKinds(): a snare's ghosts, rimshots and rolls, a ride's bell... A brush sweep goes on under the taps: its own
inline float fadeMs (int drum)          // how long the sound before takes to go
{
    switch (drum)
    {
        case snare: return 50.0f;
        case ride: return 200.0f;
        case tomHigh: case tomLow: return 100.0f;
        case crash: case splash: return 300.0f;
        case hat: return 5.0f;
        default: return 80.0f;
    }
}
// A cymbal's wash doesn't drop because the next stroke is a soft one: the softer it is, the longer the louder one before it takes
// to go (up to a second). A stroke as hard takes over in fadeMs. Other drums always do: they have no wash to speak of.
inline bool hasWash (int drum) { return drum == ride || drum == crash || drum == splash; }
inline float fadeMs (int drum, float before, float now)
{
    const float more = hasWash (drum) ? std::clamp (before / std::max (now, 0.05f), 1.0f, 2.24f) : 1.0f;
    return fadeMs (drum) * more * more;
}
}

// What a hit plays with (the audio thread's part of a sound)
struct SoundSettings
{
    float levelDb = 0.0f, pan = 0.0f, tuneSemis = 0.0f;
    float decayMs = 0.0f;       // to -60 dB from the hit's start; 0 = the recording's whole length
    float lowPassHz = 20000.0f, resonance = 0.0f;
    float velSens = 0.7f;       // how much quieter a soft hit is (the voices' "velSens")
    float humanCents = 0.0f;    // every hit up to this much higher or lower
    float openWithStrength = 0.0f;   // the low-pass opens with the hit's strength (x 5 octaves)
    float ringWithStrength = 0.0f;   // the decay lengthens with it (x 3 doublings)
    bool operator== (const SoundSettings&) const = default;
};

struct Sound
{
    std::string name, sample;   // the sample's library ID
    std::string kind;           // what it is, for NOTES ("" = no key); see soundKinds()
    int voice = 0;              // its home, 0..7
    int part = -1;              // the Groove part that plays it (-1 = none)
    int from = 0;               // from this slice of the part's lane on
    float above = 0.0f;         // for hits that name no slice: from this strength on (2 = only by its slice)
    SoundStops stops = SoundStops::drum;
    int slice = 0;              // the recording of a hit that names none (not by strength)
    bool written = false;       // the patterns play exactly the recordings they name (a kit arranged anew sounds as it did); off
                                // once the player adds or moves a recording: then they go by strength, every take in turn
    SoundSettings settings;
    bool operator== (const Sound&) const = default;
};

// The list as the audio thread reads it
struct SoundSet
{
    struct Item { int voice = 0, part = -1, from = 0; float above = 0.0f; SoundStops stops = SoundStops::drum; bool kick = false; int look = 7; bool written = false; SoundSettings settings; int drum = 0; int slice = 0; };
    int count = 0;
    std::array<Item, maxSounds> items {};
    static SoundSet of (const std::vector<Sound>&);
};

// The voice's settings as one of its sounds plays with them
VoiceSettings settingsOf (const VoiceSettings& voice, const SoundSettings& sound);

// The kinds a sound can be, in the order of the menus; `keys` = the NOTES keys that play it, in words; `part` = the Groove part
// that usually plays it (-1 = none); `look` = the part whose drum Showoff moves for it
struct SoundKind { const char *id, *name, *keys; int part, look; SoundStops stops; };
const std::vector<SoundKind>& soundKinds();
const SoundKind* findSoundKind (const std::string& id);
std::string soundKindOf (const std::string& sampleId);     // by the sample's name ("" = can't tell)
std::string soundNameOf (const std::string& sampleId);     // "factory:X/Drum Snare Ghosts Dry" -> "Snare Ghosts Dry"
std::string soundsNameOf (const std::vector<Sound>&, int voice);   // what a voice holding them is called: "Snare", "Hi-hat", "Toms", ...

// A new sound from a sample, with what its kind usually has
Sound makeSound (const std::string& sampleId, int voice);
// A voice's own sample as a sound: its parameters by suffix ("level", "sHold", "m1Amt", ...) -> the same playing. What the sound
// takes over is set back in `params` (the voice's LEVEL to 0 dB, ...), so that voice + sound = the voice as it was.
Sound soundFromVoice (const std::string& sampleId, int voice, std::vector<std::pair<std::string, float>>& params);

samplecore::json::Value soundToJson (const Sound&);
bool soundFromJson (const samplecore::json::Value&, int voice, Sound&);   // false = not a sound (an invalid sample ID too)
// The sounds of a kit's voices (each entry's "sounds"), and back: adds them to the entries
std::vector<Sound> soundsOfVoices (const samplecore::json::Value& voices);
samplecore::json::Value soundsJsonOf (const std::vector<Sound>&, int voice);   // the list for one voice (empty = none)
std::string soundsToText (const std::vector<Sound>&);      // the whole list with their voices, for a song
std::vector<Sound> soundsFromText (const std::string&);
} // namespace jung
