// Offline render tests: known signals in, numbers out.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <random>
#include <vector>

#include "dsp/denormals.hpp"
#include "engine/engine.hpp"

using namespace eightbus;

namespace {
constexpr double kRate = 48000;
constexpr double kPi = std::numbers::pi;
using Signal = std::vector<float>;

double db(double gain) { return 20 * std::log10(gain); }
float gain(double decibels) { return static_cast<float>(std::pow(10.0, decibels / 20)); }

Signal sine(double freq, double level, int n, double rate = kRate) {
    Signal s(n);
    for (int i = 0; i < n; ++i) s[i] = static_cast<float>(level * std::sin(2 * kPi * freq * i / rate));
    return s;
}
Signal noise(double level, int n, unsigned seed = 1) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> any(-1, 1);
    Signal s(n);
    for (float& x : s) x = any(random) * static_cast<float>(level);
    return s;
}
float peak(const Signal& s, int from, int to) {
    float p = 0;
    for (int i = from; i < to; ++i) p = std::max(p, std::fabs(s[i]));
    return p;
}
template <typename P>
void run(P& processor, std::vector<Signal*> channels, int block = 256) {
    const int n = static_cast<int>(channels[0]->size());
    for (int at = 0; at < n; at += block) {
        float* audio[kBusChannels];
        for (std::size_t c = 0; c < channels.size(); ++c) audio[c] = channels[c]->data() + at;
        processor.process(audio, static_cast<int>(channels.size()), std::min(block, n - at));
    }
}

// Textbook digital filter formulas (R. Bristow-Johnson's cookbook), written separately from the
// code under test, so both would have to be wrong in the same way.
double cookbook(CellType type, double f0, double gainDb, double q, double f, double rate) {
    const double A = std::pow(10, gainDb / 40), w = 2 * kPi * f0 / rate, cs = std::cos(w), al = std::sin(w) / (2 * q), r = 2 * std::sqrt(A) * al;
    double b[3]{}, a[3]{};
    const auto fill = [&](double b0, double b1, double b2, double a0, double a1, double a2) {
        b[0] = b0; b[1] = b1; b[2] = b2; a[0] = a0; a[1] = a1; a[2] = a2;
    };
    switch (type) {
        case CellType::Peak: fill(1 + al * A, -2 * cs, 1 - al * A, 1 + al / A, -2 * cs, 1 - al / A); break;
        case CellType::LowPass: fill((1 - cs) / 2, 1 - cs, (1 - cs) / 2, 1 + al, -2 * cs, 1 - al); break;
        case CellType::HighPass: fill((1 + cs) / 2, -1 - cs, (1 + cs) / 2, 1 + al, -2 * cs, 1 - al); break;
        case CellType::BandPass: fill(al, 0, -al, 1 + al, -2 * cs, 1 - al); break;
        case CellType::Notch: fill(1, -2 * cs, 1, 1 + al, -2 * cs, 1 - al); break;
        case CellType::LowShelf:
            fill(A * ((A + 1) - (A - 1) * cs + r), 2 * A * ((A - 1) - (A + 1) * cs), A * ((A + 1) - (A - 1) * cs - r),
                 (A + 1) + (A - 1) * cs + r, -2 * ((A - 1) + (A + 1) * cs), (A + 1) + (A - 1) * cs - r);
            break;
        case CellType::HighShelf:
            fill(A * ((A + 1) + (A - 1) * cs + r), -2 * A * ((A - 1) + (A + 1) * cs), A * ((A + 1) + (A - 1) * cs - r),
                 (A + 1) - (A - 1) * cs + r, 2 * ((A - 1) - (A + 1) * cs), (A + 1) - (A - 1) * cs - r);
            break;
    }
    const std::complex<double> z = std::polar(1.0, -2 * kPi * f / rate);
    return std::abs((b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z));
}

// Response measured from an impulse.
double responseAt(const Signal& impulse, double f, double rate) {
    const std::complex<double> step = std::polar(1.0, -2 * kPi * f / rate);
    std::complex<double> sum = 0, turn = 1;
    for (const float x : impulse) {
        sum += double(x) * turn;
        turn *= step;
    }
    return std::abs(sum);
}
}  // namespace

