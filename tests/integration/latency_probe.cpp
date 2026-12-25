// Sends one pulse out of "pulse" and counts samples until it arrives at "return".
// Prints: <delay in samples> <buffer size>. Test links the two ports through the path to measure.
#include "protocol/quantum.hpp"
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>

#include <cmath>
#include <cstdio>

struct Probe {
    pw_main_loop* loop;
    void* out;
    void* in;
    long clock = 0, sentAt = -1, delay = -1;
    int quantum = 0, heardAny = 0;
};

static void process(void* data, spa_io_position* position) {
    auto* p = static_cast<Probe*>(data);
    const auto n = static_cast<uint32_t>(position->clock.duration);
    auto* out = static_cast<float*>(pw_filter_get_dsp_buffer(p->out, n));
    auto* in = static_cast<float*>(pw_filter_get_dsp_buffer(p->in, n));
    p->quantum = static_cast<int>(n);
    if (out) {
        for (uint32_t i = 0; i < n; ++i) out[i] = 0;
        // Give both links a second to settle before the pulse.
        if (in && p->sentAt < 0 && ++p->heardAny > 200) {
            out[0] = 0.03f;
            p->sentAt = p->clock;
        }
    }
    if (in && p->sentAt >= 0 && p->delay < 0)
        for (uint32_t i = 0; i < n; ++i)
            if (std::fabs(in[i]) > 0.01f) {
                p->delay = p->clock + i - p->sentAt;
                break;
            }
    p->clock += n;
}

int main(int argc, char** argv) {
    pw_init(&argc, &argv);
    Probe p{};
    p.loop = pw_main_loop_new(nullptr);
    pw_filter_events events{};
    events.version = PW_VERSION_FILTER_EVENTS;
    events.process = process;
    pw_filter* filter = pw_filter_new_simple(pw_main_loop_get_loop(p.loop), "probe",
        pw_properties_new(PW_KEY_NODE_NAME, "probe", PW_KEY_NODE_LATENCY, eightbus::requestedLatency(), nullptr), &events, &p);
    const auto port = [&](pw_direction d, const char* name) {
        return pw_filter_add_port(filter, d, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 8,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME, name, nullptr), nullptr, 0);
    };
    p.out = port(PW_DIRECTION_OUTPUT, "pulse");
    p.in = port(PW_DIRECTION_INPUT, "return");
    pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0);
    spa_source* timer = pw_loop_add_timer(pw_main_loop_get_loop(p.loop), [](void* data, uint64_t) {
        auto* q = static_cast<Probe*>(data);
        static int ticks = 0;
        if (q->delay >= 0 || ++ticks > 150) pw_main_loop_quit(q->loop);
    }, &p);
    timespec every{0, 100000000};
    pw_loop_update_timer(pw_main_loop_get_loop(p.loop), timer, &every, &every, false);
    pw_main_loop_run(p.loop);
    printf("%ld %d\n", p.delay, p.quantum);
    return p.delay < 0;
}
