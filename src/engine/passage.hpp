// Carries sound between the audio thread and one other thread, in either direction.
// The other thread opens and closes it. The audio thread never waits.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <thread>
#include <vector>

#include "protocol/params.hpp"

namespace eightbus {

class Passage {
public:
    // --- The other thread. `place` is a bus or a strip, `capacity` counts frames and is a power of two. ---
    void open(int place, int channels, std::size_t capacity) {
        close();
        if (memory_.size() < capacity * static_cast<std::size_t>(channels)) memory_.resize(capacity * static_cast<std::size_t>(channels));
        place_ = place;
        channels_ = channels;
        mask_ = capacity - 1;
        head_ = tail_ = 0;
        lost_ = 0;
        last_.fill(0);
        flowing_ = false;
        open_ = true;
    }
    void close() {
        open_ = false;
        // The audio thread is inside for a few microseconds at most.
        while (inside_) std::this_thread::yield();
    }
    bool isOpen() const { return open_; }
    // Sound for a strip starts when enough has been stored, and the audio thread stops it by running dry.
    void setFlowing(bool on) { flowing_ = on; }
    bool flowing() const { return flowing_; }
    std::size_t lost() const { return lost_; }  // frames

    std::size_t stored() const { return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire); }
    std::size_t space() const { return mask_ + 1 - stored(); }
    int channels() const { return channels_; }

    // --- One thread writes and the other reads, whichever way the sound goes. Samples are interleaved. ---
    template <typename Get>
    bool write(std::size_t frames, Get get) {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) + frames > mask_ + 1) {
            lost_.fetch_add(frames, std::memory_order_relaxed);
            return false;
        }
        for (std::size_t i = 0; i < frames; ++i) {
            float* frame = &memory_[((head + i) & mask_) * static_cast<std::size_t>(channels_)];
            for (int c = 0; c < channels_; ++c) frame[c] = get(i, c);
        }
        head_.store(head + frames, std::memory_order_release);
        return true;
    }
    // Returns how many frames there were, up to the number asked for.
    template <typename Put>
    std::size_t read(std::size_t frames, Put put) {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        frames = std::min(frames, head_.load(std::memory_order_acquire) - tail);
        for (std::size_t i = 0; i < frames; ++i) {
            const float* frame = &memory_[((tail + i) & mask_) * static_cast<std::size_t>(channels_)];
            for (int c = 0; c < channels_; ++c) put(i, c, frame[c]);
        }
        tail_.store(tail + frames, std::memory_order_release);
        return frames;
    }

    // --- The audio thread. Everything it does happens between enter() and leave(). ---
    bool enter() {
        if (!open_.load(std::memory_order_relaxed)) return false;
        inside_ = true;
        if (open_) return true;
        inside_ = false;
        return false;
    }
    void leave() { inside_ = false; }
    int place() const { return place_; }
    // Adds what is stored to a strip. Gaps fade out within milliseconds instead of clicking.
    void addTo(float* const* strip, int stripChannels, int frames) {
        std::size_t got = 0;
        const auto add = [&](std::size_t i, int c, float x) {
            if (c < stripChannels) strip[c][i] += x;
            if (channels_ == 1) strip[1][i] += x;  // one channel is heard on both sides
        };
        const auto wanted = static_cast<std::size_t>(frames);
        if (flowing_) {
            got = read(wanted, [&](std::size_t i, int c, float x) {
                add(i, c, x);
                last_[static_cast<std::size_t>(c)] = x;
            });
            if (got < wanted) {
                flowing_ = false;
                lost_.fetch_add(wanted - got, std::memory_order_relaxed);
            }
        }
        for (int c = 0; c < channels_; ++c) {
            float& last = last_[static_cast<std::size_t>(c)];
            for (std::size_t i = got; i < wanted && last != 0; ++i) {
                last = std::fabs(last) < 1e-6f ? 0 : last * 0.98f;
                add(i, c, last);
            }
        }
    }

private:
    std::vector<float> memory_;
    int place_ = 0, channels_ = 1;
    std::size_t mask_ = 0;
    std::array<float, kBusChannels> last_{};
    std::atomic<bool> open_{false}, inside_{false}, flowing_{false};
    std::atomic<std::size_t> lost_{0};
    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
};

}  // namespace eightbus
