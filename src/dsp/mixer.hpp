// The mix itself: strips -> route matrix -> buses, with their processors. No PipeWire, no Qt.
// Only the constructor allocates.
#pragma once
#include <array>
#include <vector>

#include "dsp/denoiser.hpp"
#include "dsp/effects.hpp"
#include "dsp/meters.hpp"
#include "dsp/pitch.hpp"
#include "dsp/processors.hpp"
#include "dsp/settings.hpp"

namespace eightbus {

// In the order of the "mode" choices in protocol/params.cpp.
enum class BusMode { Direct, DownmixA, DownmixB, Auto };

class Mixer {
public:
    static constexpr double kRampSeconds = 0.010;

    Mixer();
    void setRate(double rate);
    // Changes one slot from dsp/settings.hpp. Snapping skips the smoothing.
    void set(int slot, const Setting& setting, bool snap = false);
    void setGain(int slot, float gain) { set(slot, {gain}); }
    void snapGain(int slot, float gain) { set(slot, {gain}, true); }

    // Which channels the bus's device plays, one bit each from FL up. BusMode::Auto folds the others
    // into them. 0 means that there is no device, and then nothing is folded.
    void setDeviceChannels(int bus, unsigned mask, bool snap = false);

    // Null inputs are silence and null outputs are skipped. Output buffers are overwritten.
    void process(const float* const* in, float* const* out, int frames);
    Meters& meters() { return meters_; }

private:
    static constexpr int kChunk = 256;
    using Buffer = std::array<float, kChunk>;
    using Buffers = std::array<float*, kBusChannels>;

    struct Voice {  // only physical strips have these
        explicit Voice(int strip) : denoiser(strip * Denoiser::kFrame / kPhysicalStrips) {}
        Denoiser denoiser;
        PitchShifter pitch;
    };
    struct Send {
        Ramp before, after;  // the fader
        bool silent() const { return before.silent() && after.silent(); }
    };
    struct Strip {
        Ramp mono;
        std::array<Ramp, kBusChannels> pan;
        Gate gate;
        Compressor comp;
        std::array<EqCell, kEqCells> eq;
        Limiter limiter;
        std::array<Send, 2> sends;  // reverb, echo
    };
    struct Bus {
        Ramp mono;
        // The fold-down: how much of the centre, the rear pair and the side pair goes to the front, and of
        // the rear and side pairs to each other. The channels themselves then stay (1) or go (0).
        Ramp centre, rear, side, rearToSide, sideToRear;
        std::array<Ramp, kBusChannels> stay;
        BusMode mode = BusMode::Direct;
        unsigned device = 0;
        std::array<Ramp, kBusChannels> trim;
        std::array<Delay, kBusChannels> delay;
        std::array<std::array<EqCell, kEqCells>, kBusChannels> eq;
        Limiter limiter;
        std::array<Ramp, 2> returns;
        bool foldsDown() const {
            for (const Ramp& ramp : stay)
                if (ramp.moving() || ramp.value() != 1) return true;
            return false;
        }
    };

    void processChunk(const float* const* in, float* const* out, int offset, int n);
    // Returns false when nothing is switched on and the input can be used as it is.
    bool processStrip(int strip, const float* const* in, int offset, int n);
    void sendStrip(int strip, const std::array<const float*, kBusChannels>& src, int n);
    void processEffects(int n);
    void processBus(int bus, float* const* out, int offset, int n);
    void setFold(Bus& bus, bool snap);
    static void blendPair(float* left, float* right, Ramp mono, int n);
    static void scale(float* audio, Ramp& gain, int n);

    Meters meters_;
    double rate_ = 48000;
    std::array<Setting, kSlots> settings_{};
    std::array<Ramp, kGainSlots> gains_;
    std::array<Strip, kStrips> strips_;
    std::vector<Voice> voices_;
    Reverb reverb_;
    Echo echo_;
    std::array<Bus, kBuses> buses_;
    std::vector<float> delayMemory_;
    std::array<Buffer, kBusChannels> strip_{};
    std::array<std::array<Buffer, kBusChannels>, kBuses> bus_{};
    std::array<std::array<Buffer, 2>, 2> effect_{};
    std::array<bool, 2> sent_{};
    std::array<std::array<bool, kBusChannels>, kBuses> needed_{};
    Buffer stripGain_{}, routeGain_{}, busGain_{};
};

}  // namespace eightbus
