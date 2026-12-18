// PolarityScan's tests on a synthetic kit: kick and snare mics with each other's spill, a snare-bottom mic upside
// down, an overhead pair (one test with its right side upside down), a room mic a little late (and later), an unrelated track
// (a bass line: no proposal) and a silent one; the reference kept as it is; many tracks (the one-at-a-time search).
#include "PolarityScan/Scan.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = 3.14159265358979323846;

struct Kit
{
    std::vector<float> kick, snare;   // the sources
};

Kit makeKit (double seconds, unsigned seed)
{
    const int n = (int) (seconds * rate);
    Kit k { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    std::mt19937 rng (seed);
    std::normal_distribution<float> noise (0.0f, 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const double tk = std::fmod (i / rate, 0.5);           // a kick every half second
        const double ts = std::fmod (i / rate + 0.25, 1.0);    // a snare on the off-beats
        const double f = 55.0 + 60.0 * std::exp (-tk * 40.0);  // the kick's pitch drop
        k.kick[(size_t) i] = (float) (0.8 * std::exp (-tk * 9.0) * std::sin (2 * pi * f * tk));
        k.snare[(size_t) i] = (float) (std::exp (-ts * 14.0) * (0.5 * std::sin (2 * pi * 190.0 * ts) + 0.25 * noise (rng)));
    }
    return k;
}

std::vector<float> mix (const Kit& k, float kick, float snare, int delay = 0, float noiseLevel = 0.01f, unsigned seed = 1)
{
    std::vector<float> out (k.kick.size());
    std::mt19937 rng (seed);
    std::normal_distribution<float> noise (0.0f, noiseLevel);
    for (size_t i = 0; i < out.size(); ++i)
    {
        const size_t j = i >= (size_t) delay ? i - (size_t) delay : 0;
        out[i] = kick * k.kick[j] + snare * k.snare[j] + noise (rng);
    }
    return out;
}

std::vector<ps::TrackResult> run (const std::vector<std::vector<float>>& left, const std::vector<std::vector<float>>& right,
                                  const std::vector<bool>& stereo, int reference, int block = 512)
{
    ps::Scan scan;
    scan.start (rate, stereo, reference);
    const size_t n = left[0].size();
    std::vector<const float*> l (left.size()), r (left.size());
    for (size_t at = 0; at + (size_t) block <= n; at += (size_t) block)
    {
        for (size_t t = 0; t < left.size(); ++t)
        {
            l[t] = left[t].data() + at;
            r[t] = right[t].empty() ? nullptr : right[t].data() + at;
        }
        scan.feed (l.data(), r.data(), block);
    }
    return scan.result();
}
}

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const Kit kit = makeKit (10.0, 7);
    std::vector<float> none;
    // 0 kick in, 1 snare top, 2 snare bottom (upside down), 3 overheads (stereo), 4 room (1 ms late), 5 bass (unrelated),
    // 6 a silent track
    std::vector<float> bass (kit.kick.size());
    {
        std::mt19937 rng (3);
        std::normal_distribution<float> n (0.0f, 0.2f);
        double ph = 0.0;
        for (size_t i = 0; i < bass.size(); ++i)
        {
            ph += 2 * pi * (41.0 + 10.0 * std::sin (i / rate * 0.7)) / rate;
            bass[i] = (float) (0.4 * std::sin (ph)) + 0.05f * n (rng);
        }
    }
    std::vector<std::vector<float>> left {
        mix (kit, 1.0f, 0.08f, 0, 0.01f, 11), mix (kit, 0.25f, 1.0f, 0, 0.01f, 12), mix (kit, -0.2f, -0.9f, 0, 0.02f, 13),
        mix (kit, 0.4f, 0.6f, 0, 0.02f, 14), mix (kit, 0.3f, 0.4f, 48, 0.03f, 15), bass, std::vector<float> (kit.kick.size(), 0.0f) };
    std::vector<std::vector<float>> right { none, none, none, mix (kit, 0.35f, 0.65f, 0, 0.02f, 24), none, none, none };
    const std::vector<bool> stereo { false, false, false, true, false, false, false };

    auto r = run (left, right, stereo, 0);
    for (size_t t = 0; t < r.size(); ++t)
        std::printf ("  track %zu: signal %d invert %d side %d confidence %.2f sure %d low end %+.1f dB lr %+.2f\n", t, r[t].hasSignal,
                     r[t].invert, (int) r[t].side, r[t].confidence, r[t].sure, r[t].lowGainDb, r[t].leftRight);
    CHECK (r[0].hasSignal && ! r[0].invert && r[0].sure);                 // the reference stays
    CHECK (! r[1].invert && r[1].sure);                                   // snare top: with the kick
    CHECK (r[2].invert && r[2].side == ps::Side::both && r[2].sure && r[2].lowGainDb > 1.5f);   // snare bottom: flip it
    CHECK (! r[3].invert && r[3].sure && r[3].leftRight > 0.8f);          // overheads: fine as they are
    CHECK (! r[4].invert && r[4].sure);                                   // the room, 1 ms late but same way up
    CHECK (r[4].offsetKnown && std::abs (r[4].offsetMs - 1.0f) < 0.15f);  // (1.2.0) ... and it reads 1 ms late
    CHECK (r[1].offsetKnown && std::abs (r[1].offsetMs) < 0.1f && r[1].offsetCorrelation > 0.0f);   // snare top: in time
    CHECK (r[2].offsetKnown && std::abs (r[2].offsetMs) < 0.1f && r[2].offsetCorrelation < 0.0f);   // bottom: in time, upside down
    CHECK (! r[5].offsetKnown && r[0].offsetMs == 0.0f);                  // the bass: no clear offset; the reference: none
    // 3 ms late, the snare's 190 Hz is turned nearly upside down (205 degrees): at lag 0 flipping it would add low end;
    // (1.3.0) the two levels see it is the same way up, only late: Normal, sure, its offset +3 ms
    {
        auto late = left;
        late[4] = mix (kit, 0.3f, 0.4f, 144, 0.03f, 15);
        auto r8 = run (late, right, stereo, 0);
        std::printf ("  room 3 ms late: invert %d confidence %.2f low end %+.1f dB, offset %+.2f ms (%.2f)\n", r8[4].invert,
                     r8[4].confidence, r8[4].lowGainDb, r8[4].offsetMs, r8[4].offsetCorrelation);
        CHECK (! r8[4].invert && r8[4].sure);
        // (1.2.0) the readout: 3 ms late, clearly lined up there, the same way up
        CHECK (r8[4].offsetKnown && std::abs (r8[4].offsetMs - 3.0f) < 0.15f && r8[4].offsetCorrelation > 0.5f);
        // the reference the late one: then the others read about 3 ms early
        auto r8b = run (late, right, stereo, 4);
        std::printf ("  reference the late room: kick %+.2f ms, snare top %+.2f ms\n", r8b[0].offsetMs, r8b[1].offsetMs);
        CHECK (r8b[0].offsetKnown && std::abs (r8b[0].offsetMs + 3.0f) < 0.15f && std::abs (r8b[1].offsetMs + 3.0f) < 0.15f);
    }
    CHECK (r[5].hasSignal && ! r[5].invert && ! r[5].sure);               // the bass: nothing to say
    CHECK (! r[6].hasSignal && ! r[6].invert);                            // silent

    // the overheads' right side upside down: flip that side only
    {
        auto right2 = right;
        for (auto& v : right2[3]) v = -v;
        auto r2 = run (left, right2, stereo, 0);
        CHECK (r2[3].invert && r2[3].side == ps::Side::right && r2[3].leftRight < -0.8f);
        CHECK (r2[2].invert && ! r2[1].invert);
        // and the whole pair upside down with its right side also flipped: its left is the one to flip
        auto left3 = left;
        for (auto& v : left3[3]) v = -v;
        auto r3 = run (left3, right, stereo, 0);
        CHECK (r3[3].invert && r3[3].side == ps::Side::left);
    }
    // the snare bottom as the reference: then the others turn to it
    {
        auto r4 = run (left, right, stereo, 2);
        CHECK (! r4[2].invert && r4[0].invert && r4[1].invert && r4[3].invert && r4[3].side == ps::Side::both);
    }
    // block sizes don't matter
    {
        auto r5 = run (left, right, stereo, 0, 37);
        bool same = true;
        for (size_t t = 0; t < r.size(); ++t) same = same && r5[t].invert == r[t].invert && std::abs (r5[t].confidence - r[t].confidence) < 0.01f;
        CHECK (same);
    }
    // a track missing for part of the time (left null): the rest still decided
    {
        ps::Scan scan;
        scan.start (rate, stereo, 0);
        std::vector<const float*> l (7), rr (7);
        for (size_t at = 0; at + 512 <= left[0].size(); at += 512)
        {
            for (size_t t = 0; t < 7; ++t) { l[t] = left[t].data() + at; rr[t] = right[t].empty() ? nullptr : right[t].data() + at; }
            if (at < left[0].size() / 2) l[1] = nullptr;
            scan.feed (l.data(), rr.data(), 512);
        }
        auto r6 = scan.result();
        CHECK (r6[2].invert && ! r6[1].invert && r6[1].hasSignal);
        CHECK (scan.secondsHeard (0) > 1.0f);
    }
    // (1.1.0) a very quiet mic (about 50 dB under the others), upside down, among loud ones: level-matched, it is
    // decided as surely as a loud one, and marked quiet; its level is reported
    {
        auto quiet = mix (kit, -0.3f, -0.8f, 0, 0.0f, 31);
        std::mt19937 rng (32);
        std::normal_distribution<float> n (0.0f, 1.0e-5f);
        for (auto& v : quiet) v = v * 0.003f + n (rng);
        std::vector<std::vector<float>> l9 { left[0], left[1], quiet }, r9 { none, none, none };
        auto r9r = run (l9, r9, { false, false, false }, 0);
        std::printf ("  quiet track: level %.1f dBFS, invert %d sure %d confidence %.2f quiet %d\n", r9r[2].levelDb, r9r[2].invert,
                     r9r[2].sure, r9r[2].confidence, r9r[2].quiet);
        CHECK (r9r[2].hasSignal && r9r[2].invert && r9r[2].sure && r9r[2].quiet && r9r[2].confidence > 0.5f);
        CHECK (! r9r[0].quiet && ! r9r[1].quiet && r9r[0].levelDb > -30.0f);
        // the same track 50 dB louder: the same decision and confidence (the level no longer matters)
        auto loud = quiet;
        for (auto& v : loud) v *= 316.0f;
        std::vector<std::vector<float>> l10 { left[0], left[1], loud };
        auto r10 = run (l10, r9, { false, false, false }, 0);
        CHECK (r10[2].invert && std::abs (r10[2].confidence - r9r[2].confidence) < 0.05f && ! r10[2].quiet);
    }
    // (1.3.0) the owner's kit: the overheads (stereo) as the reference, each drum reaching them later than its close
    // mic (kick 3.1 ms, snare 2.6, tom 2.0), a tom mic full of kick spill (its high-pass taken away), a snare bottom
    // upside down, a bass that isn't drums: every drum mic gets its real polarity, sure, and its offset
    {
        const int n = (int) kit.kick.size();
        std::vector<float> tom ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = std::fmod (i / rate + 0.125, 1.0);
            tom[(size_t) i] = (float) (0.7 * std::exp (-t * 6.0) * std::sin (2 * pi * 110.0 * t) + (t < 0.002 ? 0.3 * std::sin (2 * pi * 2500.0 * t) : 0.0));
        }
        auto at = [] (const std::vector<float>& v, int i, int d) { return i >= d ? v[(size_t) (i - d)] : 0.0f; };
        std::mt19937 rng (41);
        std::normal_distribution<float> nz (0.0f, 0.01f);
        std::vector<float> kickM ((size_t) n), snareT ((size_t) n), snareB ((size_t) n), tomM ((size_t) n), ohL ((size_t) n), ohR ((size_t) n);
        const int dK = 149, dS = 125, dT = 96;   // 3.1, 2.6, 2.0 ms at 48 kHz: how much later the overheads hear each
        for (int i = 0; i < n; ++i)
        {
            kickM[(size_t) i] = kit.kick[(size_t) i] + 0.05f * kit.snare[(size_t) i] + nz (rng);
            snareT[(size_t) i] = kit.snare[(size_t) i] + 0.2f * kit.kick[(size_t) i] + 0.1f * tom[(size_t) i] + nz (rng);
            snareB[(size_t) i] = -(0.8f * kit.snare[(size_t) i] + 0.15f * kit.kick[(size_t) i]) + nz (rng);
            tomM[(size_t) i] = tom[(size_t) i] + 0.6f * kit.kick[(size_t) i] + 0.2f * kit.snare[(size_t) i] + nz (rng);   // lots of kick
            ohL[(size_t) i] = 0.35f * at (kit.kick, i, dK) + 0.6f * at (kit.snare, i, dS) + 0.4f * at (tom, i, dT) + nz (rng);
            ohR[(size_t) i] = 0.3f * at (kit.kick, i, dK + 5) + 0.55f * at (kit.snare, i, dS + 8) + 0.45f * at (tom, i, dT - 6) + nz (rng);
        }
        std::vector<std::vector<float>> l11 { ohL, kickM, snareT, snareB, tomM, bass }, r11 { ohR, none, none, none, none, none };
        auto r11r = run (l11, r11, { true, false, false, false, false, false }, 0);
        const char* names[] { "overheads", "kick", "snare top", "snare bottom", "tom (kick spill)", "bass" };
        for (int t = 1; t < 6; ++t)
            std::printf ("  kit vs overheads: %-17s invert %d sure %d confidence %.2f offset %+.2f ms  shared attack %.2f low %.2f  polarity attack %+.2f low %+.2f  reason %d\n",
                         names[t], r11r[(size_t) t].invert, r11r[(size_t) t].sure, r11r[(size_t) t].confidence, r11r[(size_t) t].offsetMs,
                         r11r[(size_t) t].sharedAttack, r11r[(size_t) t].sharedLow, r11r[(size_t) t].attackPolarity, r11r[(size_t) t].lowPolarity,
                         (int) r11r[(size_t) t].reason);
        CHECK (! r11r[1].invert && r11r[1].sure && std::abs (r11r[1].offsetMs + 3.1f) < 0.3f);
        CHECK (! r11r[2].invert && r11r[2].sure && std::abs (r11r[2].offsetMs + 2.6f) < 0.3f);
        CHECK (r11r[3].invert && r11r[3].sure && std::abs (r11r[3].offsetMs + 2.6f) < 0.3f);
        // (the tom mic's attacks are mostly snare spill here: its offset reads between its own and the snare's)
        CHECK (! r11r[4].invert && r11r[4].sure && r11r[4].offsetMs < -1.8f && r11r[4].offsetMs > -2.8f);
        CHECK (! r11r[5].sure && ! r11r[5].invert && r11r[5].reason == ps::Reason::littleShared);

        // (1.5.0, the owner) a tom mic that is mostly spill: it hears the kick and the snare from behind, where its
        // pickup is upside down. Hit often, its own hits decide (the mic is the right way up for its tom); hit twice,
        // only the spill can, and says so
        for (int every : { 1, 5 })
        {
            std::vector<float> tom2 ((size_t) n, 0.0f), tomR ((size_t) n), ohL2 ((size_t) n), ohR2 ((size_t) n);
            std::mt19937 stick (47);
            std::normal_distribution<float> click (0.0f, 1.0f);
            for (int i = 0; i < n; ++i)
            {
                const double sec = i / rate + 0.375;
                const int hit = (int) std::floor (sec);
                const double t = sec - hit;
                if (hit % every == 0)
                    tom2[(size_t) i] = (float) (0.7 * std::exp (-t * 6.0) * std::sin (2 * pi * 95.0 * t) + (t < 0.004 ? 0.5 * std::exp (-t * 1500.0) * click (stick) : 0.0));   // body + the stick's click
            }
            std::mt19937 rng2 (43);
            std::normal_distribution<float> nz2 (0.0f, 0.01f);
            for (int i = 0; i < n; ++i)
            {
                tomR[(size_t) i] = tom2[(size_t) i] - 0.15f * kit.kick[(size_t) i] - 0.12f * kit.snare[(size_t) i] + nz2 (rng2);   // spill ~13 dB under its tom
                ohL2[(size_t) i] = 0.35f * at (kit.kick, i, dK) + 0.6f * at (kit.snare, i, dS) + 0.4f * at (tom2, i, dT) + nz2 (rng2);
                ohR2[(size_t) i] = 0.3f * at (kit.kick, i, dK + 5) + 0.55f * at (kit.snare, i, dS + 8) + 0.45f * at (tom2, i, dT - 6) + nz2 (rng2);
            }
            std::vector<std::vector<float>> lt { ohL2, kickM, tomR }, rt { ohR2, none, none };
            const auto rr = run (lt, rt, { true, false, false }, 0);
            std::printf ("  tom mostly spill, a hit every %d s: own hits %d from own %d invert %d sure %d confidence %.2f offset %+.2f\n",
                         every, rr[2].ownHits, rr[2].fromOwnHits, rr[2].invert, rr[2].sure, rr[2].confidence, rr[2].offsetMs);
            if (every == 1) CHECK (rr[2].ownHits >= 8 && rr[2].fromOwnHits && ! rr[2].invert && rr[2].sure && std::abs (rr[2].offsetMs + 2.0f) < 0.4f);
            else CHECK (rr[2].ownHits == 2 && ! rr[2].fromOwnHits && rr[2].invert);
            CHECK (rr[1].ownHits >= 8 && ! rr[1].invert && rr[1].sure);   // (the kick mic: its own kicks; a kick's tail into the next counts as one)
        }

        // (1.4.0, the owner) every stereo track's own sides, the reference's too. The spaced pair as it is: its sides
        // agree (each drum reaches them at different times), nothing for the reference to do
        std::printf ("  overheads' sides: known %d opposite %d confidence %.2f offset %+.2f ms\n", r11r[0].sidesKnown,
                     r11r[0].sidesOpposite, r11r[0].sidesConfidence, r11r[0].sidesOffsetMs);
        CHECK (r11r[0].sidesKnown && ! r11r[0].sidesOpposite && ! r11r[0].invert && r11r[0].side == ps::Side::both);
        // its right side upside down: the reference's own proposal is to flip its right; the others are judged as if
        // it were (kick, snare top stay, the bottom still flips)
        auto ohRn = ohR;
        for (auto& v : ohRn) v = -v;
        std::vector<std::vector<float>> r12 { ohRn, none, none, none, none, none };
        auto r12r = run (l11, r12, { true, false, false, false, false, false }, 0);
        std::printf ("  overheads' right upside down: invert %d side %d sure %d; kick %d snare top %d bottom %d tom %d\n", r12r[0].invert,
                     (int) r12r[0].side, r12r[0].sure, r12r[1].invert, r12r[2].invert, r12r[3].invert, r12r[4].invert);
        CHECK (r12r[0].sidesOpposite && r12r[0].invert && r12r[0].side == ps::Side::right && r12r[0].sure);
        CHECK (! r12r[1].invert && r12r[1].sure && ! r12r[2].invert && r12r[2].sure && r12r[3].invert && r12r[3].sure && ! r12r[4].invert);
        // its left side upside down instead: the left flips
        auto ohLn = ohL;
        for (auto& v : ohLn) v = -v;
        std::vector<std::vector<float>> l13 { ohLn, kickM, snareT, snareB, tomM, bass };
        auto r13r = run (l13, r11, { true, false, false, false, false, false }, 0);
        CHECK (r13r[0].invert && r13r[0].side == ps::Side::left && ! r13r[1].invert && ! r13r[2].invert && r13r[3].invert);
        // a stereo snare bus (top left, bottom right: upside down against each other) and a room pair later than the
        // overheads, as they are: the bus flips its right side only, the room nothing
        std::vector<float> roomL ((size_t) n), roomR ((size_t) n);
        for (int i = 0; i < n; ++i) { roomL[(size_t) i] = 0.8f * at (ohL, i, 200); roomR[(size_t) i] = 0.8f * at (ohR, i, 260) + nz (rng); }
        std::vector<std::vector<float>> l14 { ohL, kickM, snareT, roomL }, r14 { ohR, none, snareB, roomR };
        auto r14r = run (l14, r14, { true, false, true, true }, 0);
        std::printf ("  snare bus: opposite %d invert %d side %d sure %d; room: opposite %d invert %d sure %d\n", r14r[2].sidesOpposite,
                     r14r[2].invert, (int) r14r[2].side, r14r[2].sure, r14r[3].sidesOpposite, r14r[3].invert, r14r[3].sure);
        CHECK (r14r[2].sidesOpposite && r14r[2].invert && r14r[2].side == ps::Side::right);
        CHECK (r14r[3].sidesKnown && ! r14r[3].sidesOpposite && ! r14r[3].invert);
        CHECK (! r14r[0].invert && ! r14r[1].invert);

        // PairWatch: one stereo track on its own, live
        auto watch = [&] (const std::vector<float>& a, const std::vector<float>& b, double seconds)
        {
            ps::PairWatch w;
            w.start (rate);
            const int total = std::min ((int) a.size(), (int) (seconds * rate));
            for (int i = 0; i + 480 <= total; i += 480) w.feed (a.data() + i, b.data() + i, 480);
            return w.verdict();
        };
        const auto wSame = watch (ohL, ohR, 10.0), wOpp = watch (ohL, ohRn, 10.0), wShort = watch (ohL, ohRn, 2.0);
        const auto wBus = watch (snareT, snareB, 10.0), wApart = watch (kickM, bass, 10.0);
        std::printf ("  watch: overheads known %d same %d (%.2f); right upside down opposite %d (%.2f); snare bus opposite %d; kick vs bass known %d\n",
                     wSame.known, wSame.same, wSame.confidence, wOpp.opposite, wOpp.confidence, wBus.opposite, wApart.known);
        CHECK (wSame.known && wSame.same && ! wSame.opposite);
        CHECK (wOpp.known && wOpp.opposite);
        CHECK (! wShort.known && wShort.seconds < 2.5f);   // (not before 3 s of sound)
        CHECK (wBus.opposite);
        CHECK (! wApart.opposite);
        {   // silence changes nothing; it forgets on reset(); it follows a change within its memory
            ps::PairWatch w;
            w.start (rate);
            for (int i = 0; i + 480 <= n; i += 480) w.feed (ohL.data() + i, ohRn.data() + i, 480);
            std::vector<float> zero (480, 0.0f);
            for (int k = 0; k < 500; ++k) w.feed (zero.data(), zero.data(), 480);
            CHECK (w.verdict().opposite);
            for (int rep = 0; rep < 3; ++rep)
                for (int i = 0; i + 480 <= n; i += 480) w.feed (ohL.data() + i, ohR.data() + i, 480);
            CHECK (w.verdict().same);
            w.reset();
            CHECK (! w.verdict().known && w.verdict().seconds == 0.0f);
        }
    }
    // 20 tracks (the one-at-a-time search): every odd one upside down
    {
        std::vector<std::vector<float>> l20, r20;
        std::vector<bool> s20 (20, false);
        for (int t = 0; t < 20; ++t)
        {
            const float sgn = t % 2 ? -1.0f : 1.0f;
            l20.push_back (mix (kit, sgn * (0.3f + 0.03f * t), sgn * (1.0f - 0.04f * t), 0, 0.02f, 100 + t));
            r20.push_back ({});
        }
        auto r7 = run (l20, r20, s20, 0);
        bool right7 = true;
        for (int t = 0; t < 20; ++t) right7 = right7 && r7[(size_t) t].invert == (t % 2 == 1);
        CHECK (right7);
    }
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
