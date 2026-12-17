// LEARN ALL (0.4.0, the owner, 2026-12-16: "in an open Eeq panel, tell ALL the Eeq instances in the project to start
// learning, and after playing see that they all finished and set themselves"). Every Eeq joins one shared bus
// (InstanceLink, as Ox's auto polarity: in-process, the first instance makes it, the last one frees it) and says
// there how its Learn is doing. A request is a number on the bus: each instance sees it on its own timer (its panel
// open or not), starts its Learn, and reports listening / working / set; its Learn stops by itself as always and its
// plug-in's timer applies the result. STOP ALL asks every instance still listening in that request to finish now.
// Instances a host runs in another process are not seen.
//
// Message thread only (the plug-in's 10 Hz timer and the panel); nothing here touches the audio thread.
#pragma once

#include <InstanceLink/Bus.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace eeq
{
class LearnAll
{
public:
    static constexpr const char* busName = "Eeq.learnAll.1";
    inline static std::string busForTests;   // tests: a bus of their own

    // what an instance says about its Learn in the current request
    enum Status : uint64_t { none = 0, listening = 1, working = 2, set = 3, tooLittle = 4, stopped = 5 };

    struct Hooks
    {
        std::function<void()> start;       // start this instance's Learn
        std::function<void()> stop;        // finish it now (it applies what it heard)
        std::function<Status()> status;    // how this instance's Learn is doing
        std::function<std::string()> name; // its track's name, as the host says it ("" if it never does)
        std::function<double()> seconds;   // how much sound its Learn has heard
        std::function<int()> source;       // what it heard the sound as (ResonanceScan's rs::Source; -1: not known)
    };
    explicit LearnAll (Hooks hooks);
    ~LearnAll();
    bool available() const noexcept { return bus != nullptr && slot >= 0; }

    void tick();            // the plug-in's timer: heartbeat, a new request or stop, this instance's status
    void requestAll();      // LEARN ALL: every instance on the bus (this one too) starts learning
    void requestStop();     // STOP ALL
    // (0.4.2, the owner: "after LEARN ALL, LEARN means just this instance") this instance's own LEARN or CLEAR: it
    // reports how it ended and takes no further part in the request (a later STOP ALL doesn't touch it; its new
    // Learn is not counted as the request's)
    void leave();

    // the latest request, as the instances report it: one row per instance in it (0.4.1, the owner: "which
    // channel's Eeq hasn't finished learning yet")
    struct Row
    {
        std::string name;   // its track's name ("" if the host never said)
        Status status = none;
        float seconds = 0.0f;
        int source = -1;    // what it heard the sound as (rs::Source; -1: not known yet)
        bool self = false;  // this instance
        bool finished() const { return status != listening && status != working; }
    };
    struct Overview
    {
        uint64_t request = 0;   // 0: none yet
        int total = 0, listening = 0, working = 0, set = 0, tooLittle = 0, stopped = 0;
        bool running() const { return listening + working > 0; }
        int done() const { return set + tooLittle + stopped; }
        std::vector<Row> rows;   // the unfinished first (listening, then working), then the finished; in order of joining
    };
    Overview overview() const;
    bool joinedLatest() const;   // this instance takes part in the latest request

private:
    Hooks hooks;
    std::unique_ptr<il::Bus> bus;
    uint64_t id = 0, seen = 0, stopSeen = 0, joined = 0;
    int slot = -1;
    int64_t lastBeat = 0;
    std::string described;
    void publish();
};
} // namespace eeq
