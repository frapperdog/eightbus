#pragma once

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace eightbus {

// A node latency request in units of 1/48000 s. PipeWire chooses the graph quantum.
constexpr const char* nodeLatency(std::string_view value) {
    if (value == "64") return "64/48000";
    if (value == "128") return "128/48000";
    if (value.empty() || value == "256") return "256/48000";
    if (value == "512") return "512/48000";
    if (value == "1024") return "1024/48000";
    if (value == "2048") return "2048/48000";
    return nullptr;
}

// For the test programs. The mixer itself uses daemon/buffer.hpp.
inline const char* requestedLatency() {
    const char* value = std::getenv("EIGHTBUS_QUANTUM");
    if (const auto* latency = nodeLatency(value ? value : "")) return latency;
    std::fputs("Invalid EIGHTBUS_QUANTUM, using 256/48000\n", stderr);
    return nodeLatency("");
}

}  // namespace eightbus
