#include "dsp/denoiser.hpp"

#include <rnnoise.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <stdexcept>

#include "dsp/processors.hpp"

namespace eightbus {
namespace {

constexpr double kSwitchSeconds = 0.020;
constexpr double kSettleSeconds = 0.080;  // old sound leaves and the model finds its feet before it is heard
constexpr float kFullScale = 32768;       // RNNoise expects 16-bit levels
constexpr float kLoudest = 8;             // keeps absurd input from poisoning the model's memory

}  // namespace

// --- Denoiser ---

void Denoiser::Free::operator()(DenoiseState* state) const { rnnoise_destroy(state); }

Denoiser::Denoiser(int stagger) : stagger_(stagger % kFrame) {
    if (rnnoise_get_frame_size() != kFrame) throw std::runtime_error("this RNNoise uses an unexpected frame size");
    for (Channel& c : channels_) {
        c.model.reset(rnnoise_create(nullptr));
        if (!c.model) throw std::bad_alloc();
    }
}

void Denoiser::restart() {
    const int rate = std::clamp(static_cast<int>(std::lround(rate_)), 8000, kModelRate * Resampler::kMostRatio);
    const bool same = rate == kModelRate;
    // One frame has to arrive before one can leave. The margin covers uneven steps between rates.
    const int buffer = same ? kFrame : static_cast<int>(std::ceil(static_cast<double>(kFrame) * rate / kModelRate)) + 2 * (1 + rate / kModelRate);
    const int skipped = static_cast<int>(static_cast<long>(stagger_) * rate / kModelRate);
    filled_ = stagger_;
    read_ = 0;
    for (Channel& c : channels_) {
        c.in.set(rate, kModelRate);
        c.out.set(kModelRate, rate);
        c.ready.fill(0);
        c.write = buffer - skipped;
        c.frame.fill(0);
        for (auto& frame : c.past) frame.fill(0);
    }
    // The model gives each frame back two frames later.
    const double factor = static_cast<double>(rate) / kModelRate;
    latency_ = buffer - skipped + (stagger_ + 2 * kFrame) * factor;
    if (!same) latency_ += channels_[0].in.delay() + channels_[0].out.delay() * factor;
}

void Denoiser::set(bool on, float amount, double rate, bool snap) {
    on = on && amount > 0;
    if (rate != rate_ || snap) {
        rate_ = rate;
        restart();
    }
    if (on && !active()) waiting_ = snap ? 0 : rampSamples(rate, kSettleSeconds);
    // Each step takes up to 4 dB more off the noise. The last one leaves none of the original.
    const float dry = amount >= 10 ? 0 : std::pow(10.0f, amount * -4 / 20);
    if (snap) {
        mix_.snap(on ? 1 : 0);
        dry_.snap(dry);
    } else {
        mix_.moveTo(on ? 1 : 0, rampSamples(rate, kSwitchSeconds));
        dry_.moveTo(dry, 5);  // counted in frames
    }
}

void Denoiser::runFrame(int channels) {
    const float from = dry_.value(), step = (dry_.next() - from) / kFrame;
    // A mono microphone feeds both sides the same sound, which needs the work only once.
    const bool alike = channels == 2 && std::memcmp(channels_[0].frame.data(), channels_[1].frame.data(), sizeof channels_[0].frame) == 0 &&
                       std::memcmp(channels_[0].past.data(), channels_[1].past.data(), sizeof channels_[0].past) == 0;
    // The model is one flat block, as rnnoise_get_size and rnnoise_init allow.
    if (alike_ && !alike) std::memcpy(channels_[1].model.get(), channels_[0].model.get(), static_cast<std::size_t>(rnnoise_get_size()));
    alike_ = alike;
    const bool same = std::lround(rate_) == kModelRate;
    for (int ch = 0; ch < channels; ++ch) {
        Channel& c = channels_[ch];
        std::array<float, kFrame> clean;
        if (alike && ch == 1) {
            const Channel& first = channels_[0];
            const int made = (first.write - c.write) & (kQueue - 1);
            for (int i = 0; i < made; ++i) c.ready[(c.write + i) & (kQueue - 1)] = first.ready[(c.write + i) & (kQueue - 1)];
            c.write = first.write;
            c.out = first.out;
        } else {
            rnnoise_process_frame(c.model.get(), clean.data(), c.frame.data());
            for (int i = 0; i < kFrame; ++i) {
                const float dry = from + step * static_cast<float>(i);
                const float mixed = (clean[i] + dry * (c.past[0][i] - clean[i])) / kFullScale;
                if (same) {
                    c.ready[c.write] = mixed;
                    c.write = (c.write + 1) & (kQueue - 1);
                    continue;
                }
                float made[Resampler::kMostRatio + 1];
                const int count = c.out.push(mixed, made);
                for (int k = 0; k < count; ++k) {
                    c.ready[c.write] = made[k];
                    c.write = (c.write + 1) & (kQueue - 1);
                }
            }
        }
        c.past[0] = c.past[1];
        c.past[1] = c.frame;
    }
}

void Denoiser::process(float* const* audio, int channels, int n) {
    const bool same = std::lround(rate_) == kModelRate;
    channels = std::min(channels, 2);
    for (int i = 0; i < n; ++i) {
        float made[2][8];
        int count = 1;
        for (int c = 0; c < channels; ++c) {
            if (same) made[c][0] = audio[c][i];
            else count = channels_[c].in.push(audio[c][i], made[c]);
        }
        for (int k = 0; k < count; ++k) {
            for (int c = 0; c < channels; ++c) channels_[c].frame[filled_] = std::clamp(made[c][k], -kLoudest, kLoudest) * kFullScale;
            if (++filled_ == kFrame) {
                filled_ = 0;
                runFrame(channels);
            }
        }
        float mix = 0;
        if (waiting_ > 0) --waiting_;
        else mix = mix_.next();
        for (int c = 0; c < channels; ++c) {
            const float wet = channels_[c].ready[read_];
            audio[c][i] = mix == 1 ? wet : audio[c][i] + mix * (wet - audio[c][i]);
        }
        read_ = (read_ + 1) & (kQueue - 1);
    }
}

}  // namespace eightbus
