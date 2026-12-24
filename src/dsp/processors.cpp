#include "dsp/processors.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace eightbus {
namespace {

constexpr double kSwitchSeconds = 0.010;
constexpr double kEqFadeSeconds = 0.020;
constexpr double kDetectorSeconds = 0.010;
constexpr double kLimiterSeconds = 0.100;
constexpr float kGateHysteresisDb = 3;
constexpr float kFullKneeDb = 20;

float gainOf(float db) { return std::pow(10.0f, db / 20); }

// The share of the remaining distance covered per sample.
float approach(float milliseconds, double rate) {
    return milliseconds <= 0 ? 1.0f : static_cast<float>(-std::expm1(-1000.0 / (milliseconds * rate)));
}

float loudest(float* const* audio, int channels, int i) {
    float peak = 0;
    for (int c = 0; c < channels; ++c) peak = std::max(peak, std::fabs(audio[c][i]));
    return peak;
}

}  // namespace

int rampSamples(double rate, double seconds) { return std::max(1, static_cast<int>(std::lround(rate * seconds))); }

// --- EQ ---

EqCell::Shape EqCell::design(const Setting& s, double rate) {
    const double g = std::tan(std::numbers::pi * std::min<double>(s[cell::Freq], rate * 0.49) / rate);
    const double q = s[cell::Q];
    const double a = std::pow(10.0, s[cell::Gain] / 40);
    const double k = 1 / q;
    const auto shape = [](double g_, double k_, double m0, double m1, double m2) {
        return Shape{static_cast<float>(g_), static_cast<float>(k_), static_cast<float>(m0), static_cast<float>(m1), static_cast<float>(m2)};
    };
    switch (static_cast<CellType>(static_cast<int>(s[cell::Type]))) {
        case CellType::LowPass: return shape(g, k, 0, 0, 1);
        case CellType::HighPass: return shape(g, k, 1, -k, -1);
        case CellType::LowShelf: return shape(g / std::sqrt(a), k, 1, k * (a - 1), a * a - 1);
        case CellType::HighShelf: return shape(g * std::sqrt(a), k, a * a, k * (1 - a) * a, 1 - a * a);
        case CellType::BandPass: return shape(g, k, 0, k, 0);
        case CellType::Notch: return shape(g, k, 1, -k, 0);
        default: return shape(g, 1 / (q * a), 1, (a * a - 1) / (q * a), 0);
    }
}

void EqCell::set(const Setting& s, double rate, bool snap) {
    const auto type = static_cast<CellType>(static_cast<int>(s[cell::Type]));
    const bool shapesByGain = type == CellType::Peak || type == CellType::LowShelf || type == CellType::HighShelf;
    wanted_ = s[cell::On] != 0 && !(shapesByGain && s[cell::Gain] == 0);
    if (!wanted_ && !active_) return;
    if (wanted_) target_ = design(s, rate);
    else target_ = {now_.g, now_.k, 1, 0, 0};
    if (!active_) {
        now_ = {target_.g, target_.k, 1, 0, 0};
        state_ = {};
        active_ = true;
    }
    left_ = snap ? 0 : rampSamples(rate, kEqFadeSeconds);
    if (snap) {
        now_ = target_;
        active_ = wanted_;
        return;
    }
    const float share = 1.0f / static_cast<float>(left_);
    step_ = {(target_.g - now_.g) * share, (target_.k - now_.k) * share, (target_.m0 - now_.m0) * share,
             (target_.m1 - now_.m1) * share, (target_.m2 - now_.m2) * share};
}

void EqCell::process(float* const* audio, int channels, int n) {
    int i = 0;
    const auto tick = [](float in, State& s, const Shape& f, float a1, float a2, float a3) {
        const float v3 = in - s.b;
        const float v1 = a1 * s.a + a2 * v3;
        const float v2 = s.b + a2 * s.a + a3 * v3;
        s.a = 2 * v1 - s.a;
        s.b = 2 * v2 - s.b;
        return f.m0 * in + f.m1 * v1 + f.m2 * v2;
    };
    for (; i < n && left_ > 0; ++i) {
        now_ = {now_.g + step_.g, now_.k + step_.k, now_.m0 + step_.m0, now_.m1 + step_.m1, now_.m2 + step_.m2};
        if (--left_ == 0) now_ = target_;
        const float a1 = 1 / (1 + now_.g * (now_.g + now_.k)), a2 = now_.g * a1, a3 = now_.g * a2;
        for (int c = 0; c < channels; ++c) audio[c][i] = tick(audio[c][i], state_[c], now_, a1, a2, a3);
    }
    if (left_ == 0 && !wanted_) {
        active_ = false;
        return;
    }
    const Shape f = now_;
    const float a1 = 1 / (1 + f.g * (f.g + f.k)), a2 = f.g * a1, a3 = f.g * a2;
    for (int c = 0; c < channels; ++c) {
        State s = state_[c];
        for (int j = i; j < n; ++j) audio[c][j] = tick(audio[c][j], s, f, a1, a2, a3);
        // An absurd input must not leave the filter broken for good.
        state_[c] = std::isfinite(s.a) && std::isfinite(s.b) ? s : State{};
    }
}

