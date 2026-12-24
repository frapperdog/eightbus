// Offline render tests for noise removal, pitch, reverb, echo, sends and returns.
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "dsp/denormals.hpp"
#include "engine/engine.hpp"

using namespace eightbus;

namespace {
constexpr double kPi = std::numbers::pi;
using Signal = std::vector<float>;

double db(double gain) { return 20 * std::log10(gain); }

Signal noise(double level, int n, unsigned seed = 1) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> any(-1, 1);
    Signal s(static_cast<std::size_t>(n));
    for (float& x : s) x = any(random) * static_cast<float>(level);
    return s;
}
double rms(const Signal& s, int from, int to) {
    double sum = 0;
    for (int i = from; i < to; ++i) sum += double(s[i]) * s[i];
    return std::sqrt(sum / (to - from));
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
        float* audio[2]{};
        for (std::size_t c = 0; c < channels.size(); ++c) audio[c] = channels[c]->data() + at;
        processor.process(audio, static_cast<int>(channels.size()), std::min(block, n - at));
    }
}

// Strength of one frequency, with a Hann window.
double tone(const Signal& s, int from, int n, double freq, double rate) {
    std::complex<double> sum = 0;
    for (int i = 0; i < n; ++i) sum += s[from + i] * (0.5 - 0.5 * std::cos(2 * kPi * i / n)) * std::polar(1.0, -2 * kPi * freq * i / rate);
    return std::abs(sum) * 4 / n;
}
// The strongest frequency near a guess.
double strongest(const Signal& s, int from, int n, double low, double high, double rate) {
    double best = 0, at = low;
    for (double f = low; f <= high; f += 0.1)
        if (const double t = tone(s, from, n, f, rate); t > best) best = t, at = f;
    return at;
}
// A voice: harmonics shaped by resonances, each falling away as a bell curve.
Signal voice(double pitch, const std::vector<double>& formants, int n, double rate) {
    Signal s(static_cast<std::size_t>(n));
    for (int h = 1; h * pitch < 6000; ++h) {
        double level = 0.002;
        for (const double f : formants) level += 0.06 * std::exp(-std::pow((h * pitch - f) / 150, 2));
        for (int i = 0; i < n; ++i) s[i] += static_cast<float>(level * std::sin(2 * kPi * h * pitch * i / rate));
    }
    return s;
}
// Where the energy of a voice sits between two frequencies.
double centre(const Signal& s, int from, int n, double pitch, double low, double high, double rate) {
    double sum = 0, weighted = 0;
    for (int h = static_cast<int>(std::ceil(low / pitch)); h * pitch < high; ++h) {
        const double power = std::pow(tone(s, from, n, h * pitch, rate), 2);
        sum += power;
        weighted += power * h * pitch;
    }
    return weighted / sum;
}

struct Desk {
    Engine engine;
    std::vector<double> values;
    std::vector<Signal> inData, outData;
    int frames;
    explicit Desk(int n = 48000) : inData(kInputPorts, Signal(static_cast<std::size_t>(n))), outData(kOutputPorts, Signal(static_cast<std::size_t>(n))), frames(n) {
        for (const Param& p : params()) values.push_back(p.def);
    }
    void set(const std::string& key, double value) { values.at(static_cast<std::size_t>(findParam(key).value())) = value; }
    void run(int block = 256) {
        engine.setValues(values);
        REQUIRE(engine.flush());
        for (int at = 0; at < frames; at += block) {
            const float* in[kInputPorts];
            float* out[kOutputPorts];
            for (int i = 0; i < kInputPorts; ++i) in[i] = &inData[i][at];
            for (int i = 0; i < kOutputPorts; ++i) out[i] = &outData[i][at];
            engine.process(in, out, std::min(block, frames - at), 48000);
        }
    }
    Signal& in(int strip, int ch) { return inData[inputPort(strip, ch)]; }
    const Signal& out(int bus, int ch) { return outData[outputPort(bus, ch)]; }
};
}  // namespace

