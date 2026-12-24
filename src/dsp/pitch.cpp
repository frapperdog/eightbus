#include "dsp/pitch.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace eightbus {
namespace {

constexpr double kLowest = 70, kHighest = 800;  // Hz, the pitches it follows
constexpr double kNoisePeriod = 0.008;          // piece size where there is no pitch
constexpr double kSwitchSeconds = 0.020, kSettleSeconds = 0.080;
constexpr int kThinRate = 6000, kWindow = 170, kListenEvery = 30;  // the last two count thinned samples
constexpr int kHannSteps = 1024;

}  // namespace

PitchShifter::PitchShifter() : hann_(kHannSteps + 2) {
    for (int c = 0; c < 2; ++c) {
        dry_[c].resize(kHistory);
        wet_[c].resize(kHistory);
    }
    for (int i = 0; i <= kHannSteps; ++i) hann_[i] = static_cast<float>(0.5 + 0.5 * std::cos(std::numbers::pi * i / kHannSteps));
}

void PitchShifter::restart() {
    // Histories hold every piece at up to 192 kHz. Above that, the lowest pitches are given up.
    longest_ = std::min(rate_ / kLowest, 2800.0);
    // Far enough back that a piece, moved by half a period and played at double speed, is always complete.
    delay_ = static_cast<int>(std::ceil(longest_ * 1.5)) + 3;
    thinBy_ = std::max(1, static_cast<int>(std::lround(rate_ / kThinRate)));
    period_ = left_ = static_cast<float>(rate_ * kNoisePeriod);
    voiced_ = lastVoiced_ = false;
    for (int c = 0; c < 2; ++c) {
        std::fill(dry_[c].begin(), dry_[c].end(), 0.0f);
        std::fill(wet_[c].begin(), wet_[c].end(), 0.0f);
    }
    thin_.fill(0);
    grains_.fill({});
    now_ = kHistory;
    nextTo_ = static_cast<double>(now_) + 2 * period_;
    nextFrom_ = nextTo_ - delay_;
    low1_ = low2_ = sum_ = 0;
    thinCount_ = 0;
    listenIn_ = kListenEvery;
}

void PitchShifter::set(const Setting& s, double rate, bool snap) {
    if (rate != rate_ || snap) {
        rate_ = rate;
        restart();
    }
    const bool on = s[pitch::On] != 0;
    if (on && !active()) waiting_ = snap ? 0 : rampSamples(rate, kSettleSeconds);
    ratio_ = std::pow(2.0, s[pitch::Shift] / 12.0);
    speed_ = std::pow(2.0f, s[pitch::Formant] / 12);
    const Setting guard{float(speed_ > 1), float(CellType::LowPass), static_cast<float>(std::min(20000.0, rate * 0.45)) / std::max(1.0f, speed_), 0, 0.7f};
    for (EqCell& cell : guard_) cell.set(guard, rate, snap);
    if (snap) {
        mix_.snap(on ? 1 : 0);
        share_.snap(s[pitch::Mix] / 100);
    } else {
        mix_.moveTo(on ? 1 : 0, rampSamples(rate, kSwitchSeconds));
        share_.moveTo(s[pitch::Mix] / 100, rampSamples(rate, kSwitchSeconds));
    }
}

void PitchShifter::listen() {
    const auto thin = [&](int i) { return thin_[(thinAt_ + i) & (kThin - 1)]; };  // 0 is the oldest
    const double thinRate = rate_ / thinBy_;
    const int least = std::max(2, static_cast<int>(thinRate / kHighest));
    const int most = std::min(static_cast<int>(std::ceil(longest_ / thinBy_)) + 1, 120);
    const int start = kThin - kWindow - most;
    float energy = 0;
    for (int i = 0; i < kWindow; ++i) energy += thin(start + i) * thin(start + i);
    voiced_ = false;
    if (energy < 1e-7f * kWindow) return;

    // The YIN measure: how much the sound differs from itself one candidate period later,
    // compared with the average over all shorter periods.
    std::array<float, 124> unlike{};
    unlike[0] = 1;
    float total = 0;
    for (int lag = 1; lag <= most; ++lag) {
        float difference = 0;
        for (int i = 0; i < kWindow; ++i) {
            const float d = thin(start + i) - thin(start + i + lag);
            difference += d * d;
        }
        total += difference;
        unlike[lag] = total > 0 ? difference * static_cast<float>(lag) / total : 1;
    }
    // The shortest period that does about as well as the best one. Overtones do clearly worse.
    float lowest = 2;
    for (int lag = least; lag < most; ++lag) lowest = std::min(lowest, unlike[lag]);
    if (lowest > 0.35f) return;
    int best = least;
    while (best < most - 1 && !(unlike[best] <= lowest + 0.05f && unlike[best] <= unlike[best - 1] && unlike[best] <= unlike[best + 1])) ++best;
    voiced_ = true;

    // Again at the full rate, close to that answer.
    const int middle = best * thinBy_, reach = thinBy_ + 1, stride = std::max(1, static_cast<int>(rate_ / 48000));
    const int length = std::max(static_cast<int>(rate_ / 48000 * 1024), middle * 3 / 2);
    const int64_t first = now_ - length - middle - reach;
    const auto likeness = [&](int lag) {
        float both = 0, a = 1e-12f, b = 1e-12f;
        for (int i = 0; i < length; i += stride) {
            const float x = dry_[0][(first + i) & (kHistory - 1)] + dry_[1][(first + i) & (kHistory - 1)];
            const float y = dry_[0][(first + i + lag) & (kHistory - 1)] + dry_[1][(first + i + lag) & (kHistory - 1)];
            both += x * y;
            a += x * x;
            b += y * y;
        }
        return both / std::sqrt(a * b);
    };
    int peak = middle;
    float most1 = -2;
    for (int lag = std::max(2, middle - reach); lag <= middle + reach; ++lag) {
        const float value = likeness(lag);
        if (value > most1) {
            most1 = value;
            peak = lag;
        }
    }
    const float before = likeness(peak - 1), after = likeness(peak + 1), bend = before - 2 * most1 + after;
    const float shift = bend < 0 ? std::clamp(0.5f * (before - after) / bend, -0.5f, 0.5f) : 0;
    period_ = std::min(peak + static_cast<double>(shift), longest_);
}

