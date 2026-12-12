#include "ToneCore/Issues.h"
#include <SampleCore/NoteName.h>
#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tonecore
{
namespace
{
    std::string fmt (const char* f, double a = 0.0, double b = 0.0, double c = 0.0)
    {
        char buf[256];
        std::snprintf (buf, sizeof buf, f, a, b, c);
        return buf;
    }

    double db (double power) { return 10.0 * std::log10 (power + 1.0e-24); }

    // Frames inside a (non-excluded or excluded) note, with a margin: the rest is "between notes".
    std::vector<bool> noteMask (const samplecore::Analysis& a, int frames, double rate)
    {
        std::vector<bool> in ((size_t) frames, false);
        const int pad = (int) (0.05 * rate);
        for (const auto& n : a.notes)
            for (int i = std::max (0, n.onset - pad); i < std::min (frames, n.end + pad); ++i)
                in[(size_t) i] = true;
        return in;
    }

    // Power of x[from, from + len) at hz (a Goertzel), and the mean of the powers a few Hz either side.
    struct Tone { double at = 0.0, around = 0.0; };
    Tone toneAt (const std::vector<float>& x, int from, int len, double rate, double hz)
    {
        auto g = [&] (double f)
        {
            const double w = 2.0 * 3.14159265358979323846 * f / rate, c = 2.0 * std::cos (w);
            double s1 = 0.0, s2 = 0.0;
            for (int i = 0; i < len; ++i)
            {
                const double win = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / std::max (1, len - 1));
                const double s = x[(size_t) (from + i)] * win + c * s1 - s2;
                s2 = s1;
                s1 = s;
            }
            return (s1 * s1 + s2 * s2 - c * s1 * s2) / ((double) len * len);
        };
        const double step = std::max (3.0, 4.0 * rate / len);
        return { g (hz), 0.5 * (g (hz - step) + g (hz + step)) };
    }
}

const char* severityName (Severity s)
{
    switch (s)
    {
        case Severity::info: return "info";
        case Severity::warning: return "warning";
        case Severity::problem: return "problem";
    }
    return "";
}