TEST_CASE("every EQ shape matches its calculated curve") {
    const auto type = static_cast<CellType>(GENERATE(0, 1, 2, 3, 4, 5, 6));
    const double rate = GENERATE(44100.0, 48000.0, 96000.0);
    const FlushDenormals flushDenormals;
    double worst = 0;
    for (const double f0 : {20.0, 100.0, 1000.0, 8000.0, 20000.0})
        for (const double g : {-36.0, -6.0, 18.0})
            for (const double q : {0.3, 1.0, 10.0}) {
                EqCell cell;
                cell.set({1, float(type), float(f0), float(g), float(q)}, rate, true);
                Signal impulse(f0 == 20 || (f0 == 100 && q > 1) ? 1 << 19 : 1 << 16);  // narrow low bands ring for seconds
                impulse[0] = 1;
                run(cell, {&impulse});
                for (const double f : {25.0, 63.0, 250.0, 1000.0, 1100.0, 4000.0, 10000.0, 19000.0}) {
                    const double expected = cookbook(type, f0, g, q, f, rate);
                    if (expected <= 1e-3) continue;
                    REQUIRE(EqCell::response({1, float(type), float(f0), float(g), float(q)}, rate, f) == Catch::Approx(db(expected)).margin(0.01));
                    const double error = std::fabs(db(responseAt(impulse, f, rate) / expected));
                    if (error > 0.1) UNSCOPED_INFO("band " << f0 << " Hz " << g << " dB Q " << q << ", at " << f << " Hz: " << error << " dB off");
                    worst = std::max(worst, error);
                }
            }
    INFO("largest error in dB: " << worst);
    CHECK(worst < 0.1);
}

TEST_CASE("moving an EQ band makes no clicks and stays stable") {
    EqCell cell;
    Signal s = sine(200, 0.1, 48000);
    std::mt19937 random(3);
    float largest = 0, last = 0;
    for (int at = 0; at < 48000; at += 240) {
        const float g = std::uniform_real_distribution<float>(-12, 12)(random), f = std::uniform_real_distribution<float>(60, 2000)(random);
        cell.set({float(at % 480 == 0), 0, f, g, 1}, kRate, false);
        float* audio = &s[at];
        cell.process(&audio, 1, 240);
        for (int i = at; i < at + 240; ++i) {
            largest = std::max(largest, std::fabs(s[i] - last));
            last = s[i];
        }
    }
    CHECK(largest < 0.1 * 4 * 2 * kPi * 200 / kRate * 1.5);  // slope of the tone at the largest boost, with some room
}

TEST_CASE("the gate opens, holds and closes when it should") {
    Gate g;
    //        on  thr  damp side att hold rel
    g.set({1, -30, -40, 0, 10, 100, 200}, kRate, true);
    Signal s = sine(1000, gain(-50), 96000);
    const Signal loud = sine(1000, gain(-12), 24000);
    std::copy(loud.begin(), loud.end(), s.begin() + 24000);
    const Signal in = s;
    run(g, {&s});
    CHECK(db(peak(s, 23000, 24000)) == Catch::Approx(-90).margin(0.1));    // closed: 40 dB down
    CHECK(peak(s, 24000 + 300, 24000 + 300 + 48) < gain(-12) * 0.95f);     // opening, 6 of 10 ms
    CHECK(std::equal(s.begin() + 24600, s.begin() + 48000, in.begin() + 24600));  // open: untouched
    CHECK(std::equal(s.begin() + 48000, s.begin() + 48000 + 4800, in.begin() + 48000));  // hold
    CHECK(peak(s, 48000 + 4800 + 9600 / 2, 48000 + 4800 + 9600) > gain(-90) * 1.5f);     // still closing
    CHECK(db(peak(s, 48000 + 4800 + 9600 + 2400, 96000)) == Catch::Approx(-90).margin(0.1));
}

TEST_CASE("the gate's side chain listens only around its frequency") {
    for (const double f : {60.0, 1000.0, 12000.0}) {
        Gate g;
        g.set({1, -30, -60, 1000, 1, 0, 50}, kRate, true);
        Signal s = sine(f, gain(-20), 48000);
        run(g, {&s});
        CHECK((peak(s, 40000, 48000) > gain(-21)) == (f == 1000));
    }
}

