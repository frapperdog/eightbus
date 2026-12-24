// Sends buses to other computers and plays what they send, as VBAN streams over UDP. Has a thread of its own.
#pragma once
#include <netinet/in.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "dsp/resampler.hpp"
#include "engine/engine.hpp"
#include "media/vban.hpp"

namespace eightbus {

struct NetworkSettings {
    struct In {
        bool on = false;
        int strip = 0;
        std::string name;
        uint32_t from = 0;  // IPv4 in network order, 0 for anyone
        bool operator==(const In&) const = default;
    };
    struct Out {
        bool on = false;
        int bus = 0;
        std::string name;
        uint32_t to = 0;
        int port = 6980;
        int channels = 2;
        SampleFormat format = SampleFormat::Int16;
        bool operator==(const Out&) const = default;
    };
    int port = 6980;  // where we listen
    std::array<In, kNetworkStreams> in;
    std::array<Out, kNetworkStreams> out;
    bool operator==(const NetworkSettings&) const = default;
};

struct NetworkState {
    enum Stage { Off, Waiting, Playing, Sending, NoAddress, WrongKind, WrongRate, PortTaken, Unreachable };
    struct Stream {
        Stage stage = Off;
        uint32_t from = 0;
        int rate = 0, channels = 0;
        uint32_t lost = 0;  // packets that never came
        uint32_t gaps = 0;  // times the sound ran out
    };
    std::array<Stream, kNetworkStreams> in, out;
};

class Network {
public:
    explicit Network(Engine& engine) : engine_(engine) {}
    ~Network();
    void set(const NetworkSettings& settings);
    NetworkState state() const;

private:
    using Clock = std::chrono::steady_clock;
    struct Receiver {
        Varispeed convert;
        std::vector<float> frame, made;
        int rate = 0, channels = 0, used = 0, engineRate = 0;
        uint32_t next = 0;
        std::size_t runDry = 0;
        Clock::time_point heard{}, opened{}, windowEnd{};
        double pause = 0;      // the longest recent wait for a packet, in seconds
        std::size_t low = 0;   // the least that was stored since the window began
        double level = -1;     // the same over the last few windows, below 0 while unknown
        double trim = 1;
    };
    struct Sender {
        std::vector<uint8_t> packet;
        std::vector<float> samples;
        uint32_t number = 0;
        int rate = 0;
    };
    void work();
    void apply(const NetworkSettings& next);
    void receive();
    void play(int n, const vban::Packet& packet, uint32_t from);
    void send(int n);
    void quieten(int n);

    Engine& engine_;
    std::thread thread_;
    std::atomic<bool> quit_{false};
    mutable std::mutex mutex_;  // guards wanted_, changed_ and shared_
    NetworkSettings wanted_;
    bool changed_ = false;
    NetworkState shared_;

    // Only the network thread uses these.
    NetworkSettings now_;
    NetworkState state_;
    std::array<Receiver, kNetworkStreams> receivers_;
    std::array<Sender, kNetworkStreams> senders_;
    int listen_ = -1, talk_ = -1;
};

}  // namespace eightbus
