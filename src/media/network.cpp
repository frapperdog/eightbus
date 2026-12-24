#include "media/network.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>

namespace eightbus {
namespace {
using namespace std::chrono_literals;
constexpr std::size_t kStore = 1 << 15;  // frames each way, 0.7 s at 48 kHz
constexpr double kMargin = 0.010;        // seconds that should be left at the worst moment
constexpr double kTooMuch = 0.150;       // more than this left over is only delay
}  // namespace

Network::~Network() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

void Network::set(const NetworkSettings& settings) {
    {
        const std::lock_guard lock(mutex_);
        if (settings == wanted_) return;
        wanted_ = settings;
        changed_ = true;
    }
    if (!thread_.joinable()) thread_ = std::thread(&Network::work, this);
}

NetworkState Network::state() const {
    const std::lock_guard lock(mutex_);
    return shared_;
}

void Network::work() {
    auto publish = Clock::now();
    while (!quit_) {
        {
            const std::lock_guard lock(mutex_);
            if (changed_) {
                changed_ = false;
                const NetworkSettings next = wanted_;
                apply(next);
                publish = {};
            }
            if (const auto now = Clock::now(); now >= publish) {
                shared_ = state_;
                publish = now + 100ms;
            }
        }
        const bool sending = std::any_of(now_.out.begin(), now_.out.end(), [](const auto& s) { return s.on; });
        const bool busy = sending || listen_ >= 0;
        pollfd wait{listen_, POLLIN, 0};
        // Buses are looked at every millisecond, so packets leave soon after the sound was made.
        poll(&wait, listen_ >= 0 ? 1 : 0, sending ? 1 : busy ? 20 : 50);
        if (listen_ >= 0) receive();
        for (int n = 0; n < kNetworkStreams; ++n) {
            if (now_.out[n].on) send(n);
            if (now_.in[n].on && state_.in[n].stage == NetworkState::Playing && Clock::now() - receivers_[n].heard > 1s) quieten(n);
        }
    }
    apply({});
    if (talk_ >= 0) ::close(talk_);
}

void Network::apply(const NetworkSettings& next) {
    for (int n = 0; n < kNetworkStreams; ++n) {
        if (next.in[n] != now_.in[n] || next.port != now_.port) {
            engine_.feeds()[1 + n].close();
            receivers_[n] = {};
            state_.in[n] = {};
        }
        if (next.out[n] != now_.out[n]) {
            engine_.taps()[1 + n].close();
            senders_[n].rate = 0;
            state_.out[n] = {};
        }
    }
    const bool listening = std::any_of(next.in.begin(), next.in.end(), [](const auto& s) { return s.on; });
    if (listen_ >= 0 && (!listening || next.port != now_.port)) {
        ::close(listen_);
        listen_ = -1;
    }
    now_ = next;
    // The port is open only while something is meant to come in.
    if (listening && listen_ < 0) {
        listen_ = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<uint16_t>(now_.port));
        address.sin_addr.s_addr = INADDR_ANY;
        if (bind(listen_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
            ::close(listen_);
            listen_ = -1;
        }
    }
    for (int n = 0; n < kNetworkStreams; ++n) {
        auto& stage = state_.in[n].stage;
        if (now_.in[n].on && (stage == NetworkState::Off || listen_ < 0)) stage = listen_ < 0 ? NetworkState::PortTaken : NetworkState::Waiting;
        if (now_.in[n].on && stage == NetworkState::PortTaken && listen_ >= 0) stage = NetworkState::Waiting;
    }
}

// --- Receiving ---

void Network::receive() {
    uint8_t bytes[2048];
    sockaddr_in from{};
    // A limit, so that a flood cannot keep us from sending.
    for (int i = 0; i < 256; ++i) {
        socklen_t length = sizeof from;
        const ssize_t size = recvfrom(listen_, bytes, sizeof bytes, 0, reinterpret_cast<sockaddr*>(&from), &length);
        if (size < 0) return;
        const auto packet = vban::parse(bytes, static_cast<std::size_t>(size));
        if (!packet) continue;
        for (int n = 0; n < kNetworkStreams; ++n) {
            const auto& wanted = now_.in[n];
            if (wanted.on && wanted.name == packet->name && (!wanted.from || wanted.from == from.sin_addr.s_addr)) play(n, *packet, from.sin_addr.s_addr);
        }
    }
}

void Network::play(int n, const vban::Packet& packet, uint32_t from) {
    Receiver& r = receivers_[n];
    auto& state = state_.in[n];
    const auto now = Clock::now();
    // Two computers may use the same name. The first one is heard until it stops.
    if (state.from && state.from != from && now - r.heard < 1s) return;
    const int engineRate = engine_.rate();
    if (!packet.format || !engineRate) {
        if (state.stage != NetworkState::Playing) state.stage = packet.format ? NetworkState::Waiting : NetworkState::WrongKind;
        return;
    }
    if (packet.rate / engineRate >= Varispeed::kMostRatio || engineRate / packet.rate >= Varispeed::kMostRatio) {
        state.stage = NetworkState::WrongRate;
        return;
    }
    Passage& feed = engine_.feeds()[1 + n];
    if (!feed.isOpen() || packet.rate != r.rate || packet.channels != r.channels || engineRate != r.engineRate || from != state.from ||
        r.level > kTooMuch * engineRate) {
        r.rate = packet.rate;
        r.channels = packet.channels;
        r.engineRate = engineRate;
        r.used = std::min(packet.channels, stripChannels(now_.in[n].strip));
        r.next = packet.number;
        r.convert.set(packet.rate, engineRate, r.used);
        r.frame.assign(static_cast<std::size_t>(r.used), 0.0f);
        r.runDry = 0;
        r.opened = r.heard = now;
        r.pause = 0;
        r.level = -1;
        r.trim = 1;
        feed.open(now_.in[n].strip, r.used, kStore);
        state.from = from;
        state.rate = packet.rate;
        state.channels = packet.channels;
    }
    // Computers with a large audio buffer send several packets at once and then pause, and Wi-Fi does the same.
    // The longest pause is remembered and forgotten again over about a minute.
    const double waited = std::chrono::duration<double>(now - r.heard).count();
    r.pause = std::max(waited, r.pause * std::exp(-waited / 60));
    r.heard = now;
    state.stage = NetworkState::Playing;

    const auto ahead = static_cast<int32_t>(packet.number - r.next);
    if (ahead < 0 && ahead > -64) return;  // it came too late, silence has taken its place
    const uint32_t missing = ahead > 0 && ahead < 16 ? static_cast<uint32_t>(ahead) : 0;
    state.lost += missing;
    r.next = packet.number + 1;
    // Only listens for a moment at first, to learn how evenly the packets come.
    if (now - r.opened < 60ms) return;

    if (feed.lost() != r.runDry && !feed.flowing()) {
        ++state.gaps;
        r.runDry = feed.lost();
    }
    if (feed.flowing()) {
        // The store is at its lowest just before a packet arrives. The other computer's clock runs a little faster or
        // slower than ours, so its sound is read slightly faster or slower to keep that lowest point where it should be.
        // At most 0.2 %, which is far less than can be heard as pitch.
        r.low = std::min(r.low, feed.stored());
        if (now >= r.windowEnd) {
            const auto low = static_cast<double>(r.low);
            r.level = r.level < 0 ? low : r.level + (low - r.level) / 2;
            r.trim = 1 + std::clamp((r.level - kMargin * engineRate) * 4e-6, -0.002, 0.002);
            r.low = feed.stored();
            r.windowEnd = now + 500ms;
        }
    }

    r.made.clear();
    const auto push = [&] {
        const std::size_t before = r.made.size();
        // Channel by channel for each new frame, which is the order the store wants.
        r.convert.push(r.frame.data(), r.trim, [&](int, float x) { r.made.push_back(x); });
        return r.made.size() - before;
    };
    std::fill(r.frame.begin(), r.frame.end(), 0.0f);
    for (uint32_t i = 0; i < missing * static_cast<uint32_t>(packet.frames); ++i) push();
    for (int i = 0; i < packet.frames; ++i) {
        for (int c = 0; c < r.used; ++c) r.frame[static_cast<std::size_t>(c)] = vban::sampleAt(packet, i, c);
        push();
    }
    const auto channels = static_cast<std::size_t>(r.used);
    feed.write(r.made.size() / channels, [&](std::size_t i, int c) { return r.made[i * channels + static_cast<std::size_t>(c)]; });
    // Starts once the longest pause is covered.
    const double needed = (r.pause + kMargin) * engineRate + engine_.frames();
    if (!feed.flowing() && static_cast<double>(feed.stored()) >= needed) {
        r.runDry = feed.lost();
        r.low = kStore;
        r.level = -1;
        r.windowEnd = now + 500ms;
        feed.setFlowing(true);
    }
}

void Network::quieten(int n) {
    engine_.feeds()[1 + n].close();
    state_.in[n].stage = NetworkState::Waiting;
}

// --- Sending ---

void Network::send(int n) {
    const auto& stream = now_.out[n];
    Sender& s = senders_[n];
    auto& stage = state_.out[n].stage;
    if (!stream.to) {
        stage = NetworkState::NoAddress;
        return;
    }
    const int rate = engine_.rate();
    Passage& tap = engine_.taps()[1 + n];
    if (!rate) {
        stage = NetworkState::Waiting;
        return;
    }
    if (!vban::knownRate(rate)) {
        stage = NetworkState::WrongRate;
        return tap.close();
    }
    if (rate != s.rate) {
        s.rate = rate;
        tap.open(stream.bus, stream.channels, kStore);
        if (stage != NetworkState::Unreachable) stage = NetworkState::Sending;
    }
    if (talk_ < 0) talk_ = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<uint16_t>(stream.port));
    to.sin_addr.s_addr = stream.to;

    const auto channels = static_cast<std::size_t>(stream.channels);
    const auto frames = static_cast<std::size_t>(vban::framesPerPacket(stream.channels, stream.format));
    s.samples.resize(frames * channels);
    while (tap.stored() >= frames) {
        tap.read(frames, [&](std::size_t i, int c, float x) { s.samples[i * channels + static_cast<std::size_t>(c)] = x; });
        vban::header(s.packet, stream.name, rate, stream.channels, static_cast<int>(frames), stream.format, s.number++);
        for (const float x : s.samples) putSample(s.packet, x, stream.format);
        const bool sent = sendto(talk_, s.packet.data(), s.packet.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof to) >= 0;
        if (sent) stage = NetworkState::Sending;
        // A refused packet only means that nobody listens there yet.
        else if (errno != EAGAIN && errno != ECONNREFUSED) stage = NetworkState::Unreachable;
    }
}

}  // namespace eightbus
