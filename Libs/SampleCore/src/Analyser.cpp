#include <deque>
#include <SampleCore/Analyser.h>
#include <SampleCore/NoteName.h>
#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace samplecore
{
namespace
{
    constexpr double frameSeconds = 0.005;
    constexpr double longSeconds = 0.6;
    constexpr double commonFundamentalShare = 0.001;   // 2.3.0 (detectChord)
    constexpr double trackRate = 12000.0;       // the pitch track runs on a copy at ~12 kHz (bass needs no more)
    constexpr double trackWindow = 0.08, trackHop = 0.01, trackMinHz = 28.0, trackMaxHz = 1000.0;
    constexpr double clearTrack = 0.8;
    constexpr double tinySeconds = 0.2;          // notes shorter than this get short track windows
    constexpr double departCents = 0.4;          // semitones off the note = it has left...
    constexpr double departMinReach = 0.7;       // ...if it gets this far (semitones)
    constexpr double vibratoMinSwing = 0.15;     // semitones, peak to trough
    constexpr double harmonicLowDb = -27.0;      // see attackLowDb
    constexpr double quietDb = 18.0;             // a note this far under the median level is left out
    constexpr double chordSecondShare = 0.2;     // the second note's own peaks: 20 %+ of the peak energy
    constexpr int vibratoMinSwings = 4;          // 2 cycles
    constexpr double vibratoMinDepth = 15.0;     // cents (half the swing)
    constexpr float absoluteFloor = 0.0003f;   // -70 dBFS: below this nothing is a note, however quiet the file

    double foldTo (double note, double ref) { return note - 12.0 * std::round ((note - ref) / 12.0); }

    // A low-passed copy with every `factor`-th sample (a windowed-sinc FIR, cutoff 80 % of the new Nyquist), so
    // nothing above the new rate's Nyquist folds back into the band.
    std::vector<float> decimate (const std::vector<float>& x, int factor)
    {
        if (factor <= 1)
            return x;
        const int taps = 16 * factor + 1, centre = taps / 2;
        const double fc = 0.4 / factor;   // cycles per input sample
        std::vector<double> h ((size_t) taps);
        double sum = 0.0;
        for (int k = 0; k < taps; ++k)
        {
            const double t = k - centre;
            const double sinc = t == 0.0 ? 2.0 * fc : std::sin (2.0 * M_PI * fc * t) / (M_PI * t);
            const double w = 0.42 - 0.5 * std::cos (2.0 * M_PI * k / (taps - 1)) + 0.08 * std::cos (4.0 * M_PI * k / (taps - 1));
            h[(size_t) k] = sinc * w;
            sum += h[(size_t) k];
        }
        for (auto& v : h)
            v /= sum;
        std::vector<float> out (x.size() / (size_t) factor);
        const int n = (int) x.size();
        for (size_t i = 0; i < out.size(); ++i)
        {
            const int c = (int) i * factor;
            double acc = 0.0;
            for (int k = std::max (0, centre - c); k < taps && c + k - centre < n; ++k)
                acc += h[(size_t) k] * x[(size_t) (c + k - centre)];
            out[i] = (float) acc;
        }
        return out;
    }

    float toDb (double v) { return v > 1.0e-9 ? (float) (20.0 * std::log10 (v)) : -120.0f; }

    // The fundamental's share of the energy of x[from, to) at f0 (Hann-weighted projections).
    double purityOf (const std::vector<float>& x, int from, int to, double rate, double f0)
    {
        from = std::clamp (from, 0, (int) x.size());
        to = std::clamp (to, from, (int) x.size());
        const int n = to - from;
        if (n < 64 || f0 <= 0.0)
            return 0.0;
        double sw = 0.0, sx2 = 0.0, ss = 0.0, sc = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / (n - 1));
            const double v = x[(size_t) (from + i)], ph = 2.0 * M_PI * f0 * i / rate;
            sw += w;
            sx2 += w * v * v;
            ss += w * v * std::sin (ph);
            sc += w * v * std::cos (ph);
        }
        if (sx2 <= 0.0)
            return 0.0;
        const double a = 2.0 * ss / sw, b = 2.0 * sc / sw;
        return std::clamp ((a * a + b * b) * 0.5 / (sx2 / sw), 0.0, 1.0);
    }

    // A plucked (fretted / stopped) note's attack has the pluck's low thump below its pitch; a natural harmonic's
    // hardly any (the string's own fundamental is damped by the finger at the node). The strongest of f0 / 4, f0 / 3,
    // f0 / 2 in the first 50 ms, in dB under f0. Measured (M2): harmonics -28..-35 dB, fretted notes -6..-26 dB.
    double attackLowDb (const std::vector<float>& x, int from, int to, double rate, double f0)
    {
        from = std::clamp (from, 0, (int) x.size());
        to = std::clamp (to, from, (int) x.size());
        if (to - from < 64 || f0 <= 0.0)
            return 0.0;
        auto amp = [&] (double f)
        {
            double sw = 0.0, ss = 0.0, sc = 0.0;
            for (int i = from; i < to; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * (i - from) / (to - from - 1)), v = x[(size_t) i];
                const double ph = 2.0 * M_PI * f * (i - from) / rate;
                sw += w;
                ss += w * v * std::sin (ph);
                sc += w * v * std::cos (ph);
            }
            return 2.0 * std::sqrt (ss * ss + sc * sc) / sw;
        };
        const double fund = amp (f0) + 1.0e-12;
        const double low = std::max ({ amp (f0 / 4.0), amp (f0 / 3.0), amp (f0 / 2.0) });
        return 20.0 * std::log10 (low / fund + 1.0e-12);
    }

    struct Context
    {
        const std::vector<float>& mono;
        const std::vector<float>& env;
        const std::vector<float>& dec;
        double rate, decRate;
        int decFactor;
        const Audio& audio;
    };

    // The longest vibrato-like run in a pitch track (its first `count` points): turning points (3-point median, 8-cent
    // hysteresis), swings each 55-250 ms (2-9 Hz) and vibratoMinSwing or more. depth = half the median swing (cents),
    // rate = 1 / (2 x the median half-period); 1.3.0: also where the run starts / ends and its centre (the median of
    // the midpoints of neighbouring turning points: the pitch a symmetric vibrato swings around).
    struct VibratoRun { size_t swings = 0; double depth = 0.0, rate = 0.0, from = 0.0, to = 0.0, centre = 0.0; };
    VibratoRun findVibrato (const std::vector<TrackPoint>& clear, size_t count)
    {
        VibratoRun r;
        std::vector<double> t, y;
        for (size_t k = 0; k < std::min (count, clear.size()); ++k)
        {
            t.push_back (clear[k].time);
            const double a = clear[k > 0 ? k - 1 : k].note, b = clear[k].note, c = clear[std::min (k + 1, clear.size() - 1)].note;
            y.push_back (std::max (std::min (a, b), std::min (std::max (a, b), c)));
        }
        std::vector<std::pair<double, double>> turns;
        if (! y.empty())
        {
            const double h = 0.08;
            int dir = 0;
            double lo = y[0], hi = y[0], loT = t[0], hiT = t[0], cand = y[0], candT = t[0];
            for (size_t k = 1; k < y.size(); ++k)
            {
                const double v = y[k];
                if (dir == 0)
                {
                    if (v < lo) { lo = v; loT = t[k]; }
                    if (v > hi) { hi = v; hiT = t[k]; }
                    if (hi - lo >= h)
                    {
                        if (hiT > loT) { turns.push_back ({ loT, lo }); dir = 1; cand = hi; candT = hiT; }
                        else           { turns.push_back ({ hiT, hi }); dir = -1; cand = lo; candT = loT; }
                    }
                }
                else if (dir == 1)
                {
                    if (v > cand) { cand = v; candT = t[k]; }
                    else if (cand - v >= h) { turns.push_back ({ candT, cand }); dir = -1; cand = v; candT = t[k]; }
                }
                else
                {
                    if (v < cand) { cand = v; candT = t[k]; }
                    else if (v - cand >= h) { turns.push_back ({ candT, cand }); dir = 1; cand = v; candT = t[k]; }
                }
            }
        }
        size_t bestStart = 0, bestLen = 0;
        for (size_t i = 0; i + 1 < turns.size();)
        {
            size_t j = i;
            while (j + 1 < turns.size())
            {
                const double dt = turns[j + 1].first - turns[j].first, swing = std::abs (turns[j + 1].second - turns[j].second);
                if (dt < 0.055 || dt > 0.25 || swing < vibratoMinSwing)
                    break;
                ++j;
            }
            if (j - i > bestLen)
            {
                bestLen = j - i;
                bestStart = i;
            }
            i = std::max (j, i + 1);
        }
        r.swings = bestLen;
        if (bestLen >= 1)
        {
            std::vector<double> swings, halves, mids;
            for (size_t k = bestStart; k < bestStart + bestLen; ++k)
            {
                swings.push_back (std::abs (turns[k + 1].second - turns[k].second));
                halves.push_back (turns[k + 1].first - turns[k].first);
                mids.push_back (0.5 * (turns[k + 1].second + turns[k].second));
            }
            r.depth = pitch::median (swings) * 50.0;
            r.rate = 0.5 / pitch::median (halves);
            r.from = turns[bestStart].first;
            r.to = turns[bestStart + bestLen].first;
            r.centre = pitch::median (mids);
        }
        return r;
    }

    // The pitch track, octave folding, departure, vibrato and tuning of one note (everything but the cross-note fold,
    // the purity and the label).
    void measure (Note& n, float envPeak, const Context& cx)
    {
        const double rate = cx.rate;
        n.seconds = (n.end - n.onset) / rate;
        n.isLong = n.seconds >= longSeconds;

        // levels
        double pk = 0.0, sum = 0.0;
        const int levelEnd = std::min (n.end, n.attack + (int) (0.3 * rate));
        for (const auto& c : cx.audio.channels)
        {
            for (int i = n.onset; i < n.end; ++i)
                pk = std::max (pk, (double) std::abs (c[(size_t) i]));
            for (int i = n.attack; i < levelEnd; ++i)
                sum += (double) c[(size_t) i] * c[(size_t) i];
        }
        n.peakDb = toDb (pk);
        n.levelDb = toDb (std::sqrt (sum / std::max (1, (levelEnd - n.attack) * cx.audio.numChannels())));

        // the track: 80 ms windows every 10 ms from 30 ms in, while the note is above 10 % of its peak
        // a very short note (under 0.2 s, e.g. a fast repeated B0) gets shorter windows (72 ms, the least that holds
        // two periods of 28 Hz) from 10 ms in, every 5 ms
        const bool tiny = n.seconds < tinySeconds;
        const int win = (int) std::lround ((tiny ? 0.072 : trackWindow) * cx.decRate);
        const int hop = std::max (1, (int) std::lround ((tiny ? 0.005 : trackHop) * cx.decRate));
        const int s0 = (int) ((n.onset + (tiny ? 0.01 : 0.03) * rate) / cx.decFactor);
        const int sEnd = std::min ((int) cx.dec.size(), n.end / cx.decFactor);
        std::vector<TrackPoint> raw;
        for (int s = s0; s + win <= sEnd; s += hop)
        {
            const double centre = (s + 0.5 * win) / cx.decRate;
            const auto f = (size_t) (centre / frameSeconds);
            if (f >= cx.env.size() || cx.env[f] < 0.1f * envPeak)
                continue;
            const auto e = pitch::yin (cx.dec.data() + s, win, cx.decRate, trackMinHz, trackMaxHz, true);
            if (e.hz > 0.0 && e.clarity >= 0.5)
                raw.push_back ({ centre, pitch::hzToMidi (e.hz), (float) e.clarity });
        }
        std::vector<TrackPoint> clear;
        for (const auto& p : raw)
            if (p.clarity >= clearTrack)
                clear.push_back (p);
        auto unclear = [&] (const std::string& why, double guess)
        {
            n.label = Label::unclear;
            n.excluded = true;
            n.reason = why;
            n.root = -1;
            n.guessRoot = guess > 0.0 ? (int) std::lround (guess) : -1;
            n.track = clear;
        };
        if (clear.size() < (tiny ? 3u : 4u))
        {
            std::vector<double> all;
            for (const auto& p : raw)
                all.push_back (p.note);
            unclear ("pitch can't be read (no steady pitch)", pitch::median (all));
            return;
        }

        // octave folding within the note: the reference is the median of the first 40 % of the points; if a
        // quarter of those read an octave lower, the reference was an octave-up reading of a weak fundamental
        const size_t nFirst = std::max<size_t> (1, clear.size() * 2 / 5);
        std::vector<double> first;
        for (size_t k = 0; k < nFirst; ++k)
            first.push_back (clear[k].note);
        double ref = pitch::median (first);
        const auto lower = std::count_if (first.begin(), first.end(), [&] (double p) { return std::abs (p - (ref - 12.0)) < 0.7; });
        if (lower >= std::max<long> (1, (long) nFirst / 4))
            ref -= 12.0;
        for (auto& p : clear)
            p.note = foldTo (p.note, ref);
        first.clear();
        for (size_t k = 0; k < nFirst; ++k)
            first.push_back (clear[k].note);
        // the note's own pitch before anything happens: its first 5 readings (~50 ms; 0.8.1: the first 40 % reached past
        // a fretless slide at 0.25 s, and 0.2 s caught one swing of a wide vibrato)
        std::vector<double> start;
        for (size_t k = 0; k < std::min<size_t> (5, nFirst); ++k)
            start.push_back (clear[k].note);
        const double base = pitch::median (start);

        // departure: after the first 20 %, the first point more than 40 cents off that stays off (80 % of the rest,
        // 2 points or more) and gets 70 cents or more away; dated back to where the bend began (8 c+ and growing)
        int dep = -1;
        for (size_t k = std::max<size_t> (1, clear.size() / 5); k + 1 < clear.size() && dep < 0; ++k)
        {
            if (std::abs (clear[k].note - base) <= departCents)
                continue;
            size_t off = 0;
            for (size_t j = k; j < clear.size(); ++j)
                off += std::abs (clear[j].note - base) > departCents;
            double far = 0.0;   // it must get 70 c away: a note sagging 40-60 c as it fades is still plain
            for (size_t j = k; j < clear.size(); ++j)
                far = std::max (far, std::abs (clear[j].note - base));
            if (off * 5 >= (clear.size() - k) * 4 && far >= departMinReach)
                dep = (int) k;
        }
        // 0.9.2 (the Boutique): not the pitch leaving the note, but finding it: (a) a scoop - the note starts already
        // gliding (its first readings spread 25 c+) less than a semitone and a half onto a pitch it then holds 0.3 s+;
        // (b) an intonation correction - it moves less than 70 c and holds there 0.3 s+. The note is that held pitch.
        if (dep >= 0)
        {
            std::vector<double> rest;
            for (size_t k = (size_t) dep; k < clear.size(); ++k)
                rest.push_back (clear[k].note - base);
            const double held = pitch::median (std::vector<double> (rest.begin() + (long) rest.size() / 2, rest.end()));
            double run = 0.0;
            for (size_t k = (size_t) dep, from = (size_t) dep; k < clear.size(); ++k)
            {
                if (std::abs (clear[k].note - base - held) > 0.3)
                {
                    from = k + 1;
                    continue;
                }
                if (from < clear.size())
                    run = std::max (run, clear[k].time - clear[from].time);
            }
            const auto [lo, hi] = std::minmax_element (start.begin(), start.end());
            const bool scoop = *hi - *lo >= 0.25 && std::abs (held) < 1.5;
            if (run >= 0.3 && (scoop || std::abs (held) < 0.7))
                dep = -1;
        }
        // 1.3.0 (the owner's voice): a wide vibrato is not the pitch leaving the note. A singer scoops into the note
        // or starts a little off it, then swings 0.5-1 semitone either way at ~5 Hz: the swings were "40 c off,
        // staying off" (a slide, a rise, or "readings disagree"). When a vibrato run of 6+ swings (3 cycles, 15 c+)
        // over the whole note starts by 0.5 s after the departure, lasts 45 % of what follows it (a singer's vibrato
        // pauses now and then), and swings around a
        // pitch within 1.5 semitones of the start, the note is a vibrato around that pitch (its centre): no departure.
        bool centred = false;
        double centre = 0.0;
        if (dep >= 0)
        {
            const auto v = findVibrato (clear, clear.size());
            const double depTime = clear[(size_t) dep].time, span = clear.back().time - depTime;
            if (v.swings >= 6 && v.depth >= vibratoMinDepth && v.from <= depTime + 0.5
                && v.to - std::max (v.from, depTime) >= 0.45 * span && std::abs (v.centre - base) < 1.5)
            {
                dep = -1;
                centred = true;
                centre = v.centre;
            }
        }
        const double onsetTime = n.onset / rate;
        std::vector<double> after;
        if (dep >= 0)
        {
            int j = dep;
            while (j - 1 >= 1 && std::abs (clear[(size_t) j - 1].note - base) >= 0.08
                   && std::abs (clear[(size_t) j - 1].note - base) < std::abs (clear[(size_t) j].note - base))
                --j;
            n.departure = clear[(size_t) j].time - onsetTime;
            for (size_t k = (size_t) dep; k < clear.size(); ++k)
                after.push_back (clear[k].note - base);
        }

        // the note's pitch from the track: the first 0.6 s, before any departure
        std::vector<double> settled;
        for (size_t k = 0; k < clear.size(); ++k)
        {
            if (dep >= 0 && (int) k >= dep)
                break;
            if (clear[k].time - onsetTime <= longSeconds)
                settled.push_back (clear[k].note);
        }
        n.trackNote = centred ? centre : pitch::median (settled.empty() ? first : settled);

        // vibrato: the longest vibrato-like run of the track before any departure (findVibrato). A player's vibrato
        // may start late in a long note or only bend upwards from it: only the run counts.
        {
            const auto v = findVibrato (clear, dep < 0 ? clear.size() : (size_t) dep);
            n.vibratoSwings = (int) v.swings;
            if (v.swings >= 1)
            {
                n.vibratoDepth = v.depth;
                n.vibratoRate = v.rate;
            }
        }

        // a slide: a new pitch held 150 ms or more (within 30 cents, after the glide) 70 cents or more away; anything
        // else that leaves is a rise (upwards) or a fall (downwards): departureCents
        if (dep >= 0)
        {
            const double med = pitch::median (after);
            double top = 0.0;
            for (double v : after)
                top = std::max (top, v);
            // 0.8.1: the new pitch is judged after the glide: the longest run of points within 30 c of the last
            // half's median (a fretless slide up a whole tone glides for ~150 ms, holds 0.4-1 s, then drifts as it dies)
            const double newPitch = pitch::median (std::vector<double> (after.begin() + (long) after.size() / 2, after.end()));
            double heldFor = 0.0;
            for (size_t k = (size_t) dep, runFrom = (size_t) dep; k < clear.size(); ++k)
            {
                if (std::abs (clear[k].note - base - newPitch) > 0.3)
                {
                    runFrom = k + 1;
                    continue;
                }
                if (runFrom < clear.size())
                    heldFor = std::max (heldFor, clear[k].time - clear[runFrom].time);
            }
            if (heldFor >= 0.15 && std::abs (newPitch) >= 0.7)
                n.slideTo = (int) std::lround (base + newPitch);
            n.departureCents = (med > 0.0 ? std::max (med, top) : med) * 100.0;
            n.departureAtRelease = n.isLong && n.departure >= longSeconds;   // heard as a held note, then let go
        }

        // the tuning: full rate, the first 0.6 s before any departure, searched around the track's pitch and
        // folded to it; it must agree with the track within half a semitone. A very short note that YIN's 60 ms
        // windows can't read three times is tuned by its track if that agrees with itself (within 30 c).
        const double trackHz = pitch::midiToHz (n.trackNote);
        const int from = std::max (0, n.attack - (int) (0.002 * rate));
        int to = std::min (n.end, from + (int) (longSeconds * rate));
        if (n.departure >= 0.0)
            to = std::min (to, n.onset + (int) (n.departure * rate));
        const double reading = pitch::medianNoteOrShort (cx.mono.data(), from, to, rate, std::max (25.0, trackHz / 2.5),
                                                         std::max (60.0, trackHz * 1.5));
        double folded = reading > 0.0 ? foldTo (reading, n.trackNote) : 0.0;
        if (reading <= 0.0 && tiny)
        {
            double lo = 1.0e9, hi = -1.0e9;
            for (double v : settled)
            {
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
            if (settled.size() >= 3 && hi - lo <= 0.3)
                folded = n.trackNote;
        }
        if (centred)
        {
            // a centred vibrato: read over the whole note (its swings average out); the track's centre if the
            // reading strays (a wide vibrato's 100 ms windows can each catch a different part of a swing)
            const double whole = pitch::medianNoteOrShort (cx.mono.data(), from, n.end, rate, std::max (25.0, trackHz / 2.5),
                                                           std::max (60.0, trackHz * 1.5));
            const double f = whole > 0.0 ? foldTo (whole, n.trackNote) : 0.0;
            folded = f > 0.0 && std::abs (f - n.trackNote) < 0.25 ? f : n.trackNote;
        }
        if (folded <= 0.0 || std::abs (folded - n.trackNote) >= 0.5)
        {
            unclear (reading > 0.0 ? "pitch can't be read (readings disagree)" : "pitch can't be read (harmonics too strong?)",
                     n.trackNote);
            return;
        }
        n.tunedNote = folded;
        n.measuredNote = folded;
        n.root = (int) std::lround (folded);
        n.cents = (float) ((folded - n.root) * 100.0);
        if (n.slideTo >= 0)
            n.slideTo += n.root - (int) std::lround (base);
        n.track = clear;
    }

    void shiftOctave (Note& n, int octaves)
    {
        const double s = 12.0 * octaves;
        n.trackNote += s;
        n.tunedNote += s;
        if (n.measuredNote > 0.0)
            n.measuredNote += s;
        n.root += 12 * octaves;
        if (n.slideTo >= 0)
            n.slideTo += 12 * octaves;
        for (auto& p : n.track)
            p.note += s;
    }
}

