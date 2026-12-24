#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>

#include "dsp/mixer.hpp"

using namespace eightbus;

namespace {
struct Rig {
    static constexpr int kFrames = 1024;
    std::vector<std::vector<float>> inData{kInputPorts, std::vector<float>(kFrames)};
    std::vector<std::vector<float>> outData{kOutputPorts, std::vector<float>(kFrames, 9.0f)};
    const float* in[kInputPorts]{};
    float* out[kOutputPorts]{};
    Mixer mixer;
    Rig() {
        for (int i = 0; i < kInputPorts; ++i) in[i] = inData[i].data();
        for (int i = 0; i < kOutputPorts; ++i) out[i] = outData[i].data();
        mixer.setRate(48000);
        for (int b = 0; b < kBuses; ++b) mixer.snapGain(busSlot(b), 1);
        for (int s = 0; s < kStrips; ++s) mixer.snapGain(stripSlot(s), 1);
    }
    void run(int frames = kFrames) { mixer.process(in, out, frames); }
};
}  // namespace

TEST_CASE("each strip reaches only its routed bus, bit for bit") {
    for (int s = 0; s < kStrips; ++s) {
        for (int b = 0; b < kBuses; ++b) {
            Rig rig;
            for (int i = 0; i < kInputPorts; ++i)
                for (int f = 0; f < Rig::kFrames; ++f) rig.inData[i][f] = std::sin(0.01f * static_cast<float>((i + 1) * f));
            rig.mixer.snapGain(routeSlot(s, b), 1);
            rig.run();
            for (int ob = 0; ob < kBuses; ++ob)
                for (int c = 0; c < kBusChannels; ++c) {
                    const bool routed = ob == b && c < stripChannels(s);
                    const auto expected = routed ? rig.inData[inputPort(s, c)] : std::vector<float>(Rig::kFrames, 0.0f);
                    REQUIRE(rig.outData[outputPort(ob, c)] == expected);
                }
        }
    }
}

TEST_CASE("strip, route and bus gains multiply, and strips add up") {
    Rig rig;
    std::fill(rig.inData[inputPort(5, 0)].begin(), rig.inData[inputPort(5, 0)].end(), 1.0f);
    std::fill(rig.inData[inputPort(0, 0)].begin(), rig.inData[inputPort(0, 0)].end(), 0.25f);
    rig.mixer.snapGain(stripSlot(5), 0.5f);
    rig.mixer.snapGain(routeSlot(5, 2), 0.5f);
    rig.mixer.snapGain(routeSlot(0, 2), 1.0f);
    rig.mixer.snapGain(busSlot(2), 2.0f);
    rig.run();
    CHECK(rig.outData[outputPort(2, 0)][500] == Catch::Approx(1.0f));
}

TEST_CASE("gain changes ramp over 10 ms, land exactly, and never jump") {
    Rig rig;
    std::fill(rig.inData[inputPort(5, 0)].begin(), rig.inData[inputPort(5, 0)].end(), 1.0f);
    rig.mixer.snapGain(routeSlot(5, 0), 1);
    rig.run();
    rig.mixer.setGain(stripSlot(5), 0);
    rig.run();
    const auto& out = rig.outData[outputPort(0, 0)];
    float previous = 1.0f, largest = 0;
    for (float v : out) {
        largest = std::max(largest, std::abs(v - previous));
        previous = v;
    }
    CHECK(largest < 1.0f / 470);
    CHECK(out[478] > 0.0f);
    CHECK(out[480] == 0.0f);
}

TEST_CASE("the result does not depend on the buffer size") {
    Rig whole, split;
    for (int f = 0; f < Rig::kFrames; ++f) whole.inData[10][f] = split.inData[10][f] = std::sin(0.05f * static_cast<float>(f));
    for (Rig* rig : {&whole, &split}) rig->mixer.setGain(routeSlot(5, 0), 0.7f);
    whole.run();
    std::vector<float> joined;
    for (int offset = 0; offset < Rig::kFrames; offset += 64) {
        const float* in[kInputPorts];
        for (int i = 0; i < kInputPorts; ++i) in[i] = split.in[i] + offset;
        split.mixer.process(in, split.out, 64);
        const float* chunk = split.out[outputPort(0, 0)];
        joined.insert(joined.end(), chunk, chunk + 64);
    }
    CHECK(joined == whole.outData[outputPort(0, 0)]);
}

TEST_CASE("missing buffers are silence, not a crash") {
    Rig rig;
    rig.mixer.snapGain(routeSlot(5, 0), 1);
    rig.in[inputPort(5, 0)] = nullptr;
    rig.out[outputPort(0, 1)] = nullptr;
    rig.run();
    CHECK(rig.outData[outputPort(0, 0)][0] == 0.0f);
    CHECK(rig.outData[outputPort(0, 1)][0] == 9.0f);
}

TEST_CASE("meters hold the highest peak until read, before and after the fader") {
    Rig rig;
    rig.inData[inputPort(5, 0)][300] = -0.8f;
    rig.mixer.snapGain(stripSlot(5), 0.5f);
    rig.mixer.snapGain(routeSlot(5, 1), 1);
    rig.run();
    std::fill(rig.inData[inputPort(5, 0)].begin(), rig.inData[inputPort(5, 0)].end(), 0.1f);
    rig.run();
    Meters& m = rig.mixer.meters();
    CHECK(Meters::take(m.before[inputPort(5, 0)]) == 0.8f);
    CHECK(Meters::take(m.after[inputPort(5, 0)]) == 0.4f);
    CHECK(Meters::take(m.bus[outputPort(1, 0)]) == 0.4f);
    CHECK(Meters::take(m.bus[outputPort(0, 0)]) == 0.0f);
    CHECK(Meters::take(m.before[inputPort(5, 0)]) == 0.0f);
}
