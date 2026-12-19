#include "KnobEffect.h"
#include <algorithm>
#include <cmath>

namespace deep
{
namespace
{
constexpr float lowE = 41.2f;              // the octave is never under it (Deep Bass)
constexpr double mostOctaveDb = 12.0;      // the octave is a new tone, there is no "before" to measure it against: 100 % is drawn as this

fx::deep::Amounts amounts (const Settings& s)
{
    return { s.sub / 100.0, s.boom / 100.0, s.harmonics / 100.0, s.smooth / 100.0 };
}
} // namespace

KnobEffect::KnobEffect() { without.set ("Clean/HPF", 0); }

void KnobEffect::curve (const std::string& path, const Settings& s, const NoteNow& note, float evenDb, double rate,
                        const std::vector<float>& hz, std::vector<float>& db)
{
    db.assign (hz.size(), 0.0f);
    if (path == "Level/Even notes" || path == "Level/Output")
    {
        std::fill (db.begin(), db.end(), path == "Level/Output" ? s.output : s.even >= 0.5f ? evenDb : 0.0f);
        return;
    }
    if (path.rfind ("Tone", 0) == 0)
    {
        auto off = s;
        const bool all = path == "Tone";
        if (all || path == "Tone/Tone") off.tone = 0;
        if (all || path == "Tone/Mud") off.mud = 0;
        if (all || path == "Tone/Highs") off.highs = 0;
        with.apply (s);
        without.apply (off);
        without.set ("Clean/HPF", all || path == "Tone/Low cut" ? 0.0f : 1.0f);
        for (const size_t stage : { (size_t) 0, (size_t) 2 })   // Clean and Tone, the two EQs
            for (size_t i = 0; i < hz.size(); ++i)
            {
                const double f = std::min ((double) hz[i], 0.49 * rate);
                const double a = with.stages()[stage].effect->magnitudeAt (f, rate), b = without.stages()[stage].effect->magnitudeAt (f, rate);
                db[i] += (float) (20.0 * std::log10 (std::max (1e-5, a) / std::max (1e-5, b)));
            }
        return;
    }
    if (note.hz <= 0) return;
    const bool whole = path == "Bass";
    if ((whole || path == "Bass/Octave" || path == "Bass/Octave from") && note.hz >= std::max (s.octaveFrom, 2 * lowE) * 0.972f)   // (half a semitone, as Deep Bass)
        for (size_t i = 0; i < hz.size(); ++i)
        {
            const double off = (hz[i] / (0.5 * note.hz) - 1.0) / 0.3;
            db[i] = (float) (mostOctaveDb * s.octave / 100.0 * std::exp (-off * off));
        }
    if (path.rfind ("Bass/Octave", 0) == 0) return;
    const auto on = amounts (s);
    auto off = on;
    if (whole) off = {};
    if (path == "Bass/Sub") off.sub = 0;
    if (path == "Bass/Boom") off.boom = 0;
    if (path == "Bass/Harmonics") off.harmonics = 0;
    if (path == "Bass/Smooth") off.smooth = 0;
    const auto a = fx::deep::liftsFor (note.hz, note.levelsDb, on).all, b = fx::deep::liftsFor (note.hz, note.levelsDb, off).all;
    auto changeAt = [&] (double f)
    {
        return fx::deep::responseDb (f, note.hz, a, on.smooth, on.smooth > 0 ? note.balanceDb : 0.0)
             - fx::deep::responseDb (f, note.hz, b, off.smooth, off.smooth > 0 ? note.balanceDb : 0.0);
    };
    // a hill or a valley at each partial, as high as its change; over the last one Smooth's cut of the buzz. (What
    // happens to the little that lies between the partials is left out: drawn, it hid what matters.)
    std::array<double, 12> at {};
    for (size_t k = 0; k < at.size(); ++k) at[k] = changeAt (note.hz * (double) (k + 1));
    for (size_t i = 0; i < hz.size(); ++i)
    {
        const double place = hz[i] / note.hz;
        double sum = 0;
        for (size_t k = 0; k < at.size(); ++k)
        {
            const double off1 = (place - (double) (k + 1)) / 0.36;
            if (std::abs (off1) < 4) sum += at[k] * std::exp (-off1 * off1);
        }
        const double over = std::clamp ((place - 12.5) / 2.0, 0.0, 1.0);
        if (over > 0 && (whole || path == "Bass/Smooth")) sum += over * over * (3 - 2 * over) * changeAt (hz[i]);
        db[i] += (float) sum;
    }
}
} // namespace deep
