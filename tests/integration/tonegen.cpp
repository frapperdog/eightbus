// Plays a steady 1 kHz sine at -30 dBFS from the audio thread, for tests. Unlike pw-play it
// reads no file, so any gap heard downstream was not caused by the player.
#include "protocol/quantum.hpp"
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>

#include <cmath>
#include <numbers>

struct Tone {
    void* port;
    float table[48];
    long clock = 0;
};

static void process(void* data, spa_io_position* position) {
    auto* t = static_cast<Tone*>(data);
    const auto n = static_cast<uint32_t>(position->clock.duration);
    if (auto* out = static_cast<float*>(pw_filter_get_dsp_buffer(t->port, n)))
        for (uint32_t i = 0; i < n; ++i) out[i] = t->table[(t->clock + i) % 48];
    t->clock += n;
}

int main(int argc, char** argv) {
    pw_init(&argc, &argv);
    Tone tone{};
    for (int i = 0; i < 48; ++i) tone.table[i] = static_cast<float>(std::pow(10, -1.5) * std::sin(2 * std::numbers::pi * i / 48));
    pw_main_loop* loop = pw_main_loop_new(nullptr);
    pw_filter_events events{};
    events.version = PW_VERSION_FILTER_EVENTS;
    events.process = process;
    pw_filter* filter = pw_filter_new_simple(pw_main_loop_get_loop(loop), "tonegen",
        pw_properties_new(PW_KEY_NODE_NAME, "tonegen", PW_KEY_NODE_LATENCY, eightbus::requestedLatency(), nullptr), &events, &tone);
    tone.port = pw_filter_add_port(filter, PW_DIRECTION_OUTPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 8,
        pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME, "out", nullptr), nullptr, 0);
    if (pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) return 1;
    pw_main_loop_run(loop);
}
