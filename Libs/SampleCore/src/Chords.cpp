#include <SampleCore/Chords.h>
#include <SampleCore/Analyser.h>
#include <SampleCore/Pitch.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace samplecore
{
namespace
{
    constexpr double settleAfterPeak = 0.05;   // s after the strum's loudest moment
    constexpr double strumSearch = 0.6;        // s: the strum's loudest moment is looked for in this
    constexpr double windowMax = 1.4;          // s of sound read (a 65536-point FFT at 48 kHz: 0.73 Hz bins)
    constexpr double peakFloor = 0.01;         // a spectrum peak counts from -40 dB under the strongest
    constexpr double harmonicTolerance = 40.0; // cents: a fundamental may be this far off its note (a sharp guitar...)
    constexpr double partialTolerance = 30.0;  // 1.10.0: cents: its partials, measured from that fundamental (a hum's
                                               // series 37 c off a chord's partials no longer fits it)
    constexpr int maxNotes = 8, maxHarmonics = 10;
    constexpr double nextNoteShare = 0.08;     // a further note must explain this much of what the first did (1.10.0: was
                                               // 0.12; an instrument with weak fundamentals hid a chord's C4 / G#4)
    constexpr double missingTone = 0.04;       // a chord tone under this share of the strongest pitch class is missing
    constexpr double missingPenalty = 0.12, missingFifthPenalty = 0.06, toneCost = 0.015, bassBonus = 0.04;
    // 1.10.0: a reading that is another chord's inversion with the same notes gives way to the commoner chord (G B D E:
    // Em7/G, not G6; A B E: Esus4/A, not Asus2), as chord charts name them; more than the bass's bonus
    constexpr double rarerCost = 0.05;
    bool rarer (const char* q) { return std::string (q) == "6" || std::string (q) == "m6" || std::string (q) == "sus2"; }

    int mod12 (int x) { return ((x % 12) + 12) % 12; }

    // Scores every root x quality on a chroma (energy per pitch class). bassPc: the bass's pitch class (-1 none).
    void bestChord (const std::array<double, 12>& chroma, int bassPc, int& root, int& quality, float& confidence)
    {
        double total = 0.0, top = 0.0;
        for (double c : chroma)
        {
            total += c;
            top = std::max (top, c);
        }
        root = quality = -1;
        confidence = 0.0f;
        if (total <= 0.0)
            return;
        const auto& qs = chordQualities();
        double best = -1.0e9;
        for (int r = 0; r < 12; ++r)
            for (int q = 0; q < (int) qs.size(); ++q)
            {
                const auto& iv = qs[(size_t) q].intervals;
                double in = 0.0, penalty = 0.0;
                for (size_t t = 0; t < iv.size(); ++t)
                {
                    const double c = chroma[(size_t) mod12 (r + iv[t])];
                    in += c;
                    if (c < missingTone * top)
                        penalty += iv[t] == 7 && t > 0 && iv.size() > 3 ? missingFifthPenalty : missingPenalty;
                }
                const double score = in / total - penalty - toneCost * ((double) iv.size() - 3.0) + (r == bassPc ? bassBonus : 0.0)
                                   - (rarer (qs[(size_t) q].name) ? rarerCost : 0.0);
                if (score > best + 1.0e-9)
                {
                    best = score;
                    root = r;
                    quality = q;
                }
            }
        confidence = (float) std::clamp (best, 0.0, 1.0);
    }

    // rootNote, inversion and the name's parts from root / quality / bass / notes
    void finish (ChordInfo& c)
    {
        if (! c.valid() || c.bass < 0)
            return;
        c.rootNote = c.bass - mod12 (c.bass - c.root);
        const auto& iv = chordQualities()[(size_t) c.quality].intervals;
        const int fromRoot = mod12 (c.bass - c.root);
        c.inversion = -1;
        for (size_t t = 0; t < iv.size(); ++t)
            if (mod12 (iv[t]) == fromRoot)
                c.inversion = (int) std::min<size_t> (t, 3);
        double sum = 0.0;
        for (int m : c.notes)
            sum += m;
        c.position = c.notes.empty() ? (double) c.bass : sum / (double) c.notes.size();
        c.top = c.notes.empty() ? c.bass : c.notes.back();
    }
}

const std::vector<ChordQuality>& chordQualities()
{
    static const std::vector<ChordQuality> qs {
        { "maj",  "",     { 0, 4, 7 } },
        { "min",  "m",    { 0, 3, 7 } },
        { "5",    "5",    { 0, 7 } },
        { "7",    "7",    { 0, 4, 7, 10 } },
        { "maj7", "maj7", { 0, 4, 7, 11 } },
        { "min7", "m7",   { 0, 3, 7, 10 } },
        { "sus2", "sus2", { 0, 2, 7 } },
        { "sus4", "sus4", { 0, 5, 7 } },
        { "dim",  "dim",  { 0, 3, 6 } },
        { "aug",  "aug",  { 0, 4, 8 } },
        { "6",    "6",    { 0, 4, 7, 9 } },
        { "m6",   "m6",   { 0, 3, 7, 9 } },
        { "add9", "add9", { 0, 4, 7, 2 } },
        { "dim7", "dim7", { 0, 3, 6, 9 } },
        { "m7b5", "m7b5", { 0, 3, 6, 10 } },
        { "minMaj7", "mMaj7", { 0, 3, 7, 11 } },   // 1.10.0
    };
    return qs;
}

int chordQualityIndex (const std::string& name)
{
    const auto& qs = chordQualities();
    for (int i = 0; i < (int) qs.size(); ++i)
        if (name == qs[(size_t) i].name)
            return i;
    return -1;
}

int chordQualityDistance (int a, int b)
{
    const auto& qs = chordQualities();
    if (a < 0 || b < 0 || a >= (int) qs.size() || b >= (int) qs.size())
        return 99;
    std::array<bool, 12> inA {}, inB {};
    for (int i : qs[(size_t) a].intervals)
        inA[(size_t) mod12 (i)] = true;
    for (int i : qs[(size_t) b].intervals)
        inB[(size_t) mod12 (i)] = true;
    int d = 0;
    for (size_t i = 0; i < 12; ++i)
        d += inA[i] != inB[i];
    return d;
}

const char* ChordInfo::qualityName() const
{
    return quality >= 0 && quality < (int) chordQualities().size() ? chordQualities()[(size_t) quality].name : "";
}

std::string pitchClassName (int pc)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(size_t) mod12 (pc)];
}

