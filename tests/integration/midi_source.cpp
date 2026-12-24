// A stand-in MIDI controller. Sends each line of hexadecimal bytes from standard input, such as "b0 07 40".
// Lines starting with "u" go out in the newer packet format.
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>
#include <spa/control/control.h>
#include <spa/pod/builder.h>

#include <array>
#include <cstdio>
#include <mutex>
#include <vector>

namespace {
struct Message {
    std::array<uint8_t, 3> bytes;
    bool ump;
};
std::mutex mutex;  // a test tool may lock
std::vector<Message> waiting;
void* port;

void process(void*, spa_io_position*) {
    pw_buffer* buffer = pw_filter_dequeue_buffer(port);
    if (!buffer) return;
    spa_data& d = buffer->buffer->datas[0];
    spa_pod_builder b;
    spa_pod_frame frame;
    spa_pod_builder_init(&b, d.data, d.maxsize);
    spa_pod_builder_push_sequence(&b, &frame, 0);
    const std::lock_guard lock(mutex);
    for (const Message& m : waiting) {
        if (m.ump) {
            const uint32_t word = 0x20000000u | static_cast<uint32_t>(m.bytes[0]) << 16 | static_cast<uint32_t>(m.bytes[1]) << 8 | m.bytes[2];
            spa_pod_builder_control(&b, 0, SPA_CONTROL_UMP);
            spa_pod_builder_bytes(&b, &word, sizeof word);
        } else {
            spa_pod_builder_control(&b, 0, SPA_CONTROL_Midi);
            spa_pod_builder_bytes(&b, m.bytes.data(), 3);
        }
    }
    waiting.clear();
    spa_pod_builder_pop(&b, &frame);
    d.chunk->offset = 0;
    d.chunk->size = b.state.offset;
    pw_filter_queue_buffer(port, buffer);
}
}  // namespace

int main() {
    pw_init(nullptr, nullptr);
    pw_thread_loop* loop = pw_thread_loop_new("midi", nullptr);
    static const pw_filter_events events = [] {
        pw_filter_events e{};
        e.version = PW_VERSION_FILTER_EVENTS;
        e.process = process;
        return e;
    }();
    pw_filter* filter = pw_filter_new_simple(pw_thread_loop_get_loop(loop), "Test controller",
        pw_properties_new(PW_KEY_NODE_NAME, "test.midi", PW_KEY_MEDIA_CLASS, "Midi/Bridge", nullptr), &events, nullptr);
    port = pw_filter_add_port(filter, PW_DIRECTION_OUTPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(void*),
        pw_properties_new(PW_KEY_FORMAT_DSP, "8 bit raw midi", PW_KEY_PORT_NAME, "out", PW_KEY_PORT_ALIAS, "Test controller", nullptr), nullptr, 0);
    pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0);
    pw_thread_loop_start(loop);
    char line[64];
    while (std::fgets(line, sizeof line, stdin)) {
        unsigned a = 0, b = 0, c = 0;
        const bool ump = line[0] == 'u';
        if (std::sscanf(line + ump, "%x %x %x", &a, &b, &c) < 2) continue;
        const std::lock_guard lock(mutex);
        waiting.push_back({{static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c)}, ump});
    }
    pw_thread_loop_stop(loop);
}