TEST_CASE("the denoiser delays by exactly what it reports") {
    const double rate = GENERATE(48000.0, 44100.0, 96000.0, 192000.0);
    const int stagger = GENERATE(0, 96, 384);
    Denoiser d(stagger);
    d.set(true, 1e-6f, rate, true);  // on, but keeping all of the original
    const int n = static_cast<int>(rate / 2);
    const auto tones = [&](double delay) {
        Signal s(static_cast<std::size_t>(n));
        for (const double f : {200.0, 1310.0, 7000.0, 12000.0})
            for (int i = 0; i < n; ++i) s[i] += static_cast<float>(0.1 * std::sin(2 * kPi * f * (i - delay) / rate));
        return s;
    };
    const Signal expected = tones(d.latency());
    Signal out = tones(0);
    run(d, {&out}, GENERATE(64, 256, 1000));
    INFO("rate " << rate << " stagger " << stagger);
    CHECK(d.latency() / rate * 1000 <= Denoiser::kMilliseconds + (rate == 48000 ? 0 : 2));
    double worst = 0;
    for (int i = static_cast<int>(d.latency() + rate * 0.02); i < n; ++i) worst = std::max(worst, std::fabs(double(out[i]) - expected[i]));
    CHECK(worst < 1e-3);
}

TEST_CASE("the denoiser removes noise and keeps a voice") {
    const double rate = GENERATE(48000.0, 44100.0);
    const int n = static_cast<int>(rate * 4), late = static_cast<int>(rate * 2);
    const Signal hiss = noise(0.02, n);
    double last = 0;
    for (const float amount : {2.0f, 5.0f, 10.0f}) {
        Denoiser d;
        d.set(true, amount, rate, true);
        Signal s = hiss;
        run(d, {&s});
        const double removed = db(rms(hiss, late, n) / rms(s, late, n));
        INFO("amount " << amount << " removes " << removed << " dB");
        CHECK(removed > last + 3);
        if (amount < 10) CHECK(removed == Catch::Approx(amount * 4).margin(1.5));
        else CHECK(removed > 25);
        last = removed;
    }
    // Syllables, with a pitch that moves as in speech.
    Signal speech(static_cast<std::size_t>(n));
    double phase = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i / rate, pitch = 130 + 20 * std::sin(2 * kPi * 3 * t), loud = std::max(0.0, std::sin(2 * kPi * 2.5 * t));
        phase += pitch / rate;
        for (int h = 1; h < 30; ++h) {
            const double f = h * pitch;
            const double level = std::exp(-std::pow((f - 600) / 300, 2)) + 0.6 * std::exp(-std::pow((f - 1200) / 300, 2)) + 0.4 * std::exp(-std::pow((f - 2600) / 400, 2)) + 0.02;
            speech[i] += static_cast<float>(0.08 * loud * level * std::sin(2 * kPi * h * phase));
        }
    }
    Denoiser d;
    d.set(true, 10, rate, true);
    Signal s = speech;
    run(d, {&s});
    CHECK(db(rms(s, late, n) / rms(speech, late, n)) == Catch::Approx(0).margin(1.5));
}

TEST_CASE("a mono microphone and a stereo one are cleaned alike") {
    Denoiser one, two;
    one.set(true, 10, 48000, true);
    two.set(true, 10, 48000, true);
    Signal a = noise(0.05, 96000, 1), b = a;
    for (int i = 48000; i < 96000; ++i) b[i] *= 0.5f;  // equal at first, then not
    Signal alone = b;
    run(one, {&a, &b});
    run(two, {&alone});
    CHECK(std::equal(a.begin(), a.begin() + 48000, b.begin()));
    CHECK(b == alone);
}

TEST_CASE("pitch at zero is the same sound, only later") {
    const double rate = GENERATE(44100.0, 48000.0, 192000.0);
    PitchShifter p;
    p.set({1, 0, 0, 100}, rate, true);
    CHECK(p.latency() / rate * 1000 <= PitchShifter::kMilliseconds + 0.1);
    const int n = static_cast<int>(rate);
    for (const bool sung : {true, false}) {
        const Signal in = sung ? voice(140, {500, 1500}, n, rate) : noise(0.2, n);
        Signal out = in;
        run(p, {&out});
        double worst = 0;
        for (int i = n / 2; i < n; ++i) worst = std::max(worst, std::fabs(double(out[i]) - in[i - p.latency()]));
        INFO("voice " << sung << " rate " << rate);
        CHECK(worst < (sung ? 0.02 : 1e-4));
    }
}

