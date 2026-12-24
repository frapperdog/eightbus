#include "dsp/effects.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eightbus {
namespace {

constexpr double kFade = 0.020;
constexpr float kInaudible = 1e-6f;  // -120 dB
constexpr int kMostRate = 192000;
constexpr int kPredelay = 1 << 18, kEcho = 1 << 19;  // 1 s and 2 s at 192 kHz
constexpr int kLine = 1 << 15, kSpreader = 1 << 13;

// Milliseconds with no common factors, so that the reflections do not pile up into a tone.
constexpr std::array<double, 16> kLineTimes{29.3, 31.9, 34.1, 37.3, 39.7, 42.1, 45.7, 48.1, 51.7, 55.3, 58.1, 62.3, 66.1, 70.9, 74.3, 79.1};
constexpr std::array<std::array<double, 4>, 2> kSpreadTimes{{{4.77, 3.59, 12.73, 9.31}, {5.03, 3.41, 12.11, 9.83}}};
constexpr float kSpread = 0.6f;

// How far a simple one-pole filter moves towards its input in one sample.
float share(double freq, double rate) { return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * freq / rate)); }

void move(Ramp& ramp, float target, double rate, bool snap) {
    if (snap) ramp.snap(target);
    else ramp.moveTo(target, rampSamples(rate, kFade));
}

}  // namespace

// --- Reverb ---

void Reverb::Ring::place(float*& free, int capacity) {
    memory = free;
    mask = capacity - 1;
    free += capacity;
}

Reverb::Reverb() : memory_(kLines * kLine + 2 * kSpreaders * kSpreader), predelayMemory_(2 * static_cast<std::size_t>(kPredelay)) {
    float* free = memory_.data();
    for (Ring& line : lines_) line.place(free, kLine);
    for (auto& side : spread_)
        for (Ring& ring : side) ring.place(free, kSpreader);
    for (int c = 0; c < 2; ++c) predelay_[c].useMemory(&predelayMemory_[static_cast<std::size_t>(c) * kPredelay], kPredelay);
}

void Reverb::layOut() {
    // Above 192 kHz the room gets smaller instead of the memory larger.
    const double rate = std::min(rate_, static_cast<double>(kMostRate));
    for (int k = 0; k < kLines; ++k) lines_[k].length = static_cast<int>(std::lround(kLineTimes[k] * rate / 1000));
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < kSpreaders; ++k) spread_[c][k].length = static_cast<int>(std::lround(kSpreadTimes[c][k] * rate / 1000));
    std::fill(memory_.begin(), memory_.end(), 0.0f);
    dull_.fill(0);
    quiet_ = 1 << 30;
}

void Reverb::set(const Setting& s, double rate, bool snap) {
    if (rate != rate_ || snap) {
        rate_ = rate;
        layOut();
    }
    for (Delay& d : predelay_) d.set(s[reverb::Predelay], rate, snap);
    // Every pass loses the part of 60 dB that matches the time it takes.
    float loss = 0;
    for (int k = 0; k < kLines; ++k) {
        const auto keep = static_cast<float>(std::pow(10.0, -3.0 * lines_[k].length / (rate * s[reverb::Decay])));
        move(keep_[k], keep, rate, snap);
        loss += (1 - keep * keep) / kLines;
    }
    move(level_, std::sqrt(loss), rate, snap);
    move(open_, s[reverb::Damping] >= 20000 ? 1 : share(s[reverb::Damping], rate), rate, snap);
    sleepAfter_ = static_cast<int>(rate * (s[reverb::Predelay] / 1000 + 0.2));
}

void Reverb::process(float* left, float* right, int n) {
    float* const audio[2]{left, right};
    // Checked before the pre-delay, or a short sound could be forgotten while it waits there.
    for (int i = 0; i < n; ++i)
        if (std::max(std::fabs(left[i]), std::fabs(right[i])) > kInaudible) quiet_ = 0;
    for (int c = 0; c < 2; ++c)
        if (predelay_[c].active()) predelay_[c].process(audio[c], n);
    for (int i = 0; i < n; ++i) {
        float loudest = 0;
        std::array<float, 2> in;
        for (int c = 0; c < 2; ++c) {
            float x = audio[c][i];
            loudest = std::max(loudest, std::fabs(x));
            for (Ring& ring : spread_[c]) {
                const float old = ring.read(), mixed = x - kSpread * old;
                ring.write(mixed);
                x = old + kSpread * mixed;
            }
            in[c] = x;
        }
        const float open = open_.next();
        std::array<float, kLines> v;
        float out[2]{};
        for (int k = 0; k < kLines; ++k) {
            dull_[k] += open * (lines_[k].read() - dull_[k]);
            v[k] = dull_[k] * keep_[k].next();
            loudest = std::max(loudest, std::fabs(dull_[k]));
            // Alternating signs in pairs keep the two sides independent of each other.
            out[k & 1] += k & 2 ? -dull_[k] : dull_[k];
        }
        // Hadamard mixing: every line goes to every line and no energy is gained or lost.
        for (int half = 1; half < kLines; half *= 2)
            for (int a = 0; a < kLines; a += 2 * half)
                for (int k = a; k < a + half; ++k) {
                    const float x = v[k], y = v[k + half];
                    v[k] = x + y;
                    v[k + half] = x - y;
                }
        for (int k = 0; k < kLines; ++k) lines_[k].write(0.25f * v[k] + (k & 4 ? -in[k & 1] : in[k & 1]));
        const float level = level_.next() * 0.35355339f;  // eight lines on each side
        left[i] = out[0] * level;
        right[i] = out[1] * level;
        quiet_ = loudest > kInaudible ? 0 : std::min(quiet_ + 1, 1 << 30);
    }
}

// --- Echo ---

Echo::Echo() : memory_(2 * static_cast<std::size_t>(kEcho)) {
    for (int c = 0; c < 2; ++c) lines_[c].useMemory(&memory_[static_cast<std::size_t>(c) * kEcho], kEcho);
}

void Echo::set(const Setting& s, double rate, bool snap) {
    if (rate != rate_ || snap) {
        rate_ = rate;
        low_ = high_ = {};
        quiet_ = 1 << 30;
    }
    lines_[0].set(s[echo::Left], rate, snap);
    lines_[1].set(s[echo::Right], rate, snap);
    move(feedback_, s[echo::Feedback] / 100, rate, snap);
    move(lowShare_, s[echo::LowPass] >= 20000 ? 1 : share(s[echo::LowPass], rate), rate, snap);
    move(highShare_, s[echo::HighPass] <= 20 ? 0 : share(s[echo::HighPass], rate), rate, snap);
    sleepAfter_ = static_cast<int>(rate * (std::max(s[echo::Left], s[echo::Right]) / 1000 + 0.1));
}

void Echo::process(float* left, float* right, int n) {
    float* const audio[2]{left, right};
    for (int i = 0; i < n; ++i) {
        const float feedback = feedback_.next(), lowShare = lowShare_.next(), highShare = highShare_.next();
        float loudest = 0;
        for (int c = 0; c < 2; ++c) {
            const float out = lines_[c].tap();
            low_[c] += lowShare * (audio[c][i] + feedback * out - low_[c]);
            high_[c] += highShare * (low_[c] - high_[c]);
            const float in = low_[c] - (highShare > 0 ? high_[c] : 0);
            lines_[c].store(in);
            audio[c][i] = out;
            loudest = std::max({loudest, std::fabs(in), std::fabs(out)});
        }
        quiet_ = loudest > kInaudible ? 0 : std::min(quiet_ + 1, 1 << 30);
    }
}

}  // namespace eightbus
