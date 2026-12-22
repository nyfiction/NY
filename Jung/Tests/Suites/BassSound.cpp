// The bass's sound and its keys (ported from the old test file, 1.1.0): articulations (0.63.0), the modelled vibrato
// (0.64.0), the mid and low EQ bands (0.70.0, 0.99.0), and a bass key with a pattern key (0.73.0, 0.74.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Engine/BassVoice.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Window/Controls.h"
#include "../../Source/Window/Kit/Kit.h"

#include <set>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

// One note on a bass voice, rendered in blocks of `blockSize` (<= 0: random sizes 1..700 from `seed`); `atSample` = the
// song sample of the first frame.
template <typename Start>
Audio playBass (jung::BassVoice& v, double seconds, int blockSize, unsigned seed, int64_t atSample, Start&& start)
{
    const int total = (int) (seconds * sr);
    Audio out (2, total);
    std::mt19937 rng (seed);
    bool started = false;
    for (int pos = 0; pos < total;)
    {
        const int n = std::min (total - pos, blockSize > 0 ? blockSize : 1 + (int) (rng() % 700u));
        jung::Timeline tl;
        tl.sample = pos + atSample;
        tl.sampleRate = sr;
        if (! started)
        {
            start (tl);
            started = true;
        }
        v.render (out.channel (0) + pos, out.channel (1) + pos, n, tl);
        pos += n;
    }
    return out;
}

bool sameChannel0 (const Audio& a, const Audio& b)
{
    if (a.frames() != b.frames())
        return false;
    for (int i = 0; i < a.frames(); ++i)
        if (a.at (0, i) != b.at (0, i))
            return false;
    return true;
}

// 0.63.0: a multi-sample bass with plain / vibrato zones: long notes play vibrato takes, short ones plain takes.
struct BassArticulationSuite final : Suite
{
    BassArticulationSuite() : Suite ("Bass articulations", "R8") {}
    void run() override
    {
        section ("pickZone: the wanted kind when near enough, else the nearest; equal takes alternate");
        jung::SampleData d;
        d.numFrames = 1000;
        d.markers = { 0, 100, 200, 300, 400, 500, 600 };
        d.roots         = { 33, 33, 33, 36, 38, 43, 48 };
        d.articulations = { 0,  0,  1,  1,  0,  1,  0 };
        auto pick = [&] (float note, bool sustained, int64_t when = 0) { return jung::BassVoice::pickZone (d, note, sustained, when); };
        check (pick (33, true) == 2, "A1 long: the vibrato A1");
        std::set<int> plainA;
        for (int64_t w = 0; w < 64 * 40; w += 64)
            plainA.insert (pick (33, false, w));
        check (plainA == std::set<int> { 0, 1 }, "A1 short: both plain A1 takes, in turn");
        same (pick (36, false), 4, "C2 short: the plain D2 (2 semitones), not the vibrato C2");
        same (pick (43, false), 5, "G2 short: no plain take within 2 extra semitones: the vibrato G2");
        same (pick (46, false), 6, "A#2 short: the plain C3 (2 away, as near as the vibrato G2... + 2)");
        same (pick (38, true), 3, "D2 long: the vibrato C2 (2 away) rather than the plain D2");
        same (pick (48, true), 6, "C3 long: no vibrato take within reach (G2 is 5 away): the plain C3");
        d.articulations.clear();
        same (pick (36, true), 3, "untagged: simply the nearest");

        section ("0.72.0: a sample's own reach; more than 32 zones");
        {
            jung::SampleData s;   // steady (1) at 28, 33, 36; vibrato (0) at 40, 43
            s.numFrames = 1000;
            s.markers = { 0, 100, 200, 300, 400 };
            s.roots = { 28, 33, 36, 40, 43 };
            s.articulations = { 1, 1, 1, 0, 0 };
            auto pk = [&] (float note, bool sustained) { return jung::BassVoice::pickZone (s, note, sustained, 0); };
            same (pk (40, true), 3, "default reach 2: a held E2 keeps the E2 vibrato take (the steady C2 is 4 away)");
            s.articulationReach = 4.0f;
            same (pk (40, true), 2, "reach 4: a held E2 plays the steady C2, 4 semitones up");
            same (pk (43, true), 4, "reach 4: a held G2 keeps its vibrato take (the nearest steady, C2, is 7 away: beyond 0 + 4)");
            same (pk (28, false), 0, "a short E1: the nearest vibrato is 12 away, beyond the reach: the steady E1");
            same (pk (41, false), 3, "a short F2: the vibrato E2");

            jung::SampleData big;   // 49 zones, as the amp-simulated Jazzbang: the top one must be reachable
            big.numFrames = 49000;
            for (int z = 0; z < 49; ++z)
            {
                big.markers.push_back (z * 1000);
                big.roots.push_back (28 + z / 2);
            }
            const int top = jung::BassVoice::pickZone (big, 52.0f, false, 0);
            check (top >= 47, "the highest zones are picked for a high note (was limited to the first 32): " + std::to_string (top));
        }
    }
};