const char* labelName (Label l)
{
    switch (l)
    {
        case Label::plain:    return "plain";
        case Label::vibrato:  return "vibrato";
        case Label::slide:    return "slide";
        case Label::rise:     return "rise";
        case Label::fall:     return "fall";
        case Label::harmonic: return "harmonic";
        case Label::chord:    return "chord";
        case Label::unclear:  return "unclear";
    }
    return "unclear";
}

bool labelFromName (const std::string& s, Label& out)
{
    for (auto l : allLabels)
        if (s == labelName (l))
        {
            out = l;
            return true;
        }
    return false;
}

std::vector<float> envelope (const std::vector<float>& x, double rate)
{
    const int fr = std::max (1, (int) (frameSeconds * rate));
    const int frames = (int) x.size() / fr;
    std::vector<float> env ((size_t) std::max (0, frames));
    for (int f = 0; f < frames; ++f)
    {
        double s = 0.0;
        for (int i = f * fr; i < (f + 1) * fr; ++i)
            s += (double) x[(size_t) i] * x[(size_t) i];
        env[(size_t) f] = (float) std::sqrt (s / fr);
    }
    return env;
}

std::vector<Note> findNotes (const std::vector<float>& x, double rate)
{
    std::vector<Note> notes;
    const int fr = std::max (1, (int) (frameSeconds * rate));
    const auto env = envelope (x, rate);
    const int frames = (int) env.size();
    if (frames < 8)
        return notes;
    const float pk = *std::max_element (env.begin(), env.end());
    if (pk <= 1.0e-6f)
        return notes;
    const int minGap = std::max (2, (int) (0.08 / frameSeconds));
    std::vector<int> onsets;
    for (int i = 5; i < frames; ++i)
    {
        // 2x the loudest of the frames 15-25 ms before, above -36 dB of the file's peak
        const float before = std::max ({ env[(size_t) i - 5], env[(size_t) i - 4], env[(size_t) i - 3] }) + 1.0e-9f;
        if (env[(size_t) i] > std::max (pk * 0.0158f, absoluteFloor) && env[(size_t) i] / before >= 2.0f
            && (onsets.empty() || i - onsets.back() >= minGap))
        {
            int j = i;   // back to the start of the rise
            while (j > 0 && env[(size_t) j - 1] < env[(size_t) j] && env[(size_t) j - 1] > env[(size_t) i] * 0.15f)
                --j;
            onsets.push_back (j);
        }
    }
    // a file that starts already loud: the first note starts at 0
    // (1.8.0: loud within its first 20 ms: a strum at the very start rose over frames 0-2 and was missed)
    if ((onsets.empty() || onsets.front() > 4)
        && *std::max_element (env.begin(), env.begin() + 4) > std::max (pk * 0.1f, absoluteFloor))
        onsets.insert (onsets.begin(), 0);

    for (size_t k = 0; k < onsets.size(); ++k)
    {
        const int s = onsets[k], next = k + 1 < onsets.size() ? onsets[k + 1] : frames;
        float envPeak = 0.0f;
        int peakFrame = s;
        for (int f = s; f < std::min (next, s + 20); ++f)
            if (env[(size_t) f] > envPeak)
            {
                envPeak = env[(size_t) f];
                peakFrame = f;
            }
        int e = peakFrame;   // 40 dB under its own peak (searched from the peak: a quiet finger noise can start the rise)
        while (e < next && (env[(size_t) e] > envPeak * 0.01f || e < s + 4))
            ++e;
        Note n;
        n.onset = s * fr;
        const int from = std::max (0, (s - 4) * fr), to = std::min ((int) x.size(), std::min (next, s + 20) * fr);
        float peak = 0.0f;
        for (int i = from; i < to; ++i)
            peak = std::max (peak, std::abs (x[(size_t) i]));
        n.attack = from;
        for (int i = from; i < to; ++i)
            if (std::abs (x[(size_t) i]) >= peak * 0.0316f)   // -30 dB of its own peak
            {
                n.attack = i;
                break;
            }
        n.attack = std::max (n.attack, n.onset);
        n.end = std::min ((int) x.size(), std::max (n.onset + 4 * fr, e * fr));
        if (k + 1 < onsets.size())
            n.end = std::min (n.end, onsets[k + 1] * fr);
        if (n.end - n.onset > fr)
            notes.push_back (n);
    }
    return notes;
}

