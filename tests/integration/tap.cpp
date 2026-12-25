// Records all 64 bus channels as one PipeWire node, for tests.
// Audio goes straight into a memory-mapped ring, so slow disks cannot cause gaps in the recording.
// File layout: int64 frames written, padding to 4096 bytes, then kFrames x 64 floats.
#include "protocol/quantum.hpp"
#include <fcntl.h>
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>
#include <sys/mman.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <string>

constexpr int kPorts = 64;
constexpr long kFrames = 48000 * 4;

struct Tap {
    void* ports[kPorts];
    std::atomic<long>* written;
    float* ring;
};

static void process(void* data, spa_io_position* position) {
    auto* t = static_cast<Tap*>(data);
    const auto n = static_cast<uint32_t>(position->clock.duration);
    const long start = t->written->load(std::memory_order_relaxed);
    for (int p = 0; p < kPorts; ++p) {
        const auto* in = static_cast<const float*>(pw_filter_get_dsp_buffer(t->ports[p], n));
        for (uint32_t i = 0; i < n; ++i) t->ring[(start + i) % kFrames * kPorts + p] = in ? in[i] : 0.0f;
    }
    t->written->store(start + n, std::memory_order_release);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const size_t size = 4096 + kFrames * kPorts * sizeof(float);
    const int fd = open(argv[1], O_CREAT | O_RDWR | O_TRUNC, 0600);
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(size)) != 0) return 1;
    void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
    if (memory == MAP_FAILED) return 1;
    mlock(memory, size);

    pw_init(&argc, &argv);
    Tap tap{};
    tap.written = static_cast<std::atomic<long>*>(memory);
    tap.ring = reinterpret_cast<float*>(static_cast<char*>(memory) + 4096);
    pw_main_loop* loop = pw_main_loop_new(nullptr);
    pw_filter_events events{};
    events.version = PW_VERSION_FILTER_EVENTS;
    events.process = process;
    pw_filter* filter = pw_filter_new_simple(pw_main_loop_get_loop(loop), "tap",
        pw_properties_new(PW_KEY_NODE_NAME, "tap", PW_KEY_NODE_LATENCY, eightbus::requestedLatency(), PW_KEY_NODE_ALWAYS_PROCESS, "true", nullptr),
        &events, &tap);
    for (int p = 0; p < kPorts; ++p)
        tap.ports[p] = pw_filter_add_port(filter, PW_DIRECTION_INPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 8,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME, std::to_string(p).c_str(), nullptr),
            nullptr, 0);
    if (pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) return 1;
    pw_main_loop_run(loop);
}
