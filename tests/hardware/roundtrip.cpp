// Watches a return signal and, only with --noise, measures delay with quiet noise bursts.
// Prints numbers only. Audio stays in memory and is never saved.
// Usage: roundtrip <seconds> [--noise]
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

constexpr int kBurst = 4096;
constexpr int kWindow = 48000;     // one second from the start of each burst
constexpr float kLevel = 0.0316f;  // -30 dBFS

// Sending and receiving are separate nodes, so the probe itself does not form a loop,
// which PipeWire would break by adding a buffer of delay.
struct Probe {
    void* out = nullptr;
    void* in = nullptr;
    bool noise = false;
    std::vector<float> burst = std::vector<float>(kBurst);
    std::vector<float> heard = std::vector<float>(kWindow);
    std::atomic<int64_t> burstAt{-1};
    std::atomic<bool> full{false};
    std::atomic<float> peak{0};
    std::atomic<int> quantum{0}, rate{0};
};

static void send(void* data, spa_io_position* position) {
    auto* p = static_cast<Probe*>(data);
    const auto n = static_cast<uint32_t>(position->clock.duration);
    auto* out = static_cast<float*>(pw_filter_get_dsp_buffer(p->out, n));
    if (!out) return;
    const int64_t now = static_cast<int64_t>(position->clock.position), start = p->burstAt.load();
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t at = now + i - start;
        out[i] = p->noise && start >= 0 && at >= 0 && at < kBurst ? p->burst[at] : 0.0f;
    }
}

static void receive(void* data, spa_io_position* position) {
    auto* p = static_cast<Probe*>(data);
    const auto n = static_cast<uint32_t>(position->clock.duration);
    p->quantum = static_cast<int>(n);
    p->rate = static_cast<int>(position->clock.rate.denom);
    const auto* in = static_cast<const float*>(pw_filter_get_dsp_buffer(p->in, n));
    const int64_t now = static_cast<int64_t>(position->clock.position);
    if (p->burstAt < 0) p->burstAt = now + 24000;
    const int64_t start = p->burstAt;
    float peak = p->peak;
    for (uint32_t i = 0; i < n; ++i) {
        const float value = in ? in[i] : 0.0f;
        peak = std::max(peak, std::fabs(value));
        const int64_t at = now + i - start;
        if (!p->full && at >= 0 && at < kWindow) p->heard[at] = value;
    }
    p->peak = peak;
    if (now + n - start >= kWindow) p->full = true;
}

int main(int argc, char** argv) {
    pw_init(&argc, &argv);
    if (argc < 2) return 2;
    const int seconds = atoi(argv[1]);
    Probe p;
    p.noise = argc > 2 && !strcmp(argv[2], "--noise");
    uint32_t seed = 1;
    for (float& v : p.burst) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        v = seed & 1 ? kLevel : -kLevel;
    }
    pw_thread_loop* loop = pw_thread_loop_new("probe", nullptr);
    pw_thread_loop_lock(loop);
    pw_thread_loop_start(loop);
    static pw_filter_events sendEvents{}, receiveEvents{};
    sendEvents.version = receiveEvents.version = PW_VERSION_FILTER_EVENTS;
    sendEvents.process = send;
    receiveEvents.process = receive;
    const auto node = [&](const char* name, const char* port, pw_direction d, const pw_filter_events* events, void** where) {
        pw_filter* f = pw_filter_new_simple(pw_thread_loop_get_loop(loop), name,
            // One group means one clock, even when the two ends sit on different sound cards.
            pw_properties_new(PW_KEY_NODE_NAME, name, PW_KEY_NODE_LATENCY, "256/48000",
                              PW_KEY_NODE_GROUP, "eightbus.probe", nullptr), events, &p);
        *where = pw_filter_add_port(f, d, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 8,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME, port, nullptr), nullptr, 0);
        pw_filter_connect(f, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0);
        return f;
    };
    if (p.noise) node("probe.send", "out", PW_DIRECTION_OUTPUT, &sendEvents, &p.out);
    node("probe.receive", "in", PW_DIRECTION_INPUT, &receiveEvents, &p.in);
    pw_thread_loop_unlock(loop);

    for (int second = 0; second < seconds; ++second) {
        const timespec one{1, 0};
        nanosleep(&one, nullptr);
        if (!p.noise || !p.full) continue;
        double best = 0, energy = 0;
        int delay = -1;
        for (float v : p.heard) energy += v * v;
        for (int lag = 0; lag < kWindow - kBurst; ++lag) {
            double sum = 0;
            for (int i = 0; i < kBurst; ++i) sum += p.heard[lag + i] * p.burst[i];
            if (std::fabs(sum) > best) best = std::fabs(sum), delay = lag;
        }
        // 1.0 means the burst came back perfectly clean. Below 0.3 it was probably not heard.
        const double match = energy > 0 ? best / std::sqrt(energy * kBurst * kLevel * kLevel) : 0;
        printf("burst delay %d samples match %.2f\n", match > 0.3 ? delay : -1, match);
        p.burstAt = -1;
        p.full = false;
    }
    printf("buffer %d rate %d peak %.1f dBFS\n", p.quantum.load(), p.rate.load(), 20 * std::log10(std::max(p.peak.load(), 1e-7f)));
    fflush(stdout);
    _Exit(0);
}