// 0.64.0: the modelled finger vibrato on long notes (bass_vib).
struct BassVibratoSuite final : Suite
{
    BassVibratoSuite() : Suite ("Bass vibrato", "R9") {}

    // One note on a sine bass (sustained or not), random or fixed block sizes.
    static Audio play (float cents, bool sustained, int blockSize, double seconds = 1.2)
    {
        jung::BassSettings st;
        st.wave = jung::BassWave::sine;
        st.sustain = 1.0f;
        st.levelDb = -6.0f;
        st.vibratoCents = cents;
        jung::BassVoice v;
        v.prepare ((float) sr);
        v.setSettings (st);
        return playBass (v, seconds, blockSize, 5, 1000,   // the note is not at song sample 0
                         [&] (const jung::Timeline& tl) { v.noteOn (40.0f, 1.0f, (int) (1.1 * sr), false, tl, sustained); });
    }

    // The sine's pitch cycle by cycle (rising zero crossings, interpolated): (time s, MIDI note) per cycle.
    static std::vector<std::pair<double, double>> cycles (const Audio& b)
    {
        std::vector<std::pair<double, double>> out;
        const float* x = b.channel (0);
        double last = -1.0;
        for (int i = 1; i < b.frames(); ++i)
            if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            {
                const double t = (i - 1 + x[i - 1] / (x[i - 1] - x[i])) / sr;
                if (last > 0.0)
                    out.push_back ({ t, 69.0 + 12.0 * std::log2 (1.0 / (t - last) / 440.0) });
                last = t;
            }
        return out;
    }
    static double noteOf (const Audio& b, double from, double to)
    {
        double sum = 0.0;
        int n = 0;
        for (auto [t, m] : cycles (b))
            if (t >= from && t < to) { sum += m; ++n; }
        return n > 0 ? sum / n : 0.0;
    }

    void run() override
    {
        section ("Off (0 c) is bit-identical to no vibrato; a short note never wobbles");
        {
            const auto off = play (0.0f, true, 512), shortNote = play (25.0f, false, 512);
            const auto ref = play (0.0f, false, 512);
            check (sameChannel0 (off, ref), "0 c = untouched");
            check (sameChannel0 (shortNote, ref), "a note shorter than a beat stays plain");
        }
        section ("On: steady for 150 ms, then a wobble of about +-25 c at about 4.5 Hz");
        {
            const auto b = play (25.0f, true, 512);
            near (noteOf (b, 0.02, 0.14), 40.0, 0.03, "in tune before the vibrato starts");
            double lo = 99.0, hi = -99.0;
            int crossings = 0;
            double prev = 0.0;
            for (auto [t, m] : cycles (b))
            {
                if (t < 0.40 || t > 1.05)
                    continue;
                const double d = m - 40.0;
                lo = std::min (lo, d);
                hi = std::max (hi, d);
                if (prev != 0.0 && (d > 0.0) != (prev > 0.0))
                    ++crossings;
                prev = d;
            }
            note ("vibrato: " + jung::text::fixed (lo * 100.0, 1) + " .. " + jung::text::fixed (hi * 100.0, 1) + " c, "
                  + std::to_string (crossings) + " crossings in 0.65 s");
            check (hi > 0.15 && hi < 0.30, "up about 25 c");
            check (lo < -0.15 && lo > -0.30, "down about 25 c");
            check (crossings >= 4 && crossings <= 8, "about 4.5 Hz (2 crossings a cycle)");
        }
        section ("Identical at any block size");
        {
            const auto a = play (25.0f, true, 512), b1 = play (25.0f, true, 1), r = play (25.0f, true, 0);
            check (sameChannel0 (a, b1) && sameChannel0 (a, r), "512 / 1 / random");
        }
        section ("Produce's kit sets VIB 25 c; other kits leave it off; default off");
        {
            TestJung p;
            near (p.get (jung::id::bass::vibrato), 0.0, 0.3);
            p.engine.applyKit ("produce", true);
            near (p.get (jung::id::bass::vibrato), 25.0, 0.1);
            p.engine.applyKit ("pushy", true);
            near (p.get (jung::id::bass::vibrato), 0.0, 0.1);
        }
    }
};

