#include "AutoPolarity.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>

namespace ox
{
namespace
{
// what the bus's words mean (the same for Ox and OxLite: a session may mix both)
enum BusWord { wSession = 0, wState, wLeader, wLeaderBeat, wMask, wReference, wApply, wListened, wJoined };
enum SlotWord { sProposal = 0, sProposalSession, sHeard, sApplied, sOffset, sSigns, sJoin };
constexpr int64_t leaderStaleMs = 3000;   // a leader silent this long has gone: its session no longer counts

uint64_t pack (const Proposal& p)
{
    auto q = [] (float v, float lo, float hi) { return (uint64_t) std::lround (std::clamp ((v - lo) / (hi - lo), 0.0f, 1.0f) * 65535.0f); };
    return 1ull | (uint64_t) p.hasSignal << 1 | (uint64_t) p.invert << 2 | (uint64_t) p.sure << 3 | (uint64_t) (p.side & 3) << 4
         | (uint64_t) p.quiet << 6 | (uint64_t) (p.reason & 3) << 7
         | (uint64_t) std::clamp (p.ownHits, 0, 7) << 9 | (uint64_t) p.fromOwnHits << 12
         | q (p.confidence, -1.0f, 1.0f) << 16 | q (p.lowGainDb, -30.0f, 30.0f) << 32 | q (p.leftRight, -1.0f, 1.0f) << 48;
}

Proposal unpack (uint64_t w)
{
    Proposal p;
    p.valid = w & 1;
    if (! p.valid) return p;
    auto q = [] (uint64_t v, float lo, float hi) { return lo + (hi - lo) * (float) (v & 0xffff) / 65535.0f; };
    p.hasSignal = (w >> 1) & 1; p.invert = (w >> 2) & 1; p.sure = (w >> 3) & 1; p.side = (int) ((w >> 4) & 3); p.quiet = (w >> 6) & 1; p.reason = (int) ((w >> 7) & 3);
    p.ownHits = (int) ((w >> 9) & 7); p.fromOwnHits = (w >> 12) & 1;
    p.confidence = q (w >> 16, -1.0f, 1.0f); p.lowGainDb = q (w >> 32, -30.0f, 30.0f); p.leftRight = q (w >> 48, -1.0f, 1.0f);
    return p;
}

// the offset readout: known, ms x 100 (signed 32), correlation x 10000 (signed 16)
uint64_t packOffset (const Proposal& p)
{
    const auto ms = (uint32_t) (int32_t) std::lround (std::clamp (p.offsetMs, -100.0f, 100.0f) * 100.0f);
    const auto corr = (uint16_t) (int16_t) std::lround (std::clamp (p.offsetCorrelation, -1.0f, 1.0f) * 10000.0f);
    return (uint64_t) p.offsetKnown | (uint64_t) ms << 8 | (uint64_t) corr << 40;
}
void unpackOffset (uint64_t w, Proposal& p)
{
    p.offsetKnown = w & 1;
    p.offsetMs = (float) (int32_t) (uint32_t) ((w >> 8) & 0xffffffffull) / 100.0f;
    p.offsetCorrelation = (float) (int16_t) (uint16_t) ((w >> 40) & 0xffff) / 10000.0f;
}

// what an instance's polarity does now (its own word, every tick): bit 0 left flipped, bit 1 right flipped, bit 2 known
uint64_t packSigns (std::array<int, 2> s) { return 4ull | (s[0] < 0 ? 1ull : 0ull) | (s[1] < 0 ? 2ull : 0ull); }

// (the owner) a proposal as what the track should end up as: both / one side / none flipped
void setFlips (Proposal& p, bool left, bool right)
{
    p.invert = left || right;
    p.side = left && right ? 0 : left ? 1 : right ? 2 : 0;
}

bool inMask (uint64_t mask, int slot) { return slot >= 0 && slot < 64 && ((mask >> slot) & 1); }
}

struct AutoPolarity::Worker
{
    uint64_t session = 0;
    std::vector<int> slots;            // participants, in the dialog's order
    std::vector<bool> stereo;
    int reference = -1;                // index into slots
    double rate = 48000.0;
    ps::Scan scan;
    static constexpr int chunk = 1024;
    std::vector<std::vector<float>> left, right;
    std::vector<int64_t> lastWritten, lastChangeMs, lastSignalMs;
    int64_t cursor = -1;
    double listened = 0.0;
    int64_t lastPublishMs = 0, lastResultMs = 0;
    // (the owner: proposals that change after showing are confusing) a row shows a proposal only after enough sound,
    // and changes it only when the new verdict has held for `steadyFor` results in a row (one a second: 3 s)
    static constexpr double firstAfter = 5.0;
    static constexpr int steadyFor = 3;
    std::vector<Proposal> shown;
    std::vector<uint32_t> pendingKey;
    std::vector<int> streak;
    static uint32_t verdict (const Proposal& p)
    { return (uint32_t) p.hasSignal | (uint32_t) p.invert << 1 | (uint32_t) p.side << 2 | (uint32_t) p.sure << 4; }
    std::thread thread;
    std::atomic<bool> stop { false };
    std::mutex work;                   // (one pass at a time: the thread, or a test)