double EqCell::response(const Setting& s, double rate, double freq) {
    if (s[cell::On] == 0) return 0;
    const Shape f = design(s, rate);
    // The filter is an analogue one whose frequency axis is bent by tan(), so evaluate it there.
    const std::complex<double> p(0, std::tan(std::numbers::pi * std::min(freq, rate * 0.499) / rate) / f.g);
    const auto below = p * p + double(f.k) * p + 1.0;
    return 20 * std::log10(std::max(1e-6, std::abs(double(f.m0) + (double(f.m1) * p + double(f.m2)) / below)));
}

// --- Gate ---

void Gate::set(const Setting& s, double rate, bool snap) {
    const bool wasOff = mix_.silent();
    if (wasOff) {
        level_ = 0;
        gain_ = 1;
        isOpen_ = false;
        holdLeft_ = 0;
        filter_ = {};
    }
    open_ = gainOf(s[gate::Threshold]);
    close_ = gainOf(s[gate::Threshold] - kGateHysteresisDb);
    floor_ = gainOf(s[gate::Damping]);
    // Straight lines in dB: attack is the time from fully closed to open, release the way back.
    const auto perSample = [&](float ms) { return static_cast<float>(std::pow(1.0 / floor_, 1.0 / std::max(1.0, ms * rate / 1000))); };
    up_ = perSample(s[gate::Attack]);
    down_ = 1 / perSample(s[gate::Release]);
    hold_ = static_cast<int>(s[gate::Hold] * rate / 1000);
    decay_ = 1 - approach(static_cast<float>(kDetectorSeconds * 1000), rate);
    sidechain_ = s[gate::Sidechain] > 0;
    if (sidechain_) {
        const double octaves = 1.5;
        const double freq = std::min(std::max<double>(s[gate::Sidechain], 100), rate * 0.45);
        const double g = std::tan(std::numbers::pi * freq / rate);
        const double k = (std::pow(2, octaves) - 1) / std::pow(2, octaves / 2);  // 1/Q
        k_ = static_cast<float>(k);
        a1_ = static_cast<float>(1 / (1 + g * (g + k)));
        a2_ = static_cast<float>(g) * a1_;
        a3_ = static_cast<float>(g) * a2_;
    }
    if (snap) mix_.snap(s[gate::On]);
    else mix_.moveTo(s[gate::On], rampSamples(rate, kSwitchSeconds));
}

void Gate::process(float* const* audio, int channels, int n) {
    for (int i = 0; i < n; ++i) {
        float peak = 0;
        for (int c = 0; c < channels; ++c) {
            float x = audio[c][i];
            if (sidechain_) {
                State& s = filter_[c];
                const float v3 = x - s.b;
                const float v1 = a1_ * s.a + a2_ * v3;
                const float v2 = s.b + a2_ * s.a + a3_ * v3;
                s.a = 2 * v1 - s.a;
                s.b = 2 * v2 - s.b;
                x = k_ * v1;
            }
            peak = std::max(peak, std::fabs(x));
        }
        level_ = std::max(peak, level_ * decay_);
        if (level_ > (isOpen_ ? close_ : open_)) {
            isOpen_ = true;
            holdLeft_ = hold_;
        } else if (holdLeft_ > 0) {
            --holdLeft_;
        } else {
            isOpen_ = false;
        }
        if (isOpen_) gain_ = std::min(1.0f, gain_ * up_);
        else if (gain_ > floor_) gain_ = std::max(floor_, gain_ * down_);
        else gain_ = std::min(floor_, gain_ * up_);
        const float mix = mix_.next();
        const float g = mix == 1 ? gain_ : 1 + mix * (gain_ - 1);
        for (int c = 0; c < channels; ++c) audio[c][i] *= g;
    }
    for (int c = 0; c < channels; ++c)
        if (!std::isfinite(filter_[c].a) || !std::isfinite(filter_[c].b)) filter_[c] = {};
    if (!std::isfinite(level_)) level_ = 0;
}

// --- Compressor ---