// A sine note through the bass's EQ (0.70.0 mid band / 0.99.0 low band), 0.6 s, the note from sample 0.
Audio playEq (float note, const jung::BassSettings& st, int blockSize)
{
    jung::BassVoice v;
    v.prepare ((float) sr);
    v.setSettings (st);
    return playBass (v, 0.6, blockSize, 9, 0, [&] (const jung::Timeline& tl) { v.noteOn (note, 1.0f, (int) (0.55 * sr), false, tl); });
}

jung::BassSettings sineBass()
{
    jung::BassSettings st;
    st.wave = jung::BassWave::sine;
    st.sustain = 1.0f;
    st.levelDb = -12.0f;
    return st;
}

// The level (dB rms) of channel 0 from 0.2 s for 0.3 s
double levelDb (const Audio& b) { return 20.0 * std::log10 (std::max (1.0e-10, b.rms (0, (int) (0.2 * sr), (int) (0.3 * sr)))); }

Audio playMid (float note, float gainDb, float freqHz, int blockSize)
{
    auto st = sineBass();
    st.midGainDb = gainDb;
    st.midFreqHz = freqHz;
    return playEq (note, st, blockSize);
}

// 0.70.0: the bass's mid EQ band (bass_midGain / bass_midFreq).
struct BassMidSuite final : Suite
{
    BassMidSuite() : Suite ("Bass mid EQ", "R9") {}

    void run() override
    {
        section ("Off = untouched; +-12 dB at its frequency; little effect two octaves away; any block size");
        const auto ref = playMid (79.0f, 0.0f, 784.0f, 512);   // G5 = 784 Hz
        const auto off = playMid (79.0f, 0.0f, 300.0f, 512);
        check (sameChannel0 (ref, off), "0 dB: the band is skipped (bit-identical, whatever FREQ)");
        const double boost = levelDb (playMid (79.0f, 12.0f, 784.0f, 512)) - levelDb (ref);
        const double cut = levelDb (playMid (79.0f, -12.0f, 784.0f, 512)) - levelDb (ref);
        const double low = levelDb (playMid (40.0f, 12.0f, 784.0f, 512)) - levelDb (playMid (40.0f, 0.0f, 784.0f, 512));   // E2, 82 Hz
        note ("  mid +12 / -12 at 784 Hz on 784 Hz: " + jung::text::fixed (boost, 2) + " / " + jung::text::fixed (cut, 2)
              + " dB; on 82 Hz: " + jung::text::fixed (low, 2) + " dB");
        near (boost, 12.0, 0.6);
        near (cut, -12.0, 0.6);
        check (std::abs (low) < 1.0, "an octave and more below the band: under 1 dB");
        const auto a = playMid (60.0f, 6.0f, 500.0f, 512), b1 = playMid (60.0f, 6.0f, 500.0f, 1), r = playMid (60.0f, 6.0f, 500.0f, 0);
        check (sameChannel0 (a, b1) && sameChannel0 (a, r), "512 / 1 / random block sizes: identical");
    }
};

// 0.99.0: the LOW EQ band (shelf or bell) and its buttons.
struct BassLowSuite final : Suite
{
    BassLowSuite() : Suite ("Bass low EQ", "R9") {}