    void pass (il::Bus& bus)
    {
        std::lock_guard<std::mutex> lock (work);
        const int64_t now = il::Bus::steadyMs();
        const int n = (int) slots.size();
        const auto& lay = bus.layout();
        std::vector<char> active ((size_t) n, 0);
        int64_t newestValid = 0, end = INT64_MAX, oldestKept = INT64_MIN;
        bool any = false;
        for (int p = 0; p < n; ++p)
        {
            const int64_t w = bus.writtenTo (slots[(size_t) p]);
            if (w != lastWritten[(size_t) p]) { lastWritten[(size_t) p] = w; lastChangeMs[(size_t) p] = now; }
            active[(size_t) p] = w > 0 && now - lastChangeMs[(size_t) p] < 400;   // (a track the host stopped processing drops out)
            if (! active[(size_t) p]) continue;
            any = true;
            newestValid = std::max (newestValid, bus.validFrom (slots[(size_t) p]));
            end = std::min (end, w);
            oldestKept = std::max (oldestKept, w - (int64_t) lay.frames + (int64_t) lay.frames / 4 + chunk);
        }
        if (any)
        {
            if (cursor < 0) cursor = std::max (newestValid, end - (int64_t) lay.frames / 4);   // start near now
            cursor = std::max ({ cursor, newestValid, oldestKept });   // after a jump, or if this fell behind
            std::vector<const float*> l ((size_t) n), r ((size_t) n);
            std::vector<float*> out (2);
            bool audible = false;
            while (end - cursor >= chunk && ! stop.load())
            {
                for (int p = 0; p < n; ++p)
                {
                    out[0] = left[(size_t) p].data(); out[1] = right[(size_t) p].data();
                    const bool ok = active[(size_t) p] && bus.read (slots[(size_t) p], cursor, chunk, out.data(), 2);
                    l[(size_t) p] = ok ? left[(size_t) p].data() : nullptr;
                    r[(size_t) p] = ok && stereo[(size_t) p] ? right[(size_t) p].data() : nullptr;
                    if (ok)
                    {
                        double e = 0.0;
                        for (int i = 0; i < chunk; ++i) e += (double) left[(size_t) p][(size_t) i] * left[(size_t) p][(size_t) i];
                        if (e / chunk > 1.0e-12) { lastSignalMs[(size_t) p] = now; audible = true; }   // (above -120 dBFS)
                    }
                }
                scan.feed (l.data(), r.data(), chunk);
                cursor += chunk;
                if (audible) listened += chunk / rate;   // (the owner: only time with sound counts as listening)
                audible = false;
            }
        }
        const bool eager = AutoPolarity::testsDriveWork;   // (tests run faster than the clock: publish every pass)
        if (eager || now - lastPublishMs >= 200)
        {
            lastPublishMs = now;
            bus.word (wListened).store ((uint64_t) std::lround (listened * 100.0));
            for (int p = 0; p < n; ++p)
            {
                const uint64_t heard = (uint64_t) std::lround (scan.secondsWithSound (p) * 100.0f) & 0x7fffffffffffffffull;
                const bool now500 = now - lastSignalMs[(size_t) p] < 500;
                bus.word (slots[(size_t) p], sHeard).store (heard | (uint64_t) now500 << 63);
            }
        }
        if ((eager || now - lastResultMs >= 1000) && listened >= firstAfter)
        {
            lastResultMs = now;
            const auto results = scan.result();
            if (shown.size() != (size_t) n) { shown.assign ((size_t) n, {}); pendingKey.assign ((size_t) n, 0xffffffffu); streak.assign ((size_t) n, 0); }
            for (int p = 0; p < n; ++p)
            {
                const auto& t = results[(size_t) p];
                Proposal pr;
                pr.valid = true; pr.hasSignal = t.hasSignal; pr.invert = t.invert; pr.sure = t.sure; pr.quiet = t.quiet; pr.reason = (int) t.reason;
                pr.side = t.side == ps::Side::left ? 1 : t.side == ps::Side::right ? 2 : 0;
                pr.confidence = t.confidence; pr.lowGainDb = t.lowGainDb; pr.leftRight = t.leftRight;
                pr.offsetKnown = t.offsetKnown; pr.offsetMs = t.offsetMs; pr.offsetCorrelation = t.offsetCorrelation;
                pr.ownHits = t.ownHits; pr.fromOwnHits = t.fromOwnHits;
                if (p == reference)   // (the owner) the reference heard as it sounds now: its proposal is a change from that
                {
                    const uint64_t sg = bus.word (slots[(size_t) p], sSigns).load();
                    const bool nowL = (sg & 4) && (sg & 1), nowR = (sg & 4) && (sg & 2);
                    const bool flipL = t.invert && t.side != ps::Side::right, flipR = t.invert && t.side != ps::Side::left;
                    setFlips (pr, nowL != flipL, nowR != flipR);
                    pr.sure = true; pr.offsetKnown = false;
                }
                // steady: the same verdict as shown updates its numbers; a new one waits until it has held
                auto& s = shown[(size_t) p];
                const uint32_t key = verdict (pr);
                if (s.valid && key == verdict (s)) { s = pr; streak[(size_t) p] = 0; pendingKey[(size_t) p] = 0xffffffffu; }
                else
                {
                    if (key == pendingKey[(size_t) p]) ++streak[(size_t) p];
                    else { pendingKey[(size_t) p] = key; streak[(size_t) p] = 1; }
                    if (streak[(size_t) p] >= steadyFor) { s = pr; streak[(size_t) p] = 0; pendingKey[(size_t) p] = 0xffffffffu; }
                }
                if (! s.valid) continue;
                pr = s;
                bus.word (slots[(size_t) p], sOffset).store (packOffset (pr));
                bus.word (slots[(size_t) p], sProposal).store (pack (pr));
                bus.word (slots[(size_t) p], sProposalSession).store (session);
            }
        }
    }
};

AutoPolarity::AutoPolarity (Hooks h, std::string name) : hooks (std::move (h)), busName (std::move (name))
{
#if ! defined(__APPLE__)
    return;   // (the owner: macOS only for now; the bus itself works everywhere)
#endif
    bus = il::Bus::open (busName);
    if (bus == nullptr) return;
    id = il::Bus::newId();
    slot = bus->claim (id);
    // (the owner: the dialog lists the tracks as the mixer shows them, left to right) a plug-in isn't told where its
    // channel sits, so the order instances joined stands in for it: a host opening a song makes them channel by channel
    if (slot >= 0) bus->word (slot, sJoin).store (bus->word (wJoined).fetch_add (1) + 1);
}

bool AutoPolarity::isMainOutput (const std::string& name)
{
    // (the owner) the song's final mix (the sum of every other track and bus) is no track to compare: its channel's names
    std::string n;
    for (char c : name) n += (char) std::tolower ((unsigned char) c);
    while (! n.empty() && n.back() == ' ') n.pop_back();
    if (n == "stereo out" || n == "stereo output" || n == "master" || n == "main out" || n == "main output" || n == "surround") return true;
    for (const char* prefix : { "output ", "out " })   // "Output 1-2", "Out 3-4"
    {
        const std::string pre = prefix;
        if (n.rfind (pre, 0) != 0 || n.size() == pre.size()) continue;
        bool numbers = true;
        for (size_t i = pre.size(); i < n.size(); ++i) numbers = numbers && (std::isdigit ((unsigned char) n[i]) || n[i] == '-');
        if (numbers) return true;
    }
    return false;
}

AutoPolarity::~AutoPolarity()
{
    if (worker != nullptr) cancel();
    if (bus != nullptr && slot >= 0) bus->release (slot, id);
}

void AutoPolarity::prepare (int maxFrames) { scratch.assign ((size_t) std::max (0, maxFrames) * 2, 0.0f); }

void AutoPolarity::listen (bool playing, int64_t timeline, const float* const* channels, int numChannels, int numFrames) noexcept
{
    if (! playing || ! streaming.load (std::memory_order_relaxed) || bus == nullptr || slot < 0 || numFrames <= 0) return;
    if (isReference.load (std::memory_order_relaxed))   // the reference: as it sounds now (its flip included)
    {
        const int sl = refSignL.load (std::memory_order_relaxed), sr = refSignR.load (std::memory_order_relaxed);
        if (sl != 1 || sr != 1)
        {
            if ((int) scratch.size() < numFrames * 2) return;   // (prepare() made room; a bigger block: skip it)
            float* out[2] { scratch.data(), scratch.data() + numFrames };
            const int ch = std::min (numChannels, 2);
            for (int c = 0; c < ch; ++c)
                for (int i = 0; i < numFrames; ++i) out[c][i] = channels[c][i] * (float) (c == 0 ? sl : sr);
            bus->write (slot, timeline, out, ch, numFrames);
            return;
        }
    }
    bus->write (slot, timeline, channels, numChannels, numFrames);
}

void AutoPolarity::tick()
{
    if (! available()) return;
    const int64_t now = il::Bus::steadyMs();
    if (now - lastBeat >= 500) { bus->beat (slot, id); lastBeat = now; }
    const std::string name = hooks.trackName ? hooks.trackName() : std::string();
    const int ch = hooks.channels ? hooks.channels() : 2;
    const double rate = hooks.sampleRate ? hooks.sampleRate() : 48000.0;
    const std::string key = name + "|" + std::to_string (ch) + "|" + std::to_string ((int64_t) rate);
    if (key != described) { bus->describe (slot, id, name, (uint32_t) ch, rate); described = key; }
    if (worker != nullptr) bus->word (wLeaderBeat).store ((uint64_t) now);

    // taking part: the session listens (its leader alive) and this slot is in it
    const uint64_t session = bus->word (wSession).load();
    const bool alive = session != 0 && now - (int64_t) bus->word (wLeaderBeat).load() < leaderStaleMs;
    const uint64_t mask = bus->word (wMask).load();
    const bool taking = alive && inMask (mask, slot);
    const auto state = (Session) bus->word (wState).load();
    const bool ref = taking && (int) bus->word (wReference).load() == slot;
    if (hooks.signsNow)
    {
        const auto s = hooks.signsNow();
        bus->word (slot, sSigns).store (packSigns (s));
        if (ref) { refSignL = s[0]; refSignR = s[1]; }
    }
    isReference = ref;
    streaming = taking && state == Session::listening;

    // Apply: each instance sets its own (the reference stays as it is, but for a one-side fix of its own sides)
    if (taking && bus->word (wApply).load() == session && bus->word (slot, sApplied).load() != session)
    {
        if (bus->word (slot, sProposalSession).load() == session && hooks.apply)
        {
            const Proposal p = unpack (bus->word (slot, sProposal).load());
            bool change = p.valid;
            if (ref && p.valid && hooks.signsNow)
            {
                const auto s = hooks.signsNow();
                Proposal now;
                setFlips (now, s[0] < 0, s[1] < 0);
                change = now.invert != p.invert || now.side != p.side;
            }
            if (change) hooks.apply (p);
        }
        bus->word (slot, sApplied).store (session);
    }
    // the leader: once everyone applied (or 3 s on: an instance gone meanwhile), the session ends
    if (worker != nullptr && state == Session::applying)
    {
        bool all = true;
        for (int s : worker->slots) all = all && bus->word (s, sApplied).load() == session;
        if (all || now - appliedAtMs > 3000) finishSession();
    }
}

std::vector<PeerRow> AutoPolarity::rows() const
{
    std::vector<PeerRow> out;
    if (! available()) return out;
    const int64_t now = il::Bus::steadyMs();
    const uint64_t session = bus->word (wSession).load();
    const bool alive = session != 0 && now - (int64_t) bus->word (wLeaderBeat).load() < leaderStaleMs;
    const uint64_t mask = alive ? bus->word (wMask).load() : 0;
    const bool mine = worker != nullptr;
    std::vector<std::pair<uint64_t, PeerRow>> found;
    for (const auto& info : bus->live())
    {
        if (isMainOutput (info.name)) continue;
        PeerRow r;
        r.slot = info.slot; r.name = info.name; r.channels = (int) info.channels; r.sampleRate = info.sampleRate;
        r.self = info.slot == slot;
        r.taking = inMask (mask, info.slot);
        r.busy = r.taking && ! mine;
        r.reference = r.taking && (int) bus->word (wReference).load() == info.slot;
        if (r.taking)
        {
            const uint64_t heard = bus->word (info.slot, sHeard).load();
            r.seconds = (float) (heard & 0x7fffffffffffffffull) / 100.0f;
            r.signalNow = heard >> 63;
            if (bus->word (info.slot, sProposalSession).load() == session)
            {
                r.proposal = unpack (bus->word (info.slot, sProposal).load());
                unpackOffset (bus->word (info.slot, sOffset).load(), r.proposal);
            }
        }
        found.push_back ({ bus->word (info.slot, sJoin).load(), r });
    }
    std::stable_sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& f : found) out.push_back (f.second);
    return out;
}

