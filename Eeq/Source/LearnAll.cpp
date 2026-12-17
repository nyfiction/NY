#include "LearnAll.h"
#include <algorithm>

namespace eeq
{
namespace
{
// the bus's words: 0 the latest request's number, 1 the request STOP ALL was pressed for
constexpr int requestWord = 0, stopWord = 1;
// a slot's words: 0 (request << 8) | status, 1 tenths of a second its Learn has heard, 2 what it heard it as + 1
constexpr int statusWord = 0, secondsWord = 1, sourceWord = 2;
constexpr int64_t beatMs = 1000, staleMs = 5000;
il::Layout layout() { return { 128, 1, 16 }; }   // no audio goes over it: words and slots only
}

LearnAll::LearnAll (Hooks h) : hooks (std::move (h))
{
    bus = il::Bus::open (busForTests.empty() ? std::string (busName) : busForTests, layout());
    if (bus == nullptr) return;
    id = il::Bus::newId();
    slot = bus->claim (id, staleMs);
    if (slot < 0) return;
    bus->word (slot, statusWord).store (0);
    // an instance that comes later does not start a request made before it
    seen = bus->word (requestWord).load();
    stopSeen = bus->word (stopWord).load();
    lastBeat = il::Bus::steadyMs();
}

LearnAll::~LearnAll()
{
    if (available())
    {
        bus->word (slot, statusWord).store (0);
        bus->release (slot, id);
    }
}

void LearnAll::tick()
{
    if (! available()) return;
    const int64_t now = il::Bus::steadyMs();
    if (now - lastBeat >= beatMs) { bus->beat (slot, id); lastBeat = now; }
    if (const uint64_t r = bus->word (requestWord).load(); r != seen)
    {
        seen = r;
        joined = r;
        if (hooks.start) hooks.start();
    }
    if (const uint64_t s = bus->word (stopWord).load(); s != stopSeen)
    {
        stopSeen = s;
        if (s == joined && joined != 0 && hooks.stop) hooks.stop();
    }
    publish();
}

void LearnAll::publish()
{
    if (! available()) return;
    if (hooks.name)
        if (auto n = hooks.name(); n != described) { described = n; bus->describe (slot, id, n, 1, 0.0); }
    if (joined == 0) return;
    const double heard = hooks.seconds ? hooks.seconds() : 0.0;
    bus->word (slot, secondsWord).store ((uint64_t) std::max (0.0, heard * 10.0 + 0.5));
    bus->word (slot, sourceWord).store ((uint64_t) std::max (0, (hooks.source ? hooks.source() : -1) + 1));
    const uint64_t st = hooks.status ? (uint64_t) hooks.status() : 0;
    bus->word (slot, statusWord).store ((joined << 8) | (st & 0xff));
}

void LearnAll::requestAll()
{
    if (! available()) return;
    bus->word (requestWord).fetch_add (1);
    tick();   // this instance starts at once; the others on their next tick
}

void LearnAll::leave()
{
    if (! available() || joined == 0) return;
    publish();   // (how it ended, kept for the request's list)
    joined = 0;
}

void LearnAll::requestStop()
{
    if (! available()) return;
    bus->word (stopWord).store (bus->word (requestWord).load());
    tick();
}

LearnAll::Overview LearnAll::overview() const
{
    Overview o;
    if (! available()) return o;
    o.request = bus->word (requestWord).load();
    if (o.request == 0) return o;
    for (const auto& s : bus->live (staleMs))
    {
        const uint64_t w = bus->word (s.slot, statusWord).load();
        if ((w >> 8) != o.request) continue;   // not (yet) in this request
        ++o.total;
        Row row;
        row.name = s.name;
        row.status = (Status) (w & 0xff);
        if (row.status < listening || row.status > stopped) row.status = stopped;
        row.seconds = (float) bus->word (s.slot, secondsWord).load() / 10.0f;
        row.source = (int) bus->word (s.slot, sourceWord).load() - 1;
        row.self = s.slot == slot;
        o.rows.push_back (row);
        switch (w & 0xff)
        {
            case listening: ++o.listening; break;
            case working:   ++o.working; break;
            case set:       ++o.set; break;
            case tooLittle: ++o.tooLittle; break;
            default:        ++o.stopped; break;
        }
    }
    auto rank = [] (const Row& r) { return r.status == listening ? 0 : r.status == working ? 1 : 2; };
    std::stable_sort (o.rows.begin(), o.rows.end(), [&] (const Row& a, const Row& b) { return rank (a) < rank (b); });
    return o;
}

bool LearnAll::joinedLatest() const
{
    return available() && joined != 0 && joined == bus->word (requestWord).load();
}
} // namespace eeq