Analysis analyse (const Audio& audio, const std::function<bool (float)>& progress, const LabelOptions& options)
{
    Analysis a;
    a.rate = audio.rate;
    a.channels = audio.numChannels();
    a.bits = audio.bits;
    a.frames = audio.frames();
    if (audio.frames() == 0 || audio.rate <= 0.0)
        return a;
    const auto mono = audio.mono();
    const auto env = envelope (mono, audio.rate);
    const int factor = std::max (1, (int) std::lround (audio.rate / trackRate));
    const auto dec = decimate (mono, factor);
    const Context cx { mono, env, dec, audio.rate, audio.rate / factor, factor, audio };

    a.notes = findNotes (mono, audio.rate);
    for (size_t k = 0; k < a.notes.size(); ++k)
    {
        auto& n = a.notes[k];
        const int f0 = (int) (n.onset / audio.rate / frameSeconds);
        const int f1 = k + 1 < a.notes.size() ? (int) (a.notes[k + 1].onset / audio.rate / frameSeconds) : (int) env.size();
        float envPeak = 0.0f;
        for (int f = f0; f < std::min ({ f1, f0 + 20, (int) env.size() }); ++f)
            envPeak = std::max (envPeak, env[(size_t) f]);
        measure (n, envPeak, cx);
        if (progress && ! progress ((float) (k + 1) / (float) a.notes.size() * 0.95f))
        {
            a.cancelled = true;
            return a;
        }
    }

    // octave folding across notes: a note read an octave above most of its neighbours (up to 3 on each side) that
    // read its pitch an octave down is a weak fundamental under a strong 2nd harmonic
    std::vector<double> pitches;
    for (const auto& n : a.notes)
        pitches.push_back (n.label == Label::unclear && n.root < 0 ? 0.0 : n.trackNote);
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        if (a.notes[i].root < 0)
            continue;
        int same = 0, below = 0;
        for (size_t j = (size_t) std::max (0, (int) i - 3); j < std::min (a.notes.size(), i + 4); ++j)
        {
            if (j == i || a.notes[j].root < 0)
                continue;
            same += std::abs (pitches[j] - pitches[i]) < 0.6;
            below += std::abs (pitches[j] - (pitches[i] - 12.0)) < 0.6;
        }
        if (below >= 2 && below > same)
            shiftOctave (a.notes[i], -1);
    }

    for (auto& n : a.notes)
        n.endClick = findEndClick (mono, n, audio.rate);

    // chords (double stops): checked on every note, also those whose pitch couldn't be read
    for (auto& n : a.notes)
    {
        int lo = -1, hi = -1;
        float c = 0.0f, cu = 0.0f;
        if (detectChord (mono, n, audio.rate, lo, hi, c, nullptr, &cu))
        {
            // 0.9.2: a chord zone can only be retuned as a whole: centred between its two notes' errors (a fretless
            // double stop's notes are often 20-40 c apart in tuning), each note's own cents kept in chordCents
            n.chordNotes = { lo, hi };
            n.chordCents = { c, cu };
            n.root = lo;
            n.cents = 0.5f * (c + cu);
            n.tunedNote = lo + n.cents / 100.0;
            n.trackNote = n.tunedNote;
            n.guessRoot = -1;
            n.excluded = false;
            n.reason.clear();
            n.label = Label::chord;
            n.slideTo = -1;
            n.departure = -1.0;
            n.vibratoSwings = 0;
            n.track.clear();   // it traced the series below both notes, not either note
        }
    }

    // 0.9.2: a ringing chord is not re-plucked by its own beating. Two notes a third or fourth apart swell and fade
    // as they beat (the Boutique / 5 Flats G2+A#2: a 51 ms common period, longer than the onset rule's 15-25 ms look-
    // back), and each swell read as a new note. A note that starts while a chord still sounds (it had not decayed
    // 40 dB) with a level jump under 10 dB (a fresh pluck from near-silence: 30-60 dB; the beats: 5-7 dB), whose peak
    // stays within 3 dB of the 400-50 ms before (a re-plucked chord rises 9-10 dB over it), and reads as
    // the same chord, an unclear fragment, or one of the chord's notes (any octave) is part of the chord.
    {
        const int fr = std::max (1, (int) (frameSeconds * audio.rate));
        auto jumpDb = [&] (const Note& n)
        {
            const int f = n.onset / fr;
            float peak = 0.0f, before = 0.0f;
            for (int g = f; g < std::min (f + 4, (int) env.size()); ++g)
                peak = std::max (peak, env[(size_t) g]);
            for (int g = std::max (0, f - 5); g <= f - 3; ++g)
                before = std::max (before, env[(size_t) g]);
            return 20.0 * std::log10 ((peak + 1.0e-9) / (before + 1.0e-9));
        };
        // a beat never rises above what was already sounding; a re-pluck does (the Boutique's G#3+D#4 at 209.4 s and the
        // 5 Flats' E2 under E2+A2: 9-10 dB): the next 100 ms' peak vs 400-50 ms before (not nearer: a re-pluck's rise
        // can start 45 ms before the onset found)
        auto risesDb = [&] (const Note& n)
        {
            const int f = n.onset / fr;
            float peak = 0.0f, before = 0.0f;
            for (int g = f; g < std::min (f + 20, (int) env.size()); ++g)
                peak = std::max (peak, env[(size_t) g]);
            for (int g = std::max (0, f - 80); g < f - 10; ++g)
                before = std::max (before, env[(size_t) g]);
            return 20.0 * std::log10 ((peak + 1.0e-9) / (before + 1.0e-9));
        };
        for (size_t i = 0; i + 1 < a.notes.size(); ++i)
        {
            auto& c = a.notes[i];
            if (c.label != Label::chord)
                continue;
            while (i + 1 < a.notes.size())
            {
                const auto& next = a.notes[i + 1];
                const bool cutShort = c.end >= next.onset;   // the chord was still sounding
                const int pitch = next.root >= 0 ? next.root : next.guessRoot;
                const bool same = next.chordNotes == c.chordNotes || next.label == Label::unclear || pitch < 0
                               || std::any_of (c.chordNotes.begin(), c.chordNotes.end(), [&] (int m) { return (pitch - m) % 12 == 0; });
                if (! (cutShort && same && jumpDb (next) < 10.0 && risesDb (next) <= 3.0))
                    break;
                c.end = next.end;
                a.notes.erase (a.notes.begin() + (long) i + 1);
            }
            c.seconds = (c.end - c.onset) / audio.rate;
            c.isLong = c.seconds >= longSeconds;
            c.endClick = findEndClick (mono, c, audio.rate);
        }
    }

    // 0.8.1: a note far quieter than the recording's typical note (18 dB under the median level) is a ghost (string
    // noise, a sympathetic ring): left out, it would be raised to full loudness in the zone file
    {
        std::vector<double> levels;
        for (const auto& n : a.notes)
            levels.push_back (n.levelDb);
        const double typical = pitch::median (levels);
        for (auto& n : a.notes)
            if (n.levelDb < typical - quietDb && ! n.excluded)
            {
                n.excluded = true;
                n.reason = "too quiet (" + std::to_string ((int) std::lround (typical - n.levelDb)) + " dB under the others)";
            }
    }

    // purity and the attack's low thump, then the labels
    for (auto& n : a.notes)
    {
        if (n.root < 0 || n.label == Label::chord)
            continue;
        const double f0 = pitch::midiToHz (n.tunedNote);
        n.purity = purityOf (mono, n.attack + (int) (0.03 * audio.rate), std::min (n.end, n.attack + (int) (0.3 * audio.rate)),
                             audio.rate, f0);
        n.attackLowDb = attackLowDb (mono, n.attack, std::min (n.end, n.attack + (int) (0.05 * audio.rate)), audio.rate, f0);
    }
    applyLabels (a, options);
    if (progress)
        progress (1.0f);
    return a;
}

