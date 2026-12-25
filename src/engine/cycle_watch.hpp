// Counts audio cycles that the mixer missed or was still busy with when the next one began. Runs in the audio thread.
#pragma once
#include <cstdint>

namespace eightbus {

// PipeWire's own recovery flag is only raised for the node that drives the graph, which the mixer is not.
// The time at which the next cycle is expected is no use either: a sound card may start it later, so a cycle
// can end after that and still be in time. Only the start of the next cycle tells.
class CycleWatch {
public:
    struct Cycle {
        uint32_t clock;  // the device that drives the graph
        uint32_t rate;
        uint64_t position, duration;  // samples
        uint64_t started;             // nanoseconds
    };
    // True if the mixer was held up since the last cycle. However many cycles that took, it counts once.
    bool begin(const Cycle& now) {
        const bool same = known_ && now.clock == last_.clock && now.rate == last_.rate;
        const bool skipped = now.position != last_.position + last_.duration;
        const bool late = now.started < ended_;
        last_ = now;
        known_ = true;
        return same && (skipped || late);
    }
    void end(uint64_t nanoseconds) { ended_ = nanoseconds; }

private:
    Cycle last_{};
    uint64_t ended_ = 0;
    bool known_ = false;
};

}  // namespace eightbus
