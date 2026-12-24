// Pitch and formant shifting for one voice. The sound is cut into pieces two pitch periods long,
// which are laid down closer together or further apart (pitch) and played faster or slower (formant).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dsp/processors.hpp"

namespace eightbus {

// Delays the strip by latency() samples while on, and by nothing when off.
// Everything is allocated by the constructor.
class PitchShifter {
public:
    static constexpr double kMilliseconds = 21.5;
    PitchShifter();
    void set(const Setting& s, double rate, bool snap);
    bool active() const { return !mix_.silent(); }
    void process(float* const* audio, int channels, int n);
    int latency() const { return delay_; }

private:
    static constexpr int kHistory = 1 << 15, kThin = 512, kGrains = 24;
    struct Grain {
        double from = 0, to = 0;  // its centre in the recording and in the output
        float left = 1, right = 1, speed = 1, gain = 1;
        bool on = false;
    };
    void restart();
    void listen();  // finds the current pitch period
    void place();   // lays down the next piece
    double pulse(double centre, double period) const;  // how far the loudest part of a period is from its centre
    static float at(const float* history, double position);

    std::vector<float> dry_[2], wet_[2], hann_;
    std::array<float, kThin> thin_{};  // mono at about 6 kHz, for finding the pitch
    std::array<Grain, kGrains> grains_;
    std::array<EqCell, 2> guard_;  // removes what a raised formant would fold back
    Ramp mix_, share_;
    double rate_ = 0, ratio_ = 1, longest_ = 1, period_ = 1;
    double nextFrom_ = 0, nextTo_ = 0;
    float speed_ = 1, left_ = 1, low1_ = 0, low2_ = 0, sum_ = 0;
    int64_t now_ = 0;
    int delay_ = 0, waiting_ = 0, thinBy_ = 8, thinCount_ = 0, thinAt_ = 0, listenIn_ = 0;
    bool voiced_ = false, lastVoiced_ = false;
};

}  // namespace eightbus
