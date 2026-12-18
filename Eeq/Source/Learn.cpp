#include "Learn.h"
#include <chrono>
#include <cmath>

namespace eeq
{
namespace
{
constexpr int tapSize = 1 << 17;   // ~2.7 s at 48 kHz (the worker reads every 50 ms)

bool isDrum (rs::Source s) { return s == rs::Source::snareTom || s == rs::Source::kick; }

// the same proposal: as many bands, each within a twelfth of an octave of one before
bool sameProposal (const std::vector<rs::Finding>& a, const std::vector<rs::Finding>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::abs (std::log2 (a[i].hz / b[i].hz)) > 1.0 / 12.0) return false;
    return true;
}
}

Learner::Learner() { tap.prepare (tapSize); chunk.assign (tapSize, 0.0f); }
Learner::~Learner() { quit = true; listening = false; join(); }

void Learner::prepare (double sampleRate)
{
    if (sampleRate == rate) return;
    cancel();
    rate = sampleRate;
}

void Learner::start (const rs::Settings& settings)
{
    cancel();
    asked = settings;
    scanner.start (rate, settings);
    tap.clear();
    consumed = tap.written();
    heard = 0.0;
    hits = 0;
    popCount = 0;
    popEar.reset();
    if (settings.source == rs::Source::voice)
    {
        popEar = fx::createPopGuard();
        popEar->set (fx::pops::amount, 50.0f);
        popEar->prepare (rate, 1, tapSize);
    }
    lastPublished = 0.0;
    steadySince = 0.0;
    byItself = false;
    wasTooShort = false;
    {
        std::lock_guard<std::mutex> g (lock);
        found.clear();
        recognition = {};
        recognition.source = settings.source;
    }
    quit = false;
    currentPhase = Phase::listening;
    listening = true;
    if (! threadless)
        worker = std::thread ([this]
        {
            while (! quit.load())
            {
                step();
                if (! listening.load()) break;
                std::this_thread::sleep_for (std::chrono::milliseconds (50));
            }
            if (! quit.load()) finish();
        });
}

void Learner::step()
{
    const std::uint64_t now = tap.written();
    int count = (int) std::min<std::uint64_t> (now - consumed, (std::uint64_t) tapSize);
    consumed = now;
    if (count > 0)
    {
        count = tap.readLatest (chunk.data(), count);
        scanner.add (chunk.data(), count);
        countPops (count);
    }
    heard = scanner.secondsHeard();
    hits = scanner.hits();
    if (heard.load() >= maxSeconds) { byItself = true; listening = false; }   // enough: it stops by itself
    if (heard.load() - lastPublished >= 0.5)
    {
        lastPublished = heard.load();
        auto f = scanner.findings();
        auto r = scanner.recognised();
        if (asked.source != rs::Source::general) r.source = asked.source;
        const bool enough = learnedEnough (f, r);
        {
            std::lock_guard<std::mutex> g (lock);
            found = std::move (f);
            recognition = r;
        }
        if (enough) { byItself = true; listening = false; }
    }
}

bool Learner::learnedEnough (const std::vector<rs::Finding>& now, const rs::Recognition& r)
{
    std::vector<rs::Finding> before;
    {
        std::lock_guard<std::mutex> g (lock);
        before = found;
    }
    if (! sameProposal (now, before)) steadySince = heard.load();
    const double s = heard.load(), steady = s - steadySince;
    if (isDrum (r.source))
    {
        const int h = scanner.hits();
        // (0.7.2) by drumMaxSeconds only with drumRingHits clean hits: under that no ring is measured at all (the owner's
        // snare, fast passages: 2 clean hits in 12 s and its 1.09 kHz ring unseen); then on to maxSeconds
        if ((h >= 2 * drumHits && s >= drumSeconds) || (s >= drumMaxSeconds && h >= drumRingHits)) return true;
        return h >= drumHits && s >= drumSeconds && steady >= steadySeconds;
    }
    return s >= otherSeconds && steady >= steadySeconds;
}

void Learner::finish()
{
    // (listening has ended: what is left in the tap is the last of it)
    const std::uint64_t now = tap.written();
    if (int count = (int) std::min<std::uint64_t> (now - consumed, (std::uint64_t) tapSize); count > 0)
    {
        consumed = now;
        count = tap.readLatest (chunk.data(), count);
        scanner.add (chunk.data(), count);
        countPops (count);
    }
    heard = scanner.secondsHeard();
    hits = scanner.hits();
    if (heard.load() < minSeconds)
    {
        wasTooShort = true;
        currentPhase = Phase::idle;
        return;
    }
    auto f = scanner.findings();
    auto r = scanner.recognised();
    if (asked.source != rs::Source::general) r.source = asked.source;
    const double release = scanner.releaseMs (f);
    {
        std::lock_guard<std::mutex> g (lock);
        found = std::move (f);
        recognition = r;
        proposedRelease = release;
    }
    currentPhase = Phase::ready;
}

void Learner::countPops (int count)
{
    if (popEar == nullptr || count <= 0) return;
    float* p[1] = { chunk.data() };   // (scanned already: Pop Guard may change it)
    fx::Buffer view (p, 1, count);
    popEar->process (view);
    if (auto* v = dynamic_cast<fx::PopView*> (popEar.get())) popCount = v->popsHeard();
}

void Learner::join()
{
    if (worker.joinable() && worker.get_id() != std::this_thread::get_id()) worker.join();
}

void Learner::stop()
{
    if (currentPhase.load() != Phase::listening) return;
    currentPhase = Phase::finishing;
    listening = false;
    if (threadless || ! worker.joinable()) finish();
    // (otherwise the worker sees it within 50 ms, makes the last analysis and sets ready: nothing waits for it here)
}

void Learner::cancel()
{
    quit = true;
    listening = false;
    join();
    currentPhase = Phase::idle;
}

std::vector<rs::Finding> Learner::latest() const
{
    std::lock_guard<std::mutex> g (lock);
    return found;
}

rs::Recognition Learner::recognised() const
{
    std::lock_guard<std::mutex> g (lock);
    return recognition;
}

double Learner::releaseMs() const
{
    std::lock_guard<std::mutex> g (lock);
    return proposedRelease;
}

bool Learner::takeReady (std::vector<rs::Finding>& findings)
{
    // the worker ends by itself (stopped, or it learned enough); while it is still finishing nothing waits here
    if (currentPhase.load() == Phase::listening && ! listening.load()) currentPhase = Phase::finishing;
    if (currentPhase.load() != Phase::ready) return false;
    join();   // (it has set ready as its very last step: this returns at once)
    findings = latest();
    currentPhase = Phase::idle;
    return true;
}

void Learner::workForTests()
{
    if (currentPhase.load() != Phase::listening) return;
    step();
    if (! listening.load()) { currentPhase = Phase::finishing; finish(); }
}
} // namespace eeq
