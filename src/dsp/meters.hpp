// Peak levels passed from the audio thread to the main thread without waiting on either side.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>

#include "protocol/params.hpp"

namespace eightbus {

struct Meters {
    std::array<std::atomic<float>, kInputPorts> before{};  // strips, before the fader
    std::array<std::atomic<float>, kInputPorts> after{};   // strips, after fader, mute and solo
    std::array<std::atomic<float>, kOutputPorts> bus{};

    // Audio thread.
    static void raise(std::atomic<float>& slot, float peak) {
        slot.store(std::max(peak, slot.load(std::memory_order_relaxed)), std::memory_order_relaxed);
    }
    // Main thread: the highest peak since the last call. Losing the race with raise() only
    // means a peak is reported twice.
    static float take(std::atomic<float>& slot) { return slot.exchange(0.0f, std::memory_order_relaxed); }
};

}  // namespace eightbus
