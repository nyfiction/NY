// Generated samples (2.16.0, the owner: "when there aren't enough samples ... generate samples in those pitches, and
// then use those samples as if they were recorded"; "avoid chipmunk-like sounds ... the very minimal number"; "generate
// with +-5 semitones, and one +5 from the highest recorded sample and one -5 from the lowest"; in the zone file, its WAV
// and the Cut Notes; General, Chords and Bass).
//
// Where: per group of takes that play together (a kind: long, short, vibrato; a chord quality) a key may shift a take
// at most `reach` (5) semitones. Between two recorded takes further apart than that, the fewest new ones that close the
// gap, spread evenly (so each is made from as near a take as can be); and one `reach` below the lowest recorded take and
// one above the highest. Only recorded takes count (a document that already holds generated ones - a preset - makes
// none).
// How: each from the nearest recorded take of its group, shifted by whole semitones offline with Signalsmith Stretch,
// its formants kept where they were (no chipmunk; 2.16.1: not for Bass - see `shift`), its length kept. The note is the recorded one's, moved: pitch fields
// shifted, `generatedShift` set; its audio is put after the recording's end in a copy of the recording in memory (the
// file is never touched), so every later step - takes, zones, the zone file, Cut Notes - treats it as recorded.
#pragma once

#include "../Core.h"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

namespace sc::generate
{
inline constexpr int reach = 5;   // semitones a key may shift a take

struct Target
{
    size_t source = 0;   // the recorded note it is made from (an index in the analysis)
    int shift = 0;       // semitones (+ up)
};
// The notes to make (in the analysis' order of groups, then by pitch)
std::vector<Target> plan (const Analysis&);
bool plays (const Note&);   // a recorded note that counts for the coverage

// `seconds` of one channel set shifted by `semitones` (deterministic), its formants kept or not.
// 2.16.1 (the owner, on the Spector bass's D2 made from B2: "a weird higher-freq wobbly sound"): the shifter's formant
// envelope can't follow a bass's steeply falling harmonics (it falls at most ~8 dB per harmonic), so keeping it lifted
// D2's 0.5-1 kHz harmonics ~17 dB over its source and they fluttered with the envelope's frame-to-frame changes. Bass
// shifts plainly (as a lower note on the same instrument: the body stays, the note darker); General / Chords keep them.
Channels shift (const Channels& in, double rate, double semitones, double baseHz, bool keepFormants = true);

// A shifted piece: its audio, and how far its pitch landed from the exact shift (semitones; the shifter is a few cents
// off at times: measured on it against the source, read the same way, and added to the note's tuning, so the takes are
// retuned to their keys exactly as recorded ones are)
struct Piece
{
    Channels audio;
    double error = 0.0;
};
// Shifted pieces, kept between rebuilds (edits change the plan little): by (source onset, shift, formants kept)
class Cache
{
public:
    std::shared_ptr<const Piece> find (const Audio*, int onset, int shift, bool formants = true);
    void put (const Audio*, int onset, int shift, std::shared_ptr<const Piece>, bool formants = true);
private:
    std::mutex lock;
    const Audio* audio = nullptr;
    std::map<std::tuple<int, int, bool>, std::shared_ptr<const Piece>> pieces;
};

struct Result
{
    std::shared_ptr<const Audio> audio;   // the recording, then the generated notes' audio after its end
    Analysis analysis;                    // the notes, then the generated ones (generatedShift != 0)
    int recordedFrames = 0;               // where the recording ends in `audio`
    int generatedCount = 0;
};
// The document with its generated notes (none to make: the same audio and analysis); `cancelled` asked between notes;
// `keepFormants` false for Bass (2.16.1)
Result extend (std::shared_ptr<const Audio>, const Analysis&, Cache&, const std::function<bool()>& cancelled = {},
               bool keepFormants = true);
} // namespace sc::generate