TEST_CASE("pitch moves by the asked interval and the formants stay") {
    const double pitch = GENERATE(95.0, 140.0, 230.0);
    const float shift = GENERATE(-12.0f, -5.0f, 3.0f, 7.0f, 12.0f);
    const double rate = 48000;
    PitchShifter p;
    p.set({1, shift, 0, 100}, rate, true);
    const Signal in = voice(pitch, {700, 2200}, 96000, rate);
    Signal out = in;
    run(p, {&out});
    const double wanted = pitch * std::pow(2, shift / 12);
    const int harmonic = static_cast<int>(std::round(700 / wanted));
    const double found = strongest(out, 38400, 48000, harmonic * wanted * 0.97, harmonic * wanted * 1.03, rate) / harmonic;
    const double cents = 1200 * std::log2(found / wanted);
    INFO("from " << pitch << " to " << wanted << " Hz, found " << found << " (" << cents << " cents)");
    CHECK(std::fabs(cents) < 5);
    const double before = centre(in, 38400, 48000, pitch, 300, 1200, rate), after = centre(out, 38400, 48000, wanted, 300, 1200, rate);
    INFO("formant from " << before << " to " << after << " Hz");
    CHECK(after / before == Catch::Approx(1).margin(0.1));
    CHECK(db(rms(out, 38400, 86400) / rms(in, 38400, 86400)) == Catch::Approx(0).margin(3));
}

TEST_CASE("formants move while the pitch stays") {
    const float shift = GENERATE(-7.0f, -3.0f, 4.0f, 7.0f);
    const double rate = 48000, pitch = 120;
    PitchShifter p;
    p.set({1, 0, shift, 100}, rate, true);
    const Signal in = voice(pitch, {1000}, 96000, rate);
    Signal out = in;
    run(p, {&out});
    const double ratio = std::pow(2, shift / 12);
    const int harmonic = static_cast<int>(std::round(1000 * ratio / pitch));
    CHECK(strongest(out, 38400, 48000, harmonic * pitch * 0.98, harmonic * pitch * 1.02, rate) / harmonic == Catch::Approx(pitch).margin(0.3));
    CHECK(centre(out, 38400, 48000, pitch, 1000 * ratio * 0.6, 1000 * ratio * 1.4, rate) == Catch::Approx(1000 * ratio).epsilon(0.05));
}

TEST_CASE("pitch copes with anything without blowing up") {
    PitchShifter p;
    p.set({1, 0, 0, 100}, 48000, true);
    std::mt19937 random(5);
    Signal s = noise(0.5, 96000);
    for (int i = 0; i < 96000; ++i)
        if (i / 9600 % 3 == 1) s[i] = static_cast<float>(0.5 * std::sin(2 * kPi * (60 + i % 9600 * 0.1) * i / 48000));
        else if (i / 9600 % 3 == 2) s[i] = 0;
    for (int at = 0; at < 96000; at += 480) {
        const auto any = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
        p.set({1, any(-12, 12), any(-12, 12), any(0, 100)}, 48000, false);
        float* audio = &s[at];
        p.process(&audio, 1, 480);
    }
    for (const float x : s) REQUIRE(std::isfinite(x));
    CHECK(peak(s, 0, 96000) < 3);
}

TEST_CASE("reverb dies away in the time asked for") {
    const double rate = GENERATE(44100.0, 48000.0, 96000.0);
    const double decay = GENERATE(0.4, 1.8, 6.0);
    const FlushDenormals flushDenormals;
    Reverb r;
    r.set({0, float(decay), 20000}, rate, true);
    const int n = static_cast<int>(rate * decay * 1.3);
    Signal left(static_cast<std::size_t>(n)), right(static_cast<std::size_t>(n));
    left[0] = 1;
    for (int at = 0; at < n; at += 256) r.process(&left[at], &right[at], std::min(256, n - at));
    // Energy still to come, read between -5 and -35 dB as the ISO 3382 method does.
    std::vector<double> rest(static_cast<std::size_t>(n) + 1);
    for (int i = n - 1; i >= 0; --i) rest[i] = rest[i + 1] + double(left[i]) * left[i] + double(right[i]) * right[i];
    int first = 0, last = 0;
    while (rest[first] > rest[0] * std::pow(10, -0.5)) ++first;
    while (rest[last] > rest[0] * std::pow(10, -3.5)) ++last;
    CHECK(2 * (last - first) / rate == Catch::Approx(decay).epsilon(0.1));
    // One side in gives both sides out, and they differ.
    double both = 0, a = 0, b = 0;
    for (int i = 0; i < n; ++i) both += double(left[i]) * right[i], a += double(left[i]) * left[i], b += double(right[i]) * right[i];
    // A short room keeps more on the side the sound came from.
    CHECK(db(std::sqrt(a / b)) == Catch::Approx(decay < 1 ? 6 : 1.5).margin(decay < 1 ? 5 : 2.5));
    CHECK(std::fabs(both) / std::sqrt(a * b) < 0.3);
}