TEST_CASE("the compressor follows its curve") {
    const float ratio = GENERATE(1.0f, 2.0f, 4.0f, 8.0f);
    const float knee = GENERATE(0.0f, 0.5f, 1.0f);
    for (const double level : {-40.0, -24.0, -20.0, -15.0, -6.0, 0.0}) {
        Compressor c;
        c.set({1, 0, 0, ratio, -20, 5, 500, knee, 0}, kRate, true);
        Signal s = sine(1000, gain(level), 96000);
        run(c, {&s});
        const double over = level + 20, width = knee * 20;
        double expected = level;
        if (over >= width / 2) expected = -20 + over / ratio;
        else if (over > -width / 2) expected += (1 / ratio - 1) * std::pow(over + width / 2, 2) / (2 * width);
        INFO("level " << level << " ratio " << ratio << " knee " << knee);
        CHECK(db(peak(s, 90000, 96000)) == Catch::Approx(expected).margin(0.2));
    }
}

TEST_CASE("compressor timing, gains, make-up and stereo link") {
    Compressor c;
    c.set({1, 0, 0, 8, -40, 50, 200, 0, 0}, kRate, true);
    Signal left(96000, gain(-10)), right(96000, gain(-30));
    std::fill(left.begin() + 48000, left.end(), 0.0f);
    std::fill(right.begin() + 48000, right.end(), gain(-60));
    run(c, {&left, &right});
    const double full = 30 * (1 - 1 / 8.0);
    CHECK(-10 - db(left[2400]) == Catch::Approx(full * (1 - std::exp(-1))).margin(0.1));  // 63 % after the attack time
    CHECK(-30 - db(right[47000]) == Catch::Approx(full).margin(0.05));                     // the quiet side moves with the loud one
    CHECK(-60 - db(right[48000 + 9600]) == Catch::Approx(full * std::exp(-1)).margin(0.1));
    CHECK(-60 - db(right[95999]) == Catch::Approx(full * std::exp(-5)).margin(0.02));

    Compressor made;
    made.set({1, 6, -3, 4, -20, 0, 100, 0, 1}, kRate, true);
    Signal quiet(4800, gain(-40));
    run(made, {&quiet});
    CHECK(db(quiet[4799]) == Catch::Approx(-40 + 6 - 3 + 7.5).margin(0.01));
}

TEST_CASE("nothing passes a limiter's ceiling") {
    const float ceiling = GENERATE(-40.0f, -20.0f, -3.0f, 0.0f);
    Limiter l;
    l.set(true, ceiling, kRate, true);
    Signal a = noise(8, 48000), b = sine(50, 2, 48000);
    a[1000] = 1e30f;
    a[2000] = std::numeric_limits<float>::infinity();
    run(l, {&a, &b}, 77);
    CHECK(peak(a, 0, 48000) <= gain(ceiling));
    CHECK(peak(b, 0, 48000) <= gain(ceiling));
    for (const float x : a) REQUIRE(std::isfinite(x));
}

TEST_CASE("a limiter leaves quieter audio untouched and recovers") {
    Limiter l;
    l.set(true, -6, kRate, true);
    Signal s = noise(gain(-6.1), 96000);
    s[100] = 1;
    const Signal in = s;
    run(l, {&s});
    CHECK(std::equal(s.begin(), s.begin() + 100, in.begin()));
    CHECK(std::fabs(s[101]) < std::fabs(in[101]));
    CHECK(std::equal(s.begin() + 72000, s.end(), in.begin() + 72000));
}

