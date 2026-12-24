// The single table of mixer parameters. Daemon, CLI, UI and tests all read it.
#pragma once
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace eightbus {

inline constexpr int kPhysicalStrips = 5;
inline constexpr int kVirtualStrips = 3;
inline constexpr int kStrips = kPhysicalStrips + kVirtualStrips;
inline constexpr int kHardwareBuses = 5;
inline constexpr int kVirtualBuses = 3;
inline constexpr int kBuses = kHardwareBuses + kVirtualBuses;
inline constexpr int kBusChannels = 8;
inline constexpr int kPhysicalChannels = 2;
inline constexpr int kEqCells = 6;
inline constexpr int kFixedBands = 3;  // on virtual strips
inline constexpr int kInputPorts = kPhysicalStrips * kPhysicalChannels + kVirtualStrips * kBusChannels;
inline constexpr int kOutputPorts = kBuses * kBusChannels;

inline constexpr std::array<std::string_view, kStrips> kStripNames{"in1", "in2", "in3", "in4", "in5", "v1", "v2", "v3"};
inline constexpr std::array<std::string_view, kBuses> kBusNames{"A1", "A2", "A3", "A4", "A5", "B1", "B2", "B3"};
inline constexpr std::array<std::string_view, kBusChannels> kChannelNames{"FL", "FR", "FC", "LFE", "RL", "RR", "SL", "SR"};

constexpr int stripChannels(int strip) { return strip < kPhysicalStrips ? kPhysicalChannels : kBusChannels; }
constexpr int inputPort(int strip, int channel) {
    return strip < kPhysicalStrips ? strip * kPhysicalChannels + channel
                                   : kPhysicalStrips * kPhysicalChannels + (strip - kPhysicalStrips) * kBusChannels + channel;
}
constexpr int outputPort(int bus, int channel) { return bus * kBusChannels + channel; }

std::optional<int> stripIndex(std::string_view name);
std::optional<int> busIndex(std::string_view name);

enum class ParamType { Switch, Number, Choice };
enum class ParamKind {
    StripGain, StripMute, StripSolo, StripPan, StripLimiter, RouteOn, RouteGain,
    Gate, Comp, StripEqOn, StripEq, FixedEq,
    BusGain, BusMute, BusMix, BusLimiter, BusEqOn, BusEq, Trim, Delay,
    Denoise, Pitch, Send, SendPost, Return, Reverb, Echo,
    Extra  // recorder, player, network, hotkeys: settings that are not part of the mix and not of a scene
};

struct Param {
    std::string key;
    ParamType type;
    ParamKind kind;
    int strip = -1;    // -1 when the parameter belongs to a bus or an effect
    int bus = -1;      // -1 when the parameter belongs to a strip only or an effect
    int channel = -1;  // bus EQ, trim and delay
    int cell = -1;     // EQ band
    int field = 0;     // position within its processor's settings, see dsp/settings.hpp
    double min = 0;
    double max = 1;
    double def = 0;
    bool whole = false;  // only whole numbers make sense
    std::span<const std::string_view> choices{};  // a Choice's value is its position in this list
};

inline constexpr int kNetworkStreams = 8;  // each way

inline constexpr double kMinDb = -60.0;
inline constexpr double kMaxDb = 12.0;

std::span<const Param> params();
std::optional<int> findParam(std::string_view key);
int paramIndex(ParamKind kind, int strip, int bus);

// Matches a key against a pattern in which '*' stands for any run of characters.
bool globMatch(std::string_view pattern, std::string_view key);

// -60 dB and below is silence.
float dbToGain(double db);

// Where a level sits on a fader, from 0 to 1, and back. The upper half covers the levels people work at.
double dbToFader(double db);
double faderToDb(double position);

// Effect sends and returns go from 0 to 10: 0 is off, and the rest runs evenly from -40 to 0 dB.
float sendToGain(double amount);

}  // namespace eightbus
