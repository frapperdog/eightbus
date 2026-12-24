#include "dsp/resampler.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eightbus {

const float* SincTable::data() {
    static const auto values = [] {
        std::vector<float> all(kLobes * kPerLobe + 2);
        for (int i = 0; i < kLobes * kPerLobe; ++i) {
            const double x = static_cast<double>(i) / kPerLobe, a = std::numbers::pi * x;
            const double window = 0.42 + 0.5 * std::cos(a / kLobes) + 0.08 * std::cos(2 * a / kLobes);
            all[i] = static_cast<float>((i ? std::sin(a) / a : 1) * window);
        }
        return all;
    }();
    return values.data();
}

float SincTable::squeeze(double from, double to) { return static_cast<float>(0.94 * std::min(1.0, to / from)); }

int SincTable::reach(float squeeze, int most) { return std::min(static_cast<int>(std::ceil(static_cast<float>(kLobes) / squeeze)), most); }

float SincTable::at(const float* table, float place) {
    place = std::fabs(place) * kPerLobe;
    const int i = static_cast<int>(place);
    if (i >= kLobes * kPerLobe) return 0;
    return table[i] + (table[i + 1] - table[i]) * (place - static_cast<float>(i));
}

void Resampler::set(int from, int to) {
    from_ = from;
    to_ = to;
    next_ = 0;
    at_ = 0;
    history_.fill(0);
    squeeze_ = SincTable::squeeze(from, to);
    half_ = SincTable::reach(squeeze_, kHistory / 2 - 1);
}

int Resampler::push(float in, float* out) {
    history_[at_] = in;
    int made = 0;
    for (; next_ < to_; next_ += from_) {
        const float part = static_cast<float>(next_) / static_cast<float>(to_);
        float sum = 0;
        for (int k = 0; k < 2 * half_; ++k) sum += history_[(at_ - k) & (kHistory - 1)] * SincTable::at(table_, (static_cast<float>(k - half_) + part) * squeeze_);
        out[made++] = sum * squeeze_;
    }
    next_ -= to_;
    at_ = (at_ + 1) & (kHistory - 1);
    return made;
}

void Varispeed::set(double from, double to, int channels) {
    step_ = from / to;
    channels_ = channels;
    next_ = 0;
    at_ = 0;
    history_.assign(static_cast<std::size_t>(kHistory * channels), 0.0f);
    squeeze_ = SincTable::squeeze(from, to);
    half_ = SincTable::reach(squeeze_, kHistory / 2 - 1);
}

}  // namespace eightbus
