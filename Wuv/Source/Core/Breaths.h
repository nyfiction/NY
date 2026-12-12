#pragma once
// Breath Reduction (1.0.9, the owner: "reduce breath and swallow sounds in a delicate way, not a noise gate: replace
// them with room tone from the same recording, with a clever cross-fade at each end").
//
// Finding them - every 10 ms slice of the audio is measured: its level, its pitch strength (voiced speech has a clear
// pitch, a breath has none), and where its energy sits. A breath: weak pitch, most of its energy between 1 and 6 kHz
// (more there than above 6 kHz, which tells it from an "s"), above the room tone and well under the voice, 60 ms to
// 1.2 s long, in a pause: nothing within `speechGuardMs` of speech is ever touched, so the "h", "f" and "s" sounds of
// words are left alone, and an inhale that runs into a word is treated only up to the guard. Mouth noises (swallows,
// lip smacks, clicks): other short sounds without pitch in a pause, clearly above the room.
//
// Treating them - each is replaced by room tone taken from the pauses of the same recording, never a loop: pieces from
// different pauses joined with equal-power crossfades, at the room level measured right around it. Reduce keeps a
// faint trace of the breath over the room tone (a voice with no breaths at all sounds unnatural); Remove keeps none.
// Both ends cross-fade (equal power: the breath and the room tone are unrelated sounds) where the breath has already
// faded to the room's level, so nothing is heard switching on or off.
//
// Thumps (1.0.10, the owner's "short hard breath" at 10.4 s of Breathing Test): a breath blowing on the microphone
// puts almost all its energy under 60 Hz, where a voice has none. Everything is measured without that band (so a thump
// doesn't pass for loud speech and hide the breath around it), and a thump itself loses only that band - with no phase
// change, cross-faded - so a word under it is untouched.
#include "Effects.h"
#include "Markers.h"
#include <memory>
#include <string>
#include <vector>

namespace wuv
{
struct BreathOptions
{
    float sensitivity = 50.0f;   // 0..100: higher finds fainter and shorter breaths
    bool mouthNoises = true;     // swallows, lip smacks, clicks in the pauses too
};

struct BreathEvent
{
    std::int64_t start = 0, end = 0;   // samples
    bool breath = true;                // false: a mouth noise (swallow, smack, click)
    float levelDb = -120.0f;           // its loudest 10 ms
    bool thump = false;                // (1.0.10) a breath blowing on the microphone: only its rumble band is taken out
};

struct BreathFindings
{
    std::vector<BreathEvent> events;
    float roomDb = -120.0f, voiceDb = -120.0f;
    // (1.0.12) the hissy ends (and starts) of words that are kept as part of them ("th", "s"): a click in one - the
    // tongue on the teeth - is repaired, since the breath treatment no longer covers it
    std::vector<std::pair<std::int64_t, std::int64_t>> hissyEdges;
    bool measured = false;
    int breaths() const;
    int mouthNoises() const;
    int thumps() const;
    std::string text (const std::string& treatment = {}) const;   // for Notes and the effect window
    std::string markedText() const;   // after Mark Them: "Marked 9 breaths, 3 mouth noises and 1 thump (regions; ...)"
};

inline constexpr int speechGuardMs = 50;
inline constexpr const char* breathEffectName = "Breath Reduction";

BreathFindings findBreaths (const Buffer&, double rate, const BreathOptions& = {});
// Replaces each event with room tone from the same audio; `keepDb` (e.g. -18) keeps the original that far down over it,
// <= -100: removes it
// Returns how many clicks it repaired in the hissy word edges.
int reduceBreaths (Buffer&, double rate, const BreathFindings&, float keepDb);

// "Mark Them": the findings as regions ("Breath 1", "Mouth noise 1"...) at `offset` (where the analysed range starts),
// replacing the regions an earlier Mark Them added; the user's own markers stay
Markers markersForBreaths (const Markers& existing, const BreathFindings&, std::int64_t offset);
bool isBreathMarker (const Marker&);

std::unique_ptr<Effect> createBreathEffect();
BreathFindings breathFindingsOf (const Effect&);   // what its last render found (shared by its copies)
BreathOptions breathOptionsOf (const Effect&);
} // namespace wuv
