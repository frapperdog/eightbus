#include "dsp/mixer.hpp"

#include <algorithm>
#include <cmath>

namespace eightbus {
namespace {

enum { FL, FR, FC, LFE, RL, RR, SL, SR };

// Balance: the centre leaves everything alone, and moving away from a side turns it down.
float panGain(int ch, float x, float y) {
    float gain = 1;
    if (ch == FL || ch == RL || ch == SL) gain *= std::min(1.0f, 1 - x);
    if (ch == FR || ch == RR || ch == SR) gain *= std::min(1.0f, 1 + x);
    if (ch == FL || ch == FR || ch == FC) gain *= std::min(1.0f, 1 + y);
    if (ch >= RL) gain *= std::min(1.0f, 1 - y);
    return gain;
}

}  // namespace

Mixer::Mixer() : delayMemory_(static_cast<std::size_t>(kOutputPorts) * Delay::kCapacity) {
    voices_.reserve(kPhysicalStrips);
    for (int s = 0; s < kPhysicalStrips; ++s) voices_.emplace_back(s);
    for (int s = 0; s < kStrips; ++s) settings_[stripLimiterSlot(s)] = {0, 12};
    for (int s = 0; s < kPhysicalStrips; ++s) {
        settings_[gateSlot(s)] = {0, -60, -60, 0, 1, 1, 1};
        settings_[compSlot(s)] = {0, 0, 0, 1, -3, 1, 1, 0, 0};
    }
    for (int c = 0; c < kOutputPorts; ++c) {
        settings_[channelSlot(0, c)] = {1, 0};
        buses_[c / kBusChannels].delay[c % kBusChannels].useMemory(&delayMemory_[static_cast<std::size_t>(c) * Delay::kCapacity]);
    }
    const Setting flat{0, 0, 1000, 0, 1};
    for (int slot = stripCellSlot(0, 0); slot < stripCellSlot(kStrips, 0); ++slot) settings_[slot] = flat;
    for (int slot = busCellSlot(0, 0, 0); slot < denoiseSlot(0); ++slot) settings_[slot] = flat;
    settings_[kReverbSlot] = {0, 1, 20000};
    settings_[kEchoSlot] = {100, 100, 0, 20000, 20};
    setRate(rate_);
}

void Mixer::setRate(double rate) {
    rate_ = rate;
    for (int slot = 0; slot < kSlots; ++slot) set(slot, Setting(settings_[slot]), true);
}

void Mixer::set(int slot, const Setting& s, bool snap) {
    settings_[slot] = s;
    const auto move = [&](Ramp& ramp, float target) {
        if (snap) ramp.snap(target);
        else ramp.moveTo(target, rampSamples(rate_, kRampSeconds));
    };
    if (slot < kGainSlots) {
        move(gains_[slot], s[0]);
    } else if (slot < stripLimiterSlot(0)) {
        Strip& strip = strips_[slot - panSlot(0)];
        move(strip.mono, s[pan::Mono]);
        for (int c = 0; c < kBusChannels; ++c) move(strip.pan[c], panGain(c, s[pan::X], s[pan::Y]));
    } else if (slot < gateSlot(0)) {
        strips_[slot - stripLimiterSlot(0)].limiter.set(s[limiter::On] != 0, s[limiter::Ceiling], rate_, snap);
    } else if (slot < compSlot(0)) {
        strips_[slot - gateSlot(0)].gate.set(s, rate_, snap);
    } else if (slot < stripCellSlot(0, 0)) {
        strips_[slot - compSlot(0)].comp.set(s, rate_, snap);
    } else if (slot < busMixSlot(0)) {
        const int i = slot - stripCellSlot(0, 0);
        strips_[i / kEqCells].eq[i % kEqCells].set(s, rate_, snap);
    } else if (slot < busLimiterSlot(0)) {
        Bus& bus = buses_[slot - busMixSlot(0)];
        move(bus.mono, s[busmix::Mono]);
        bus.mode = static_cast<BusMode>(static_cast<int>(s[busmix::Mode]));
        setFold(bus, snap);
    } else if (slot < channelSlot(0, 0)) {
        buses_[slot - busLimiterSlot(0)].limiter.set(s[limiter::On] != 0, s[limiter::Ceiling], rate_, snap);
    } else if (slot < busCellSlot(0, 0, 0)) {
        const int i = slot - channelSlot(0, 0);
        Bus& bus = buses_[i / kBusChannels];
        move(bus.trim[i % kBusChannels], s[channel::Trim]);
        bus.delay[i % kBusChannels].set(s[channel::Delay], rate_, snap);
    } else if (slot < denoiseSlot(0)) {
        const int i = slot - busCellSlot(0, 0, 0), ch = i / kEqCells;
        buses_[ch / kBusChannels].eq[ch % kBusChannels][i % kEqCells].set(s, rate_, snap);
    } else if (slot < pitchSlot(0)) {
        voices_[slot - denoiseSlot(0)].denoiser.set(s[denoise::On] != 0, s[denoise::Amount], rate_, snap);
    } else if (slot < sendSlot(0)) {
        voices_[slot - pitchSlot(0)].pitch.set(s, rate_, snap);
    } else if (slot < returnSlot(0)) {
        for (int e = 0; e < 2; ++e) {
            Send& send = strips_[slot - sendSlot(0)].sends[e];
            const bool after = s[send::ReverbPost + e] != 0;
            move(send.before, after ? 0 : s[send::Reverb + e]);
            move(send.after, after ? s[send::Reverb + e] : 0);
        }
    } else if (slot < kReverbSlot) {
        for (int e = 0; e < 2; ++e) move(buses_[slot - returnSlot(0)].returns[e], s[e]);
    } else if (slot == kReverbSlot) {
        reverb_.set(s, rate_, snap);
    } else {
        echo_.set(s, rate_, snap);
    }
}

void Mixer::setDeviceChannels(int b, unsigned mask, bool snap) {
    if (buses_[b].device == mask) return;
    buses_[b].device = mask;
    setFold(buses_[b], snap);
}

void Mixer::setFold(Bus& bus, bool snap) {
    static constexpr float kMinus3 = 0.70794578f, kMinus6 = 0.50118723f;
    const auto pair = [](int left) { return 3u << left; };
    constexpr unsigned all = (1u << kBusChannels) - 1;
    const unsigned front = pair(FL);
    // The channels that stay. A device without front left and right is no loudspeaker layout: leave it alone.
    unsigned stay = all;
    if (bus.mode == BusMode::DownmixA || bus.mode == BusMode::DownmixB) stay = front;
    else if (bus.mode == BusMode::Auto && (bus.device & front) == front) stay = bus.device;

    const bool speech = bus.mode == BusMode::DownmixB;
    const bool rear = (stay & pair(RL)) == pair(RL), side = (stay & pair(SL)) == pair(SL);
    const float surround = speech ? kMinus6 : kMinus3;
    const auto move = [&](Ramp& ramp, float target) {
        if (snap) ramp.snap(target);
        else ramp.moveTo(target, rampSamples(rate_, kRampSeconds));
    };
    move(bus.centre, stay & 1u << FC ? 0 : speech ? 1 : kMinus3);
    move(bus.rear, !rear && !side ? surround : 0);
    move(bus.side, !rear && !side ? surround : 0);
    move(bus.rearToSide, !rear && side ? surround : 0);
    move(bus.sideToRear, rear && !side ? surround : 0);
    for (int c = 0; c < kBusChannels; ++c) move(bus.stay[c], c < FC || stay & 1u << c ? 1 : 0);
}

void Mixer::process(const float* const* in, float* const* out, int frames) {
    for (int offset = 0; offset < frames; offset += kChunk)
        processChunk(in, out, offset, std::min(kChunk, frames - offset));
}

// The ramp is passed by value, so every pair follows the same movement.
void Mixer::blendPair(float* left, float* right, Ramp mono, int n) {
    for (int i = 0; i < n; ++i) {
        const float share = mono.next() * 0.5f;
        const float l = left[i], r = right[i];
        left[i] = (1 - share) * l + share * r;
        right[i] = (1 - share) * r + share * l;
    }
}

void Mixer::scale(float* audio, Ramp& gain, int n) {
    if (!gain.moving() && gain.value() == 1) return;
    for (int i = 0; i < n; ++i) audio[i] *= gain.next();
}

bool Mixer::processStrip(int s, const float* const* in, int offset, int n) {
    Strip& strip = strips_[s];
    const int channels = stripChannels(s);
    bool busy = !strip.mono.silent() || strip.gate.active() || strip.comp.active() || strip.limiter.active();
    for (const EqCell& cell : strip.eq) busy |= cell.active();
    Voice* voice = s < kPhysicalStrips ? &voices_[s] : nullptr;
    if (voice) busy |= voice->denoiser.active() || voice->pitch.active();
    for (int c = 0; c < channels; ++c) busy |= strip.pan[c].moving() || strip.pan[c].value() != 1;
    // A broken app can send values that are not numbers. They would stay in the filters.
    std::array<bool, kBusChannels> usable{};
    for (int c = 0; c < channels; ++c) {
        const float* src = in[inputPort(s, c)];
        float sum = 0;
        if (src)
            for (int i = 0; i < n; ++i) sum += src[offset + i] * 0.0f;
        usable[c] = src && sum == 0;
        busy |= src && sum != 0;
    }
    if (!busy) return false;

    Buffers audio{};
    for (int c = 0; c < channels; ++c) {
        audio[c] = strip_[c].data();
        const float* src = in[inputPort(s, c)];
        if (usable[c]) std::copy_n(src + offset, n, audio[c]);
        else std::fill_n(audio[c], n, 0.0f);
    }
    if (!strip.mono.silent()) {
        for (const int left : {+FL, +RL, +SL})
            if (left < channels) blendPair(audio[left], audio[left + 1], strip.mono, n);
        for (int i = 0; i < n; ++i) strip.mono.next();
    }
    if (voice && voice->denoiser.active()) voice->denoiser.process(audio.data(), channels, n);
    if (strip.gate.active()) strip.gate.process(audio.data(), channels, n);
    if (voice && voice->pitch.active()) voice->pitch.process(audio.data(), channels, n);
    if (strip.comp.active()) strip.comp.process(audio.data(), channels, n);
    for (EqCell& cell : strip.eq)
        if (cell.active()) cell.process(audio.data(), channels, n);
    if (strip.limiter.active()) strip.limiter.process(audio.data(), channels, n);
    for (int c = 0; c < channels; ++c) scale(audio[c], strip.pan[c], n);
    return true;
}

// Adds a strip to the effects it sends to, folded to stereo. LFE is left out.
void Mixer::sendStrip(int s, const std::array<const float*, kBusChannels>& src, int n) {
    static constexpr float kSide = 0.70794578f;
    static constexpr std::array<std::array<float, kBusChannels>, 2> kFold{{{1, 0, kSide, 0, kSide, 0, kSide, 0}, {0, 1, kSide, 0, 0, kSide, 0, kSide}}};
    for (int e = 0; e < 2; ++e) {
        Send& send = strips_[s].sends[e];
        if (send.silent()) continue;
        Buffer gain;
        for (int i = 0; i < n; ++i) gain[i] = send.before.next() + send.after.next() * stripGain_[i];
        if (!sent_[e])
            for (Buffer& side : effect_[e]) std::fill_n(side.data(), n, 0.0f);
        sent_[e] = true;
        for (int c = 0; c < stripChannels(s); ++c)
            for (int side = 0; side < 2; ++side) {
                const float fold = kFold[side][c];
                if (!src[c] || fold == 0) continue;
                float* dst = effect_[e][side].data();
                for (int i = 0; i < n; ++i) dst[i] += src[c][i] * gain[i] * fold;
            }
    }
}

void Mixer::processEffects(int n) {
    const std::array<bool, 2> active{reverb_.active(), echo_.active()};
    for (int e = 0; e < 2; ++e) {
        auto& [left, right] = effect_[e];
        if (!sent_[e] && active[e])
            for (Buffer& side : effect_[e]) std::fill_n(side.data(), n, 0.0f);
        const bool running = sent_[e] || active[e];
        if (running && e == 0) reverb_.process(left.data(), right.data(), n);
        if (running && e == 1) echo_.process(left.data(), right.data(), n);
        for (int b = 0; b < kBuses; ++b) {
            Ramp& level = buses_[b].returns[e];
            if (level.silent()) continue;
            for (int i = 0; i < n; ++i) {
                const float gain = level.next();
                if (!running) continue;
                if (needed_[b][FL]) bus_[b][FL][i] += left[i] * gain;
                if (needed_[b][FR]) bus_[b][FR][i] += right[i] * gain;
            }
        }
        sent_[e] = false;
    }
}

void Mixer::processBus(int b, float* const* out, int offset, int n) {
    Bus& bus = buses_[b];
    Buffers audio{};
    int used = 0;
    for (int c = 0; c < kBusChannels; ++c)
        if (needed_[b][c]) audio[used++] = bus_[b][c].data();

    if (bus.foldsDown()) {
        auto& ch = bus_[b];
        for (int i = 0; i < n; ++i) {
            const float centre = bus.centre.next(), rear = bus.rear.next(), side = bus.side.next();
            const float rearToSide = bus.rearToSide.next(), sideToRear = bus.sideToRear.next();
            for (int s = 0; s < 2; ++s) {
                const float r = ch[RL + s][i], d = ch[SL + s][i];
                ch[FL + s][i] += centre * ch[FC][i] + rear * r + side * d;
                ch[RL + s][i] = bus.stay[RL + s].next() * r + sideToRear * d;
                ch[SL + s][i] = bus.stay[SL + s].next() * d + rearToSide * r;
            }
            for (int c : {+FC, +LFE}) ch[c][i] *= bus.stay[c].next();
        }
    }
    gains_[busSlot(b)].fill(busGain_.data(), n);
    for (int c = 0; c < kBusChannels; ++c) {
        if (!needed_[b][c]) continue;
        float* dst = bus_[b][c].data();
        for (EqCell& cell : bus.eq[c])
            if (cell.active()) cell.process(&dst, 1, n);
        scale(dst, bus.trim[c], n);
        if (bus.delay[c].active()) bus.delay[c].process(dst, n);
        for (int i = 0; i < n; ++i) dst[i] *= busGain_[i];
    }
    if (!bus.mono.silent()) {
        for (const int left : {+FL, +RL, +SL}) blendPair(bus_[b][left].data(), bus_[b][left + 1].data(), bus.mono, n);
        for (int i = 0; i < n; ++i) bus.mono.next();
    }
    if (bus.limiter.active()) bus.limiter.process(audio.data(), used, n);

    for (int c = 0; c < kBusChannels; ++c) {
        float* dst = out[outputPort(b, c)];
        if (!dst) continue;
        const Buffer& src = bus_[b][c];
        float peak = 0;
        for (int i = 0; i < n; ++i) {
            dst[offset + i] = src[i];
            peak = std::max(peak, std::fabs(src[i]));
        }
        Meters::raise(meters_.bus[outputPort(b, c)], peak);
    }
}

void Mixer::processChunk(const float* const* in, float* const* out, int offset, int n) {
    for (int b = 0; b < kBuses; ++b) {
        // Folding down and mono read channels that the device may not have.
        const bool all = buses_[b].foldsDown() || !buses_[b].mono.silent();
        for (int c = 0; c < kBusChannels; ++c) {
            needed_[b][c] = all || out[outputPort(b, c)];
            if (needed_[b][c]) std::fill_n(bus_[b][c].data(), n, 0.0f);
        }
    }

    for (int s = 0; s < kStrips; ++s) {
        const bool changed = processStrip(s, in, offset, n);
        std::array<const float*, kBusChannels> src{};
        for (int c = 0; c < stripChannels(s); ++c) {
            const float* direct = in[inputPort(s, c)];
            src[c] = changed ? strip_[c].data() : direct ? direct + offset : nullptr;
        }
        Ramp& strip = gains_[stripSlot(s)];
        const bool stripSilent = strip.silent();
        strip.fill(stripGain_.data(), n);
        for (int c = 0; c < stripChannels(s); ++c) {
            if (!src[c]) continue;
            float before = 0, after = 0;
            for (int i = 0; i < n; ++i) {
                const float level = std::fabs(src[c][i]);
                before = std::max(before, level);
                after = std::max(after, level * stripGain_[i]);
            }
            Meters::raise(meters_.before[inputPort(s, c)], before);
            Meters::raise(meters_.after[inputPort(s, c)], after);
        }
        sendStrip(s, src, n);
        for (int b = 0; b < kBuses; ++b) {
            Ramp& route = gains_[routeSlot(s, b)];
            if (route.silent()) continue;
            route.fill(routeGain_.data(), n);
            if (stripSilent) continue;
            for (int i = 0; i < n; ++i) routeGain_[i] *= stripGain_[i];
            for (int c = 0; c < stripChannels(s); ++c) {
                if (!src[c] || !needed_[b][c]) continue;
                float* dst = bus_[b][c].data();
                for (int i = 0; i < n; ++i) dst[i] += src[c][i] * routeGain_[i];
            }
        }
    }
    processEffects(n);
    for (int b = 0; b < kBuses; ++b) processBus(b, out, offset, n);
}

}  // namespace eightbus
