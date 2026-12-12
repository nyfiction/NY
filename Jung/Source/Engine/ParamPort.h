// Where the engine's parameter values live (1.0.2). A plug-in shell owns them (the host reads, writes and automates
// them); the engine reads the real values on the audio thread and sets values on the message thread, always by the
// table's index (ParamTable.h). ParamStore below is the plain store, for the tools, the tests and any shell that
// keeps no values of its own.

#pragma once

#include "ParamTable.h"
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace jung
{
class ParamPort
{
public:
    virtual ~ParamPort() = default;

    // The real value (a choice's index, a toggle's 0 / 1), lock-free: the audio thread reads it every block.
    virtual const std::atomic<float>* realValue (int index) const = 0;
    // The host's 0..1 value.
    virtual float normalised (int index) const = 0;
    // Sets the 0..1 value and tells the host (automation, the host's own display).
    virtual void setNormalised (int index, float value) = 0;

    // Helpers in real units (message thread).
    float real (int index) const { return params::table()[(size_t) index].fromNormalised (normalised (index)); }
    void setReal (int index, float value) { setNormalised (index, params::table()[(size_t) index].toNormalised (value)); }
    void setDefault (int index) { setNormalised (index, params::table()[(size_t) index].defaultNormalised()); }
    float real (std::string_view id) const { return real (params::indexOf (id)); }
    void setReal (std::string_view id, float value)
    {
        if (const int i = params::indexOf (id); i >= 0)
            setReal (i, value);
    }
};

// The plain store: every parameter's value as a host's parameter keeps it, plus its real value for the audio thread.
class ParamStore final : public ParamPort
{
public:
    ParamStore()
        : values (params::table().size()), reals (params::table().size())
    {
        for (size_t i = 0; i < values.size(); ++i)
        {
            const auto& info = params::table()[i];
            store ((int) i, info.kind == params::Kind::toggle ? info.defaultValue : info.defaultValue);
        }
    }

    const std::atomic<float>* realValue (int index) const override { return &reals[(size_t) index]; }
    float normalised (int index) const override
    {
        const auto& info = params::table()[(size_t) index];
        const float v = values[(size_t) index].load (std::memory_order_relaxed);
        return info.kind == params::Kind::toggle ? v : info.toNormalised (v);
    }
    void setNormalised (int index, float n) override
    {
        const auto& info = params::table()[(size_t) index];
        store (index, info.kind == params::Kind::toggle ? n : info.fromNormalised (n));
        if (onChange)
            onChange (index, n);
    }

    // Called after every setNormalised (a shell tells its host here).
    std::function<void (int index, float normalised)> onChange;

private:
    // What a host parameter of that kind keeps: a toggle its 0..1 value as given, the others their real value.
    void store (int index, float v)
    {
        values[(size_t) index].store (v, std::memory_order_relaxed);
        const auto& info = params::table()[(size_t) index];
        reals[(size_t) index].store (info.fromNormalised (info.kind == params::Kind::toggle ? v : info.toNormalised (v)),
                                     std::memory_order_relaxed);
    }

    std::vector<std::atomic<float>> values;
    std::vector<std::atomic<float>> reals;
};
} // namespace jung