TEST_CASE("a delay is exact to the sample, and changing it does not click") {
    const double rate = GENERATE(48000.0, 192000.0);
    std::vector<float> memory(Delay::kCapacity);
    Delay d;
    d.useMemory(memory.data());
    d.set(500, rate, true);
    const Signal in = noise(0.5, 300000);
    Signal out = in;
    for (int at = 0; at < 300000; at += 250) d.process(&out[at], 250);
    const int samples = static_cast<int>(rate / 2);
    CHECK(peak(out, 0, samples) == 0);
    CHECK(std::equal(out.begin() + samples, out.end(), in.begin()));

    Signal tone = sine(100, 0.5, 96000, rate);
    d.set(0, rate, true);
    float largest = 0, last = 0;
    for (int at = 0; at < 96000; at += 256) {
        d.set(static_cast<float>(at / 256 % 7 * 3), rate, false);
        const int n = std::min(256, 96000 - at);
        if (d.active()) d.process(&tone[at], n);
        for (int i = at; i < at + n; ++i) {
            largest = std::max(largest, std::fabs(tone[i] - last));
            last = tone[i];
        }
    }
    CHECK(largest < 0.5 * 2 * kPi * 100 / rate + 1.0 / (rate * 0.02) + 1e-4);  // slope of the tone plus the fade
}

namespace {
struct Console {
    Engine engine;
    std::vector<double> values;
    std::vector<Signal> inData{kInputPorts, Signal(48000)}, outData{kOutputPorts, Signal(48000)};
    Console() {
        for (const Param& p : params()) values.push_back(p.def);
        for (int i = 0; i < kInputPorts; ++i) inData[i] = noise(0.2, 48000, static_cast<unsigned>(i + 1));
    }
    void set(const std::string& key, double value) { values.at(static_cast<std::size_t>(findParam(key).value())) = value; }
    void run(int from = 0, int to = 48000, int block = 256) {
        engine.setValues(values);
        REQUIRE(engine.flush());
        for (int at = from; at < to; at += block) {
            const float* in[kInputPorts];
            float* out[kOutputPorts];
            for (int i = 0; i < kInputPorts; ++i) in[i] = &inData[i][at];
            for (int i = 0; i < kOutputPorts; ++i) out[i] = &outData[i][at];
            engine.process(in, out, std::min(block, to - at), kRate);
        }
    }
    const Signal& out(int bus, int ch) { return outData[outputPort(bus, ch)]; }
    const Signal& in(int strip, int ch) { return inData[inputPort(strip, ch)]; }
};
}  // namespace

TEST_CASE("processors that are off change nothing, before and after use") {
    Console c;
    for (int s : {0, 5}) c.set("strip." + std::string(kStripNames[s]) + ".route." + (s ? "B1" : "A1") + ".on", 1);
    // Settings that would be heard if a switch did not work.
    c.set("strip.in1.gate.threshold", -10);
    c.set("strip.in1.comp.threshold", -40);
    c.set("strip.in1.comp.in", 12);
    c.set("strip.in1.eq.3.gain", 18);
    c.set("bus.A1.eq.FL.2.gain", -20);
    c.set("bus.B1.limiter.ceiling", -20);
    c.run();
    CHECK(c.out(0, 0) == c.in(0, 0));
    CHECK(c.out(5, 3) == c.in(5, 3));

    const std::vector<std::string> switches{"strip.in1.gate.on", "strip.in1.comp.on", "strip.in1.eq.on", "strip.in1.mono", "bus.A1.eq.on", "bus.A1.mono"};
    for (const auto& key : switches) c.set(key, 1);
    c.set("strip.in1.pan.x", 0.5);
    c.set("strip.in1.limiter.ceiling", -30);
    c.set("bus.A1.mode", 1);
    c.set("bus.A1.trim.FL", 3);
    c.set("bus.A1.delay.FL", 10);
    c.set("strip.v1.eq3.low", 6);
    c.set("strip.v1.pan.y", -1);
    c.run();
    CHECK(c.out(0, 0) != c.in(0, 0));
    CHECK(c.out(5, 3) != c.in(5, 3));

    for (const auto& key : switches) c.set(key, 0);
    for (const char* key : {"strip.in1.pan.x", "bus.A1.mode", "bus.A1.trim.FL", "bus.A1.delay.FL", "strip.v1.eq3.low", "strip.v1.pan.y"}) c.set(key, 0);
    c.set("strip.in1.limiter.ceiling", 12);
    c.run();
    // The strip limiter needs the longest to let go completely.
    CHECK(std::equal(c.out(5, 3).begin() + 1000, c.out(5, 3).end(), c.in(5, 3).begin() + 1000));
    c.run();
    CHECK(c.out(0, 0) == c.in(0, 0));
    CHECK(c.out(0, 1) == c.in(0, 1));
    CHECK(c.out(5, 3) == c.in(5, 3));
}

