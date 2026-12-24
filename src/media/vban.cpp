#include "media/vban.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace eightbus::vban {
namespace {
constexpr std::array<int, 21> kRates{6000,  12000, 24000, 48000, 96000, 192000, 384000, 8000,   16000,  32000, 64000,
                                     128000, 256000, 512000, 11025, 22050, 44100,  88200,  176400, 352800, 705600};
constexpr uint8_t kInt16 = 1, kInt24 = 2;
}  // namespace

bool knownRate(int rate) { return std::find(kRates.begin(), kRates.end(), rate) != kRates.end(); }

int framesPerPacket(int channels, SampleFormat format) {
    return std::min(kMostFrames, static_cast<int>(kMostData) / (channels * bytesPerSample(format)));
}

void header(std::vector<uint8_t>& out, std::string_view name, int rate, int channels, int frames, SampleFormat format, uint32_t number) {
    out.assign(kHeader, 0);
    std::memcpy(out.data(), "VBAN", 4);
    // The upper three bits would name another kind of content. Zero is audio.
    out[4] = static_cast<uint8_t>(std::find(kRates.begin(), kRates.end(), rate) - kRates.begin());
    out[5] = static_cast<uint8_t>(frames - 1);
    out[6] = static_cast<uint8_t>(channels - 1);
    out[7] = format == SampleFormat::Int16 ? kInt16 : kInt24;
    std::memcpy(&out[8], name.data(), std::min(name.size(), kMostName));
    for (std::size_t i = 0; i < 4; ++i) out[24 + i] = static_cast<uint8_t>(number >> (8 * i));
}

std::optional<Packet> parse(const uint8_t* bytes, std::size_t size) {
    if (size <= kHeader || std::memcmp(bytes, "VBAN", 4) != 0 || (bytes[4] & 0xe0) != 0) return std::nullopt;
    const std::size_t rate = bytes[4] & 0x1f;
    if (rate >= kRates.size()) return std::nullopt;
    Packet p;
    p.rate = kRates[rate];
    p.frames = bytes[5] + 1;
    p.channels = bytes[6] + 1;
    const auto* name = reinterpret_cast<const char*>(bytes + 8);
    p.name.assign(name, strnlen(name, kMostName));
    for (std::size_t i = 0; i < 4; ++i) p.number |= static_cast<uint32_t>(bytes[24 + i]) << (8 * i);
    p.data = bytes + kHeader;
    if (bytes[7] == kInt16) p.format = SampleFormat::Int16;
    else if (bytes[7] == kInt24) p.format = SampleFormat::Int24;
    else return p;  // a codec or another sample type
    if (size < kHeader + static_cast<std::size_t>(p.frames * p.channels * bytesPerSample(*p.format))) return std::nullopt;
    return p;
}

float sampleAt(const Packet& packet, int frame, int channel) {
    const int bytes = bytesPerSample(*packet.format);
    const uint8_t* at = packet.data + static_cast<std::ptrdiff_t>((frame * packet.channels + channel) * bytes);
    uint32_t raw = 0;
    for (int i = 0; i < bytes; ++i) raw |= static_cast<uint32_t>(at[i]) << (32 - 8 * bytes + 8 * i);
    return static_cast<float>(static_cast<int32_t>(raw)) / 2147483648.0f;
}

}  // namespace eightbus::vban
