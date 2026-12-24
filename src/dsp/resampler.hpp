// Sample rate conversion with a windowed sinc.
#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace eightbus {

// The shape both converters read from. Zero from 16 onwards.
class SincTable {
public:
    static constexpr int kLobes = 16;
    // 'squeeze' stretches the kernel when going down, so that nothing above the new limit folds back.
    static float squeeze(double from, double to);
    static int reach(float squeeze, int most);
    static float at(const float* table, float place);
    static const float* data();

private:
    static constexpr int kPerLobe = 256;
};

// From one whole-number rate to another. Counts in integers, so it never drifts.
class Resampler {
public:
    void set(int from, int to);
    // Takes one sample and writes what became due. Returns how many samples that was.
    int push(float in, float* out);
    int delay() const { return half_; }  // in samples of the incoming rate
    static constexpr int kMostRatio = 16;

private:
    static constexpr int kHistory = 1024;
    const float* table_ = SincTable::data();
    std::array<float, kHistory> history_{};
    int from_ = 1, to_ = 1, next_ = 0, half_ = SincTable::kLobes, at_ = 0;
    float squeeze_ = 1;
};

// For sources with a clock of their own: the ratio may change with every sample.
class Varispeed {
public:
    static constexpr int kMostRatio = 32;
    void set(double from, double to, int channels);
    // Takes one frame and gives every frame that became due to put(channel, sample), channel by channel.
    // 'trim' above 1 reads faster, so fewer frames come out.
    template <typename Put>
    void push(const float* frame, double trim, Put put) {
        for (int c = 0; c < channels_; ++c) history_[static_cast<std::size_t>(at_ * channels_ + c)] = frame[c];
        for (; next_ < 1; next_ += step_ * trim) {
            for (int k = 0; k < 2 * half_; ++k) weights_[k] = SincTable::at(table_, (static_cast<float>(k - half_) + static_cast<float>(next_)) * squeeze_) * squeeze_;
            for (int c = 0; c < channels_; ++c) {
                float sum = 0;
                for (int k = 0; k < 2 * half_; ++k) sum += weights_[k] * history_[static_cast<std::size_t>(((at_ - k) & (kHistory - 1)) * channels_ + c)];
                put(c, sum);
            }
        }
        next_ -= 1;
        at_ = (at_ + 1) & (kHistory - 1);
    }

private:
    static constexpr int kHistory = 1024;
    const float* table_ = SincTable::data();
    std::vector<float> history_;
    std::array<float, kHistory> weights_{};
    double next_ = 0, step_ = 1;
    int channels_ = 1, half_ = SincTable::kLobes, at_ = 0;
    float squeeze_ = 1;
};

}  // namespace eightbus
