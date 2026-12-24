// Fixed-size queue for exactly one writing thread and one reading thread. Never waits.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace eightbus {

template <typename T, std::size_t Size>
class Ring {
    static_assert((Size & (Size - 1)) == 0, "size must be a power of two");

public:
    bool push(const T& item) {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) == Size) return false;
        items_[head & (Size - 1)] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& item) {
        const auto tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        item = items_[tail & (Size - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<T, Size> items_{};
    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
};

}  // namespace eightbus