double PitchShifter::pulse(double centre, double period) const {
    while (centre + period / 2 > static_cast<double>(now_)) centre -= period;
    const auto first = static_cast<int64_t>(centre - period / 2);
    const int length = static_cast<int>(period);
    const std::complex<float> turn = std::polar(1.0f, static_cast<float>(2 * std::numbers::pi / period));
    std::complex<float> hand = std::polar(1.0f, static_cast<float>(2 * std::numbers::pi * (static_cast<double>(first) - centre) / period)), sum = 0;
    for (int i = 0; i < length; ++i) {
        const auto k = static_cast<std::size_t>((first + i) & (kHistory - 1));
        sum += hand * (dry_[0][k] * dry_[0][k] + dry_[1][k] * dry_[1][k]);
        hand *= turn;
    }
    return std::arg(sum) / (2 * std::numbers::pi) * period;
}

void PitchShifter::place() {
    Grain* grain = &grains_[0];
    for (Grain& g : grains_)
        if (!g.on) {
            grain = &g;
            break;
        }
    const double period = voiced_ ? period_ : std::min(rate_ * kNoisePeriod, longest_);
    // Pieces without a pitch keep their rate, or a hiss would turn into a buzz.
    const double ratio = voiced_ ? ratio_ : speed_;
    const double wanted = nextTo_ - delay_;
    // Stay in step with the voice, so that neighbouring pieces line up.
    double from = voiced_ && lastVoiced_ ? nextFrom_ + left_ * std::round((wanted - nextFrom_) / left_) : wanted;
    // Centred on the pulses of the voice, a piece holds one whole pulse instead of two halves.
    if (voiced_) {
        const double nudge = std::clamp(pulse(from, period) * 0.3, period * -0.1, period * 0.1);
        from += nudge;
        nextTo_ += nudge;
    }
    *grain = {from, nextTo_, left_, static_cast<float>(period), speed_, voiced_ ? speed_ / static_cast<float>(std::sqrt(ratio)) : 1.0f, true};
    lastVoiced_ = voiced_;
    left_ = static_cast<float>(period);
    nextFrom_ = from + period;
    nextTo_ += period / ratio;
}

// Four-point interpolation, exact on whole positions.
float PitchShifter::at(const float* history, double position) {
    const double whole = std::floor(position);
    const auto i = static_cast<int64_t>(whole);
    const auto f = static_cast<float>(position - whole);
    const float a = history[(i - 1) & (kHistory - 1)], b = history[i & (kHistory - 1)], c = history[(i + 1) & (kHistory - 1)], d = history[(i + 2) & (kHistory - 1)];
    return b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
}

void PitchShifter::process(float* const* audio, int channels, int n) {
    channels = std::min(channels, 2);
    const float smooth = 1 - std::exp(static_cast<float>(-2 * std::numbers::pi * 1000 / rate_));
    for (int i = 0; i < n; ++i) {
        ++now_;
        const auto here = static_cast<std::size_t>(now_ & (kHistory - 1));
        float mono = 0, wet[2]{};
        for (int c = 0; c < channels; ++c) {
            dry_[c][here] = wet_[c][here] = audio[c][i];
            mono += audio[c][i];
        }
        if (guard_[0].active()) {
            float* one[2]{&wet_[0][here], &wet_[1][here]};
            for (EqCell& cell : guard_) cell.process(one, channels, 1);
        }
        low1_ += smooth * (mono - low1_);
        low2_ += smooth * (low1_ - low2_);
        sum_ += low2_;
        if (++thinCount_ >= thinBy_) {
            thin_[thinAt_] = sum_ / static_cast<float>(thinBy_);
            thinAt_ = (thinAt_ + 1) & (kThin - 1);
            sum_ = 0;
            thinCount_ = 0;
            if (--listenIn_ <= 0) {
                listenIn_ = kListenEvery;
                listen();
            }
        }
        while (nextTo_ - left_ / speed_ <= static_cast<double>(now_)) place();

        for (Grain& g : grains_) {
            if (!g.on) continue;
            const double off = (static_cast<double>(now_) - g.to) * g.speed;
            if (off >= g.right) {
                g.on = false;
                continue;
            }
            const auto place = static_cast<float>(off < 0 ? -off / g.left : off / g.right) * kHannSteps;
            if (place >= kHannSteps) continue;
            const int step = static_cast<int>(place);
            const float window = (hann_[step] + (hann_[step + 1] - hann_[step]) * (place - static_cast<float>(step))) * g.gain;
            const double from = std::min(g.from + off, static_cast<double>(now_ - 2));
            for (int c = 0; c < channels; ++c) wet[c] += window * at(wet_[c].data(), from);
        }
        const float share = share_.next();
        float mix = 0;
        if (waiting_ > 0) --waiting_;
        else mix = mix_.next();
        for (int c = 0; c < channels; ++c) {
            const float late = dry_[c][(now_ - delay_) & (kHistory - 1)];
            const float out = late + share * (wet[c] - late);
            audio[c][i] = mix == 1 ? out : audio[c][i] + mix * (out - audio[c][i]);
        }
    }
}

}  // namespace eightbus