TEST_CASE("pan, mono and fold-down do what the spec says") {
    Console c;
    for (int ch = 0; ch < 8; ++ch) c.inData[inputPort(5, ch)].assign(48000, 0.01f * static_cast<float>(1 << ch));
    c.set("strip.v1.route.B1.on", 1);
    const auto level = [&](int ch) {
        c.run();
        return c.out(5, ch)[47999] / 0.01f;
    };
    c.set("strip.v1.pan.x", 1);
    CHECK(level(0) == 0);
    CHECK(level(1) == Catch::Approx(2));
    CHECK(level(2) == Catch::Approx(4));
    CHECK(level(4) == 0);
    c.set("strip.v1.pan.x", -0.5);
    CHECK(level(0) == Catch::Approx(1));
    CHECK(level(1) == Catch::Approx(1));
    c.set("strip.v1.pan.x", 0);
    c.set("strip.v1.pan.y", 1);
    CHECK(level(0) == Catch::Approx(1));
    CHECK(level(3) == Catch::Approx(8));
    CHECK(level(4) == 0);
    CHECK(level(7) == 0);
    c.set("strip.v1.pan.y", 0);
    c.set("strip.v1.mono", 1);
    CHECK(level(0) == Catch::Approx(1.5));
    CHECK(level(1) == Catch::Approx(1.5));
    CHECK(level(5) == Catch::Approx(24));
    c.set("strip.v1.mono", 0);
    c.set("bus.B1.mode", 1);
    CHECK(level(0) == Catch::Approx(1 + 0.70795 * (4 + 16 + 64)));
    CHECK(level(1) == Catch::Approx(2 + 0.70795 * (4 + 32 + 128)));
    CHECK(level(2) == 0);
    c.set("bus.B1.mode", 2);
    CHECK(level(0) == Catch::Approx(1 + 4 + 0.50119 * (16 + 64)));
    c.set("bus.B1.mono", 1);
    CHECK(level(0) == Catch::Approx((5 + 0.50119 * 80 + 6 + 0.50119 * 160) / 2));
}

TEST_CASE("fold-down reaches a stereo device that has no other channels") {
    Console c;
    c.inData[inputPort(5, 2)].assign(48000, 0.1f);
    c.set("strip.v1.route.A1.on", 1);
    c.set("bus.A1.mode", 2);
    c.engine.setValues(c.values);
    c.engine.flush();
    const float* in[kInputPorts]{};
    float* out[kOutputPorts]{};
    in[inputPort(5, 2)] = c.inData[inputPort(5, 2)].data();
    out[0] = c.outData[0].data();
    out[1] = c.outData[1].data();
    c.engine.process(in, out, 1024, kRate);
    CHECK(c.outData[0][1023] == Catch::Approx(0.1));
}

TEST_CASE("by default a bus folds only what its device cannot play") {
    Console c;
    for (int ch = 0; ch < 8; ++ch) c.inData[inputPort(5, ch)].assign(48000, 0.001f * static_cast<float>(1 << ch));
    c.set("strip.v1.route.A1.on", 1);
    c.set("bus.A1.limiter.on", 0);
    const float k = 0.70795f;
    const auto levels = [&](unsigned device) {
        c.engine.setDeviceChannels(0, device);
        c.run();
        std::vector<float> found;
        for (int ch = 0; ch < 8; ++ch) found.push_back(c.out(0, ch)[47999] / 0.001f);
        return found;
    };
    const auto same = [](const std::vector<float>& a, const std::vector<float>& b) {
        for (std::size_t i = 0; i < a.size(); ++i)
            if (std::fabs(a[i] - b[i]) > 0.01f) return false;
        return true;
    };
    const std::vector<float> untouched{1, 2, 4, 8, 16, 32, 64, 128};
    CHECK(same(levels(0), untouched));     // no device
    CHECK(same(levels(0xff), untouched));  // 7.1
    CHECK(same(levels(0x03), {1 + k * (4 + 16 + 64), 2 + k * (4 + 32 + 128), 0, 0, 0, 0, 0, 0}));  // stereo
    CHECK(same(levels(0x33), {1 + k * 4, 2 + k * 4, 0, 0, 16 + k * 64, 32 + k * 128, 0, 0}));      // four speakers
    CHECK(same(levels(0x3f), {1, 2, 4, 8, 16 + k * 64, 32 + k * 128, 0, 0}));                      // 5.1, rear
    CHECK(same(levels(0xcf), {1, 2, 4, 8, 0, 0, 64 + k * 16, 128 + k * 32}));                      // 5.1, side
    // The other modes do not look at the device.
    c.set("bus.A1.mode", 0);
    CHECK(same(levels(0x03), untouched));
    c.set("bus.A1.mode", 1);
    CHECK(same(levels(0xff), {1 + k * (4 + 16 + 64), 2 + k * (4 + 32 + 128), 0, 0, 0, 0, 0, 0}));
}