std::string chordName (const ChordInfo& c)
{
    if (! c.valid())
        return "?";
    std::string s = pitchClassName (c.root) + chordQualities()[(size_t) c.quality].suffix;
    if (c.bass >= 0 && mod12 (c.bass) != c.root)
        s += "/" + pitchClassName (c.bass);
    return s;
}

bool detectChordInfo (const std::vector<float>& x, int from, int to, double rate, ChordInfo& out)
{
    out = {};
    from = std::max (0, from);
    to = std::min ((int) x.size(), to);
    if (to - from < (int) (0.12 * rate))
        return false;
    // where the strum has settled: just after its loudest 10 ms in the first 0.6 s
    const int fr = std::max (1, (int) (0.01 * rate));
    double loudest = -1.0;
    int peakAt = from;
    for (int s = from; s + fr <= std::min (to, from + (int) (strumSearch * rate)); s += fr)
    {
        double e = 0.0;
        for (int i = s; i < s + fr; ++i)
            e += (double) x[(size_t) i] * x[(size_t) i];
        if (e > loudest)
        {
            loudest = e;
            peakAt = s;
        }
    }
    int start = peakAt + fr + (int) (settleAfterPeak * rate);
    if (to - start < (int) (0.1 * rate))
        start = from + (to - from) / 3;
    const int length = std::min (to - start, (int) (windowMax * rate));
    int fftSize = 1;
    while (fftSize < std::max (length, (int) (1.36 * rate)))
        fftSize <<= 1;
    const auto power = pitch::powerSpectrum (x.data() + start, length, fftSize);
    const double binHz = rate / fftSize;
    std::vector<double> mag (power.size());
    for (size_t b = 0; b < power.size(); ++b)
        mag[b] = std::sqrt (power[b]);

    // the peaks (27 Hz - 5 kHz: a bass's A0 / E1 fundamental too), their frequencies refined by a parabola through the log magnitudes
    struct Peak { double hz, amp; };
    std::vector<Peak> peaks;
    const int lo = std::max (3, (int) (27.0 / binHz)), hi = std::min ((int) mag.size() - 3, (int) (5000.0 / binHz));
    double strongest = 0.0;
    for (int b = lo; b < hi; ++b)
        strongest = std::max (strongest, mag[(size_t) b]);
    if (strongest <= 0.0)
        return false;
    for (int b = lo; b < hi; ++b)
    {
        const double m = mag[(size_t) b];
        if (m < peakFloor * strongest || m < mag[(size_t) b - 1] || m <= mag[(size_t) b + 1] || m < mag[(size_t) b - 2] || m <= mag[(size_t) b + 2])
            continue;
        const double a = std::log (mag[(size_t) b - 1] + 1e-30), c = std::log (m + 1e-30), d = std::log (mag[(size_t) b + 1] + 1e-30);
        const double den = a - 2.0 * c + d;
        const double shift = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - d) / den, -0.5, 0.5) : 0.0;
        peaks.push_back ({ (b + shift) * binHz, m });
    }
    if (peaks.size() < 2)
        return false;
    std::vector<double> rem;
    for (const auto& p : peaks)
        rem.push_back (p.amp);
    auto near = [&] (double hz, double cents = harmonicTolerance) -> int   // the peak with the most left within `cents` of hz, -1 none
    {
        int best = -1;
        const double ratio = std::pow (2.0, cents / 1200.0);
        const auto it = std::lower_bound (peaks.begin(), peaks.end(), hz / ratio, [] (const Peak& p, double f) { return p.hz < f; });
        for (auto i = it; i != peaks.end() && i->hz <= hz * ratio; ++i)
        {
            const int k = (int) (i - peaks.begin());
            if (best < 0 || rem[(size_t) k] > rem[(size_t) best])
                best = k;
        }
        return best;
    };

    // the notes, one by one: the pitch whose fundamental is a peak and whose harmonics explain the most of what is left
    struct Pick { int note; double salience, hz; };
    std::vector<Pick> picks;
    double first = 0.0;
    const double ampFloor = 0.02 * strongest;
    for (int round = 0; round < maxNotes; ++round)
    {
        double best = 0.0;
        int bestNote = -1, bestPeak = -1;
        for (int m = 21; m <= 100; ++m)
        {
            const double f0 = pitch::midiToHz (m);
            if (f0 * 0.98 < 27.0 || f0 > 2500.0)
                continue;
            const int fp = near (f0);
            if (fp < 0 || rem[(size_t) fp] < ampFloor)
                continue;
            if (std::any_of (picks.begin(), picks.end(), [m] (const Pick& p) { return p.note == m; }))
                continue;
            double s = rem[(size_t) fp];
            const double f1 = peaks[(size_t) fp].hz;   // 1.10.0: its partials from its own measured fundamental
            for (int h = 2; h <= maxHarmonics; ++h)
                if (const int k = near (f1 * h, partialTolerance); k >= 0)
                    s += rem[(size_t) k] / std::sqrt ((double) h);
            if (s > best)
            {
                best = s;
                bestNote = m;
                bestPeak = fp;
            }
        }
        if (bestNote < 0 || (round > 0 && best < nextNoteShare * first))
            break;
        if (round == 0)
            first = best;
        // its own frequency: the fundamental's peak
        picks.push_back ({ bestNote, best, peaks[(size_t) bestPeak].hz });
        const double f1 = peaks[(size_t) bestPeak].hz;
        rem[(size_t) bestPeak] = 0.0;
        for (int h = 2; h <= maxHarmonics; ++h)
            if (const int k = near (f1 * h, partialTolerance); k >= 0)
                rem[(size_t) k] *= 0.25;   // its harmonics mostly explained (another note may share one)
    }
    if (picks.empty())
        return false;

    std::array<double, 12> chroma {};
    std::vector<double> cents;
    int bass = 200;
    for (const auto& p : picks)
    {
        chroma[(size_t) mod12 (p.note)] += p.salience;
        cents.push_back (1200.0 * std::log2 (p.hz / pitch::midiToHz (p.note)));
        bass = std::min (bass, p.note);
        out.notes.push_back (p.note);
    }
    std::sort (out.notes.begin(), out.notes.end());
    // 1.9.0: how much of the spectrum's power one series / all the notes explain, and the notes that aren't the
    // lowest note's partials (what tells a single note, a chord and a noise apart)
    {
        double total = 0.0;
        for (const auto& p : peaks)
            total += p.amp * p.amp;
        auto explained = [&] (const std::vector<double>& f0s)
        {
            double e = 0.0;
            const double ratio = std::pow (2.0, harmonicTolerance / 1200.0);
            for (const auto& p : peaks)
                for (double f0 : f0s)
                {
                    const double k = std::round (p.hz / f0);
                    if (k >= 1.0 && k <= 16.0 && p.hz <= k * f0 * ratio && p.hz >= k * f0 / ratio)
                    {
                        e += p.amp * p.amp;
                        break;
                    }
                }
            return total > 0.0 ? e / total : 0.0;
        };
        std::vector<double> all;
        double one = 0.0;
        for (const auto& p : picks)
        {
            all.push_back (p.hz);
            one = std::max (one, explained ({ p.hz }));
        }
        out.oneSeries = (float) one;
        out.allNotes = (float) explained (all);
        static const int partials[] { 0, 12, 19, 24, 28, 31, 34, 36, 38, 40, 42, 43, 44, 46, 47, 48 };
        for (int m : out.notes)
            if (std::find (std::begin (partials), std::end (partials), m - out.notes.front()) == std::end (partials))
                ++out.foreignNotes;
    }
    bestChord (chroma, mod12 (bass), out.root, out.quality, out.confidence);
    if (! out.valid())
        return false;
    out.bass = bass;
    out.cents = (float) pitch::median (cents);
    finish (out);
    return true;
}