Session AutoPolarity::session() const
{
    if (! available() || worker == nullptr) return Session::idle;
    return (Session) bus->word (wState).load();
}

bool AutoPolarity::otherSessionRunning() const
{
    if (! available() || worker != nullptr) return false;
    return bus->word (wSession).load() != 0 && il::Bus::steadyMs() - (int64_t) bus->word (wLeaderBeat).load() < leaderStaleMs;
}

float AutoPolarity::listenedSeconds() const
{
    return available() && worker != nullptr ? (float) bus->word (wListened).load() / 100.0f : 0.0f;
}

bool AutoPolarity::start (const std::vector<int>& slots, int referenceSlot)
{
    if (! available() || otherSessionRunning() || slots.empty()) return false;
    if (worker != nullptr) cancel();
    uint64_t mask = 0;
    for (int s : slots) if (s >= 0 && s < 64) mask |= 1ull << s;
    auto w = std::make_unique<Worker>();
    w->session = il::Bus::newId();
    w->rate = hooks.sampleRate ? hooks.sampleRate() : 48000.0;
    for (const auto& info : bus->live())
    {
        if (! inMask (mask, info.slot)) continue;
        if (info.sampleRate > 0.0 && std::abs (info.sampleRate - w->rate) > 0.5) continue;   // (another rate: can't line up)
        w->slots.push_back (info.slot);
        w->stereo.push_back (info.channels >= 2);
        if (info.slot == referenceSlot) w->reference = (int) w->slots.size() - 1;
    }
    if (w->slots.empty()) return false;
    mask = 0;
    for (int s : w->slots) { mask |= 1ull << s; bus->word (s, sApplied).store (0); bus->word (s, sProposalSession).store (0); bus->word (s, sHeard).store (0); bus->word (s, sOffset).store (0); }
    const size_t n = w->slots.size();
    w->left.assign (n, std::vector<float> (Worker::chunk));
    w->right.assign (n, std::vector<float> (Worker::chunk));
    w->lastWritten.assign (n, -1); w->lastChangeMs.assign (n, 0); w->lastSignalMs.assign (n, -100000);
    w->scan.start (w->rate, w->stereo, w->reference);
    const int64_t now = il::Bus::steadyMs();
    bus->word (wLeaderBeat).store ((uint64_t) now);
    bus->word (wLeader).store (id);
    bus->word (wMask).store (mask);
    bus->word (wReference).store ((uint64_t) (referenceSlot >= 0 ? referenceSlot : 0xffff));
    bus->word (wApply).store (0);
    bus->word (wListened).store (0);
    bus->word (wState).store ((uint64_t) Session::listening);
    bus->word (wSession).store (w->session);
    worker = std::move (w);
    if (! testsDriveWork)
    {
        auto* wk = worker.get();
        il::Bus* b = bus.get();
        wk->thread = std::thread ([wk, b]
        {
            while (! wk->stop.load())
            {
                wk->pass (*b);
                std::this_thread::sleep_for (std::chrono::milliseconds (20));
            }
        });
    }
    tick();
    return true;
}

void AutoPolarity::workForTests()
{
    if (worker != nullptr) worker->pass (*bus);
}

void AutoPolarity::apply()
{
    if (worker == nullptr) return;
    stopWorker();                 // (no more listening: the proposal as it stands now, worked out once more)
    worker->stop = false;
    worker->lastResultMs = -100000;
    worker->pass (*bus);
    worker->stop = true;
    bus->word (wState).store ((uint64_t) Session::applying);
    bus->word (wApply).store (worker->session);
    appliedAtMs = il::Bus::steadyMs();
    tick();
}

void AutoPolarity::cancel()
{
    if (worker == nullptr) return;
    finishSession();
}

void AutoPolarity::stopWorker()
{
    if (worker == nullptr) return;
    worker->stop = true;
    if (worker->thread.joinable()) worker->thread.join();
}

void AutoPolarity::finishSession()
{
    stopWorker();
    if (bus != nullptr && bus->word (wLeader).load() == id)
    {
        bus->word (wState).store ((uint64_t) Session::idle);
        bus->word (wSession).store (0);
        bus->word (wMask).store (0);
        bus->word (wApply).store (0);
    }
    worker.reset();
    streaming = false;
    isReference = false;
}
} // namespace ox
