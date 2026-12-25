#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <thread>
#include <vector>

#include "engine/engine.hpp"
#include "engine/rt_guard.hpp"
#include "protocol/quantum.hpp"

using namespace eightbus;

namespace {
struct Desk {
    Engine engine;
    std::vector<double> values;
    std::vector<float> one = std::vector<float>(8192, 1.0f);
    std::vector<std::vector<float>> outData{kOutputPorts, std::vector<float>(8192)};
    const float* in[kInputPorts];
    float* out[kOutputPorts];
    Desk() {
        for (const Param& p : params()) values.push_back(p.def);
        for (auto& p : in) p = one.data();
        for (int i = 0; i < kOutputPorts; ++i) out[i] = outData[i].data();
    }
    void set(ParamKind kind, int strip, int bus, double value) { values[paramIndex(kind, strip, bus)] = value; }
    void apply() {
        engine.setValues(values);
        engine.flush();
    }
    // Long enough for every ramp to finish. Runs with the audio-thread guard active.
    float level(int bus) {
        engine.process(in, out, 1024, 48000);
        return outData[outputPort(bus, 0)][1023];
    }
};
}  // namespace

TEST_CASE("latency requests accept only supported frame counts at the reference rate") {
    CHECK(std::string_view(nodeLatency("")) == "256/48000");
    for (const auto frames : {"64", "128", "256", "512", "1024", "2048"}) {
        REQUIRE(nodeLatency(frames));
        CHECK(nodeLatency(frames) == std::string(frames) + "/48000");
    }
    for (const auto invalid : {"0", "127", "-64", "128/96000", "256 ", "8192"})
        CHECK(nodeLatency(invalid) == nullptr);
}

TEST_CASE("the actual engine callback enters and leaves the real-time guard") {
    Desk d;
    d.apply();
    const auto before = rtEntries;
    d.level(0);
    CHECK(rtEntries > before);
    CHECK(rtDepth == 0);
}

TEST_CASE("mute, solo, routes and the fader bottom all silence a strip") {
    Desk d;
    d.set(ParamKind::RouteOn, 5, 0, 1);
    d.set(ParamKind::RouteOn, 6, 1, 1);
    d.apply();
    CHECK(d.level(0) == 1.0f);
    CHECK(d.level(1) == 1.0f);

    d.set(ParamKind::StripSolo, 5, -1, 1);
    d.apply();
    CHECK(d.level(0) == 1.0f);
    CHECK(d.level(1) == 0.0f);

    d.set(ParamKind::StripMute, 5, -1, 1);
    d.apply();
    CHECK(d.level(0) == 0.0f);

    d.set(ParamKind::StripSolo, 5, -1, 0);
    d.set(ParamKind::StripMute, 5, -1, 0);
    d.set(ParamKind::StripGain, 6, -1, -60);
    d.apply();
    CHECK(d.level(0) == 1.0f);
    CHECK(d.level(1) == 0.0f);

    d.set(ParamKind::BusMute, -1, 0, 1);
    d.apply();
    CHECK(d.level(0) == 0.0f);
}

TEST_CASE("the largest buffer PipeWire may use works") {
    Desk d;
    d.set(ParamKind::RouteOn, 5, 0, 1);
    d.apply();
    d.engine.process(d.in, d.out, 8192, 48000);
    CHECK(d.outData[outputPort(0, 0)][8191] == 1.0f);
}

TEST_CASE("changes made during playback arrive, and the last one wins") {
    Desk d;
    d.set(ParamKind::RouteOn, 5, 0, 1);
    d.apply();
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        while (!stop) d.engine.process(d.in, d.out, 256, 48000);
    });
    for (int i = 0; i <= 20000; ++i) {
        d.set(ParamKind::StripGain, 5, -1, i % 2 ? -20.0 : -30.0);
        for (int b = 0; b < kBuses; ++b) d.set(ParamKind::RouteGain, 5, b, (i % 50) - 50);
        d.engine.setValues(d.values);
        d.engine.flush();
    }
    while (!d.engine.flush()) std::this_thread::yield();
    stop = true;
    audio.join();
    const float expected = dbToGain(-30) * dbToGain(-50);
    CHECK(d.level(0) == expected);
}