void Compressor::set(const Setting& s, double rate, bool snap) {
    if (mix_.silent()) peak_ = change_ = 0;
    threshold_ = s[comp::Threshold];
    slope_ = 1 / s[comp::Ratio] - 1;
    knee_ = s[comp::Knee] * kFullKneeDb;
    start_ = gainOf(threshold_ - knee_ / 2);
    attack_ = approach(s[comp::Attack], rate);
    release_ = approach(s[comp::Release], rate);
    // Automatic make-up returns half of what a full-scale signal loses.
    const float makeup = s[comp::Makeup] != 0 ? threshold_ * slope_ / 2 : 0;
    const float in = gainOf(s[comp::In]), out = gainOf(s[comp::Out] + makeup);
    if (snap) {
        mix_.snap(s[comp::On]);
        in_.snap(in);
        out_.snap(out);
    } else {
        const int samples = rampSamples(rate, kSwitchSeconds);
        mix_.moveTo(s[comp::On], samples);
        in_.moveTo(in, samples);
        out_.moveTo(out, samples);
    }
}

float Compressor::curve(float db) const {
    const float over = db - threshold_;
    if (over >= knee_ / 2) return slope_ * over;
    const float into = over + knee_ / 2;
    return into <= 0 ? 0 : slope_ * into * into / (2 * knee_);
}

void Compressor::process(float* const* audio, int channels, int n) {
    for (int i = 0; i < n; ++i) {
        const float in = in_.next(), out = out_.next(), mix = mix_.next();
        const float level = std::min(loudest(audio, channels, i) * in, 1e6f);
        const float wanted = level > start_ ? curve(20 * std::log10(level)) : 0;
        // Hold the deepest cut through each wave and let it go at the release speed. Only the way in is slowed further.
        peak_ = std::min(wanted, peak_ + (wanted - peak_) * release_);
        change_ = peak_ < change_ ? change_ + (peak_ - change_) * attack_ : peak_;
        if (change_ > -1e-4f && wanted == 0) peak_ = change_ = 0;
        const float wet = in * out * (change_ == 0 ? 1.0f : std::exp2(change_ * 0.16609640474f));
        const float g = mix == 1 ? wet : 1 + mix * (wet - 1);
        for (int c = 0; c < channels; ++c) audio[c][i] *= g;
    }
}

// --- Limiter ---

void Limiter::set(bool on, float ceilingDb, double rate, bool snap) {
    // Switching on or off slides the ceiling from or to a level normal audio never reaches.
    const float high = gainOf(24);
    keep_ = 1 - approach(static_cast<float>(kLimiterSeconds * 1000), rate);
    if (!active()) ceiling_.snap(high);
    on_ = on;
    const float target = on ? gainOf(ceilingDb) : high;
    if (snap) ceiling_.snap(target);
    else ceiling_.moveTo(target, rampSamples(rate, kSwitchSeconds));
}

void Limiter::process(float* const* audio, int channels, int n) {
    for (int i = 0; i < n; ++i) {
        const float ceiling = ceiling_.next();
        const float peak = loudest(audio, channels, i);
        cut_ *= keep_;
        if (!std::isfinite(peak)) {
            for (int c = 0; c < channels; ++c) audio[c][i] = 0;
            continue;
        }
        if (cut_ < 1e-6f) cut_ = 0;
        if (peak * (1 - cut_) > ceiling) cut_ = std::min(1.0f, 1 - ceiling / peak);
        if (cut_ == 0 && peak <= ceiling) continue;
        // The clamp only catches the last rounding error.
        for (int c = 0; c < channels; ++c) audio[c][i] = std::clamp(audio[c][i] * (1 - cut_), -ceiling, ceiling);
    }
}

// --- Delay ---

void Delay::set(float milliseconds, double rate, bool snap) {
    fade_ = rampSamples(rate, kEqFadeSeconds);
    wanted_ = std::min(static_cast<int>(std::lround(milliseconds * rate / 1000)), mask_);
    if (snap) {
        now_ = next_ = wanted_;
        left_ = filled_ = 0;
    }
    if (!active()) filled_ = 0;
}

float Delay::tap() {
    // A new setting fades across, once there is enough history to fade to. One that arrives
    // during a fade waits for it to end.
    if (left_ == 0 && wanted_ != now_ && filled_ >= wanted_) {
        next_ = wanted_;
        left_ = fade_;
    }
    float out = read(now_);
    if (left_ > 0) {
        const float share = static_cast<float>(left_) / static_cast<float>(fade_);
        out = out * share + read(next_) * (1 - share);
        if (--left_ == 0) now_ = next_;
    }
    return out;
}

void Delay::store(float in) {
    memory_[at_] = in;
    at_ = (at_ + 1) & mask_;
    filled_ = std::min(filled_ + 1, mask_);
}

void Delay::process(float* audio, int n) {
    for (int i = 0; i < n; ++i) {
        const float in = audio[i];
        memory_[at_] = in;  // already here for a delay of zero
        audio[i] = tap();
        store(in);
    }
    if (!active()) filled_ = 0;  // what is stored will be stale by the next use
}

}  // namespace eightbus