bool identifyChord (const int* keys, int count, int& root, int& quality, int& rootNote, int& bass)
{
    root = quality = rootNote = bass = -1;
    if (keys == nullptr || count <= 0)
        return false;
    std::array<double, 12> chroma {};
    int distinct = 0;
    bass = 1000;
    for (int i = 0; i < count; ++i)
    {
        bass = std::min (bass, keys[i]);
        auto& c = chroma[(size_t) mod12 (keys[i])];
        distinct += c == 0.0;
        c = 1.0;
    }
    float confidence = 0.0f;
    if (distinct == 1)   // the owner: a single key (or its octaves) plays its major chord
    {
        root = mod12 (bass);
        quality = 0;
    }
    else
        bestChord (chroma, mod12 (bass), root, quality, confidence);
    if (root < 0)
        return false;
    rootNote = bass - mod12 (bass - root);
    return true;
}

bool identifyChord (const std::vector<int>& keys, ChordInfo& out)
{
    out = {};
    int rootNote = -1, bass = -1;
    if (! identifyChord (keys.data(), (int) keys.size(), out.root, out.quality, rootNote, bass))
        return false;
    out.notes = keys;
    std::sort (out.notes.begin(), out.notes.end());
    out.notes.erase (std::unique (out.notes.begin(), out.notes.end()), out.notes.end());
    out.bass = bass;
    out.confidence = 1.0f;
    finish (out);
    return out.valid();
}

