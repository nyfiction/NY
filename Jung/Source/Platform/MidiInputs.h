// The Mac's MIDI inputs, opened by Jung itself (0.79.0's two keyboards; plain CoreMIDI since 1.0.2): while a
// keyboard's role is unknown, every note-on from every input is reported with the input's name, so the engine can
// tell which keyboard Logic's notes came from.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace jung
{
namespace platform
{
double millisecondsNow();   // a steady clock, in ms (CoreMIDI's and the engine's time base)
}

class MidiInputWatcher
{
public:
    using NoteFn = std::function<void (const std::string& device, int note, int channel, double ms)>;

    explicit MidiInputWatcher (NoteFn onNote);   // opens every input; notes arrive on CoreMIDI's thread
    ~MidiInputWatcher();

    int count() const { return opened; }
    static int deviceCount();
    static std::vector<std::string> deviceNames();   // each input's name, as Jung shows and saves it

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    int opened = 0;
};
} // namespace jung
