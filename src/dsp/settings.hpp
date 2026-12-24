// What the control thread sends to the audio thread: one small block of numbers per processor.
#pragma once
#include <array>

#include "protocol/params.hpp"

namespace eightbus {

using Setting = std::array<float, 9>;

// Field order inside a Setting. The parameter table uses the same numbers.
namespace gate { enum { On, Threshold, Damping, Sidechain, Attack, Hold, Release }; }
namespace comp { enum { On, In, Out, Ratio, Threshold, Attack, Release, Knee, Makeup }; }
namespace cell { enum { On, Type, Freq, Gain, Q }; }
namespace pan { enum { Mono, X, Y }; }
namespace limiter { enum { On, Ceiling }; }
namespace busmix { enum { Mode, Mono }; }
namespace denoise { enum { On, Amount }; }
namespace pitch { enum { On, Shift, Formant, Mix }; }
namespace send { enum { Reverb, Echo, ReverbPost, EchoPost }; }  // amounts as factors
namespace fxreturn { enum { Reverb, Echo }; }                      // as factors
namespace reverb { enum { Predelay, Decay, Damping }; }
namespace echo { enum { Left, Right, Feedback, LowPass, HighPass }; }
namespace channel { enum { Trim, Delay }; }  // Trim as a factor, not in dB

// Gains come first: one per strip, one per route, one per bus. Field 0 holds the factor.
inline constexpr int kGainSlots = kStrips + kStrips * kBuses + kBuses;
constexpr int stripSlot(int strip) { return strip; }
constexpr int routeSlot(int strip, int bus) { return kStrips + strip * kBuses + bus; }
constexpr int busSlot(int bus) { return kStrips + kStrips * kBuses + bus; }

constexpr int panSlot(int strip) { return kGainSlots + strip; }
constexpr int stripLimiterSlot(int strip) { return panSlot(kStrips) + strip; }
constexpr int gateSlot(int strip) { return stripLimiterSlot(kStrips) + strip; }
constexpr int compSlot(int strip) { return gateSlot(kPhysicalStrips) + strip; }
// Physical strips use six cells. Virtual strips use the first three for their fixed bands.
constexpr int stripCellSlot(int strip, int cell) { return compSlot(kPhysicalStrips) + strip * kEqCells + cell; }
constexpr int busMixSlot(int bus) { return stripCellSlot(kStrips, 0) + bus; }
constexpr int busLimiterSlot(int bus) { return busMixSlot(kBuses) + bus; }
constexpr int channelSlot(int bus, int ch) { return busLimiterSlot(kBuses) + bus * kBusChannels + ch; }
constexpr int busCellSlot(int bus, int ch, int cell) { return channelSlot(kBuses, 0) + (bus * kBusChannels + ch) * kEqCells + cell; }
constexpr int denoiseSlot(int strip) { return busCellSlot(kBuses, 0, 0) + strip; }
constexpr int pitchSlot(int strip) { return denoiseSlot(kPhysicalStrips) + strip; }
constexpr int sendSlot(int strip) { return pitchSlot(kPhysicalStrips) + strip; }
constexpr int returnSlot(int bus) { return sendSlot(kStrips) + bus; }
inline constexpr int kReverbSlot = returnSlot(kBuses);
inline constexpr int kEchoSlot = kReverbSlot + 1;
inline constexpr int kSlots = kEchoSlot + 1;

}  // namespace eightbus