TEST_CASE("a stereo app on a stereo device is not changed by the default fold-down") {
    Console c;
    for (int ch = 2; ch < 8; ++ch) c.inData[inputPort(5, ch)].assign(48000, 0.0f);
    c.set("strip.v1.route.A1.on", 1);
    c.engine.setDeviceChannels(0, 3);
    c.run();
    CHECK(c.out(0, 0) == c.in(5, 0));
    CHECK(c.out(0, 1) == c.in(5, 1));
}

TEST_CASE("a hardware bus stays at or below 0 dBFS as delivered") {
    Console c;
    for (int i = 0; i < kInputPorts; ++i) c.inData[i] = noise(1, 48000, static_cast<unsigned>(i));
    for (const auto name : kStripNames) c.set("strip." + std::string(name) + ".route.A2.on", 1);
    c.set("bus.A2.gain", 12);
    c.run();
    for (int ch = 0; ch < 8; ++ch) CHECK(peak(c.out(1, ch), 0, 48000) <= 1.0f);
}

TEST_CASE("bad numbers from an app do not break a strip for good") {
    Console c;
    c.set("strip.in1.route.B1.on", 1);
    for (const char* key : {"gate.on", "comp.on", "eq.on"}) c.set(std::string("strip.in1.") + key, 1);
    c.set("strip.in1.eq.1.gain", 6);
    c.set("strip.in1.gate.sidechain", 500);
    c.set("bus.B1.eq.on", 1);
    c.set("bus.B1.eq.FL.1.gain", 6);
    c.inData[0][5000] = std::numeric_limits<float>::quiet_NaN();
    c.inData[0][9000] = std::numeric_limits<float>::infinity();
    c.inData[0][12000] = 3e38f;
    c.run();
    CHECK(peak(c.out(5, 0), 40000, 48000) > 0.01f);
    for (int i = 40000; i < 48000; ++i) REQUIRE(std::isfinite(c.out(5, 0)[i]));
}

TEST_CASE("everything switched on at once") {
    Console c;
    for (std::size_t i = 0; i < params().size(); ++i) {
        const Param& p = params()[i];
        if (p.type == ParamType::Switch && p.kind != ParamKind::StripMute && p.kind != ParamKind::BusMute && p.kind != ParamKind::StripSolo) c.values[i] = 1;
        if ((p.kind == ParamKind::StripEq || p.kind == ParamKind::BusEq || p.kind == ParamKind::FixedEq) && p.field == cell::Gain) c.values[i] = 3;
        if (p.kind == ParamKind::Delay) c.values[i] = 100;
        if (p.kind == ParamKind::Send || p.kind == ParamKind::Return) c.values[i] = 5;
        if (p.kind == ParamKind::Pitch && p.field == pitch::Shift) c.values[i] = 4;
        if (p.kind == ParamKind::StripLimiter || p.kind == ParamKind::Trim) c.values[i] = -1;
    }
    c.run();
    const auto start = std::chrono::steady_clock::now();
    c.run();
    const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    WARN("all processors on: " << used * 100 << " % of real time on one core");
    for (int ch = 0; ch < 8; ++ch) CHECK(peak(c.out(0, ch), 0, 48000) <= 1.0f);
}
