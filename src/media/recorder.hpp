// Records a bus to a WAV file, and plays a WAV file into a strip. Each has a thread of its own for the disk.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "engine/engine.hpp"
#include "media/wav.hpp"

namespace eightbus {

class Recorder {
public:
    explicit Recorder(Engine& engine) : engine_(engine) {}
    ~Recorder() { stop(); }
    // Returns an empty string, or why it did not start.
    std::string start(const std::string& path, int bus, int channels, SampleFormat format);
    // Returns an empty string, or what went wrong while recording.
    std::string stop();
    bool running() const { return thread_.joinable(); }
    bool failed() const { return failed_; }  // still running() until stopped
    double seconds() const { return rate_ ? static_cast<double>(frames_) / rate_ : 0; }
    double lostSeconds() const { return rate_ ? static_cast<double>(engine_.taps()[0].lost()) / rate_ : 0; }

private:
    void work();
    Engine& engine_;
    WavWriter file_;
    std::thread thread_;
    std::atomic<bool> quit_{false}, failed_{false};
    std::atomic<uint64_t> frames_{0};
    std::string problem_;
    int rate_ = 0, channels_ = 0;
};

class Player {
public:
    explicit Player(Engine& engine) : engine_(engine) {}
    ~Player() { stop(); }
    std::string start(const std::string& path, int strip, bool loop);
    void stop();
    bool running() const { return thread_.joinable() && !done_; }
    void setLoop(bool on) { loop_ = on; }
    double seconds() const { return static_cast<double>(position_) / std::max(1, file_.rate()); }
    double length() const { return static_cast<double>(length_) / std::max(1, file_.rate()); }

private:
    void work();
    Engine& engine_;
    WavReader file_;
    std::thread thread_;
    std::atomic<bool> quit_{false}, done_{false}, loop_{false};
    std::atomic<uint64_t> position_{0};
    uint64_t length_ = 0;
    int rate_ = 0, channels_ = 1;
};

}  // namespace eightbus
