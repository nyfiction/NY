#pragma once
// Room tone analysis (0.16.0, the owner's idea): listen to the pauses between the words (the room tone) and to the
// voice, compare their spectra, and tune the High-pass and Parametric EQ steps that follow in a chain:
//  - the high-pass goes up to where the voice starts (no voice energy below -> nothing of the voice lost), steeper
//    when the room has a peak (hum) just under it;
//  - 0.24.0 (the owner): the Noise Reduction's amount, just enough for the room tone to end up under the floor
//    target once the chain has raised the level (strong in a noisy room, gentle in a quiet one);
//  - 0.25.0 (the owner): the Compressor's threshold at the voice's own loud-part level (the same squeeze whatever the
//    recording level), and the De-esser's threshold from the voice's level too: an s is cut only when its band is
//    loud next to this voice (harsh s's come down, mild ones stay), whatever the recording level;
//  - narrow cuts on the room tone's own peaks (a fan's whine, hum harmonics) above that, but never where the voice
//    is strong.
// Example: a voice with nothing below 150 Hz and a room hum at 120 Hz -> high-pass at ~150 Hz, 48 dB/oct.
#include "Effects.h"
#include <array>

namespace wuv
{

struct RoomTuning
{
    bool found = false;          // false: no usable room tone (pauses digitally silent, or too few)
    double roomSeconds = 0.0;    // how much room tone was heard
    float roomDb = -200.0f;      // its level (RMS, dBFS)
    float voiceDb = -200.0f;     // the voice's level (RMS of the loudest part, dBFS)
    float voiceLowHz = 0.0f;     // where the voice starts
    float highPassHz = 0.0f;     // 0 = leave the high-pass alone
    int highPassSlope = 1;       // the High-pass effect's choice: 0 = 12, 1 = 24, 2 = 48 dB/oct
    struct Cut { float hz = 0, db = 0, q = 10; };
    std::vector<Cut> cuts;       // narrow cuts (dB < 0), strongest first
    float humHz = 0.0f;          // a room peak the high-pass was raised over (0 = none)
    float fileDb = -200.0f;      // the whole selection's RMS (what a Normalize step to RMS measures)
    float noiseReductionDb = 0;  // 0.24.0: the Noise Reduction step's amount (0 = leave it)
    float roomAfterLevelDb = -200.0f;   // where the room tone would sit after the level change, without reduction
    float sibilanceDb = -200.0f;        // 0.25.1: the s sounds' band above `sibilanceHz`, the louder ones (20 ms RMS, 90th pct)
    bool sibilanceOverThreshold = false; // their peaks (RMS + compressor lift + crest) reach the de-esser's threshold
    float compressorThresholdDb = 0;    // 0.25.0: 0 = leave the Compressor alone
    float deEsserThresholdDb = 0;       // 0.25.0: 0 = leave the De-esser alone
    // 1.2.0 (the owner): the voice's tone against the long-term average speech spectrum - boomy (too much 100-160 Hz),
    // boxy (a bump at 200-500 Hz), dull (too little 2-4 kHz presence, 6-10 kHz air) - and the Voice Tone step's
    // settings that even it out; boosts only as far as the noise reduction can keep the room where it was
    struct Tone
    {
        bool measured = false;
        float boomExcessDb = 0, boxExcessDb = 0, boxHz = 0, presenceExcessDb = 0, airExcessDb = 0;   // + too much, - too little
        float boomDb = 0, boxDb = 0, presenceDb = 0, airDb = 0;   // the Voice Tone step's gains
        float voiceChangeDb = 0, roomChangeDb = 0;               // what that does to the voice's and the room's level
        float cutsVoiceChangeDb = 0;                              // (1.2.3) the cuts alone (Voice Tone, before the compressor)
        bool boostsLimited = false;                               // the noise reduction couldn't take more: smaller boosts
        std::string text() const;
    } tone;
    std::string summary;        // one line for people
    std::string shortText() const;   // a few words ("room -53 dB, voice from 146 Hz")
    // where they were heard (8192-sample slices), to measure them again after the filters
    std::vector<int> roomSlices, voiceSlices;
};

// What the tuned filters did, measured on the same pauses and voice before and after them (0.16.1)
struct RoomInfluence
{
    float roomBefore = 0, roomAfter = 0, voiceBefore = 0, voiceAfter = 0;   // RMS, dB
    struct Tone { float hz = 0, before = 0, after = 0; };                   // each hum / whine in the pauses, dB
    std::vector<Tone> tones;
    std::string text() const;
};
RoomInfluence measureRoomInfluence (const Buffer& before, const Buffer& after, double rate, const RoomTuning&);

// The last result of a Room Tone Analysis step, shared by the step and its copies (Apply renders a copy of the
// chain: what that copy finds still reaches the step in the window). `generation` counts the analyses.
struct RoomReport
{
    int generation = 0;
    RoomTuning tuning;
    bool measured = false;
    RoomInfluence influence;
    std::string text() const;   // the whole report, for people
};
RoomReport roomReportOf (const Effect&);   // generation 0: never ran (or not that step)
void setRoomInfluence (const Effect&, const RoomInfluence&);

struct RoomToneOptions
{
    float maxHighPassHz = 200.0f;   // never higher than this
    float minHighPassHz = 40.0f;
    int maxCuts = 2;                // the Parametric EQ's two mid bands
    float maxCutDb = 12.0f;
    // 0.24.0: the noise reduction aims the room tone under `floorTargetDb` after the chain brings the level to
    // `levelTargetDb` (RMS) - the podcast chain's Normalize - and its compressor lifts quiet parts by `quietLiftDb`
    float levelTargetDb = -20.0f, floorTargetDb = -62.0f, quietLiftDb = 6.0f;
    float minReductionDb = 6.0f, maxReductionDb = 30.0f;
    // 0.25.0: the Compressor's threshold = the voice's loud-part RMS + compressorOverDb (its peaks then get the same
    // squeeze whatever the recording level); the De-esser's = that RMS + deEsserUnderVoiceDb: its detector follows the
    // s band's peaks (~9 dB over their RMS), so s's whose band is more than ~15 dB under the voice are left alone and
    // louder ones come down (-6 is the "Voice: gentle" preset's -30 on the voice it was tuned on, at -24.5 dB)
    float compressorOverDb = 0.0f, deEsserUnderVoiceDb = -6.0f, sibilanceHz = 6000.0f, sibilanceCrestDb = 9.0f;
    // 1.2.0: the voice's tone - left alone within these of the average voice; corrected to 1 dB inside them, at most so far
    float boomToleranceDb = 3.0f, boxToleranceDb = 2.5f, dullToleranceDb = 3.5f, airToleranceDb = 6.0f;
    float maxCutToneDb = 9.0f, maxBoxCutDb = 6.0f, maxPresenceDb = 3.0f, maxAirDb = 3.0f;
};

RoomTuning analyseRoomTone (const Buffer&, double rate, const RoomToneOptions& = {});

// Sets a High-pass, Parametric EQ, (0.24.0) Noise Reduction or (0.25.0) Compressor / De-esser step from the tuning
// (returns false for others). A high-pass is only ever
// raised (its own frequency is the floor) and only ever made steeper. The EQ's mid bands are
// used only while flat (gain 0), so a preset's own boosts stay. Noise Reduction: its Reduction set to the amount;
// Compressor / De-esser: their Threshold.
bool applyRoomTuning (Effect&, const RoomTuning&);

// 1.2.0: "Voice Tone" - a Parametric EQ of its own (low shelf = boom, Mid 1 = boxiness, Mid 2 = presence, high shelf =
// air) that Room Tone Analysis sets; in the voice chains after the noise reduction, before the compressor
std::unique_ptr<Effect> createVoiceToneEffect();
inline constexpr const char* voiceToneName = "Voice Tone";
// 1.2.3 (the owner: cut before the compressor, boost after it): "Voice Presence" - the same EQ, where the analysis sets
// only Mid 2 (presence) and the high shelf (air); in the voice chains after the compressor, before the de-esser. Voice
// Tone then takes only the cuts (low shelf = boom, Mid 1 = boxiness).
std::unique_ptr<Effect> createVoicePresenceEffect();
inline constexpr const char* voicePresenceName = "Voice Presence";
// A Voice Tone step's two jobs, for people: { boom / boxiness (its low shelf and Mid 1), presence / air (Mid 2, high
// shelf) }, each "none" when flat
std::array<std::string, 2> voiceToneParts (const Effect&);

// The chain step (Effects > Effect Chain > + Add: "Room Tone Analysis"); it passes the sound through unchanged
std::unique_ptr<Effect> createRoomToneEffect();
// The step's options, and the last result (for its note and the chain's preview)
RoomToneOptions roomToneOptionsOf (const Effect&);
void setLastRoomTuning (const Effect&, const RoomTuning&);
} // namespace wuv