TEST_CASE("reverb pre-delay, damping, loudness and sleep") {
    const auto render = [](Setting s, Signal in) {
        Reverb r;
        r.set(s, 48000, true);
        Signal right = in;
        for (std::size_t at = 0; at < in.size(); at += 256) r.process(&in[at], &right[at], static_cast<int>(std::min<std::size_t>(256, in.size() - at)));
        return in;
    };
    Signal click(96000);
    click[0] = 1;
    const auto start = [](const Signal& s) { return std::find_if(s.begin(), s.end(), [](float x) { return x != 0; }) - s.begin(); };
    CHECK(start(render({250, 1, 20000}, click)) - start(render({0, 1, 20000}, click)) == 12000);

    const Signal dark = render({0, 2, 2000}, click), bright = render({0, 2, 20000}, click);
    const auto high = [](const Signal& s) { return tone(s, 24000, 24000, 8000, 48000) / tone(s, 24000, 24000, 300, 48000); };
    CHECK(high(dark) < high(bright) * 0.1);

    for (const float decay : {0.2f, 2.0f, 10.0f}) {
        const Signal in = noise(0.2, 48000 * 12);
        const Signal out = render({0, decay, 20000}, in);
        INFO("decay " << decay);
        CHECK(db(rms(out, 48000 * 9, 48000 * 12) / rms(in, 48000 * 9, 48000 * 12)) == Catch::Approx(0).margin(1.5));
    }

    Reverb r;
    r.set({20, 0.2f, 6000}, 48000, true);
    CHECK_FALSE(r.active());
    Signal left = click, right = click;
    r.process(left.data(), right.data(), 256);
    CHECK(r.active());
    for (int at = 256; at < 96000; at += 256) r.process(&left[at], &right[at], 256);
    CHECK_FALSE(r.active());
}

TEST_CASE("echoes land on time and fade as asked") {
    const double rate = GENERATE(48000.0, 192000.0);
    Echo e;
    e.set({250, 400, 50, 20000, 20}, rate, true);
    const int n = static_cast<int>(rate * 1.5), l = static_cast<int>(rate * 0.25), r = static_cast<int>(rate * 0.4);
    Signal left(static_cast<std::size_t>(n)), right(static_cast<std::size_t>(n));
    left[0] = right[0] = 1;
    for (int at = 0; at < n; at += 250) e.process(&left[at], &right[at], std::min(250, n - at));
    for (int i = 0; i < n; ++i) {
        const bool onLeft = i > 0 && i % l == 0, onRight = i > 0 && i % r == 0;
        REQUIRE(left[i] == Catch::Approx(onLeft ? std::pow(0.5, i / l - 1) : 0).margin(1e-7));
        REQUIRE(right[i] == Catch::Approx(onRight ? std::pow(0.5, i / r - 1) : 0).margin(1e-7));
    }
}

TEST_CASE("echo filters shape every repeat") {
    Echo e;
    e.set({100, 100, 50, 2000, 200}, 48000, true);
    Signal left(48000), right(48000);
    left[0] = 1;
    for (int at = 0; at < 48000; at += 256) e.process(&left[at], &right[at], std::min(256, 48000 - at));
    CHECK(peak(right, 0, 48000) == 0);
    const auto level = [&](int repeat, double f) {
        std::complex<double> sum = 0;
        for (int i = 0; i < 4800; ++i) sum += double(left[repeat * 4800 + i]) * std::polar(1.0, -2 * kPi * f * i / 48000);
        return db(std::abs(sum));
    };
    CHECK(level(1, 2000) == Catch::Approx(-3).margin(0.6));
    CHECK(level(1, 200) == Catch::Approx(-3).margin(0.6));
    CHECK(level(1, 640) == Catch::Approx(-0.8).margin(0.4));
    CHECK(level(2, 2000) == Catch::Approx(2 * level(1, 2000) - 6.02).margin(0.5));
}

