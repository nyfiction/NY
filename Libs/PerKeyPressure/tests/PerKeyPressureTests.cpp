// Tests for PerKeyPressure.h. No framework: run tests/run_tests.sh (prints "ALL TESTS PASSED").
#include "../include/PerKeyPressure.h"
#include <cstdio>
#include <cmath>

static int failures = 0, checks = 0;
#define CHECK(cond, what) do { ++checks; if (! (cond)) { ++failures; std::printf ("FAILED: %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

using perkey::KeyRouter;
using perkey::PressureLevels;
using Kind = KeyRouter::Event::Kind;

static void routerTests()
{
    // MPE: one key per channel; its channel pressure is its own.
    {
        KeyRouter r;
        r.noteOn (2, 72);
        r.noteOn (3, 40);
        auto a = r.channelPressure (3, 120);
        CHECK (a.kind == Kind::keyPressure && a.note == 40 && a.value == 120, "MPE: channel 3 pressure is key 40's");
        auto b = r.channelPressure (2, 64);
        CHECK (b.kind == Kind::keyPressure && b.note == 72, "MPE: channel 2 pressure is key 72's");
        auto none = r.channelPressure (5, 30);
        CHECK (none.kind == Kind::sharedPressure, "no key on the channel: shared");
    }
    // One channel, two keys: shared. Release order: the key STILL held gets it.
    {
        KeyRouter r;
        r.noteOn (1, 40);
        r.noteOn (1, 72);
        CHECK (r.channelPressure (1, 100).kind == Kind::sharedPressure, "two keys on one channel: shared");
        r.noteOff (1, 72);   // the later key released
        auto e = r.channelPressure (1, 100);
        CHECK (e.kind == Kind::keyPressure && e.note == 40, "later key released: the earlier, still held key");
        r.noteOn (1, 72);
        r.noteOff (1, 40);   // the earlier key released
        auto f = r.channelPressure (1, 100);
        CHECK (f.kind == Kind::keyPressure && f.note == 72, "earlier key released: the later key");
    }
    // Repeated note-on counts once; stray note-off ignored; bad channels ignored.
    {
        KeyRouter r;
        r.noteOn (4, 60);
        r.noteOn (4, 60);
        CHECK (r.keysHeldOn (4) == 1, "repeated note-on counts once");
        r.noteOff (4, 61);
        CHECK (r.keysHeldOn (4) == 1, "a note-off for a key not held changes nothing");
        r.noteOff (4, 60);
        CHECK (r.keysHeldOn (4) == 0, "released");
        r.noteOn (0, 60);
        r.noteOn (17, 60);
        CHECK (r.keysHeldOn (0) == 0 && r.channelPressure (17, 5).kind == Kind::none, "channels outside 1..16 ignored");
        r.noteOn (9, 60);
        r.reset();
        CHECK (r.keysHeldOn (9) == 0, "reset");
    }
    // Poly aftertouch names its key, whatever is held.
    {
        KeyRouter r;
        auto e = r.polyPressure (1, 50, 200);
        CHECK (e.kind == Kind::keyPressure && e.note == 50 && e.value == 127, "poly: its key, value clamped");
    }
}

static void levelTests()
{
    const double sr = 48000.0;
    // Smoothing: 63 % after one time constant, closed form (block-size independent by construction).
    {
        PressureLevels p;
        p.prepare (sr);
        p.setSource (PressureLevels::Source::poly, 0);
        p.keyPressure (40, 1.0f, 0);
        const float s = p.smoothedAt ((int64_t) (0.06 * sr));
        CHECK (std::abs (s - 0.632f) < 0.01f, "63 % after tau");
        CHECK (p.smoothedAt (-100) == p.smoothedAt (0), "a loop back in time holds the value");
    }
    // Levels and hysteresis (defaults 0.4 / 0.8, 0.1 down).
    {
        PressureLevels p;
        p.prepare (sr);
        p.setSource (PressureLevels::Source::poly, 0);
        int64_t t = 0;
        auto settle = [&] (float v) { p.keyPressure (40, v, t); t += (int64_t) sr; return p.evaluate (t); };
        CHECK (settle (0.3f) == 0, "below level 1");
        CHECK (settle (0.5f) == 1, "level 1");
        CHECK (settle (0.35f) == 1, "hysteresis keeps level 1 down to 0.3");
        CHECK (settle (0.25f) == 0, "off below 0.3");
        CHECK (settle (0.9f) == 2, "level 2 (0 -> 2 directly)");
        CHECK (settle (0.75f) == 2, "hysteresis keeps level 2 down to 0.7");
        CHECK (settle (0.6f) == 1, "back to level 1");
    }
    // Sources: per-key vs shared; release resets a key.
    {
        PressureLevels p;
        p.prepare (sr);
        p.setSource (PressureLevels::Source::poly, 0);
        p.sharedPressure (1.0f, 0);
        CHECK (p.currentTarget() == 0.0f, "poly source ignores shared pressure");
        p.setSource (PressureLevels::Source::both, 0);
        CHECK (p.currentTarget() == 1.0f, "both: shared counts");
        p.setSource (PressureLevels::Source::off, 0);
        CHECK (p.currentTarget() == 0.0f, "off");
        p.setSource (PressureLevels::Source::poly, 0);
        p.keyPressure (60, 0.7f, 0);
        p.keyPressure (61, 0.4f, 0);
        CHECK (std::abs (p.currentTarget() - 0.7f) < 1e-6f, "max of the keys");
        p.keyReleased (60, 0);
        CHECK (std::abs (p.currentTarget() - 0.4f) < 1e-6f, "a released key counts no more");
    }
}

int main()
{
    routerTests();
    levelTests();
    std::printf ("PerKeyPressure %s: %d checks, %d failed\n", perkey::version, checks, failures);
    if (failures == 0)
        std::printf ("ALL TESTS PASSED\n");
    return failures == 0 ? 0 : 1;
}