    static Audio play (float note, float gainDb, float freqHz, bool bell, int blockSize)
    {
        auto st = sineBass();
        st.lowGainDb = gainDb;
        st.lowFreqHz = freqHz;
        st.lowBell = bell;
        return playEq (note, st, blockSize);
    }
    static double change (float note, float gainDb, float freqHz, bool bell)
    {
        return levelDb (play (note, gainDb, freqHz, bell, 512)) - levelDb (play (note, 0.0f, freqHz, bell, 512));
    }

    void run() override
    {
        section ("Off = untouched; the shelf moves everything below its corner, the bell only around its centre; any block size");
        {
            const auto ref = playMid (40.0f, 0.0f, 784.0f, 512);
            const auto off = play (40.0f, 0.0f, 300.0f, true, 512);
            check (sameChannel0 (ref, off), "0 dB: the band is skipped (bit-identical)");
            const double shelfLow = change (28.0f, -12.0f, 200.0f, false);    // E1, 41 Hz, under a 200 Hz shelf
            const double shelfHigh = change (79.0f, -12.0f, 200.0f, false);   // G5, 784 Hz
            const double shelfBoost = change (28.0f, 6.0f, 200.0f, false);
            const double bellAt = change (59.0f, -6.0f, 247.0f, true);        // B3, 247 Hz
            const double bellLow = change (28.0f, -6.0f, 247.0f, true);
            const double bellHigh = change (88.0f, -6.0f, 247.0f, true);      // E6, 1.3 kHz
            note ("  shelf -12 @ 200 Hz: 41 Hz " + jung::text::fixed (shelfLow, 2) + ", 784 Hz " + jung::text::fixed (shelfHigh, 2)
                  + "; +6: " + jung::text::fixed (shelfBoost, 2) + "; bell -6 @ 247 Hz: at it " + jung::text::fixed (bellAt, 2)
                  + ", 41 Hz " + jung::text::fixed (bellLow, 2) + ", 1.3 kHz " + jung::text::fixed (bellHigh, 2) + " dB");
            near (shelfLow, -12.0, 0.6);
            check (std::abs (shelfHigh) < 0.5, "two octaves above the shelf: under 0.5 dB");
            near (shelfBoost, 6.0, 0.4);
            near (bellAt, -6.0, 0.3);
            check (std::abs (bellLow) < 1.0 && std::abs (bellHigh) < 1.0, "the bell leaves 41 Hz and 1.3 kHz within 1 dB");
            const auto a = play (40.0f, -5.0f, 250.0f, true, 512), b1 = play (40.0f, -5.0f, 250.0f, true, 1),
                       r = play (40.0f, -5.0f, 250.0f, true, 0);
            check (sameChannel0 (a, b1) && sameChannel0 (a, r), "512 / 1 / random block sizes: identical");
        }

        section ("The LP / BP / HP and SHELF / BELL buttons set their parameters and follow them");
        {
            jung::kit::setDesignScale (1.0f);
            TestJung p;
            jung::window::Edits edits;
            jung::window::Context context (p.engine, edits);
            jung::window::ChoiceButtons type (context, jung::id::bass::filterType, { "LP", "BP", "HP" }, true);
            jung::window::ChoiceButtons shape (context, jung::id::bass::lowShape, { "SHELF", "BELL" }, false);
            auto value = [&p] (const char* pid) { return (int) std::lround (p.get (pid)); };
            same (type.getIndex(), 0);
            check (type.getButton (0).getToggleState() && ! type.getButton (2).getToggleState());
            type.getButton (2).click();
            shape.getButton (1).click();
            same (value (jung::id::bass::filterType), 2, "HP");
            same (value (jung::id::bass::lowShape), 1, "Bell");
            check (type.getButton (2).getToggleState() && ! type.getButton (0).getToggleState());
            p.set (jung::id::bass::filterType, 1.0f);
            type.sync();   // what the window's timer does
            same (type.getIndex(), 1, "follows the parameter (automation, presets)");
            check (context.bindings.count (jung::id::bass::filterType) == 1 && context.bindings.count (jung::id::bass::lowShape) == 1);
        }

        section ("The low band: the Boutique basses' gentle bell cut on their low mids; 0.109.0: Specta's and the OG basses' cuts");
        {
            auto low = [] (const jung::VoicePreset& v, const char* pid)
            {
                for (const auto& [n, val] : v.settings)
                    if (std::string_view (n) == pid)
                        return val;
                return 0.0f;
            };
            for (const auto& b : jung::factoryBassKits())
            {
                const auto v = jung::factoryBassKitPreset (b);
                const float g = low (v, "bass_lowGain");
                const std::string id (b.id);
                const bool fodera = jung::text::startsWith (id, "bass-fretless-fodera");
                // 0.115.0: the bell cuts moved to LoMID (the user), LOW off: Boutique, Specta, Jazzbang AmpSim
                check (low (v, "bass_lowShape") == 0.0f, id + ": no LOW bell");
                if (fodera)
                    check (g == 0.0f && low (v, "bass_midGain") <= -1.5f && low (v, "bass_midGain") >= -4.0f
                               && low (v, "bass_midFreq") >= 180.0f && low (v, "bass_midFreq") <= 350.0f, id);
                else if (id == "bass-spector")   // 0.109.0: the mud, a bell at 200 Hz
                    check (g == 0.0f && low (v, "bass_midGain") == -5.0f && low (v, "bass_midFreq") == 200.0f, id);
                else if (id == "bass-jazz-ampsim")   // 0.111.0: Meter Maid's mud, a bell at 180 Hz
                    check (g == 0.0f && low (v, "bass_midGain") == -6.0f && low (v, "bass_midFreq") == 180.0f, id);
                else if (jung::text::startsWith (id, "bass-og-"))   // 0.109.0: less of the sub, a shelf under 70 Hz
                    check (g <= -3.0f && g >= -4.0f && low (v, "bass_lowShape") == 0.0f && low (v, "bass_lowFreq") == 70.0f, id);
                else
                    same (g, 0.0f, id);
            }
        }
    }
};