Analysis joinPhrases (const Audio& audio, const Analysis& base, const JoinOptions& options)
{
    if (base.notes.size() < 2 || audio.frames() == 0 || audio.rate <= 0.0)
        return base;
    const auto mono = audio.mono();
    const auto env = envelope (mono, audio.rate);
    const int factor = std::max (1, (int) std::lround (audio.rate / trackRate));
    const auto dec = decimate (mono, factor);
    const Context cx { mono, env, dec, audio.rate, audio.rate / factor, factor, audio };
    const int fr = std::max (1, (int) (frameSeconds * audio.rate));
    const int frames = (int) env.size();
    const int silenceFrames = std::max (1, (int) std::lround (options.minSilenceSeconds / frameSeconds));
    const float under = std::pow (10.0f, -(float) options.silenceDb / 20.0f);
    // 1.15.0: the noise (and a little over it) is quiet too
    const float noiseQuiet = options.noiseCeilingDb > noiseActiveDb
                                 ? (float) std::pow (10.0, (options.noiseCeilingDb + options.noiseMarginDb) / 20.0) : 0.0f;
    auto frameOf = [&] (int sample) { return std::clamp (sample / fr, 0, std::max (0, frames - 1)); };
    auto joinable = [&] (const Note& n)
    {
        return ! n.processed && ! (options.keepChordsApart && (n.label == Label::chord || ! n.chordNotes.empty()));
    };
    // 1.13.0: sound and silence. Each 5 ms is SOUND when it is less than silenceDb under the loudest 5 ms within 0.5 s
    // either side (the phrase's own level, wherever it is in the recording), else quiet. Sound separated by quiet shorter
    // than minSilenceSeconds is one stretch; a note belongs to the stretch its loudest 5 ms is in (a breath or a click,
    // itself quiet next to the phrases, belongs to none: never joined).
    const int reach = std::max (1, (int) std::lround (0.5 / frameSeconds));
    std::vector<int> stretch ((size_t) frames, -1);
    {
        std::vector<float> around ((size_t) frames, 0.0f);
        std::deque<int> q;   // a sliding maximum over [f - reach, f + reach]
        for (int f = 0, r = 0; f < frames; ++f)
        {
            for (; r < frames && r <= f + reach; ++r)
            {
                while (! q.empty() && env[(size_t) q.back()] <= env[(size_t) r])
                    q.pop_back();
                q.push_back (r);
            }
            while (q.front() < f - reach)
                q.pop_front();
            around[(size_t) f] = env[(size_t) q.front()];
        }
        int id = -1, quiet = silenceFrames;   // (the first sound starts a stretch)
        for (int f = 0; f < frames; ++f)
        {
            const bool sound = env[(size_t) f] >= around[(size_t) f] * under && env[(size_t) f] > absoluteFloor
                               && env[(size_t) f] > noiseQuiet;
            if (! sound)
            {
                ++quiet;
                continue;
            }
            if (quiet >= silenceFrames)
                ++id;
            quiet = 0;
            stretch[(size_t) f] = id;
        }
    }
    std::vector<int> ids;
    std::vector<float> peaks;
    for (const auto& n : base.notes)
    {
        float pk = -1.0f;
        int at = frameOf (n.onset);
        for (int f = frameOf (n.onset); f <= frameOf (n.end); ++f)
            if (env[(size_t) f] > pk)
            {
                pk = env[(size_t) f];
                at = f;
            }
        ids.push_back (joinable (n) ? stretch[(size_t) at] : -1);
        peaks.push_back (pk);
    }
    // a stretch's weak edges (a lip or tongue noise before the first syllable 20 dB+ under the stretch's loudest, an
    // exhale or a click after the last 15 dB+ under it) are not part of the sample: it starts at the real attack
    for (size_t k = 0; k < ids.size();)
    {
        size_t e = k;
        while (e + 1 < ids.size() && ids[e + 1] == ids[k])
            ++e;
        if (ids[k] >= 0 && e > k)
        {
            float top = 0.0f;
            for (size_t m = k; m <= e; ++m)
                top = std::max (top, peaks[m]);
            size_t from = k, to = e;
            while (from < to && peaks[from] < top * 0.1f && base.notes[from].root < 0)   // before: 20 dB, no pitch (a soft
                ids[from++] = -1;                                                           //   sung first syllable stays in)
            while (to > from && peaks[to] < top * 0.178f)       // after: 15 dB (an exhale stays out)
                ids[to--] = -1;
        }
        k = e + 1;
    }

    Analysis a = base;
    a.notes.clear();
    size_t i = 0;
    while (i < base.notes.size())
    {
        size_t last = i;
        if (ids[i] >= 0)
            while (last + 1 < base.notes.size() && ids[last + 1] == ids[i])
                ++last;
        if (last == i)
        {
            a.notes.push_back (base.notes[i]);
            ++i;
            continue;
        }
        // the phrase: one note from the first one's onset to the last one's end, measured again
        Note n;
        n.onset = base.notes[i].onset;
        n.attack = base.notes[i].attack;
        n.end = base.notes[last].end;
        // 1.13.1 (the owner: "Rec 4" D3 and B3 "have a bit of silence before their attack": 70 / 115 ms of a lip noise
        // that, cut together with the attack's first frames, wasn't weak enough to trim as a note): the sample starts
        // where its sound first comes within 20 dB of its loudest, backed up only to the start of that rise (as
        // findNotes: while the frame before is lower but over 15 % of it), never into the quiet before
        {
            float top = 0.0f;
            for (int f = frameOf (n.onset); f <= frameOf (n.end); ++f)
                top = std::max (top, env[(size_t) f]);
            int f = frameOf (n.onset);
            while (f < frameOf (n.end) && env[(size_t) f] < top * 0.1f)
                ++f;
            int j = f;
            while (j > frameOf (n.onset) && env[(size_t) j - 1] < env[(size_t) j] && env[(size_t) j - 1] > env[(size_t) f] * 0.15f)
                --j;
            // but never after its first note with a readable pitch: a softly sung first syllable is the phrase's start
            // (the owner's "ma" C5 phrase, its first "ma" 20 dB+ under the rest); the noises before a "T" have no pitch
            for (size_t k = i; k <= last; ++k)
                if (base.notes[k].root >= 0)
                {
                    j = std::min (j, frameOf (base.notes[k].onset));
                    break;
                }
            if (j * fr > n.onset)
            {
                n.onset = j * fr;
                // the attack: the first sample at -30 dB of the next 100 ms' peak (as findNotes)
                const int to = std::min (n.end, n.onset + 20 * fr);
                float pk = 0.0f;
                for (int k = n.onset; k < to; ++k)
                    pk = std::max (pk, std::abs (mono[(size_t) k]));
                n.attack = n.onset;
                for (int k = n.onset; k < to; ++k)
                    if (std::abs (mono[(size_t) k]) >= pk * 0.0316f)
                    {
                        n.attack = k;
                        break;
                    }
            }
        }
        const int f0 = frameOf (n.onset);
        float envPeak = 0.0f;
        for (int f = f0; f < std::min (f0 + 20, frames); ++f)
            envPeak = std::max (envPeak, env[(size_t) f]);
        measure (n, envPeak, cx);
        n.endClick = findEndClick (mono, n, audio.rate);
        if (n.root >= 0)
        {
            const double hz = pitch::midiToHz (n.tunedNote);
            n.purity = purityOf (mono, n.attack + (int) (0.03 * audio.rate), std::min (n.end, n.attack + (int) (0.3 * audio.rate)), audio.rate, hz);
            n.attackLowDb = attackLowDb (mono, n.attack, std::min (n.end, n.attack + (int) (0.05 * audio.rate)), audio.rate, hz);
        }
        a.notes.push_back (n);
        i = last + 1;
    }
    return a;
}

