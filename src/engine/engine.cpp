#include "engine/engine.hpp"

#include <algorithm>

#include "dsp/denormals.hpp"
#include "engine/rt_guard.hpp"

namespace eightbus {

// Everything is sent once, so the mixer never has to know the defaults.
Engine::Engine() : wanted_(kSlots), next_(kSlots), scratch_(static_cast<std::size_t>(kInputPorts + kOutputPorts) * kMostFrames) { dirty_.set(); }

void Engine::setValues(const std::vector<double>& values) {
    const auto table = params();
    std::array<bool, kStrips> stripMute{}, stripSolo{}, stripEq{};
    std::array<bool, kBuses> busMute{}, busEq{};
    std::array<bool, kStrips * kBuses> routeOn{};
    bool anySolo = false;

    for (std::size_t i = 0; i < table.size(); ++i) {
        const Param& p = table[i];
        const bool on = values[i] != 0;
        const auto value = static_cast<float>(values[i]);
        switch (p.kind) {
            case ParamKind::StripGain: next_[stripSlot(p.strip)][0] = dbToGain(values[i]); break;
            case ParamKind::StripMute: stripMute[p.strip] = on; break;
            case ParamKind::StripSolo: stripSolo[p.strip] = on; anySolo |= on; break;
            case ParamKind::StripPan: next_[panSlot(p.strip)][p.field] = value; break;
            case ParamKind::StripLimiter:
                next_[stripLimiterSlot(p.strip)][limiter::On] = values[i] < p.max;
                next_[stripLimiterSlot(p.strip)][limiter::Ceiling] = value;
                break;
            case ParamKind::RouteOn: routeOn[p.strip * kBuses + p.bus] = on; break;
            case ParamKind::RouteGain: next_[routeSlot(p.strip, p.bus)][0] = dbToGain(values[i]); break;
            case ParamKind::Gate: next_[gateSlot(p.strip)][p.field] = value; break;
            case ParamKind::Comp: next_[compSlot(p.strip)][p.field] = value; break;
            case ParamKind::StripEqOn: stripEq[p.strip] = on; break;
            case ParamKind::StripEq: next_[stripCellSlot(p.strip, p.cell)][p.field] = value; break;
            case ParamKind::FixedEq: {
                static constexpr std::array<Setting, kFixedBands> bands{{
                    {1, float(CellType::LowShelf), 200, 0, 0.7f}, {1, float(CellType::Peak), 1000, 0, 0.7f}, {1, float(CellType::HighShelf), 5000, 0, 0.7f}}};
                Setting& band = next_[stripCellSlot(p.strip, p.cell)];
                band = bands[p.cell];
                band[cell::Gain] = value;
                break;
            }
            case ParamKind::BusGain: next_[busSlot(p.bus)][0] = dbToGain(values[i]); break;
            case ParamKind::BusMute: busMute[p.bus] = on; break;
            case ParamKind::BusMix: next_[busMixSlot(p.bus)][p.field] = value; break;
            case ParamKind::BusLimiter: next_[busLimiterSlot(p.bus)][p.field] = value; break;
            case ParamKind::BusEqOn: busEq[p.bus] = on; break;
            case ParamKind::BusEq: next_[busCellSlot(p.bus, p.channel, p.cell)][p.field] = value; break;
            case ParamKind::Trim: next_[channelSlot(p.bus, p.channel)][channel::Trim] = dbToGain(values[i]); break;
            case ParamKind::Denoise: next_[denoiseSlot(p.strip)][p.field] = value; break;
            case ParamKind::Pitch: next_[pitchSlot(p.strip)][p.field] = value; break;
            case ParamKind::Send: next_[sendSlot(p.strip)][p.field] = sendToGain(values[i]); break;
            case ParamKind::SendPost: next_[sendSlot(p.strip)][p.field] = value; break;
            case ParamKind::Return: next_[returnSlot(p.bus)][p.field] = sendToGain(values[i]); break;
            case ParamKind::Reverb: next_[kReverbSlot][p.field] = value; break;
            case ParamKind::Echo: next_[kEchoSlot][p.field] = value; break;
            case ParamKind::Extra: break;  // not part of the mix
            case ParamKind::Delay: next_[channelSlot(p.bus, p.channel)][channel::Delay] = value; break;
        }
    }
    for (int s = 0; s < kStrips; ++s) {
        if (stripMute[s] || (anySolo && !stripSolo[s])) {
            next_[stripSlot(s)][0] = 0;
            // Silent means silent, also for sends taken before the fader.
            next_[sendSlot(s)][send::Reverb] = next_[sendSlot(s)][send::Echo] = 0;
        }
        for (int b = 0; b < kBuses; ++b)
            if (!routeOn[s * kBuses + b]) next_[routeSlot(s, b)][0] = 0;
        if (s < kPhysicalStrips && !stripEq[s])
            for (int n = 0; n < kEqCells; ++n) next_[stripCellSlot(s, n)][cell::On] = 0;
    }
    for (int b = 0; b < kBuses; ++b) {
        if (busMute[b]) next_[busSlot(b)][0] = 0;
        if (!busEq[b])
            for (int n = 0; n < kBusChannels * kEqCells; ++n) next_[busCellSlot(b, 0, n)][cell::On] = 0;
    }
    for (int s = kPhysicalStrips; s < kStrips; ++s)
        for (int n = kFixedBands; n < kEqCells; ++n) next_[stripCellSlot(s, n)] = {0, 0, 1000, 0, 1};

    for (int slot = 0; slot < kSlots; ++slot) {
        if (next_[slot] == wanted_[slot]) continue;
        wanted_[slot] = next_[slot];
        dirty_.set(slot);
    }
}

bool Engine::flush() {
    if (dirty_.none()) return true;
    for (int slot = 0; slot < kSlots; ++slot) {
        if (!dirty_.test(slot)) continue;
        if (!changes_.push({slot, wanted_[slot]})) return false;
        dirty_.reset(slot);
    }
    return true;
}

void Engine::process(const float* const* in, float* const* out, int frames, double rate) {
    const RtScope scope;
    const FlushDenormals flushDenormals;
    if (rate != rate_) {
        rate_ = rate;
        mixer_.setRate(rate);
        sharedRate_.store(static_cast<int>(rate), std::memory_order_relaxed);
    }
    sharedFrames_.store(frames, std::memory_order_relaxed);
    for (int b = 0; b < kBuses; ++b) mixer_.setDeviceChannels(b, deviceChannels_[b].load(std::memory_order_relaxed), !started_);
    Change change;
    // Nothing has been heard before the first cycle, so there is nothing to smooth.
    while (changes_.pop(change)) mixer_.set(change.slot, change.setting, !started_);
    started_ = true;

    std::array<bool, kPassages> fed, tapped;
    bool any = false;
    for (int k = 0; k < kPassages; ++k) {
        any |= fed[k] = feeds_[k].enter();
        any |= tapped[k] = taps_[k].enter();
    }
    if (!any) return mixer_.process(in, out, frames);

    for (int at = 0; at < frames; at += kMostFrames) {
        const int n = std::min(kMostFrames, frames - at);
        std::array<const float*, kInputPorts> from;
        std::array<float*, kOutputPorts> to;
        for (int i = 0; i < kInputPorts; ++i) from[i] = in[i] ? in[i] + at : nullptr;
        for (int i = 0; i < kOutputPorts; ++i) to[i] = out[i] ? out[i] + at : nullptr;
        const auto spare = [&](int port) { return &scratch_[static_cast<std::size_t>(port) * kMostFrames]; };
        for (int k = 0; k < kPassages; ++k) {
            if (!fed[k]) continue;
            const int strip = feeds_[k].place();
            std::array<float*, kBusChannels> mixed{};
            for (int c = 0; c < stripChannels(strip); ++c) {
                const int port = inputPort(strip, c);
                mixed[c] = spare(port);
                if (from[port] == mixed[c]) continue;  // another feed was here first
                if (from[port]) std::copy_n(from[port], n, mixed[c]);
                else std::fill_n(mixed[c], n, 0.0f);
                from[port] = mixed[c];
            }
            feeds_[k].addTo(mixed.data(), stripChannels(strip), n);
        }
        for (int k = 0; k < kPassages; ++k) {
            if (!tapped[k]) continue;
            for (int c = 0; c < std::max(2, taps_[k].channels()); ++c) {
                float*& port = to[outputPort(taps_[k].place(), c)];
                if (!port) port = spare(kInputPorts + outputPort(taps_[k].place(), c));
            }
        }
        mixer_.process(from.data(), to.data(), n);
        for (int k = 0; k < kPassages; ++k) {
            if (!tapped[k]) continue;
            const int bus = taps_[k].place();
            const float* const* channel = &to[static_cast<std::size_t>(outputPort(bus, 0))];
            // One channel means mono: both sides, not the left one alone.
            if (taps_[k].channels() == 1) taps_[k].write(static_cast<std::size_t>(n), [&](std::size_t i, int) { return 0.5f * (channel[0][i] + channel[1][i]); });
            else taps_[k].write(static_cast<std::size_t>(n), [&](std::size_t i, int c) { return channel[c][i]; });
        }
    }
    for (int k = 0; k < kPassages; ++k) {
        if (fed[k]) feeds_[k].leave();
        if (tapped[k]) taps_[k].leave();
    }
}

}  // namespace eightbus