// The bass plucks (voice 8, slice < 1: 1 / 2 = taken over / kept) in a trigger log
std::vector<std::pair<int64_t, int>> plucks (const std::vector<jung::JungEngine::TriggerRecord>& log)
{
    std::vector<std::pair<int64_t, int>> notes;
    for (const auto& r : log)
        if (r.voice == 8 && r.slice < 1)
            notes.push_back ({ r.sample, r.note });
    return notes;
}

// 0.73.0: a pattern key and a bass key pressed together (or within a few ms of each other, either order), Logic stopped
// and playing: never two bass notes on top of each other (the late catch plucked the downbeat note twice), and with the
// pattern key first the bass comes in at the bass key, not a beat later (its key applied only on the next beat).
struct BassKeyTogetherSuite final : Suite
{
    BassKeyTogetherSuite() : Suite ("Bass key and pattern key together", "R11") {}
    void run() override
    {
        section ("Either order, 0-80 ms apart (and further), stopped and playing, same and another pattern");
        for (bool playing : { false, true })
            for (int patNote : { 72, 76 })
                for (int ms = -150; ms <= 150; ms += 10)
                {
                    TestJung p;
                    Transport head;
                    head.bpm = 120.0;
                    head.playing = playing;
                    p.transport = &head;
                    p.set (jung::id::varAmount, 0.0f);
                    std::vector<jung::JungEngine::TriggerRecord> log;
                    p.engine.testTriggerLog = &log;
                    const double tb = 0.5, tp = 0.5 + ms / 1000.0;   // ms > 0: the bass key first
                    render (p, { { tb, 40 - jung::JungEngine::firstTestNote }, { tp, patNote - jung::JungEngine::firstTestNote } }, 2.0);
                    p.engine.testTriggerLog = nullptr;
                    const auto notes = plucks (log);
                    const std::string what = std::string (playing ? "playing" : "stopped") + ", pattern key " + std::to_string (patNote)
                                             + ", bass key " + std::to_string (ms) + " ms before it";
                    check (! notes.empty(), what + ": the bass plays");
                    for (size_t i = 1; i < notes.size(); ++i)
                        check (notes[i].first - notes[i - 1].first >= 2880, what + ": two bass notes within 60 ms at "
                                                                                + jung::text::fixed (notes[i].first / 48.0, 1) + " ms");
                    if (! playing && ms < 0 && ms >= -80 && ! notes.empty())   // the pattern key first, the bass key in the late window
                        check (notes[0].first <= (int64_t) (tb * 48000.0) + 48, what + ": the bass starts at its key, not a beat later ("
                                                                                    + jung::text::fixed (notes[0].first / 48.0, 1) + " ms)");
                }
    }
};

