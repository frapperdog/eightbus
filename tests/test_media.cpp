#include <unistd.h>

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <numbers>
#include <thread>

#include "media/network.hpp"
#include "media/recorder.hpp"
#include "media/vban.hpp"

using namespace eightbus;
using namespace std::chrono_literals;

namespace {

struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("eightbus-media-" + std::to_string(getpid()));
    Folder() { std::filesystem::create_directories(path); }
    ~Folder() { std::filesystem::remove_all(path); }
    std::string operator/(const char* name) const { return (path / name).string(); }
};

float sine(std::size_t i, double freq, double rate) { return 0.5f * static_cast<float>(std::sin(2 * std::numbers::pi * freq * static_cast<double>(i) / rate)); }

// An engine whose audio thread runs roughly in real time, or faster. Every input carries `input`.
struct Running {
    Engine engine;
    std::vector<double> values;
    std::vector<std::vector<float>> heard{kBuses};  // front left of each bus
    std::atomic<bool> stop{false};
    std::thread thread;
    Running(int frames, double rate, double speed, double input = 0, std::size_t keep = 1 << 22) {
        for (const Param& p : params()) values.push_back(p.def);
        for (auto& h : heard) h.reserve(keep);
        values[static_cast<std::size_t>(*findParam("strip.v1.route.A1.on"))] = 1;
        values[static_cast<std::size_t>(*findParam("strip.in1.route.B1.on"))] = 1;
        engine.setValues(values);
        engine.flush();
        thread = std::thread([=, this] {
            std::vector<std::vector<float>> out(kOutputPorts, std::vector<float>(static_cast<std::size_t>(frames)));
            std::vector<float> in(static_cast<std::size_t>(frames));
            const float* from[kInputPorts]{};
            float* to[kOutputPorts];
            for (int i = 0; i < kOutputPorts; ++i) to[i] = out[static_cast<std::size_t>(i)].data();
            from[0] = from[1] = in.data();
            auto next = std::chrono::steady_clock::now();
            std::size_t at = 0;
            while (!stop) {
                for (float& x : in) x = input > 0 ? sine(at++, input, rate) : 0;
                engine.process(from, to, frames, rate);
                for (int b = 0; b < kBuses; ++b)
                    if (heard[static_cast<std::size_t>(b)].size() + static_cast<std::size_t>(frames) < keep)
                        heard[static_cast<std::size_t>(b)].insert(heard[static_cast<std::size_t>(b)].end(), to[outputPort(b, 0)], to[outputPort(b, 0)] + frames);
                next += std::chrono::nanoseconds(static_cast<int64_t>(1e9 * frames / rate / speed));
                std::this_thread::sleep_until(next);
            }
        });
        while (!engine.rate()) std::this_thread::sleep_for(1ms);
    }
    void finish() {
        stop = true;
        if (thread.joinable()) thread.join();
    }
    ~Running() { finish(); }
};

// How far a stretch is from the best fitting sine of this frequency, as a share of its power.
double impurity(const float* x, std::size_t n, double freq, double rate) {
    double s = 0, c = 0, power = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double a = 2 * std::numbers::pi * freq * static_cast<double>(i) / rate;
        s += x[i] * std::sin(a);
        c += x[i] * std::cos(a);
        power += static_cast<double>(x[i]) * x[i];
    }
    return power > 0 ? 1 - (s * s + c * c) * 2 / static_cast<double>(n) / power : 1;
}

template <typename Condition>
bool eventually(Condition condition) {
    for (int i = 0; i < 500; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

}  // namespace

TEST_CASE("sound survives a WAV file in every format") {
    const Folder folder;
    for (const auto format : {SampleFormat::Int16, SampleFormat::Int24, SampleFormat::Float32}) {
        for (const int channels : {1, 3, 8}) {
            const std::string path = folder / "a.wav";
            std::filesystem::remove(path);
            std::vector<float> wave(static_cast<std::size_t>(1001 * channels));
            for (std::size_t i = 0; i < wave.size(); ++i) wave[i] = sine(i, 440, 48000);
            wave[0] = 1.5f;
            wave[1] = -1.5f;
            WavWriter writer;
            REQUIRE(writer.open(path, channels, 48000, format));
            REQUIRE(writer.write(wave.data(), 1001));
            CHECK(writer.close());
            WavReader reader;
            REQUIRE(reader.open(path).empty());
            CHECK((reader.channels() == channels && reader.rate() == 48000 && reader.frames() == 1001));
            std::vector<float> back(wave.size() + 100);
            REQUIRE(reader.read(back.data(), 1100) == 1001);
            const bool whole = format != SampleFormat::Float32;
            const float step = format == SampleFormat::Int16 ? 1 / 32768.0f : whole ? 1 / 8388608.0f : 0;
            CHECK(std::abs(back[0] - (whole ? 1.0f : 1.5f)) <= step);
            CHECK(std::abs(back[1] - (whole ? -1.0f : -1.5f)) <= step);
            float worst = 0;
            for (std::size_t i = 2; i < wave.size(); ++i) worst = std::max(worst, std::abs(back[i] - wave[i]));
            CHECK(worst <= step);
        }
    }
}

TEST_CASE("an existing file is never overwritten, and a cut-off one still plays") {
    const Folder folder;
    const std::string path = folder / "b.wav";
    const std::vector<float> wave(2000, 0.25f);
    {
        WavWriter writer;
        REQUIRE(writer.open(path, 2, 44100, SampleFormat::Int24));
        CHECK_FALSE(WavWriter().open(path, 2, 44100, SampleFormat::Int24));
        writer.write(wave.data(), 1000);
        REQUIRE(writer.update());
        // What a crash would leave behind.
        std::filesystem::copy_file(path, folder / "c.wav");
        REQUIRE(writer.write(wave.data(), 1000));
        CHECK(writer.close());
    }
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1500);
    WavReader reader;
    REQUIRE(reader.open(folder / "c.wav").empty());
    CHECK(reader.frames() == 1000);
    REQUIRE(reader.open(path).empty());
    CHECK(reader.frames() == 1750);
}