NoiseFloor measureNoise (const Audio& audio)
{
    NoiseFloor nf;
    if (audio.frames() == 0 || audio.rate <= 0.0)
        return nf;
    const auto env = envelope (audio.mono(), audio.rate);
    const int frames = (int) env.size(), win = std::max (1, (int) std::lround (0.4 / frameSeconds));
    auto toDb = [] (double v) { return 20.0 * std::log10 (v + 1.0e-9); };
    auto stats = [&] (int from, double& median, double& p90)
    {
        std::vector<float> v (env.begin() + from, env.begin() + std::min (frames, from + win));
        if (v.empty())
        {
            median = p90 = -120.0;
            return;
        }
        std::sort (v.begin(), v.end());
        median = toDb (v[v.size() / 2]);
        p90 = toDb (v[std::min (v.size() - 1, v.size() * 9 / 10)]);
    };
    double med = 0.0, p90 = 0.0;
    stats (0, med, p90);
    // the quietest 0.4 s (stepping 0.1 s): where the start isn't quiet
    double bestMed = med, bestP90 = p90;
    int best = 0;
    for (int from = 0; from + win <= frames; from += std::max (1, win / 4))
    {
        double m = 0.0, q = 0.0;
        stats (from, m, q);
        if (q < bestP90)
        {
            bestP90 = q;
            bestMed = m;
            best = from;
        }
    }
    if (p90 <= bestP90 + 6.0)
    {
        nf.levelDb = med;
        nf.ceilingDb = p90;
        nf.fromSeconds = 0.0;
        nf.toSeconds = std::min (frames, win) * frameSeconds;
    }
    else
    {
        nf.levelDb = bestMed;
        nf.ceilingDb = bestP90;
        nf.fromStart = false;
        nf.fromSeconds = best * frameSeconds;
        nf.toSeconds = std::min (frames, best + win) * frameSeconds;
    }
    return nf;
}

Analysis drumAnalysis (const Audio& audio, const Analysis& base, NoiseFloor* noiseOut)
{
    for (const auto& n : base.notes)
        if (n.processed)
            return base;   // a zone file: its zones are the takes
    Analysis a = base;
    a.notes.clear();
    if (audio.frames() == 0 || audio.rate <= 0.0)
        return a;
    const auto noise = measureNoise (audio);
    if (noiseOut != nullptr)
        *noiseOut = noise;
    const auto mono = audio.mono();
    const auto env = envelope (mono, audio.rate);
    const int factor = std::max (1, (int) std::lround (audio.rate / trackRate));
    const auto dec = decimate (mono, factor);
    const Context cx { mono, env, dec, audio.rate, audio.rate / factor, factor, audio };
    const int fr = std::max (1, (int) (frameSeconds * audio.rate));
    const int frames = (int) env.size();
    const float ceiling = (float) std::pow (10.0, noise.ceilingDb / 20.0);
    // a hit opens 10 dB over the noise's ceiling (and, as findNotes, over -36 dB of the file's peak and -70 dBFS); it
    // ends 3 dB over the ceiling - or, as findNotes, 40 dB under its own peak (a clean recording has no noise to fall into)
    const float filePeak = env.empty() ? 0.0f : *std::max_element (env.begin(), env.end());
    const float open = std::max ({ ceiling * 3.162f, absoluteFloor, filePeak * 0.0158f }), back = ceiling * 1.413f;
    const int quietFrames = 6, minFrames = 6;   // 30 ms back in the noise ends a hit; hits under 30 ms are dropped

    struct Hit { int from, to; };
    std::vector<Hit> hits;
    int start = -1, quiet = 0;
    float hitPeak = 0.0f;
    auto beginAt = [&] (int f)
    {
        int j = f;
        while (j > 0 && f - j < 4 && env[(size_t) j - 1] < env[(size_t) j] && env[(size_t) j - 1] > back)
            --j;
        return j;
    };
    for (int f = 0; f < frames; ++f)
    {
        const float v = env[(size_t) f];
        if (start < 0)
        {
            if (v >= open)
            {
                start = beginAt (f);
                quiet = 0;
                hitPeak = v;
            }
            continue;
        }
        hitPeak = std::max (hitPeak, v);
        // a new hit on top of a ringing one: as findNotes, 2x the 15-25 ms before it (a roll's hits)
        // (only 25 ms+ into the hit: before that, "15-25 ms before" is still the noise ahead of it - it re-started itself)
        if (f - start >= 5 && v >= open && v >= 2.0f * std::max ({ env[(size_t) f - 5], env[(size_t) f - 4], env[(size_t) f - 3] }))
        {
            const int j = beginAt (f);
            if (j - start >= minFrames)   // (else the part before is this hit's own slow attack: one hit)
            {
                hits.push_back ({ start, j });
                start = j;
                quiet = 0;
                hitPeak = v;
                continue;
            }
        }
        quiet = v < std::max (back, hitPeak * 0.01f) ? quiet + 1 : 0;
        if (quiet >= quietFrames)
        {
            const int to = f - quietFrames + 1;
            if (to - start >= minFrames)
                hits.push_back ({ start, to });
            start = -1;
        }
    }
    if (start >= 0 && frames - start >= minFrames)
        hits.push_back ({ start, frames });

    for (const auto& h : hits)
    {
        Note n;
        n.onset = h.from * fr;
        n.end = std::min ((int) mono.size(), h.to * fr);
        float pk = 0.0f, envPeak = 0.0f;
        const int to = std::min (n.end, n.onset + 20 * fr);
        for (int k = n.onset; k < to; ++k)
            pk = std::max (pk, std::abs (mono[(size_t) k]));
        n.attack = n.onset;
        for (int k = n.onset; k < to; ++k)
            if (std::abs (mono[(size_t) k]) >= pk * 0.0316f)   // -30 dB of its peak (as findNotes)
            {
                n.attack = k;
                break;
            }
        for (int f = h.from; f < std::min (h.to, h.from + 20); ++f)
            envPeak = std::max (envPeak, env[(size_t) f]);
        measure (n, envPeak, cx);
        n.endClick = findEndClick (mono, n, audio.rate);
        if (n.root >= 0)
        {
            const double hz = pitch::midiToHz (n.tunedNote);
            n.purity = purityOf (mono, n.attack + (int) (0.03 * audio.rate), std::min (n.end, n.attack + (int) (0.3 * audio.rate)), audio.rate, hz);
            n.attackLowDb = attackLowDb (mono, n.attack, std::min (n.end, n.attack + (int) (0.05 * audio.rate)), audio.rate, hz);
        }
        a.notes.push_back (n);
    }
    return a;
}

