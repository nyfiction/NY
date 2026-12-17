# InstanceLink

A bus that the instances of one plug-in use to hear one another: a named block of memory shared by every instance in
the process. Made for Ox's auto polarity (each Ox on a drum mic sends its input; one of them listens to all).

- **Slots**: one per instance: an id, its track's name, channels, sample rate, a heartbeat.
- **Audio rings** indexed by the host's timeline position, so instances whose blocks arrive at different times and
  sizes still line up sample for sample. `write()` is the only audio-thread call (no locks, no allocation).
- **Words**: 64-bit atomics the plug-in gives meaning to (a session, its leader, results), for the bus and per slot.

In-process only: the first `Bus::open()` of a name makes the block, the last handle to let go frees it. A plug-in
bundle keeps its own blocks. Instances a host runs in another process are not seen; a bridge between processes could
carry the same data later behind this interface.

Plain C++20, no dependencies. Tests: build this folder on its own (`cmake -S Libs/InstanceLink -B <outside Drive>`) and
run `InstanceLinkTests`. MIT, as the rest of the NY repository.
