#pragma once
// How far a long render has got (1.0.2, the owner: a progress window while a chain is applied). The render fills it
// in on its own thread; the window (or the web page) reads it. A render reports to the progress set for its thread
// (`ScopedRenderProgress`), so the effect library's calls need no new parameter: EffectChain says which step it is
// on, a range-by-range apply says which range.
#include <atomic>
#include <mutex>
#include <string>

namespace wuv
{
struct RenderProgress
{
    void set (int stepNumber, int stepCount, std::string stepName)
    {
        const std::lock_guard<std::mutex> l (lock);
        step = stepNumber; steps = stepCount; name = std::move (stepName);
    }
    struct Now { int step = 0, steps = 0; std::string name; };
    Now now() const
    {
        const std::lock_guard<std::mutex> l (lock);
        return { step, steps, name };
    }
    std::atomic<bool> finished { false };

private:
    mutable std::mutex lock;
    int step = 0, steps = 0;
    std::string name;
};

// The progress the current thread's render reports to (null: nobody is watching)
inline RenderProgress*& currentRenderProgress()
{
    thread_local RenderProgress* p = nullptr;
    return p;
}

struct ScopedRenderProgress
{
    explicit ScopedRenderProgress (RenderProgress* p) : before (currentRenderProgress()) { currentRenderProgress() = p; }
    ~ScopedRenderProgress() { currentRenderProgress() = before; }
    ScopedRenderProgress (const ScopedRenderProgress&) = delete;
    ScopedRenderProgress& operator= (const ScopedRenderProgress&) = delete;

private:
    RenderProgress* before;
};

inline void reportRenderStep (int stepNumber, int stepCount, const std::string& name)
{
    if (auto* p = currentRenderProgress()) p->set (stepNumber, stepCount, name);
}
} // namespace wuv