double steadyNoiseCeilingDb (const NoiseFloor& noise)
{
    return std::min (noise.ceilingDb, noise.levelDb + 8.0);
}

Analysis cleanAgainstNoise (const Audio& audio, const Analysis& base, const NoiseFloor& noise)
{
    const double ceilingDb = steadyNoiseCeilingDb (noise);
    if (ceilingDb <= noiseActiveDb || audio.frames() == 0 || audio.rate <= 0.0)
        return base;
    const auto mono = audio.mono();
    const auto env = envelope (mono, audio.rate);
    const int frames = (int) env.size();
    if (frames == 0)
        return base;
    const int factor = std::max (1, (int) std::lround (audio.rate / trackRate));
    const auto dec = decimate (mono, factor);
    const Context cx { mono, env, dec, audio.rate, audio.rate / factor, factor, audio };
    const int fr = std::max (1, (int) (frameSeconds * audio.rate));
    const float ceiling = (float) std::pow (10.0, ceilingDb / 20.0);
    const float heard = ceiling * 3.162f, leaves = ceiling * 1.413f;   // 10 dB and 3 dB over the noise's ceiling
    const int quietFrames = 6;                                          // 30 ms back in the noise ends a note
    auto frameOf = [&] (int sample) { return std::clamp (sample / fr, 0, frames - 1); };
    Analysis a = base;
    for (auto& n : a.notes)
    {
        if (n.processed)
            continue;
        int peakAt = frameOf (n.onset);
        float peak = 0.0f;
        for (int f = frameOf (n.onset); f <= frameOf (std::max (n.onset, n.end - 1)); ++f)
            if (env[(size_t) f] > peak)
            {
                peak = env[(size_t) f];
                peakAt = f;
            }
        if (peak < heard)   // (also one already left out as unreadable: the log says why)
        {
            n.excluded = true;
            n.reason = "no louder than the background noise";
            continue;
        }
        if (n.excluded)
            continue;
        // its start: where the sound leaves the noise (not traced back into it)
        int from = frameOf (n.onset);
        while (from < peakAt && env[(size_t) from] < leaves)
            ++from;
        // its end: 30 ms back in the noise (the 40 dB under its peak that ends a note is never reached in a noisy room)
        int to = frameOf (std::max (n.onset, n.end - 1)) + 1, quiet = 0;
        for (int f = peakAt; f < to; ++f)
        {
            quiet = env[(size_t) f] < leaves ? quiet + 1 : 0;
            if (quiet >= quietFrames)
            {
                to = f - quietFrames + 1;
                break;
            }
        }
        const int onset = std::max (n.onset, from * fr), end = std::min (n.end, to * fr);
        if (onset == n.onset && end == n.end)
            continue;
        if (end == n.end)
        {   // only its start: the measurement stands (the attack, where the zone starts, is past the noise already)
            if (n.departure >= 0.0)   // (seconds from the onset)
                n.departure = std::max (0.0, n.departure - (onset - n.onset) / audio.rate);
            n.onset = onset;
            n.attack = std::max (n.attack, onset);
            n.seconds = (n.end - n.onset) / audio.rate;
            n.isLong = n.seconds >= longSeconds;
            continue;
        }
        if (n.label == Label::chord || n.chord.valid() || ! n.chordNotes.empty())
        {   // a chord (chordAnalysis) or a double stop keeps its reading: only its edges move
            n.onset = onset;
            n.end = end;
            n.attack = std::clamp (n.attack, n.onset, n.end);
            n.seconds = (n.end - n.onset) / audio.rate;
            n.isLong = n.seconds >= longSeconds;
            continue;
        }
        Note m;   // measured again over its new edges
        m.onset = onset;
        m.end = end;
        m.attack = std::clamp (n.attack, onset, end);
        float envPeak = 0.0f;
        for (int f = frameOf (m.onset); f < std::min (frameOf (m.onset) + 20, frames); ++f)
            envPeak = std::max (envPeak, env[(size_t) f]);
        measure (m, envPeak, cx);
        m.endClick = findEndClick (mono, m, audio.rate);
        if (m.root >= 0)
        {
            const double hz = pitch::midiToHz (m.tunedNote);
            m.purity = purityOf (mono, m.attack + (int) (0.03 * audio.rate), std::min (m.end, m.attack + (int) (0.3 * audio.rate)), audio.rate, hz);
            m.attackLowDb = attackLowDb (mono, m.attack, std::min (m.end, m.attack + (int) (0.05 * audio.rate)), audio.rate, hz);
        }
        n = m;
    }
    return a;
}

namespace
{
    // 2.1.0 (LabelOptions::departByCentre): does the note really leave the pitch it holds? Its centre = the median of
    // its track after its first 20 %; it leaves if a point there is 70 c+ from the centre and 80 % of the points from
    // it on (4 or more: 40 ms) stay 40 c+ off on the same side, or if it held another pitch 150 ms+ before its measured
    // departure (100 ms+: a slide from a held note to the centre). Too few points to tell: as measured (true).
    // What departByCentre finds: `leaves` false = the note holds its centre; `heldStart` = a slide from a held pitch
    // (the measured departure stands); else `at` (seconds from the onset) and `cents` (signed, from the centre) of where
    // the pitch leaves the centre for good.
    struct CentreCheck { bool leaves = true, heldStart = false; double at = -1.0, cents = 0.0; };

    CentreCheck checkAgainstCentre (const Note& n, double rate)
    {
        CentreCheck r;
        const double from = n.onset / rate + 0.2 * n.seconds;
        std::vector<const TrackPoint*> held;
        for (const auto& p : n.track)
            if (p.time >= from)
                held.push_back (&p);
        if (held.size() < 8)
        {
            r.heldStart = true;   // too few readings to tell: as measured
            return r;
        }
        std::vector<double> notes;
        for (const auto* p : held)
            notes.push_back (p->note);
        const double centre = pitch::median (notes);
        // a slide FROM a held pitch: before the measured departure the note held one pitch (within 25 c) for 100 ms+,
        // away from the centre (where it went). A scoop never holds still: it is gliding up to the note.
        if (n.departure >= 0.0)
        {
            const double leaves = n.onset / rate + n.departure;
            std::vector<const TrackPoint*> before;
            for (const auto& p : n.track)
                if (p.time < leaves)
                    before.push_back (&p);
            for (size_t i = 0; i < before.size(); ++i)
                for (size_t k = i + 1; k < before.size(); ++k)
                {
                    double lo = 1e9, hi = -1e9;
                    for (size_t m = i; m <= k; ++m)
                    {
                        lo = std::min (lo, before[m]->note);
                        hi = std::max (hi, before[m]->note);
                    }
                    if (hi - lo > 0.50)   // within +-25 c
                        break;
                    if (before[k]->time - before[i]->time >= 0.10 && std::abs (0.5 * (lo + hi) - centre) >= 0.70)
                    {
                        r.heldStart = true;
                        return r;
                    }
                }
        }
        for (size_t j = 0; j < notes.size(); ++j)
        {
            const double off = notes[j] - centre;
            if (std::abs (off) < 0.70)
                continue;
            size_t same = 0;
            std::vector<double> rest;
            for (size_t k = j; k < notes.size(); ++k)
            {
                rest.push_back (notes[k] - centre);
                if ((notes[k] - centre) * (off > 0.0 ? 1.0 : -1.0) >= 0.40)
                    ++same;
            }
            if (rest.size() >= 4 && same >= 0.8 * (double) rest.size())   // 4+ readings (40 ms): not a glitch at the very end
            {
                r.at = held[j]->time - n.onset / rate;
                r.cents = pitch::median (rest) * 100.0;
                return r;
            }
        }
        r.leaves = false;
        return r;
    }
}

