#pragma once
// Auto polarity (0.15.0, the owner's design): Ox and OxLite instances on a kit's mics listen together and propose which
// tracks to turn upside down so the low end adds up. Every instance joins a shared bus (InstanceLink) and, while a
// session it takes part in listens, sends its input there (before Ox's own polarity, so it never hears its own flip;
// the reference sends what it sounds like now, flip included, since it stays as it is). The instance where the user
// pressed Start leads: a background thread reads everyone's input lined up on the host's timeline, PolarityScan
// works out the proposal, and each instance applies its own on Apply (its parameters, with host gestures: undo,
// automation and the project see it). Nothing changes the sound until Apply. macOS only for now (the owner, 2026-12-16):
// elsewhere available() is false and the panel's AUTO button is shown disabled.
#include <InstanceLink/Bus.h>
#include <PolarityScan/Scan.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ox
{
struct Proposal
{
    bool valid = false;        // a proposal exists (the leader has worked one out)
    bool hasSignal = false;
    bool invert = false;
    bool sure = false;
    bool quiet = false;        // a quiet track (decided all the same: the analysis level-matches the tracks)
    int reason = 0;            // (PolarityScan 1.3.0) why not sure: 0 -, 1 no signal, 2 mostly spill, 3 unclear
    int ownHits = 0;           // (PolarityScan 1.5.0) its own hits heard (7: 7 or more)
    bool fromOwnHits = false;  // decided from them, not from the spill around them
    int side = 0;              // 0 both, 1 left, 2 right (Input/Polarity side's choices)
                               // (what the track should end up as; the reference's too: its own sides may need a fix)
    float confidence = 0.0f, lowGainDb = 0.0f, leftRight = 0.0f;
    // (0.15.0, the owner: a readout) how far in time from the reference: + later, - earlier; known when clear
    bool offsetKnown = false;
    float offsetMs = 0.0f, offsetCorrelation = 0.0f;
};

enum class Session { idle, listening, applying };

// One row of the dialog: an instance on the bus
struct PeerRow
{
    int slot = -1;
    std::string name;          // its track's name ("" if the host never said)
    int channels = 0;
    double sampleRate = 0.0;
    bool self = false;         // this instance
    bool busy = false;         // in a session another instance leads
    bool taking = false;       // takes part in the session (while one runs)
    bool reference = false;
    float seconds = 0.0f;      // how long it has had sound so far
    bool signalNow = false;    // heard something in the last moment
    Proposal proposal;
};

class AutoPolarity
{
public:
    // One bus per product (the owner: Ox meets Ox, OxLite meets OxLite); in-process (InstanceLink)
    static constexpr const char* oxBus = "Ox.polarity.1";
    static constexpr const char* liteBus = "OxLite.polarity.1";
    struct Hooks
    {
        std::function<std::string()> trackName;          // message thread
        std::function<int()> channels;
        std::function<double()> sampleRate;
        std::function<std::array<int, 2>()> signsNow;    // what the track's polarity does now (+1 / -1 per side)
        std::function<void (const Proposal&)> apply;     // message thread: set this instance's polarity
    };
    AutoPolarity (Hooks hooks, std::string busName);
    ~AutoPolarity();

    bool available() const noexcept { return bus != nullptr && slot >= 0; }

    // Audio thread: this block's input (before Ox's polarity) at the host's timeline position. Sends it while a
    // session this instance takes part in listens and the transport plays; else returns at once.
    void listen (bool playing, int64_t timeline, const float* const* channels, int numChannels, int numFrames) noexcept;
    void prepare (int maxFrames);   // (not the audio thread) room for the reference's signs

    // Message thread (a timer calls tick() 10 times a second: heartbeat, the host's track name, taking part, Apply)
    void tick();
    std::vector<PeerRow> rows() const;   // every instance on the bus but the final mix's, in the order they joined (the
                                         // mixer's, left to right, when a song opens), with the session's state
    static bool isMainOutput (const std::string& trackName);   // the song's final mix ("Stereo Out", "Output 1-2", ...)
    Session session() const;
    bool leading() const noexcept { return worker != nullptr; }
    bool otherSessionRunning() const;    // another instance leads a session now: Start waits
    float listenedSeconds() const;       // in this instance's session
    bool start (const std::vector<int>& slots, int referenceSlot);   // false if another session runs
    void apply();                        // the leader: every instance applies its proposal
    void cancel();                       // the leader: stop, nothing changes

    // tests: the leader's work runs when workForTests() is called, not on a thread of its own
    inline static bool testsDriveWork = false;
    void workForTests();

private:
    Hooks hooks;
    std::string busName;
    std::unique_ptr<il::Bus> bus;
    uint64_t id = 0;
    int slot = -1;
    int64_t lastBeat = 0, appliedAtMs = 0;
    std::string described;
    std::atomic<bool> streaming { false }, isReference { false };
    std::atomic<int> refSignL { 1 }, refSignR { 1 };
    std::vector<float> scratch;   // the reference's input with its signs (audio thread)

    // the leader's
    struct Worker;
    std::unique_ptr<Worker> worker;
    void stopWorker();
    void finishSession();
};
} // namespace ox
