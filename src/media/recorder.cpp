#include "media/recorder.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <vector>

#include "dsp/resampler.hpp"

namespace eightbus {
namespace {
using namespace std::chrono_literals;
constexpr std::size_t kStore = 1 << 17;  // frames: 2.7 s at 48 kHz, in case the disk is busy
constexpr std::size_t kBlock = 4096;
constexpr const char* kNoAudio = "the mixer has no sound running";
}  // namespace

std::string Recorder::start(const std::string& path, int bus, int channels, SampleFormat format) {
    if (running()) return "already recording";
    rate_ = engine_.rate();
    if (!rate_) return kNoAudio;
    channels_ = channels;
    problem_.clear();
    quit_ = failed_ = false;
    frames_ = 0;
    if (!file_.open(path, channels, rate_, format)) return std::strerror(errno);
    engine_.taps()[0].open(bus, channels, kStore);
    thread_ = std::thread(&Recorder::work, this);
    return {};
}

std::string Recorder::stop() {
    if (!running()) return {};
    engine_.taps()[0].close();
    quit_ = true;
    thread_.join();
    if (!file_.close() && problem_.empty()) problem_ = std::strerror(errno);
    return problem_;
}

void Recorder::work() {
    std::vector<float> block(kBlock * static_cast<std::size_t>(channels_));
    Passage& tap = engine_.taps()[0];
    const auto fail = [&](const char* why) {
        problem_ = why;
        failed_ = true;
        tap.close();
    };
    auto next = std::chrono::steady_clock::now() + 1s;
    for (;;) {
        const bool last = quit_;  // read before the store is emptied, so nothing is left behind
        while (const std::size_t n = tap.read(kBlock, [&](std::size_t i, int c, float x) { block[i * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)] = x; })) {
            if (!file_.write(block.data(), n)) return fail(std::strerror(errno));
            frames_ += n;
        }
        if (last) return;
        if (engine_.rate() != rate_) return fail("the sample rate changed");
        if (const auto now = std::chrono::steady_clock::now(); now >= next) {
            next = now + 1s;
            if (!file_.update()) return fail(std::strerror(errno));
        }
        std::this_thread::sleep_for(20ms);
    }
}

std::string Player::start(const std::string& path, int strip, bool loop) {
    stop();
    rate_ = engine_.rate();
    if (!rate_) return kNoAudio;
    file_ = {};
    if (const std::string wrong = file_.open(path); !wrong.empty()) return wrong;
    if (file_.rate() / rate_ >= Resampler::kMostRatio || rate_ / file_.rate() >= Resampler::kMostRatio) return "this sample rate is not supported";
    channels_ = std::min(file_.channels(), stripChannels(strip));
    length_ = file_.frames();
    position_ = 0;
    loop_ = loop;
    quit_ = done_ = false;
    engine_.feeds()[0].open(strip, channels_, kStore);
    thread_ = std::thread(&Player::work, this);
    return {};
}

void Player::stop() {
    if (!thread_.joinable()) return;
    quit_ = true;
    thread_.join();
    file_ = {};
}

void Player::work() {
    Passage& feed = engine_.feeds()[0];
    const auto from = static_cast<std::size_t>(file_.channels()), to = static_cast<std::size_t>(channels_);
    std::vector<Resampler> convert(file_.rate() == rate_ ? 0 : to);
    for (Resampler& r : convert) r.set(file_.rate(), rate_);
    std::vector<float> block(1024 * from), made;
    bool ended = false;
    while (!quit_ && engine_.rate() == rate_) {
        // Half a second ahead is plenty, and keeps the shown position close to what is heard.
        while (!ended && feed.stored() < static_cast<std::size_t>(rate_ / 2)) {
            const std::size_t n = file_.read(block.data(), 1024);
            if (n == 0) {
                if (loop_ && file_.rewind()) {
                    position_ = 0;
                    continue;
                }
                ended = true;
                break;
            }
            position_ += n;
            made.clear();
            for (std::size_t i = 0; i < n; ++i) {
                if (convert.empty()) {
                    made.insert(made.end(), &block[i * from], &block[i * from] + to);
                    continue;
                }
                float due[8][Resampler::kMostRatio + 1];
                int count = 0;
                for (std::size_t c = 0; c < to; ++c) count = convert[c].push(block[i * from + c], due[c]);
                for (int k = 0; k < count; ++k)
                    for (std::size_t c = 0; c < to; ++c) made.push_back(due[c][k]);
            }
            feed.write(made.size() / to, [&](std::size_t i, int c) { return made[i * to + static_cast<std::size_t>(c)]; });
        }
        if (!feed.flowing()) {
            if (ended && feed.stored() == 0) break;
            feed.setFlowing(true);
        }
        std::this_thread::sleep_for(10ms);
    }
    // The audio thread fades out what it last played.
    feed.setFlowing(false);
    std::this_thread::sleep_for(50ms);
    feed.close();
    done_ = true;
}

}  // namespace eightbus