TEST_CASE("sends and returns set the level, before or after the fader") {
    Desk d;
    d.set("delay.time.left", 100);
    d.set("delay.time.right", 100);
    d.set("delay.feedback", 0);
    d.set("delay.lowpass", 20000);
    d.set("delay.highpass", 20);
    d.set("strip.in2.gain", -20);
    d.set("bus.B2.return.delay", 10);
    d.in(1, 0).assign(48000, 0.5f);
    const auto level = [&](int bus = 6) {
        d.run();
        return d.out(bus, 0)[47999] / 0.5;
    };
    CHECK(level() == 0);
    d.set("strip.in2.send.delay", 10);
    CHECK(db(level()) == Catch::Approx(-20).margin(0.01));
    CHECK(d.out(6, 1)[47999] == 0);
    CHECK(d.out(5, 0)[47999] == 0);  // no return there, and the strip itself is not routed
    d.set("strip.in2.send.delay.post", 0);
    CHECK(db(level()) == Catch::Approx(0).margin(0.01));
    d.set("strip.in2.send.delay", 5);
    CHECK(db(level()) == Catch::Approx(-20).margin(0.01));
    d.set("bus.B2.return.delay", 7.5);
    CHECK(db(level()) == Catch::Approx(-30).margin(0.01));
    // Muted, or silenced by another strip's solo, also before the fader.
    d.set("strip.in2.mute", 1);
    CHECK(level() == 0);
    d.set("strip.in2.mute", 0);
    CHECK(level() > 0);
    d.set("strip.in3.solo", 1);
    CHECK(level() == 0);

    Desk v;
    v.values = d.values;
    v.set("strip.in3.solo", 0);
    v.set("strip.in2.send.delay", 0);
    v.set("strip.v1.send.delay", 10);
    v.set("bus.B2.return.delay", 10);
    for (int ch = 0; ch < 8; ++ch) v.in(5, ch).assign(48000, 0.01f * static_cast<float>(1 << ch));
    v.run();
    CHECK(v.out(6, 0)[47999] == Catch::Approx(0.01 * (1 + 0.70795 * (4 + 16 + 64))));
    CHECK(v.out(6, 1)[47999] == Catch::Approx(0.01 * (2 + 0.70795 * (4 + 32 + 128))));
}

TEST_CASE("effects that are off change nothing, before and after use") {
    Desk d(96000);
    for (int c = 0; c < 2; ++c) d.in(0, c) = noise(0.2, 96000, static_cast<unsigned>(c + 1));
    d.set("strip.in1.route.A1.on", 1);
    d.set("strip.in1.pitch.shift", 5);
    d.set("bus.A1.limiter.on", 0);
    d.set("reverb.decay", 0.3);
    d.run();
    CHECK(d.out(0, 0) == d.in(0, 0));
    const std::vector<std::pair<const char*, double>> on{{"strip.in1.denoise.on", 1}, {"strip.in1.pitch.on", 1}, {"strip.in1.send.reverb", 10},
                                                         {"strip.in1.send.delay", 10}, {"bus.A1.return.reverb", 10}, {"bus.A1.return.delay", 10}};
    for (const auto& [key, value] : on) d.set(key, value);
    d.run();
    CHECK(d.out(0, 0) != d.in(0, 0));
    for (const auto& [key, value] : on) d.set(key, 0);
    d.run();
    CHECK(std::equal(d.out(0, 0).begin() + 1000, d.out(0, 0).end(), d.in(0, 0).begin() + 1000));
    d.set("strip.in1.denoise.on", 1);
    d.set("strip.in1.denoise.amount", 0);  // the bottom of the slider is a bypass
    d.run();
    CHECK(d.out(0, 0) == d.in(0, 0));
}

TEST_CASE("switching effects on and off does not click or drop out") {
    Desk d(96000);
    for (int i = 0; i < 96000; ++i) d.in(0, 0)[i] = d.in(0, 1)[i] = static_cast<float>(0.5 * std::sin(2 * kPi * 150 * i / 48000));
    d.set("strip.in1.route.B1.on", 1);
    d.set("strip.in1.denoise.amount", 0.5);
    d.run();
    const char* key = GENERATE("strip.in1.denoise.on", "strip.in1.pitch.on");
    for (const double value : {1.0, 0.0, 1.0}) {
        d.set(key, value);
        d.run();
        const Signal& out = d.out(5, 0);
        float largest = 0;
        for (int i = 1; i < 48000; ++i) largest = std::max(largest, std::fabs(out[i] - out[i - 1]));
        INFO(key << " " << value);
        CHECK(largest < 0.5 * 2 * kPi * 150 / 48000 + 1.0 / 960 + 2e-3);  // slope of the tone plus the fade
        CHECK(peak(out, 24000, 48000) > 0.4f);
    }
}