void applyLabels (Analysis& a, const LabelOptions& options)
{
    for (auto& n : a.notes)
    {
        if (n.root < 0 || n.label == Label::chord)
            continue;
        if (n.measuredNote > 0.0)   // 1.6.0: from the tuning as measured (an earlier applyLabels may have moved it)
        {
            n.tunedNote = n.measuredNote;
            n.root = (int) std::lround (n.tunedNote);
            n.cents = (float) ((n.tunedNote - n.root) * 100.0);
        }
        // 2.1.0: the departure as measured (an earlier applyLabels may have cancelled it), then the option's test
        if (! n.departureMeasured)
        {
            n.departureMeasured = true;
            n.measuredDeparture = n.departure;
            n.measuredSlideTo = n.slideTo;
            n.measuredDepartureCents = n.departureCents;
            n.measuredAtRelease = n.departureAtRelease;
        }
        else
        {
            n.departure = n.measuredDeparture;
            n.slideTo = n.measuredSlideTo;
            n.departureCents = n.measuredDepartureCents;
            n.departureAtRelease = n.measuredAtRelease;
        }
        bool cancelled = false;
        if (options.departByCentre && ! n.processed && (n.slideTo >= 0 || (n.departure >= 0.0 && ! n.departureAtRelease)))
        {
            const auto c = checkAgainstCentre (n, a.rate);
            if (! c.heldStart)
            {
                // 2.2.0: not the departure measured from the first readings (a scoop) but the one found from the centre,
                // if any: none = it holds its pitch; else where it really leaves (a fall / rise; no slide: it didn't hold
                // a pitch before; late in a long note = its release, so still a long note)
                cancelled = true;
                n.slideTo = -1;
                n.departure = c.leaves ? c.at : -1.0;
                n.departureCents = c.leaves ? c.cents : 0.0;
                n.departureAtRelease = c.leaves && n.isLong && c.at >= 0.6;
            }
        }
        // 1.3.0: a natural harmonic's pitch is fixed by the string: one with a strong vibrato (6+ swings, 25 c+) is a
        // played note with little thump in its attack (a voice). 1.4.0: only when the options ask (a bass)
        const bool strongVibrato = n.vibratoSwings >= 6 && n.vibratoDepth >= 25.0;
        if (options.harmonicsByAttack && n.root >= 55 && n.attackLowDb <= harmonicLowDb && ! strongVibrato)
            n.label = Label::harmonic;
        else if (n.slideTo >= 0)
            n.label = Label::slide;
        else if (n.vibratoSwings >= vibratoMinSwings && n.vibratoDepth >= std::max (vibratoMinDepth, options.minVibratoCents))
            n.label = Label::vibrato;
        else if (n.departure >= 0.0 && ! n.departureAtRelease)
            n.label = n.departureCents > 0.0 ? Label::rise : Label::fall;
        else
            n.label = Label::plain;
        // 2.4.0: also a plain note that swings like a vibrato by the base measure (4+ swings, 15 c+) - a singer's long note
        // under a raised minVibratoCents (Chop's General 55 c): its start is a scoop and a first swing, its centre is
        // the note (the owner's sung C4 / A3 at 52 / 44 c read +34 / +27 c by their first 0.6 s, -2 / +8 by the centre)
        const bool wobbles = n.label == Label::plain && n.vibratoSwings >= vibratoMinSwings && n.vibratoDepth >= vibratoMinDepth;
        if (options.tuneVibratoByCentre && (n.label == Label::vibrato || (cancelled && n.label == Label::plain) || wobbles)
            && n.measuredNote > 0.0)
        {
            const double from = n.onset / a.rate + 0.3 * n.seconds;
            std::vector<double> held;
            for (const auto& p : n.track)
                if (p.time >= from)
                    held.push_back (p.note);
            if (held.size() >= 4)
            {
                const double centre = foldTo (pitch::median (held), n.measuredNote);
                n.tunedNote = centre;
                n.root = (int) std::lround (centre);
                n.cents = (float) ((centre - n.root) * 100.0);
            }
        }
    }
}

std::string kindOf (const Note& n)
{
    if (n.label == Label::plain)
        return n.isLong ? "long" : "short";
    return labelName (n.label);
}

int kindIndex (const Note& n)
{
    const auto k = kindOf (n);
    for (int i = 0; i < (int) std::size (allKinds); ++i)
        if (k == allKinds[i])
            return i;
    return -1;
}

std::string typeOf (const Note& n)
{
    if (n.chord.valid())   // 1.8.0: a chord take ("chord"; its name says which)
        return "chord";
    if (n.label == Label::plain || n.label == Label::vibrato)
        return kindOf (n);
    return std::string (n.isLong ? "long " : "short ") + labelName (n.label);
}

std::string noteText (const Note& n)
{
    if (n.chord.valid())   // 1.8.0: "Cmaj7", "Am/C"
        return chordName (n.chord);
    if (! n.chordNotes.empty())
    {
        std::string s;
        for (int m : n.chordNotes)
            s += (s.empty() ? "" : "+") + noteName (m).text();
        return s;
    }
    if (n.root >= 0)
        return noteName (n.root).text();
    return n.guessRoot >= 0 ? noteName (n.guessRoot).text() + "?" : "?";
}

