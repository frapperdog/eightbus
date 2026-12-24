// The sound processors that add no delay. Each works in place on up to eight channels, changes
// without clicks, and passes audio through bit for bit when off.
#pragma once
#include <array>

#include "dsp/ramp.hpp"
#include "dsp/settings.hpp"

namespace eightbus {

enum class CellType { Peak, LowPass, HighPass, LowShelf, HighShelf, BandPass, Notch };

// One EQ band: a state-variable filter, which stays stable while its settings move.
class EqCell {
public:
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return active_; }
    void process(float* const* audio, int channels, int n);
    // The band's effect at one frequency, in dB. For drawing the curve.
    static double response(const Setting& s, double rate, double freq);

private:
    struct Shape {
        float g = 0, k = 1, m0 = 1, m1 = 0, m2 = 0;
    };
    struct State {
        float a = 0, b = 0;
    };
    static Shape design(const Setting& s, double rate);
    Shape now_, target_, step_;
    std::array<State, kBusChannels> state_{};
    int left_ = 0;
    bool active_ = false, wanted_ = false;
};

// Turns a strip down while it is quieter than the threshold.
class Gate {
public:
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return !mix_.silent(); }
    void process(float* const* audio, int channels, int n);

private:
    struct State {
        float a = 0, b = 0;
    };
    Ramp mix_;
    float open_ = 0, close_ = 0, floor_ = 1, up_ = 2, down_ = 0.5f, decay_ = 0;
    float a1_ = 0, a2_ = 0, a3_ = 0, k_ = 0;  // side-chain band-pass
    bool sidechain_ = false, isOpen_ = false;
    int hold_ = 0, holdLeft_ = 0;
    float level_ = 0, gain_ = 1;
    std::array<State, kBusChannels> filter_{};
};

class Compressor {
public:
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return !mix_.silent(); }
    void process(float* const* audio, int channels, int n);

private:
    float curve(float db) const;
    Ramp mix_, in_, out_;
    float threshold_ = 0, slope_ = 0, knee_ = 0, start_ = 1, attack_ = 1, release_ = 1;
    float peak_ = 0, change_ = 0;  // dB, zero or below
};

// Never lets a sample above the ceiling. It has no look-ahead, so it adds no delay.
class Limiter {
public:
    void set(bool on, float ceilingDb, double rate, bool snap);
    bool active() const { return on_ || ceiling_.moving() || cut_ > 0; }
    void process(float* const* audio, int channels, int n);

private:
    Ramp ceiling_;
    bool on_ = false;
    float keep_ = 0, cut_ = 0;  // cut_ is 1 minus the gain, so tiny values keep their precision
};

// Memory for the longest delay is provided by the owner. Its size is a power of two.
class Delay {
public:
    static constexpr int kCapacity = 1 << 17;  // enough for 500 ms at up to 192 kHz
    void useMemory(float* memory, int capacity = kCapacity) {
        memory_ = memory;
        mask_ = capacity - 1;
    }
    void set(float milliseconds, double rate, bool snap);
    bool active() const { return now_ > 0 || wanted_ > 0 || left_ > 0; }
    void process(float* audio, int n);
    // One sample at a time, for loops: tap() gives what is due and store() takes the next input.
    // The delay must be at least one sample.
    float tap();
    void store(float in);

private:
    float read(int delay) const { return delay > filled_ ? 0.0f : memory_[(at_ - delay) & mask_]; }
    float* memory_ = nullptr;
    int mask_ = 0, now_ = 0, next_ = 0, wanted_ = 0, left_ = 0, fade_ = 1, at_ = 0, filled_ = 0;
};

int rampSamples(double rate, double seconds);

}  // namespace eightbus
