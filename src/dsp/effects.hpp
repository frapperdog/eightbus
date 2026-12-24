// The two shared effects. Strips send to them and buses take from them, always in stereo.
// They stop working by themselves once everything has died away.
#pragma once
#include <array>
#include <cstddef>
#include <vector>

#include "dsp/processors.hpp"

namespace eightbus {

// Sixteen delay lines that feed each other. Loudness for steady sound does not depend on the decay time.
class Reverb {
public:
    Reverb();
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return quiet_ < sleepAfter_; }
    void process(float* left, float* right, int n);  // replaces the input with the effect

private:
    static constexpr int kLines = 16, kSpreaders = 4;
    struct Ring {
        float* memory = nullptr;
        int mask = 0, length = 1, at = 0;
        float read() const { return memory[(at - length) & mask]; }
        void write(float x) {
            memory[at] = x;
            at = (at + 1) & mask;
        }
        void place(float*& free, int capacity);
    };
    void layOut();

    std::vector<float> memory_, predelayMemory_;
    std::array<Delay, 2> predelay_;
    std::array<std::array<Ring, kSpreaders>, 2> spread_;
    std::array<Ring, kLines> lines_;
    std::array<Ramp, kLines> keep_;
    std::array<float, kLines> dull_{};
    Ramp open_, level_;
    double rate_ = 0;
    int quiet_ = 1 << 30, sleepAfter_ = 0;
};

// Echo with its own time for each side.
class Echo {
public:
    Echo();
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return quiet_ < sleepAfter_; }
    void process(float* left, float* right, int n);

private:
    std::vector<float> memory_;
    std::array<Delay, 2> lines_;
    std::array<float, 2> low_{}, high_{};
    Ramp feedback_, lowShare_, highShare_;
    double rate_ = 0;
    int quiet_ = 1 << 30, sleepAfter_ = 0;
};

}  // namespace eightbus