bool detectChord (const std::vector<float>& x, const Note& n, double rate, int& lower, int& upper, float& cents, ChordProbe* probe,
                  float* upperCents)
{
    const int from = n.attack + (int) (0.05 * rate);
    const int len = std::min (n.end - from, (int) (0.35 * rate));
    if (len < (int) (0.15 * rate))
        return false;
    // the power spectrum (Hann, zero-padded to ~0.7 Hz resolution) up to 2.5 kHz, and its peaks
    const auto power = pitch::powerSpectrum (x.data() + from, len, 65536);
    const double binHz = rate / 65536.0;
    const int maxBin = std::min ((int) power.size() - 2, (int) (2500.0 / binHz));
    double top = 0.0;
    for (int b = 1; b < maxBin; ++b)
        top = std::max (top, power[(size_t) b]);
    if (top <= 0.0)
        return false;
    struct Peak { double hz, p; };
    std::vector<Peak> peaks;
    for (int b = 2; b < maxBin; ++b)
        if (power[(size_t) b] > top * 1.0e-3 && power[(size_t) b] >= power[(size_t) b - 1] && power[(size_t) b] > power[(size_t) b + 1])
        {
            const double l = std::log (power[(size_t) b - 1] + 1e-30), c = std::log (power[(size_t) b] + 1e-30), r = std::log (power[(size_t) b + 1] + 1e-30);
            const double d = l - 2.0 * c + r;
            peaks.push_back ({ (b + (std::abs (d) > 1e-12 ? 0.5 * (l - r) / d : 0.0)) * binHz, power[(size_t) b] });
        }
    std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.p > b.p; });
    if (peaks.size() > 30)
        peaks.resize (30);
    double total = 0.0;
    for (const auto& p : peaks)
        total += p.p;
    if (peaks.size() < 3 || total <= 0.0)
        return false;
    if (probe != nullptr)
    {
        probe->peaks = (int) peaks.size();
        auto byHz = peaks;
        std::sort (byHz.begin(), byHz.end(), [] (const Peak& a, const Peak& b) { return a.hz < b.hz; });
        for (const auto& p : byHz)
            probe->peakList += std::to_string ((int) std::lround (p.hz)) + ":" + std::to_string ((int) std::lround (10.0 * std::log10 (p.p / top))) + " ";
    }

    // a harmonic series f, 2f, ... 10f explains the peaks within 30 cents of a partial; it needs 2 of its first 4
    auto explains = [] (const Peak& p, double f)
    {
        const double k = std::round (p.hz / f);
        return k >= 1.0 && k <= 10.0 && std::abs (1200.0 * std::log2 (p.hz / (k * f))) < 30.0;
    };
    auto fit = [&] (double f, const std::vector<bool>& skip, std::vector<bool>* mark)
    {
        double e = 0.0;
        int low = 0;
        for (size_t i = 0; i < peaks.size(); ++i)
            if (explains (peaks[i], f))
            {
                if (std::round (peaks[i].hz / f) <= 4.0)
                    ++low;
                if (! skip[i])
                    e += peaks[i].p;
                if (mark != nullptr)
                    (*mark)[i] = true;
            }
        return low >= 2 ? e : 0.0;
    };
    auto best = [&] (const std::vector<bool>& skip, double& bestF)
    {
        double bestE = 0.0;
        bestF = 0.0;
        for (size_t i = 0; i < std::min<size_t> (peaks.size(), 10); ++i)
        {
            if (skip[i])
                continue;
            for (int k = 1; k <= 4; ++k)
            {
                const double f = peaks[i].hz / k;
                if (f < 28.0 || f > 500.0)
                    continue;
                const double e = fit (f, skip, nullptr);
                if (e > bestE * 1.02 || (e > bestE * 0.98 && f > bestF))   // a tie: the higher (not a subharmonic)
                {
                    bestE = e;
                    bestF = f;
                }
            }
        }
        return bestE;
    };
    std::vector<bool> none (peaks.size(), false), used (peaks.size(), false);
    double f1 = 0.0, f2 = 0.0;
    const double e1 = best (none, f1);
    if (f1 <= 0.0)
        return false;
    // 0.9.2: two notes in a simple ratio a:b (fifth 2:3, fourth 3:4, thirds 4:5 / 5:6, sixths 3:5 / 5:8) share one
    // harmonic series below both (E2 + B2 = E1's partials 2, 3, 4, 6...), so the best single series above can be a
    // note that isn't sounding - or, for a low third or fourth, lie under 28 Hz and not be found. Searched directly:
    // a strong peak fa (the lower note) and the strongest peak fb within 50 c of fa x b / a (each fretless note keeps
    // its own tuning: the Boutique's fifths and fourths are up to ~38 c out of true). Every peak is then explained by
    // fa's series, fb's (30 c), or neither. A chord when fa's and fb's series explain >= 90 % of the peak energy, the
    // upper fundamental holds 5 %+ (the lower 2 %+), and the rest <= 2 % (a single note at fa / a has its own fundamental and its partials 5
    // and 7 there; the weak-fundamental E1 test note's 5th partial alone is 4 %). A short note (< 0.5 s) must also
    // repeat cleanly at fa / a (YIN clarity 0.8 within 60 c: a fast fretless B0's high partials looked like a fifth).
    {
        constexpr int ratios[][3] { { 2, 3, 7 }, { 3, 4, 5 }, { 4, 5, 4 }, { 5, 6, 3 }, { 3, 5, 9 }, { 5, 8, 8 } };   // a:b, semitones
        auto centsOff = [] (double a, double b) { return 1200.0 * std::log2 (a / b); };
        auto inSeries = [&] (double hz, double f)
        {
            const double k = std::round (hz / f);
            return k >= 1.0 && k <= 16.0 && std::abs (centsOff (hz, k * f)) < 30.0;
        };
        double bestShare = 0.0, bestLo = 0.0, bestHi = 0.0;
        int bestA = 0, bestB = 0, bestSemis = 0;
        for (size_t i = 0; i < std::min<size_t> (peaks.size(), 10); ++i)
        {
            const double fa = peaks[i].hz;
            if (fa < 28.0)
                continue;
            for (const auto& r : ratios)
            {
                const double want = fa * r[1] / r[0];
                double fb = 0.0, fbPower = 0.0;
                for (const auto& pk : peaks)
                    if (std::abs (centsOff (pk.hz, want)) < 50.0 && pk.p > fbPower)
                    {
                        fb = pk.hz;
                        fbPower = pk.p;
                    }
                if (fb <= 0.0)
                    continue;
                double both = 0.0, rest = 0.0, loFund = 0.0, hiFund = 0.0, hiOwn = 0.0, common = 0.0;
                const double g = fa / r[0];   // the one series both would belong to (a single note there)
                for (const auto& pk : peaks)
                {
                    if (std::abs (centsOff (pk.hz, g)) < 30.0)
                        common += pk.p;
                    if (inSeries (pk.hz, fa) || inSeries (pk.hz, fb))
                        both += pk.p;
                    else
                        rest += pk.p;
                    if (inSeries (pk.hz, fb) && ! inSeries (pk.hz, fa))   // 1.11.0: the upper note's own partials
                        hiOwn += pk.p;
                    if (std::abs (centsOff (pk.hz, fa)) < 30.0)
                        loFund += pk.p;
                    if (std::abs (centsOff (pk.hz, fb)) < 30.0)
                        hiFund += pk.p;
                }
                // the lower note's fundamental may be weak (a low string: the Boutique's E2 under B2 held 2.7 %)
                // 1.11.0: or a weak upper fundamental (1 %+) whose own partials (none of the lower note's) hold 5 %+: the
                // owner's Boutique Bridge A#2 + C#3 at 278 s (C#3 itself 2.5 %, its 2nd-4th partials 9 %) was read as A#1
                const bool upper = hiFund >= 0.05 * total || (hiFund >= 0.01 * total && hiOwn >= 0.05 * total);
                // 2.3.0: a single note whose own fundamental is weak (the owner's sung A#4: its 2nd and 3rd partials read
                // "A#5 + F6", the A#4 itself 21-28 dB down, ~1 % of the energy) still has that fundamental: a pair
                // whose common series' fundamental is heard at all (0.1 %+; real double stops: 0, the sung note ~0.5 %) is
                // one note
                const bool oneNote = common >= commonFundamentalShare * total;
                if (both >= 0.9 * total && rest <= 0.02 * total && loFund >= 0.02 * total && upper && ! oneNote
                    && both > bestShare)
                {
                    bestShare = both;
                    bestLo = fa;
                    bestHi = fb;
                    bestA = r[0];
                    bestB = r[1];
                    bestSemis = r[2];
                }
            }
        }
        if (bestA > 0)
        {
            bool ok = n.seconds >= 0.5;
            if (! ok)
            {
                const double g = bestLo / bestA;
                const auto periodic = pitch::yin (x.data() + from, len, rate, std::max (15.0, g * 0.8), g * 1.25);
                ok = periodic.clarity >= 0.8 && std::abs (centsOff (periodic.hz, g)) < 60.0;
            }
            if (probe != nullptr)
                probe->peakList += "| " + std::to_string (bestA) + ":" + std::to_string (bestB) + (ok ? " ok" : " rejected");
            if (ok)
            {
                // named by the interval found (a fourth = 5 semitones up), the out-of-tune part in the cents: a
                // fretless upper note 50 c off sits between two names (the Boutique's B3 + "D#4 / E4" at 320 Hz)
                const double lo = pitch::hzToMidi (bestLo), hi = pitch::hzToMidi (bestHi);
                lower = (int) std::lround (lo);
                upper = lower + bestSemis;
                cents = (float) ((lo - lower) * 100.0);
                if (upperCents != nullptr)
                    *upperCents = (float) ((hi - upper) * 100.0);
                if (probe != nullptr)
                {
                    probe->f1 = bestLo;
                    probe->f2 = bestHi;
                    probe->share1 = bestShare / total;
                }
                return true;
            }
        }
    }
    fit (f1, none, &used);
    const double e2 = best (used, f2);
    if (probe != nullptr)
    {
        probe->f1 = f1;
        probe->f2 = f2;
        probe->share1 = e1 / total;
        probe->share2 = e2 / total;
    }
    if (f2 <= 0.0)
        return false;
    // the second series must be its own note, not the first's octave or the first an octave of it
    const double ratio = std::max (f1, f2) / std::min (f1, f2);
    if (std::abs (1200.0 * std::log2 (ratio / std::round (ratio))) < 30.0)
        return false;
    if (! (e2 >= chordSecondShare * total && e1 + e2 >= 0.85 * total && e1 <= 0.8 * total))
        return false;
    const double lo = pitch::hzToMidi (std::min (f1, f2)), hi = pitch::hzToMidi (std::max (f1, f2));
    lower = (int) std::lround (lo);
    upper = (int) std::lround (hi);
    cents = (float) ((lo - lower) * 100.0);
    if (upperCents != nullptr)
        *upperCents = (float) ((hi - upper) * 100.0);
    return upper - lower >= 3;   // a minor third or more: two series a semitone or two apart are a pitch moving
}

int findEndClick (const std::vector<float>& x, const Note& n, double rate)
{
    const int fr = std::max (1, (int) std::lround (0.001 * rate));
    const int end = std::min ((int) x.size(), n.end);
    const int from = std::max (n.attack + (int) (0.08 * rate), end - (int) (0.15 * rate));
    const int look = 30;   // frames (ms) of history
    const int start = std::max (std::max (1, n.attack), from - look * fr);
    if (end - from < 4 * fr || from - start < look * fr / 2)
        return -1;
    auto frameLevel = [&] (int s)
    {
        double ss = 0.0;
        for (int i = s; i < s + fr; ++i)
        {
            const double d = (double) x[(size_t) i] - x[(size_t) i - 1];
            ss += d * d;
        }
        return std::sqrt (ss / fr);
    };
    double attackLevel = 0.0;
    for (int s = std::max (1, n.attack); s + fr <= std::min (end, n.attack + (int) (0.05 * rate)); s += fr)
        attackLevel = std::max (attackLevel, frameLevel (s));
    std::vector<double> d;
    for (int s = start; s + fr <= end; s += fr)
        d.push_back (frameLevel (s));
    const int first = (from - start) / fr;
    for (int f = std::max (first, look); f < (int) d.size(); ++f)
    {
        double before = 0.0;
        for (int k = f - look; k < f; ++k)
            before = std::max (before, d[(size_t) k]);
        if (d[(size_t) f] >= 2.5 * before && d[(size_t) f] >= attackLevel * 0.00316 && before > 0.0)
            return start + (f - 1) * fr;   // a millisecond before the frame that jumps
    }
    return -1;
}

std::vector<std::string> warnings (const Analysis& a)
{
    if (a.chordMode)   // 1.8.0: chord takes need no long single-note takes
        return {};
    std::map<int, bool> held;   // root -> has a usable long take
    for (const auto& n : a.notes)
    {
        if (n.excluded || n.root < 0 || n.label == Label::harmonic)   // a harmonic needs no held take
            continue;
        auto& h = held[n.root];
        h = h || (n.isLong && (n.label == Label::plain || n.label == Label::vibrato));
    }
    std::vector<std::string> out;
    for (const auto& [root, ok] : held)
        if (! ok)
            out.push_back (noteName (root).text() + ": no usable long take");
    return out;
}
} // namespace samplecore