// 0.74.0: real playing: a pattern key and a bass key pressed together (-120..+120 ms), held, released (+-60 ms), again;
// every preset, Logic stopped and playing, 1st on and off, random tempos. Never two bass plucks within 25 ms (the fastest
// written line, Pushy's 32nds at 180 bpm, is 42 ms). Before 0.74.0: 32 of 400 runs failed (caught notes with almost
// nothing left, a fresh start while a 1st ending played out, the swung carry-in).
struct BassKeyFuzzSuite final : Suite
{
    BassKeyFuzzSuite() : Suite ("Bass key and pattern key: random playing", "R11") {}
    void run() override
    {
        section ("300 random runs: no two bass plucks within 25 ms");
        int bad = 0;
        for (int run = 0; run < 300; ++run)
        {
            const bool playing = randomBool(), first = randomBool();
            const double bpm = 90.0 + randomInt (90);
            TestJung p;
            Transport head;
            head.bpm = bpm;
            head.playing = playing;
            p.transport = &head;
            p.set (jung::id::varAmount, 0.0f);
            const int preset = run % p.engine.numPrograms();
            p.engine.selectProgram (preset);
            p.set (jung::id::varAmount, 0.0f);
            p.set (jung::id::endOnOne, first ? 1.0f : 0.0f);
            std::vector<jung::JungEngine::TriggerRecord> log;
            p.engine.testTriggerLog = &log;
            std::vector<Hit> hits;
            std::string script;
            double t = 0.3;
            for (int k = 0; k < 4; ++k)
            {
                const int bassNote = 36 + randomInt (24), patNote = 72 + randomInt (12);
                const double off = (randomInt (241) - 120) / 1000.0;   // > 0: the bass key first
                const double tb = t, tp = t + off;
                const double hold = 0.2 + randomFloat() * 2.5;
                const double rb = std::max (tb, tp) + hold + (randomInt (121) - 60) / 1000.0;
                const double rp = std::max (tb, tp) + hold + (randomInt (121) - 60) / 1000.0;
                hits.push_back ({ tb, bassNote - jung::JungEngine::firstTestNote });
                hits.push_back ({ std::max (0.0, tp), patNote - jung::JungEngine::firstTestNote });
                hits.push_back ({ rb, bassNote - jung::JungEngine::firstTestNote, 0.0f });
                hits.push_back ({ rp, patNote - jung::JungEngine::firstTestNote, 0.0f });
                script += " [b" + std::to_string (bassNote) + "@" + jung::text::fixed (tb, 3) + "-" + jung::text::fixed (rb, 3) + " p"
                          + std::to_string (patNote) + "@" + jung::text::fixed (tp, 3) + "-" + jung::text::fixed (rp, 3) + "]";
                t = std::max (rb, rp) + 0.05 + randomFloat() * 1.5;
            }
            std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.time < b.time; });
            render (p, hits, t + 3.0);
            p.engine.testTriggerLog = nullptr;
            const auto notes = plucks (log);
            for (size_t i = 1; i < notes.size(); ++i)
                if (notes[i].first - notes[i - 1].first < (int64_t) (0.025 * 48000))
                {
                    ++bad;
                    if (bad < 5)
                        note ("  preset " + std::to_string (preset) + " " + (playing ? "playing" : "stopped") + (first ? " 1st" : "")
                              + " bpm " + jung::text::fixed (bpm, 0) + ": plucks " + jung::text::fixed (notes[i - 1].first / 48000.0, 3) + "s n"
                              + std::to_string (notes[i - 1].second) + " and " + jung::text::fixed (notes[i].first / 48000.0, 3) + "s n"
                              + std::to_string (notes[i].second) + script);
                    break;
                }
        }
        same (bad, 0, "runs with two bass plucks within 25 ms");
    }
};

BassArticulationSuite bassArticulationSuite;
BassVibratoSuite bassVibratoSuite;
BassMidSuite bassMidSuite;
BassLowSuite bassLowSuite;
BassKeyTogetherSuite bassKeyTogetherSuite;
BassKeyFuzzSuite bassKeyFuzzSuite;
} // namespace
