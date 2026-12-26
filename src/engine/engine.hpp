// Connects the control thread's parameter values to the mixer on the audio thread.
#pragma once
#include <array>
#include <atomic>
#include <bitset>
#include <vector>

#include "dsp/mixer.hpp"
#include "engine/passage.hpp"
#include "engine/ring.hpp"

namespace eightbus {

class Engine {
public:
    static constexpr int kMostFrames = 8192;  // PipeWire's default upper limit
    static constexpr int kPassages = 1 + kNetworkStreams;

    Engine();

    // Control thread.
    void setValues(const std::vector<double>& values);  // indexed like params()
    bool flush();                                       // false when the queue was full: call again later

    // The channels that the device on a bus plays, one bit each from FL up, or 0 without a device.
    void setDeviceChannels(int bus, unsigned mask) { deviceChannels_[bus].store(mask, std::memory_order_relaxed); }

    Meters& meters() { return mixer_.meters(); }

    // From buses to the recorder (0) and the network (1 to 8), after the bus limiter.
    std::array<Passage, kPassages>& taps() { return taps_; }
    // From the player (0) and the network (1 to 8) into strips, as if a device had sent it.
    std::array<Passage, kPassages>& feeds() { return feeds_; }
    // What the audio thread runs at, or 0 before its first cycle.
    int rate() const { return sharedRate_.load(std::memory_order_relaxed); }
    int frames() const { return sharedFrames_.load(std::memory_order_relaxed); }

    // Audio thread.
    void process(const float* const* in, float* const* out, int frames, double rate);

private:
    struct Change {
        int slot;
        Setting setting;
    };
    std::vector<Setting> wanted_, next_;
    std::bitset<kSlots> dirty_;
    Ring<Change, 1024> changes_;

    std::array<Passage, kPassages> taps_, feeds_;
    // Stand in for ports that are not linked, or that a feed is added to.
    std::vector<float> scratch_;
    std::atomic<int> sharedRate_{0}, sharedFrames_{0};

    std::array<std::atomic<unsigned>, kBuses> deviceChannels_{};

    Mixer mixer_;
    double rate_ = 0;
    bool started_ = false;
};

}  // namespace eightbus