TEST_CASE("files that are not usable WAV files are refused") {
    const Folder folder;
    const std::string path = folder / "d.wav";
    WavReader reader;
    CHECK_FALSE(reader.open(path).empty());
    const auto refuse = [&](const std::string& bytes) {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
        return !WavReader().open(path).empty();
    };
    CHECK(refuse(""));
    CHECK(refuse("ID3 not a wave file at all"));
    const std::string riff("RIFF\x24\0\0\0WAVE", 12);
    CHECK(refuse(riff));
    CHECK(refuse(riff + std::string("data\x04\0\0\0abcd", 12)));
    // Zero channels, then a compressed codec.
    CHECK(refuse(riff + std::string("fmt \x10\0\0\0\x01\0\0\0\x80\xbb\0\0\0\0\0\0\0\0\x10\0data\x04\0\0\0abcd", 36)));
    CHECK(refuse(riff + std::string("fmt \x10\0\0\0\x55\0\x02\0\x80\xbb\0\0\0\0\0\0\0\0\x10\0data\x04\0\0\0abcd", 36)));
}

TEST_CASE("a recording holds every sample of its bus") {
    const Folder folder;
    Running mixer(256, 48000, 4, 1000);
    Recorder recorder(mixer.engine);
    const std::string path = folder / "e.wav";
    REQUIRE(recorder.start(path, 5, 2, SampleFormat::Float32).empty());
    CHECK_FALSE(recorder.start(folder / "f.wav", 5, 2, SampleFormat::Float32).empty());
    std::this_thread::sleep_for(1200ms);
    CHECK(recorder.stop().empty());
    CHECK(recorder.lostSeconds() == 0);
    mixer.finish();

    WavReader reader;
    REQUIRE(reader.open(path).empty());
    std::vector<float> back(reader.frames() * 2);
    reader.read(back.data(), reader.frames());
    std::vector<float> left;
    for (std::size_t i = 0; i < back.size(); i += 2) left.push_back(back[i]);
    CHECK(left.size() > 48000 * 3);
    const auto& bus = mixer.heard[5];
    CHECK(std::search(bus.begin(), bus.end(), left.begin(), left.end()) != bus.end());

    CHECK_FALSE(recorder.start(folder / "missing/g.wav", 0, 2, SampleFormat::Int16).empty());
    CHECK_FALSE(recorder.running());
}

TEST_CASE("a file plays into its strip, also at another sample rate and in a loop") {
    const Folder folder;
    for (const int rate : {48000, 44100}) {
        std::vector<float> wave(static_cast<std::size_t>(rate));
        for (std::size_t i = 0; i < wave.size(); ++i) wave[i] = sine(i, 1000, rate);
        const std::string path = folder / (rate == 48000 ? "h.wav" : "i.wav");
        WavWriter writer;
        REQUIRE(writer.open(path, 1, rate, SampleFormat::Float32));
        writer.write(wave.data(), wave.size());
        writer.close();

        Running mixer(256, 48000, 2);
        Player player(mixer.engine);
        REQUIRE(player.start(path, 5, false).empty());
        CHECK(std::abs(player.length() - 1) < 1e-6);
        while (player.running()) std::this_thread::sleep_for(5ms);
        REQUIRE(player.start(path, 5, true).empty());
        std::this_thread::sleep_for(1500ms);
        CHECK(player.running());
        player.stop();
        CHECK_FALSE(player.running());
        mixer.finish();
        const auto& bus = mixer.heard[0];
        const auto start = static_cast<std::size_t>(std::find_if(bus.begin(), bus.end(), [](float x) { return std::fabs(x) > 1e-3f; }) - bus.begin());
        REQUIRE(start + 50000 < bus.size());
        CHECK(impurity(&bus[start + 2000], 44000, 1000, 48000) < 1e-4);
        // The first run ends after one second.
        CHECK(std::fabs(bus[start + 49500]) < 1e-3f);
    }
}

