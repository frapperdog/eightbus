// Noise removal with RNNoise, which works on 10 ms frames at 48 kHz.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "dsp/ramp.hpp"
#include "dsp/resampler.hpp"

struct DenoiseState;

namespace eightbus {

// Delays the strip by latency() samples while on, and by nothing when off.
// Everything is allocated by the constructor.
class Denoiser {
public:
    // Strips that start their frames at different times share the load between callbacks.
    explicit Denoiser(int stagger = 0);
    void set(bool on, float amount, double rate, bool snap);
    bool active() const { return !mix_.silent(); }
    void process(float* const* audio, int channels, int n);
    double latency() const { return latency_; }  // in samples, whole at 48 kHz

    static constexpr int kFrame = 480;
    static constexpr double kMilliseconds = 30;  // at 48 kHz; resampling adds under 2 ms at other rates

private:
    static constexpr int kModelRate = 48000;
    static constexpr int kQueue = 1 << 14;
    struct Free {
        void operator()(DenoiseState* state) const;
    };
    struct Channel {
        std::unique_ptr<DenoiseState, Free> model;
        Resampler in, out;
        std::array<float, kFrame> frame{};
        std::array<std::array<float, kFrame>, 2> past{};  // what the model has not given back yet
        std::array<float, kQueue> ready{};
        int write = 0;
    };
    void restart();
    void runFrame(int channels);

    std::array<Channel, 2> channels_;
    Ramp mix_, dry_;
    double rate_ = 0;
    int stagger_, filled_ = 0, read_ = 0, waiting_ = 0;
    double latency_ = 0;
    bool alike_ = false;
};

}  // namespace eightbus
