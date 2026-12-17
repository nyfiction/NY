// InstanceLink's tests: slots, descriptions, the timeline-indexed ring (jumps, overwrites), words, two handles on one
// name sharing a block (and the last to go freeing it), and another thread writing while this one reads.
#include "InstanceLink/Bus.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <atomic>
#include <thread>

static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    const std::string name = "ILtest";
    il::Bus::remove (name);
    il::Layout lay { 8, 2, 4096 };
    auto bus = il::Bus::open (name, lay);
    CHECK (bus != nullptr);
    if (bus == nullptr) return 1;
    CHECK (il::Bus::open (name, il::Layout { 8, 2, 2048 }) == nullptr);   // another layout under the same name
    CHECK (il::Bus::open (name, il::Layout { 8, 2, 3000 }) == nullptr);   // frames must be a power of two
    {
        auto second = il::Bus::open (name, lay);   // a second handle: the same block
        second->word (5).store (123);
        CHECK (bus->word (5).load() == 123);
    }
    CHECK (bus->word (5).load() == 123);   // (one handle let go: the block stays)

    // slots
    const uint64_t a = il::Bus::newId(), b = il::Bus::newId();
    const int sa = bus->claim (a), sb = bus->claim (b);
    CHECK (sa >= 0 && sb >= 0 && sa != sb);
    bus->describe (sa, a, "Kick In", 1, 48000.0);
    bus->describe (sb, b, "Overheads \xC3\xA9", 2, 48000.0);
    bus->describe (sb, a, "not mine", 2, 48000.0);   // only the owner may
    auto live = bus->live();
    CHECK (live.size() == 2);
    CHECK (bus->info (sa).name == "Kick In" && bus->info (sa).channels == 1);
    CHECK (bus->info (sb).name == "Overheads \xC3\xA9");
    std::string longName (100, 'x');
    longName.replace (62, 2, "\xC3\xA9");   // a 2-byte character across the cut
    bus->describe (sa, a, longName, 1, 48000.0);
    CHECK (bus->info (sa).name.size() == 62);   // cut before the character, not inside it
    for (int i = 2; i < 8; ++i) CHECK (bus->claim (il::Bus::newId()) >= 0);
    CHECK (bus->claim (il::Bus::newId()) == -1);   // full
    CHECK (bus->claim (il::Bus::newId(), 0) >= 0);   // ... unless one has stopped beating (staleMs 0: all are stale)
    bus->release (sa, b);                            // only the owner may
    CHECK (bus->info (sa).owner == a || bus->info (sa).owner != 0);

    // the ring: written in blocks of different sizes at timeline positions
    il::Bus::remove (name);
    bus = il::Bus::open (name, lay);
    const int s = bus->claim (a);
    std::vector<float> l (512), r (512);
    int64_t at = 100000;
    for (int block : { 64, 512, 128, 300 })
    {
        for (int i = 0; i < block; ++i) { l[i] = (float) (at + i); r[i] = -(float) (at + i); }
        const float* ch[] { l.data(), r.data() };
        bus->write (s, at, ch, 2, block);
        at += block;
    }
    CHECK (bus->validFrom (s) == 100000 && bus->writtenTo (s) == at);
    std::vector<float> ol (1000), orr (1000);
    float* out[] { ol.data(), orr.data() };
    CHECK (bus->read (s, 100010, 700, out, 2));
    bool same = true;
    for (int i = 0; i < 700; ++i) same = same && ol[i] == (float) (100010 + i) && orr[i] == -(float) (100010 + i);
    CHECK (same);
    CHECK (! bus->read (s, 99990, 100, out, 2));        // before the kept stretch
    CHECK (! bus->read (s, at - 50, 100, out, 2));      // not written yet
    // a mono block into a 2-channel slot: the second channel reads silent
    {
        const float* ch[] { l.data() };
        bus->write (s, at, ch, 1, 100);
        at += 100;
        CHECK (bus->read (s, at - 100, 100, out, 2) && orr[0] == 0.0f && orr[99] == 0.0f);
    }
    // a jump (a loop back): only the new stretch is kept
    {
        const float* ch[] { l.data(), r.data() };
        bus->write (s, 5000, ch, 2, 256);
        CHECK (bus->validFrom (s) == 5000 && bus->writtenTo (s) == 5256);
        CHECK (! bus->read (s, 100010, 100, out, 2));
        CHECK (bus->read (s, 5000, 256, out, 2) && ol[0] == l[0]);
    }
    // overwritten: far behind the writer
    {
        const float* ch[] { l.data(), r.data() };
        int64_t p = 5256;
        for (int i = 0; i < 40; ++i) { bus->write (s, p, ch, 2, 256); p += 256; }
        CHECK (! bus->read (s, 5000, 256, out, 2));
        CHECK (bus->read (s, p - 1024, 512, out, 2));
    }

    // words
    bus->word (3).store (42);
    bus->word (s, 2).store (7);
    CHECK (bus->word (3).load() == 42 && bus->word (s, 2).load() == 7);

    // another thread: claims a slot, names it and writes a ramp block after block while this one reads behind it
    {
        const uint64_t c = il::Bus::newId();
        std::atomic<int> sc { -1 };
        std::atomic<bool> done { false };
        std::thread writer ([&]
        {
            auto other = il::Bus::open (name, lay);
            const int my = other->claim (c);
            other->describe (my, c, "Snare Top", 1, 44100.0);
            sc = my;
            std::vector<float> x (256);
            int64_t p = 2000000;
            for (int k = 0; k < 400; ++k)
            {
                for (int i = 0; i < 256; ++i) x[(size_t) i] = (float) (p + i);
                const float* ch[] { x.data() };
                other->write (my, p, ch, 1, 256);
                p += 256;
                if (k % 8 == 0) std::this_thread::yield();
            }
            other->word (my, 0).store (99);
            done = true;
        });
        int good = 0, wrong = 0;
        while (! done)
        {
            const int s2 = sc.load();
            if (s2 < 0) continue;
            const int64_t w = bus->writtenTo (s2);
            if (bus->read (s2, w - 1500, 1000, out, 2))
            {
                ++good;
                for (int i = 0; i < 1000; ++i) if (ol[(size_t) i] != (float) (w - 1500 + i)) { ++wrong; break; }
            }
        }
        writer.join();
        CHECK (wrong == 0);   // a read that says yes holds exactly what was written there
        const int s2 = sc.load();
        CHECK (s2 >= 0 && bus->info (s2).name == "Snare Top" && bus->info (s2).sampleRate == 44100.0 && bus->word (s2, 0).load() == 99);
        CHECK (bus->read (s2, bus->writtenTo (s2) - 1000, 1000, out, 2) && orr[500] == 0.0f);
        std::printf ("  reads while writing: %d good\n", good);
    }

    // the last handle to go frees the block: the name is new again
    bus.reset();
    {
        auto fresh = il::Bus::open (name, il::Layout { 8, 2, 2048 });   // (another layout is fine now)
        CHECK (fresh != nullptr && fresh->word (5).load() == 0);
    }

    il::Bus::remove (name);
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