// --- chord takes (chordAnalysis) ----------------------------------------------------------------------------------
namespace
{
    constexpr double strumJoin = 0.5;        // s: onsets closer than this are one strum
    constexpr double noiseUnder = 20.0;      // dB: a piece this far under the next one's peak is noise before a strum
    constexpr double chordMinSeconds = 0.15, chordQuietDb = 18.0, chordLevelSeconds = 0.3;

    float toDb (double v) { return v > 1.0e-9 ? (float) (20.0 * std::log10 (v)) : -120.0f; }

    // a chord's fields on a note (root, tuning, notes, label)
    void setChord (Note& n, const ChordInfo& c)
    {
        n.chord = c;
        n.label = Label::chord;
        n.root = c.rootNote;
        n.cents = c.cents;
        n.tunedNote = c.rootNote + c.cents / 100.0;
        n.trackNote = n.tunedNote;
        n.measuredNote = 0.0;
        n.chordNotes = c.notes;
        n.chordCents.clear();
        n.guessRoot = -1;
        n.departure = -1.0;
        n.slideTo = -1;
        n.vibratoSwings = 0;
        n.vibratoDepth = n.vibratoRate = 0.0;
        n.excluded = false;
        n.reason.clear();
    }
}

Analysis chordAnalysis (const Audio& audio, const Analysis& base)
{
    Analysis a;
    a.rate = base.rate > 0.0 ? base.rate : audio.rate;
    a.channels = base.channels;
    a.bits = base.bits;
    a.frames = base.frames;
    a.chordMode = true;
    if (audio.frames() == 0 || audio.rate <= 0.0)
        return a;
    const auto mono = audio.mono();
    const double rate = audio.rate;
    std::vector<Note> pieces = base.notes;
    std::stable_sort (pieces.begin(), pieces.end(), [] (const Note& x, const Note& y) { return x.onset < y.onset; });

    // a zone file's takes stay as they are (each one take); a recording's pieces of one strum are joined
    std::vector<Note> takes;
    for (const auto& p : pieces)
    {
        if (p.processed)
        {
            takes.push_back (p);
            continue;
        }
        if (! takes.empty() && ! takes.back().processed && p.onset - takes.back().onset < (int) (strumJoin * rate))
        {
            auto& t = takes.back();
            if (p.peakDb > t.peakDb + noiseUnder)   // the piece before was a noise ahead of this strum
                t = p;
            else
            {
                t.end = std::max (t.end, p.end);
                t.peakDb = std::max (t.peakDb, p.peakDb);
            }
            continue;
        }
        takes.push_back (p);
    }

    for (auto& t : takes)
    {
        Note n;
        n.onset = t.onset;
        n.attack = t.attack;
        n.end = t.end;
        n.processed = t.processed;
        n.seconds = (n.end - n.onset) / rate;
        n.isLong = n.seconds >= 0.6;
        // its level: the peak, and the RMS of 300 ms from the attack
        double pk = 0.0, sum = 0.0;
        const int levelEnd = std::min (n.end, n.attack + (int) (chordLevelSeconds * rate));
        for (const auto& c : audio.channels)
        {
            for (int i = n.onset; i < n.end && i < (int) c.size(); ++i)
                pk = std::max (pk, (double) std::abs (c[(size_t) i]));
            for (int i = n.attack; i < levelEnd && i < (int) c.size(); ++i)
                sum += (double) c[(size_t) i] * c[(size_t) i];
        }
        n.peakDb = toDb (pk);
        n.levelDb = toDb (std::sqrt (sum / std::max (1, (levelEnd - n.attack) * audio.numChannels())));
        if (n.processed)
        {
            n = t;
            if (! n.chord.valid())
            {
                ChordInfo c;
                if (detectChordInfo (mono, n.attack, n.end, rate, c))
                    setChord (n, c);
            }
            a.notes.push_back (n);
            continue;
        }
        n.endClick = findEndClick (mono, n, rate);
        ChordInfo c;
        if (n.seconds < chordMinSeconds)
        {
            n.label = Label::unclear;
            n.excluded = true;
            n.reason = "too short for a chord";
        }
        else if (detectChordInfo (mono, n.attack, n.endClick > n.attack ? std::min (n.end, n.endClick) : n.end, rate, c))
            setChord (n, c);
        else
        {
            n.label = Label::unclear;
            n.excluded = true;
            n.reason = "no chord could be read";
        }
        a.notes.push_back (n);
    }
    // too quiet (as analyse's single notes): 18 dB under the median level of the chords
    std::vector<double> levels;
    for (const auto& n : a.notes)
        if (! n.excluded)
            levels.push_back (n.levelDb);
    if (! levels.empty())
    {
        std::sort (levels.begin(), levels.end());
        const double typical = levels[levels.size() / 2];
        for (auto& n : a.notes)
            if (! n.excluded && ! n.processed && n.levelDb < typical - chordQuietDb)
            {
                n.excluded = true;
                n.reason = "too quiet (" + std::to_string ((int) std::lround (typical - n.levelDb)) + " dB under the others)";
            }
    }
    return a;
}
} // namespace samplecore
