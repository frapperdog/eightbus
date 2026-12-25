// Counts audio cycles that the mixer missed or finished too late. Runs in the audio thread.
#pragma once
#include <cstdint>

namespace eightbus {

// PipeWire's own recovery flag is only raised for the node that drives the graph, which the mixer is not.
class CycleWatch {
public:
    struct Cycle {
        uint32_t clock;  // the device that drives the graph
        uint32_t rate;
        uint64_t position, duration;  // samples
        uint64_t deadline;            // when the next cycle begins, in nanoseconds, 0 if unknown
    };
    // True if cycles were skipped since the last one. A run of skipped cycles counts once.
    bool begin(const Cycle& now) {
        const bool same = known_ && now.clock == last_.clock && now.rate == last_.rate;
        const bool skipped = same && now.position != last_.position + last_.duration;
        const bool counted = late_;  // the late cycle is what made it skip
        last_ = now;
        known_ = true;
        late_ = false;
        return skipped && !counted;
    }
    // True if the cycle that began last ended after its deadline.
    bool end(uint64_t nanoseconds) {
        late_ = known_ && last_.deadline != 0 && nanoseconds > last_.deadline;
        return late_;
    }

private:
    Cycle last_{};
    bool known_ = false, late_ = false;
};

}  // namespace eightbus