std::vector<Issue> findIssues (const samplecore::Audio& audio, const samplecore::Analysis* an, Instrument)
{
    std::vector<Issue> out;
    const int frames = audio.frames();
    const double rate = audio.rate;
    if (frames <= 0 || rate <= 0.0)
        return out;
    const auto mono = audio.mono();

    // Clipping: runs of 3+ samples at full scale.
    {
        std::vector<double> at;
        int count = 0;
        for (const auto& ch : audio.channels)
        {
            int run = 0;
            for (int i = 0; i < frames; ++i)
            {
                run = std::abs (ch[(size_t) i]) >= 0.999f ? run + 1 : 0;
                if (run == 3)
                {
                    ++count;
                    if (at.size() < 8)
                        at.push_back (i / rate);
                }
            }
        }
        if (count > 0)
            out.push_back ({ IssueKind::clipping, Severity::problem, "Clipping",
                             fmt ("%.0f places at full scale, the first at %.1f s", count, at.front()),
                             "Record again a little quieter (peaks around -6 dBFS). A declipper can repair a few short clips.", at });
    }

    // DC offset.
    {
        double sum = 0.0;
        for (float v : mono)
            sum += v;
        if (const double dc = sum / frames; std::abs (dc) > 0.005)
            out.push_back ({ IssueKind::dcOffset, Severity::warning, "DC offset",
                             fmt ("The waveform sits %.1f%% off centre", 100.0 * dc),
                             "Remove the DC offset (a high-pass under 20 Hz does it); it wastes headroom and can click at cuts.", {} });
    }

    // Rumble below the lowest note: energy under 0.7 x its fundamental (or under 30 Hz without notes).
    {
        double lowestHz = 0.0;
        if (an != nullptr)
            for (const auto& n : an->notes)
                if (! n.excluded && n.root >= 0)
                {
                    const double f = samplecore::pitch::midiToHz (n.root);
                    lowestHz = lowestHz <= 0.0 ? f : std::min (lowestHz, f);
                }
        // Under about half the lowest note: a short, decaying note spreads its own energy a little below its pitch (an
        // E1 of 0.5 s puts ~-26 dB under 30 Hz), so only what lies further down is rumble.
        const double limit = lowestHz > 0.0 ? std::max (15.0, 0.55 * lowestHz) : 22.0;
        int fft = 1024;
        while (fft < (int) (rate * 0.34))
            fft *= 2;
        double total = 0.0, under = 0.0;
        for (int s = 0; s + fft / 4 < frames; s += fft / 2)
        {
            const auto p = samplecore::pitch::powerSpectrum (mono.data() + s, std::min (fft, frames - s), fft);
            for (size_t k = 1; k < p.size(); ++k)
            {
                const double hz = k * rate / fft;
                if (hz > 20000.0)
                    break;
                total += p[k];
                if (hz < limit && hz >= 5.0)
                    under += p[k];
            }
        }
        if (total > 0.0 && db (under / total) > -24.0)
            out.push_back ({ IssueKind::rumble, Severity::warning, "Rumble under the lowest note",
                             fmt ("%.1f dB of the sound is under %.0f Hz", db (under / total), limit)
                                 + (lowestHz > 0.0 ? fmt (" (the lowest note is %.0f Hz)", lowestHz) : std::string()),
                             fmt ("High-pass the recording at about %.0f Hz (handling noise, stand rumble, a cable's thump). "
                                  "LOW in Jung can't: it would also cut the lowest notes.", std::max (20.0, limit * 0.9)), {} });
    }

    // Between notes: hum and the noise floor (needs the notes).
    if (an != nullptr && ! an->notes.empty())
    {
        const auto in = noteMask (*an, frames, rate);
        std::vector<float> gaps;
        gaps.reserve ((size_t) frames / 4);
        for (int i = 0; i < frames; ++i)
            if (! in[(size_t) i])
                gaps.push_back (mono[(size_t) i]);
        std::vector<double> levels;
        for (const auto& n : an->notes)
            if (! n.excluded)
                levels.push_back (n.levelDb);
        std::sort (levels.begin(), levels.end());
        const double noteLevel = levels.empty() ? -20.0 : levels[levels.size() / 2];
        if ((int) gaps.size() > (int) (0.5 * rate))
        {
            double sq = 0.0;
            for (float v : gaps)
                sq += (double) v * v;
            const double floorDb = db (sq / (double) gaps.size());
            if (floorDb > noteLevel - 50.0 && floorDb > -75.0)
                out.push_back ({ IssueKind::noiseFloor, floorDb > noteLevel - 35.0 ? Severity::problem : Severity::warning,
                                 "Noise between the notes",
                                 fmt ("The gaps sit %.0f dB under the notes (%.0f dBFS)", noteLevel - floorDb, floorDb),
                                 "Record with less gain on the noise (a quieter room, an active DI, the pickup's tone down) or "
                                 "gate / denoise the gaps. Jung and Chop cut each note out, so only a note's own tail carries it.", {} });
            // Hum: each silent stretch of 0.15 s or more measured on its own (joining them would scramble the tone).
            std::vector<std::pair<int, int>> runs;
            for (int i = 0; i < frames;)
            {
                if (in[(size_t) i]) { ++i; continue; }
                int j = i;
                while (j < frames && ! in[(size_t) j])
                    ++j;
                if (j - i >= (int) (0.15 * rate))
                    runs.push_back ({ i, std::min (j - i, (int) (1.0 * rate)) });
                i = j;
            }
            if (runs.size() > 24)
                runs.resize (24);
            for (double mains : { 50.0, 60.0 })
            {
                double best = 0.0, level = 0.0;
                for (int h = 1; h <= 3; ++h)
                {
                    double at = 0.0, around = 0.0;
                    for (const auto& [from, len] : runs)
                    {
                        const auto t = toneAt (mono, from, len, rate, mains * h);
                        at += t.at;
                        around += t.around;
                    }
                    if (h == 1)
                        level = at / std::max<size_t> (1, runs.size());
                    best = std::max (best, db (at / (around + 1.0e-24)));
                }
                if (! runs.empty() && best > 12.0 && db (level) > -95.0)
                {
                    out.push_back ({ IssueKind::hum, Severity::warning, fmt ("Mains hum (%.0f Hz)", mains),
                                     fmt ("A tone at %.0f Hz (or its harmonics) %.0f dB above the noise around it, between the notes", mains, best),
                                     "Check the cables and ground (a DI's ground lift, single-coil pickups away from screens); a "
                                     "notch at the hum and its harmonics can clean what is recorded.", {} });
                    break;
                }
            }
        }

        // Uneven levels, out of tune, end clicks, cut tails.
        std::vector<const samplecore::Note*> used;
        for (const auto& n : an->notes)
            if (! n.excluded && n.root >= 0)
                used.push_back (&n);
        if (used.size() >= 4)
        {
            std::vector<double> lv;
            for (auto* n : used)
                lv.push_back (n->levelDb);
            std::sort (lv.begin(), lv.end());
            const double spread = lv[lv.size() * 9 / 10] - lv[lv.size() / 10];
            if (spread > 9.0)
                out.push_back ({ IssueKind::unevenLevels, Severity::info, "Uneven note levels",
                                 fmt ("The notes' levels spread %.0f dB (the loudest tenth against the quietest)", spread),
                                 "Play more evenly, or let Chop / Jung's import level the takes (they do: equal loudness per take). "
                                 "Very quiet notes carry more noise once raised.", {} });
        }
        {
            std::vector<double> at;
            std::string names;
            for (auto* n : used)
                if (std::abs (n->cents) > 15.0f)
                {
                    if (at.size() < 8)
                    {
                        at.push_back (n->onset / rate);
                        names += (names.empty() ? "" : ", ") + samplecore::noteName (n->root).text()
                                 + fmt (" %+.0f c", n->cents);
                    }
                }
            if (! at.empty())
                out.push_back ({ IssueKind::outOfTune, Severity::info, "Notes out of tune",
                                 fmt ("%.0f notes more than 15 cents off: ", (double) at.size()) + names,
                                 "Chop and Jung's import tune every take, so this is fixed when it is cut. Re-record a note only "
                                 "if its pitch also wanders.", at });
        }
        {
            std::vector<double> at;
            for (auto* n : used)
                if (n->endClick >= 0 && at.size() < 8)
                    at.push_back (n->endClick / rate);
            if (! at.empty())
                out.push_back ({ IssueKind::endClicks, Severity::info, "Clicks at note ends",
                                 fmt ("%.0f notes end with a click (a mute, the next pluck's finger noise)", (double) at.size()),
                                 "Chop cuts each of these notes just before its click. When recording, leave a little silence "
                                 "after each note.", at });
        }
        {
            std::vector<double> at;
            for (size_t i = 0; i < an->notes.size(); ++i)
            {
                const auto& n = an->notes[i];
                if (n.excluded || n.root < 0 || n.seconds < 0.15)
                    continue;
                const int e = std::min (n.end, frames) - 1;
                const int w = (int) (0.003 * rate);   // the last 3 ms: a mute or a quick fade is already well down
                if (e - w <= n.attack)
                    continue;
                double sq = 0.0;
                for (int k = e - w; k < e; ++k)
                    sq += (double) mono[(size_t) k] * mono[(size_t) k];
                const bool nextStarts = i + 1 < an->notes.size() && an->notes[i + 1].onset <= n.end + (int) (0.005 * rate);
                if (db (sq / w) > n.levelDb - 15.0 && ! nextStarts && at.size() < 8)
                    at.push_back (n.end / rate);
            }
            if (! at.empty())
                out.push_back ({ IssueKind::cutTails, Severity::warning, "Tails cut short",
                                 fmt ("%.0f notes stop while still loud (the file ends, or the take was edited)", (double) at.size()),
                                 "Let the notes ring out (or mute them by hand) before the recording stops; a cut tail clicks.", at });
        }
    }

    // Left / right cancelling each other.
    if (audio.numChannels() == 2)
    {
        double ll = 0.0, rr = 0.0, lr = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            const double l = audio.channels[0][(size_t) i], r = audio.channels[1][(size_t) i];
            ll += l * l; rr += r * r; lr += l * r;
        }
        if (ll > 0.0 && rr > 0.0)
        {
            const double corr = lr / std::sqrt (ll * rr);
            if (corr < 0.3)
                out.push_back ({ IssueKind::phase, corr < 0.0 ? Severity::problem : Severity::warning, "Left and right cancel",
                                 fmt ("Left / right correlation %.2f: the bass thins out in mono", corr),
                                 "Use one channel (a bass is a mono source), or flip one channel's polarity if they are opposite.", {} });
        }
    }
    return out;
}
} // namespace tonecore
