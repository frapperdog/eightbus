// The VBAN audio packet, as the protocol specifies it: a 28-byte header, then PCM samples.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "media/wav.hpp"

namespace eightbus::vban {

inline constexpr std::size_t kHeader = 28;
inline constexpr std::size_t kMostData = 1436;
inline constexpr int kMostFrames = 256;
inline constexpr std::size_t kMostName = 16;

struct Packet {
    std::string name;
    int rate = 0;
    int channels = 0;
    int frames = 0;
    uint32_t number = 0;
    std::optional<SampleFormat> format;  // nothing when it is a kind we do not play
    const uint8_t* data = nullptr;
};

bool knownRate(int rate);
int framesPerPacket(int channels, SampleFormat format);
// Starts a packet. The samples follow through putSample().
void header(std::vector<uint8_t>& out, std::string_view name, int rate, int channels, int frames, SampleFormat format, uint32_t number);
// Nothing when this is not a complete VBAN audio packet.
std::optional<Packet> parse(const uint8_t* bytes, std::size_t size);
float sampleAt(const Packet& packet, int frame, int channel);

}  // namespace eightbus::vban