TEST_CASE("VBAN packets follow the published layout") {
    std::vector<uint8_t> bytes;
    vban::header(bytes, "Kitchen", 44100, 2, 100, SampleFormat::Int24, 0x01020304);
    for (int i = 0; i < 200; ++i) putSample(bytes, i % 2 ? -0.5f : 0.25f, SampleFormat::Int24);
    REQUIRE(bytes.size() == 28 + 600);
    CHECK(std::memcmp(bytes.data(), "VBAN", 4) == 0);
    CHECK((bytes[4] == 16 && bytes[5] == 99 && bytes[6] == 1 && bytes[7] == 2));
    CHECK(std::memcmp(&bytes[8], "Kitchen\0\0\0\0\0\0\0\0\0", 16) == 0);
    CHECK((bytes[24] == 4 && bytes[25] == 3 && bytes[26] == 2 && bytes[27] == 1));
    const auto p = vban::parse(bytes.data(), bytes.size());
    REQUIRE(p);
    CHECK((p->name == "Kitchen" && p->rate == 44100 && p->channels == 2 && p->frames == 100 && p->number == 0x01020304));
    CHECK((vban::sampleAt(*p, 99, 0) == 0.25f && vban::sampleAt(*p, 99, 1) == -0.5f));

    CHECK_FALSE(vban::parse(bytes.data(), bytes.size() - 1));
    CHECK_FALSE(vban::parse(bytes.data(), 28));
    bytes[4] = 0x20 | 16;  // the serial sub-protocol
    CHECK_FALSE(vban::parse(bytes.data(), bytes.size()));
    bytes[4] = 31;
    CHECK_FALSE(vban::parse(bytes.data(), bytes.size()));
    bytes[4] = 16;
    bytes[7] = 0x12;  // a codec
    CHECK_FALSE(vban::parse(bytes.data(), bytes.size())->format);

    CHECK(vban::framesPerPacket(2, SampleFormat::Int16) == 256);
    CHECK(vban::framesPerPacket(8, SampleFormat::Int24) == 59);
    CHECK_FALSE(vban::knownRate(47000));
}

// Hidden, because a busy computer can make it fail. Run it with: unit-tests "[timing]"
TEST_CASE("a stream sent over the network plays without gaps although the clocks differ", "[.timing]") {
    // The sender runs 0.05 % fast and at another rate and buffer size.
    Running from(1024, 44100, 1.0005, 1000), to(256, 48000, 1);
    Network sender(from.engine), receiver(to.engine);
    const uint32_t local = htonl(INADDR_LOOPBACK);
    const int port = 20000 + getpid() % 20000;
    NetworkSettings out, in;
    out.out[2] = {true, 5, "Test", local, port, 2, SampleFormat::Int24};
    in.port = port;
    in.in[4] = {true, 5, "Test", local};
    in.in[5] = {true, 6, "Other", 0};
    receiver.set(in);
    sender.set(out);
    std::this_thread::sleep_for(6s);
    const NetworkState state = receiver.state();
    CHECK(sender.state().out[2].stage == NetworkState::Sending);
    CHECK(state.in[4].stage == NetworkState::Playing);
    CHECK((state.in[4].rate == 44100 && state.in[4].channels == 2 && state.in[4].lost == 0));
    CHECK(state.in[4].gaps == 0);
    CHECK(state.in[5].stage == NetworkState::Waiting);
    sender.set({});
    std::this_thread::sleep_for(1200ms);
    CHECK(receiver.state().in[4].stage == NetworkState::Waiting);
    to.finish();
    const auto& bus = to.heard[0];
    const std::size_t second = 48000;
    // Short stretches, because the pitch may be bent by up to 0.2 % while the store settles. That alone gives 0.0053.
    double worst = 0;
    for (std::size_t at = 2 * second; at < 5 * second; at += 960) worst = std::max(worst, impurity(&bus[at], 960, 1000, 48000));
    CHECK(worst < 0.006);
}

TEST_CASE("a taken port and a missing address are reported") {
    Running mixer(256, 48000, 1);
    Network one(mixer.engine), two(mixer.engine);
    NetworkSettings s;
    s.port = 40001 + getpid() % 20000;
    s.in[0] = {true, 5, "A", 0};
    one.set(s);
    CHECK(eventually([&] { return one.state().in[0].stage == NetworkState::Waiting; }));
    NetworkSettings t;
    t.port = s.port;
    t.in[1] = {true, 5, "A", 0};
    t.out[0].on = true;
    two.set(t);
    CHECK(eventually([&] { return two.state().in[1].stage == NetworkState::PortTaken; }));
    CHECK(eventually([&] { return two.state().out[0].stage == NetworkState::NoAddress; }));
}
